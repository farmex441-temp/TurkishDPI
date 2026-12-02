/* TurkishDPI: the TLS-record-split sequence translation through a connection's
 * close and on four-tuple reuse (tcpdpi_xlate_* with tcpdpi_xlate_fin). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "tcpdpi.h"

static int fails;
#define EXPECT(c, what) do { if (!(c)) { printf("FAIL: %s\n", what); fails++; } } while (0)

/* ---------- the table against a reference model ----------
 * The model is a plain linear scan of the slots (the table before its hash
 * index) with the 2.1.0 rules: the same entries found, the same answers, the
 * same eviction rule - a new connection frees every entry whose connection
 * is closed (retired after both FINs); entries silent longer than
 * TCPDPI_XLATE_TTL_MS only when there is no room otherwise; it is refused
 * only when TCPDPI_XLATE_CAP live entries remain. An acknowledgement inside
 * the inserted bytes maps to where they were inserted (tcpdpi_xlate_map_in). */
typedef struct { uint32_t sa, da; uint16_t sp, dp; uint32_t from; int growth; uint64_t t; int used, fins; uint64_t dead_at; } ref_ent;
static ref_ent R[TCPDPI_XLATE_CAP];
static int evicted;              /* entries the model evicted for room */

static ref_ent *ref_find(uint32_t sa, uint32_t da, uint16_t sp, uint16_t dp) {
    for (int i = 0; i < TCPDPI_XLATE_CAP; i++)
        if (R[i].used && R[i].sa == sa && R[i].da == da && R[i].sp == sp && R[i].dp == dp) return &R[i];
    return NULL;
}
static int ref_begin(uint32_t sa, uint32_t da, uint16_t sp, uint16_t dp, uint32_t at, int growth, uint64_t now) {
    ref_ent *e = ref_find(sa, da, sp, dp);
    int fr = -1;
    if (e) { e->from = at; e->growth = growth; e->t = now; e->fins = 0; e->dead_at = 0; return 1; }
    for (int i = 0; i < TCPDPI_XLATE_CAP; i++) {
        if (R[i].used && R[i].dead_at && now > R[i].dead_at) R[i].used = 0;
        if (!R[i].used && fr < 0) fr = i;
    }
    if (fr < 0) {
        int old = -1;
        for (int i = 0; i < TCPDPI_XLATE_CAP; i++) {
            if (R[i].used && now - R[i].t > TCPDPI_XLATE_TTL_MS) R[i].used = 0;
            if (!R[i].used && fr < 0) fr = i;
        }
        /* still full: of the entries silent longer than TCPDPI_XLATE_EVICT_MS a
         * half-closed one (exactly one FIN) first, then the one silent longest */
        for (int i = 0; fr < 0 && i < TCPDPI_XLATE_CAP; i++) {
            int half = R[i].used && (R[i].fins == 1 || R[i].fins == 2);
            if (!R[i].used || now - R[i].t <= TCPDPI_XLATE_EVICT_MS) continue;
            if (old < 0 || half > (R[old].fins == 1 || R[old].fins == 2) ||
                (half == (R[old].fins == 1 || R[old].fins == 2) && R[i].t < R[old].t)) old = i;
        }
        if (fr < 0 && old >= 0) { R[old].used = 0; fr = old; evicted++; }
    }
    if (fr < 0) return 0;
    memset(&R[fr], 0, sizeof(R[fr]));
    R[fr].sa = sa; R[fr].da = da; R[fr].sp = sp; R[fr].dp = dp; R[fr].from = at; R[fr].growth = growth;
    R[fr].t = now; R[fr].used = 1;
    return 1;
}
static int ref_out(uint32_t sa, uint32_t da, uint16_t sp, uint16_t dp, uint32_t *seq, uint64_t now) {
    ref_ent *e = ref_find(sa, da, sp, dp);
    if (!e) return 0;
    e->t = now;
    if ((int32_t)(*seq - e->from) < 0) return 0;
    *seq += (uint32_t)e->growth;
    return 1;
}
static int ref_in(uint32_t sa, uint32_t da, uint16_t sp, uint16_t dp, uint32_t *ack, uint64_t now) {
    ref_ent *e = ref_find(da, sa, dp, sp);
    if (!e) return 0;
    e->t = now;
    {
        int32_t d = (int32_t)(*ack - e->from);
        if (d <= 0) return 0;
        *ack = d < e->growth ? e->from : *ack - (uint32_t)e->growth;
    }
    return 1;
}
static void ref_end(uint32_t sa, uint32_t da, uint16_t sp, uint16_t dp) {
    ref_ent *e = ref_find(sa, da, sp, dp);
    if (e) e->used = 0;
}
static void ref_fin(uint32_t sa, uint32_t da, uint16_t sp, uint16_t dp, int in, uint64_t now) {
    ref_ent *e = ref_find(sa, da, sp, dp);
    if (!e) return;
    e->fins |= in ? 2 : 1;
    if (e->fins == 3 && !e->dead_at) e->dead_at = now + TCPDPI_XLATE_CLOSE_MS;
}
static int ref_live(uint64_t now) {
    int n = 0;
    for (int i = 0; i < TCPDPI_XLATE_CAP; i++)
        n += R[i].used && now - R[i].t <= TCPDPI_XLATE_TTL_MS && !(R[i].dead_at && now > R[i].dead_at);
    return n;
}

static uint32_t rnd_state = 12345;
static int refused;              /* begins the table refused (full) */
static uint32_t rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return rnd_state >> 8; }

/* ops random operations on tuples from a space of nsa addresses x nports
 * ports; dt the largest clock step. Returns the number of disagreements. */
static int model_run(int ops, int nsa, int nports, uint32_t dt, uint64_t *clock) {
    int bad = 0;
    for (int i = 0; i < ops; i++) {
        uint32_t sa = 0x0A000000u + rnd() % (uint32_t)nsa, da = 0x5DB8D800u + rnd() % 3u;
        uint16_t sp = (uint16_t)(1024 + rnd() % (uint32_t)nports), dp = 443;
        uint32_t v = rnd() * 2654435761u, v2 = v;
        int op = (int)(rnd() % 100), a, b;
        *clock += rnd() % (dt + 1);
        if (op < 15) { a = tcpdpi_xlate_begin(sa, da, sp, dp, v, 5, *clock); b = ref_begin(sa, da, sp, dp, v, 5, *clock); refused += !a; }
        else if (op < 45) { a = tcpdpi_xlate_out(sa, da, sp, dp, &v, *clock); b = ref_out(sa, da, sp, dp, &v2, *clock); }
        else if (op < 75) { a = tcpdpi_xlate_in(da, sa, dp, sp, &v, *clock); b = ref_in(da, sa, dp, sp, &v2, *clock); }
        else if (op < 82) { tcpdpi_xlate_end(sa, da, sp, dp); ref_end(sa, da, sp, dp); a = b = 0; }
        else if (op < 97) { int in = (int)(rnd() & 1); tcpdpi_xlate_fin(sa, da, sp, dp, in, *clock); ref_fin(sa, da, sp, dp, in, *clock); a = b = 0; }
        else { a = tcpdpi_xlate_live(*clock); b = ref_live(*clock); }
        if (a != b || v != v2) {
            if (bad < 5) printf("  model: op %d kind %d: table %d/%u, model %d/%u\n", i, op, a, v, b, v2);
            bad++;
        }
    }
    return bad;
}

static void test_model(void) {
    uint64_t clock = 5000000;
    tcpdpi_xlate_reset();
    memset(R, 0, sizeof(R));
    /* a small tuple space: reuse, removal, refresh, FIN retirement */
    EXPECT(model_run(150000, 4, 300, 3000, &clock) == 0, "model: small tuple space");
    /* a large one under capacity pressure: the table fills, entries age out */
    refused = evicted = 0;
    EXPECT(model_run(150000, 64, 4000, TCPDPI_XLATE_TTL_MS / 20000, &clock) == 0, "model: capacity pressure");
    EXPECT(evicted > 100 && (unsigned long)evicted == tcpdpi_xlate_evicted(), "model: entries silent > 30 min evicted for room");
    EXPECT(tcpdpi_xlate_live(clock) == ref_live(clock), "model: live count");
    /* the same pressure within minutes: nothing is old enough to go, new ones are refused */
    refused = 0;
    EXPECT(model_run(150000, 64, 4000, 20, &clock) == 0, "model: capacity pressure, young entries");
    EXPECT(refused > 100 && tcpdpi_xlate_refused() >= (unsigned long)refused, "model: the table was full for a while");
    /* a full table: every slot taken by a live entry, then the next refused */
    tcpdpi_xlate_reset();
    memset(R, 0, sizeof(R));
    for (uint32_t i = 0; i < TCPDPI_XLATE_CAP; i++) {
        int a = tcpdpi_xlate_begin(0xC0A80000u + i / 7, 0x01010101u * (i % 7 + 1), (uint16_t)(40000 + i), 443, i, 5, clock);
        int b = ref_begin(0xC0A80000u + i / 7, 0x01010101u * (i % 7 + 1), (uint16_t)(40000 + i), 443, i, 5, clock);
        if (a != 1 || b != 1) { EXPECT(0, "model: fill"); break; }
    }
    EXPECT(!tcpdpi_xlate_begin(0x0B000001u, 0x02020202u, 1, 443, 1, 5, clock + 1), "model: full refuses");
    EXPECT(!ref_begin(0x0B000001u, 0x02020202u, 1, 443, 1, 5, clock + 1), "model: full refuses (model)");
    /* both FINs on one of them: after the grace period exactly that one gives way */
    tcpdpi_xlate_fin(0xC0A80000u + 100 / 7, 0x01010101u * (100 % 7 + 1), 40100, 443, 0, clock + 2);
    tcpdpi_xlate_fin(0xC0A80000u + 100 / 7, 0x01010101u * (100 % 7 + 1), 40100, 443, 1, clock + 3);
    EXPECT(!tcpdpi_xlate_begin(0x0B000001u, 0x02020202u, 1, 443, 1, 5, clock + 4), "model: still full in the grace period");
    EXPECT(tcpdpi_xlate_begin(0x0B000001u, 0x02020202u, 1, 443, 1, 5, clock + 4 + TCPDPI_XLATE_CLOSE_MS), "model: the closed one gives way");
    {
        uint32_t s = 10;
        EXPECT(!tcpdpi_xlate_out(0xC0A80000u + 100 / 7, 0x01010101u * (100 % 7 + 1), 40100, 443, &s, clock + 5 + TCPDPI_XLATE_CLOSE_MS),
               "model: the closed one is gone");
        s = 4000; EXPECT(tcpdpi_xlate_out(0xC0A80000u + 4000 / 7, 0x01010101u * (4000 % 7 + 1), 44000, 443, &s, clock) && s == 4005,
                         "model: the others stay");
    }
    /* eviction for room: a half-closed entry silent > 30 min goes before an
     * older entry with no FIN; with none of them old enough, nothing goes */
    tcpdpi_xlate_reset();
    for (uint32_t i = 0; i < TCPDPI_XLATE_CAP; i++)
        tcpdpi_xlate_begin(0xC0A90000u + i, 0x02020202u, 1, 443, 1, 5, i == 7 ? clock - 10 : clock);
    tcpdpi_xlate_fin(0xC0A90000u + 9, 0x02020202u, 1, 443, 1, clock);          /* half-closed, younger */
    EXPECT(!tcpdpi_xlate_begin(0x0B000002u, 0x02020202u, 1, 443, 1, 5, clock + 1), "evict: none old enough");
    EXPECT(tcpdpi_xlate_begin(0x0B000002u, 0x02020202u, 1, 443, 1, 5, clock + TCPDPI_XLATE_EVICT_MS + 5), "evict: room made");
    {   /* (a lookup refreshes an entry's age: looked at only after the evictions) */
        uint32_t s9 = 10, s7 = 10, s8 = 10;
        EXPECT(tcpdpi_xlate_evicted() == 1, "evict: one evicted");
        EXPECT(!tcpdpi_xlate_out(0xC0A90000u + 9, 0x02020202u, 1, 443, &s9, clock + TCPDPI_XLATE_EVICT_MS + 6), "evict: the half-closed one first");
        EXPECT(tcpdpi_xlate_begin(0x0B000003u, 0x02020202u, 1, 443, 1, 5, clock + TCPDPI_XLATE_EVICT_MS + 7), "evict: next room");
        EXPECT(!tcpdpi_xlate_out(0xC0A90000u + 7, 0x02020202u, 1, 443, &s7, clock + TCPDPI_XLATE_EVICT_MS + 8), "evict: then the one silent longest");
        EXPECT(tcpdpi_xlate_out(0xC0A90000u + 8, 0x02020202u, 1, 443, &s8, clock + TCPDPI_XLATE_EVICT_MS + 8), "evict: the others stay");
    }
    tcpdpi_xlate_reset();
}

/* ---------- helpers for whole packets ---------- */
static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t rd32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static unsigned rd16(const uint8_t *p) { return (unsigned)((p[0] << 8) | p[1]); }

/* The TCP checksum of an IPv4 packet (ihl, total len), computed in full. */
static uint16_t full_csum(const uint8_t *p, int ihl, int len) {
    uint32_t s = 0;
    int tl = len - ihl;
    for (int i = 12; i < 20; i += 2) s += rd16(p + i);
    s += 6u + (uint32_t)tl;
    for (int i = 0; i + 1 < tl; i += 2) if (i != 16) s += rd16(p + ihl + i);
    if (tl & 1) s += (uint32_t)p[ihl + tl - 1] << 8;
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    return (uint16_t)~s;
}

/* A random IPv4 + TCP packet into p (IP options, TCP options, odd lengths);
 * returns its length, *ihl. */
static int rnd_packet(uint8_t *p, int *ihl_out) {
    int ihl = 20 + 4 * (int)(rnd() % 11), thl = 20 + 4 * (int)(rnd() % 11);
    int plen = rnd() % 4 ? (int)(rnd() % 4) : (int)(rnd() % 1461);
    int len = ihl + thl + plen;
    for (int i = 0; i < len; i += 3) { uint32_t r = rnd(); p[i] = (uint8_t)r; p[i + 1] = (uint8_t)(r >> 8); p[i + 2] = (uint8_t)(r >> 16); }
    if (rnd() % 8 == 0) memset(p + ihl + thl, rnd() % 2 ? 0xff : 0, (size_t)plen);   /* runs of 0 / 0xff */
    p[0] = (uint8_t)(0x40 | (ihl / 4)); wr16(p + 2, (unsigned)len); p[9] = 6;
    p[ihl + 12] = (uint8_t)((thl / 4) << 4);
    p[ihl + 13] |= 0x10;                                       /* ACK */
    for (int i = ihl + 20; i < ihl + thl; i++) p[i] = 1;      /* NOP options (the SACK walk is tested apart) */
    *ihl_out = ihl;
    return len;
}

/* ---------- incremental checksum = full recomputation ---------- */
static void test_csum(void) {
    static uint8_t p[1600], q[1600];
    long same = 0, zero = 0, ffff_in = 0, cases = 0;
    /* tcpdpi_csum_update for any bytes at any offset, odd lengths included */
    for (int t = 0; t < 200000; t++) {
        int ihl, len = rnd_packet(p, &ihl), tl = len - ihl, off, n;
        uint16_t c0, c1;
        wr16(p + ihl + 16, full_csum(p, ihl, len));
        memcpy(q, p, (size_t)len);
        n = 1 + (int)(rnd() % 12);
        if (n > tl - 18) continue;
        off = 18 + (int)(rnd() % (unsigned)(tl - 18 - n + 1));             /* past the checksum field */
        for (int i = 0; i < n; i++) q[ihl + off + i] = rnd() % 3 ? (uint8_t)rnd() : (uint8_t)(rnd() % 2 ? 0xff : 0);
        c0 = full_csum(q, ihl, len);
        c1 = tcpdpi_csum_update((uint16_t)rd16(p + ihl + 16), off, p + ihl + off, q + ihl + off, n);
        cases++;
        same += c0 == c1;
        zero += c0 == 0;
    }
    EXPECT(same == cases, "csum: arbitrary bytes, incremental == full");
    /* the translated fields: random packets, random insertion points, both
     * directions; the input checksum given as 0x0000 or 0xffff too when it is
     * zero (both verify) */
    same = cases = 0;
    for (int t = 0; t < 400000; t++) {
        int ihl, len = rnd_packet(p, &ihl), r;
        tcpdpi_xlate_split s;
        uint16_t c;
        memset(&s, 0, sizeof(s));
        s.growth = 1 + (int)(rnd() % TCPDPI_TLSREC_GROWTH);
        s.ins = rd32(p + ihl + 4) - (uint32_t)(rnd() % 3000);
        if (rnd() % 2) s.ins = rd32(p + ihl + 8) - (uint32_t)(rnd() % 3000) + 2;
        if (t % 8 < 2) {
            /* make the translated packet's checksum come out 0x0000: the urgent
             * pointer is chosen so that the translated packet sums to 0xffff */
            uint32_t sum;
            wr16(p + ihl + 18, 0);
            memcpy(q, p, (size_t)len);
            if (t % 2) wr32(q + ihl + 4, tcpdpi_xlate_map_out(&s, rd32(p + ihl + 4)));
            else wr32(q + ihl + 8, tcpdpi_xlate_map_in(&s, rd32(p + ihl + 8)));
            sum = (uint16_t)~full_csum(q, ihl, len);
            wr16(p + ihl + 18, (uint16_t)(0xffff - sum));
        }
        c = full_csum(p, ihl, len);
        if (c == 0 && rnd() % 2) { c = 0xffff; ffff_in++; }
        wr16(p + ihl + 16, c);
        r = t % 2 ? tcpdpi_xlate_seq_hdr(&s, p + ihl, 1) : tcpdpi_xlate_ack_hdr(&s, p + ihl, p[ihl + 12] >> 4 << 2, 1);
        if (!r) continue;
        cases++;
        c = full_csum(p, ihl, len);
        same += rd16(p + ihl + 16) == c;
        zero += c == 0;
    }
    EXPECT(same == cases && cases > 250000, "csum: translated seq/ack, incremental == full");
    EXPECT(zero > 0 && ffff_in > 0, "csum: the 0x0000 / 0xffff corner was reached");
    /* csum 0: the field is left alone */
    {
        int ihl, len = rnd_packet(p, &ihl);
        tcpdpi_xlate_split s;
        memset(&s, 0, sizeof(s));
        s.growth = 5; s.ins = rd32(p + ihl + 4) - 10;
        wr16(p + ihl + 16, 0x1234);
        EXPECT(tcpdpi_xlate_seq_hdr(&s, p + ihl, 0) && rd16(p + ihl + 16) == 0x1234, "csum: left to the NIC");
        (void)len;
    }
    printf("  checksum: %ld translated packets, %ld with a 0x0000 result, %ld given as 0xffff\n", cases, zero, ffff_in);
}

/* ---------- the mappings ---------- */
static void test_map(void) {
    for (int t = 0; t < 20000; t++) {
        tcpdpi_xlate_split s;
        uint32_t prev = 0;
        memset(&s, 0, sizeof(s));
        s.ins = t < 10 ? 0xfffffffdu + (uint32_t)t : rnd() * 2654435761u;      /* across the wrap too */
        s.growth = 1 + (int)(rnd() % TCPDPI_TLSREC_GROWTH);
        for (int k = -20; k <= 40; k++) {
            uint32_t c = s.ins + (uint32_t)k, w = s.ins + (uint32_t)k, m = tcpdpi_xlate_map_in(&s, w);
            /* in(out(c)) == c: what the client sent comes back exactly */
            if (tcpdpi_xlate_map_in(&s, tcpdpi_xlate_map_out(&s, c)) != c) { EXPECT(0, "map: in(out(c)) == c"); return; }
            /* never backwards */
            if (k > -20 && (int32_t)(m - prev) < 0) { EXPECT(0, "map: non-decreasing"); return; }
            /* never past what the client sent for that much of the wire: the
             * last client byte taken as acknowledged (m - 1) is on the wire
             * before w */
            if ((int32_t)(tcpdpi_xlate_map_out(&s, m - 1) + 1 - w) > 0) { EXPECT(0, "map: never ahead of the wire"); return; }
            prev = m;
        }
    }
    {
        tcpdpi_xlate_split s;
        memset(&s, 0, sizeof(s));
        s.ins = 1000; s.growth = 5;
        EXPECT(tcpdpi_xlate_map_in(&s, 1000) == 1000 && tcpdpi_xlate_map_in(&s, 1001) == 1000 &&
               tcpdpi_xlate_map_in(&s, 1004) == 1000 && tcpdpi_xlate_map_in(&s, 1005) == 1000 &&
               tcpdpi_xlate_map_in(&s, 1006) == 1001 && tcpdpi_xlate_map_in(&s, 999) == 999, "map: the region");
        EXPECT(tcpdpi_xlate_map_out(&s, 999) == 999 && tcpdpi_xlate_map_out(&s, 1000) == 1005, "map: out");
    }
}

/* ---------- SACK blocks ---------- */
static uint8_t th[60];
/* a TCP header: ack, then the option bytes (padded to a multiple of 4 with EOL) */
static int mkhdr(uint32_t ack, const uint8_t *opt, int olen, uint8_t flags) {
    int thl = 20 + (olen + 3) / 4 * 4;
    memset(th, 0, sizeof(th));
    wr16(th, 443); wr16(th + 2, 50000); wr32(th + 4, 0x7000); wr32(th + 8, ack);
    th[12] = (uint8_t)((thl / 4) << 4); th[13] = flags; wr16(th + 14, 1000);
    memcpy(th + 20, opt, (size_t)olen);
    return thl;
}
static uint8_t *sack_opt(uint8_t *o, int n, const uint32_t *edges) {   /* kind 5, n blocks */
    *o++ = 5; *o++ = (uint8_t)(2 + 8 * n);
    for (int i = 0; i < 2 * n; i++) { wr32(o, edges[i]); o += 4; }
    return o;
}

static void test_sack(void) {
    tcpdpi_xlate_split s;
    uint8_t opt[40], *o;
    int thl;
    memset(&s, 0, sizeof(s));
    s.ins = 1000; s.growth = 5;
    /* timestamps first, then NOP NOP SACK with 4 blocks... 10 + 2 + 34 > 40: 3 blocks */
    {
        uint32_t e[6] = { 990, 1000, 1003, 1100, 2005, 3005 };
        o = opt;
        *o++ = 8; *o++ = 10; memset(o, 0xab, 8); o += 8;            /* timestamps */
        *o++ = 1; *o++ = 1;
        o = sack_opt(o, 3, e);
        thl = mkhdr(4005, opt, (int)(o - opt), 0x10);
        wr16(th + 16, 0x4321);
        EXPECT(tcpdpi_xlate_ack_hdr(&s, th, thl, 0) && rd32(th + 8) == 4000, "sack: ack");
        EXPECT(thl == 60, "sack: a full header");
        EXPECT(rd32(th + 34) == 990 && rd32(th + 38) == 1000, "sack: block below the growth unchanged");
        EXPECT(rd32(th + 42) == 1000 && rd32(th + 46) == 1095, "sack: block from inside the inserted bytes");
        EXPECT(rd32(th + 50) == 2000 && rd32(th + 54) == 3000, "sack: block above shifted");
        EXPECT(th[20] == 8 && th[21] == 10 && th[22] == 0xab && th[29] == 0xab && th[30] == 1 && th[32] == 5 &&
               th[33] == 26, "sack: other options untouched");
        EXPECT(rd16(th + 16) == 0x4321, "sack: csum 0 leaves the field");
    }
    /* 4 blocks (the most a 60-byte header holds); two of them held only
     * inserted bytes ([1001,1004) and [1000,1005) on the wire): removed */
    {
        uint32_t e[8] = { 1001, 1004, 1006, 1010, 1000, 1005, 5005, 6005 };
        int ok = 1;
        o = opt; *o++ = 1; *o++ = 1;
        o = sack_opt(o, 4, e);
        thl = mkhdr(1000, opt, (int)(o - opt), 0x10);
        EXPECT(thl == 56, "sack: 4 blocks fit");
        EXPECT(tcpdpi_xlate_ack_hdr(&s, th, thl, 0), "sack: changed");
        EXPECT(rd32(th + 8) == 1000, "sack: ack at ins unchanged");
        EXPECT(th[20] == 1 && th[21] == 1 && th[22] == 5 && th[23] == 18, "sack: two blocks removed, option shrunk");
        EXPECT(rd32(th + 24) == 1001 && rd32(th + 28) == 1005, "sack: [1006,1010) -> [1001,1005)");
        EXPECT(rd32(th + 32) == 5000 && rd32(th + 36) == 6000, "sack: [5005,6005) -> [5000,6000)");
        for (int i = 40; i < 56; i++) ok &= th[i] == 1;
        EXPECT(ok, "sack: NOPs where the removed blocks were");
    }
    /* every block only inserted bytes: the whole option becomes NOPs */
    {
        uint32_t e[2] = { 1000, 1005 };
        int ok = 1;
        o = opt; *o++ = 1; *o++ = 1;
        o = sack_opt(o, 1, e);
        thl = mkhdr(1000, opt, (int)(o - opt), 0x10);
        EXPECT(tcpdpi_xlate_ack_hdr(&s, th, thl, 0), "sack: whole option");
        for (int i = 20; i < 32; i++) ok &= th[i] == 1;
        EXPECT(ok, "sack: whole option NOPs");
    }
    /* across the 32-bit wrap */
    {
        tcpdpi_xlate_split w = s;
        uint32_t e[4] = { 0xfffffff0u, 0xfffffffeu, 0xffffffffu, 0x00000010u };
        w.ins = 0xfffffff8u;
        o = opt; *o++ = 1; *o++ = 1;
        o = sack_opt(o, 2, e);
        thl = mkhdr(0x20, opt, (int)(o - opt), 0x10);
        EXPECT(tcpdpi_xlate_ack_hdr(&w, th, thl, 0) && rd32(th + 8) == 0x1b, "sack wrap: ack");
        EXPECT(rd32(th + 24) == 0xfffffff0u && rd32(th + 28) == 0xfffffff9u, "sack wrap: block 1");
        EXPECT(rd32(th + 32) == 0xfffffffau && rd32(th + 36) == 0x0000000bu, "sack wrap: block 2");
    }
    /* malformed: a SACK length that is not 2 + 8n, an option running past the
     * header, a zero length, the end of options: nothing after is touched */
    {
        static const uint8_t bad[][12] = {
            { 5, 9, 0, 0, 0x13, 0x88, 0, 0, 0x17, 0x70, 1, 1 },          /* length 9: mid-block */
            { 1, 1, 5, 12, 0, 0, 0x13, 0x88, 0, 0, 0x17, 0x70 },          /* past the header */
            { 3, 0, 5, 10, 0, 0, 0x13, 0x88, 0, 0, 0x17, 0x70 },          /* zero length, then SACK */
            { 0, 1, 5, 10, 0, 0, 0x13, 0x88, 0, 0, 0x17, 0x70 },          /* end of options first */
            { 5, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 },                        /* no blocks */
        };
        for (size_t k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
            uint8_t before[60];
            thl = mkhdr(900, bad[k], 12, 0x10);
            memcpy(before, th, sizeof(before));
            EXPECT(!tcpdpi_xlate_ack_hdr(&s, th, thl, 1) && !memcmp(before, th, sizeof(th)), "sack: malformed left alone");
        }
    }
    /* no ACK flag: nothing (a bare RST, a SYN) */
    {
        uint32_t e[2] = { 2005, 3005 };
        o = sack_opt(opt, 1, e);
        thl = mkhdr(4005, opt, (int)(o - opt), 0x04);
        EXPECT(!tcpdpi_xlate_ack_hdr(&s, th, thl, 1) && rd32(th + 8) == 4005, "sack: no ACK, no change");
    }
    /* hostile option bytes: never out of the header, checksum always the full one */
    {
        static uint8_t p[120];
        long bad = 0;
        for (int t = 0; t < 200000; t++) {
            int thl2 = 20 + 4 * (int)(rnd() % 11);
            tcpdpi_xlate_split h;
            memset(&h, 0, sizeof(h));
            h.growth = 1 + (int)(rnd() % 5);
            for (int i = 0; i < 20 + thl2; i++) p[i] = (uint8_t)rnd();
            p[0] = 0x45; wr16(p + 2, (unsigned)(20 + thl2)); p[9] = 6;
            p[32] = (uint8_t)((thl2 / 4) << 4); p[33] |= 0x10;
            for (int i = 40; i < 20 + thl2; i++) {                 /* mostly plausible options */
                int r = (int)(rnd() % 10);
                if (r < 2) p[i] = 1;
                else if (r < 5 && i + 1 < 20 + thl2) { p[i] = 5; p[i + 1] = (uint8_t)(rnd() % 3 ? 2 + 8 * (rnd() % 5) : rnd() % 50); i++; }
            }
            h.ins = rd32(p + 28) - (uint32_t)(rnd() % 20);
            wr16(p + 36, full_csum(p, 20, 20 + thl2));
            tcpdpi_xlate_ack_hdr(&h, p + 20, thl2, 1);
            bad += rd16(p + 36) != full_csum(p, 20, 20 + thl2);
        }
        EXPECT(bad == 0, "sack: hostile options, checksum right");
    }
}

/* ---------- lifetime ---------- */
static void test_lifetime(void) {
    const uint32_t sa = 0x0A000002, da = 0x5DB8D823;
    uint32_t s;
    const uint64_t T = 9000000;
    tcpdpi_xlate_reset();
    EXPECT(tcpdpi_xlate_begin(sa, da, 40000, 443, 1000, 5, T), "life: begin");
    /* a reset from the server: the translation goes on for a while */
    tcpdpi_xlate_flags(sa, da, 40000, 443, 1, 0x14, T + 1);
    s = 2000; EXPECT(tcpdpi_xlate_out(sa, da, 40000, 443, &s, T + 2) && s == 2005, "life: translated after a reset");
    EXPECT(tcpdpi_xlate_live(T + 2) == 1, "life: live in the grace period");
    /* the client ignored it (RFC 5961) and goes on: kept */
    tcpdpi_xlate_flags(sa, da, 40000, 443, 0, 0x10, T + 3);
    EXPECT(tcpdpi_xlate_begin(sa, da, 40001, 443, 1, 5, T + 10 + TCPDPI_XLATE_RST_MS), "life: other begins");
    s = 2000; EXPECT(tcpdpi_xlate_out(sa, da, 40000, 443, &s, T + 11 + TCPDPI_XLATE_RST_MS) && s == 2005,
                     "life: kept, the client went on after the reset");
    /* a reset the client sent: retired after the grace period */
    tcpdpi_xlate_flags(sa, da, 40000, 443, 0, 0x04, T + 20 + TCPDPI_XLATE_RST_MS);
    tcpdpi_xlate_flags(sa, da, 40000, 443, 1, 0x10, T + 21 + TCPDPI_XLATE_RST_MS);   /* the server's late ACK */
    EXPECT(tcpdpi_xlate_live(T + 22 + TCPDPI_XLATE_RST_MS) == 2, "life: still there in the grace period");
    EXPECT(tcpdpi_xlate_begin(sa, da, 40002, 443, 1, 5, T + 30 + 2 * TCPDPI_XLATE_RST_MS), "life: third begins");
    s = 2000; EXPECT(!tcpdpi_xlate_out(sa, da, 40000, 443, &s, T + 31 + 2 * TCPDPI_XLATE_RST_MS), "life: reset one retired");
    /* an idle connection keeps its entry past the TTL while there is room */
    tcpdpi_xlate_reset();
    EXPECT(tcpdpi_xlate_begin(sa, da, 40000, 443, 1000, 5, T), "life: idle begin");
    EXPECT(tcpdpi_xlate_begin(sa, da, 40001, 443, 1000, 5, T + TCPDPI_XLATE_TTL_MS + 1000), "life: later begin");
    s = 2000; EXPECT(tcpdpi_xlate_out(sa, da, 40000, 443, &s, T + TCPDPI_XLATE_TTL_MS + 2000) && s == 2005,
                     "life: idle past the TTL, still translated");
    tcpdpi_xlate_reset();
}

int main(void) {
    test_model();
    const uint32_t sa = 0x0A000001, da = 0x5DB8D822;
    const uint16_t sp = 50000, dp = 443;
    const uint64_t T = 1000000;
    uint32_t s, a;

    tcpdpi_xlate_reset();
    EXPECT(tcpdpi_xlate_begin(sa, da, sp, dp, 1000, 5, T), "begin");

    /* client closes first: its FIN is shifted, and so must be everything after */
    tcpdpi_xlate_fin(sa, da, sp, dp, 0, T + 10);
    s = 3000; EXPECT(tcpdpi_xlate_out(sa, da, sp, dp, &s, T + 10) && s == 3005, "FIN shifted");
    a = 3006; EXPECT(tcpdpi_xlate_in(da, sa, dp, sp, &a, T + 20) && a == 3001, "ACK of FIN brought back");
    tcpdpi_xlate_fin(sa, da, sp, dp, 1, T + 20);                  /* the server's FIN */
    s = 3001; EXPECT(tcpdpi_xlate_out(sa, da, sp, dp, &s, T + 30) && s == 3006, "last ACK still shifted");

    /* retired only after the grace period: a later begin reclaims the slot */
    EXPECT(tcpdpi_xlate_live(T + 40) == 1, "still remembered after both FINs");
    EXPECT(tcpdpi_xlate_begin(0x0A000001, 0x01010101, 1, 443, 7, 5, T + 20 + TCPDPI_XLATE_CLOSE_MS + 1),
           "other connection begins");
    s = 3001; EXPECT(!tcpdpi_xlate_out(sa, da, sp, dp, &s, T + 70000) && s == 3001, "closed one forgotten");

    /* a reset ends it at once; a new SYN on the same tuple clears it */
    EXPECT(tcpdpi_xlate_begin(sa, da, sp, dp, 1000, 5, T), "begin again");
    tcpdpi_xlate_end(sa, da, sp, dp);
    s = 5000; EXPECT(!tcpdpi_xlate_out(sa, da, sp, dp, &s, T) && s == 5000, "reset ends it");

    /* many entries, one removed from the middle: the others are still found */
    tcpdpi_xlate_reset();
    for (uint16_t i = 0; i < 50; i++) EXPECT(tcpdpi_xlate_begin(sa, da, (uint16_t)(1000 + i), dp, 100, 5, T), "fill");
    tcpdpi_xlate_end(sa, da, 1025, dp);
    s = 200; EXPECT(tcpdpi_xlate_out(sa, da, 1049, dp, &s, T) && s == 205, "last entry found");
    s = 200; EXPECT(tcpdpi_xlate_out(sa, da, 1000, dp, &s, T) && s == 205, "first entry found");
    s = 200; EXPECT(!tcpdpi_xlate_out(sa, da, 1025, dp, &s, T), "removed entry gone");
    EXPECT(tcpdpi_xlate_live(T) == 49, "49 live");
    EXPECT(tcpdpi_xlate_begin(sa, da, 2000, dp, 100, 5, T), "slot reused");
    EXPECT(tcpdpi_xlate_live(T) == 50, "50 live");

    test_csum();
    test_map();
    test_sack();
    test_lifetime();
    printf(fails ? "%d failures\n" : "all passed\n", fails);
    return fails != 0;
}
