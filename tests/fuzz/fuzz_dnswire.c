/*
 * Fuzz target: src/app/dnswire.c (the DNS answer check every clean-resolver
 * probe and M1's DoH answers go through) and src/app/dohm.c (M1's response
 * check and the certificate NAME check, which parses the server's DER).
 *
 * Input: [mode] bytes. mode & 3:
 *  0  dnsw_check_answer(bytes, id from mode bit 2, "discord.com"): the status
 *     is one of the six; OK implies at least one address and no returned
 *     address is bogus (dnsw_bogus_ipv4); *naddrs never exceeds max; the
 *     verdict is the same with addrs NULL. dohm_check_response(200, bytes)
 *     is OK exactly when the id-0 check is OK and the input fits the cap.
 *  1  dnsw_read_name at offset 12: -1 or an offset inside (12, len]; the name
 *     is NUL-terminated, lower case, at most 253 characters.
 *  2  dohm_cert_name_ok(bytes, "dns.google") and "cloudflare-dns.com": 0 or
 *     1, the same on a second call (no state).
 *  3  dohm_name_match(bytes, "dns.google"): a match never contains a NUL or
 *     a byte outside [A-Za-z0-9.-*], and has the length of the name or starts
 *     with "*.".
 */
#include <string.h>
#include "fuzz_common.h"
#include "dnswire.h"
#include "dohm.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const unsigned char *m;
    int len;
    if (size < 1) return 0;
    m = data + 1;
    len = size - 1 > 70000 ? 70000 : (int)(size - 1);
    switch (data[0] & 3) {
    case 0: {
        uint32_t addrs[8];
        int n = -1, n2 = -1;
        unsigned short id = (data[0] & 4) ? 0x1234 : 0;
        dnsw_status_t s = dnsw_check_answer(m, len, id, "discord.com", addrs, 8, &n);
        dnsw_status_t s2 = dnsw_check_answer(m, len, id, "discord.com", NULL, 8, &n2);
        FUZZ_CHECK(s >= DNSW_OK && s <= DNSW_NO_A);
        FUZZ_CHECK(s == s2);
        FUZZ_CHECK(n >= 0 && n <= 8 && n2 >= 0 && n2 <= 8);
        if (s == DNSW_OK) {
            FUZZ_CHECK(n >= 1);
            for (int i = 0; i < n; i++) FUZZ_CHECK(!dnsw_bogus_ipv4((const unsigned char *)&addrs[i]));
        } else {
            FUZZ_CHECK(n == 0);
        }
        if (id == 0) {
            dohm_why_t w = dohm_check_response(200, m, (size_t)len);
            FUZZ_CHECK((w == DOHM_OK) == (s == DNSW_OK && len <= DOHM_BODY_CAP));
            if (len <= DOHM_BODY_CAP && s == DNSW_FORGED) FUZZ_CHECK(w == DOHM_FORGED);
        }
        break;
    }
    case 1: {
        char name[DNSW_MAX_NAME + 2];
        int off = dnsw_read_name(m, len, 12, name, sizeof(name));
        FUZZ_CHECK(off == -1 || (off > 12 && off <= len));
        if (off > 0) {
            size_t nl = strlen(name);
            FUZZ_CHECK(nl <= DNSW_MAX_NAME + 1);
            for (size_t i = 0; i < nl; i++) FUZZ_CHECK(!(name[i] >= 'A' && name[i] <= 'Z'));
        }
        break;
    }
    case 2: {
        int a = dohm_cert_name_ok(m, (size_t)len, "dns.google");
        int b = dohm_cert_name_ok(m, (size_t)len, "cloudflare-dns.com");
        FUZZ_CHECK(a == 0 || a == 1);
        FUZZ_CHECK(b == 0 || b == 1);
        FUZZ_CHECK(dohm_cert_name_ok(m, (size_t)len, "dns.google") == a);
        break;
    }
    default: {
        int r = dohm_name_match(m, (size_t)len, "dns.google");
        FUZZ_CHECK(r == 0 || r == 1);
        if (r) {
            FUZZ_CHECK(len == 10 || (len >= 4 && m[0] == '*' && m[1] == '.'));
            for (int i = 0; i < len; i++) {
                unsigned char c = m[i];
                FUZZ_CHECK(c != 0);
                FUZZ_CHECK((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                           c == '.' || c == '-' || (c == '*' && i == 0));
            }
        }
        break;
    }
    }
    return 0;
}
