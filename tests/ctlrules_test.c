/* MSVC: /Isrc/app tests/ctlrules_test.c src/app/ctlrules.c */
/*
 * Tests the controller rules in src/app/ctlrules.c (pure logic): partial
 * mode and the watchdog verdict (A1), the crash restart (A2), a trial that
 * opened nothing (A3), the fast round's slots (A4), built-in targets vs the
 * user's sites (A5), recording a confirmed failure during a network change
 * (A6), the window's rows after learning a site (A10), the double-counted
 * failure and config_save's changed keys (A11). Each expectation is written
 * from the rule as the header states it, and the named cases are the bug
 * scenarios of docs/arastirma/ogrenme-ve-hatalar.md part 1 A.
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "ctlrules.h"

static int fails, checks;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; if (fails < 40) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

/* ---------- A1 ---------- */
static ctl_health_t health_model(int partial, int last, int score, int nreq, int streak, int rescans,
                                 unsigned long since, int *st) {
    int n = nreq < 1 ? 1 : nreq, sh = rescans < 0 ? 0 : rescans > 4 ? 4 : rescans;
    *st = 0;
    if (!partial) return score >= n ? CTL_HEALTH_OK : CTL_HEALTH_FAIL;
    if (score >= n) return CTL_HEALTH_FULL;
    if (score < last) return CTL_HEALTH_FAIL;
    if (since >= CTL_PARTIAL_MAX_S) return CTL_HEALTH_STALE;
    if (score > last) return CTL_HEALTH_OK;
    if (streak + 1 >= (CTL_PARTIAL_STREAK << sh)) return CTL_HEALTH_STALE;
    *st = streak + 1;
    return CTL_HEALTH_OK;
}

static void test_health(void) {
    static const unsigned long sinces[] = { 0ul, 1ul, 3599ul, CTL_PARTIAL_MAX_S - 1, CTL_PARTIAL_MAX_S,
                                            CTL_PARTIAL_MAX_S + 1, 0xFFFFFFFFul };
    int st;
    /* every combination over small ranges */
    for (int partial = 0; partial <= 1; partial++)
    for (int nreq = 0; nreq <= 4; nreq++)
    for (int last = 0; last <= 4; last++)
    for (int score = 0; score <= 5; score++)
    for (int streak = 0; streak <= 50; streak++)
    for (int rescans = 0; rescans <= 6; rescans++)
    for (size_t si = 0; si < sizeof(sinces) / sizeof(sinces[0]); si++) {
        int want_st, got_st = -7;
        ctl_health_t want = health_model(partial, last, score, nreq, streak, rescans, sinces[si], &want_st);
        ctl_health_t got = ctl_health(partial, last, score, nreq, streak, rescans, sinces[si], &got_st);
        checks++;
        if (got != want || got_st != want_st) {
            if (++fails < 40)
                printf("FAIL health partial=%d last=%d score=%d/%d streak=%d rescans=%d since=%lu -> %d/%d "
                       "(want %d/%d)\n", partial, last, score, nreq, streak, rescans, sinces[si], got, got_st,
                       want, want_st);
        }
    }
    /* Scenario 1 (old: "healthy" for ever): no preset worked, partial at 0/3.
     * Rounds with nothing open are "not better": the third one rescans. */
    CHECK(ctl_health(1, 0, 0, 3, 0, 0, 600, &st) == CTL_HEALTH_OK && st == 1, "s1 first");
    CHECK(ctl_health(1, 0, 0, 3, 1, 0, 1200, &st) == CTL_HEALTH_OK && st == 2, "s1 second");
    CHECK(ctl_health(1, 0, 0, 3, 2, 0, 1800, &st) == CTL_HEALTH_STALE, "s1 third rescans");
    /* after a rescan that ended partial again the streak doubles */
    CHECK(ctl_health(1, 0, 0, 3, 2, 1, 1800, &st) == CTL_HEALTH_OK && st == 3, "s1 backoff 6");
    CHECK(ctl_health(1, 0, 0, 3, 5, 1, 3600, &st) == CTL_HEALTH_STALE, "s1 backoff 6 reached");
    CHECK(ctl_health(1, 0, 0, 3, 46, 9, 1000, &st) == CTL_HEALTH_OK, "s1 backoff capped at 48");
    CHECK(ctl_health(1, 0, 0, 3, 47, 9, 1000, &st) == CTL_HEALTH_STALE, "s1 backoff 48 reached");
    /* the time bound whatever the streak (watchdog up to 240 min) */
    CHECK(ctl_health(1, 0, 0, 3, 0, 4, CTL_PARTIAL_MAX_S, &st) == CTL_HEALTH_STALE, "6 h bound");
    CHECK(ctl_health(1, 1, 2, 3, 0, 0, CTL_PARTIAL_MAX_S, &st) == CTL_HEALTH_STALE, "6 h bound when better");
    /* Scenario 2 (old: "Kısmen aktif" for ever): partial at 2/3, later 3/3 */
    CHECK(ctl_health(1, 2, 3, 3, 0, 0, 600, &st) == CTL_HEALTH_FULL && st == 0, "s2 back to active");
    CHECK(ctl_health(1, 2, 1, 3, 0, 0, 600, &st) == CTL_HEALTH_FAIL, "s2 worse");
    CHECK(ctl_health(1, 2, 2, 3, 0, 0, 600, &st) == CTL_HEALTH_OK && st == 1, "s2 same");
    /* not partial: all or nothing; nreq 0 counts as 1 */
    CHECK(ctl_health(0, 0, 3, 3, 0, 0, 0, &st) == CTL_HEALTH_OK, "active ok");
    CHECK(ctl_health(0, 0, 2, 3, 0, 0, 0, &st) == CTL_HEALTH_FAIL, "active fail");
    CHECK(ctl_health(0, 0, 0, 0, 0, 0, 0, &st) == CTL_HEALTH_FAIL, "nreq 0 is never healthy at 0");
}

/* ---------- A2 ---------- */
static void test_crash(void) {
    for (int am = 0; am <= 1; am++)
    for (int f = 0; f <= 6; f++)
    for (int run = -2; run <= 11; run++)
    for (int pre = -1; pre <= 10; pre++) {
        int p = -9, wp;
        ctl_crash_t want, got = ctl_crash_action(am, f, run, pre, 10, &p);
        int pv = pre >= 0 && pre < 10 ? pre : 0;
        if (f > 3) { want = am ? CTL_CRASH_SCAN : CTL_CRASH_GIVE_UP; wp = -1; }
        else if (am) { want = CTL_CRASH_RESTART; wp = run >= 0 && run < 10 ? run : pv; }
        else { want = CTL_CRASH_MANUAL; wp = pv; }
        CHECK(got == want && p == wp, "crash auto=%d fails=%d run=%d preset=%d -> %d/%d want %d/%d", am, f, run,
              pre, got, p, want, wp);
    }
    /* the bug: automatic mode restarted through the manual start */
    {
        int p;
        CHECK(ctl_crash_action(1, 1, 4, 0, 10, &p) == CTL_CRASH_RESTART && p == 4, "auto crash -> restart rule");
    }
}

/* ---------- A3, A6, A11 (records) ---------- */
static void test_records(void) {
    CHECK(ctl_zero_trial(1, -1) == CTL_TRIAL_RECORD, "link ok with engine");
    CHECK(ctl_zero_trial(1, 0) == CTL_TRIAL_RECORD, "link ok with engine (off ignored)");
    CHECK(ctl_zero_trial(0, -1) == CTL_TRIAL_CHECK_OFF, "check without engine");
    CHECK(ctl_zero_trial(0, 1) == CTL_TRIAL_RECORD, "engine broke everything: preset failed");
    CHECK(ctl_zero_trial(0, 0) == CTL_TRIAL_LINK_DOWN, "link down: nothing recorded");
    CHECK(ctl_zero_trial(-1, -1) == CTL_TRIAL_CHECK_OFF, "unknown with engine: check without");

    CHECK(ctl_record_confirmed_fail(1, 0) == 1, "confirmed failure recorded");
    CHECK(ctl_record_confirmed_fail(1, 1) == 0, "network change pending: not recorded");
    CHECK(ctl_record_confirmed_fail(0, 0) == 0, "link down: not recorded");
    CHECK(ctl_record_confirmed_fail(0, 1) == 0, "both");

    for (int ok = 0; ok <= 1; ok++)
    for (int p = -1; p <= 3; p++)
    for (int wd = -1; wd <= 3; wd++) {
        int want = ok || p < 0 || p != wd;
        CHECK(ctl_trial_record(ok, p, wd) == want, "trial_record ok=%d p=%d wd=%d", ok, p, wd);
    }
}

/* ---------- A4 ---------- */
static void test_slots(void) {
    for (int nreq = 0; nreq <= 8; nreq++)
    for (int nu = 0; nu <= 8; nu++)
    for (int nc = 0; nc <= 8; nc++) {
        int r, u, c, wc, wr, wu, left;
        ctl_fast_slots(nreq, nu, nc, 8, &r, &u, &c);
        wc = nc < 2 ? nc : 2;
        wr = nreq < 8 - wc ? nreq : 8 - wc;
        left = 8 - wc - wr;
        wu = nu < left ? nu : left;
        left -= wu;
        wc += nc - wc < left ? nc - wc : left;
        CHECK(r == wr && u == wu && c == wc && r + u + c <= 8, "slots %d/%d/%d -> %d/%d/%d", nreq, nu, nc, r, u, c);
    }
    /* the bug: 8 targets left no control site */
    {
        int r, u, c;
        ctl_fast_slots(3, 5, 2, 8, &r, &u, &c);
        CHECK(r == 3 && u == 3 && c == 2, "3+5 targets, 2 control: %d/%d/%d", r, u, c);
        ctl_fast_slots(6, 0, 4, 8, &r, &u, &c);
        CHECK(r == 6 && c == 2, "6 required keep 2 control: %d/%d", r, c);
        ctl_fast_slots(3, 0, 4, 8, &r, &u, &c);
        CHECK(r == 3 && c == 4, "spare slots go to control: %d/%d", r, c);
    }
}

/* ---------- A5 ---------- */
static const wchar_t *B[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com" };

static int same(const wchar_t **got, int n, const wchar_t *const *want, int wn) {
    if (n != wn) return 0;
    for (int i = 0; i < n; i++)
        if (wcscmp(got[i], want[i])) return 0;
    return 1;
}

static void split(const wchar_t *const *t, int nt, const wchar_t *const *s, int ns, int has,
                  const wchar_t **req, const wchar_t **user, ctl_split_t *o) {
    ctl_split_targets(t, nt, s, ns, has, B, 3, 6, 8, req, user, o);
}

static void test_split(void) {
    const wchar_t *req[8], *user[8];
    ctl_split_t o;
    {   /* a fresh ini: the defaults, no sites */
        split(B, 3, NULL, 0, 0, req, user, &o);
        CHECK(same(req, o.nreq, B, 3) && o.nuser == 0 && !o.fallback, "fresh");
    }
    {   /* 2.1.0 ini: two learned sites appended to Targets= become user sites */
        const wchar_t *t[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com", L"a.com", L"b.com" };
        const wchar_t *wu[] = { L"a.com", L"b.com" };
        split(t, 5, NULL, 0, 0, req, user, &o);
        CHECK(same(req, o.nreq, B, 3) && same(user, o.nuser, wu, 2), "old ini: learned -> user (%d/%d)", o.nreq,
              o.nuser);
    }
    {   /* old ini, eight entries (2.1.0's maximum): all kept */
        const wchar_t *t[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com", L"a.com", L"b.com",
                               L"c.com", L"d.com", L"e.com" };
        split(t, 8, NULL, 0, 0, req, user, &o);
        CHECK(o.nreq == 3 && o.nuser == 5 && !o.dropped_user && !o.dropped_req, "old ini full: %d/%d", o.nreq,
              o.nuser);
    }
    {   /* old ini whose Targets= has no default left: defaults are required,
         * the hand-written entries become user sites (never an empty set) */
        const wchar_t *t[] = { L"x.com", L"y.com" };
        split(t, 2, NULL, 0, 0, req, user, &o);
        CHECK(o.fallback && same(req, o.nreq, B, 3) && same(user, o.nuser, t, 2), "fallback");
    }
    {   /* old ini with one default left */
        const wchar_t *t[] = { L"www.roblox.com", L"x.com" };
        const wchar_t *wr[] = { L"www.roblox.com" }, *wu[] = { L"x.com" };
        split(t, 2, NULL, 0, 0, req, user, &o);
        CHECK(!o.fallback && same(req, o.nreq, wr, 1) && same(user, o.nuser, wu, 1), "one default left");
    }
    {   /* new format: Targets= still holds the 2.1.0 learned sites, Sites= too */
        const wchar_t *t[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com", L"a.com" };
        const wchar_t *s[] = { L"a.com", L"n.com" };
        split(t, 4, s, 2, 1, req, user, &o);
        CHECK(same(req, o.nreq, B, 3) && same(user, o.nuser, s, 2), "new format");
    }
    {   /* new format: a hand-written required target is honoured */
        const wchar_t *t[] = { L"discord.com", L"x.org" };
        const wchar_t *s[] = { L"a.com" };
        split(t, 2, s, 1, 1, req, user, &o);
        CHECK(same(req, o.nreq, t, 2) && same(user, o.nuser, s, 1), "hand-written required");
    }
    {   /* new format, Sites= empty: nothing is a user site */
        const wchar_t *t[] = { L"discord.com", L"x.org" };
        split(t, 2, NULL, 0, 1, req, user, &o);
        CHECK(same(req, o.nreq, t, 2) && o.nuser == 0, "empty Sites=");
    }
    {   /* new format, every Targets= entry is a site: the defaults */
        const wchar_t *t[] = { L"a.com" };
        const wchar_t *s[] = { L"a.com" };
        split(t, 1, s, 1, 1, req, user, &o);
        CHECK(o.fallback && same(req, o.nreq, B, 3) && same(user, o.nuser, s, 1), "all sites -> defaults");
    }
    {   /* a site equal to a required target is not a second row */
        const wchar_t *t[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com" };
        const wchar_t *s[] = { L"a.com", L"a.com", L"b.com" };
        const wchar_t *wu[] = { L"a.com", L"b.com" };
        split(t, 3, s, 3, 1, req, user, &o);
        CHECK(same(req, o.nreq, B, 3) && same(user, o.nuser, wu, 2), "duplicate site");
    }
    {   /* caps: at most 6 required, 8 in all */
        const wchar_t *t[] = { L"1.com", L"2.com", L"3.com", L"4.com", L"5.com", L"6.com", L"7.com", L"8.com" };
        const wchar_t *s[] = { L"a.com", L"b.com", L"c.com" };
        split(t, 8, s, 3, 1, req, user, &o);
        CHECK(o.nreq == 6 && o.dropped_req == 2 && o.nuser == 2 && o.dropped_user == 1, "caps %d %d %d %d",
              o.nreq, o.dropped_req, o.nuser, o.dropped_user);
    }
    {   /* nothing at all */
        split(NULL, 0, NULL, 0, 0, req, user, &o);
        CHECK(o.fallback && o.nreq == 3 && o.nuser == 0, "nothing");
    }
}

/* ---------- A10 ---------- */
static void test_rows(void) {
    wchar_t old[8][64];
    int ook[8] = { 1, 0, 1 }, oms[8] = { 120, -1, 300 }, ok[8], ms[8];
    const wchar_t *names[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com", L"new.com" };
    wcscpy(old[0], L"discord.com");
    wcscpy(old[1], L"www.roblox.com");
    wcscpy(old[2], L"www.wattpad.com");
    ctl_keep_rows((const wchar_t (*)[64])old, ook, oms, 3, names, 4, L"new.com", ok, ms);
    CHECK(ok[0] == 1 && ms[0] == 120 && ok[1] == 0 && ok[2] == 1 && ms[2] == 300, "rows kept");
    CHECK(ok[3] == 1 && ms[3] == -1, "new site marked open");
    /* a removed row disappears, the others keep their place in the new list */
    {
        const wchar_t *n2[] = { L"www.wattpad.com", L"discord.com" };
        ctl_keep_rows((const wchar_t (*)[64])old, ook, oms, 3, n2, 2, NULL, ok, ms);
        CHECK(ok[0] == 1 && ms[0] == 300 && ok[1] == 1 && ms[1] == 120, "reordered");
    }
    /* unknown host, no mark */
    {
        const wchar_t *n3[] = { L"x.com" };
        ctl_keep_rows((const wchar_t (*)[64])old, ook, oms, 3, n3, 1, NULL, ok, ms);
        CHECK(ok[0] == -1 && ms[0] == -1, "unknown row");
    }
    /* a long name: the window keeps 63 characters */
    {
        wchar_t lng[80];
        const wchar_t *n4[1];
        for (int i = 0; i < 70; i++) lng[i] = L'a';
        lng[70] = 0;
        wcsncpy(old[0], lng, 63);
        old[0][63] = 0;
        n4[0] = lng;
        ctl_keep_rows((const wchar_t (*)[64])old, ook, oms, 1, n4, 1, NULL, ok, ms);
        CHECK(ok[0] == 1 && ms[0] == 120, "long name matched");
    }
}

/* ---------- A11 (config) ---------- */
static void test_mask(void) {
    int a[7] = { 1, 0, 2, 1, 1, 10, 1 }, b[7];
    memcpy(b, a, sizeof(a));
    CHECK(ctl_changed_mask(a, b, 7) == 0, "unchanged writes nothing");
    b[2] = 3;
    b[6] = 0;
    CHECK(ctl_changed_mask(a, b, 7) == ((1u << 2) | (1u << 6)), "two keys");
    /* config.c marks a key the ini lacks with INT_MIN: written once */
    a[0] = -2147483647 - 1;
    memcpy(b, a, sizeof(a));
    b[0] = 1;
    CHECK(ctl_changed_mask(a, b, 7) == 1u, "missing key");
}

int main(void) {
    test_health();
    test_crash();
    test_records();
    test_slots();
    test_split();
    test_rows();
    test_mask();
    if (fails) printf("%d failures in %d checks\n", fails, checks);
    else printf("all passed (%d checks)\n", checks);
    return fails != 0;
}
