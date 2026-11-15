/*
 * Fuzz target: src/app/diag.c - the site diagnosis verdict.
 *
 * Input: six signed 16-bit facts (sys_n, sys_bogus, clean_n, tcp_tried,
 * tcp_ok, https_ok), little endian, missing bytes are 0. The probes never
 * produce nonsense (negative counts, more bogus than answers), but the
 * classifier is total, so any combination must give a sane verdict.
 *
 * Asserted: the verdict is one of the five; an opened site is always OK and
 * only an opened site is OK; "no DNS" means nobody answered; an IP block means
 * connections were tried and none succeeded; only DNS poisoning and TLS
 * blocks are bypassable; every verdict has its own stable code string.
 */
#include <string.h>
#include "fuzz_common.h"
#include "diag.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    uint8_t b[12] = { 0 };
    int16_t v[6];
    diag_facts_t f;
    memcpy(b, data, size < sizeof b ? size : sizeof b);
    for (int i = 0; i < 6; i++) v[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
    f.sys_n = v[0]; f.sys_bogus = v[1]; f.clean_n = v[2];
    f.tcp_tried = v[3]; f.tcp_ok = v[4]; f.https_ok = v[5];

    diag_t d = diag_classify(&f);
    FUZZ_CHECK(d == DIAG_OK || d == DIAG_NO_DNS || d == DIAG_DNS_POISON || d == DIAG_TLS_BLOCK || d == DIAG_IP_BLOCK);
    FUZZ_CHECK(diag_classify(&f) == d);
    FUZZ_CHECK((d == DIAG_OK) == (f.https_ok != 0));
    if (d == DIAG_NO_DNS) FUZZ_CHECK(f.sys_n == 0 && f.clean_n == 0);
    if (d == DIAG_IP_BLOCK) FUZZ_CHECK(f.tcp_tried > 0 && !f.tcp_ok);
    FUZZ_CHECK(diag_bypassable(d) == (d == DIAG_DNS_POISON || d == DIAG_TLS_BLOCK));

    static const diag_t all[5] = { DIAG_OK, DIAG_NO_DNS, DIAG_DNS_POISON, DIAG_TLS_BLOCK, DIAG_IP_BLOCK };
    for (int i = 0; i < 5; i++) {
        const char *c = diag_code(all[i]);
        FUZZ_CHECK(c && *c && strcmp(c, "?") != 0);
        for (int j = 0; j < i; j++) FUZZ_CHECK(strcmp(c, diag_code(all[j])) != 0);
    }
    FUZZ_CHECK(strcmp(diag_code(d), "?") != 0);
    return 0;
}
