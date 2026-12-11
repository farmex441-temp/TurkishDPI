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
           (r->trials == 0) == (r->t100 == 0) && (r->ok > 0 || r->o100 == 0) &&
           r->fast_day >= 0 && r->fast_day <= LEARN_MAX_DAY;
}

static int score_ok(long s) { return s >= 0 && s < LEARN_SCORE_ONE; }

/* Wilson lower bound (z = 1) in double, for o successes of t results: the
 * reference the integer code is compared with. */
static double sqrt_ref(double x) {        /* Newton; no libm (the Linux build links none) */
    double r = x > 1 ? x : 1;
    for (int i = 0; i < 200; i++) r = (r + x / r) / 2;
    return r;
}

static double wilson_ref(double o, double t) {
    double f = t - o;
    if (t <= 0 || o <= 0) return 0;
    return (o + 0.5 - sqrt_ref(o * f / t + 0.25)) / (t + 1);
}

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
    /* a day in the future (the clock is behind): kept, so nothing is
     * rewritten and the history is not dated back (A8) */
    learn_parse(L"3,3,150,25000,300,300", &r);
    learn_fix_loaded(&r, TODAY);
    CHECK(r.day == 25000);
    learn_format(&r, out, LEARN_VALUE_CAP);
    CHECK(!wcscmp(out, L"3,3,150,25000,300,300"));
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

/* Literal lines as v2.0.x, v2.1.0 and this version write them: read with the
 * same meaning, and a six-field record is written back byte for byte. */
static void test_parse_old_lines(void) {
    static const struct {
        const wchar_t *line;
        int ret, trials, ok, ms, day, t100, o100, fast;
        const wchar_t *back;     /* learn_format of the parsed record */
    } t[] = {
        /* v2.0.x: three fields */
        { L"12,10,150", 1, 12, 10, 150, 0, 1200, 1000, 0, L"12,10,150,0,1200,1000" },
        { L"3,0,0", 1, 3, 0, 0, 0, 300, 0, 0, L"3,0,0,0,300,0" },
        { L"20,20,143", 1, 20, 20, 143, 0, 2000, 2000, 0, L"20,20,143,0,2000,2000" },
        /* v2.1.0: six fields, the history cap's halved counts included */
        { L"7,6,140,20400,650,560", 1, 7, 6, 140, 20400, 650, 560, 0, L"7,6,140,20400,650,560" },
        { L"11,8,151,20790,1100,850", 1, 11, 8, 151, 20790, 1100, 850, 0, L"11,8,151,20790,1100,850" },
        { L"20,20,150,20790,2000,2000", 1, 20, 20, 150, 20790, 2000, 2000, 0, L"20,20,150,20790,2000,2000" },
        { L"1,1,150,20000,1,0", 1, 1, 1, 150, 20000, 1, 0, 0, L"1,1,150,20000,1,0" },
        { L"4,0,0,20791,400,0", 1, 4, 0, 0, 20791, 400, 0, 0, L"4,0,0,20791,400,0" },
        /* this version: the optional seventh field */
        { L"7,6,140,20400,650,560,20401", 1, 7, 6, 140, 20400, 650, 560, 20401, L"7,6,140,20400,650,560,20401" },
        /* field 7 is reserved for fs: 0 or an impossible day is "no fs",
         * the line stays valid and is not rewritten on load (2) */
        { L"7,6,140,20400,650,560,200001", 2, 7, 6, 140, 20400, 650, 560, 0, L"7,6,140,20400,650,560" },
        { L"7,6,140,20400,650,560,200000", 1, 7, 6, 140, 20400, 650, 560, 200000, L"7,6,140,20400,650,560,200000" },
        { L"7,6,140,20400,650,560,0", 2,7, 6, 140, 20400, 650, 560, 0, L"7,6,140,20400,650,560" },
        /* a seventh field that does not start with a digit is not a day */
        { L"7,6,140,20400,650,560, 20401 ", 2, 7, 6, 140, 20400, 650, 560, 0, L"7,6,140,20400,650,560" },
        { L"7,6,140,20400,650,560,20401 ", 1, 7, 6, 140, 20400, 650, 560, 20401, L"7,6,140,20400,650,560,20401" },
        /* a later version's fields after the sixth or seventh: kept (2) */
        { L"7,6,140,20400,650,560,abc", 2, 7, 6, 140, 20400, 650, 560, 0, L"7,6,140,20400,650,560" },
        { L"7,6,140,20400,650,560,", 2, 7, 6, 140, 20400, 650, 560, 0, L"7,6,140,20400,650,560" },
        { L"7,6,140,20400,650,560,12x", 2, 7, 6, 140, 20400, 650, 560, 0, L"7,6,140,20400,650,560" },
        { L"7,6,140,20400,650,560,20401,9", 2, 7, 6, 140, 20400, 650, 560, 20401, L"7,6,140,20400,650,560,20401" },
        { L"7,6,140,20400,650,560,999999999", 2, 7, 6, 140, 20400, 650, 560, 0, L"7,6,140,20400,650,560" },
    };
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        learn_rec_t r;
        wchar_t out[LEARN_VALUE_CAP];
        int ret = learn_parse(t[i].line, &r);
        learn_format(&r, out, LEARN_VALUE_CAP);
        CHECK(ret == t[i].ret);
        CHECK(r.trials == t[i].trials && r.ok == t[i].ok && r.ms == t[i].ms && r.day == t[i].day);
        CHECK(r.t100 == t[i].t100 && r.o100 == t[i].o100 && r.fast_day == t[i].fast);
        CHECK(!wcscmp(out, t[i].back));
        if (wcscmp(out, t[i].back)) printf("  \"%ls\" -> \"%ls\"\n", t[i].line, out);
    }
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
    static const wchar_t alpha[] = L"0123456789,,,,,,--x 99999991";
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
                  r2.t100 == r.t100 && r2.o100 == r.o100 && r2.fast_day == r.fast_day);
        }
    }
}

/* ---- 2. ageing ------------------------------------------------------------- */

static void test_ageing_basic(void) {
    learn_rec_t good = rec(20, 20, 150, TODAY), bad = rec(20, 0, 0, TODAY);
    long pg = LEARN_SCORE_ONE;
    /* monotonic and bounded: a success fades (less evidence, lower bound),
     * never below 0.49 (0.98 of a success at the age cap); failures stay at 0;
     * same input, same output */
    for (int age = 0; age <= 400; age++) {
        long g = learn_score_q(&good, TODAY + age), b = learn_score_q(&bad, TODAY + age);
        CHECK(g <= pg && g >= 480000 && g < LEARN_SCORE_ONE);
        CHECK(b == 0);
        CHECK(g == learn_score_q(&good, TODAY + age));
        pg = g;
    }
    /* weighs half after one half-life: 20/20 counts as 10/10 */
    {
        learn_rec_t a = rec(20, 20, 0, TODAY);
        CHECK(learn_score_q(&a, TODAY + LEARN_HALF_LIFE) == 909090);
    }
    /* an old failure streak is back among the never-tried presets once less
     * than one result's weight is left; also the longest possible streak
     * (20, the bound of the history): the age cap (61 days) leaves 0.98 */
    {
        learn_rec_t r[2];
        int order[2];
        r[0] = rec(10, 0, 0, TODAY);
        r[1] = rec(0, 0, 0, 0);
        learn_order(r, 2, TODAY + 1, -1, order);
        CHECK(order[0] == 1);
        learn_order(r, 2, TODAY + 45, -1, order);
        CHECK(order[0] == 1);          /* 10 * 0.108: still a failure */
        learn_order(r, 2, TODAY + 47, -1, order);
        CHECK(order[0] == 0);          /* 10 * 0.098: hand-tuned order again */
        r[0] = rec(20, 0, 0, TODAY);
        learn_order(r, 2, TODAY + 60, -1, order);
        CHECK(order[0] == 1);          /* 20 * 0.051 = 1.03 results */
        learn_order(r, 2, TODAY + 61, -1, order);
        CHECK(order[0] == 0);          /* 20 * 0.0488 = 0.98 */
        learn_order(r, 2, TODAY + 400, -1, order);
        CHECK(order[0] == 0 && learn_class(&r[0], TODAY + 400) == LEARN_CLASS_NONE);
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
    /* updating ages first: 20/20 four weeks old weighs 5/5, times 0.95 for
     * the new result, then the failure */
    {
        learn_rec_t r = rec(20, 20, 150, TODAY);
        learn_update(&r, 0, 0, TODAY + 28);
        CHECK(r.t100 == 575 && r.o100 == 475 && r.trials == 6 && r.ok == 5 && r.day == TODAY + 28 && r.ms == 150);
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
        CHECK(a.t100 == 1050 && a.o100 == 1050 && a.trials == 10 && a.ok == 10 && a.day == TODAY);
        learn_update(&b, 1, 0, TODAY);
        CHECK(b.t100 == 1050 && b.day == TODAY + 50);   /* the later day stays (A8) */
    }
    /* no "halve at 20" any more: the old counts times 0.95, then the result */
    {
        learn_rec_t r = rec(20, 15, 150, TODAY);
        learn_update(&r, 1, 0, TODAY);
        CHECK(r.t100 == 2000 && r.o100 == 1525 && r.trials == 20 && r.ok == 15);
        r = rec(10, 10, 150, TODAY);
        learn_update(&r, 0, 0, TODAY);
        CHECK(r.t100 == 1050 && r.o100 == 950 && r.trials == 10 && r.ok == 9);
    }
}

/* One forgetting mechanism: every result multiplies the old counts by 0.95.
 * The weighted history stays bounded by itself (t100 <= 2000, i.e. about 20
 * effective results) for any sequence, also without calendar ageing, and
 * comes within 1% of it with a steady stream of results (successes are
 * rounded down, so a success-only record settles anywhere in 1981..2000:
 * floor(0.950012 x) + 100 == x there). */
static void test_forgetting(void) {
    learn_rec_t r = rec(0, 0, 0, 0);
    int maxt = 0;
    for (int i = 0; i < 20000; i++) {
        int day = TODAY + i / 50;                     /* 50 results a day */
        learn_update(&r, chance(700), 100 + (int)(rnd() % 200), day);
        CHECK(sane(&r));
        if (r.t100 > maxt) maxt = r.t100;
    }
    printf("  forgetting: largest t100 in 20000 results = %d\n", maxt);
    CHECK(maxt <= 2000 && maxt >= 1980);
    /* only successes, the same day: 1.00, 1.95, 2.85, ... -> 20 */
    r = rec(0, 0, 0, 0);
    {
        static const int want[] = { 100, 195, 285, 370, 451, 528, 601, 670, 736 };
        for (int i = 0; i < 9; i++) {
            learn_update(&r, 1, 150, TODAY);
            CHECK(r.t100 == want[i] && r.o100 == want[i]);
        }
        for (int i = 0; i < 500; i++) learn_update(&r, 1, 150, TODAY);
        CHECK(r.t100 >= 1981 && r.t100 <= 2000 && r.trials == 20 && r.ok == 20);
    }
    /* a stored record at the old cap stays in range under every update */
    for (int t = 1; t <= 20; t++)
        for (int o = 0; o <= t; o++)
            for (int k = 0; k < 4; k++) {
                learn_rec_t a = rec(t, o, 150, TODAY);
                a.t100 = 2000; a.o100 = o * 100;
                learn_update(&a, k & 1, 150, TODAY + (k >> 1));
                CHECK(sane(&a) && a.t100 <= 2000);
            }
    /* a new result weighs as much as the last 0.95^k ones: after a steady
     * success, 14 straight failures put the failures ahead */
    r = rec(20, 20, 150, TODAY);
    for (int i = 0; i < 14; i++) learn_update(&r, 0, 0, TODAY);
    CHECK(r.t100 - r.o100 > r.o100);
}

/* Repeated age-then-add with a stationary success rate: the long-run score
 * stays near the Wilson lower bound of p for the record's own effective
 * number of results n, and never above p by more than the noise. */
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
                double n = n100 / 100.0;
                long ref = (long)(wilson_ref(ps[k] / 1000.0 * n, n) * LEARN_SCORE_ONE);
                long tol = 80000;   /* 0.08: one random stream per case (measured <= 0.06) */
                printf("  long run: p=%4d/1000, %s: mean score %6ld, Wilson %6ld (n = %lld/100)\n",
                       ps[k], per_day[c] == 1 ? "1/day " : per_day[c] == 4 ? "4/day " : "1/week",
                       mean, ref, n100);
                CHECK(labs(mean - ref) <= tol);
                /* a lower bound: not above the truth, and not far below it
                 * (with 1/week only ~3 results weigh: the bound is wide) */
                CHECK(mean <= ps[k] * 1000L + 20000);
                CHECK(ps[k] * 1000L - mean <= (per_day[c] ? 200000 : 300000));
            }
        }
}

static int days_until(learn_rec_t r, int ok, int per_day, int below, long th) {
    for (int d = 1; d <= 365; d++) {
        long s;
        for (int i = 0; i < per_day; i++) learn_update(&r, ok, 150, TODAY + d);
        s = learn_score_q(&r, TODAY + d);
        if (below ? s < th : s > th) return d;
    }
    return 999;
}

static void test_ageing_change(void) {
    /* a preset that starts failing every day falls below 0.5 (a single
     * fresh success) within 10 days (one result a day) or 3 days (four a
     * day). One that recovers is above every failing or untried preset after
     * its first success; as a lower bound it climbs more slowly than v2.1's
     * mean: above 0.3 in 10 / 3 days, above 0.5 in 16 / 5 days (measured
     * 8, 5, 3 / 9, 3 / 15, 5) */
    CHECK(days_until(rec(20, 20, 150, TODAY), 0, 1, 1, HALF) <= 10);
    CHECK(days_until(rec(10, 10, 150, TODAY), 0, 1, 1, HALF) <= 10);
    CHECK(days_until(rec(20, 20, 150, TODAY), 0, 4, 1, HALF) <= 3);
    CHECK(days_until(rec(20, 0, 0, TODAY), 1, 1, 0, 0) <= 1);
    CHECK(days_until(rec(20, 0, 0, TODAY), 1, 1, 0, 300000) <= 10);
    CHECK(days_until(rec(20, 0, 0, TODAY), 1, 4, 0, 300000) <= 3);
    CHECK(days_until(rec(20, 0, 0, TODAY), 1, 1, 0, HALF) <= 16);
    CHECK(days_until(rec(20, 0, 0, TODAY), 1, 4, 0, HALF) <= 5);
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
    CHECK(learn_known(&(learn_rec_t){ 3, 1, 0, 0, 0, 0, 0 }, TODAY));   /* v2.0.2 record without a day */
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
    /* a preset in daily use carries ~20 results: one failure of the leader
     * is not enough to switch (noise), two are */
    r[0] = rec(20, 20, 150, TODAY);
    r[1] = rec(20, 20, 150, TODAY);
    learn_update(&r[0], 0, 0, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 0);
    learn_update(&r[0], 0, 0, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    /* with only ~10 results the lower bound is wider: one failure already
     * leaves the first tier (v2.1's mean needed two here) */
    r[0] = rec(10, 10, 150, TODAY);
    r[1] = rec(10, 10, 150, TODAY);
    learn_update(&r[0], 0, 0, TODAY);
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

/* The documented ageing weight (learn.h), written out again for the model:
 * 0.5^(age / 14) in 1/65536, age capped at LEARN_MAX_STEP_AGE. */
static long long model_weight(int day, int today) {
    static const int tab[14] = { 65536, 62370, 59358, 56490, 53761, 51165, 48693,
                                 46341, 44102, 41972, 39945, 38015, 36179, 34431 };
    int age = (day <= 0 || day >= today) ? 0 : today - day;
    if (age > LEARN_MAX_STEP_AGE) age = LEARN_MAX_STEP_AGE;
    return tab[age % 14] >> (age / 14);
}

/* Independent model of the documented rule, compared with learn_order. The
 * fuzz records are consistent (t, o from rec()), so the exact counts are
 * 100 t and 100 o. */
static void model_order(const learn_rec_t *r, int n, int today, int inc, int *o) {
    long sc[LEARN_MAX_PRESETS], top = -1;
    int ms[LEARN_MAX_PRESETS], cls[LEARN_MAX_PRESETS], done[LEARN_MAX_PRESETS] = { 0 }, k = 0;
    for (int i = 0; i < n; i++) {
        long long w = model_weight(r[i].day, today);
        int failures = (r[i].trials - r[i].ok) * 100LL * w >= 100LL * 65536;
        sc[i] = learn_score_q(&r[i], today);
        cls[i] = r[i].ok > 0 && (sc[i] >= LEARN_SCORE_FLOOR || (!failures && 2 * r[i].ok >= r[i].trials))
                     ? 0 : failures ? 2 : 1;
        if (cls[i] == 2) sc[i] = 0;                  /* ranks with score 0 */
        ms[i] = cls[i] == 0 ? r[i].ms : 0;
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
        for (int c = 0; c < 3; c++)
            for (int i = 0; i < n; i++)
                if (!done[i] && sc[i] >= t - LEARN_TIER && cls[i] == c) { o[k++] = i; done[i] = 1; }
    }
    if (inc >= 0 && inc < n && cls[inc] == 0 && sc[inc] >= top - LEARN_TIER) {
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
            {   /* and never rises by a failure */
                learn_rec_t f = r1[p];
                learn_update(&f, 0, 0, today);
                CHECK(learn_score_q(&f, today) <= learn_score_q(&r1[p], today));
            }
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
    /* a future bt or u (the clock is behind): today for the ranking, but not
     * stamped - writing today would date the section back (A8) */
    CHECK(learn_prune_day(0, 86400LL * (TODAY + 5), TODAY, &stamp) == TODAY && !stamp);
    CHECK(learn_prune_day(TODAY + 9, 86400LL * 20300, TODAY, &stamp) == TODAY && !stamp);
    CHECK(learn_prune_day(LEARN_MAX_DAY + 1, 0, TODAY, &stamp) == TODAY && stamp);      /* damaged u */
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

/* ---- 8. v2.2: Wilson score, order rules, clock safety, fast starts --------- */

static void test_score_table(void) {
    static const struct { int t, o; long want; } tab[] = {
        /* results, successes, expected (Wilson lower bound z = 1, millionths) */
        { 0, 0, 0 },          /* never tried */
        { 1, 0, 0 },
        { 20, 0, 0 },
        { 1, 1, 500000 },
        { 2, 2, 666666 },
        { 4, 4, 800000 },
        { 16, 15, 847663 },   /* about 0.85 */
        { 16, 16, 941176 },   /* about 0.94 */
        { 20, 20, 952380 },   /* about 0.95 */
        { 20, 19, 876407 },
        { 10, 5, 349244 },
        { 3, 1, 135643 },
        { 20, 1, 19264 },
    };
    printf("  score table (Wilson lower bound, z = 1):\n");
    for (size_t i = 0; i < sizeof(tab) / sizeof(tab[0]); i++) {
        learn_rec_t r = rec(tab[i].t, tab[i].o, 150, TODAY);
        long s = learn_score_q(&r, TODAY);
        long ref = (long)(wilson_ref(tab[i].o, tab[i].t) * LEARN_SCORE_ONE);
        printf("    %2d/%-2d -> %7ld (%.4f), reference %7ld\n", tab[i].o, tab[i].t, s,
               s / (double)LEARN_SCORE_ONE, ref);
        CHECK(labs(s - tab[i].want) <= 500);          /* the table, to 0.0005 */
        CHECK(labs(s - ref) <= 2);                    /* the formula, to 2e-6 */
    }
    /* every consistent record against the double formula */
    for (int t = 0; t <= 20; t++)
        for (int o = 0; o <= t; o++)
            for (int age = 0; age <= 70; age += 7) {
                learn_rec_t r = rec(t, o, 150, TODAY);
                double w = model_weight(TODAY, TODAY + age) / 65536.0;
                long s = learn_score_q(&r, TODAY + age);
                long ref = (long)(wilson_ref(o * w, t * w) * LEARN_SCORE_ONE);
                CHECK(labs(s - ref) <= 2);
                CHECK((s > 0) == (o > 0) || (o > 0 && s == 0 && t >= 19));
            }
}

static void test_order_rules(void) {
    learn_rec_t r[4];
    int order[4];
    /* a brand-new network: index order, preset 0 first */
    for (int i = 0; i < 4; i++) r[i] = rec(0, 0, 0, 0);
    learn_order(r, 4, TODAY, -1, order);
    CHECK(order[0] == 0 && order[1] == 1 && order[2] == 2 && order[3] == 3);
    CHECK(learn_best(r, 4, TODAY, -1) == -1);
    /* a proven preset outranks an untried one, with or without a speed
     * (a site test records a success without one) and however little weight
     * its success has left */
    r[0] = rec(0, 0, 0, 0);
    r[1] = rec(1, 1, 150, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    r[1] = rec(1, 1, 0, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    r[1] = rec(1, 1, 0, TODAY - 400);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1 && learn_best(r, 2, TODAY, -1) == 1);
    r[1] = rec(20, 1, 300, TODAY);                   /* 1 of 20: still a success */
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    /* an untried preset outranks one with >= 1 result's weight of failures
     * and no success; a failure aged below one result counts as untried */
    r[0] = rec(1, 0, 0, TODAY);
    r[1] = rec(0, 0, 0, 0);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    r[0] = rec(1, 0, 0, TODAY - 1);                  /* 0.95 of a failure */
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 0);
    r[0] = rec(2, 0, 0, TODAY - 14);                 /* exactly one failure left */
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    /* all four classes in one tier */
    r[0] = rec(3, 0, 0, TODAY);                      /* failed */
    r[1] = rec(0, 0, 0, 0);                          /* untried */
    r[2] = rec(20, 1, 0, TODAY);                     /* worked once, no speed */
    r[3] = rec(20, 1, 400, TODAY);                   /* worked once, measured */
    learn_order(r, 4, TODAY, -1, order);
    CHECK(order[0] == 3 && order[1] == 2 && order[2] == 1 && order[3] == 0);
    /* a failing incumbent never jumps ahead of an untried preset */
    learn_order(r, 2, TODAY, 0, order);
    CHECK(order[0] == 1);
    /* 1/1 no longer ties with 15/16: different tiers, speed does not help */
    r[0] = rec(16, 15, 300, TODAY);
    r[1] = rec(1, 1, 100, TODAY);
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 0);
    /* speed counts once: within a tier, speed groups decide; a slower
     * preset with more evidence does not win by score alone */
    r[0] = rec(20, 20, 300, TODAY);                  /* 0.952 */
    r[1] = rec(8, 8, 150, TODAY);                    /* 0.889: same tier, 2x faster */
    learn_order(r, 2, TODAY, -1, order);
    CHECK(order[0] == 1);
    learn_order(r, 2, TODAY, 0, order);              /* incumbent clearly beaten */
    CHECK(order[0] == 1);
    r[1].ms = 260;                                   /* not more than 20% faster */
    learn_order(r, 2, TODAY, 0, order);
    CHECK(order[0] == 0);
}

/* A8: a clock set back and then corrected. */
static void test_clock(void) {
    const int y2000 = 10957;                         /* 2000-01-01 */
    learn_rec_t r = rec(20, 20, 150, TODAY), base = rec(20, 20, 150, TODAY);
    wchar_t out[LEARN_VALUE_CAP], before[LEARN_VALUE_CAP];
    learn_format(&r, before, LEARN_VALUE_CAP);
    /* the app starts with the clock in 2000: the record is loaded ... */
    learn_fix_loaded(&r, y2000);
    learn_format(&r, out, LEARN_VALUE_CAP);
    CHECK(r.day == TODAY && !wcscmp(out, before));   /* not rewritten */
    /* ... one success recorded ... */
    learn_update(&r, 1, 150, y2000);
    CHECK(r.day == TODAY);                           /* never backwards */
    CHECK(r.t100 == 2000 && r.o100 == 2000);
    /* ... the clock is corrected: the history is all there */
    CHECK(learn_score_q(&r, TODAY + 1) >= learn_score_q(&base, TODAY + 1));
    CHECK(learn_score_q(&r, TODAY + 1) > 940000);
    /* a failure, ageing and the order with the clock behind */
    learn_update(&r, 0, 0, y2000 + 3);
    CHECK(r.day == TODAY && r.t100 == 2000 && r.o100 == 1900);
    learn_age(&r, y2000 + 9);
    CHECK(r.day == TODAY && r.t100 == 2000);
    /* a jump far ahead applies at most LEARN_MAX_STEP_AGE days at once:
     * 20/20 keeps about one result's weight (v2.1: 1/100), so it still
     * ranks above a single fresh success */
    {
        learn_rec_t a = rec(20, 20, 150, TODAY), one = rec(1, 1, 150, TODAY + 5000);
        learn_update(&a, 1, 150, TODAY + 5000);
        CHECK(a.t100 == a.o100 && a.t100 >= 190 && a.day == TODAY + 5000);
        CHECK(learn_score_q(&a, TODAY + 5000) > learn_score_q(&one, TODAY + 5000) + 100000);
        a = rec(20, 20, 150, TODAY);
        learn_age(&a, TODAY + 5000);
        CHECK(a.t100 >= 95 && learn_score_q(&a, TODAY + 5000) >= 480000);
        /* the jump is capped, ordinary ageing is not: 30 daily steps of 10
         * days age like 300 days */
        a = rec(20, 0, 0, TODAY);
        for (int d = 1; d <= 30; d++) learn_age(&a, TODAY + 10 * d);
        CHECK(a.t100 <= 2);
    }
    /* invalid todays never move the day */
    r = rec(5, 5, 150, TODAY);
    learn_update(&r, 1, 150, 0);
    CHECK(r.day == TODAY);
    learn_update(&r, 1, 150, -3);
    CHECK(r.day == TODAY);
    learn_update(&r, 1, 150, LEARN_MAX_DAY + 1);
    CHECK(r.day == TODAY);
    CHECK(learn_score_q(&r, -5) > 0 && learn_score_q(&r, LEARN_MAX_DAY + 7) > 0);
}

/* A11: a verified fast start counts as a success at most once a day. */
static void test_fast(void) {
    learn_rec_t r = rec(4, 4, 150, TODAY - 1), back;
    wchar_t out[LEARN_VALUE_CAP];
    CHECK(learn_update_fast(&r, 120, TODAY) == 1);
    CHECK(r.fast_day == TODAY && r.day == TODAY && r.o100 > 380);
    {
        learn_rec_t same = r;
        CHECK(learn_update_fast(&r, 100, TODAY) == 0);         /* second one today */
        CHECK(!memcmp(&same, &r, sizeof(r)));                   /* untouched */
    }
    /* stored and read back as the seventh field */
    learn_format(&r, out, LEARN_VALUE_CAP);
    CHECK(learn_parse(out, &back) == 1 && back.fast_day == TODAY);
    CHECK(learn_update_fast(&back, 100, TODAY) == 0);
    CHECK(learn_update_fast(&back, 100, TODAY + 1) == 1 && back.fast_day == TODAY + 1);
    /* other results do not use up the day, and do not reset it */
    r = rec(4, 4, 150, TODAY);
    learn_update(&r, 1, 150, TODAY);
    CHECK(r.fast_day == 0 && learn_update_fast(&r, 150, TODAY) == 1);
    learn_update(&r, 0, 0, TODAY);
    CHECK(r.fast_day == TODAY && learn_update_fast(&r, 150, TODAY) == 0);
    /* a never-tried preset (fast starts need a success, but be safe) */
    r = rec(0, 0, 0, 0);
    CHECK(learn_update_fast(&r, 150, TODAY) == 1 && r.trials == 1 && r.ok == 1);
    /* no valid day: nothing can be limited, nothing is counted */
    r = rec(4, 4, 150, TODAY);
    CHECK(learn_update_fast(&r, 150, 0) == 0 && r.t100 == 400);
    /* the clock went back: the first fast start of that "day" counts, the
     * record's day stays */
    r = rec(4, 4, 150, TODAY);
    r.fast_day = TODAY;
    CHECK(learn_update_fast(&r, 150, TODAY - 100) == 1 && r.fast_day == TODAY - 100 && r.day == TODAY);
    /* a resume every hour for 30 days: 30 successes, not 720 */
    {
        learn_rec_t a = rec(0, 0, 0, 0);
        int n = 0;
        for (int h = 0; h < 30 * 24; h++) n += learn_update_fast(&a, 150, TODAY + h / 24);
        CHECK(n == 30);
    }
}

/* Properties every order must have (learn.h, learn_order and learn_class):
 *  - a permutation, the same for the same input (deterministic);
 *  - classes never go back along the order: no NONE (untried) preset before
 *    a WORKED one, no FAILED preset before any other;
 *  - the incumbent rule: with a valid incumbent the order is the one without
 *    an incumbent, except that the incumbent is moved to the front exactly
 *    when it is WORKED, its rank score (FAILED: 0) is within LEARN_TIER of
 *    the highest, and no other preset within LEARN_TIER of the highest has a
 *    measured speed more than 20% faster than the incumbent's (only checked
 *    when the incumbent has a speed);
 *  - learn_best is the first preset when it is WORKED, else -1. */
static void order_props(const learn_rec_t *r, int n, int today, int inc) {
    int o0[LEARN_MAX_PRESETS], o1[LEARN_MAX_PRESETS], o2[LEARN_MAX_PRESETS], cls[LEARN_MAX_PRESETS];
    long sc[LEARN_MAX_PRESETS], top = -1;
    int ms[LEARN_MAX_PRESETS];
    learn_order(r, n, today, -1, o0);
    learn_order(r, n, today, inc, o1);
    learn_order(r, n, today, inc, o2);
    CHECK(is_perm(o0, n) && is_perm(o1, n));
    CHECK(!memcmp(o1, o2, sizeof(int) * (size_t)n));
    for (int i = 0; i < n; i++) {
        cls[i] = learn_class(&r[i], today);
        sc[i] = cls[i] == LEARN_CLASS_FAILED ? 0 : learn_score_q(&r[i], today);
        ms[i] = cls[i] == LEARN_CLASS_WORKED ? (r[i].ms < 0 ? 0 : r[i].ms > LEARN_MAX_MS ? LEARN_MAX_MS : r[i].ms) : 0;
        if (sc[i] > top) top = sc[i];
    }
    for (int i = 1; i < n; i++) {
        CHECK(cls[o0[i - 1]] <= cls[o0[i]]);
        CHECK(cls[o1[i - 1]] <= cls[o1[i]]);
    }
    {
        int moved = 0;
        if (inc >= 0 && inc < n && cls[inc] == LEARN_CLASS_WORKED && sc[inc] >= top - LEARN_TIER) {
            moved = 1;
            if (ms[inc] > 0)
                for (int i = 0; i < n; i++)
                    if (i != inc && sc[i] >= top - LEARN_TIER && ms[i] > 0 &&
                        (long long)ms[i] * 10 < (long long)ms[inc] * 8)
                        moved = 0;
        }
        if (!moved) {
            CHECK(!memcmp(o0, o1, sizeof(int) * (size_t)n));
        } else {
            int k = 1;
            CHECK(o1[0] == inc);
            for (int i = 0; i < n; i++)
                if (o0[i] != inc) { CHECK(o1[k] == o0[i]); k++; }
        }
    }
    {
        int b = learn_best(r, n, today, inc);
        CHECK(b == (cls[o1[0]] == LEARN_CLASS_WORKED ? o1[0] : -1));
    }
}

/* A preset that fails for good must not stay ahead of untried ones (review
 * of the first v2.2 draft: rounding to nearest kept o100 = 5 for ever). */
static void test_dead_preset(void) {
    learn_rec_t r[3];
    int order[3], prev = LEARN_CLASS_WORKED, failed_at = -1, zero_at = -1;
    r[0] = rec(0, 0, 0, 0);
    for (int i = 0; i < 20; i++) learn_update(&r[0], 1, 150, TODAY);
    for (int i = 0; i < 300; i++) {
        int c;
        learn_update(&r[0], 0, 0, TODAY + i / 3);
        c = learn_class(&r[0], TODAY + i / 3);
        CHECK(c >= prev);                 /* failures never move it back to WORKED */
        prev = c;
        if (c == LEARN_CLASS_FAILED && failed_at < 0) failed_at = i + 1;
        if (r[0].o100 == 0 && zero_at < 0) zero_at = i + 1;
    }
    printf("  dead preset: 20 ok then 300 failed over 100 days: o100 %d t100 %d score %ld class %d"
           " (FAILED after %d failures, o100 = 0 after %d)\n",
           r[0].o100, r[0].t100, learn_score_q(&r[0], TODAY + 100), learn_class(&r[0], TODAY + 100),
           failed_at, zero_at);
    CHECK(failed_at > 0 && failed_at <= 60);
    CHECK(r[0].o100 == 0);               /* rounded down: it does reach 0 */
    CHECK(learn_class(&r[0], TODAY + 100) == LEARN_CLASS_FAILED);
    r[1] = rec(0, 0, 0, 0);
    r[2] = rec(0, 0, 0, 0);
    learn_order(r, 3, TODAY + 100, -1, order);
    CHECK(order[0] == 1 && order[1] == 2 && order[2] == 0);
    CHECK(learn_best(r, 3, TODAY + 100, -1) == -1);
    CHECK(learn_best(r, 3, TODAY + 100, 0) == -1);   /* also as the incumbent */
    CHECK(learn_best(r, 1, TODAY + 100, -1) == -1);  /* the only preset with history */
    /* the same with the success still a few hundredths (the floor alone):
     * 20 ok, 300 failed in the old rounding left o100 = 5 of 1554 */
    {
        learn_rec_t d = rec(16, 1, 150, TODAY);
        d.t100 = 1554; d.o100 = 5;
        CHECK(learn_score_q(&d, TODAY) < LEARN_SCORE_FLOOR && learn_score_q(&d, TODAY) > 0);
        CHECK(learn_class(&d, TODAY) == LEARN_CLASS_FAILED);
        r[0] = d;
        learn_order(r, 2, TODAY, 0, order);
        CHECK(order[0] == 1 && learn_best(r, 2, TODAY, 0) == -1);
    }
    /* a single success aged every day for 400 days is still a success and
     * first on its network (also aged in one step: learn_order rules) */
    {
        learn_rec_t a = rec(1, 1, 150, TODAY);
        for (int d = 1; d <= 400; d++) learn_age(&a, TODAY + d);
        CHECK(a.o100 >= 1 && learn_class(&a, TODAY + 400) == LEARN_CLASS_WORKED);
        r[0] = rec(0, 0, 0, 0);
        r[1] = a;
        learn_order(r, 2, TODAY + 400, -1, order);
        CHECK(order[0] == 1 && learn_best(r, 2, TODAY + 400, -1) == 1);
        a = rec(1, 1, 150, TODAY - 400);
        printf("  one success aged 400 days in one step: score %ld (floor %d)\n",
               learn_score_q(&a, TODAY), LEARN_SCORE_FLOOR);
        CHECK(learn_score_q(&a, TODAY) > LEARN_SCORE_FLOOR);
    }
    /* an idle dead preset never comes back: 20 successes, failures until it
     * is FAILED, then no results at all (re-check of the second draft: at 60
     * idle days the aged failures weighed < 1 and it was WORKED again) */
    {
        static const int idle[] = { 0, 30, 50, 60, 61, 70, 120, 400 };
        learn_rec_t d = rec(0, 0, 0, 0);
        int n = 0, day = TODAY;
        for (int i = 0; i < 20; i++) learn_update(&d, 1, 150, day);
        while (learn_class(&d, day) != LEARN_CLASS_FAILED && n < 500) {
            learn_update(&d, 0, 0, day);
            n++;
        }
        printf("  idle dead preset: FAILED after %d failures (o100 %d, t100 %d)\n", n, d.o100, d.t100);
        CHECK(learn_class(&d, day) == LEARN_CLASS_FAILED);
        r[0] = d;
        r[1] = rec(0, 0, 0, 0);
        r[2] = rec(1, 0, 0, day);
        for (size_t k = 0; k < sizeof(idle) / sizeof(idle[0]); k++) {
            int c = learn_class(&r[0], day + idle[k]);
            CHECK(c != LEARN_CLASS_WORKED);
            CHECK(learn_best(r, 3, day + idle[k], -1) == -1);
            CHECK(learn_best(r, 3, day + idle[k], 0) == -1);
            learn_order(r, 3, day + idle[k], 0, order);
            if (c == LEARN_CLASS_FAILED)
                CHECK(order[0] == 1);       /* behind the untried preset */
            else                            /* faded to no evidence: index order */
                CHECK(c == LEARN_CLASS_NONE && idle[k] >= 50 && order[0] == 0 && order[1] == 1);
        }
    }
    /* exhaustive: no record (o <= t <= 2000) that is FAILED today is WORKED
     * after any idle time; ages past LEARN_MAX_STEP_AGE are the same as it */
    {
        long failed = 0, revived = 0;
        for (int t = 1; t <= 2000; t++)
            for (int o = 0; o <= t; o++) {
                learn_rec_t a = rec(20, o > 0, 150, TODAY);
                a.t100 = t;
                a.o100 = o;
                if (learn_class(&a, TODAY) != LEARN_CLASS_FAILED) continue;
                failed++;
                for (int age = 1; age <= LEARN_MAX_STEP_AGE; age++)
                    if (learn_class(&a, TODAY + age) == LEARN_CLASS_WORKED) { revived++; break; }
                CHECK(learn_class(&a, TODAY + 400) == learn_class(&a, TODAY + LEARN_MAX_STEP_AGE));
            }
        printf("  idle revival: %ld records FAILED today, %ld WORKED after idling\n", failed, revived);
        CHECK(failed > 0 && revived == 0);
    }
    /* a single faded success with nothing against it stays WORKED */
    {
        learn_rec_t a = rec(1, 1, 150, TODAY);
        a.t100 = 1; a.o100 = 1;
        CHECK(learn_class(&a, TODAY) == LEARN_CLASS_WORKED);
        CHECK(learn_class(&a, TODAY + 400) == LEARN_CLASS_WORKED);
    }
    /* weak but real: 1 of 20 stays WORKED (0.019 > 0.01) */
    {
        learn_rec_t a = rec(20, 1, 300, TODAY);
        CHECK(learn_class(&a, TODAY) == LEARN_CLASS_WORKED);
    }
    /* monotonic across the floor: a success never moves a record to a later
     * class, a failure never to an earlier one; random histories straddling
     * the floor (a few successes among many failures) */
    for (int c = 0; c < 30000; c++) {
        learn_rec_t a = rec(0, 0, 0, 0), s, f;
        int len = 1 + (int)(rnd() % 80), p = (int)(rnd() % 120), day = TODAY, cs, cf, c0;
        for (int k = 0; k < len; k++) {
            day = TODAY + (int)(rnd() % 3) + k / 4;
            learn_update(&a, chance(p), 100 + (int)(rnd() % 200), day);
        }
        day += (int)(rnd() % 90);
        c0 = learn_class(&a, day);
        s = a; f = a;
        learn_update(&s, 1, 150, day);
        learn_update(&f, 0, 0, day);
        cs = learn_class(&s, day);
        cf = learn_class(&f, day);
        CHECK(cs <= c0);
        CHECK(cf >= c0);
        /* a fresh success always clears the floor: the history holds at
         * most ~20 results, and 1 of 20 scores 0.019 */
        CHECK(cs == LEARN_CLASS_WORKED);
        CHECK(cf != LEARN_CLASS_NONE);    /* a fresh failure is evidence */
    }
}

/* Damaged values of every kind keep ranking sane. */
static void test_robust(void) {
    static const int vals[] = { 0, 1, -1, 99, 100, 101, 1999, 2000, 2001, 20, 21, 60001,
                                LEARN_MAX_DAY, LEARN_MAX_DAY + 1, 2147483647, -2147483647 - 1 };
    const int nv = (int)(sizeof(vals) / sizeof(vals[0]));
    for (int c = 0; c < 40000; c++) {
        learn_rec_t r[6];
        int order[6], seen = 0;
        for (int i = 0; i < 6; i++) {
            r[i].trials = vals[rnd() % (unsigned)nv];
            r[i].ok = vals[rnd() % (unsigned)nv];
            r[i].ms = vals[rnd() % (unsigned)nv];
            r[i].day = vals[rnd() % (unsigned)nv];
            r[i].t100 = vals[rnd() % (unsigned)nv];
            r[i].o100 = vals[rnd() % (unsigned)nv];
            r[i].fast_day = vals[rnd() % (unsigned)nv];
        }
        learn_order(r, 6, TODAY, (int)(rnd() % 8) - 1, order);
        CHECK(is_perm(order, 6));
        order_props(r, 6, TODAY, (int)(rnd() % 8) - 1);
        for (int i = 0; i < 6; i++) {
            long s = learn_score_q(&r[i], TODAY);
            learn_rec_t a = r[i];
            CHECK(score_ok(s));
            learn_update_fast(&a, vals[rnd() % (unsigned)nv], TODAY);
            learn_update(&a, (int)(rnd() & 1), vals[rnd() % (unsigned)nv], TODAY);
            if (!sane(&a)) seen++;
        }
        CHECK(seen == 0);
        {
            int b = learn_best(r, 6, TODAY, -1);
            CHECK(b >= -1 && b < 6);
        }
    }
    /* huge stored fields: a record, a sane one, ranked */
    {
        learn_rec_t r[2];
        int order[2];
        CHECK(learn_parse(L"999999999999,999999999999,999999999999,999999999999,999999999999,999999999999,999999999999", &r[0]) == 2);
        CHECK(sane(&r[0]) && r[0].fast_day == 0);
        CHECK(learn_parse(L"-1,0,0,0,0,0,0", &r[1]) == 0);
        learn_order(r, 2, TODAY, 0, order);
        CHECK(is_perm(order, 2) && order[0] == 0);
    }
    /* realistic histories: random result streams per preset, some aged */
    for (int c = 0; c < 20000; c++) {
        learn_rec_t r[8];
        int n = 1 + (int)(rnd() % 8), today = TODAY + 200;
        for (int i = 0; i < n; i++) {
            int len = (int)(rnd() % 4 == 0 ? 0 : rnd() % 60), p = (int)(rnd() % 1001),
                start = TODAY + (int)(rnd() % 200), ms;
            r[i] = rec(0, 0, 0, 0);
            for (int k = 0; k < len; k++) {
                ms = 80 + (int)(rnd() % 300);
                learn_update(&r[i], chance(p), ms, start + k / 5);
            }
        }
        order_props(r, n, today, (int)(rnd() % (unsigned)(n + 2)) - 1);
    }
}

/* ---- 3.0.0: "the provider changed its method" (learn_reduce) --------------- */
static unsigned long long rs2 = 0x9E3779B97F4A7C15ull;
static unsigned rnd2(void) { rs2 ^= rs2 << 13; rs2 ^= rs2 >> 7; rs2 ^= rs2 << 17; return (unsigned)(rs2 >> 33); }

static void test_reduce(void) {
    learn_rec_t r, before, plain;
    long s0, s1;
    /* a long, good history: cut to 4 results, the rate kept */
    r = rec(20, 19, 150, TODAY);
    r.fast_day = TODAY - 1;
    before = r;
    s0 = learn_score_q(&r, TODAY);
    CHECK(learn_reduce(&r, LEARN_REDUCE_T100, TODAY) == 1);
    CHECK(sane(&r));
    CHECK(r.t100 == 400 && r.o100 == 380);              /* 19/20 = 380/400 */
    CHECK(r.ms == 150 && r.day == TODAY && r.fast_day == TODAY - 1);
    CHECK(r.ok > 0 && r.trials >= r.ok);
    s1 = learn_score_q(&r, TODAY);
    CHECK(s1 < s0);                                     /* less evidence: a lower bound lower */
    /* the next failures now weigh much more than on the long history */
    plain = before;
    learn_update(&plain, 0, 0, TODAY);
    learn_update(&plain, 0, 0, TODAY);
    learn_update(&r, 0, 0, TODAY);
    learn_update(&r, 0, 0, TODAY);
    CHECK(learn_score_q(&r, TODAY) < learn_score_q(&plain, TODAY));
    CHECK(r.t100 < 600);                                /* 400 x 0.95^2 + 200, grows back slowly */
    /* already light, or never tried: left exactly as it was */
    r = rec(3, 3, 120, TODAY);
    before = r;
    CHECK(learn_reduce(&r, LEARN_REDUCE_T100, TODAY) == 0);
    CHECK(!memcmp(&r, &before, sizeof(r)));
    r = rec(4, 2, 120, TODAY);
    before = r;
    CHECK(learn_reduce(&r, LEARN_REDUCE_T100, TODAY) == 0);   /* exactly 400 */
    CHECK(!memcmp(&r, &before, sizeof(r)));
    r = rec(0, 0, 0, 0);
    before = r;
    CHECK(learn_reduce(&r, LEARN_REDUCE_T100, TODAY) == 0);
    CHECK(!memcmp(&r, &before, sizeof(r)));
    /* only failures stay only failures; a single success is not rounded away */
    r = rec(20, 0, 0, TODAY);
    CHECK(learn_reduce(&r, LEARN_REDUCE_T100, TODAY) == 1 && r.o100 == 0 && r.ok == 0 && r.t100 == 400 && sane(&r));
    r = rec(20, 1, 150, TODAY);
    CHECK(learn_reduce(&r, LEARN_REDUCE_T100, TODAY) == 1 && r.o100 == 20 && r.t100 == 400 && r.ok > 0 && sane(&r));
    /* an old record is aged first; the day never goes back */
    r = rec(20, 19, 150, TODAY - 30);
    CHECK(learn_reduce(&r, LEARN_REDUCE_T100, TODAY) == 1 && sane(&r));
    CHECK(r.day >= TODAY - 30 && r.day <= TODAY && r.t100 <= 400);
    r = rec(20, 19, 150, TODAY);
    CHECK(learn_reduce(&r, LEARN_REDUCE_T100, TODAY - 5) == 1 && r.day == TODAY);   /* clock behind */
    /* the cap is clamped to 1..2000 */
    r = rec(20, 19, 150, TODAY);
    CHECK(learn_reduce(&r, 99999, TODAY) == 0);          /* 2000: nothing to cut */
    r = rec(20, 19, 150, TODAY);
    CHECK(learn_reduce(&r, -7, TODAY) == 1 && r.t100 == 1 && sane(&r));
    /* random histories: always consistent, never heavier than the cap, the
     * rate of the aged record kept to rounding */
    for (int k = 0; k < 3000; k++) {
        learn_rec_t a;
        int n = 1 + (int)(rnd2() % 60), day = TODAY - (int)(rnd2() % 90), p = 500 + (int)(rnd2() % 501);
        memset(&r, 0, sizeof(r));
        for (int i = 0; i < n; i++) learn_update(&r, (int)(rnd2() % 1000) < p, 100 + (int)(rnd2() % 300), day + i / 4);
        a = r;
        learn_age(&a, TODAY);
        if (learn_reduce(&r, LEARN_REDUCE_T100, TODAY)) {
            long long lhs = (long long)r.o100 * a.t100, rhs = (long long)a.o100 * r.t100;
            CHECK(sane(&r) && r.t100 <= LEARN_REDUCE_T100 && r.t100 >= LEARN_REDUCE_T100 - 1);
            CHECK(llabs(lhs - rhs) <= (long long)a.t100 * 2);   /* within 2/100 of a result */
            CHECK((r.ok > 0) == (a.ok > 0));
        } else {
            CHECK(a.t100 <= LEARN_REDUCE_T100);
        }
    }
}

/* K4 rounds 3/4: the peek's cache (smart_network_peek) - key equality,
 * invalidation, age; only a MAC-based answer for a tuple with a route, a
 * creation time and the table's gateway MAC is ever cached */
static learn_route_key_t rkey(int fam, unsigned char gw_last, unsigned if_index, unsigned char src_last,
                              unsigned long long stamp) {
    learn_route_key_t k;
    memset(&k, 0, sizeof(k));
    k.has_route = 1;
    k.family = fam;
    k.if_index = if_index;
    k.next_hop[0] = 192; k.next_hop[1] = 168; k.next_hop[2] = 1; k.next_hop[3] = gw_last;
    k.src_family = 4;
    k.src[0] = 192; k.src[1] = 168; k.src[2] = 1; k.src[3] = src_last;
    k.stamp = stamp;
    k.has_mac = 1;
    k.mac[0] = 0x00; k.mac[1] = 0x11; k.mac[2] = 0x22; k.mac[3] = 0xaa; k.mac[4] = 0xbb; k.mac[5] = 0xcc;
    return k;
}

static void test_peek_cache(void) {
    const unsigned long long T = 5000000;   /* injected clock (ms) */
    learn_peek_cache_t c;
    learn_route_key_t a = rkey(4, 1, 7, 20, 1000), b;
    wchar_t out[LEARN_ID_CAP];
    learn_peek_drop(&c);
    CHECK(learn_peek_get(&c, &a, T, out, LEARN_ID_CAP) == -1);           /* empty: miss */
    learn_peek_put(&c, &a, LEARN_SRC_MAC, L"001122aabbcc", T);
    out[0] = 0;
    CHECK(learn_peek_get(&c, &a, T, out, LEARN_ID_CAP) == 1 && !wcscmp(out, L"001122aabbcc"));   /* hit */
    /* scenario: a WSL / Hyper-V adapter flaps - the default route, its source
     * address, that address's creation time and the router's MAC in the
     * table are unchanged: hit, so no resolution (it may block for seconds) */
    b = rkey(4, 1, 7, 20, 1000);
    b.next_hop[10] = 0x55;   /* past the family's length: not part of the tuple */
    CHECK(learn_route_key_eq(&a, &b) && learn_peek_get(&c, &b, T + 1000, out, LEARN_ID_CAP) == 1);
    /* every part of the tuple matters */
    b = rkey(4, 2, 7, 20, 1000);  CHECK(!learn_route_key_eq(&a, &b) && learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);
    b = rkey(4, 1, 8, 20, 1000);  CHECK(!learn_route_key_eq(&a, &b) && learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);
    b = rkey(4, 1, 7, 21, 1000);  CHECK(!learn_route_key_eq(&a, &b) && learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);
    /* a reconnect (even to another network with the same gateway address)
     * re-creates the local address: another creation time, a miss */
    b = rkey(4, 1, 7, 20, 1001);  CHECK(!learn_route_key_eq(&a, &b) && learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);
    b = rkey(6, 1, 7, 20, 1000);  CHECK(!learn_route_key_eq(&a, &b));
    b = a; b.src_family = 6;      CHECK(!learn_route_key_eq(&a, &b));
    b = a; b.has_route = 0;       CHECK(!learn_route_key_eq(&a, &b));
    /* round 4: two routers with one address behind one surviving address
     * object (static IPv4, cable moved between two 192.168.1.1 routers):
     * the table's MAC tells them apart */
    b = a; b.mac[5] = 0xcd;       CHECK(!learn_route_key_eq(&a, &b) && learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);
    /* no usable MAC in the table (Stale / Probe / missing): a miss, so the
     * full look-up runs */
    b = a; b.has_mac = 0;
    CHECK(!learn_route_key_eq(&a, &b) && !learn_route_key_cacheable(&b) &&
          learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);
    /* age: kept LEARN_PEEK_TTL_MS at most; a clock going back is a miss */
    CHECK(learn_peek_get(&c, &a, T + LEARN_PEEK_TTL_MS - 1, out, LEARN_ID_CAP) == 1);
    CHECK(learn_peek_get(&c, &a, T + LEARN_PEEK_TTL_MS, out, LEARN_ID_CAP) == -1);
    CHECK(learn_peek_get(&c, &a, T - 1, out, LEARN_ID_CAP) == -1);
    learn_peek_put(&c, &a, LEARN_SRC_MAC, L"001122aabbcc", T + LEARN_PEEK_TTL_MS);   /* asked again: fresh */
    CHECK(learn_peek_get(&c, &a, T + LEARN_PEEK_TTL_MS + 1, out, LEARN_ID_CAP) == 1);
    /* invalidation: dropped (the event consumed, resume, the network identified) */
    learn_peek_drop(&c);
    CHECK(learn_peek_get(&c, &a, T, out, LEARN_ID_CAP) == -1);
    /* round 4: only a MAC-based answer is cached. "unknown" and the
     * fall-backs for a MAC that could not be read for a moment (the
     * gateway's address, the last id, the adapter) are not: cached, a
     * gateway-address id would read as another network (OTHER) on every
     * later peek of the start. They drop an older entry too. */
    {
        static const int srcs[] = { LEARN_SRC_UNKNOWN, LEARN_SRC_PREV, LEARN_SRC_GW, LEARN_SRC_IFACE };
        for (size_t i = 0; i < sizeof(srcs) / sizeof(srcs[0]); i++) {
            learn_peek_put(&c, &a, LEARN_SRC_MAC, L"001122aabbcc", T);
            learn_peek_put(&c, &a, srcs[i], srcs[i] == LEARN_SRC_UNKNOWN ? L"unknown" : L"gw-c0a80101", T);
            CHECK(!c.valid && learn_peek_get(&c, &a, T, out, LEARN_ID_CAP) == -1);
        }
    }
    learn_peek_put(&c, &a, LEARN_SRC_MAC, L"", T);    /* no id: nothing to keep */
    CHECK(!c.valid);
    /* never cached: no creation time (a reconnect could not be told), no
     * route, no MAC from the table */
    b = rkey(4, 1, 7, 20, 0);
    learn_peek_put(&c, &b, LEARN_SRC_MAC, L"001122aabbcc", T);
    CHECK(!c.valid && learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);
    b = a; b.has_mac = 0;
    learn_peek_put(&c, &b, LEARN_SRC_MAC, L"001122aabbcc", T);
    CHECK(!c.valid);
    b = rkey(4, 1, 7, 20, 0);
    learn_peek_put(&c, &a, LEARN_SRC_MAC, L"001122aabbcc", T);
    CHECK(learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);           /* valid cache, uncacheable key: miss */
    b = a; b.has_route = 0;
    CHECK(learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == -1);
    /* a newer answer for another tuple replaces the old one */
    b = rkey(4, 9, 3, 30, 2000);
    learn_peek_put(&c, &b, LEARN_SRC_MAC, L"ddeeff001122", T);
    CHECK(learn_peek_get(&c, &a, T, out, LEARN_ID_CAP) == -1 && learn_peek_get(&c, &b, T, out, LEARN_ID_CAP) == 1 &&
          !wcscmp(out, L"ddeeff001122"));
    /* a small buffer is terminated */
    {
        wchar_t small[4];
        CHECK(learn_peek_get(&c, &b, T, small, 4) == 1 && small[3] == 0 && !wcscmp(small, L"dde"));
    }
}

int main(void) {
    test_score_table();
    test_order_rules();
    test_clock();
    test_fast();
    test_dead_preset();
    test_robust();
    test_parse_old_lines();
    test_forgetting();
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
    test_peek_cache();
    test_section();
    test_day();
    test_reduce();   /* last, with its own generator: the other tests' random sequences stay as they were */
    if (fails) {
        printf("%d of %d checks FAILED\n", fails, checks);
        return 1;
    }
    printf("learn_test: all %d checks passed\n", checks);
    return 0;
}
