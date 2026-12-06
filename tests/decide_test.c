/* MSVC: /Isrc/engine /Isrc/engine/core tests/decide_test.c src/engine/decide.c src/engine/desync.c src/engine/policy.c src/engine/core/tcpdpi.c src/engine/core/proto.c src/engine/core/rawscope.c src/engine/core/udpdpi.c */
/*
 * TurkishDPI: the engine's per-packet decision (src/engine/decide.c), with
 * synthetic IPv4 and IPv6 packets - no WinDivert, no network:
 *  - what is sent for a first request is exactly desync.c's composition
 *    (whose own vectors are in desync_test / pieces_test);
 *  - forged resets, hop distances, payment exclusion, local addresses, QUIC,
 *    DNS hand-over, Discord voice decoys, the tlsrec translation;
 *  - IPv4 / IPv6 parity of the reset drop and the decoy-hurt watch, and the
 *    guards against fragments and padded packets.
 *
 *   gcc -O2 -Wall -Isrc/engine -Isrc/engine/core tests/decide_test.c src/engine/decide.c src/engine/desync.c \
 *       src/engine/policy.c src/engine/core/tcpdpi.c src/engine/core/proto.c src/engine/core/rawscope.c \
 *       src/engine/core/udpdpi.c -o build/decide_test
 */
#include "decide.h"
#include "core/tcpdpi.h"
#include "core/rawscope.h"
#include "core/proto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t rd32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static const uint8_t LOC4[4] = { 192, 168, 1, 10 }, REM4[4] = { 93, 184, 216, 34 }, LAN4[4] = { 192, 168, 1, 1 };
static const uint8_t LOC6[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5 };
static const uint8_t REM6[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9 };
static const uint8_t LAN6[16] = { 0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };

typedef struct {
    int v6, out, proto;
    uint8_t flags;
    uint16_t sport, dport;
    int ttl, df, mf;
    uint16_t ipid;
    uint32_t flow, seq, ack;
    const uint8_t *remote;      /* default REM4 / REM6 */
    int pad;                    /* bytes after the IP packet (link padding) */
} spec;

static uint8_t pkt[4096];

/* Builds the packet of s with payload pay[0..plen) into pkt; returns its length. */
static int mk(const spec *s, const uint8_t *pay, int plen) {
    int l3 = s->v6 ? 40 : 20, l4 = s->proto == 6 ? 20 : 8, len = l3 + l4 + plen;
    const uint8_t *rem = s->remote ? s->remote : (s->v6 ? REM6 : REM4), *loc = s->v6 ? LOC6 : LOC4;
    memset(pkt, 0, (size_t)(len + s->pad));
    if (s->v6) {
        pkt[0] = 0x60; pkt[1] = (uint8_t)((s->flow >> 16) & 0x0f); pkt[2] = (uint8_t)(s->flow >> 8); pkt[3] = (uint8_t)s->flow;
        wr16(pkt + 4, (unsigned)(l4 + plen)); pkt[6] = (uint8_t)s->proto; pkt[7] = (uint8_t)s->ttl;
        memcpy(pkt + 8, s->out ? loc : rem, 16);
        memcpy(pkt + 24, s->out ? rem : loc, 16);
    } else {
        pkt[0] = 0x45; wr16(pkt + 2, (unsigned)len); wr16(pkt + 4, s->ipid);
        pkt[6] = (uint8_t)((s->df ? 0x40 : 0) | (s->mf ? 0x20 : 0));
        pkt[8] = (uint8_t)s->ttl; pkt[9] = (uint8_t)s->proto;
        memcpy(pkt + 12, s->out ? loc : rem, 4);
        memcpy(pkt + 16, s->out ? rem : loc, 4);
    }
    wr16(pkt + l3, s->sport);
    wr16(pkt + l3 + 2, s->dport);
    if (s->proto == 6) {
        wr32(pkt + l3 + 4, s->seq); wr32(pkt + l3 + 8, s->ack);
        pkt[l3 + 12] = 0x50; pkt[l3 + 13] = s->flags; wr16(pkt + l3 + 14, 64240);
    } else {
        wr16(pkt + l3 + 4, (unsigned)(8 + plen));
    }
    if (plen) memcpy(pkt + l3 + l4, pay, (size_t)plen);
    return len + s->pad;
}

/* A ClientHello of plen bytes naming host. */
static int hello(uint8_t *b, int plen, const char *host) {
    int hl = (int)strlen(host), p = 0;
    b[p++] = 0x16; b[p++] = 3; b[p++] = 1; wr16(b + p, (unsigned)(plen - 5)); p += 2;
    b[p++] = 1; b[p++] = 0; wr16(b + p, (unsigned)(plen - 9)); p += 2;
    b[p++] = 3; b[p++] = 3; for (int i = 0; i < 32; i++) b[p++] = (uint8_t)(i * 7);
    b[p++] = 0;
    b[p++] = 0; b[p++] = 2; b[p++] = 0x13; b[p++] = 0x01;
    b[p++] = 1; b[p++] = 0;
    wr16(b + p, (unsigned)(plen - p - 2)); p += 2;
    b[p++] = 0; b[p++] = 0; wr16(b + p, (unsigned)(hl + 5)); p += 2; wr16(b + p, (unsigned)(hl + 3)); p += 2;
    b[p++] = 0; wr16(b + p, (unsigned)hl); p += 2; memcpy(b + p, host, (size_t)hl); p += hl;
    b[p++] = 0; b[p++] = 0x15; wr16(b + p, (unsigned)(plen - p - 2)); p += 2;
    while (p < plen) { b[p] = (uint8_t)(p * 31 + 7); p++; }
    return plen;
}

static const uint8_t ALERT[7] = { 0x15, 3, 3, 0, 2, 2, 40 };

/* ---------- configurations (the presets' engine options) ---------- */
static decide_ctx ctx;
static desync_out out, ref;
static int name_listed(const char *s, size_t n) { return n == 14 && !memcmp(s, "secure.bank.tr", 14); }
static int learned_now;          /* the payment-learned address check says yes */
static int ip_learned(const void *a, int v6) { (void)a; (void)v6; return learned_now; }

static void setup(int no_decoy, int split, int mode, int split_pos, int autottl, int fake_ttl, int tlsrec) {
    memset(&ctx, 0, sizeof(ctx));
    raw_config_defaults(&ctx.cfg, fake_ttl);
    ctx.cfg.udp_fake = 0;
    ctx.cfg.autottl = autottl;
    ctx.cfg.split = split;
    ctx.cfg.desync_mode = mode;
    ctx.cfg.tlsrec = tlsrec;
    ctx.no_decoy = no_decoy;
    ctx.dcfg.split = split;
    ctx.dcfg.desync_mode = mode;
    ctx.dcfg.split_pos = split_pos;
    ctx.dcfg.tlsrec = tlsrec;
    ctx.exclude = 1;
    ctx.name_listed = name_listed;
    ctx.ip_learned = ip_learned;
    ctx.dns4 = ctx.dns6 = 1;
    ctx.dns4_port = ctx.dns6_port = 1253;
    decide_reset(&ctx);
}
static void preset0(void) { setup(1, RAW_SPLIT_DISORDER, RAW_DESYNC_FAKE, 2, 1, 4, 0); }

static int run(int v6, int outbound, int len, uint64_t now, decide_result *r) {
    return decide_packet(&ctx, &out, pkt, len, v6, outbound, now, (uint32_t)now, r);
}

static spec out_spec(int v6) {
    spec s;
    memset(&s, 0, sizeof(s));
    s.v6 = v6; s.out = 1; s.proto = 6; s.flags = 0x18; s.sport = 50123; s.dport = 443;
    s.ttl = 128; s.df = 1; s.ipid = 0x4242; s.flow = 0x12345; s.seq = 0x10000000u; s.ack = 0x20000000u;
    return s;
}
static spec in_spec(int v6, uint8_t flags) {
    spec s;
    memset(&s, 0, sizeof(s));
    s.v6 = v6; s.out = 0; s.proto = 6; s.flags = flags; s.sport = 443; s.dport = 50123;
    s.ttl = 52; s.df = 1; s.ipid = 0x7a12; s.flow = 0x5a5a5; s.seq = 0x30000000u; s.ack = 0x10000100u;
    return s;
}

/* ---------- 1. the first request: desync.c's composition, unchanged ---------- */
static void test_compose_wiring(void) {
    static const struct { int no_decoy, split, mode, pos, autottl, ttl, tlsrec; } P[] = {
        { 1, RAW_SPLIT_DISORDER, RAW_DESYNC_FAKE, 2, 1, 4, 0 },          /* preset 0 / 7 */
        { 0, RAW_SPLIT_DISORDER, RAW_DESYNC_FAKE, 2, 0, 5, 0 },          /* preset 1 / 8 */
        { 0, RAW_SPLIT_ON, RAW_DESYNC_FAKEDDISORDER, 2, 1, 5, 0 },       /* preset 2 */
        { 0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 2, 0, 5, 0 },                /* preset 3 */
        { 0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1 },                /* preset 4 / 9 */
        { 0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 0 },                /* preset 5 */
        { 0, RAW_SPLIT_ON, RAW_DESYNC_FAKEDDISORDER, 0, 1, 4, 0 },       /* preset 6 */
    };
    uint8_t pay[1400];
    for (size_t k = 0; k < sizeof(P) / sizeof(P[0]); k++)
        for (int v6 = 0; v6 <= 1; v6++)
            for (int plen = 100; plen <= 1400; plen += 650) {
                spec s = out_spec(v6);
                decide_result r;
                proto_info pi;
                int len, rn, ok = 1;
                uint16_t ipid;
                setup(P[k].no_decoy, P[k].split, P[k].mode, P[k].pos, P[k].autottl, P[k].ttl, P[k].tlsrec);
                hello(pay, plen, "discord.com");
                len = mk(&s, pay, plen);
                /* the reference: desync.c directly, with what the engine passed */
                {
                    static uint8_t copy[4096];
                    memcpy(copy, pkt, (size_t)len);
                    proto_inspect(copy + (v6 ? 40 : 20) + 20, (size_t)plen, &pi);
                    ipid = ctx.ipid;
                    if (v6) rn = desync_compose6(&ref, &ctx.dcfg, copy, len, 20, &pi, !P[k].no_decoy, P[k].ttl);
                    else rn = desync_compose4(&ref, &ctx.dcfg, copy, len, 20, 20, &pi, !P[k].no_decoy, P[k].ttl,
                                              &ipid, NULL, NULL);
                }
                CHECK(run(v6, 1, len, 1000, &r) == DECIDE_SEND);
                CHECK(r.crafted == 1 && r.kind == PROTO_TLS && r.tls_plen == plen && !r.excluded && !r.large);
                ok = out.n == ref.n && out.replaced == ref.replaced && out.replaced == rn;
                for (int i = 0; ok && i < out.n; i++)
                    ok = out.len[i] == ref.len[i] && out.fake[i] == ref.fake[i] &&
                         !memcmp(out.pkt[i], ref.pkt[i], (size_t)out.len[i]);
                if (!ok) printf("  differs: preset row %u IPv%d plen %d\n", (unsigned)k, v6 ? 6 : 4, plen);
                CHECK(ok);
            }
    /* preset 0: two real pieces, the one from byte 2 first, no decoy */
    {
        spec s = out_spec(0);
        decide_result r;
        int len;
        preset0();
        hello(pay, 300, "discord.com");
        len = mk(&s, pay, 300);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_SEND && out.n == 2 && out.replaced);
        CHECK(!out.fake[0] && !out.fake[1]);
        CHECK(rd32(out.pkt[0] + 24) == s.seq + 2 && out.len[0] == 40 + 298);
        CHECK(rd32(out.pkt[1] + 24) == s.seq && out.len[1] == 40 + 2);
        CHECK(rawscope_touched(REM4, 4, 1000));                       /* resets from it may be dropped */
    }
}

/* ---------- 2. resets ---------- */
static void test_resets(void) {
    for (int v6 = 0; v6 <= 1; v6++) {
        const uint8_t *rem = v6 ? REM6 : REM4;
        int alen = v6 ? 16 : 4, len;
        decide_result r;
        spec f = in_spec(v6, 0x04);
        f.ipid = 3; f.df = 0; f.flow = 0;                              /* forged-looking */
        preset0();
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_PASS);               /* not desynced yet: passes */
        rawscope_touch(rem, alen, 1000);
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 2000, &r) == DECIDE_DROP);
        {   /* real resets pass */
            spec g = in_spec(v6, 0x14);
            len = mk(&g, NULL, 0);
            CHECK(run(v6, 0, len, 2000, &r) == DECIDE_PASS);
        }
        /* --drop-rst 0: never dropped */
        ctx.cfg.drop_rst = 0;
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 2000, &r) == DECIDE_PASS);
        ctx.cfg.drop_rst = 1;
        /* a reset with link padding after the IP packet: Ethernet pads an
         * IP packet to its 46-byte minimum, so an IPv4 reset (40 bytes) can
         * arrive as 46 - the same forged reset, dropped. An IPv6 reset is 60
         * bytes and is never padded: 6 extra bytes after it are taken as
         * part of a larger segment (data on a reset: not forged, passed). */
        f.pad = 6;
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 2000, &r) == (v6 ? DECIDE_PASS : DECIDE_DROP));
        f.pad = 0;
        /* the touch expires */
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 1000 + RAWSCOPE_TOUCH_TTL_MS + 1, &r) == DECIDE_PASS);
    }
}

/* ---------- 3. hop distance, decoy TTL ---------- */
static void test_hops(void) {
    uint8_t pay[300];
    for (int v6 = 0; v6 <= 1; v6++) {
        decide_result r;
        spec sa = in_spec(v6, 0x12), s = out_spec(v6);
        int len;
        setup(0, RAW_SPLIT_DISORDER, RAW_DESYNC_FAKE, 2, 1, 4, 0);    /* a decoy with the measured TTL */
        sa.ttl = 50;                                                    /* 14 hops */
        len = mk(&sa, NULL, 0);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_PASS);
        hello(pay, 300, "discord.com");
        len = mk(&s, pay, 300);
        CHECK(run(v6, 1, len, 1100, &r) == DECIDE_SEND && out.n == 3 && out.fake[0]);
        CHECK(out.pkt[0][v6 ? 7 : 8] == 14 - 1);                        /* hops - margin */
    }
}

/* ---------- 4. exclusion, local destinations, what is not a request ---------- */
static void test_exclusion_local(void) {
    uint8_t pay[300];
    for (int v6 = 0; v6 <= 1; v6++) {
        decide_result r;
        spec s = out_spec(v6);
        int len;
        preset0();
        hello(pay, 300, "secure.bank.tr");
        len = mk(&s, pay, 300);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_PASS && r.excluded && !r.kind && r.tls_plen == 300);
        CHECK(!rawscope_touched(v6 ? REM6 : REM4, v6 ? 16 : 4, 1000));
        ctx.exclude = 0;                                                 /* --no-payment-exclude */
        len = mk(&s, pay, 300);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_SEND && !r.excluded);
        ctx.exclude = 1;
        /* a LAN server is never touched */
        hello(pay, 300, "discord.com");
        s.remote = v6 ? LAN6 : LAN4;
        len = mk(&s, pay, 300);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_PASS && !r.kind);
        s.remote = NULL;
        /* not a ClientHello (TLS 1.2 ClientKeyExchange), plain data, a SYN */
        {
            uint8_t cke[42] = { 0x16, 3, 3, 0, 37, 0x10 };
            len = mk(&s, cke, 42);
            CHECK(run(v6, 1, len, 1000, &r) == DECIDE_PASS && !r.kind && !r.tls_plen);
            s.flags = 0x02;
            len = mk(&s, NULL, 0);
            CHECK(run(v6, 1, len, 1000, &r) == DECIDE_PASS);
            s.flags = 0x19;                                              /* data + FIN */
            len = mk(&s, pay, 300);
            CHECK(run(v6, 1, len, 1000, &r) == DECIDE_PASS);
        }
    }
    /* a ClientHello to port 80 is desynced like one to 443 (the reviewer's
     * case: IPv6, 16 03 01 00 6c 01 00 00 68 03 03 ...): two pieces, the
     * one from byte 2 first */
    for (int v6 = 0; v6 <= 1; v6++) {
        spec s = out_spec(v6);
        decide_result r;
        int len, hl = v6 ? 60 : 40;
        s.dport = 80;
        preset0();
        hello(pay, 0x6c + 5, "discord.com");
        CHECK(pay[0] == 0x16 && pay[3] == 0 && pay[4] == 0x6c && pay[5] == 1 && pay[8] == 0x68);
        len = mk(&s, pay, 0x6c + 5);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_SEND && r.kind == PROTO_TLS && out.n == 2 && out.replaced);
        CHECK(out.len[0] == hl + 0x6c + 3 && out.len[1] == hl + 2);
        CHECK(rd32(out.pkt[0] + hl - 16) == s.seq + 2 && rd32(out.pkt[1] + hl - 16) == s.seq);
        CHECK(rawscope_touched(v6 ? REM6 : REM4, v6 ? 16 : 4, 1000));    /* its resets may be dropped */
    }
    /* an HTTP request on 80 */
    {
        static const char get[] = "GET / HTTP/1.1\r\nHost: discord.com\r\n\r\n";
        spec s = out_spec(0);
        decide_result r;
        int len;
        s.dport = 80;
        preset0();
        len = mk(&s, (const uint8_t *)get, (int)sizeof(get) - 1);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_SEND && r.kind == PROTO_HTTP && out.n == 2);
    }
}

/* ---------- 5. UDP: QUIC, DNS, voice ---------- */
static void test_udp(void) {
    uint8_t q[40] = { 0xc3, 0, 0, 0, 1, 8 }, dnsq[29] = { 0x12, 0x34, 1, 0, 0, 1 };
    for (int v6 = 0; v6 <= 1; v6++) {
        decide_result r;
        spec s;
        int len;
        memset(&s, 0, sizeof(s));
        s.v6 = v6; s.out = 1; s.proto = 17; s.sport = 50000; s.dport = 443; s.ttl = 128;
        preset0();
        len = mk(&s, q, 40);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_DROP);
        s.remote = v6 ? LAN6 : LAN4;
        len = mk(&s, q, 40);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_PASS);               /* local: never dropped */
        s.remote = NULL;
        ctx.cfg.quic_block = 0;
        len = mk(&s, q, 40);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_PASS);
        /* DNS */
        s.dport = 53;
        len = mk(&s, dnsq, 29);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_DNS_OUT && r.l4 == (v6 ? 40 : 20));
        s.out = 0; s.sport = 53; s.dport = 50000;
        len = mk(&s, dnsq, 29);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_DNS_IN);
        s.sport = 1253;                                                 /* the clean resolver's port */
        len = mk(&s, dnsq, 29);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_DNS_IN);
        if (v6) ctx.dns6 = 0; else ctx.dns4 = 0;
        len = mk(&s, dnsq, 29);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_PASS);
    }
    /* Discord voice (IPv4): decoys ahead of the first two datagrams of a flow */
    {
        uint8_t disc[74] = { 0, 1, 0, 70 };
        decide_result r;
        spec s;
        int len;
        memset(&s, 0, sizeof(s));
        s.proto = 17; s.out = 1; s.sport = 50000; s.dport = 50003; s.ttl = 128;
        preset0();
        ctx.cfg.udp_fake = 1;
        for (int i = 0; i < 3; i++) {
            len = mk(&s, disc, 74);
            int v = run(0, 1, len, 1000 + (uint64_t)i, &r);
            if (i < UDP_FLOW_FIRST_N) CHECK(v == DECIDE_SEND && !r.crafted && out.n == ctx.cfg.fake_repeats && !out.replaced);
            else CHECK(v == DECIDE_PASS);
        }
        CHECK(out.pkt[0][8] == 4);                                      /* --fake-ttl */
        /* IPv6 voice: no decoy builder for it (core/udpdpi.c is IPv4 only) */
        s.v6 = 1;
        len = mk(&s, disc, 74);
        CHECK(run(1, 1, len, 1000, &r) == DECIDE_PASS);
    }
}

/* ---------- 6. tlsrec translation (IPv4) ---------- */
static void test_tlsrec(void) {
    uint8_t pay[300];
    decide_result r;
    spec s = out_spec(0), a = in_spec(0, 0x10);
    int len;
    setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
    hello(pay, 300, "discord.com");
    len = mk(&s, pay, 300);
    CHECK(run(0, 1, len, 1000, &r) == DECIDE_SEND && out.grew);
    /* the next segment is shifted by the growth */
    s.seq += 300;
    len = mk(&s, pay, 50);
    CHECK(run(0, 1, len, 1001, &r) == DECIDE_REWRITE && rd32(pkt + 24) == s.seq + TCPDPI_TLSREC_GROWTH);
    /* the server's ack of the grown stream comes back down */
    a.ack = s.seq + TCPDPI_TLSREC_GROWTH;
    len = mk(&a, NULL, 0);
    CHECK(run(0, 0, len, 1002, &r) == DECIDE_REWRITE && rd32(pkt + 28) == s.seq);
    /* A ClientHello sent to port 80 under a tlsrec preset (4 and 9 give the
     * engine the same options): the preset's treatment WITHOUT the record
     * split - exactly what the same options without --tlsrec send - and no
     * translation, so the connection's later segments and the server's acks
     * pass untouched (the filter diverts nothing more of port 80). IPv6:
     * tlsrec never applies; the same holds. */
    for (int v6 = 0; v6 <= 1; v6++) {
        static uint8_t copy[4096];
        spec s80 = out_spec(v6), a80 = in_spec(v6, 0x10);
        desync_out *expect = &ref;
        int hl = v6 ? 60 : 40, ok;
        s80.dport = 80; s80.sport = 50200; a80.sport = 80; a80.dport = 50200;
        /* the reference: the same options without --tlsrec, fresh state */
        setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 0);
        len = mk(&s80, pay, 300);
        CHECK(run(v6, 1, len, 1010, &r) == DECIDE_SEND && !out.grew);
        memcpy(expect, &out, sizeof(out));
        /* preset 4 / 9 */
        setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
        len = mk(&s80, pay, 300);
        CHECK(run(v6, 1, len, 1010, &r) == DECIDE_SEND && !out.grew && r.kind == PROTO_TLS);
        ok = out.n == expect->n && out.replaced == expect->replaced;
        for (int i = 0; ok && i < out.n; i++)
            ok = out.len[i] == expect->len[i] && !memcmp(out.pkt[i], expect->pkt[i], (size_t)out.len[i]);
        CHECK(ok);
        CHECK(!tcpdpi_xlate_live(1010));                                  /* no translation entry */
        s80.seq += 300; s80.flags = 0x10;
        len = mk(&s80, NULL, 0);                                          /* a pure ACK */
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(v6, 1, len, 1011, &r) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
        len = mk(&s80, pay, 200);                                         /* later data */
        pkt[hl] = 0x17;                                                   /* application data, not a hello */
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(v6, 1, len, 1012, &r) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
        a80.ack = s80.seq + TCPDPI_TLSREC_GROWTH;
        len = mk(&a80, NULL, 0);                                          /* the server's ack */
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(v6, 0, len, 1013, &r) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
        /* 443 still gets the record split */
        {
            spec s443 = out_spec(v6);
            len = mk(&s443, pay, 300);
            CHECK(run(v6, 1, len, 1014, &r) == DECIDE_SEND && out.grew == !v6);
        }
    }
    /* IPv6: never translated (a later application data segment) */
    {
        static const uint8_t data[50] = { 0x17, 3, 3, 0, 45 };
        spec s6 = out_spec(1);
        s6.seq = 1;
        len = mk(&s6, data, 50);
        CHECK(run(1, 1, len, 1003, &r) == DECIDE_PASS);
    }
}

/* ---------- 6b. tlsrec translation in depth (2.1.0) ---------- */
static uint16_t tcp_csum4(const uint8_t *p, int len) {
    int ihl = (p[0] & 15) * 4, tl = len - ihl;
    uint32_t s = 6u + (uint32_t)tl;
    for (int i = 12; i < 20; i += 2) s += (uint32_t)((p[i] << 8) | p[i + 1]);
    for (int i = 0; i + 1 < tl; i += 2) if (i != 16) s += (uint32_t)((p[ihl + i] << 8) | p[ihl + i + 1]);
    if (tl & 1) s += (uint32_t)p[ihl + tl - 1] << 8;
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    return (uint16_t)~s;
}
static void fix4(uint8_t *p, int len) { wr16(p + 36, tcp_csum4(p, len)); }
static int csum_ok4(const uint8_t *p, int len) { return ((p[36] << 8) | p[37]) == tcp_csum4(p, len); }

/* pkt: spec s with TCP options opt[0,olen) (olen a multiple of 4) and payload */
static int mk_opt(const spec *s, const uint8_t *opt, int olen, const uint8_t *pay, int plen) {
    static uint8_t buf[4096];
    int len;
    memcpy(buf, opt, (size_t)olen);
    if (plen) memcpy(buf + olen, pay, (size_t)plen);
    len = mk(s, buf, olen + plen);
    pkt[32] = (uint8_t)((5 + olen / 4) << 4);
    return len;
}

static int run_ck(int outbound, int len, uint64_t now, unsigned ck, decide_result *r) {
    return decide_packet_ck(&ctx, &out, pkt, len, 0, outbound, now, (uint32_t)now, ck, r);
}

static void test_tlsrec_deep(void) {
    static uint8_t hello_pay[600], grown[700], wire[1400], copy[4096];
    uint32_t sa = rd32(LOC4), da = rd32(REM4), S, P;
    tcpdpi_xlate_split xs;
    decide_result r;
    spec s = out_spec(0), a = in_spec(0, 0x10);
    int len, glen = 0, rec1;
    setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
    hello(hello_pay, 500, "discord.com");
    len = mk(&s, hello_pay, 500);
    fix4(pkt, len);
    CHECK(run_ck(1, len, 1000, DECIDE_CK_TCP, &r) == DECIDE_SEND && out.grew && out.n == 3 && out.fake[0]);
    /* what went out: the decoy, record 1, record 2 + the rest */
    for (int i = 1; i < out.n; i++) {
        CHECK(csum_ok4(out.pkt[i], out.len[i]));
        memcpy(grown + glen, out.pkt[i] + 40, (size_t)(out.len[i] - 40));
        glen += out.len[i] - 40;
    }
    rec1 = out.len[1] - 40;
    S = s.seq;
    P = S + (uint32_t)rec1;
    CHECK(glen == 505 && rd32(out.pkt[2] + 24) == P);
    /* the table knows where the 5 bytes went and what they are */
    CHECK(tcpdpi_xlate_get(sa, da, s.sport, s.dport, &xs, 1000) && xs.known && xs.start == S && xs.ins == P &&
          xs.growth == 5 && !memcmp(xs.bytes, grown + rec1, 5) && xs.len1 == rec1 - 5);

    /* later data, checksum valid in the capture: translated, checksum right */
    s.seq = S + 500;
    len = mk(&s, hello_pay, 200);
    fix4(pkt, len);
    CHECK(run_ck(1, len, 1001, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 24) == S + 505 && csum_ok4(pkt, len));
    /* the same with checksum offload: the field is left for the NIC */
    len = mk(&s, hello_pay, 200);
    wr16(pkt + 36, 0xbeef);
    CHECK(run_ck(1, len, 1002, 0, &r) == DECIDE_REWRITE && rd32(pkt + 24) == S + 505 && pkt[36] == 0xbe && pkt[37] == 0xef);

    /* inbound: ack and SACK blocks, checksum right whatever the flag says */
    for (unsigned ck = 0; ck <= DECIDE_CK_TCP; ck++) {
        uint8_t opt[20] = { 1, 1, 5, 18 };
        wr32(opt + 4, S + 600 + 5); wr32(opt + 8, S + 700 + 5);           /* a block of later data */
        wr32(opt + 12, P + 1); wr32(opt + 16, P + 50);                    /* one from inside the 5 bytes */
        a.ack = P;                                                         /* only record 1 arrived */
        len = mk_opt(&a, opt, 20, hello_pay, 100);
        fix4(pkt, len);
        CHECK(run_ck(0, len, 1003, ck, &r) == DECIDE_REWRITE && rd32(pkt + 28) == P && csum_ok4(pkt, len));
        CHECK(rd32(pkt + 44) == S + 600 && rd32(pkt + 48) == S + 700 && rd32(pkt + 52) == P && rd32(pkt + 56) == P + 45);
    }
    /* a partial ACK inside the 5 inserted bytes: the client's bytes up to P,
     * never more than it sent, never less than before */
    a.ack = P + 3;
    len = mk(&a, NULL, 0);
    fix4(pkt, len);
    CHECK(run_ck(0, len, 1004, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 28) == P && csum_ok4(pkt, len));
    a.ack = P + 5;
    len = mk(&a, NULL, 0);
    CHECK(run_ck(0, len, 1004, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 28) == P);
    a.ack = P;
    len = mk(&a, NULL, 0);
    CHECK(run_ck(0, len, 1004, DECIDE_CK_TCP, &r) == DECIDE_PASS && rd32(pkt + 28) == P);

    /* the client re-sends from P (record 2 was lost): the server gets record
     * 2's header and then the rest, exactly the bytes of the first time */
    {
        /* from P (2 pieces: the 5 bytes, the rest), from 10 before P (2), from
         * 3 before P (3), from S+4 (2, with record 1's length byte changed) */
        const int RS[] = { 0, -10, -3, 4 - rec1 }, NP[] = { 2, 2, 3, 2 };
        for (size_t k = 0; k < sizeof(RS) / sizeof(RS[0]); k++) {
            int c0 = RS[k];                                                  /* offset from P */
            int plen = 500 - (rec1 + c0), cat = 0, ok = 1;
            uint32_t first = 0;
            s.seq = P + (uint32_t)c0;
            len = mk(&s, hello_pay + rec1 + c0, plen);
            fix4(pkt, len);
            CHECK(run_ck(1, len, 1005, DECIDE_CK_TCP, &r) == DECIDE_SEND && out.replaced && r.crafted);
            for (int i = 0; i < out.n; i++) {
                int pl = out.len[i] - 40;
                uint32_t sq = rd32(out.pkt[i] + 24);
                ok &= !out.fake[i] && csum_ok4(out.pkt[i], out.len[i]) && pl <= (plen > 5 ? plen : 5);
                if (i == 0) first = sq;
                ok &= sq == first + (uint32_t)cat;                            /* contiguous */
                memcpy(wire + cat, out.pkt[i] + 40, (size_t)pl);
                cat += pl;
            }
            /* the wire bytes from P + c0 are the grown stream's from there */
            ok &= out.n == NP[k] && first == P + (uint32_t)c0 && cat == plen + 5 && !memcmp(wire, grown + rec1 + c0, (size_t)cat);
            if (!ok) printf("  resend from P%+d: %d pieces, %d bytes\n", c0, out.n, cat);
            CHECK(ok);
        }
        /* only record 1's length field (a part before P): changed in place */
        s.seq = S + 2;
        len = mk(&s, hello_pay + 2, 6);
        fix4(pkt, len);
        CHECK(run_ck(1, len, 1006, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 24) == S + 2 &&
              !memcmp(pkt + 40, grown + 2, 6) && csum_ok4(pkt, len));
        /* a part after P: only shifted */
        s.seq = P + 7;
        len = mk(&s, hello_pay + rec1 + 7, 20);
        fix4(pkt, len);
        CHECK(run_ck(1, len, 1007, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 24) == P + 12 &&
              !memcmp(pkt + 40, hello_pay + rec1 + 7, 20) && csum_ok4(pkt, len));
        /* the whole ClientHello again: rebuilt as the first split's real pieces */
        s.seq = S;
        len = mk(&s, hello_pay, 500);
        CHECK(run_ck(1, len, 1008, DECIDE_CK_TCP, &r) == DECIDE_SEND && out.n == 2 && out.replaced && !out.fake[0]);
        CHECK(out.len[0] == 40 + rec1 && !memcmp(out.pkt[0] + 40, grown, (size_t)rec1) &&
              !memcmp(out.pkt[1] + 40, grown + rec1, (size_t)(505 - rec1)) && rd32(out.pkt[1] + 24) == P);
    }

    /* the client's own SACK blocks refer to the server's stream: untouched */
    {
        uint8_t opt[12] = { 1, 1, 5, 10 };
        wr32(opt + 4, 0x30000100u); wr32(opt + 8, 0x30000200u);
        s.seq = S + 500; s.flags = 0x10;
        len = mk_opt(&s, opt, 12, NULL, 0);
        fix4(pkt, len);
        CHECK(run_ck(1, len, 1009, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 24) == S + 505 &&
              rd32(pkt + 28) == s.ack && !memcmp(pkt + 40, opt, 12) && csum_ok4(pkt, len));
        s.flags = 0x18;
    }

    /* an inbound segment whose IP length field is past the capture (2960
     * data bytes, field = capture + 50) on a translated flow: its ack is
     * translated before it is passed */
    {
        static uint8_t data[2960];
        a.ack = S + 505 + 100;
        len = mk(&a, data, 2960);
        fix4(pkt, len);
        wr16(pkt + 2, (unsigned)(len + 50));
        memcpy(copy, pkt, (size_t)len);
        CHECK(run_ck(0, len, 1010, 0, &r) == DECIDE_REWRITE && rd32(pkt + 28) == S + 600);
        CHECK(((pkt[2] << 8) | pkt[3]) == len + 50 && csum_ok4(pkt, len) && !memcmp(pkt + 40, copy + 40, 2960));
        /* the same outbound: seq translated; a reset in it does not end the translation */
        s.seq = S + 600; s.flags = 0x14;
        len = mk(&s, data, 100);
        wr16(pkt + 2, (unsigned)(len + 50));
        CHECK(run_ck(1, len, 1011, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 24) == S + 605);
        CHECK(tcpdpi_xlate_get(sa, da, s.sport, s.dport, &xs, 1011) && !xs.rst_pending);
        s.flags = 0x18;
    }

    /* a reset from the server (a real one: it passes): the translation goes on
     * while the client does (RFC 5961 lets it ignore an inexact reset) */
    {
        spec rs = in_spec(0, 0x14);
        rs.ipid = 0x7777; rs.ack = S + 605;
        len = mk(&rs, NULL, 0);
        CHECK(run_ck(0, len, 1020, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 28) == S + 600);
        s.seq = S + 600; s.flags = 0x10;
        len = mk(&s, NULL, 0);                                               /* its challenge ACK */
        CHECK(run_ck(1, len, 1021, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && rd32(pkt + 24) == S + 605);
        /* long after: a new connection begins, this one is still translated */
        {
            spec n2 = out_spec(0);
            n2.sport = 50999;
            len = mk(&n2, hello_pay, 500);
            CHECK(run_ck(1, len, 1021 + 3 * TCPDPI_XLATE_RST_MS, DECIDE_CK_TCP, &r) == DECIDE_SEND && out.grew);
        }
        len = mk(&s, NULL, 0);
        CHECK(run_ck(1, len, 1022 + 3 * TCPDPI_XLATE_RST_MS, DECIDE_CK_TCP, &r) == DECIDE_REWRITE);
        /* the client resets: retired after the grace period */
        s.flags = 0x14;
        len = mk(&s, NULL, 0);
        CHECK(run_ck(1, len, 1030 + 3 * TCPDPI_XLATE_RST_MS, DECIDE_CK_TCP, &r) == DECIDE_REWRITE);
        {
            spec n3 = out_spec(0);
            n3.sport = 50998;
            len = mk(&n3, hello_pay, 500);
            CHECK(run_ck(1, len, 1040 + 4 * TCPDPI_XLATE_RST_MS, DECIDE_CK_TCP, &r) == DECIDE_SEND && out.grew);
        }
        CHECK(!tcpdpi_xlate_get(sa, da, s.sport, s.dport, &xs, 1041 + 4 * TCPDPI_XLATE_RST_MS));
        s.flags = 0x18;
    }

    /* a full table: a new connection is not record-split at all (it needs no
     * translation then), and nothing of it is translated later */
    {
        spec n4 = out_spec(0);
        decide_result r2;
        n4.sport = 41000;
        setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
        for (uint32_t i = 0; i < TCPDPI_XLATE_CAP; i++)
            CHECK(tcpdpi_xlate_begin(0x0a000000u + i, da, 1, 443, 1, 5, 2000));
        len = mk(&n4, hello_pay, 500);
        CHECK(run_ck(1, len, 2001, DECIDE_CK_TCP, &r) == DECIDE_SEND && !out.grew && out.replaced && out.fake[0]);
        {
            int sum = 0;                                                     /* the plain cut: no growth */
            for (int i = 1; i < out.n; i++) sum += out.len[i] - 40;
            CHECK(sum == 500 && desync_real_count(&out) == out.n - 1);
        }
        CHECK(!tcpdpi_xlate_get(sa, da, n4.sport, n4.dport, &xs, 2001));
        n4.seq += 500;
        len = mk(&n4, hello_pay, 100);
        pkt[40] = 0x17;
        memcpy(copy, pkt, (size_t)len);
        CHECK(run_ck(1, len, 2002, DECIDE_CK_TCP, &r2) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
        setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
    }
}

/* ---------- 6c. tlsrec: retransmissions from the start, FIN resends, SACK
 * surgery, large-send checksums, a full table (2.1.0 review) ---------- */
/* hello_pay[0..500) split as the first test does; returns rec1; grown[] the stream */
static int split500(uint8_t *hello_pay, uint8_t *grown, spec *s) {
    int len, glen = 0;
    setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
    *s = out_spec(0);
    hello(hello_pay, 500, "discord.com");
    len = mk(s, hello_pay, 500);
    fix4(pkt, len);
    if (run_ck(1, len, 1000, DECIDE_CK_TCP, &(decide_result){ 0 }) != DECIDE_SEND || !out.grew) return 0;
    for (int i = 1; i < out.n; i++) {
        memcpy(grown + glen, out.pkt[i] + 40, (size_t)(out.len[i] - 40));
        glen += out.len[i] - 40;
    }
    return glen == 505 ? out.len[1] - 40 : 0;
}

/* The wire bytes of out (real pieces) must be grown[off..off+n) from seq S+off, contiguous. */
static int wire_is(const uint8_t *grown, uint32_t S, int fin_expected, int *bytes) {
    static uint8_t wire[1600];
    int cat = 0, ok = 1;
    uint32_t first = 0;
    for (int i = 0; i < out.n; i++) {
        int pl = out.len[i] - 40;
        if (out.fake[i]) continue;
        if (!cat) first = rd32(out.pkt[i] + 24);
        ok &= rd32(out.pkt[i] + 24) == first + (uint32_t)cat && csum_ok4(out.pkt[i], out.len[i]);
        ok &= (out.pkt[i][33] & 0x01) == ((fin_expected && i == out.n - 1) ? 1 : 0);
        memcpy(wire + cat, out.pkt[i] + 40, (size_t)pl);
        cat += pl;
    }
    *bytes = cat;
    return ok && !memcmp(wire, grown + (first - S), (size_t)cat);
}

static void test_tlsrec_review(void) {
    static uint8_t hello_pay[600], grown[700];
    decide_result r;
    spec s;
    int rec1 = split500(hello_pay, grown, &s), len, bad = 0;
    uint32_t S = s.seq, P;
    CHECK(rec1 > 5);
    P = S + (uint32_t)rec1;
    /* the hello again from its start, every length from 1 byte to the whole
     * (repacketised: shorter, ending before the name): the server always gets
     * the grown bytes at their wire positions, never a non-grown cut */
    for (int n = 1; n <= 500; n++) {
        int got = 0, v;
        len = mk(&s, hello_pay, n);
        fix4(pkt, len);
        v = run_ck(1, len, 1100 + (uint64_t)n, DECIDE_CK_TCP, &r);
        if (v == DECIDE_SEND) {
            int ok = wire_is(grown, S, 0, &got) && got == n + (S + (uint32_t)n > P ? 5 : 0);
            if (!ok) { if (bad < 5) printf("  hello again, %d bytes: wrong on the wire (%d)\n", n, got); bad++; }
        } else {
            /* in place (only record 1's length field) or nothing to change */
            int ok = (v == DECIDE_REWRITE || v == DECIDE_PASS) && !memcmp(pkt + 40, grown, (size_t)n) &&
                     rd32(pkt + 24) == S && csum_ok4(pkt, len) && S + (uint32_t)n <= P;
            if (!ok) { if (bad < 5) printf("  hello again, %d bytes: verdict %d\n", n, v); bad++; }
        }
    }
    CHECK(bad == 0);
    /* the verdict on the hello changes between its first transmission and a
     * retransmission: still the grown form, never the raw segment.
     * (a) payment exclusion: the name is the ECH public name, so the learned
     * address decides, and the address becomes learned in between */
    {
        static uint8_t ech[600], gech[700];
        spec e = out_spec(0);
        int got = 0, gl = 0;
        setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
        learned_now = 0;
        hello(ech, 400, "cloudflare-ech.com");
        len = mk(&e, ech, 400);
        fix4(pkt, len);
        CHECK(run_ck(1, len, 1150, DECIDE_CK_TCP, &r) == DECIDE_SEND && out.grew && !r.excluded);
        for (int i = 1; i < out.n; i++) { memcpy(gech + gl, out.pkt[i] + 40, (size_t)(out.len[i] - 40)); gl += out.len[i] - 40; }
        learned_now = 1;
        len = mk(&e, ech, 400);                                    /* the same again */
        fix4(pkt, len);
        CHECK(run_ck(1, len, 1151, DECIDE_CK_TCP, &r) == DECIDE_SEND && out.replaced && wire_is(gech, e.seq, 0, &got) && got == 405);
        /* without the split, the same hello is now left alone */
        e.sport = 50999;
        len = mk(&e, ech, 400);
        CHECK(run_ck(1, len, 1152, DECIDE_CK_TCP, &r) == DECIDE_PASS && r.excluded);
        learned_now = 0;
        /* (b) the retransmission no longer parses as a ClientHello (its first
         * 5 bytes only: record 1's header with the split length) */
        e.sport = 50123;
        len = mk(&e, ech, 5);
        fix4(pkt, len);
        CHECK(run_ck(1, len, 1153, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && !memcmp(pkt + 40, gech, 5) && csum_ok4(pkt, len));
    }
    /* a resend carrying FIN from inside the hello: rebuilt, the FIN on the last piece */
    for (int from = 0; from < 500; from += 37) {          /* from 0: the whole hello with FIN */
        int got = 0;
        rec1 = split500(hello_pay, grown, &s);
        s.seq = S + (uint32_t)from; s.flags = 0x19;
        len = mk(&s, hello_pay + from, 500 - from);
        fix4(pkt, len);
        CHECK(run_ck(1, len, 1200, DECIDE_CK_TCP, &r) == DECIDE_SEND || S + (uint32_t)from > P);
        if (S + (uint32_t)from <= P) CHECK(wire_is(grown, S, 1, &got) && got == 505 - from);
        else CHECK(rd32(pkt + 24) == S + (uint32_t)from + 5 && (pkt[33] & 1));
        s.flags = 0x18;
    }
    /* SACK surgery at decide level: blocks inside the inserted bytes removed,
     * the option shrunk, NOPs after, the rest mapped */
    {
        spec a = in_spec(0, 0x10);
        uint8_t opt[36] = { 1, 1, 5, 34 }, want[36] = { 1, 1, 5, 18 };
        rec1 = split500(hello_pay, grown, &s);
        wr32(opt + 4, P + 1); wr32(opt + 8, P + 4);               /* only inserted bytes */
        wr32(opt + 12, P + 10); wr32(opt + 16, P + 20);
        wr32(opt + 20, P); wr32(opt + 24, P + 5);                  /* exactly the inserted bytes */
        wr32(opt + 28, S + 600); wr32(opt + 32, S + 700);
        wr32(want + 4, P + 5); wr32(want + 8, P + 15);
        wr32(want + 12, S + 595); wr32(want + 16, S + 695);
        memset(want + 20, 1, 16);
        a.ack = P;
        len = mk_opt(&a, opt, 36, NULL, 0);
        fix4(pkt, len);
        CHECK(run_ck(0, len, 1300, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && !memcmp(pkt + 40, want, 36) && csum_ok4(pkt, len));
        /* every block inside: the whole option NOPs */
        memset(opt + 12, 0, 24); opt[3] = 10;
        len = mk_opt(&a, opt, 12, NULL, 0);
        CHECK(run_ck(0, len, 1301, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && pkt[40] == 1 && pkt[41] == 1 &&
              pkt[42] == 1 && pkt[43] == 1 && pkt[44] == 1 && pkt[51] == 1);
    }
    /* a large-send segment (larger than one wire packet, or its IP length
     * field differs) captured with the checksum flag set: the field may be a
     * seed, so it is not updated - the flag is cleared for the driver */
    {
        static uint8_t data[3000];
        rec1 = split500(hello_pay, grown, &s);
        s.seq = S + 500;
        len = mk(&s, data, 3000);
        wr16(pkt + 36, 0x1234);
        CHECK(run_ck(1, len, 1400, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && r.recompute && rd32(pkt + 24) == S + 505 &&
              pkt[36] == 0x12 && pkt[37] == 0x34);
        len = mk(&s, data, 100);
        wr16(pkt + 2, 0);                                          /* the large-send 0 */
        wr16(pkt + 36, 0x1234);
        CHECK(run_ck(1, len, 1401, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && r.recompute && pkt[36] == 0x12);
        len = mk(&s, data, 100);                                   /* an ordinary one: incremental */
        fix4(pkt, len);
        CHECK(run_ck(1, len, 1402, DECIDE_CK_TCP, &r) == DECIDE_REWRITE && !r.recompute && csum_ok4(pkt, len));
        len = mk(&s, data, 100);                                   /* flag clear: left, no extra request */
        wr16(pkt + 36, 0x1234);
        CHECK(run_ck(1, len, 1403, 0, &r) == DECIDE_REWRITE && !r.recompute && pkt[36] == 0x12);
    }
    /* a full table: the ClientHello says so (xfull), a later one with room does not */
    {
        spec n4 = out_spec(0);
        setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
        for (uint32_t i = 0; i < TCPDPI_XLATE_CAP; i++) tcpdpi_xlate_begin(0x0a000000u + i, rd32(REM4), 1, 443, 1, 5, 2000);
        n4.sport = 41001;
        len = mk(&n4, hello_pay, 500);
        CHECK(run_ck(1, len, 2001, DECIDE_CK_TCP, &r) == DECIDE_SEND && r.xfull && !out.grew);
        /* half an hour later the entry silent longest gives way */
        n4.sport = 41002;
        len = mk(&n4, hello_pay, 500);
        CHECK(run_ck(1, len, 2002 + TCPDPI_XLATE_EVICT_MS, DECIDE_CK_TCP, &r) == DECIDE_SEND && !r.xfull && out.grew);
        CHECK(tcpdpi_xlate_evicted() == 1 && tcpdpi_xlate_refused() == 1);
    }
}

/* ---------- 7. decoy-hurt watch: IPv4 / IPv6 parity ---------- */
static void test_hurt(void) {
    uint8_t pay[300];
    for (int v6 = 0; v6 <= 1; v6++) {
        const uint8_t *rem = v6 ? REM6 : REM4;
        int alen = v6 ? 16 : 4;
        for (int far = 0; far <= 1; far++) {
            decide_result r;
            spec sa = in_spec(v6, 0x12), s = out_spec(v6), al = in_spec(v6, 0x18);
            int len;
            setup(0, RAW_SPLIT_DISORDER, RAW_DESYNC_FAKE, 2, 1, 4, 0);
            sa.ttl = 50;                                                 /* the server: 14 hops */
            len = mk(&sa, NULL, 0);
            run(v6, 0, len, 1000, &r);
            hello(pay, 300, "discord.com");
            len = mk(&s, pay, 300);
            CHECK(run(v6, 1, len, 1100, &r) == DECIDE_SEND && out.fake[0]);
            /* an alert from the server's distance switches decoys off for
             * it; one from 4 hops (injected on the way) must not */
            al.ttl = far ? 60 : 50;
            len = mk(&al, ALERT, 7);
            CHECK(run(v6, 0, len, 1200, &r) == DECIDE_PASS);
            {
                int nd = rawscope_nodecoy(rem, alen, 1300);
                if (nd != !far)
                    printf("  IPv%d alert from %s: no-decoy %d\n", v6 ? 6 : 4, far ? "4 hops" : "14 hops", nd);
                CHECK(nd == !far);
            }
        }
    }
}

/* ---------- 8. malformed and odd packets ---------- */
static void test_guards(void) {
    uint8_t pay[300];
    decide_result r;
    int len;
    preset0();
    hello(pay, 300, "discord.com");
    /* an IPv4 fragment is never desynced (each piece would carry MF and part
     * of a payload the receiver reassembles with the other fragments) */
    {
        spec s = out_spec(0);
        s.df = 0; s.mf = 1;
        len = mk(&s, pay, 300);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS && !r.kind);
    }
    /* a non-first fragment to 443 (offset 1480, its bytes look like a TCP
     * header): passed unchanged */
    {
        spec s = out_spec(0);
        static uint8_t copy[4096];
        s.df = 0;
        len = mk(&s, pay, 300);
        wr16(pkt + 6, 185);
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS && !r.kind && !memcmp(copy, pkt, (size_t)len));
    }
    /* an inbound first fragment on a tlsrec flow: no ack translation */
    {
        spec s = out_spec(0), a = in_spec(0, 0x10);
        static uint8_t copy[4096];
        setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, 1);
        len = mk(&s, pay, 300);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_SEND && out.grew);
        a.ack = s.seq + 300 + TCPDPI_TLSREC_GROWTH;
        a.df = 0; a.mf = 1;
        len = mk(&a, pay, 100);
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(0, 0, len, 1001, &r) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
        a.mf = 0;                                                        /* the same segment whole: translated */
        len = mk(&a, pay, 100);
        CHECK(run(0, 0, len, 1002, &r) == DECIDE_REWRITE && rd32(pkt + 28) == s.seq + 300);
        preset0();
    }
    /* IP length fields below the headers or past the capture: such a TCP
     * packet is passed unchanged, even a forged-looking reset from a
     * desynced server (WinDivert's filter may or may not divert it, so what
     * happens must not depend on that; the stack drops it anyway) */
    for (int v6 = 0; v6 <= 1; v6++) {
        spec f = in_spec(v6, 0x04);
        f.ipid = 3; f.df = 0; f.flow = 0;
        preset0();
        rawscope_touch(v6 ? REM6 : REM4, v6 ? 16 : 4, 1000);
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_DROP);                  /* the right length: dropped */
        len = mk(&f, NULL, 0);
        if (v6) wr16(pkt + 4, 4); else wr16(pkt + 2, 10);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_PASS);
        len = mk(&f, NULL, 0);
        if (v6) wr16(pkt + 4, 40); else wr16(pkt + 2, 60);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_PASS);
    }
    /* an IP length shorter than the capture: only a capture of at most 46
     * bytes (Ethernet's minimum payload) can carry link padding, and only
     * then are the bytes past the IP length dropped from the view (an IPv4
     * "GET " there is not a request). A larger capture is taken whole, as a
     * large-send segment whose length field is stale: its request line is
     * desynced (WinDivert's filter, judging by the length field, does not
     * divert such a packet - see filtercase.c) */
    {
        spec s = out_spec(0);
        s.dport = 80;
        preset0();
        len = mk(&s, (const uint8_t *)"GET ", 4);                         /* 44 bytes */
        wr16(pkt + 2, 40);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS && !r.kind && r.lenmis);
    }
    for (int v6 = 0; v6 <= 1; v6++) {
        static const char get[] = "GET / HTTP/1.1\r\nHost: discord.com\r\n\r\n";
        spec s = out_spec(v6);
        s.dport = 80;
        preset0();
        len = mk(&s, (const uint8_t *)get, (int)sizeof(get) - 1);
        if (v6) wr16(pkt + 4, 20); else wr16(pkt + 2, 40);
        CHECK(run(v6, 1, len, 1000, &r) == DECIDE_SEND && r.kind == PROTO_HTTP && r.lenmis && out.replaced);
    }
    preset0();
    /* IPv6 with an extension header: not parsed, passed */
    {
        spec s = out_spec(1);
        len = mk(&s, pay, 300);
        pkt[6] = 0;                                                      /* hop-by-hop */
        CHECK(run(1, 1, len, 1000, &r) == DECIDE_PASS && !r.kind);
    }
    /* truncated headers */
    {
        spec s = out_spec(0);
        len = mk(&s, pay, 300);
        CHECK(run(0, 1, 27, 1000, &r) == DECIDE_PASS);
        CHECK(run(0, 1, 30, 1000, &r) == DECIDE_PASS);
        pkt[32] = 0xf0;                                                  /* TCP header 60 bytes > packet */
        CHECK(run(0, 1, 60, 1000, &r) == DECIDE_PASS);
        pkt[32] = 0x10;                                                  /* 4-byte TCP header */
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS);
        len = mk(&s, pay, 300);
        pkt[0] = 0x44;                                                   /* IHL 16 */
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS);
    }
    {
        spec s = out_spec(1);
        len = mk(&s, pay, 300);
        CHECK(run(1, 1, 50, 1000, &r) == DECIDE_PASS);
    }
}

/* ---------- 10. a server the engine never desynced ----------
 * A SYN-ACK, a TLS alert and a forged-looking reset from it: the reset
 * passes (only touched servers' resets are dropped), the alert does not
 * switch decoys off for it, nothing makes it "touched". */
static void test_untouched(void) {
    uint8_t pay[300];
    for (int v6 = 0; v6 <= 1; v6++)
        for (int decoys = 0; decoys <= 1; decoys++) {
            const uint8_t *rem = v6 ? REM6 : REM4;
            int alen = v6 ? 16 : 4, len;
            decide_result r;
            spec sa = in_spec(v6, 0x12), al = in_spec(v6, 0x18), f = in_spec(v6, 0x04), s = out_spec(v6);
            if (decoys) setup(0, RAW_SPLIT_DISORDER, RAW_DESYNC_FAKE, 2, 1, 4, 0);
            else preset0();
            f.ipid = 3; f.df = 0; f.flow = 0;
            len = mk(&sa, NULL, 0);
            CHECK(run(v6, 0, len, 1000, &r) == DECIDE_PASS);
            len = mk(&al, ALERT, 7);
            CHECK(run(v6, 0, len, 1001, &r) == DECIDE_PASS);
            len = mk(&f, NULL, 0);
            CHECK(run(v6, 0, len, 1002, &r) == DECIDE_PASS);          /* never desynced: passes */
            CHECK(!rawscope_touched(rem, alen, 1003) && !rawscope_nodecoy(rem, alen, 1003));
            hello(pay, 300, "discord.com");
            len = mk(&s, pay, 300);
            CHECK(run(v6, 1, len, 1004, &r) == DECIDE_SEND && out.fake[0] == decoys);
            len = mk(&f, NULL, 0);
            CHECK(run(v6, 0, len, 1005, &r) == DECIDE_DROP);          /* now it was */
        }
}

/* ---------- 9. large first segments and the IP length field ----------
 * A captured segment larger than one wire packet (segmentation offload)
 * whose IP length field is right, stale (1500) or 0: the whole capture is
 * the segment - every payload byte goes out exactly once, in pieces of at
 * most TCPDPI_PIECE_MAX bytes, each with its own correct IP length. Only a
 * field past the capture is refused (passed unchanged). */
static uint8_t big[70000];

static int mk_big(int v6, int plen, int field) {
    int l3 = v6 ? 40 : 20, len = l3 + 20 + plen;
    memset(big, 0, (size_t)(l3 + 20));
    if (v6) {
        big[0] = 0x60; big[6] = 6; big[7] = 64;
        memcpy(big + 8, LOC6, 16); memcpy(big + 24, REM6, 16);
        wr16(big + 4, (unsigned)(field < 0 ? 20 + plen : field));
    } else {
        big[0] = 0x45; big[6] = 0x40; big[8] = 128; big[9] = 6;
        memcpy(big + 12, LOC4, 4); memcpy(big + 16, REM4, 4);
        wr16(big + 2, (unsigned)(field < 0 ? len : field));
    }
    wr16(big + l3, 50123); wr16(big + l3 + 2, 443); wr32(big + l3 + 4, 0x10000000u); wr32(big + l3 + 8, 0x20000000u);
    big[l3 + 12] = 0x50; big[l3 + 13] = 0x18; wr16(big + l3 + 14, 64240);
    hello(big + l3 + 20, plen > 1400 ? 1400 : plen, "discord.com");     /* the name early, then data */
    for (int i = 1400; i < plen; i++) big[l3 + 20 + i] = (uint8_t)(i * 13 + 5);
    return len;
}

static void test_large(void) {
    static const int sizes[] = { 1460, 3000, 9000, 60000 };
    static uint8_t orig[70000], seen[70000];
    for (int preset = 0; preset <= 1; preset++)
        for (int v6 = 0; v6 <= 1; v6++)
            for (size_t si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++)
                for (int mode = 0; mode < 4; mode++) {
                    int l3 = v6 ? 40 : 20, plen = sizes[si], len, field, v, ok = 1, real = 0, last = -1;
                    long sum = 0;
                    decide_result r;
                    if (preset == 0) preset0();
                    else setup(0, RAW_SPLIT_DISORDER, RAW_DESYNC_FAKE, 2, 0, 5, 0);
                    /* (i) right, (ii) stale 1500, (iii) 0, (iv) past the capture */
                    field = mode == 0 ? -1 : mode == 1 ? (v6 ? 1460 : 1500) : mode == 2 ? 0
                          : (v6 ? 20 + plen + 100 : l3 + 20 + plen + 100);
                    len = mk_big(v6, plen, field);
                    memcpy(orig, big, (size_t)len);
                    v = decide_packet(&ctx, &out, big, len, v6, 1, 1000, 1000, &r);
                    if (mode == 3) {
                        CHECK(v == DECIDE_PASS && !memcmp(orig, big, (size_t)len));
                        continue;
                    }
                    CHECK(v == DECIDE_SEND && out.replaced && r.kind == PROTO_TLS);
                    CHECK(r.lenmis == ((field < 0 ? len : v6 ? 40 + field : field) != len));
                    memset(seen, 0, (size_t)plen);
                    for (int i = 0; i < out.n; i++) {
                        const uint8_t *p = out.pkt[i];
                        int pl = out.len[i] - l3 - 20, off = (int)(rd32(p + l3 + 4) - 0x10000000u);
                        int iplen = v6 ? 40 + ((p[4] << 8) | p[5]) : (p[2] << 8) | p[3];
                        ok &= iplen == out.len[i];                     /* its own correct IP length */
                        if (out.fake[i]) continue;
                        real++;
                        sum += pl;
                        if (len > TCPDPI_WIRE_MAX) ok &= pl <= TCPDPI_PIECE_MAX;
                        ok &= off >= 0 && off + pl <= plen && !memcmp(p + l3 + 20, orig + l3 + 20 + off, (size_t)pl);
                        for (int k = 0; ok && k < pl; k++) ok &= !seen[off + k]++;
                        last = off;
                    }
                    CHECK(sum == plen);                                /* every byte, once */
                    CHECK(ok);
                    CHECK(last == 0);                                  /* disorder: byte 0 goes last */
                    CHECK(real >= 2);
                    if (preset == 1) CHECK(out.fake[0]);               /* the decoy first */
                    if (!ok || sum != plen)
                        printf("  large: preset %d IPv%d payload %d field mode %d: sum %ld of %d, n %d\n",
                               preset, v6 ? 6 : 4, plen, mode, sum, plen, out.n);
                }
}

/* ---------- 12. 2.2.0 engine fixes ---------- */
/* B2: an IPv4 UDP fragment never enters the DNS path (nor gets voice
 * decoys): the first fragment of a large DNS answer from :53 or from the
 * clean resolver's port is passed unchanged, as is a later fragment whose
 * bytes look like ports. A first fragment of a QUIC Initial is still
 * dropped (the datagram cannot be reassembled without it: the same as
 * dropping the Initial). IPv6 fragments (a Fragment extension header) are
 * not parsed at all: passed. */
static void test_udp_fragments(void) {
    static uint8_t pay[1452], copy[4096];
    decide_result r;
    spec s;
    int len;
    for (int i = 0; i < (int)sizeof(pay); i++) pay[i] = (uint8_t)(i * 13 + 1);
    pay[2] = 0x81; pay[3] = 0x80;                                     /* a DNS answer's flags */
    for (int port = 0; port <= 1; port++) {
        memset(&s, 0, sizeof(s));
        s.proto = 17; s.out = 0; s.sport = port ? 1253 : 53; s.dport = 50000; s.ttl = 60;
        s.mf = 1;                                                     /* first fragment: MF, offset 0 */
        preset0();
        len = mk(&s, pay, (int)sizeof(pay));                          /* 1480 bytes */
        wr16(pkt + 24, 2000);                                         /* UDP length: the whole datagram */
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
        /* the same answer unfragmented: still DNS */
        s.mf = 0;
        len = mk(&s, pay, 100);
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_DNS_IN);
    }
    /* a later fragment (offset 1480) whose first bytes read as port 53 */
    {
        memset(&s, 0, sizeof(s));
        s.proto = 17; s.out = 0; s.sport = 53; s.dport = 50000; s.ttl = 60;
        preset0();
        len = mk(&s, pay, 520);
        wr16(pkt + 6, 185);
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
        s.out = 1; s.sport = 50000; s.dport = 53;                      /* outbound, a question's tail */
        len = mk(&s, pay, 520);
        wr16(pkt + 6, 0x2000 | 185);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS);
    }
    /* outbound first fragment to :53: not a DNS question for dns.c */
    {
        memset(&s, 0, sizeof(s));
        s.proto = 17; s.out = 1; s.sport = 50000; s.dport = 53; s.ttl = 128; s.mf = 1;
        preset0();
        len = mk(&s, pay, 600);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS);
    }
    /* QUIC: the first fragment of an Initial is dropped as before; a later
     * fragment never */
    {
        uint8_t q[1200] = { 0xc3, 0, 0, 0, 1, 8 };
        memset(&s, 0, sizeof(s));
        s.proto = 17; s.out = 1; s.sport = 50000; s.dport = 443; s.ttl = 128; s.mf = 1;
        preset0();
        len = mk(&s, q, 1000);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_DROP);
        len = mk(&s, q, 200);
        wr16(pkt + 6, 0x2000 | 126);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS);
    }
    /* Discord voice decoys never for a fragment */
    {
        uint8_t disc[74] = { 0, 1, 0, 70 };
        memset(&s, 0, sizeof(s));
        s.proto = 17; s.out = 1; s.sport = 50000; s.dport = 50003; s.ttl = 128; s.mf = 1;
        preset0();
        ctx.cfg.udp_fake = 1;
        len = mk(&s, disc, 74);
        out.n = 0;
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS && out.n == 0);
        s.mf = 0;                                                     /* the whole datagram: decoys */
        len = mk(&s, disc, 74);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_SEND && out.n > 0);
    }
    /* the hybrid race on: an inbound first fragment of an answer cannot be
     * judged - dropped (from :53 and from the clean resolver's port); a
     * later fragment, an outbound first fragment and whole answers as
     * without the race */
    for (int port = 0; port <= 1; port++) {
        memset(&s, 0, sizeof(s));
        s.proto = 17; s.out = 0; s.sport = port ? 1253 : 53; s.dport = 50000; s.ttl = 60; s.mf = 1;
        preset0();
        ctx.dns_hybrid = 1;
        len = mk(&s, pay, (int)sizeof(pay));
        wr16(pkt + 24, 2000);
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_DROP);
        ctx.dns_hybrid = 0;                                            /* the same packet, no race */
        len = mk(&s, pay, (int)sizeof(pay));
        wr16(pkt + 24, 2000);
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_PASS);
        ctx.dns_hybrid = 1;
        s.mf = 0;                                                     /* whole: dns.c decides */
        len = mk(&s, pay, 100);
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_DNS_IN && r.l4 == 20);
    }
    {
        preset0();
        ctx.dns_hybrid = 1;
        memset(&s, 0, sizeof(s));
        s.proto = 17; s.out = 0; s.sport = 53; s.dport = 50000; s.ttl = 60;
        len = mk(&s, pay, 520);                                       /* later fragment, "port 53" */
        wr16(pkt + 6, 185);
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
        wr16(pkt + 6, 0x2000 | 185);                                  /* a middle one */
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_PASS);
        s.out = 1; s.sport = 50000; s.dport = 53; s.mf = 1;           /* outbound first fragment to :53 */
        len = mk(&s, pay, 600);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_PASS);
        s.mf = 0;                                                     /* a whole question */
        len = mk(&s, pay, 40);
        CHECK(run(0, 1, len, 1000, &r) == DECIDE_DNS_OUT);
        s.out = 0; s.sport = 5353; s.dport = 5353; s.mf = 1;          /* other ports: passed */
        len = mk(&s, pay, 600);
        CHECK(run(0, 0, len, 1000, &r) == DECIDE_PASS);
    }
    /* IPv6: a DNS answer behind a Fragment header (next header 44) */
    {
        memset(&s, 0, sizeof(s));
        s.v6 = 1; s.proto = 17; s.out = 0; s.sport = 53; s.dport = 50000; s.ttl = 60;
        preset0();
        len = mk(&s, pay, 600);
        pkt[6] = 44;
        memcpy(copy, pkt, (size_t)len);
        CHECK(run(1, 0, len, 1000, &r) == DECIDE_PASS && !memcmp(copy, pkt, (size_t)len));
    }
}

/* B3: with the TLS record split (presets 4 and 9) the client's own alert
 * right after a ClientHello that carried a decoy switches decoys off for the
 * server, as without it; the alert segment is still translated. */
static void test_tlsrec_hurt(void) {
    uint8_t pay[300];
    for (int tlsrec = 0; tlsrec <= 1; tlsrec++) {
        decide_result r;
        spec sa = in_spec(0, 0x12), s = out_spec(0);
        int len, v;
        setup(0, RAW_SPLIT_ON, RAW_DESYNC_FAKE, 0, 1, 4, tlsrec);
        sa.ttl = 50;
        len = mk(&sa, NULL, 0);
        run(0, 0, len, 1000, &r);
        hello(pay, 300, "discord.com");
        len = mk(&s, pay, 300);
        CHECK(run(0, 1, len, 1100, &r) == DECIDE_SEND && out.fake[0]);
        CHECK(!rawscope_nodecoy(REM4, 4, 1150));
        s.seq += 300;                                                   /* right after the ClientHello */
        len = mk(&s, ALERT, 7);
        v = run(0, 1, len, 1200, &r);
        if (tlsrec) CHECK(v == DECIDE_REWRITE && rd32(pkt + 24) == s.seq + TCPDPI_TLSREC_GROWTH);
        else CHECK(v == DECIDE_PASS);
        if (!rawscope_nodecoy(REM4, 4, 1300)) printf("  tlsrec %d: the client's alert did not switch decoys off\n", tlsrec);
        CHECK(rawscope_nodecoy(REM4, 4, 1300));
    }
}

/* The "Reset distance" note: a dropped forged reset reports its sender's
 * estimated distance and, when the hop table has it, the server's; only new
 * pairs, at most DECIDE_RST_NOTES per context. */
static void test_rst_note(void) {
    CHECK(decide_hops_guess(0) == -1);
    CHECK(decide_hops_guess(1) == 63 && decide_hops_guess(60) == 4 && decide_hops_guess(64) == 0);
    CHECK(decide_hops_guess(65) == 63 && decide_hops_guess(120) == 8 && decide_hops_guess(128) == 0);
    CHECK(decide_hops_guess(129) == 126 && decide_hops_guess(250) == 5 && decide_hops_guess(255) == 0);
    for (int v6 = 0; v6 <= 1; v6++) {
        const uint8_t *rem = v6 ? REM6 : REM4;
        int alen = v6 ? 16 : 4, len;
        decide_result r;
        spec f = in_spec(v6, 0x04);
        f.ipid = 3; f.df = 0; f.flow = 0;
        /* preset 0: no SYN-ACK is diverted, the server's distance is unknown */
        preset0();
        rawscope_touch(rem, alen, 1000);
        f.ttl = 60;
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 1000, &r) == DECIDE_DROP && r.rst_note && r.rst_blocker_hops == 4 &&
              r.rst_server_hops == -1);
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 1001, &r) == DECIDE_DROP && !r.rst_note);          /* the same pair again */
        /* a reset that passes (untouched server, real reset) never notes */
        {
            spec g = in_spec(v6, 0x14);
            g.ttl = 61;
            len = mk(&g, NULL, 0);
            CHECK(run(v6, 0, len, 1002, &r) == DECIDE_PASS && !r.rst_note);
        }
        for (int ttl = 59, n = 1; ttl >= 50; ttl--, n++) {
            f.ttl = ttl;
            len = mk(&f, NULL, 0);
            CHECK(run(v6, 0, len, 1003, &r) == DECIDE_DROP);
            CHECK(r.rst_note == (n < DECIDE_RST_NOTES));
            if (r.rst_note) CHECK(r.rst_blocker_hops == 64 - ttl);
        }
        /* the server's distance from its SYN-ACK (--autottl with decoys) */
        setup(0, RAW_SPLIT_DISORDER, RAW_DESYNC_FAKE, 2, 1, 4, 0);
        {
            spec sa = in_spec(v6, 0x12);
            sa.ttl = 50;                                                 /* 14 hops */
            len = mk(&sa, NULL, 0);
            run(v6, 0, len, 1000, &r);
        }
        rawscope_touch(rem, alen, 1000);
        f.ttl = 61;
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 1100, &r) == DECIDE_DROP && r.rst_note && r.rst_blocker_hops == 3 &&
              r.rst_server_hops == 14);
        /* hop limit 0 cannot be estimated, but is still a new pair */
        f.ttl = 0;
        len = mk(&f, NULL, 0);
        CHECK(run(v6, 0, len, 1101, &r) == DECIDE_DROP && r.rst_note && r.rst_blocker_hops == -1);
    }
}

int main(void) {
    test_compose_wiring();
    test_resets();
    test_hops();
    test_exclusion_local();
    test_udp();
    test_tlsrec();
    test_tlsrec_deep();
    test_tlsrec_review();
    test_hurt();
    test_guards();
    test_large();
    test_untouched();
    test_udp_fragments();
    test_tlsrec_hurt();
    test_rst_note();
    if (fails) { printf("%d of %d checks FAILED\n", fails, checks); return 1; }
    printf("decide_test: all %d checks passed\n", checks);
    return 0;
}
