/*
 * Fuzz target: the tlsrec translation of one TCP header (core/tcpdpi.c,
 * tcpdpi_xlate_seq_hdr / tcpdpi_xlate_ack_hdr) with hostile option bytes.
 *
 * Input: [h0..h5] tcp-header-and-payload...
 *   h0 growth (1..5)  h1..h4 ins, as an offset from the ack (inbound) or
 *   seq (outbound) number  h5 bit0: outbound, bit1: the checksum starts out
 *   right (else it is whatever the bytes say)
 * The TCP header's data offset is clamped to what is there (20..60 bytes).
 *
 * Asserted:
 *  - nothing outside the TCP header changes, the header keeps its length;
 *  - outbound: only the sequence number (and the checksum) change, to
 *    tcpdpi_xlate_map_out of it;
 *  - inbound: nothing changes without ACK; the acknowledgement becomes
 *    tcpdpi_xlate_map_in of it; bytes before the options never change
 *    otherwise; every SACK option the walk reaches keeps a valid layout;
 *  - a checksum that was right is right afterwards (equal to a full
 *    recomputation), whatever the alignment of the changed bytes.
 */
#include <string.h>
#include "fuzz_common.h"
#include "core/tcpdpi.h"

static uint8_t pkt[20 + 60 + 256], before[sizeof(pkt)];

static uint32_t rd32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static uint16_t tcp_csum(const uint8_t *p, int len) {
    uint32_t s = 6u + (uint32_t)(len - 20);
    for (int i = 12; i < 20; i += 2) s += (uint32_t)((p[i] << 8) | p[i + 1]);
    for (int i = 20; i + 1 < len; i += 2) if (i != 36) s += (uint32_t)((p[i] << 8) | p[i + 1]);
    if ((len - 20) & 1) s += (uint32_t)p[len - 1] << 8;
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    return (uint16_t)~s;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    tcpdpi_xlate_split s;
    int n, thl, len, out, valid, r;
    if (size < 6 + 20) return 0;
    n = (int)(size - 6);
    if (n > 60 + 256) n = 60 + 256;
    memset(&s, 0, sizeof(s));
    s.growth = 1 + data[0] % TCPDPI_TLSREC_GROWTH;
    out = data[5] & 1;
    valid = (data[5] >> 1) & 1;
    memset(pkt, 0, 20);
    pkt[0] = 0x45; pkt[9] = 6;
    pkt[12] = 10; pkt[15] = 7; pkt[16] = 93; pkt[19] = 34;
    memcpy(pkt + 20, data + 6, (size_t)n);
    len = 20 + n;
    pkt[2] = (uint8_t)(len >> 8); pkt[3] = (uint8_t)len;
    thl = (pkt[32] >> 4) * 4;
    if (thl < 20) thl = 20;
    if (thl > n) thl = n / 4 * 4;
    pkt[32] = (uint8_t)((thl / 4) << 4 | (pkt[32] & 0x0f));
    s.ins = rd32(pkt + 20 + (out ? 4 : 8)) + rd32(data + 1);
    if (valid) { uint16_t c = tcp_csum(pkt, len); pkt[36] = (uint8_t)(c >> 8); pkt[37] = (uint8_t)c; }
    memcpy(before, pkt, (size_t)len);
    r = out ? tcpdpi_xlate_seq_hdr(&s, pkt + 20, 1) : tcpdpi_xlate_ack_hdr(&s, pkt + 20, thl, 1);
    FUZZ_CHECK(!memcmp(pkt, before, 20));                                   /* the IP header */
    FUZZ_CHECK(!memcmp(pkt + 20 + thl, before + 20 + thl, (size_t)(len - 20 - thl))); /* payload */
    FUZZ_CHECK(pkt[32] == before[32]);                                       /* the header length */
    FUZZ_CHECK(r == (memcmp(pkt, before, (size_t)len) != 0));
    if (out) {
        FUZZ_CHECK(rd32(pkt + 24) == tcpdpi_xlate_map_out(&s, rd32(before + 24)));
        FUZZ_CHECK(!memcmp(pkt + 28, before + 28, 8) && !memcmp(pkt + 38, before + 38, (size_t)(thl - 18)));
    } else if (!(before[33] & 0x10)) {
        FUZZ_CHECK(!r);
    } else {
        FUZZ_CHECK(rd32(pkt + 28) == tcpdpi_xlate_map_in(&s, rd32(before + 28)));
        FUZZ_CHECK(!memcmp(pkt + 20, before + 20, 8) && !memcmp(pkt + 32, before + 32, 4));
        for (int i = 20; i < thl;) {                     /* the walk, again: still well formed */
            int k = pkt[20 + i], ol;
            if (k == 0) break;
            if (k == 1) { i++; continue; }
            if (i + 1 >= thl) break;
            ol = pkt[20 + i + 1];
            if (ol < 2 || i + ol > thl) break;
            FUZZ_CHECK(k == before[20 + i]);              /* an option's kind never changes */
            if (k == 5) FUZZ_CHECK(ol <= before[20 + i + 1]);
            i += ol;
        }
    }
    if (valid) FUZZ_CHECK(((pkt[36] << 8) | pkt[37]) == tcp_csum(pkt, len));
    return 0;
}
