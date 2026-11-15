/*
 * Fuzz target: src/engine/core/rawscope.c - which destinations the engine may
 * touch, the touched / no-decoy tables and the TLS-alert classifier that
 * decides whether a decoy hurt a server.
 *
 * Input: [h0][h1][h2][h3..h6][h7..h22] payload...
 *   h0 bit0: IPv6 address (else IPv4)  bit1: send the decoy bookkeeping
 *   h1,h2 ports  h3..h6 sequence number  h7..h22 the address
 *
 * Asserted: rawscope_local4/6 follow the documented ranges; a touched address
 * is touched (and an address of another length is never); the TLS classifier
 * returns one of its three kinds and skips 0 or 6 bytes; the sequence after a
 * first TLS record is the documented one; the decoy-hurt checks return 0/1
 * and only after a decoy was recorded for that flow.
 * Builds with the C11 atomics rawscope.c uses (MSVC: /experimental:c11atomics).
 */
#include <string.h>
#include "fuzz_common.h"
#include "core/rawscope.h"

static int local4_ref(const uint8_t *a) {
    return a[0] == 0 || a[0] == 10 || (a[0] == 100 && (a[1] & 0xC0) == 64) || a[0] == 127 ||
           (a[0] == 169 && a[1] == 254) || (a[0] == 172 && (a[1] & 0xF0) == 16) ||
           (a[0] == 192 && a[1] == 168) || a[0] >= 224;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    enum { H = 23 };
    if (size < H) return 0;
    const uint8_t *h = data, *addr = data + 7, *pay = data + H;
    int plen = (int)(size - H), v6 = h[0] & 1, alen = v6 ? 16 : 4;
    uint16_t rport = (uint16_t)((h[1] << 8) | 443), lport = (uint16_t)(h[2] << 8 | h[1]);
    uint32_t seq = ((uint32_t)h[3] << 24) | ((uint32_t)h[4] << 16) | ((uint32_t)h[5] << 8) | h[6];

    /* local ranges */
    int l4 = rawscope_local4(addr);
    FUZZ_CHECK(l4 == local4_ref(addr));
    int l6 = rawscope_local6(addr);
    FUZZ_CHECK(l6 == 0 || l6 == 1);
    {
        uint8_t m[16] = { 0 };
        m[10] = m[11] = 0xff;
        memcpy(m + 12, addr, 4);
        FUZZ_CHECK(rawscope_local6(m) == l4);                 /* IPv4-mapped: by the IPv4 rule */
        uint8_t u[16] = { 0xfd, 1, 2 };
        FUZZ_CHECK(rawscope_local6(u) == 1);                  /* fc00::/7 */
    }

    /* the tables */
    rawscope_touch_reset();
    rawscope_nodecoy_reset();
    uint64_t now = 1000000;
    FUZZ_CHECK(!rawscope_touched(addr, alen, now));
    rawscope_touch(addr, alen, now);
    FUZZ_CHECK(rawscope_touched(addr, alen, now + 10) == 1);
    FUZZ_CHECK(rawscope_touched_within(addr, alen, now + 10, 100) == 1);
    FUZZ_CHECK(rawscope_touched(addr, alen, now + RAWSCOPE_TOUCH_TTL_MS + 10) == 0);
    FUZZ_CHECK(rawscope_touched(addr, 5, now) == 0);
    rawscope_touch(addr, 7, now);                              /* ignored */
    FUZZ_CHECK(!rawscope_nodecoy(addr, alen, now));

    /* TLS classification */
    int k = rawscope_tls_kind(pay, plen), s = rawscope_tls_skip(pay, plen);
    FUZZ_CHECK(k == RAWSCOPE_TLS_OTHER || k == RAWSCOPE_TLS_ALERT || k == RAWSCOPE_TLS_ENC_ALERT);
    FUZZ_CHECK(s == 0 || s == 6);
    if (k != RAWSCOPE_TLS_OTHER) FUZZ_CHECK(plen >= s + 5 + 2);
    uint32_t nx = rawscope_tls_next_seq(seq, pay, plen);
    if (plen >= 5 && pay[0] == 0x16 && pay[1] == 0x03) FUZZ_CHECK(nx == seq + 5u + (uint32_t)((pay[3] << 8) | pay[4]));
    else FUZZ_CHECK(nx == seq + (uint32_t)plen);

    /* decoy bookkeeping: nothing hurts before a decoy was recorded */
    FUZZ_CHECK(rawscope_decoy_hurt_out(addr, alen, rport, lport, seq, pay, plen, now) == 0);
    FUZZ_CHECK(rawscope_decoy_hurt_in(addr, alen, rport, lport, pay, plen, now) == 0);
    if (h[0] & 2) {
        rawscope_decoy_sent(addr, alen, rport, lport, nx, now);
        int r1 = rawscope_decoy_hurt_in(addr, alen, rport, lport, pay, plen, now + 5);
        int r2 = rawscope_decoy_hurt_out(addr, alen, rport, lport, nx, pay, plen, now + 6);
        FUZZ_CHECK((r1 == 0 || r1 == 1) && (r2 == 0 || r2 == 1));
        if (r1 || r2) FUZZ_CHECK(rawscope_nodecoy(addr, alen, now + 7) == 1);   /* the server is remembered */
        if (r1) FUZZ_CHECK(k == RAWSCOPE_TLS_ALERT && r2 == 0);                 /* one count per flow */
        FUZZ_CHECK(!(r1 && r2));
    }
    rawscope_touch_reset();
    rawscope_nodecoy_reset();
    return 0;
}
