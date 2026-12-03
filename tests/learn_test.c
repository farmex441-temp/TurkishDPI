/* MSVC: /Isrc/app tests/learn_test.c src/app/learn.c */
/*
 * TurkishDPI: per-network learning (src/app/learn.c) - stored records, ageing,
 * the preset order, network sections, the network id. Pure C, no Windows
 * headers: also built on Linux under ASan/UBSan. Scores are compared as
 * integers (learn_score_q): no floating-point equality anywhere.
 *
 *   gcc -O2 -Wall -Wextra -Isrc/app tests/learn_test.c src/app/learn.c -o build/learn_test
 */
#include "learn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

#define TODAY 20406   /* 2025-11-14; any day works */
#define HALF (LEARN_SCORE_ONE / 2)

static learn_rec_t rec(int t, int o, int ms, int day) {
    learn_rec_t r;
    memset(&r, 0, sizeof(r));
    r.trials = t; r.ok = o; r.ms = ms; r.day = day;   /* exact counts: from t/o */
    return r;
}

static int sane(const learn_rec_t *r) {
    return r->trials >= 0 && r->trials <= LEARN_MAX_TRIALS && r->ok >= 0 && r->ok <= r->trials &&
           r->ms >= 0 && r->ms <= LEARN_MAX_MS && r->day >= 0 && r->day <= LEARN_MAX_DAY &&
           r->o100 >= 0 && r->o100 <= r->t100 && r->t100 <= LEARN_MAX_TRIALS * 100 &&
           (r->trials == 0) == (r->t100 == 0) && (r->ok > 0 || r->o100 == 0);
}

static int score_ok(long s) { return s > 0 && s < LEARN_SCORE_ONE; }

static int is_perm(const int *o, int n) {
    int seen[LEARN_MAX_PRESETS] = { 0 };
    for (int i = 0; i < n; i++) {
        if (o[i] < 0 || o[i] >= n || seen[o[i]]) return 0;
        seen[o[i]] = 1;
    }
    return 1;
}

static unsigned long long rs = 88172645463325252ull;
static unsigned rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs >> 33); }
static int chance(int permille) { return (int)(rnd() % 1000) < permille; }

/* ---- 1. stored values: v2.0.2 compatibility, damaged values ----------------- */

static void test_parse_compat(void) {
    learn_rec_t r;
    wchar_t out[LEARN_VALUE_CAP];
    CHECK(learn_parse(L"12,10,150", &r) == 1);
    CHECK(r.trials == 12 && r.ok == 10 && r.ms == 150 && r.day == LEARN_DAY_NONE);
    CHECK(r.t100 == 1200 && r.o100 == 1000);
    CHECK(learn_parse(L"20,0,0", &r) == 1 && r.trials == 20 && r.ok == 0 && r.t100 == 2000 && r.o100 == 0);
    CHECK(learn_parse(L"", &r) == 0 && r.trials == 0 && r.ok == 0);
    CHECK(learn_parse(NULL, &r) == 0 && r.trials == 0);
    /* the full format round-trips unchanged (no rewrite) */
    CHECK(learn_parse(L"7,6,140,20400,650,560", &r) == 1 && r.trials == 7 && r.ok == 6 && r.ms == 140 &&
          r.day == 20400 && r.t100 == 650 && r.o100 == 560);
    CHECK(learn_format(&r, out, LEARN_VALUE_CAP) > 0 && !wcscmp(out, L"7,6,140,20400,650,560"));
    /* aged to (almost) nothing: still "tried" and "worked" for v2.0.2 */
    CHECK(learn_parse(L"1,1,150,20000,1,0", &r) == 1 && r.trials == 1 && r.ok == 1 && r.t100 == 1 && r.o100 == 0);
    /* exact counts that do not match the whole ones: rebuilt from those */
    CHECK(learn_parse(L"7,6,140,20400,1500,600", &r) == 1 && r.t100 == 700 && r.o100 == 600);
    CHECK(learn_parse(L"7,0,140,20400,700,100", &r) == 1 && r.t100 == 700 && r.o100 == 0);
    CHECK(learn_parse(L"7,6,140,20400,0,0", &r) == 1 && r.t100 == 700);
    /* the 4-field form of the first 2.1 draft: read, exact counts rebuilt */
    CHECK(learn_parse(L"7,6,140,20400", &r) == 1 && r.t100 == 700 && r.o100 == 600 && r.day == 20400);
    /* a later version's extra fields: a record, but flagged (not rewritten on load) */
    CHECK(learn_parse(L"7,6,140,20400,700,600,99,abc", &r) == 2 && r.trials == 7 && r.t100 == 700);
    /* not a decimal list: never tried (the caller leaves the key alone) */
    CHECK(learn_parse(L"1,2,3,", &r) == 0 && r.trials == 0);
    CHECK(learn_parse(L"3,3,150.5", &r) == 0 && r.trials == 0);
    /* an old value upgraded on load: today's day, exact counts written out */
    learn_parse(L"12,10,150", &r);
    learn_fix_loaded(&r, TODAY);
    learn_format(&r, out, LEARN_VALUE_CAP);
    CHECK(!wcscmp(out, L"12,10,150,20406,1200,1000"));
    /* a day in the future (clock was set back): today, so it is rewritten */
    learn_parse(L"3,3,150,25000,300,300", &r);
    learn_fix_loaded(&r, TODAY);
    CHECK(r.day == TODAY);
    learn_parse(L"3,3,150,20400,300,300", &r);
    learn_fix_loaded(&r, TODAY);
    CHECK(r.day == 20400);                         /* a past day stays */
    /* nothing learned: "" */
    r = rec(0, 0, 0, TODAY);
    CHECK(learn_format(&r, out, LEARN_VALUE_CAP) == 0 && out[0] == 0);
    /* too small a buffer: empty, no overflow */
    r = rec(12, 10, 150, TODAY);
    CHECK(learn_format(&r, out, 8) == 0 && out[0] == 0);
}

static void test_parse_damaged(void) {
    static const wchar_t *bad[] = {
        L"-5,3,100", L"-2,0,0", L"5,9,100", L"99999999999999999999,1,1", L"abc", L"12,",
        L"12,x,3", L"1,1,999999999", L"4294967297,4294967297,1", L"  ", L",,,", L"+5,1,1",
        L"12,10,150,9999999", L"12,10,-1,5", L"2147483647,2147483647,2147483647,2147483647",
        L"0,5,10", L"3,3,3,-20000", L"1e5,1,1", L"0x10,1,1", L"5,5,5 trailing", L"\x00e7,1,1",
        L"5,5,5,5,99999999999,5", L"5,5,5,5,500,9999", L"5,5,5,5,2147483648,1", L"1,1,1,1,1,1,1,1,1",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        learn_rec_t r;
        int order[2];
        learn_rec_t two[2];
        learn_parse(bad[i], &r);
        CHECK(sane(&r));
        CHECK(score_ok(learn_score_q(&r, TODAY)));
        two[0] = r; two[1] = rec(1, 1, 150, TODAY);
        learn_order(two, 2, TODAY, 0, order);
        CHECK(is_perm(order, 2));
        for (int k = 0; k < 30; k++) learn_update(&r, k & 1, 2000000000, TODAY + k * 3);
        CHECK(sane(&r));
    }
    {   /* ok > trials must not rank above a perfect record */
        learn_rec_t r[2];
        int order[2];
        learn_parse(L"1,9,100", &r[1]);
        r[0] = rec(20, 20, 100, TODAY);
        learn_order(r, 2, TODAY, -1, order);
        CHECK(order[0] == 0);
        CHECK(learn_score_q(&r[1], TODAY) <= learn_score_q(&r[0], TODAY));
    }
    {   /* a huge count keeps its ratio when saturated */
        learn_rec_t r;
        learn_parse(L"40,30,100", &r);
        CHECK(r.trials == LEARN_MAX_TRIALS && r.ok == 15 && r.t100 == 2000 && r.o100 == 1500);
        learn_parse(L"999999999999,999999999999,100", &r);
        CHECK(r.trials == LEARN_MAX_TRIALS && r.ok == LEARN_MAX_TRIALS);
    }
    {   /* negative or non-numeric: never tried */
        learn_rec_t r;
        CHECK(learn_parse(L"-2,0,0", &r) == 0 && r.trials == 0);
        CHECK(learn_parse(L"abc", &r) == 0 && r.trials == 0);
        CHECK(learn_parse(L"12,10,-1,5", &r) == 0 && r.trials == 0);
    }
    {   /* a stored speed too large to blend without overflow */
        learn_rec_t r;
        learn_parse(L"1,1,2147483647", &r);
        learn_update(&r, 1, 200, TODAY);
        CHECK(r.ms > 0 && r.ms <= LEARN_MAX_MS);
    }
    {   /* a hand-filled record with nonsense is still made safe */
        learn_rec_t r = rec(5, 3, 100, TODAY);
        r.t100 = 99999; r.o100 = -7;
        learn_update(&r, 1, 0, TODAY);
        CHECK(sane(&r));
    }
}

static void test_parse_fuzz(void) {
    static const wchar_t alpha[] = L"0123456789,,,,--x 99999991";
    for (int c = 0; c < 60000; c++) {
        wchar_t s[64], out[LEARN_VALUE_CAP];
        int len = (int)(rnd() % 50);
        learn_rec_t r, r2;
        for (int i = 0; i < len; i++) s[i] = alpha[rnd() % (sizeof(alpha) / sizeof(wchar_t) - 1)];
        s[len] = 0;
        learn_parse(s, &r);
        if (!sane(&r)) { CHECK(sane(&r)); printf("  input \"%ls\"\n", s); break; }
        CHECK(score_ok(learn_score_q(&r, TODAY + (int)(rnd() % 400) - 200)));
        /* what is written reads back as the same record */
        if (learn_format(&r, out, LEARN_VALUE_CAP) > 0) {
            CHECK(learn_parse(out, &r2) == 1);
            CHECK(r2.trials == r.trials && r2.ok == r.ok && r2.ms == r.ms && r2.day == r.day &&
                  r2.t100 == r.t100 && r2.o100 == r.o100);
        }
    }
}

/* ---- 2. ageing ------------------------------------------------------------- */

static void test_ageing_basic(void) {
    learn_rec_t good = rec(20, 20, 150, TODAY), bad = rec(20, 0, 0, TODAY);
    long pg = LEARN_SCORE_ONE, pb = 0;
    /* monotonic and bounded: a success fades towards 0.5 from above, a failure
     * from below, never crossing it; same input, same output */
    for (int age = 0; age <= 400; age++) {
        long g = learn_score_q(&good, TODAY + age), b = learn_score_q(&bad, TODAY + age);
        CHECK(g <= pg && g >= HALF && g < LEARN_SCORE_ONE);
        CHECK(b >= pb && b <= HALF && b > 0);
        CHECK(g == learn_score_q(&good, TODAY + age));
        pg = g; pb = b;
    }
    /* weighs half after one half-life: (0 + 1) / (10 + 2) */
    {
        learn_rec_t a = rec(20, 0, 0, TODAY);
        CHECK(learn_score_q(&a, TODAY + LEARN_HALF_LIFE) == LEARN_SCORE_ONE / 12);
    }
    /* an old failure streak is back among the never-tried presets in time */
    {
        learn_rec_t r[2];
        int order[2];
        r[0] = rec(20, 0, 0, TODAY);
        r[1] = rec(0, 0, 0, 0);
        learn_order(r, 2, TODAY + 1, -1, order);
        CHECK(order[0] == 1);
        learn_order(r, 2, TODAY + 90, -1, order);
        CHECK(order[0] == 0);          /* hand-tuned order again */
    }
    /* an old success no longer outranks a fresh, equally fast record */
    {
        learn_rec_t r[2];
        int order[2];
        r[0] = rec(20, 20, 150, TODAY - 60);
        r[1] = rec(3, 3, 150, TODAY);
        learn_order(r, 2, TODAY, -1, order);
        CHECK(order[0] == 1);
    }
    /* updating ages first: 20/20 four weeks old weighs 5/5, then the failure */
    {
        learn_rec_t r = rec(20, 20, 150, TODAY);
        learn_update(&r, 0, 0, TODAY + 28);
        CHECK(r.t100 == 600 && r.o100 == 500 && r.trials == 6 && r.ok == 5 && r.day == TODAY + 28 && r.ms == 150);
    }
    /* the reviewer's cases: ageing never erases a failure */
    {
        learn_rec_t r = rec(11, 10, 150, TODAY);
        learn_rec_t perfect = rec(10, 10, 150, TODAY);
        learn_age(&r, TODAY + 1);
        learn_age(&perfect, TODAY + 1);
        CHECK(r.t100 - r.o100 >= 90 && learn_score_q(&r, TODAY + 1) < learn_score_q(&perfect, TODAY + 1));
        CHECK(r.trials - r.ok >= 1);                    /* also in the v2.0.2 fields */
        r = rec(4, 3, 150, TODAY);
        learn_age(&r, TODAY + 3);
        CHECK(r.t100 - r.o100 >= 80 && r.o100 < r.t100 && r.trials - r.ok >= 1);
        r = rec(19, 18, 150, TODAY);
        learn_age(&r, TODAY + 3);
        CHECK(r.t100 - r.o100 >= 80 && r.o100 < r.t100 && r.trials - r.ok >= 1);
        /* every small record, every age: the whole fields keep a failure as
         * long as at least half a failure is left */
        for (int t = 1; t <= 20; t++)
            for (int o = 0; o < t; o++)
                for (int age = 0; age < 300; age++) {
                    learn_rec_t a = rec(t, o, 100, TODAY);
                    learn_age(&a, TODAY + age);
                    CHECK(sane(&a));
                    if (a.t100 - a.o100 >= 50) CHECK(a.trials - a.ok >= 1);
                }
    }
    /* ageing alone: nothing grows, the ratio stays (to the 1/100 rounding) */
    for (int c = 0; c < 20000; c++) {
        learn_rec_t r = rec(0, 0, 0, 0), a;
        int t = 1 + (int)(rnd() % 2000), o = (int)(rnd() % (unsigned)(t + 1)), age = (int)(rnd() % 120);
        r.trials = (t + 50) / 100 < 1 ? 1 : (t + 50) / 100;
        r.ok = o ? 1 : 0;
        r.t100 = t; r.o100 = r.ok ? o : 0; r.day = TODAY;
        a = r;
        learn_age(&a, TODAY + age);
        CHECK(sane(&a));
        CHECK(a.t100 <= r.t100 && a.o100 <= r.o100 && a.t100 - a.o100 <= r.t100 - r.o100);
        CHECK(a.trials >= 1 && (a.ok > 0) == (r.ok > 0));
        if (a.t100 >= 100) {   /* |o'/t' - o/t| within the rounding of two counts */
            long long d = (long long)a.o100 * r.t100 - (long long)r.o100 * a.t100;
            if (d < 0) d = -d;
            CHECK(d * 100 <= (long long)a.t100 * r.t100 * 2);
        }
    }
    /* a record without a day (v2.0.x) or from the future counts as today's */
    {
        learn_rec_t a = rec(10, 10, 150, LEARN_DAY_NONE), b = rec(10, 10, 150, TODAY + 50),
                    c = rec(10, 10, 150, TODAY);
        CHECK(learn_score_q(&a, TODAY) == learn_score_q(&c, TODAY));
        CHECK(learn_score_q(&b, TODAY) == learn_score_q(&c, TODAY));
        learn_update(&a, 1, 0, TODAY);
        CHECK(a.trials == 11 && a.ok == 11 && a.day == TODAY);
    }
    /* the history cap still halves */
    {
        learn_rec_t r = rec(20, 15, 150, TODAY);
        learn_update(&r, 1, 0, TODAY);
        CHECK(r.trials == 11 && r.ok == 8 && r.t100 == 1100 && r.o100 == 850);
    }
}

/* Repeated age-then-add with a stationary success rate: the long-run score
 * stays near the Laplace estimate (p n + 1) / (n + 2) for the record's own
 * effective number of results n. */
static void test_ageing_longrun(void) {
    static const int ps[] = { 0, 100, 500, 900, 1000 };   /* permille */
    static const int per_day[] = { 1, 4, 0 };             /* 0 = one a week */
    for (int c = 0; c < 3; c++)
        for (int k = 0; k < 5; k++) {
            learn_rec_t r = rec(0, 0, 0, 0);
            long long sum = 0, sum_n = 0;
            int samples = 0;
            for (int d = 0; d < 3 * 365; d++) {
                int m = per_day[c] ? per_day[c] : (d % 7 == 0);
                for (int i = 0; i < m; i++) learn_update(&r, chance(ps[k]), 150, TODAY + d);
                if (d >= 365 && m) {
                    sum += learn_score_q(&r, TODAY + d);
                    sum_n += r.t100;
                    samples++;
                }
            }
            {
                long mean = (long)(sum / samples);
                long long n100 = sum_n / samples;                 /* effective results * 100 */
                long lap = (long)(((long long)ps[k] * n100 / 1000 + 100) * LEARN_SCORE_ONE / (n100 + 200));
                long tol = 40000;                                 /* 0.04 (measured: <= 0.027) */
                printf("  long run: p=%4d/1000, %s: mean score %6ld, Laplace %6ld (n = %lld/100)\n",
                       ps[k], per_day[c] == 1 ? "1/day " : per_day[c] == 4 ? "4/day " : "1/week",
                       mean, lap, n100);
                CHECK(labs(mean - lap) <= tol);
                /* and never far from the truth itself (prior pull with n >= ~3) */
                CHECK(labs(mean - ps[k] * 1000L) <= 200000);
            }
        }
}

static int days_until(learn_rec_t r, int ok, int per_day, int below) {
    for (int d = 1; d <= 365; d++) {
        long s;
        for (int i = 0; i < per_day; i++) learn_update(&r, ok, 150, TODAY + d);
        s = learn_score_q(&r, TODAY + d);
        if (below ? s < HALF : s > HALF) return d;
    }
    return 999;
}

static void test_ageing_change(void) {
    /* a preset that starts failing every day falls below 0.5 within 10 days
     * (one result a day) or 3 days (four a day); one that recovers climbs
     * above 0.5 as fast */
    CHECK(days_until(rec(20, 20, 150, TODAY), 0, 1, 1) <= 10);
    CHECK(days_until(rec(10, 10, 150, TODAY), 0, 1, 1) <= 10);
    CHECK(days_until(rec(20, 20, 150, TODAY), 0, 4, 1) <= 3);
    CHECK(days_until(rec(20, 0, 0, TODAY), 1, 1, 0) <= 10);
    CHECK(days_until(rec(20, 0, 0, TODAY), 1, 4, 0) <= 3);
    /* the reviewer's daily-failure case no longer sticks at 11/10 */
    {
        learn_rec_t r = rec(10, 10, 150, TODAY);
        for (int d = 1; d <= 60; d++) learn_update(&r, 0, 0, TODAY + d);
        CHECK(learn_score_q(&r, TODAY + 60) < 150000 && r.ok >= 1);
    }
}

/* ---- 3. "known" means "ever tried here" -------------------------------------- */

static void test_known(void) {
    learn_rec_t r = rec(1, 0, 0, TODAY);
    learn_rec_t rr[3];
    CHECK(learn_known(&r, TODAY + 1000));                   /* never fades */
    learn_age(&r, TODAY + 1000);
    CHECK(learn_known(&r, TODAY + 1000) && r.trials == 1 && r.t100 >= 1);
    {
        wchar_t out[LEARN_VALUE_CAP];
        learn_rec_t back;
        learn_format(&r, out, LEARN_VALUE_CAP);
        CHECK(learn_parse(out, &back) == 1 && learn_known(&back, TODAY + 1000));
    }
    CHECK(learn_known(&(learn_rec_t){ 3, 1, 0, 0, 0, 0 }, TODAY));   /* v2.0.2 record without a day */
    /* every record aged to no weight: best is still the best tried one that worked */
    rr[0] = rec(20, 0, 0, TODAY - 2000);
    rr[1] = rec(20, 20, 300, TODAY - 2000);
    rr[2] = rec(20, 20, 150, TODAY - 2000);
    CHECK(learn_count_known(rr, 3, TODAY) == 3);
    CHECK(learn_best(rr, 3, TODAY, -1) == 2);
    CHECK(learn_best(rr, 3, TODAY, 1) == 2);                /* in use, but 150 ms is >20% faster */
    rr[1].ms = 160;
    CHECK(learn_best(rr, 3, TODAY, 1) == 1);                /* in use and not clearly beaten */
    rr[1].ms = 300;
    for (int i = 0; i < 3; i++) learn_age(&rr[i], TODAY);
    CHECK(learn_count_known(rr, 3, TODAY) == 3 && learn_best(rr, 3, TODAY, -1) == 2);
    /* never worked anywhere: -1 */
    rr[1] = rec(5, 0, 0, TODAY);
    rr[2] = rec(5, 0, 0, TODAY);
    CHECK(learn_best(rr, 3, TODAY, -1) == -1);
}

/* ---- 4. speed-aware order, incumbent ------------------------------------------- */

static void test_order_speed(void) {
    int order[10];
    learn_rec_t r[10];
    /* new network: hand-tuned order */
    for (int i = 0; i < 10; i++) r[i] = rec(0, 0, 0, 0);
    learn_order(r, 10, TODAY, -1, order);
    for (int i = 0; i < 10; i++) CHECK(order[i] == i);
    /* equal reliability, 6% speed difference: no reshuffle */
    r[0] = rec(10, 10, 160, TODAY);
    r[1] = rec(10, 10, 150, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 0);
    for (int ms = 126; ms <= 400; ms++) {
        r[0] = rec(10, 10, 150, TODAY);
        r[1] = rec(10, 10, ms, TODAY);
        learn_order(r, 2, TODAY, -1, order);
        CHECK(order[0] == 0);
    }
    /* more than 20% faster: first */
    r[0] = rec(10, 10, 150, TODAY);
    r[1] = rec(10, 10, 119, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    /* reliability beats speed */
    r[0] = rec(10, 10, 300, TODAY);
    r[1] = rec(10, 5, 100, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 0);
    /* one failure of the leader is not enough to switch (noise), two are */
    r[0] = rec(11, 10, 150, TODAY);
    r[1] = rec(10, 10, 150, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 0);
    r[0] = rec(12, 10, 150, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    /* measured working presets before untried ones, untried before failures */
    r[0] = rec(0, 0, 0, 0);
    r[1] = rec(3, 0, 0, TODAY);
    r[2] = rec(2, 2, 200, TODAY);
    learn_order(r, 3, TODAY, -1, order);
    CHECK(order[0] == 2 && order[1] == 0 && order[2] == 1);
    CHECK(learn_best(r, 3, TODAY, -1) == 2);
    r[2] = rec(2, 0, 0, TODAY);
    CHECK(learn_best(r, 3, TODAY, -1) == -1);
    /* crafted Turk Telekom-like history: 0 and 2 stay in hand-tuned order */
    for (int i = 0; i < 10; i++) r[i] = rec(4, 0, 0, TODAY);
    r[0] = rec(6, 6, 160, TODAY);
    r[2] = rec(6, 6, 150, TODAY);
    r[1] = rec(6, 6, 290, TODAY);
    learn_order(r, 10, TODAY, -1, order);
    CHECK(order[0] == 0 && order[1] == 2 && order[2] == 1);
    CHECK(is_perm(order, 10));
}

static void test_incumbent(void) {
    int order[3];
    learn_rec_t r[3];
    /* the one in use keeps the lead against a challenger up to 20% faster ... */
    r[0] = rec(10, 10, 150, TODAY);
    r[1] = rec(10, 10, 121, TODAY);
    learn_order(r, 2, TODAY, 0, order);
    CHECK(order[0] == 0);
    /* ... and, once the challenger leads, does not get it back on noise */
    r[0] = rec(10, 10, 125, TODAY);
    r[1] = rec(10, 10, 150, TODAY);
    learn_order(r, 2, TODAY, 1, order);
    CHECK(order[0] == 1);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 0);                      /* without an incumbent: index order */
    /* a challenger more than 20% faster takes it */
    r[0] = rec(10, 10, 150, TODAY);
    r[1] = rec(10, 10, 119, TODAY);
    learn_order(r, 2, TODAY, 0, order);
    CHECK(order[0] == 1);
    /* the incumbent outside the first tier loses the lead */
    r[0] = rec(12, 10, 150, TODAY);
    r[1] = rec(10, 10, 150, TODAY);
    learn_order(r, 2, TODAY, 0, order);
    CHECK(order[0] == 1);
    /* never worked: no incumbent; out of range: ignored */
    r[0] = rec(10, 10, 150, TODAY);
    r[1] = rec(0, 0, 0, 0);
    r[2] = rec(3, 0, 0, TODAY);
    learn_order(r, 3, TODAY, 2, order);
    CHECK(order[0] == 0);
    learn_order(r, 3, TODAY, 7, order);
    CHECK(order[0] == 0 && is_perm(order, 3));
    /* the rest keeps its relative order when the incumbent moves up */
    r[0] = rec(10, 10, 100, TODAY);
    r[1] = rec(10, 10, 110, TODAY);
    r[2] = rec(10, 10, 118, TODAY);
    learn_order(r, 3, TODAY, 2, order);
    CHECK(order[0] == 2 && order[1] == 0 && order[2] == 1);
}

/* Scan-like loop: the leader is tried and refreshed every scan, the other
 * one too (worst case: both measured every time), noise sd ~20 ms. Returns
 * how often first place changed in `scans` scans. */
static int noisy_leader_changes(int mean0, int mean1, int with_incumbent, int scans) {
    learn_rec_t r[2];
    int lead = -1, changes = 0;
    r[0] = rec(5, 5, mean0, TODAY);
    r[1] = rec(5, 5, mean1, TODAY);
    for (int s = 0; s < scans; s++) {
        int o[2], day = TODAY + s / 3;
        for (int p = 0; p < 2; p++) {
            int g = 0;
            for (int i = 0; i < 12; i++) g += (int)(rnd() % 1000);
            learn_update(&r[p], 1, (p ? mean1 : mean0) + (g - 6000) * 20 / 1000, day);
        }
        learn_order(r, 2, day, with_incumbent ? lead : -1, o);
        if (o[0] != lead) { if (lead >= 0) changes++; lead = o[0]; }
    }
    return changes;
}

static void test_incumbent_noise(void) {
    /* a year of 3 scans a day around the 25% boundary */
    for (int m1 = 110; m1 <= 140; m1 += 10) {
        int with = noisy_leader_changes(150, m1, 1, 1095), without = noisy_leader_changes(150, m1, 0, 1095);
        printf("  noisy speeds 150 vs %d ms: leader changes %d with incumbent, %d without\n", m1, with, without);
        CHECK(with <= 4);
    }
}

/* Independent model of the documented rule, compared with learn_order. */
static void model_order(const learn_rec_t *r, int n, int today, int inc, int *o) {
    long sc[LEARN_MAX_PRESETS], top = -1;
    int ms[LEARN_MAX_PRESETS], done[LEARN_MAX_PRESETS] = { 0 }, k = 0;
    for (int i = 0; i < n; i++) {
        sc[i] = learn_score_q(&r[i], today);
        ms[i] = r[i].ok > 0 ? r[i].ms : 0;
        if (sc[i] > top) top = sc[i];
    }
    while (k < n) {
        long t = -1;
        for (int i = 0; i < n; i++) if (!done[i] && sc[i] > t) t = sc[i];
        for (;;) {                                   /* speed groups of this tier */
            int a = -1;
            for (int i = 0; i < n; i++)
                if (!done[i] && sc[i] >= t - LEARN_TIER && ms[i] > 0 && (a < 0 || ms[i] < ms[a])) a = i;
            if (a < 0) break;
            {
                int amin = ms[a];
                for (int i = 0; i < n; i++)
                    if (!done[i] && sc[i] >= t - LEARN_TIER && ms[i] > 0 && ms[i] * 8 <= amin * 10) {
                        o[k++] = i; done[i] = 1;
                    }
            }
        }
        for (int i = 0; i < n; i++)
            if (!done[i] && sc[i] >= t - LEARN_TIER) { o[k++] = i; done[i] = 1; }
    }
    if (inc >= 0 && inc < n && r[inc].ok > 0 && sc[inc] >= top - LEARN_TIER) {
        int beaten = 0;
        for (int i = 0; i < n; i++)
            if (i != inc && ms[inc] > 0 && ms[i] > 0 && sc[i] >= top - LEARN_TIER && ms[i] * 10 < ms[inc] * 8) beaten = 1;
        if (!beaten) {
            int p = 0;
            while (o[p] != inc) p++;
            for (; p > 0; p--) o[p] = o[p - 1];
            o[0] = inc;
        }
    }
}

static void test_order_fuzz(void) {
    for (int c = 0; c < 30000; c++) {
        learn_rec_t r[10];
        int order[10], order2[10], ref[10], n = 1 + (int)(rnd() % 10), best,
            today = TODAY + (int)(rnd() % 100), inc = (int)(rnd() % 12) - 1;
        for (int i = 0; i < n; i++) {
            /* one draw per statement: the same stream with every compiler */
            int t = (int)(rnd() % 21), o, ms, d;
            o = t ? (int)(rnd() % (unsigned)(t + 1)) : 0;
            ms = (rnd() % 3) ? 80 : 0;
            if (ms) ms += (int)(rnd() % 300);
            d = TODAY - (int)(rnd() % 120);
            r[i] = rec(t, o, ms, d);
        }
        learn_order(r, n, today, inc, order);
        learn_order(r, n, today, inc, order2);
        model_order(r, n, today, inc, ref);
        CHECK(is_perm(order, n));
        CHECK(!memcmp(order, order2, sizeof(int) * n));   /* deterministic */
        CHECK(!memcmp(order, ref, sizeof(int) * n));      /* exactly the documented rule */
        /* the leader in use stays first after one more success; the score
         * never drops by a success (the position of others may regroup:
         * a faster preset leaving the tier can merge two speed groups) */
        {
            int p = order[0], pos = 0, pos2 = 0, o1[10];
            learn_rec_t r1[10], r2[10];
            memcpy(r1, r, sizeof(r));
            r1[p].day = today;
            if (r1[p].trials >= LEARN_MAX_TRIALS) r1[p].trials = r1[p].ok = LEARN_MAX_TRIALS - 1;
            memcpy(r2, r1, sizeof(r1));
            learn_update(&r2[p], 1, 0, today);
            learn_order(r1, n, today, p, o1);
            learn_order(r2, n, today, p, order2);
            for (int i = 0; i < n; i++) { if (o1[i] == p) pos = i; if (order2[i] == p) pos2 = i; }
            CHECK(learn_score_q(&r2[p], today) >= learn_score_q(&r1[p], today));
            if (pos == 0) CHECK(pos2 == 0);
            if (pos2 > pos) {
                for (int i = 0; i < n; i++)
                    printf("  %d: %d,%d,%d,%d score %ld -> %ld%s\n", i, r1[i].trials, r1[i].ok, r1[i].ms, r1[i].day,
                           learn_score_q(&r1[i], today), learn_score_q(&r2[i], today), i == p ? " *" : "");
                for (int i = 0; i < n; i++) printf(" %d/%d", o1[i], order2[i]);
                printf("\n");
            }
        }
        best = learn_best(r, n, today, inc);
        CHECK(best == -1 || best == order[0]);
    }
    learn_order(NULL, 0, TODAY, -1, NULL);   /* n = 0: nothing touched */
}

/* ---- 5. pruning ------------------------------------------------------------- */

static void test_prune(void) {
    static int day[1500];
    static unsigned char keep[1500], drop[1500];
    int n, stamp;
    for (int i = 0; i < 40; i++) { day[i] = TODAY - 100 + i; keep[i] = 0; }
    keep[0] = 1;                                  /* in use, but the oldest */
    n = learn_prune_pick(day, keep, 40, LEARN_MAX_NETWORKS, -1, drop);
    CHECK(n == 8);
    CHECK(drop[0] == 0);
    for (int i = 1; i <= 8; i++) CHECK(drop[i] == 1);
    for (int i = 9; i < 40; i++) CHECK(drop[i] == 0);
    CHECK(learn_prune_pick(day, keep, 32, LEARN_MAX_NETWORKS, -1, drop) == 0);
    /* a bounded run drops the oldest first */
    n = learn_prune_pick(day, keep, 40, LEARN_MAX_NETWORKS, 3, drop);
    CHECK(n == 3 && drop[1] && drop[2] && drop[3] && !drop[4]);
    /* ties: earlier first */
    for (int i = 0; i < 5; i++) { day[i] = TODAY; keep[i] = 0; }
    day[3] = TODAY - 1;
    n = learn_prune_pick(day, keep, 5, 3, -1, drop);
    CHECK(n == 2 && drop[3] == 1 && drop[0] == 1 && drop[1] == 0 && drop[2] == 0 && drop[4] == 0);
    for (int i = 0; i < 5; i++) keep[i] = 1;
    CHECK(learn_prune_pick(day, keep, 5, 0, -1, drop) == 0);
    /* any number of sections in one call */
    for (int i = 0; i < 1500; i++) { day[i] = TODAY - (int)(rnd() % 900); keep[i] = 0; }
    keep[700] = keep[1499] = 1;
    n = learn_prune_pick(day, keep, 1500, LEARN_MAX_NETWORKS, -1, drop);
    CHECK(n == 1500 - LEARN_MAX_NETWORKS && !drop[700] && !drop[1499]);
    {   /* every kept one is at least as recent as every dropped one (ties aside) */
        int newest_drop = -1, oldest_kept = 1 << 30;
        for (int i = 0; i < 1500; i++) {
            if (drop[i] && day[i] > newest_drop) newest_drop = day[i];
            if (!drop[i] && !keep[i] && day[i] < oldest_kept) oldest_kept = day[i];
        }
        CHECK(newest_drop <= oldest_kept);
    }
    /* the day a section counts with */
    CHECK(learn_prune_day(20000, 0, TODAY, &stamp) == 20000 && !stamp);
    CHECK(learn_prune_day(TODAY, 0, TODAY, &stamp) == TODAY && !stamp);
    CHECK(learn_prune_day(0, 0, TODAY, &stamp) == TODAY && stamp);                 /* nothing: today, stamped */
    CHECK(learn_prune_day(0, 86400LL * 20300 + 7, TODAY, &stamp) == 20300 && !stamp);   /* v2.0.2: bt */
    CHECK(learn_prune_day(0, 86400LL * (TODAY + 5), TODAY, &stamp) == TODAY && stamp);  /* future bt */
    CHECK(learn_prune_day(TODAY + 9, 86400LL * 20300, TODAY, &stamp) == TODAY && stamp); /* future u */
    CHECK(learn_prune_day(-4, 0, TODAY, &stamp) == TODAY && stamp);
}

/* ---- 6. network id ---------------------------------------------------------- */

static learn_net_t net4(unsigned char a, unsigned char b, unsigned char c, unsigned char d) {
    learn_net_t n;
    memset(&n, 0, sizeof(n));
    n.has_route = 1;
    n.gw_family = 4;
    n.gw_addr[0] = a; n.gw_addr[1] = b; n.gw_addr[2] = c; n.gw_addr[3] = d;
    n.if_index = 7;
    n.conn = 0x1d9a000011112222ull;
    return n;
}

static int id_chars_ok(const wchar_t *id) {
    size_t n = wcslen(id);
    if (n == 0 || n >= LEARN_ID_CAP) return 0;
    for (size_t i = 0; i < n; i++)
        if (!((id[i] >= L'0' && id[i] <= L'9') || (id[i] >= L'a' && id[i] <= L'z'))) return 0;
    return 1;
}

static void test_net_id(void) {
    static const unsigned char mac[6] = { 0x00, 0x11, 0x22, 0xaa, 0xbb, 0xcc };
    learn_net_t n;
    learn_net_memo_t memo;
    wchar_t id[LEARN_ID_CAP];
    memset(&memo, 0, sizeof(memo));

    /* v2.0 ids are kept: MAC, else the IPv4 gateway */
    n = net4(192, 168, 1, 1);
    CHECK(learn_net_id(&n, NULL, id) == LEARN_SRC_GW && !wcscmp(id, L"gwc0a80101"));
    n.has_mac = 1;                       /* an all-zero MAC (unresolved entry) is no MAC */
    CHECK(learn_net_id(&n, NULL, id) == LEARN_SRC_GW);
    memcpy(n.mac, mac, 6);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_MAC && !wcscmp(id, L"001122aabbcc"));
    /* ARP not answered a moment later on the same connection: bridged once ... */
    n.has_mac = 0;
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_PREV && !wcscmp(id, L"001122aabbcc"));
    /* ... but not twice in a row (it might be another network after all) */
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_GW);
    /* a successful look-up arms it again */
    n.has_mac = 1;
    learn_net_id(&n, &memo, id);
    n.has_mac = 0;
    /* another connection (address re-created: reconnect, other SSID) with
     * the same adapter and gateway address: not the remembered network */
    n.conn += 1;
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_GW && !wcscmp(id, L"gwc0a80101"));
    n.has_mac = 1;
    learn_net_id(&n, &memo, id);
    n.has_mac = 0;
    n.conn = 0;                          /* unknown connection: no bridging */
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_GW);
    /* another gateway address or adapter */
    n = net4(192, 168, 1, 1);
    n.has_mac = 1;
    memcpy(n.mac, mac, 6);
    learn_net_id(&n, &memo, id);
    n = net4(192, 168, 0, 1);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_GW && !wcscmp(id, L"gwc0a80001"));
    n = net4(192, 168, 1, 1);
    n.if_index = 9;
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_GW);
    /* IPv6-only network: the router's MAC from neighbour discovery */
    memset(&n, 0, sizeof(n));
    n.has_route = 1;
    n.gw_family = 6;
    n.gw_addr[0] = 0xfe; n.gw_addr[1] = 0x80; n.gw_addr[15] = 1;
    n.conn = 77;
    n.has_mac = 1;
    memcpy(n.mac, mac, 6);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_MAC && !wcscmp(id, L"001122aabbcc"));
    n.has_mac = 0;
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_PREV && !wcscmp(id, L"001122aabbcc"));
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_UNKNOWN && !wcscmp(id, L"unknown"));
    /* PPPoE / VPN: default route without a next hop: the adapter */
    memset(&n, 0, sizeof(n));
    n.has_route = 1;
    n.gw_family = 0;
    n.has_guid = 1;
    for (int i = 0; i < 16; i++) n.if_guid[i] = (unsigned char)(i * 17 + 3);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_IFACE);
    CHECK(!wcsncmp(id, L"if", 2) && wcslen(id) == 14 && id_chars_ok(id));
    {
        wchar_t id2[LEARN_ID_CAP];
        learn_net_id(&n, &memo, id2);
        CHECK(!wcscmp(id, id2));         /* stable */
        n.if_guid[5] ^= 1;
        learn_net_id(&n, &memo, id2);
        CHECK(wcscmp(id, id2) != 0);     /* another adapter, another network */
    }
    n.has_guid = 0;
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_UNKNOWN);
    memset(&n, 0, sizeof(n));
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_UNKNOWN && !wcscmp(id, L"unknown"));
    n = net4(0, 0, 0, 0);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_UNKNOWN);
    CHECK(id_chars_ok(id));
}

/* ---- 7. section text (write only what changed, in one go) ------------------ */

static void test_section(void) {
    static const wchar_t sec[] = L"Name=Wi-Fi\0e0=3,3,150\0 bt = 123\0Dns=2\0";
    size_t len = sizeof(sec) / sizeof(wchar_t) - 1;   /* without the final NUL */
    wchar_t out[256], v[32];
    learn_kv_t kv[4];
    size_t n;

    CHECK(learn_section_get(sec, len, L"e0", v, 32) == 1 && !wcscmp(v, L"3,3,150"));
    CHECK(learn_section_get(sec, len, L"BT", v, 32) == 1 && !wcscmp(v, L" 123"));
    CHECK(learn_section_get(sec, len, L"e1", v, 32) == 0 && v[0] == 0);
    CHECK(learn_section_get(sec, len, L"e0", v, 4) == 1 && !wcscmp(v, L"3,3"));

    kv[0].key = L"e0"; kv[0].value = L"4,4,150,20406";
    kv[1].key = L"u";  kv[1].value = L"20406";
    kv[2].key = L"Dns"; kv[2].value = NULL;
    n = learn_section_merge(sec, len, kv, 3, out, 256);
    {
        static const wchar_t want[] = L"Name=Wi-Fi\0e0=4,4,150,20406\0 bt = 123\0u=20406\0";
        CHECK(n == sizeof(want) / sizeof(wchar_t));
        CHECK(n && !memcmp(out, want, sizeof(want)));
    }
    n = learn_section_merge(L"", 0, kv, 2, out, 256);
    {
        static const wchar_t want[] = L"e0=4,4,150,20406\0u=20406\0";
        CHECK(n == sizeof(want) / sizeof(wchar_t) && !memcmp(out, want, sizeof(want)));
    }
    {
        wchar_t small[12];
        for (int i = 0; i < 12; i++) small[i] = L'#';
        CHECK(learn_section_merge(sec, len, kv, 3, small, 12) == 0);
    }
    kv[0].key = L"Name"; kv[0].value = NULL;
    kv[1].key = L"e0"; kv[1].value = NULL;
    kv[2].key = L"bt"; kv[2].value = NULL;
    kv[3].key = L"dns"; kv[3].value = NULL;
    n = learn_section_merge(sec, len, kv, 4, out, 256);
    CHECK(n == 2 && out[0] == 0 && out[1] == 0);
}

static void test_day(void) {
    CHECK(learn_day_from_unix(0) == 0);
    CHECK(learn_day_from_unix(86400LL * 20406 + 5) == 20406);
    CHECK(learn_day_from_unix(-5) == LEARN_DAY_NONE);
    CHECK(learn_day_from_unix(86400LL * 1000000) == LEARN_DAY_NONE);   /* beyond LEARN_MAX_DAY */
    /* app.c's bt= is seconds since 1601 (FILETIME / 1e7): converted first */
    CHECK(learn_unix_from_1601(13439088000ull) == 86400LL * 20771);            /* 2026-11-14 00:00 UTC */
    CHECK(learn_day_from_unix(learn_unix_from_1601(13439088000ull + 50000)) == 20771);
    CHECK(learn_unix_from_1601(11644473600ull) == 0);                          /* 1970-01-01 itself: no day */
    CHECK(learn_unix_from_1601(0) == 0);
    CHECK(learn_unix_from_1601(1700000000ull) == 0);                           /* a Unix time: too small */
    CHECK(learn_unix_from_1601(11644473599ull) == 0);
    CHECK(learn_unix_from_1601(0xFFFFFFFFFFFFFFFFull) == 0);                   /* garbage */
    {   /* the v2.0.2 fallback end to end: a section without u, bt of 2026-11-14 */
        int stamp = 1, today = 20800;
        CHECK(learn_prune_day(0, learn_unix_from_1601(13439088000ull + 3600), today, &stamp) == 20771 && !stamp);
        CHECK(learn_prune_day(0, learn_unix_from_1601(5), today, &stamp) == today && stamp);
    }
}

int main(void) {
    test_parse_compat();
    test_parse_damaged();
    test_parse_fuzz();
    test_ageing_basic();
    test_ageing_longrun();
    test_ageing_change();
    test_known();
    test_order_speed();
    test_incumbent();
    test_incumbent_noise();
    test_order_fuzz();
    test_prune();
    test_net_id();
    test_section();
    test_day();
    if (fails) {
        printf("%d of %d checks FAILED\n", fails, checks);
        return 1;
    }
    printf("learn_test: all %d checks passed\n", checks);
    return 0;
}
