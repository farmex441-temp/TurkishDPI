/* TurkishDPI: the TLS-record-split sequence translation through a connection's
 * close and on four-tuple reuse (tcpdpi_xlate_* with tcpdpi_xlate_fin). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "tcpdpi.h"

static int fails;
#define EXPECT(c, what) do { if (!(c)) { printf("FAIL: %s\n", what); fails++; } } while (0)

/* ---------- the table against a reference model ----------
 * The model is the table as it was before the hash index (a linear scan of
 * the slots): the same entries found, the same answers, the same eviction
 * rule - a new connection frees every entry that is over (silent longer than
 * TCPDPI_XLATE_TTL_MS, or retired after both FINs) and is refused only when
 * TCPDPI_XLATE_CAP live entries remain. */
typedef struct { uint32_t sa, da; uint16_t sp, dp; uint32_t from; int growth; uint64_t t; int used, fins; uint64_t dead_at; } ref_ent;
static ref_ent R[TCPDPI_XLATE_CAP];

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
        if (R[i].used && (now - R[i].t > TCPDPI_XLATE_TTL_MS || (R[i].dead_at && now > R[i].dead_at))) R[i].used = 0;
        if (!R[i].used && fr < 0) fr = i;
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
    if ((int32_t)(*ack - (e->from + (uint32_t)e->growth)) < 0) return 0;
    *ack -= (uint32_t)e->growth;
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
    for (int i = 0; i < TCPDPI_XLATE_CAP; i++) n += R[i].used && now - R[i].t <= TCPDPI_XLATE_TTL_MS;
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
    refused = 0;
    EXPECT(model_run(150000, 64, 4000, TCPDPI_XLATE_TTL_MS / 20000, &clock) == 0, "model: capacity pressure");
    EXPECT(refused > 100, "model: the table was full for a while");
    EXPECT(tcpdpi_xlate_live(clock) == ref_live(clock), "model: live count");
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

    printf(fails ? "%d failures\n" : "all passed\n", fails);
    return fails != 0;
}
