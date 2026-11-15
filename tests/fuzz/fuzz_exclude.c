/*
 * Fuzz targets: src/engine/exclude.c - the payment/bank "never touch" list.
 * One source, two targets (tests/fuzz/targets.txt), because file I/O makes an
 * execution two orders of magnitude slower and would starve the rest:
 *
 *   fuzz_exclude       no file I/O: names go in through exclude_add (one per
 *                      line of the list bytes), then host matching and learning
 *                      addresses from DNS answers seen on the wire;
 *   fuzz_exclude_list  (-DEXCLUDE_LOADER) only the list-file loader, which
 *                      has no in-memory entry point: the bytes are written to
 *                      a small temp file in the current folder per execution.
 *
 * Input: [h0][len_hi][len_lo] list bytes... dns bytes...
 *   h0 bit0 load the built-in list first, bit1 skip it (payment protection
 *   off), bit2 (fuzz_exclude) build a well-formed answer for a listed name from
 *   the first DNS bytes and require that its address is learned
 *
 * Asserted: the loader returns -1 or a count within the name limit and
 * agrees with exclude_enabled(), a second load adds nothing; host matching and
 * the address check return 0/1; DNS parsing of arbitrary bytes never reads out
 * of bounds; an answer for a listed name teaches its (first 16) addresses,
 * which expire after two hours.
 *
 * exclude.c includes <windows.h> (GetTickCount64), so this builds on Windows
 * (MSVC or MinGW) with the real headers. The fake clock makes runs
 * reproducible.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "fuzz_common.h"
#include "exclude.h"

static unsigned long long fake_now = 1000;
static unsigned long long clock_fn(void) { return fake_now; }

#define LISTFILE "fuzz_exclude_list.tmp"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 3) return 0;
    int flags = data[0];
    size_t ll = ((size_t)data[1] << 8) | data[2];
    if (ll > size - 3) ll = size - 3;
    const uint8_t *list = data + 3, *dns = data + 3 + ll;
    unsigned dlen = (unsigned)(size - 3 - ll);

    exclude_reset_for_test();
    exclude_set_clock_for_test(clock_fn);
    fake_now = 1000;
    if (flags & 1) FUZZ_CHECK(exclude_load_builtin() > 0);
    else if (flags & 2) exclude_skip_builtin();

#ifdef EXCLUDE_LOADER
    {
        int before = exclude_enabled();
        FILE *f = fopen(LISTFILE, "wb");
        FUZZ_CHECK(f != NULL);
        if (ll) FUZZ_CHECK(fwrite(list, 1, ll, f) == ll);
        fclose(f);
        int r = exclude_load_list(LISTFILE);
        FUZZ_CHECK(r >= 0 && r <= 512);
        FUZZ_CHECK(exclude_enabled() == (before || r > 0));
        FUZZ_CHECK(exclude_load_list(LISTFILE) == 0);              /* a second load adds nothing */
        remove(LISTFILE);
        FUZZ_CHECK(exclude_load_list(LISTFILE) == -1);             /* gone: an error, not a crash */
        for (size_t i = 0; i < ll && i < 64; i++) {                /* hostile names, ports, junk */
            size_t n = (size_t)(list[i] % 80);
            if (i + n > ll) n = ll - i;
            int m = exclude_check_hostname((const char *)list + i, n);
            FUZZ_CHECK(m == 0 || m == 1);
            if (m) FUZZ_CHECK(n > 0 && exclude_enabled());
        }
    }
#else
    {
        /* what the loader does per line, without the file: split at LF/CR */
        char line[1100];
        size_t n = 0;
        int added = 0;
        for (size_t i = 0; i <= ll; i++) {
            if (i == ll || list[i] == '\n' || list[i] == '\r') {
                line[n] = 0;
                if (!memchr(line, 0, n)) added += exclude_add(line);   /* a NUL would end the C string early */
                n = 0;
            } else if (n < sizeof line - 1) {
                line[n++] = (char)list[i];
            }
        }
        FUZZ_CHECK(added >= 0 && added <= 512);
        for (size_t i = 0; i < ll && i < 64; i++) {
            size_t k = (size_t)(list[i] % 80);
            if (i + k > ll) k = ll - i;
            int m = exclude_check_hostname((const char *)list + i, k);
            FUZZ_CHECK(m == 0 || m == 1);
            if (m) FUZZ_CHECK(k > 0 && exclude_enabled());
        }
        FUZZ_CHECK(exclude_check_hostname(NULL, 5) == 0 && exclude_check_hostname("x", 0) == 0);

        /* arbitrary bytes as a DNS answer */
        exclude_learn_dns((const char *)dns, dlen);
        exclude_learn_dns(NULL, 0);
        for (unsigned i = 0; i + 16 <= dlen && i < 32; i += 4) {
            int a = exclude_check_ip(dns + i, 0), b = exclude_check_ip(dns + i, 1);
            FUZZ_CHECK((a == 0 || a == 1) && (b == 0 || b == 1));
            if (!exclude_enabled()) FUZZ_CHECK(a == 0 && b == 0);
        }

        /* a well-formed answer for a listed name teaches its addresses */
        if ((flags & 4) && dlen >= 16) {
            static const uint8_t qname[] = { 4, 'f', 'u', 'z', 'z', 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 3, 'c', 'o', 'm', 0 };
            uint8_t m[256];
            int o = 0, naddr = 1 + (dns[0] & 3);
            exclude_add("fuzz.example.com");
            if (exclude_check_hostname("fuzz.example.com", 16)) {        /* else the name set was full */
                memset(m, 0, sizeof m);
                m[2] = 0x81; m[3] = 0x80; m[5] = 1; m[7] = (uint8_t)naddr;
                o = 12;
                memcpy(m + o, qname, sizeof qname); o += (int)sizeof qname;
                m[o++] = 0; m[o++] = 1; m[o++] = 0; m[o++] = 1;             /* A, IN */
                for (int i = 0; i < naddr; i++) {
                    m[o++] = 0xC0; m[o++] = 12;
                    m[o++] = 0; m[o++] = 1; m[o++] = 0; m[o++] = 1;
                    m[o++] = 0; m[o++] = 0; m[o++] = 0; m[o++] = 60;
                    m[o++] = 0; m[o++] = 4;
                    memcpy(m + o, dns + 4 * i, 4); o += 4;
                }
                exclude_learn_dns((const char *)m, (unsigned)o);
                for (int i = 0; i < naddr; i++) FUZZ_CHECK(exclude_check_ip(dns + 4 * i, 0) == 1);
                fake_now += 2ull * 3600ull * 1000ull + 1;                   /* expires after two hours */
                for (int i = 0; i < naddr; i++) FUZZ_CHECK(exclude_check_ip(dns + 4 * i, 0) == 0);
            }
        }
    }
#endif
    exclude_set_clock_for_test(NULL);
    exclude_reset_for_test();
    return 0;
}
