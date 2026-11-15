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
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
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

/* ---------- TCP, inbound ---------- */
/* The reset classifier on the IP packet (v->len, without link padding). */
static int injected_rst(const pkt_view *v) {
    return v->v6 ? tcpdpi_is_injected_rst6(v->pkt, v->len) : tcpdpi_is_injected_rst4(v->pkt, v->len);
}

static int decide_tcp_in(decide_ctx *d, pkt_view *v, uint64_t now) {
    const uint8_t *pay = v->pkt + v->poff;
    if (d->cfg.drop_rst && (v->flags & F_RST) && injected_rst(v) && rawscope_touched(v->src, v->alen, now))
        return DECIDE_DROP;                             /* forged reset */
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
         * shifted numbers too); only a reset ends it at once. */
        uint32_t sa = rd32(v->src), da = rd32(v->dst), ack = v->ack;
        int changed = (v->flags & F_ACK) && tcpdpi_xlate_in(sa, da, v->sport, v->dport, &ack, now);
        if (v->flags & F_RST) tcpdpi_xlate_end(da, sa, v->dport, v->sport);
        else if (v->flags & F_FIN) tcpdpi_xlate_fin(da, sa, v->dport, v->sport, 1, now);
        if (changed) {
            wr32(v->pkt + v->l3 + 8, ack);
            return DECIDE_REWRITE;
        }
    }
    return DECIDE_PASS;
}

/* ---------- TCP, outbound ---------- */
struct grow_ctx { uint32_t sa, da; uint16_t sp, dp; uint32_t at; uint64_t now; };
static int grow4(void *p) {
    const struct grow_ctx *g = (const struct grow_ctx *)p;
    return tcpdpi_xlate_begin(g->sa, g->da, g->sp, g->dp, g->at, TCPDPI_TLSREC_GROWTH, g->now);
}

static int decide_tcp_out(decide_ctx *d, desync_out *out, pkt_view *v, uint64_t now, decide_result *r) {
    const uint8_t *pay = v->pkt + v->poff;
    proto_info pi;
    if (!v->v6 && d->cfg.tlsrec) {
        uint32_t sa = rd32(v->src), da = rd32(v->dst), s = v->seq;
        int changed;
        /* a new connection on a four-tuple seen before: the old translation
         * must not touch it */
        if ((v->flags & F_SYN) && !(v->flags & F_ACK)) tcpdpi_xlate_end(sa, da, v->sport, v->dport);
        changed = tcpdpi_xlate_out(sa, da, v->sport, v->dport, &s, now);
        if (v->flags & F_RST) tcpdpi_xlate_end(sa, da, v->sport, v->dport);
        else if (v->flags & F_FIN) tcpdpi_xlate_fin(sa, da, v->sport, v->dport, 0, now);
        if (changed) {
            wr32(v->pkt + v->l3 + 4, s);
            return DECIDE_REWRITE;
        }
    }
    if (v->plen <= 0 || TCP_CTL(v->flags)) return DECIDE_PASS;
    if (v->dport == 443) rawscope_decoy_hurt_out(v->dst, v->alen, v->dport, v->sport, v->seq, pay, v->plen, now);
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
            g.at = v->seq + (uint32_t)v->plen;
            g.now = now;
            desync_compose4(out, &c, v->pkt, v->len, v->l3, v->tcphl, &pi, decoy, ttl, &d->ipid, grow4, &g);
        }
        r->large = v->len > TCPDPI_WIRE_MAX && pi.kind == PROTO_TLS;
        r->crafted = 1;
        return out->n > 0 || out->replaced ? DECIDE_SEND : DECIDE_PASS;
    }
}

int decide_packet(decide_ctx *d, desync_out *out, uint8_t *pkt, int len, int v6, int outbound,
                  uint64_t now_ms, uint32_t tick, decide_result *r) {
    pkt_view v;
    memset(r, 0, sizeof(*r));
    if (!pkt_view_parse(&v, pkt, len, v6, outbound)) return r->verdict = DECIDE_PASS;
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
     * may or may not divert it - so its fate never depends on the filter. */
    if (v.frag || v.badlen) return r->verdict = DECIDE_PASS;
    if (!v.outbound) return r->verdict = decide_tcp_in(d, &v, now_ms);
    return r->verdict = decide_tcp_out(d, out, &v, now_ms, r);
}
