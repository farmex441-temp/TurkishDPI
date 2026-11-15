/*
 * Fuzz target: src/engine/desync.c (with core/tcpdpi.c and core/proto.c) - the
 * packets the engine composes for one captured outbound first request.
 *
 * Input: [h0..h10] packet...   (packet = a whole IPv4 or IPv6 + TCP segment)
 *   h0 split (mod 3)   h1 desync mode (mod 3)   h2 split_pos   h3,h4 seqovl
 *   h5 seqovl pattern  h6 fake pattern  h7 flags: bit0 tlsrec, bit1 decoy,
 *   bit2 the grow callback agrees, bit3 register decoy names
 *   h8 decoy TTL (0 -> 1)   h9,h10 first IP id
 * The caller's preconditions are those of engine.c (header lengths read from
 * the packet like the engine does, at least one payload byte, a ClientHello or
 * an HTTP request according to proto_inspect, TCP protocol).
 *
 * Asserted for every composition (tests/desync_test.c and pieces_test.c state
 * them for chosen inputs; here they must hold for any packet):
 *  - the return value equals o->replaced, at most DESYNC_OUT_MAX packets, each
 *    one 1..TCPDPI_SEG_MAX bytes with a consistent IP length and a TCP header
 *    of the original length and ports; a packet never exceeds its buffer;
 *  - what is not replaced consists of decoys only (the original is passed on);
 *  - decoys carry decoy_ttl and a TCP checksum that is not valid, real pieces
 *    carry the original TTL and valid IP and TCP checksums;
 *  - a captured packet larger than one wire packet gives pieces of at most
 *    TCPDPI_PIECE_MAX payload bytes;
 *  - when replaced, the real pieces' payload bytes add up to the input
 *    payload exactly once (minus a declared sequence overlap, which carries
 *    the overlap pattern); with a grown TLS record the stream is the input
 *    with exactly 5 bytes inserted;
 *  - IPv4 packets of one composition have distinct IP ids.
 */
#include <string.h>
#include "fuzz_common.h"
#include "desync.h"
#include "core/raw_desync.h"

static desync_out o;                 /* ~170 KB: static, not stack */
static uint8_t pkt[70000];
static unsigned char seen[70000 + 16];
static uint8_t rec[70000 + 16];
static int grow_called, grow_answer;

static int grow_cb(void *ctx) { (void)ctx; grow_called++; return grow_answer; }

static uint32_t rd32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static int rd16(const uint8_t *p) { return (p[0] << 8) | p[1]; }

static uint32_t sum16(const uint8_t *p, int n, uint32_t s) {
    int i = 0;
    for (; i + 1 < n; i += 2) s += (uint32_t)((p[i] << 8) | p[i + 1]);
    if (i < n) s += (uint32_t)(p[i] << 8);
    return s;
}
static uint16_t fold(uint32_t s) {
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    return (uint16_t)s;
}
/* 1 when the TCP checksum of a v4/v6 packet is the correct one */
static int tcp_csum_ok(const uint8_t *p, int len, int v6, int ihl) {
    int tl = len - ihl;
    uint32_t s = 0;
    if (v6) { s = sum16(p + 8, 32, 0) + (uint32_t)tl + 6u; }
    else    { s = sum16(p + 12, 8, 0) + (uint32_t)tl + 6u; }
    return fold(sum16(p + ihl, tl, s)) == 0xffff;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    enum { H = 11 };
    if (size < H + 40 + 20 + 1 || size - H > 65535) return 0;
    const uint8_t *h = data;
    size_t len = size - H;
    memcpy(pkt, data + H, len);

    int v6 = (pkt[0] >> 4) == 6, ihl, tcphl;
    if (v6) {
        ihl = 40;
        pkt[6] = 6;
    } else {
        ihl = (pkt[0] & 15) * 4;
        pkt[9] = 6;
    }
    if (ihl < 20 || (size_t)ihl + 20 > len) return 0;
    tcphl = ((pkt[ihl + 12] >> 4) & 15) * 4;
    if (tcphl < 20 || (size_t)(ihl + tcphl) >= len) return 0;      /* poff <= len and plen > 0 */
    int poff = ihl + tcphl, plen = (int)len - poff, ilen = (int)len;

    proto_info pi;
    proto_inspect(pkt + poff, (size_t)plen, &pi);
    if (pi.kind == PROTO_UNKNOWN) return 0;                         /* the engine passes these untouched */

    desync_cfg c;
    memset(&c, 0, sizeof c);
    c.split = h[0] % 3;
    c.desync_mode = h[1] % 3;
    c.split_pos = h[2];
    c.seqovl = h[3] | ((h[4] & 1) << 8);
    c.seqovl_pattern = h[5];
    c.fake_pattern = h[6];
    c.tlsrec = h[7] & 1;
    int decoy = (h[7] >> 1) & 1, ttl = h[8] ? h[8] : 1;
    grow_answer = (h[7] >> 2) & 1;
    grow_called = 0;
    proto_decoy_names_reset();
    if (h[7] & 8) {
        proto_decoy_name_add("www.example.org");
        proto_decoy_name_add("cdn.example.ir");
    }
    uint16_t ipid = (uint16_t)((h[9] << 8) | h[10]);
    uint32_t seq0 = rd32(pkt + ihl + 4);
    int otl = pkt[v6 ? 7 : 8] ? pkt[v6 ? 7 : 8] : 64;

    int r;
    if (v6) r = desync_compose6(&o, &c, pkt, ilen, tcphl, &pi, decoy, ttl);
    else    r = desync_compose4(&o, &c, pkt, ilen, ihl, tcphl, &pi, decoy, ttl, &ipid, grow_cb, NULL);

    FUZZ_CHECK(r == o.replaced && (r == 0 || r == 1));
    FUZZ_CHECK(o.n >= 0 && o.n <= DESYNC_OUT_MAX);
    FUZZ_CHECK(o.big == (ilen > TCPDPI_WIRE_MAX));
    FUZZ_CHECK(!o.grew || (o.replaced && c.tlsrec && grow_answer && grow_called == 1 && !v6));
    if (v6 || !grow_answer) FUZZ_CHECK(!o.grew);
    if (!c.tlsrec) FUZZ_CHECK(!o.grew && grow_called == 0);

    int real = 0, fakes = 0;
    memset(seen, 0, (size_t)plen + 16);
    int skipmax = c.seqovl, covered = 0, tail = 0;
    for (int i = 0; i < o.n; i++) {
        const uint8_t *p = o.pkt[i];
        int pl_len = o.len[i], pl;
        FUZZ_CHECK(pl_len > ihl + tcphl - 1 && pl_len <= TCPDPI_SEG_MAX);
        FUZZ_CHECK(o.fake[i] == 0 || o.fake[i] == 1);
        if (v6) {
            FUZZ_CHECK((p[0] >> 4) == 6 && p[6] == 6 && rd16(p + 4) == pl_len - 40);
            FUZZ_CHECK(p[7] == (o.fake[i] ? ttl : otl));
        } else {
            FUZZ_CHECK((p[0] >> 4) == 4 && (p[0] & 15) * 4 == ihl && rd16(p + 2) == pl_len && p[9] == 6);
            FUZZ_CHECK(fold(sum16(p, ihl, 0)) == 0xffff);                    /* IPv4 header checksum */
            FUZZ_CHECK(p[8] == (o.fake[i] ? ttl : otl));
            for (int j = 0; j < i; j++) FUZZ_CHECK(rd16(p + 4) != rd16(o.pkt[j] + 4));
        }
        FUZZ_CHECK(((p[ihl + 12] >> 4) & 15) * 4 == tcphl);
        FUZZ_CHECK(rd16(p + ihl) == rd16(pkt + ihl) && rd16(p + ihl + 2) == rd16(pkt + ihl + 2));
        pl = pl_len - poff;
        FUZZ_CHECK(pl >= 1);
        if (o.big) FUZZ_CHECK(pl <= TCPDPI_PIECE_MAX);
        if (o.fake[i]) {
            fakes++;
            FUZZ_CHECK(!tcp_csum_ok(p, pl_len, v6, ihl));                   /* a decoy never validates */
            continue;
        }
        real++;
        FUZZ_CHECK(tcp_csum_ok(p, pl_len, v6, ihl));
        int off = (int)(rd32(p + ihl + 4) - seq0), skip = 0;
        if (off < 0) {                                                      /* the declared overlap */
            skip = -off;
            FUZZ_CHECK(!v6 && skip <= skipmax && skip < pl);
            for (int b = 0; b < skip; b++) FUZZ_CHECK(p[poff + b] == c.seqovl_pattern);
            off = 0;
        }
        for (int b = skip; b < pl; b++) {
            int pos = off + b - skip;
            FUZZ_CHECK(pos >= 0 && pos < plen + TCPDPI_TLSREC_GROWTH);
            FUZZ_CHECK(seen[pos] == 0);
            seen[pos] = 1;
            rec[pos] = p[poff + b];
            covered++;
            if (pos > tail) tail = pos;
        }
    }
    if (!o.replaced) {
        FUZZ_CHECK(real == 0);                                              /* only decoys: the original passes on */
        return 0;
    }
    FUZZ_CHECK(real >= 1);
    if (decoy && !o.grew && !c.tlsrec) FUZZ_CHECK(fakes <= 1);
    if (!o.grew) {
        FUZZ_CHECK(covered == plen && tail == plen - 1);
        for (int b = 0; b < plen; b++) FUZZ_CHECK(seen[b] && rec[b] == pkt[poff + b]);
    } else {
        int glen = plen + TCPDPI_TLSREC_GROWTH;
        FUZZ_CHECK(covered == glen && tail == glen - 1);
        for (int b = 0; b < glen; b++) FUZZ_CHECK(seen[b]);
        /* record 1 = the original header with the length k, then k body bytes;
         * record 2 = a new header (length rl - k) and the rest of the body */
        const uint8_t *orig = pkt + poff;
        int k = rd16(rec + 3), c = 5 + k, rl = rd16(orig + 3);
        FUZZ_CHECK(k >= 1 && k < rl && c + 5 < glen);
        FUZZ_CHECK(rec[0] == 0x16 && rec[1] == orig[1] && rec[2] == orig[2] && orig[0] == 0x16);
        FUZZ_CHECK(memcmp(rec + 5, orig + 5, (size_t)k) == 0);
        FUZZ_CHECK(rec[c] == 0x16 && rec[c + 1] == orig[1] && rec[c + 2] == orig[2] && rd16(rec + c + 3) == rl - k);
        FUZZ_CHECK(memcmp(rec + c + 5, orig + c, (size_t)(plen - c)) == 0);   /* the rest, shifted by five */
    }
    proto_decoy_names_reset();
    return 0;
}
