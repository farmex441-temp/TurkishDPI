/*
 * TurkishDPI - the engine's per-packet decision (see decide.h).
 *
 * The rules - the decoy, the cut, the TLS record split and its sequence
 * translation, the reset drop, the hop-distance TTL, the decoy-hurt watch
 * and the QUIC / Discord voice handling - are adapted from Shroudly's packet
 * backend (core/src/raw_windows.c, https://github.com/umutxyp/Shroudly), as
 * engine.c had them before they were moved here:
 *
 *   MIT License, Copyright (c) 2026 Codeshare Technology Ltd
 *   Permission is hereby granted, free of charge, to any person obtaining a
 *   copy of this software and associated documentation files (the
 *   "Software"), to deal in the Software without restriction, including
 *   without limitation the rights to use, copy, modify, merge, publish,
 *   distribute, sublicense, and/or sell copies of the Software, and to permit
 *   persons to whom the Software is furnished to do so, subject to the
 *   following conditions: The above copyright notice and this permission
 *   notice shall be included in all copies or substantial portions of the
 *   Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.
 *   (Full text: THIRD_PARTY_LICENSES.txt.)
 *
 * TurkishDPI's own parts: one view for IPv4 and IPv6, the IPv6 rules, DNS
 * hand-over and payment exclusion.
 */
#include <string.h>
#include "decide.h"
#include "core/proto.h"
#include "core/tcpdpi.h"
#include "core/rawscope.h"

static uint32_t rd32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

#define F_FIN 0x01
#define F_SYN 0x02
#define F_RST 0x04
#define F_ACK 0x10
/* SYN, FIN or RST on a segment with data (TCP Fast Open, data + FIN): never
 * desynced - every crafted part would carry the flag. */
#define TCP_CTL(flags) ((flags) & 0x07)

int pkt_view_parse(pkt_view *v, uint8_t *pkt, int len, int v6, int outbound) {
    memset(v, 0, sizeof(*v));
    v->pkt = pkt;
    v->len = len;
    v->v6 = v6 ? 1 : 0;
    v->outbound = outbound ? 1 : 0;
    if (!pkt || len < 28) return 0;
    if (v6) {
        int nh = pkt[6];
        if (len < 40 + 8 || (nh != 6 && nh != 17)) return 0;   /* extension headers: not parsed */
        v->l3 = 40;
        v->proto = nh;
        v->src = pkt + 8;
        v->dst = pkt + 24;
        v->alen = 16;
        v->ttl = pkt[7];
        v->iplen = 40 + rd16(pkt + 4);
    } else {
        int ihl = (pkt[0] & 0x0f) * 4;
        if (ihl < 20 || len < ihl + 8) return 0;
        v->l3 = ihl;
        v->proto = pkt[9];
        v->src = pkt + 12;
        v->dst = pkt + 16;
        v->alen = 4;
        v->ttl = pkt[8];
        v->frag = (rd16(pkt + 6) & 0x3fff) != 0;
        v->iplen = rd16(pkt + 2);
        if (v->proto != 6 && v->proto != 17) return 0;
    }
    /* The IP length field against the capture (WinDivert captures at the
     * network layer: the IP packet, without the link header):
     *  - equal: every ordinary packet;
     *  - smaller, capture <= PKT_PAD_MAX bytes: link padding - Ethernet pads
     *    its payload, i.e. the IP packet, to 46 bytes (42 with a VLAN tag),
     *    so only a capture this small can carry it; the view ends at the
     *    field (a padded 40-byte reset is a reset without payload);
     *  - smaller (0 included when sending), larger capture: a large-send segment whose
     *    field is stale or 0, as offloading NICs get them, or junk - the
     *    WHOLE capture is the segment, as in 2.0.2, so pieces built from it
     *    carry every captured byte (with IP lengths of their own); never
     *    cut it to the field, which would drop the rest of a large segment;
     *  - larger than the capture, or nonzero but below the headers (and a
     *    0 on a padding-sized capture): cannot be right - badlen (a TCP
     *    packet is then passed unchanged, decide_packet). */
    {
        int hdrs = v->l3 + (v->proto == 6 ? 20 : 8);
        /* a 0 field is the large-send convention, and only sending makes
         * large-send segments: inbound it is junk like any other wrong
         * value (WinDivert's filter does not divert a 0-length packet, so a
         * reset carrying one must not be judged on its capture) */
        int zero = v->outbound && (v6 ? v->iplen == 40 : v->iplen == 0);
        v->lenmis = v->iplen != len;
        if (v->iplen > len || (v->iplen < hdrs && (!zero || len <= PKT_PAD_MAX))) v->badlen = 1;
        else if (v->iplen < len && len <= PKT_PAD_MAX) len = v->iplen;
        v->ipfield = v->iplen;
        v->iplen = v->len = len;
    }
    v->sport = rd16(pkt + v->l3);
    v->dport = rd16(pkt + v->l3 + 2);
    if (v->proto == 17) {
        v->poff = v->l3 + 8;
        v->plen = len - v->poff;
        return 1;
    }
    if (len < v->l3 + 20) return 0;
    v->tcphl = ((pkt[v->l3 + 12] >> 4) & 0x0f) * 4;
    v->poff = v->l3 + v->tcphl;
    if (v->tcphl < 20 || v->poff > len) return 0;
    v->plen = len - v->poff;
    v->flags = pkt[v->l3 + 13];
    v->seq = rd32(pkt + v->l3 + 4);
    v->ack = rd32(pkt + v->l3 + 8);
    return 1;
}

/* ---------- helpers ---------- */
uint32_t decide_key6(const uint8_t a[16]) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < 16; i++) h = (h ^ a[i]) * 16777619u;
    return h | 1u;                     /* never 0 */
}

/* The hop table key of a remote address. A collision of two IPv6 addresses
 * only gives a decoy the other one's distance. */
static uint32_t hop_key(const uint8_t *a, int v6) { return v6 ? decide_key6(a) : rd32(a); }

static int is_local(const pkt_view *v, const uint8_t *a) {
    return v->v6 ? rawscope_local6(a) : rawscope_local4(a);
}

static int decoy_ttl(const decide_ctx *d, uint32_t key, uint64_t now) {
    if (d->cfg.autottl) {
        int hops = tcpdpi_hops_get(key, now);
        if (hops > 0) return tcpdpi_decoy_ttl(hops, d->cfg.autottl_margin, d->cfg.autottl_min);
    }
    return d->cfg.fake_ttl;
}

void decide_reset(decide_ctx *d) {
    d->ipid = 0x1000;
    udp_flow_init(&d->flows);
    tcpdpi_hops_reset();
    tcpdpi_xlate_reset();
    rawscope_touch_reset();
    rawscope_nodecoy_reset();
    d->rst_notes = d->rst_last_blocker = d->rst_last_server = 0;
}

/* ---------- UDP ---------- */
/* Decoy datagrams ahead of the first datagrams of a Discord voice flow
 * (IPv4), built into out. */
static void udp_decoys4(decide_ctx *d, desync_out *out, const pkt_view *v, uint32_t tick, uint64_t now) {
    uint32_t saddr, daddr;
    uint16_t sport, dport;
    int ttl;
    out->n = 0; out->replaced = 0; out->grew = 0; out->big = 0;
    if (v->plen <= 0 || v->plen > 1400) return;
    memcpy(&saddr, v->src, 4);
    memcpy(&daddr, v->dst, 4);
    memcpy(&sport, v->pkt + v->l3, 2);
    memcpy(&dport, v->pkt + v->l3 + 2, 2);
    if (!udp_flow_note(&d->flows, saddr, sport, daddr, dport, tick)) return;
    ttl = decoy_ttl(d, rd32(v->dst), now);
    for (int i = 0; i < d->cfg.fake_repeats && i < DESYNC_OUT_MAX; i++) {
        uint32_t seed = saddr ^ (daddr << 1) ^ ((uint32_t)sport << 3) ^ ((uint32_t)dport << 5) ^
                        (uint32_t)i * 2654435761u ^ tick;
        int n = udp_build_decoy(out->pkt[i], (int)sizeof(out->pkt[i]), saddr, daddr, sport, dport, v->plen, ttl,
                                (uint16_t)(tick + (uint32_t)i * 7u + 1u), seed);
        if (n <= 0) break;
        out->len[i] = n;
        out->fake[i] = 1;
        out->n = i + 1;
    }
}

static int decide_udp(decide_ctx *d, desync_out *out, const pkt_view *v, uint32_t tick, uint64_t now,
                      decide_result *r) {
    const uint8_t *up = v->pkt + v->poff;
    if (v->frag) {
        /* An IPv4 fragment (2.2.0): never the DNS path - dns.c would judge
         * (and rewrite) part of a message, so a large answer's first
         * fragment was dropped as malformed or broke its reassembly - nor
         * voice decoys (sized for a datagram, not a piece of one). A later
         * fragment carries no UDP header at all: what parses as ports is
         * payload; it passes (without its first fragment it never
         * reassembles). Dropped are only first fragments:
         *  - of a QUIC Initial, as before: without it the Initial never
         *    reassembles, which is what the drop is for;
         *  - inbound DNS answers while the hybrid race is on: a fragmented
         *    answer cannot be judged, and passing it would let a forged one
         *    (an ISP's block page sent as a fragment) reach the program
         *    unchecked. What the program gets is the other resolver's
         *    answer of the race, as it is: for a name only the asked
         *    resolver knows (split DNS: a VPN or LAN name) that is the
         *    clean resolver's NXDOMAIN (no TC bit, so no retry over TCP).
         *    If dns.c held it (hold_reserve), it goes out when the hold
         *    runs out and counts a miss against the asked resolver, whose
         *    answer it never saw; after DNS_HOLD_SILENT misses that
         *    resolver is silent: NXDOMAINs for it are delivered at once
         *    until DNS_HOLD_SILENT_MS after the last miss, then the next
         *    one is held again as a probe. When nothing is held (the
         *    resolver is silent, or no hold slot is free) the NXDOMAIN is
         *    delivered at once and no miss is counted. Rare:
         *    it needs a UDP answer over ~1472 bytes. If both answers are
         *    fragmented nothing arrives and the program retries. The
         *    clean resolver's port counts too (the same test as for whole
         *    answers below; the filter diverts that port only from the
         *    clean resolver's address): its answer cannot be rewritten
         *    piecewise, so passed it would only reach the program from an
         *    address it did not ask - one rule for every DNS answer of the
         *    race. Without the race (redirection only, or payment
         *    learning) answers are not judged, so nothing is dropped. */
        int first = (rd16(v->pkt + 6) & 0x1fff) == 0;
        if (!first) return DECIDE_PASS;
        if (v->outbound && d->cfg.quic_block && v->dport == 443 && v->plen > 0 &&
            quic_is_initial(up, v->plen) && !is_local(v, v->dst))
            return DECIDE_DROP;
        if (!v->outbound && d->dns_hybrid && (v->sport == 53 || (d->dns4 && v->sport == d->dns4_port)))
            return DECIDE_DROP;
        return DECIDE_PASS;
    }
    if (v->outbound && v->dport == 53) { r->l4 = v->l3; return DECIDE_DNS_OUT; }
    if (!v->outbound && (v->sport == 53 ||
                         (v->v6 ? d->dns6 && v->sport == d->dns6_port : d->dns4 && v->sport == d->dns4_port))) {
        r->l4 = v->l3;
        return DECIDE_DNS_IN;
    }
    if (v->outbound && d->cfg.quic_block && v->dport == 443 && v->plen > 0 && quic_is_initial(up, v->plen) &&
        !is_local(v, v->dst))
        return DECIDE_DROP;                             /* QUIC Initial: the browser takes TCP */
    if (!v->v6 && v->outbound && d->cfg.udp_fake && discord_voice_port(v->dport) && v->plen > 0 &&
        udp_is_discord_voice(up, v->plen) && !rawscope_local4(v->dst)) {
        udp_decoys4(d, out, v, tick, now);
        if (out->n > 0) { r->crafted = 0; return DECIDE_SEND; }
    }
    return DECIDE_PASS;
}

/* ---------- the TLS record split's translation (IPv4) ---------- */
/* An inbound segment of a translated connection: its acknowledgement and SACK
 * edges in the client's numbering. The TCP checksum is updated incrementally
 * whatever the capture says: with the flag set a right one stays right and a
 * wrong one wrong (the stack checks it); with it clear the driver recomputes
 * it anyway (decide.h). 1 when changed. */
static int xlate_in4(pkt_view *v, uint64_t now) {
    tcpdpi_xlate_split s;
    if (!(v->flags & F_ACK) || !tcpdpi_xlate_get(rd32(v->dst), rd32(v->src), v->dport, v->sport, &s, now)) return 0;
    if (!tcpdpi_xlate_ack_hdr(&s, v->pkt + v->l3, v->tcphl, 1)) return 0;
    v->ack = rd32(v->pkt + v->l3 + 8);
    return 1;
}

/* An outbound segment: its sequence number moved past the inserted bytes; the
 * TCP checksum updated incrementally when the capture says it is valid, left
 * alone otherwise - the WinDivert driver recomputes it when the packet is
 * sent (decide.h). 1 when changed. */
static int xlate_out4(pkt_view *v, const tcpdpi_xlate_split *s) {
    if (!tcpdpi_xlate_seq_hdr(s, v->pkt + v->l3, (v->ck & DECIDE_CK_TCP) != 0)) return 0;
    v->seq = rd32(v->pkt + v->l3 + 4);
    return 1;
}

/* A part of the grown ClientHello segment sent again (the client's stack
 * re-sends from what the server acknowledged - e.g. record 2 after only record
 * 1 arrived - or the whole of it again, repacketised: shorter, or ending
 * before the name). Once a connection has a registered split, every later
 * client byte goes out in the grown numbering with the grown bytes: record 1's
 * length field as split (len1) and record 2's header (the inserted bytes)
 * before the client's byte ins. Bytes that only need the length field are
 * changed in place (REWRITE); a part that holds ins is rebuilt as pieces cut
 * at the inserted bytes, none larger than the captured segment (or than the
 * inserted bytes alone), with valid checksums, a FIN only on the last (SEND).
 * The very segment that was split, sent again unchanged, is rebuilt the same
 * way (record 1, then record 2's header and the rest: the first split's real
 * pieces, without a decoy) - before any classification, so a verdict that
 * changed in between (payment exclusion of a learned address, a segment that
 * no longer parses as a ClientHello) can never send it raw. -1: not such a
 * part. */
static int resend4(decide_ctx *d, desync_out *out, pkt_view *v, const tcpdpi_xlate_split *s,
                   decide_result *r) {
    uint8_t *pay = v->pkt + v->poff;
    int32_t q = (int32_t)(s->ins - v->seq), p3 = (int32_t)(s->start + 3 - v->seq);
    int insert = q >= 0 && q < v->plen;
    int lo = p3 < 0 ? 0 : p3, hi = p3 + 2 > v->plen ? v->plen : p3 + 2;
    if (!insert && hi <= lo) return -1;
    if (!insert) {                                          /* only the length field */
        uint8_t old[2], len1[2] = { (uint8_t)(s->len1 >> 8), (uint8_t)s->len1 };
        memcpy(old, pay + lo, (size_t)(hi - lo));
        memcpy(pay + lo, len1 + (lo - p3), (size_t)(hi - lo));
        if (v->ck & DECIDE_CK_TCP) {
            uint8_t *ck = v->pkt + v->l3 + 16;
            uint16_t c = tcpdpi_csum_update(rd16(ck), v->tcphl + lo, old, pay + lo, hi - lo);
            ck[0] = (uint8_t)(c >> 8); ck[1] = (uint8_t)c;
        }
        return DECIDE_REWRITE;
    }
    {
        int g = s->growth, glen = v->plen + g, cuts[2], nc, n, ttl = v->ttl ? v->ttl : 64;
        memcpy(out->grown, pay, (size_t)q);
        memcpy(out->grown + q, s->bytes, (size_t)g);
        memcpy(out->grown + q + g, pay + q, (size_t)(v->plen - q));
        for (int i = lo; i < hi; i++) out->grown[i] = (uint8_t)(i == p3 ? s->len1 >> 8 : s->len1);
        if (q >= g) { cuts[0] = q; nc = 1; }                 /* [.. ins), inserted + [ins ..) */
        else if (q > 0) { cuts[0] = q; cuts[1] = q + g; nc = 2; }
        else { cuts[0] = g; nc = 1; }                        /* inserted, [ins ..) */
        uint8_t th[60];                                      /* the TCP header without FIN */
        n = tcpdpi_plan_split(out->plan, TCPDPI_PIECES_MAX, glen, cuts, nc, 0, tcpdpi_piece_limit(v->len, v->poff));
        if (n <= 0 || n > DESYNC_OUT_MAX) return -1;
        memcpy(th, v->pkt + v->l3, (size_t)v->tcphl);
        th[13] &= (uint8_t)~F_FIN;
        for (int i = 0; i < n; i++) {
            out->len[i] = tcpdpi_build_piece4(out->pkt[i], sizeof(out->pkt[i]), v->pkt, v->l3,
                                              i == n - 1 ? v->pkt + v->l3 : th, v->tcphl,
                                              d->ipid, v->seq, ttl, ttl, 0, out->grown, &out->plan[i]);
            if (out->len[i] <= 0) return -1;
            out->fake[i] = 0;
        }
        d->ipid = (uint16_t)(d->ipid + n);
        out->n = n;
        out->replaced = 1;
        out->grew = 0;
        out->big = v->len > TCPDPI_WIRE_MAX;
        r->crafted = 1;
        return DECIDE_SEND;
    }
}

/* A TCP packet whose IP length field cannot be right (badlen): it is passed,
 * but on a translated connection its numbers are translated first - the
 * translation only rewrites TCP header fields and needs no IP length. Its
 * flags do not change the connection's state (the stack drops it anyway, or
 * it is no segment of the connection at all). */
static int decide_tcp_badlen(decide_ctx *d, pkt_view *v, uint64_t now) {
    tcpdpi_xlate_split s;
    if (v->v6 || !d->cfg.tlsrec) return DECIDE_PASS;
    if (!v->outbound) return xlate_in4(v, now) ? DECIDE_REWRITE : DECIDE_PASS;
    if (!tcpdpi_xlate_get(rd32(v->src), rd32(v->dst), v->sport, v->dport, &s, now)) return DECIDE_PASS;
    return xlate_out4(v, &s) ? DECIDE_REWRITE : DECIDE_PASS;
}

/* ---------- TCP, inbound ---------- */
/* The reset classifier on the IP packet (v->len, without link padding). */
static int injected_rst(const pkt_view *v) {
    return v->v6 ? tcpdpi_is_injected_rst6(v->pkt, v->len) : tcpdpi_is_injected_rst4(v->pkt, v->len);
}

int decide_hops_guess(int ttl) {
    if (ttl <= 0 || ttl > 255) return -1;
    return ttl <= 64 ? 64 - ttl : ttl <= 128 ? 128 - ttl : 255 - ttl;
}

/* A forged reset is dropped: how far away its sender is (the blocker: an
 * injector on the path) and, if known, how far the server is - a note for
 * the log when that pair is new, a few times per run. Only distances. */
static void rst_note(decide_ctx *d, const pkt_view *v, uint64_t now, decide_result *r) {
    int b = decide_hops_guess(v->ttl), s = tcpdpi_hops_get(hop_key(v->src, v->v6), now);
    if (s <= 0) s = -1;
    if (d->rst_notes >= DECIDE_RST_NOTES || (d->rst_notes > 0 && b == d->rst_last_blocker && s == d->rst_last_server))
        return;
    d->rst_notes++;
    d->rst_last_blocker = b;
    d->rst_last_server = s;
    r->rst_note = 1;
    r->rst_blocker_hops = b;
    r->rst_server_hops = s;
}

static int decide_tcp_in(decide_ctx *d, pkt_view *v, uint64_t now, decide_result *r) {
    const uint8_t *pay = v->pkt + v->poff;
    if (d->cfg.drop_rst && (v->flags & F_RST) && injected_rst(v) && rawscope_touched(v->src, v->alen, now)) {
        rst_note(d, v, now, r);
        return DECIDE_DROP;                             /* forged reset */
    }
    if (d->cfg.autottl && (v->flags & F_SYN) && (v->flags & F_ACK)) {   /* SYN-ACK: hop distance */
        int hops = tcpdpi_hops_from_ttl(v->ttl);
        if (hops > 0) tcpdpi_hops_put(hop_key(v->src, v->v6), hops, now);
    }
    if (v->sport == 443 && v->plen > 0 && rawscope_tls_kind(pay, v->plen) != RAWSCOPE_TLS_OTHER) {
        /* a TLS alert from as far away as the server's own SYN-ACK: a decoy
         * that reached it (one injected on the way has another hop count and
         * must not switch decoys off) - both families (before 2.1.0 IPv6
         * took any alert) */
        int known = tcpdpi_hops_get(hop_key(v->src, v->v6), now), h = tcpdpi_hops_from_ttl(v->ttl);
        if (known <= 0 || h <= 0 || (h - known <= 1 && known - h <= 1))
            rawscope_decoy_hurt_in(v->src, v->alen, 443, v->dport, pay, v->plen, now);
    }
    if (!v->v6 && d->cfg.tlsrec) {
        /* the server acknowledges grown bytes: take the growth back off. The
         * translation goes on through the close (FIN and its ACK carry
         * shifted numbers too) and for a while after a reset (the client
         * may ignore it). */
        int changed = xlate_in4(v, now);
        if (v->flags & (F_RST | F_FIN))
            tcpdpi_xlate_flags(rd32(v->dst), rd32(v->src), v->dport, v->sport, 1, v->flags, now);
        if (changed) return DECIDE_REWRITE;
    }
    return DECIDE_PASS;
}

/* ---------- TCP, outbound ---------- */
/* The TLS record split is built (o->grown holds the two records): the
 * translation is registered with where the inserted bytes - record 2's
 * header - sit and what they are. */
struct grow_ctx { uint32_t sa, da; uint16_t sp, dp; uint32_t seq; int refused; uint64_t now; const desync_out *o; };
static int grow4(void *p) {
    struct grow_ctx *g = (struct grow_ctx *)p;
    const uint8_t *gr = g->o->grown;
    tcpdpi_xlate_split s;
    int len1 = (gr[3] << 8) | gr[4];                  /* record 1: header + len1 body bytes */
    memset(&s, 0, sizeof(s));
    s.start = g->seq;
    s.ins = g->seq + 5u + (uint32_t)len1;
    s.growth = TCPDPI_TLSREC_GROWTH;
    memcpy(s.bytes, gr + 5 + len1, TCPDPI_TLSREC_GROWTH);
    s.len1 = (uint16_t)len1;
    s.known = 1;
    if (tcpdpi_xlate_begin_split(g->sa, g->da, g->sp, g->dp, &s, g->now)) return 1;
    g->refused = 1;                                   /* the table is full: no split */
    return 0;
}

static int decide_tcp_out(decide_ctx *d, desync_out *out, pkt_view *v, uint64_t now, decide_result *r) {
    const uint8_t *pay = v->pkt + v->poff;
    proto_info pi;
    /* the decoy-hurt watch sees the client's own segment as the client sent
     * it (its numbering: the decoy flow's next_seq is in it), before the
     * TLS record split's translation - which returns early for every later
     * segment of a split connection, so before 2.2.0 the watch never ran
     * with tlsrec (presets 4 and 9) */
    if (v->plen > 0 && !TCP_CTL(v->flags) && v->dport == 443)
        rawscope_decoy_hurt_out(v->dst, v->alen, v->dport, v->sport, v->seq, pay, v->plen, now);
    if (!v->v6 && d->cfg.tlsrec) {
        uint32_t sa = rd32(v->src), da = rd32(v->dst);
        tcpdpi_xlate_split s;
        /* a new connection on a four-tuple seen before: the old translation
         * must not touch it */
        if ((v->flags & F_SYN) && !(v->flags & F_ACK)) tcpdpi_xlate_end(sa, da, v->sport, v->dport);
        if (tcpdpi_xlate_get(sa, da, v->sport, v->dport, &s, now)) {
            if (s.rst_pending || (v->flags & (F_RST | F_FIN)))
                tcpdpi_xlate_flags(sa, da, v->sport, v->dport, 0, v->flags, now);
            /* a registered split: every client data segment goes out in the
             * grown form, before any classification or exclusion */
            if (v->plen > 0 && !(v->flags & (F_SYN | F_RST)) && s.known) {
                int k = resend4(d, out, v, &s, r);
                if (k >= 0) return k;
            }
            if (xlate_out4(v, &s)) return DECIDE_REWRITE;
        }
    }
    if (v->plen <= 0 || TCP_CTL(v->flags)) return DECIDE_PASS;
    proto_inspect(pay, (size_t)v->plen, &pi);
    if (pi.kind == PROTO_TLS) r->tls_plen = v->plen;
    if (pi.kind == PROTO_UNKNOWN || is_local(v, v->dst)) return DECIDE_PASS;
    {
        int named = pi.host_off >= 0 && pi.host_len > 0;
        if (policy_excluded(d->exclude, named ? (const char *)pay + pi.host_off : NULL,
                            named ? (size_t)pi.host_len : 0, v->dst, v->v6, d->name_listed, d->ip_learned)) {
            r->excluded = 1;
            r->large = v->len > TCPDPI_WIRE_MAX && pi.kind == PROTO_TLS;
            return DECIDE_PASS;
        }
    }
    {
        int decoy = !d->no_decoy && !rawscope_nodecoy(v->dst, v->alen, now);
        int ttl;
        rawscope_touch(v->dst, v->alen, now);
        if (decoy && pi.kind == PROTO_TLS)
            rawscope_decoy_sent(v->dst, v->alen, v->dport, v->sport, rawscope_tls_next_seq(v->seq, pay, v->plen), now);
        r->kind = pi.kind;
        ttl = decoy ? decoy_ttl(d, hop_key(v->dst, v->v6), now) : d->cfg.fake_ttl;
        if (v->v6) {
            desync_compose6(out, &d->dcfg, v->pkt, v->len, v->tcphl, &pi, decoy, ttl);
        } else {
            /* The TLS record split only on port 443. It grows the stream, so
             * every later segment and ack of the connection must be
             * translated, which needs all of its packets diverted; for a
             * ClientHello sent to port 80 (rare) that is not worth widening
             * the filter: it gets the preset's other techniques, as when the
             * split cannot be applied (policy.c diverts only 443 flows). */
            desync_cfg c = d->dcfg;
            struct grow_ctx g;
            if (v->dport != 443) c.tlsrec = 0;
            g.sa = rd32(v->src); g.da = rd32(v->dst);
            g.sp = v->sport; g.dp = v->dport;
            g.seq = v->seq;
            g.refused = 0;
            g.now = now;
            g.o = out;
            desync_compose4(out, &c, v->pkt, v->len, v->l3, v->tcphl, &pi, decoy, ttl, &d->ipid, grow4, &g);
            r->xfull = g.refused;
        }
        r->large = v->len > TCPDPI_WIRE_MAX && pi.kind == PROTO_TLS;
        r->crafted = 1;
        return out->n > 0 || out->replaced ? DECIDE_SEND : DECIDE_PASS;
    }
}

int decide_packet(decide_ctx *d, desync_out *out, uint8_t *pkt, int len, int v6, int outbound,
                  uint64_t now_ms, uint32_t tick, decide_result *r) {
    return decide_packet_ck(d, out, pkt, len, v6, outbound, now_ms, tick, DECIDE_CK_TCP, r);
}

int decide_packet_ck(decide_ctx *d, desync_out *out, uint8_t *pkt, int len, int v6, int outbound,
                     uint64_t now_ms, uint32_t tick, unsigned ck, decide_result *r) {
    pkt_view v;
    memset(r, 0, sizeof(*r));
    if (!pkt_view_parse(&v, pkt, len, v6, outbound)) return r->verdict = DECIDE_PASS;
    v.ck = ck;
    if (v.proto == 17) return r->verdict = decide_udp(d, out, &v, tick, now_ms, r);
    if (v.outbound && v.lenmis) {           /* measured: what does Windows hand over? */
        r->lenmis = 1;
        r->ipfield = v.ipfield;
        r->dport = v.dport;
    }
    /* an IPv4 TCP fragment is never changed: a desync would cut a partial
     * payload into "complete" segments that still carry MF, and a rewritten
     * sequence number would get a checksum over part of the segment. Nor is
     * a TCP packet whose IP length field cannot be right (below its headers,
     * past the capture): the stack drops it anyway, and WinDivert's filter
     * may or may not divert it - so its fate never depends on the filter.
     * Only its translation on a tlsrec connection comes first (2.1.0): it
     * needs no IP length, and untranslated numbers would break the flow. */
    if (v.frag) return r->verdict = DECIDE_PASS;
    /* A large-send segment (larger than one wire packet, or its IP length
     * field is not the capture) may be captured with the TCP checksum flag
     * set while its field holds only the pseudo-header seed for the NIC: an
     * incremental update of a seed is wrong. Such a translated packet goes
     * on with the flag clear, so the driver recomputes the checksum - what
     * 2.0.2 effectively did. Whether such packets reach the engine at all is
     * not measured yet ("Length field differs" lines of a real run). */
    if (v.outbound && (v.lenmis || v.len > TCPDPI_WIRE_MAX) && (v.ck & DECIDE_CK_TCP)) {
        int verdict;
        v.ck &= ~DECIDE_CK_TCP;
        verdict = v.badlen ? decide_tcp_badlen(d, &v, now_ms) : decide_tcp_out(d, out, &v, now_ms, r);
        r->recompute = verdict == DECIDE_REWRITE;
        return r->verdict = verdict;
    }
    if (v.badlen) return r->verdict = decide_tcp_badlen(d, &v, now_ms);
    if (!v.outbound) return r->verdict = decide_tcp_in(d, &v, now_ms, r);
    return r->verdict = decide_tcp_out(d, out, &v, now_ms, r);
}
