/*
 * Fuzz target: src/app/updpkg.c - everything the updater reads from a
 * downloaded release: the tag, SHA256SUMS.txt, the zip (with its own inflate
 * and CRC-32) and the PE headers of the exe inside.
 *
 * Input: [mode][a][b] bytes...
 *   mode % 6: 0 tag, 1 SHA256SUMS.txt, 2 zip, 3 inflate, 4 PE image, 5 CRC-32
 *   a, b: small parameters (name length / announced output size)
 * The updater only opens a zip whose SHA-256 matched, but the parser treats
 * it as hostile anyway, so the harness feeds every function arbitrary bytes in
 * a buffer of exactly the input's size (the replay driver allocates it so, and
 * libFuzzer+ASan flags a read past it).
 *
 * Asserted:
 *  - tag: success iff the text is a canonical "vA.B.C" (parsing the packed
 *    version back gives the same text); upd_tag_ok agrees with upd_tag_parse;
 *  - sums: a found digest occurs as 64 hex digits in the text;
 *  - zip: a result is 1/0/-1, an extracted entry is at most UPD_MAX_ENTRY and
 *    fully readable, extracting twice gives the same bytes;
 *  - inflate: success only when the stream ends exactly at the announced
 *    size - so the same stream never also succeeds for a size one smaller or
 *    larger;
 *  - PE: a file version or machine implies an MZ header, a shorter copy of an
 *    image never gives another version, and no image is ever read past its
 *    end (checked by ASan);
 *  - CRC-32 equals a bitwise reference.
 */
#include <stdlib.h>
#include <string.h>
#include "fuzz_common.h"
#include "updpkg.h"

static uint32_t crc_ref(const unsigned char *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

static int lower(int c) { return (c >= 'A' && c <= 'F') ? c + 32 : c; }

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 3) return 0;
    int mode = data[0] % 6, a = data[1], b = data[2];
    const uint8_t *p = data + 3;
    size_t n = size - 3;

    if (mode == 0) {
        char tag[64];
        size_t m = n < sizeof tag - 1 ? n : sizeof tag - 1;
        uint64_t ver = 0xDEADBEEF;
        memcpy(tag, p, m);
        tag[m] = 0;
        int r = upd_tag_parse(tag, &ver);
        FUZZ_CHECK((r != 0) == (upd_tag_ok(tag) != 0));
        FUZZ_CHECK(upd_tag_parse(tag, NULL) == r);
        if (r) {
            char back[64];
            snprintf(back, sizeof back, "v%u.%u.%u", (unsigned)(ver >> 48), (unsigned)((ver >> 32) & 0xFFFF),
                     (unsigned)((ver >> 16) & 0xFFFF));
            FUZZ_CHECK((ver & 0xFFFF) == 0);
            FUZZ_CHECK(strcmp(back, tag) == 0);                 /* canonical: no leading zeros, no extras */
        }
    } else if (mode == 1) {
        char name[256];
        size_t nl = (size_t)a % 200;
        unsigned char d[32];
        /* the name comes from the same input (mostly the tail, sometimes a real file name) */
        if (nl > n) nl = n;
        memcpy(name, p + n - nl, nl);
        name[nl] = 0;
        if (b & 1) strcpy(name, "TurkishDPI-v2.0.2-x64.zip");
        int r = upd_sums_find((const char *)p, n, name, d);
        FUZZ_CHECK(r == 0 || r == 1);
        if (r) {
            char hex[65];
            static const char H[] = "0123456789abcdef";
            for (int i = 0; i < 32; i++) { hex[2 * i] = H[d[i] >> 4]; hex[2 * i + 1] = H[d[i] & 15]; }
            hex[64] = 0;
            int found = 0;
            for (size_t i = 0; !found && i + 64 <= n; i++) {
                int k = 0;
                while (k < 64 && lower(p[i + (size_t)k]) == hex[k]) k++;
                found = k == 64;
            }
            FUZZ_CHECK(found);
        }
    } else if (mode == 2) {
        char name[64];
        size_t nl = (size_t)a % 40;
        unsigned char *out = NULL, *out2 = NULL;
        size_t ol = 0, ol2 = 0;
        if (nl > n) nl = n;
        memcpy(name, p + n - nl, nl);
        name[nl] = 0;
        if (b & 1) strcpy(name, "TurkishDPI.exe");
        int r = upd_zip_extract(p, n, name, &out, &ol);
        FUZZ_CHECK(r == 1 || r == 0 || r == -1);
        if (r == 1) {
            volatile unsigned char sink = 0;
            FUZZ_CHECK(out != NULL && ol <= UPD_MAX_ENTRY);
            for (size_t i = 0; i < ol; i++) sink ^= out[i];
            (void)sink;
            FUZZ_CHECK(upd_zip_extract(p, n, name, &out2, &ol2) == 1 && ol2 == ol && !memcmp(out, out2, ol));
            free(out2);
            free(out);
        }
    } else if (mode == 3) {
        size_t want = ((size_t)a << 8 | (size_t)b) * 3u;         /* announced size, up to ~196 KB */
        unsigned char *o1 = (unsigned char *)malloc(want ? want : 1);
        FUZZ_CHECK(o1 != NULL);
        int r = upd_inflate(p, n, o1, want);
        if (r == 0) {
            if (want > 0) {
                unsigned char *o2 = (unsigned char *)malloc(want);
                FUZZ_CHECK(o2 != NULL);
                FUZZ_CHECK(upd_inflate(p, n, o2, want - 1) != 0);   /* ends exactly there: not one byte less */
                free(o2);
            }
            unsigned char *o3 = (unsigned char *)malloc(want + 1);
            FUZZ_CHECK(o3 != NULL);
            FUZZ_CHECK(upd_inflate(p, n, o3, want + 1) != 0);       /* ... nor one more */
            free(o3);
        }
        free(o1);
    } else if (mode == 4) {
        unsigned m = upd_pe_machine(p, n);
        uint64_t v = upd_pe_file_version(p, n);
        /* (Machine may be 0 in a PE that otherwise parses: only the MZ header is implied) */
        if (v != 0) FUZZ_CHECK(n >= 0x40 && p[0] == 'M' && p[1] == 'Z');
        if (m != 0) FUZZ_CHECK(n >= 0x40 && p[0] == 'M' && p[1] == 'Z');
        for (size_t cut = n; cut > 0 && cut + 64 > n; cut--) {          /* shorter images are refused or equal, never read past */
            unsigned char *t = (unsigned char *)malloc(cut);
            FUZZ_CHECK(t != NULL);
            memcpy(t, p, cut);
            (void)upd_pe_machine(t, cut);
            uint64_t w = upd_pe_file_version(t, cut);
            FUZZ_CHECK(w == 0 || w == v);
            free(t);
        }
    } else {
        FUZZ_CHECK(upd_crc32(p, n) == crc_ref(p, n));
        FUZZ_CHECK(upd_crc32(p, 0) == 0);
    }
    return 0;
}
