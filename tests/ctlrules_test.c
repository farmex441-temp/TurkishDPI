/* MSVC: /Isrc/app tests/ctlrules_test.c src/app/ctlrules.c */
/*
 * Tests the controller rules in src/app/ctlrules.c (pure logic): partial
 * mode and the watchdog verdict (A1), the crash restart (A2), a trial that
 * opened nothing (A3), the fast round's slots (A4), built-in targets vs the
 * user's sites (A5), recording a confirmed failure during a network change
 * (A6), the window's rows after learning a site (A10), the double-counted
 * failure and config_save's changed keys (A11). Each expectation is written
 * from the rule as the header states it, and the named cases are the bug
 * scenarios of docs/arastirma/ogrenme-ve-hatalar.md part 1 A. 3.0.0: the
 * timed pause (command, deadline, clocks, every state at the deadline,
 * display time) and removing a user site (matching, cut row names, the
 * joined list).
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "ctlrules.h"
#include "diag.h"   /* the diag_t values (3.0.0 item 4) */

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

/* ---------- A1 review: leaving and re-entering partial mode ---------- */
/*
 * The watchdog as app.c's watchdog_check drives ctl_watch_step: a scheduled
 * check; RECHECK -> a re-check (FULL_RECHECK) that may RECOVER; FAIL -> a
 * re-check (FAIL_RECHECK) where a second FAIL is a confirmed failure:
 * recorded when the state is not partial, and a rescan; STALE -> rescan;
 * RECOVER -> "active" with a balloon; REPARTIAL -> partial, quietly.
 * scores[] are the probe rounds in order (a re-check takes the next one).
 */
/* balloons: app.c's notify_state - the user was last told "partial" at the
 * start (told_active 0); a recovery tells "active" unless that was the last
 * thing told; a quiet re-entry tells nothing and leaves it unchanged */
typedef struct { int changes, recoveries, quiet, rescans, records, records_in_grace, last_recover, min_recover_gap,
                 balloons, told_active; } sim_t;

static void sim_change(sim_t *r, int check, int recover) {
    r->changes++;
    if (!recover) { r->quiet++; return; }
    if (!r->told_active) { r->balloons++; r->told_active = 1; }
    if (r->recoveries && check - r->last_recover < r->min_recover_gap) r->min_recover_gap = check - r->last_recover;
    r->recoveries++;
    r->last_recover = check;
}

static void sim_run(ctl_watch_t *w, const int *sc, int n, sim_t *r) {
    int i = 0, check = 0;
    memset(r, 0, sizeof(*r));
    r->min_recover_gap = 1 << 30;
    while (i < n) {
        ctl_watch_act_t a, b;
        check++;
        a = ctl_watch_step(w, sc[i++], 3, 0, CTL_PHASE_FIRST);
        if (a == CTL_W_RECHECK || a == CTL_W_FAIL) {
            if (i >= n) break;
            b = ctl_watch_step(w, sc[i++], 3, 0, a == CTL_W_RECHECK ? CTL_PHASE_FULL_RECHECK : CTL_PHASE_FAIL_RECHECK);
            if (b == CTL_W_RECOVER) sim_change(r, check, 1);
            else if (b == CTL_W_REPARTIAL) sim_change(r, check, 0);
            else if (b == CTL_W_STALE) r->rescans++;
            else if (b == CTL_W_FAIL && a == CTL_W_FAIL) {
                if (!w->partial) {
                    r->records++;
                    if (r->recoveries && check - r->last_recover <= CTL_RECOVER_GRACE) r->records_in_grace++;
                    /* the rescan that follows finds the flaky target again:
                     * partial at the score the grace protected */
                    w->partial = 1;
                    w->last_score = w->grace_score;
                    w->streak = w->grace = w->hold = 0;
                    if (r->told_active) { r->balloons++; r->told_active = 0; }   /* announce: partial */
                }
                r->rescans++;
            }
        } else if (a == CTL_W_REPARTIAL) {
            sim_change(r, check, 0);
        } else if (a == CTL_W_STALE) {
            r->rescans++;
        }
    }
}

static ctl_watch_t partial_at(int last) {
    ctl_watch_t w;
    memset(&w, 0, sizeof(w));
    w.partial = 1;
    w.last_score = last;
    return w;
}

static void test_watch(void) {
    ctl_watch_t w;
    sim_t r;
    {   /* the review's flaky target: partial 2/3, now and then a 3/3 round */
        static const int sc[] = {
            3, 2,          /* full, re-check not full: stays partial          */
            3, 3,          /* full twice: recovered (one balloon)             */
            2,             /* drop to the old score: partial again, quietly    */
            3, 2, 3, 2, 3, 2,   /* held: full rounds do not leave partial      */
            3, 3,          /* hold over: recovered again                       */
            2,             /* quietly partial                                  */
            3, 2, 3, 2, 3, 2, 3, 3, 2, 3, 3, 2 };
        w = partial_at(2);
        sim_run(&w, sc, (int)(sizeof(sc) / sizeof(sc[0])), &r);
        CHECK(r.rescans == 0 && r.records == 0, "flaky: rescans %d records %d", r.rescans, r.records);
        CHECK(r.recoveries == 3 && r.quiet == 3, "flaky: recoveries %d quiet %d", r.recoveries, r.quiet);
        CHECK(r.min_recover_gap > CTL_RECOVER_HOLD, "flaky: recoveries %d checks apart", r.min_recover_gap);
        CHECK(w.partial == 1, "flaky: ends partial");
        CHECK(r.balloons == 1, "flaky: %d balloons (one: the first recovery)", r.balloons);
    }
    {   /* pseudo-random flaky target (opens half the time): no record within
         * the grace after a recovery (only after CTL_RECOVER_GRACE full
         * checks in a row, a normal failure), recoveries at least CTL_RECOVER_HOLD + 1 checks apart; every
         * quiet re-entry follows a recovery */
        unsigned x = 12345;
        int sc[4000];
        for (int i = 0; i < 4000; i++) {
            x = x * 1103515245u + 12345u;
            sc[i] = (x >> 16) & 1 ? 3 : 2;
        }
        w = partial_at(2);
        sim_run(&w, sc, 4000, &r);
        CHECK(r.records_in_grace == 0, "random flaky: %d records within the grace", r.records_in_grace);
        CHECK(r.recoveries > 0 && r.min_recover_gap > CTL_RECOVER_HOLD, "random flaky: %d recoveries, gap %d",
              r.recoveries, r.min_recover_gap);
        CHECK(r.quiet <= r.recoveries, "random flaky: quiet %d > recoveries %d", r.quiet, r.recoveries);
        /* balloons only for the first recovery and around a real (recorded)
         * failure after a grace: partial, then active again */
        CHECK(r.balloons <= 1 + 2 * r.records, "random flaky: %d balloons, %d records", r.balloons, r.records);
    }
    {   /* a real recovery stays; after the grace a drop is a normal failure */
        static const int sc[] = { 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2, 2 };
        w = partial_at(2);
        sim_run(&w, sc, (int)(sizeof(sc) / sizeof(sc[0])), &r);
        CHECK(r.recoveries == 1 && r.quiet == 0 && r.records == 1 && r.rescans == 1,
              "after grace: rec %d quiet %d records %d rescans %d", r.recoveries, r.quiet, r.records, r.rescans);
    }
    {   /* within the grace a drop BELOW the old partial score is a failure */
        static const int sc[] = { 3, 3, 1, 1 };
        w = partial_at(2);
        sim_run(&w, sc, 4, &r);
        CHECK(r.recoveries == 1 && r.quiet == 0 && r.records == 1 && r.rescans == 1, "below old score: %d %d %d %d",
              r.recoveries, r.quiet, r.records, r.rescans);
    }
    {   /* within the grace: below, then the re-check at the old score: quiet */
        static const int sc[] = { 3, 3, 1, 2 };
        w = partial_at(2);
        sim_run(&w, sc, 4, &r);
        CHECK(r.quiet == 1 && r.records == 0 && r.rescans == 0 && w.partial && w.last_score == 2, "re-check quiet");
    }
    {   /* a full round whose re-check is worse than partial: nothing yet */
        static const int sc[] = { 3, 1 };
        w = partial_at(2);
        sim_run(&w, sc, 2, &r);
        CHECK(r.changes == 0 && r.rescans == 0 && w.partial, "full then worse: nothing");
    }
    {   /* the last graced check still re-enters quietly, the one after fails */
        ctl_watch_t g;
        memset(&g, 0, sizeof(g));
        g.grace = 1;
        g.grace_score = 2;
        CHECK(ctl_watch_step(&g, 2, 3, 0, CTL_PHASE_FIRST) == CTL_W_REPARTIAL && g.hold == CTL_RECOVER_HOLD,
              "last graced check");
        memset(&g, 0, sizeof(g));
        g.grace_score = 2;
        CHECK(ctl_watch_step(&g, 2, 3, 0, CTL_PHASE_FIRST) == CTL_W_FAIL, "no grace: failure");
    }
    {   /* partial: the A1 rules still hold (stuck at 0/3 rescans on the third) */
        w = partial_at(0);
        CHECK(ctl_watch_step(&w, 0, 3, 0, CTL_PHASE_FIRST) == CTL_W_OK && w.streak == 1, "stuck 1");
        CHECK(ctl_watch_step(&w, 0, 3, 0, CTL_PHASE_FIRST) == CTL_W_OK && w.streak == 2, "stuck 2");
        CHECK(ctl_watch_step(&w, 0, 3, 0, CTL_PHASE_FIRST) == CTL_W_STALE && w.streak == 0, "stuck 3 rescans");
        w = partial_at(2);
        CHECK(ctl_watch_step(&w, 3, 3, CTL_PARTIAL_MAX_S, CTL_PHASE_FIRST) == CTL_W_STALE, "6 h bound");
    }
    {   /* re-check A: recovered (grace 6 at 2/3), then a rescan ends in
         * standby / "Başlatılamadı": no preset runs. A leftover REPARTIAL is
         * a failure and the state is cleared, so the next drop fails too
         * (standby steps in, an error is retried) - never "healthy" forever */
        static const int sc[] = { 3, 3 };
        ctl_watch_act_t a;
        w = partial_at(2);
        sim_run(&w, sc, 2, &r);
        CHECK(r.recoveries == 1 && w.grace == CTL_RECOVER_GRACE && w.grace_score == 2, "A: recovered");
        a = ctl_watch_running(&w, ctl_watch_step(&w, 2, 3, 0, CTL_PHASE_FIRST), 0);
        CHECK(a == CTL_W_FAIL && w.grace == 0 && w.hold == 0 && w.grace_score == 0 && !w.partial,
              "A: REPARTIAL without a preset -> FAIL, cleared");
        CHECK(ctl_watch_running(&w, ctl_watch_step(&w, 2, 3, 0, CTL_PHASE_FAIL_RECHECK), 0) == CTL_W_FAIL,
              "A: confirmed");
        for (int i = 0; i < 10; i++)
            CHECK(ctl_watch_running(&w, ctl_watch_step(&w, 0, 3, 0, CTL_PHASE_FIRST), 0) == CTL_W_FAIL,
                  "A: old score 0: never blind (%d)", i);
        /* RECOVER without a preset: OK, cleared; with one: unchanged */
        w = partial_at(2);
        ctl_watch_step(&w, 3, 3, 0, CTL_PHASE_FIRST);
        a = ctl_watch_running(&w, ctl_watch_step(&w, 3, 3, 0, CTL_PHASE_FULL_RECHECK), 0);
        CHECK(a == CTL_W_OK && w.grace == 0, "A: RECOVER without a preset");
        w = partial_at(2);
        w.grace = 3;
        CHECK(ctl_watch_running(&w, CTL_W_REPARTIAL, 1) == CTL_W_REPARTIAL && w.grace == 3, "A: preset runs");
        CHECK(ctl_watch_running(&w, CTL_W_FAIL, 0) == CTL_W_FAIL && w.grace == 3, "A: other actions untouched");
        /* the reset itself (scan, pause, standby, error, offline, manual start) */
        w.grace = 4; w.hold = 5; w.grace_score = 2; w.streak = 2; w.rescans = 3;
        wcscpy(w.net, L"aa");
        ctl_watch_reset(&w);
        CHECK(!w.grace && !w.hold && !w.grace_score && !w.streak && !w.rescans && !w.partial && !w.net[0],
              "A: reset clears everything");
    }
    {   /* re-check B: a different network: the state is cleared and the step
         * gives what a fresh state gives; the same network (a link bounce)
         * keeps it */
        ctl_watch_t f;
        ctl_watch_act_t a, b;
        memset(&w, 0, sizeof(w));
        w.grace = 5; w.grace_score = 2; w.hold = 0; w.streak = 1;
        wcscpy(w.net, L"net-a");
        CHECK(ctl_watch_net(&w, L"net-a") == 1 && w.grace == 5, "B: same network keeps the state");
        CHECK(ctl_watch_net(&w, L"net-b") == 0 && w.grace == 0 && w.streak == 0 && w.grace_score == 0 &&
              wcscmp(w.net, L"net-b") == 0, "B: other network: cleared, its id stored");
        memset(&f, 0, sizeof(f));
        a = ctl_watch_step(&w, 2, 3, 0, CTL_PHASE_FIRST);   /* would be REPARTIAL with the old grace */
        b = ctl_watch_step(&f, 2, 3, 0, CTL_PHASE_FIRST);
        CHECK(a == b && a == CTL_W_FAIL && w.grace == f.grace && w.hold == f.hold, "B: as a fresh state");
        w = partial_at(2);
        w.hold = 4;
        CHECK(ctl_watch_net(&w, L"first") == 1 && w.hold == 4 && wcscmp(w.net, L"first") == 0,
              "B: no network stored yet: taken over, state kept");
    }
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

    /* 3.1.0: the watchdog's failure with the control sites down: the engine
     * is stopped and they are probed again before "offline" */
    CHECK(ctl_wd_link(1, 1, -1) == CTL_WDL_RESCAN, "wd link: works with the engine: rescan");
    CHECK(ctl_wd_link(1, 0, -1) == CTL_WDL_RESCAN, "wd link: works, no engine ran: rescan");
    CHECK(ctl_wd_link(1, 1, 0) == CTL_WDL_RESCAN, "wd link: works with the engine (off ignored)");
    CHECK(ctl_wd_link(0, 1, -1) == CTL_WDL_CHECK_OFF, "wd link: down with the engine: check without it");
    CHECK(ctl_wd_link(0, 0, -1) == CTL_WDL_OFFLINE, "wd link: down, no engine ran: offline at once");
    CHECK(ctl_wd_link(0, 1, 1) == CTL_WDL_RESCAN, "wd link: opens only without the engine: rescan, not offline");
    CHECK(ctl_wd_link(0, 1, 0) == CTL_WDL_OFFLINE, "wd link: down without the engine too: offline");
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

/* ---------- a network change during a start (3.0.0, bug hunt F1) ---------- */
static void test_netchange_during_start(void) {
    /* scenario: the address-change event fires while a scan's trial runs on
     * the old network id - the walk ends before the next trial, and the
     * trial's result is not recorded into the previous network's section */
    int net = ctl_net_class(1, 1, 0);   /* another id */
    CHECK(net == CTL_NET_OTHER, "F1: another id: OTHER");
    CHECK(ctl_scan_go(0, net, 0) == CTL_YIELD_NET, "F1: real change during a trial: the walk ends");
    CHECK(!ctl_may_record(1, 3, net, 0), "F1: real change during a trial: nothing recorded");
    /* scenario: a click and a change together - the click first (it replaces
     * or finishes the start; its prelude identifies the new network) */
    CHECK(ctl_scan_go(1, CTL_NET_OTHER, 0) == CTL_YIELD_CMD, "F1: command and change: the command first");
    CHECK(ctl_scan_go(1, CTL_NET_NONE, 0) == CTL_YIELD_CMD, "F1: command alone");
    /* scenario: a quiet network - the walk goes on, results recorded */
    CHECK(ctl_net_class(0, 0, 0) == CTL_NET_NONE && ctl_net_class(0, 1, 1) == CTL_NET_NONE, "nothing pending: NONE");
    CHECK(ctl_scan_go(0, CTL_NET_NONE, 0) == CTL_GO, "F1: nothing pending: go on");
    CHECK(ctl_may_record(1, 3, CTL_NET_NONE, 0), "F1: nothing pending: recorded");
    /* scenario: the fast start's verified round while a real change waits -
     * no smart_record_fast, no incumbent (same rule) */
    CHECK(!ctl_may_record(1, 1, CTL_NET_OTHER, 0), "F1: fast start / incumbent / block pages: not for another id");
    /* the rules that held before stay */
    CHECK(!ctl_may_record(0, 3, CTL_NET_NONE, 0), "managed / captive network: no learning");
    CHECK(!ctl_may_record(1, 0, CTL_NET_NONE, 0), "nothing to verify (every target unreachable): no record");
    for (int l = 0; l <= 1; l++)
    for (int r = -1; r <= 2; r++)
    for (int n = CTL_NET_NONE; n <= CTL_NET_OTHER; n++)
    for (int b = 0; b <= 1; b++)
        CHECK(ctl_may_record(l, r, n, b) == (l && r > 0 && n != CTL_NET_OTHER && !b), "may_record %d %d %d %d", l, r,
              n, b);
}

/* ---------- K4 round 3: the watchdog's absolute deadline ---------- */
/* The controller loop in miniature: it wakes for every event and for the
 * deadline; the watchdog runs when the deadline is reached (then restarts
 * it). Returns how many times the watchdog ran in span_ms. absolute = 0
 * models the old wait that restarted the interval on every wake-up. */
static int wd_runs(unsigned long interval, unsigned long event_every, unsigned long long span_ms, int absolute) {
    unsigned long long now = 1000000ull, end = now + span_ms, due = 0, next_event = now + event_every;
    int runs = 0;
    while (now < end) {
        unsigned long left;
        if (!absolute) due = 0;                     /* the old wait: the full interval every time */
        due = ctl_wd_arm(due, 0, now, interval);
        left = ctl_wd_left(due, now);
        if (event_every && next_event < now + left) {   /* an event wakes the loop first */
            now = next_event;
            next_event += event_every;
            continue;                               /* a same-id event: the deadline is not moved */
        }
        now += left;                                /* the deadline: the watchdog runs */
        if (now > end) break;
        runs++;
        due = 0;                                    /* wd_restart */
    }
    return runs;
}

static void test_wd_deadline(void) {
    const unsigned long I = 10ul * 60000ul;     /* the default interval, 10 min */
    /* scenario: a WSL / Hyper-V adapter fires an address event every 30 s for
     * an hour - the watchdog still runs every 10 minutes */
    CHECK(wd_runs(I, 30000, 3600000ull, 1) == 6, "deadline: same-id events every 30 s, 1 h: 6 runs (%d)",
          wd_runs(I, 30000, 3600000ull, 1));
    CHECK(wd_runs(I, 30000, 3600000ull, 0) == 0, "the old restarting wait never ran (%d)",
          wd_runs(I, 30000, 3600000ull, 0));
    CHECK(wd_runs(I, 0, 3600000ull, 1) == 6, "no events: 6 runs");
    CHECK(wd_runs(I, 7000, 3600000ull, 1) == 6, "events every 7 s: still 6 runs");
    CHECK(wd_runs(60000ul, 30000, 3600000ull, 1) == 60, "1-min interval with 30 s events: 60 runs");
    /* K4 round 4: a decision restarts it (announce -> wd_restart). Deadline
     * 2 min away, an address change, a full scan of 90 s on the new network:
     * without the restart the deadline is gone when the scan ends and a
     * watchdog round follows the fresh announce at once; with it the next
     * round is one interval after the announce. */
    {
        unsigned long long t = 1000000ull, due = ctl_wd_arm(0, 0, t, I), announced;
        t = due - 120000ull;                        /* 2 min before the deadline */
        CHECK(ctl_wd_arm(due, 0, t, I) == due, "a pending change does not move it");
        announced = t + 30000ull + 90000ull + 5000ull;   /* settle + scan: past the deadline */
        CHECK(ctl_wd_left(ctl_wd_arm(due, 0, announced, I), announced) == 0, "without the restart: a round at once");
        CHECK(ctl_wd_left(ctl_wd_arm(0, 0, announced, I), announced) == I, "restarted at the announce: one interval");
    }
    /* arithmetic */
    CHECK(ctl_wd_arm(0, 0, 5000, I) == 5000 + I && ctl_wd_arm(0, 1, 5000, I) == 5000 + I, "unarmed: now + interval");
    CHECK(ctl_wd_arm(9000, 0, 5000, I) == 9000, "armed: kept");
    CHECK(ctl_wd_arm(5000 + I, 0, 5000, I) == 5000 + I, "one interval away: as it is");
    /* A4: one interval at most, unless marked kept (then two) */
    CHECK(ctl_wd_arm(5000 + I + 1, 0, 5000, I) == 5000 + I, "not kept: a deadline past one interval comes forward");
    CHECK(ctl_wd_arm(5000 + 2 * I, 0, 5000, I) == 5000 + I, "not kept: two intervals away comes forward");
    CHECK(ctl_wd_arm(5000 + 2 * I, 1, 5000, I) == 5000 + 2 * I, "kept: up to two intervals (ctl_wd_next's phase)");
    CHECK(ctl_wd_arm(5000 + 2 * I + 1, 1, 5000, I) == 5000 + I, "kept: more than two intervals comes forward");
    /* K4 round 4: the seam for a round run outside the schedule (A4) */
    {
        const unsigned long long now = 10000000ull;
        CHECK(ctl_wd_next(now + 4 * 60000ull, now, I) == now + 4 * 60000ull + I,
              "run early: the next due is old due + interval (the phase is kept)");
        CHECK(ctl_wd_arm(ctl_wd_next(now + I, now, I), 1, now, I) == now + 2 * I, "and the loop's wait keeps it (kept)");
        CHECK(ctl_wd_arm(ctl_wd_next(now + I, now, I), 0, now, I) == now + I, "not marked kept: one interval");
        CHECK(ctl_wd_next(now - 3 * 60000ull, now, I) == now + 7 * 60000ull, "old due in the past: still in phase");
        CHECK(ctl_wd_next(now - I, now, I) == now + I && ctl_wd_next(now - 3 * I, now, I) == now + I,
              "old due an interval or more in the past: one interval from now");
        CHECK(ctl_wd_next(now + 200ull * 60000ull, now, I) == now + 2 * I,
              "interval shortened: the old due counts as one interval from now");
        CHECK(ctl_wd_next(0, now, I) == now + I, "no old due: one interval from now");
        /* the pulled round's length moves the kept due (it replaces a round
         * whose next due would count from its end) */
        CHECK(ctl_wd_kept_shift(now + I, now - 60000ull, now, I) == now + I + 60000ull, "shift: +60 s round");
        CHECK(ctl_wd_kept_shift(now + I, now, now, I) == now + I, "shift: zero length");
        CHECK(ctl_wd_kept_shift(now + I, now + 5000ull, now, I) == now + I, "shift: began after now adds nothing");
        CHECK(ctl_wd_kept_shift(now + I, now - 3ull * I, now, I) == now + 2 * I, "shift: at most one interval");
        CHECK(ctl_wd_kept_shift(0, now - 60000ull, now, I) == 0, "shift: unarmed stays unarmed");
        /* within ctl_wd_arm's kept limit: pulled 10 min early, 90 s round */
        {
            unsigned long long t = now, due = ctl_wd_next(t + I, t, I), e = t + 90000ull;
            due = ctl_wd_kept_shift(due, t, e, I);
            CHECK(ctl_wd_arm(due, 1, e, I) == due && due == t + 2 * I + 90000ull, "shifted kept due survives the wait");
        }
        /* A4 nit 1: ctl_wd_arm_step consumes ran_at on every arm */
        {
            const unsigned long S = 3ul * 60000ul;
            unsigned long long t = now, due, kept, ran, rend = 0, e = t + 60000ull;
            unsigned long left;
            /* kept: shifted by the 60 s round, ran_at consumed */
            due = kept = ctl_wd_next(t + 5ul * 60000ul, t, I);
            ran = t;
            left = ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e, I);
            CHECK(due == t + 15ul * 60000ul + 60000ull && kept == due && ran == 0 && left == due - e,
                  "arm_step kept: shifted, still kept, ran_at consumed");
            /* the interval changed before the first wait (standby): not kept,
             * clamped to one new interval, and ran_at is dropped too */
            due = kept = ctl_wd_next(t + 5ul * 60000ul, t, I);
            ran = t;
            ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e, S);
            CHECK(due == e + S && kept == 0, "arm_step, interval changed: one new interval, mark gone");
            CHECK(ran == 0, "arm_step, interval changed: ran_at dropped (no stale length later)");
            /* a later kept due (another pull) never gets the stale length */
            {
                unsigned long long e2 = e + 20ul * 60000ul, d2 = ctl_wd_next(e2 + 4ul * 60000ul, e2, I), k2 = d2;
                ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e2, I);   /* any arm in between */
                due = d2;
                kept = k2;
                ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e2, I);
                CHECK(due == d2, "a later kept due: no stale round length (moved %lld ms)", (long long)(due - d2));
            }
            /* unarmed: now + interval, ran_at consumed */
            due = 0; kept = 0; ran = t;
            ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e, I);
            CHECK(due == e + I && ran == 0, "arm_step unarmed");
            /* 3.1.0 G4a: the round ends at the loop top (rend); the deferred
             * work and M1's DoH contact after it (up to the wait at e + 3 s)
             * do not count as the round */
            due = kept = ctl_wd_next(t + 5ul * 60000ul, t, I);
            ran = t; rend = e;
            ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e + 3000ull, I);
            CHECK(due == t + 15ul * 60000ul + 60000ull && kept == due && ran == 0 && rend == 0,
                  "arm_step G4a: shifted by the round only, not the DoH contact after it; both consumed");
            /* no end stamped, or one after now: the wait's own time */
            due = kept = ctl_wd_next(t + 5ul * 60000ul, t, I);
            ran = t; rend = 0;
            ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e, I);
            CHECK(due == t + 15ul * 60000ul + 60000ull, "arm_step G4a: no end stamped counts to now");
            due = kept = ctl_wd_next(t + 5ul * 60000ul, t, I);
            ran = t; rend = e + 5000ull;
            ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e, I);
            CHECK(due == t + 15ul * 60000ul + 60000ull && rend == 0, "arm_step G4a: an end after now counts as now");
            /* not kept: the end is dropped as well */
            due = 0; kept = 0; ran = t; rend = e;
            ctl_wd_arm_step(&due, &kept, I, &ran, &rend, e + 3000ull, I);
            CHECK(due == e + 3000ull + I && ran == 0 && rend == 0, "arm_step G4a unarmed: end consumed");
        }
        CHECK(ctl_wd_next(now + 60000ull, now, 0) == 0, "zero interval: nothing kept");
    }
    CHECK(ctl_wd_left(9000, 5000) == 4000 && ctl_wd_left(9000, 9000) == 0 && ctl_wd_left(9000, 12000) == 0,
          "left");
    CHECK(ctl_wd_left(0xFFFFFFFFFFFull, 0) == 0xFFFFFFFEul, "never INFINITE");
    /* the re-check's remaining wait after a same-id wake */
    CHECK(ctl_wait_left(1000, 20000, 1000) == 20000 && ctl_wait_left(1000, 20000, 15000) == 6000 &&
          ctl_wait_left(1000, 20000, 21000) == 0 && ctl_wait_left(1000, 20000, 99999) == 0, "wait_left");
    CHECK(ctl_wait_left(1000, 20000, 500) == 20000, "clock behind: the whole wait, never more");
}

/* ---------- 3.1.0 A4: the attention check and the standby interval ---------- */
static ctl_attn_t attn_base(void) {
    ctl_attn_t a;
    memset(&a, 0, sizeof(a));
    a.now = 50000000ull;
    a.interval_ms = 10ul * 60000ul;
    a.wd_due = a.now + 5ul * 60000ul;          /* the scheduled round in 5 min */
    a.round_tick = a.now - 5ul * 60000ul;      /* the last round 5 min ago */
    a.attn_last = 0;
    a.show_tick = a.now;                       /* shown just now */
    a.decided = 1;
    a.required = 3;
    return a;
}

/* The loop in miniature with the window shown every show_every ms (0 =
 * never): the scheduled round at the deadline, or a round pulled forward by
 * an accepted attention (the next due then old due + interval, marked kept).
 * Rounds take no time. Returns the rounds in span_ms; *pulled the accepted
 * attentions; *min_gap the shortest time between two rounds. */
static int attn_runs(unsigned long interval, unsigned long show_every, unsigned long long span_ms, int *pulled,
                     unsigned long long *min_gap) {
    unsigned long long now = 1000000ull, end = now + span_ms, due = 0, kept_due = 0, last_round = now;
    unsigned long long next_show = show_every ? now + show_every : ~0ull;
    unsigned long kept_iv = 0;
    ctl_attn_t a;
    int runs = 0;
    *pulled = 0;
    *min_gap = ~0ull;
    memset(&a, 0, sizeof(a));
    a.decided = 1;
    a.required = 3;
    a.round_tick = now;                         /* the decision's own round */
    for (;;) {
        due = ctl_wd_arm(due, ctl_wd_is_kept(due, kept_due, kept_iv, interval), now, interval);
        if (due != kept_due) kept_due = 0;
        if (next_show < due) {                  /* the window is shown before the deadline */
            now = next_show;
            next_show += show_every;
            if (now > end) break;
            a.now = now;
            a.show_tick = now;
            a.wd_due = due;
            a.interval_ms = interval;
            if (ctl_attention(&a) != CTL_ATTN_ACCEPT) continue;   /* nothing changes */
            (*pulled)++;
            a.attn_last = now;
            due = ctl_wd_next(due, now, interval);   /* wd_ran with g_wd_next */
            kept_due = due;
            kept_iv = interval;
        } else {
            now = due;
            if (now > end) break;
            due = 0;                            /* wd_ran without g_wd_next */
            kept_due = 0;
        }
        runs++;
        if (now - last_round < *min_gap) *min_gap = now - last_round;
        last_round = now;
        a.round_tick = now;
    }
    return runs;
}

/* The loop closer to app.c (review item 5): rounds take dmin..dmax ms;
 * after a round the loop top runs the deferred work and M1's DoH contact
 * (0..gap_max ms, 3.1.0 G4a) before the next wait arms; a pulled round's
 * length must not include that time: shift_err counts the arms whose kept
 * due was not exactly the round's own due plus the round's length;
 * wd_ran runs at the round's start (a scheduled round clears the due, the
 * wait after the round arms end + interval; a pulled-forward one keeps old
 * due + interval, moved by its length at the first wait,
 * ctl_wd_kept_shift); a round announces a decision with announce_pct
 * (wd_restart: the deadline restarts at its end); a show during a round
 * leaves the auto-reset event set with its show time (judged at the next
 * wait: STALE). */
typedef struct {
    unsigned long interval, show_every, dmin, dmax, gap_max;
    unsigned long long span;
    int announce_pct;
    unsigned seed;
} sim_in_t;
typedef struct {
    int runs, pulled, pulled_ann, stale, three_in_iv, shift_err, shift_seen;
    unsigned long long min_gap;   /* between a round's end and the next start */
} sim_out_t;

static unsigned sim_rand(unsigned *s) {
    *s = *s * 1103515245u + 12345u;
    return (*s >> 8) & 0xFFFFFu;
}

static sim_out_t attn_sim(const sim_in_t *p) {
    const unsigned long I = p->interval;
    unsigned long long now = 1000000ull, end = now + p->span, due = 0, kept_due = 0, ran_at = 0, ran_end = 0;
    unsigned long long next_show = p->show_every ? now + p->show_every : ~0ull, last_end = now, s1 = 0, s2 = 0;
    unsigned long long want_due = 0;   /* a pulled round's due after its first arm (0: none to check) */
    unsigned long kept_iv = 0;
    unsigned seed = p->seed;
    int ev = 0;
    ctl_attn_t a;
    sim_out_t o;
    memset(&o, 0, sizeof(o));
    o.min_gap = ~0ull;
    memset(&a, 0, sizeof(a));
    a.decided = 1;
    a.required = 3;
    a.round_tick = now;
    for (;;) {
        int pull = 0;
        unsigned long d;
        ctl_wd_arm_step(&due, &kept_due, kept_iv, &ran_at, &ran_end, now, I);   /* app.c wd_arm */
        if (want_due) {                           /* G4a: moved by the round, not by the gap after it */
            o.shift_seen++;
            if (due != want_due) o.shift_err++;
            want_due = 0;
        }
        if (ev || next_show < due) {
            ctl_attn_r r;
            if (!ev) {                            /* a show while the loop waits */
                now = next_show;
                next_show += p->show_every;
                a.show_tick = now;
            }
            ev = 0;
            if (now > end) break;
            a.now = now;
            a.wd_due = due;
            a.interval_ms = I;
            r = ctl_attention(&a);
            if (r == CTL_ATTN_STALE) o.stale++;
            if (r != CTL_ATTN_ACCEPT) continue;
            pull = 1;
            o.pulled++;
        } else {
            now = due;
            if (now > end) break;
        }
        /* wd_ran */
        due = pull ? ctl_wd_next(due, now, I) : 0;
        ran_at = pull ? now : 0;
        ran_end = 0;
        kept_due = due;
        kept_iv = I;
        o.runs++;
        if (now - last_end < o.min_gap) o.min_gap = now - last_end;
        if (s2 && now - s2 < I) o.three_in_iv++;
        s2 = s1;
        s1 = now;
        /* the round */
        d = p->dmin + (p->dmax > p->dmin ? sim_rand(&seed) % (p->dmax - p->dmin + 1) : 0);
        while (next_show <= now + d) {            /* shown meanwhile: the event stays set */
            a.show_tick = next_show;
            ev = 1;
            next_show += p->show_every;
        }
        now += d;
        last_end = now;
        a.round_tick = now;
        if (pull) {                               /* stamped when the pulled round is over (app.c) */
            a.attn_last = now;
            if (ran_at) ran_end = now;            /* the round's end (G4a) */
            /* the kept due, moved by the round's own length (independent of ctl_wd_kept_shift) */
            want_due = due + (d < I ? d : I);
        }
        if ((int)(sim_rand(&seed) % 100) < p->announce_pct) {   /* announce -> wd_restart */
            due = kept_due = ran_at = ran_end = 0;
            want_due = 0;
            if (pull) o.pulled_ann++;
        }
        if (p->gap_max) {                         /* the deferred work and the DoH contact */
            unsigned long g = sim_rand(&seed) % (p->gap_max + 1);
            while (next_show <= now + g) {        /* shown meanwhile: the event stays set */
                a.show_tick = next_show;
                ev = 1;
                next_show += p->show_every;
            }
            now += g;
        }
    }
    return o;
}

/* A flaky line in standby (review item 3): every round fails, the second
 * strike 20 s later fails too, the rescan (60 s) ends in standby again.
 * Returns the rescans in span_ms, with or without the back-off. */
static int sb_rescans(int backoff_on, unsigned long long span_ms) {
    unsigned long long now = 1000000ull, end = now + span_ms, due = 0;
    int flag = 0, rescans = 0;
    for (;;) {
        unsigned long I = ctl_watch_interval_ms(1, backoff_on ? flag : 0, 10);
        due = ctl_wd_arm(due, 0, now, I);
        now = due;
        if (now > end) break;
        due = 0;                                  /* wd_ran */
        now += 10000ull + 20000ull + 10000ull;    /* round, the re-check's wait, the re-check */
        now += 60000ull;                          /* the rescan */
        rescans++;
        due = 0;                                  /* set_state(ST_STANDBY): wd_restart */
        flag = ctl_standby_backoff(0, CTL_SB_RESTART, 0);
        flag = ctl_standby_backoff(flag, CTL_SB_STANDBY, 1);   /* begun in standby */
    }
    return rescans;
}

static void test_attention(void) {
    const unsigned long I = 10ul * 60000ul;
    ctl_attn_t a = attn_base();
    CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "base: accepted");
    /* every refusal on its own */
    a = attn_base(); a.paused = 1;      CHECK(ctl_attention(&a) == CTL_ATTN_PAUSED, "paused (timed too)");
    a = attn_base(); a.conflict = 1;    CHECK(ctl_attention(&a) == CTL_ATTN_CONFLICT, "conflict question");
    a = attn_base(); a.net_pending = 1; CHECK(ctl_attention(&a) == CTL_ATTN_NET, "network change pending");
    a = attn_base(); a.start_due = 1;   CHECK(ctl_attention(&a) == CTL_ATTN_START, "a start is due");
    a = attn_base(); a.aborted = 1;     CHECK(ctl_attention(&a) == CTL_ATTN_BUSY, "an interrupted start waits");
    a = attn_base(); a.managed = 1;     CHECK(ctl_attention(&a) == CTL_ATTN_MANAGED, "managed state");
    a = attn_base(); a.decided = 0;     CHECK(ctl_attention(&a) == CTL_ATTN_STATE, "no decision (starting, offline)");
    a = attn_base(); a.required = 0;    CHECK(ctl_attention(&a) == CTL_ATTN_NOTHING, "Doğrulanamıyor");
    a = attn_base(); a.wd_due = 0;      CHECK(ctl_attention(&a) == CTL_ATTN_UNARMED, "no deadline armed");
    a = attn_base(); a.interval_ms = 0; CHECK(ctl_attention(&a) == CTL_ATTN_UNARMED, "no interval");
    a = attn_base(); a.round_tick = a.now - 60000ull; CHECK(ctl_attention(&a) == CTL_ATTN_FRESH, "round 60 s old");
    a = attn_base(); a.attn_last = a.now - 60000ull;  CHECK(ctl_attention(&a) == CTL_ATTN_RECENT, "attention 60 s ago");
    a = attn_base(); a.wd_due = a.now + 10000ull;     CHECK(ctl_attention(&a) == CTL_ATTN_SOON, "due in 10 s");
    a = attn_base(); a.wd_due = a.now;                CHECK(ctl_attention(&a) == CTL_ATTN_SOON, "due now");
    a = attn_base(); a.wd_due = a.now - 5000ull;      CHECK(ctl_attention(&a) == CTL_ATTN_SOON, "due passed");
    /* a leftover show (review item 1): the event was set while the loop did
     * not watch it (offline, managed, paused, a scan); a round ran since */
    a = attn_base(); a.show_tick = 0;                  CHECK(ctl_attention(&a) == CTL_ATTN_STALE, "never stamped");
    a = attn_base(); a.show_tick = a.round_tick - 1;   CHECK(ctl_attention(&a) == CTL_ATTN_STALE, "shown before the round");
    a = attn_base(); a.show_tick = a.round_tick;       CHECK(ctl_attention(&a) == CTL_ATTN_STALE, "shown as it ended");
    a = attn_base(); a.show_tick = a.round_tick + 1;   CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "shown after the round");
    a = attn_base(); a.round_tick = 0; a.show_tick = 5; CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "no round yet, shown");
    a = attn_base(); a.show_tick = a.now + 1000ull;    CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "show after now: a show");
    /* a show long ago while offline, a start since then (its rounds): when
     * the deadline branch waits again the leftover event is refused */
    a = attn_base(); a.show_tick = a.now - 3600000ull; a.round_tick = a.now - 300000ull;
    CHECK(ctl_attention(&a) == CTL_ATTN_STALE, "offline show, rounds since: stale");
    /* the order: a pause wins over everything */
    a = attn_base(); a.paused = a.net_pending = a.managed = 1; a.decided = 0;
    CHECK(ctl_attention(&a) == CTL_ATTN_PAUSED, "paused first");
    /* boundaries */
    a = attn_base(); a.round_tick = a.now - 119000ull; CHECK(ctl_attention(&a) == CTL_ATTN_FRESH, "round 119 s: fresh");
    a = attn_base(); a.round_tick = a.now - 120000ull; CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "round 120 s: old");
    a = attn_base(); a.round_tick = 0;                 CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "no round yet: old");
    a = attn_base(); a.wd_due = a.now + 29999ull;      CHECK(ctl_attention(&a) == CTL_ATTN_SOON, "due in 29.999 s");
    a = attn_base(); a.wd_due = a.now + 29000ull;      CHECK(ctl_attention(&a) == CTL_ATTN_SOON, "due in 29 s");
    a = attn_base(); a.wd_due = a.now + 30000ull;      CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "due in 30 s");
    a = attn_base(); a.attn_last = a.now - I;          CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "exactly one interval");
    a = attn_base(); a.attn_last = a.now - I + 1;      CHECK(ctl_attention(&a) == CTL_ATTN_RECENT, "one ms short");
    /* the standby interval decides "one per interval" there */
    a = attn_base(); a.interval_ms = 3ul * 60000ul; a.attn_last = a.now - 3ul * 60000ull; a.wd_due = a.now + 60000ull;
    CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "standby: 3 min since the last one");
    /* a clock that seems to go back: stamps after now refuse (no traffic) */
    a = attn_base(); a.round_tick = a.now + 1000ull; a.show_tick = a.now + 2000ull; CHECK(ctl_attention(&a) == CTL_ATTN_FRESH, "round after now");
    a = attn_base(); a.attn_last = a.now + 1000ull;    CHECK(ctl_attention(&a) == CTL_ATTN_RECENT, "attention after now");
    /* large ticks (49.7 days and far beyond: GetTickCount64 never wraps here) */
    a = attn_base(); a.now = 0x100000000ull * 1000ull; a.wd_due = a.now + 5ul * 60000ul;
    a.round_tick = a.now - 0x100000000ull;  a.attn_last = a.now - 0x100000000ull;  a.show_tick = a.now;
    CHECK(ctl_attention(&a) == CTL_ATTN_ACCEPT, "large ticks");

    /* scenario: the window shown every 10 s - at most one pull-forward per
     * interval, and the rounds per hour stay what they were (within one) */
    {
        int p0, p1, r0, r1, r24, r24n, pp;
        unsigned long long g0, g1, g24;
        r0 = attn_runs(I, 0, 3600000ull, &p0, &g0);
        r1 = attn_runs(I, 10000, 3600000ull, &p1, &g1);
        CHECK(r0 == 6 && p0 == 0, "no attention: 6 rounds an hour (%d)", r0);
        CHECK(r1 >= r0 - 1 && r1 <= r0 + 1, "shown every 10 s: %d rounds an hour vs %d", r1, r0);
        CHECK(p1 >= 1 && p1 <= 6, "shown every 10 s: %d pulled forward in an hour (at most one per interval)", p1);
        CHECK(g1 >= CTL_ATTN_ROUND_AGE_MS, "never two rounds closer than the fresh-round limit (%llu ms)", g1);
        r24 = attn_runs(I, 10000, 24ull * 3600000ull, &pp, &g24);
        r24n = attn_runs(I, 0, 24ull * 3600000ull, &p0, &g0);
        CHECK(r24 >= r24n - 1 && r24 <= r24n + 1, "24 h: %d rounds vs %d (no drift)", r24, r24n);
        CHECK(pp <= 24 * 6, "24 h: %d pulled forward", pp);
        /* shown every 7 min (not in step with the interval) */
        r1 = attn_runs(I, 7ul * 60000ul, 24ull * 3600000ull, &p1, &g1);
        CHECK(r1 >= r24n - 1 && r1 <= r24n + 1 && p1 > 0, "shown every 7 min: %d rounds vs %d (%d pulled)", r1, r24n, p1);
        /* standby (3 min): 20 an hour either way */
        r0 = attn_runs(3ul * 60000ul, 0, 3600000ull, &p0, &g0);
        r1 = attn_runs(3ul * 60000ul, 10000, 3600000ull, &p1, &g1);
        CHECK(r0 == 20 && r1 >= 19 && r1 <= 21, "standby: %d / %d rounds an hour", r0, r1);
        /* WatchdogMinutes 1: a round is never 120 s old before the next is due */
        r0 = attn_runs(60000ul, 0, 3600000ull, &p0, &g0);
        r1 = attn_runs(60000ul, 10000, 3600000ull, &p1, &g1);
        CHECK(r0 == 60 && r1 == 60 && p1 == 0, "1-min interval: nothing pulled (%d, %d, %d)", r0, r1, p1);
    }

    /* review item 5: rounds that take time and rounds that announce */
    {
        const unsigned long long DAY = 24ull * 3600000ull;
        sim_in_t in;
        sim_out_t base, att;
        memset(&in, 0, sizeof(in));
        in.interval = I;
        in.span = DAY;
        in.seed = 7;
        /* a fixed 60 s round, no announces: replaces exactly */
        in.dmin = in.dmax = 60000ul;
        base = attn_sim(&in);
        in.show_every = 10000ul;
        att = attn_sim(&in);
        CHECK(base.runs >= 130 && base.runs <= 132, "60 s rounds: %d a day without attention (one per 11 min)",
              base.runs);
        CHECK(att.runs >= base.runs - 1 && att.runs <= base.runs + 1, "60 s rounds, shown every 10 s: %d vs %d a day",
              att.runs, base.runs);
        CHECK(att.pulled > 100, "60 s rounds: %d pulled forward", att.pulled);
        CHECK(att.stale > 0, "shows during a round are refused as leftovers (%d)", att.stale);
        CHECK(att.min_gap >= CTL_ATTN_ROUND_AGE_MS && !att.three_in_iv, "gap %llu ms, %d windows with 3 rounds",
              att.min_gap, att.three_in_iv);
        /* 20..90 s rounds, no announces */
        in.dmin = 20000ul; in.dmax = 90000ul;
        for (unsigned sd = 1; sd <= 20; sd++) {
            in.seed = sd;
            in.show_every = 0;
            base = attn_sim(&in);
            in.show_every = 10000ul;
            att = attn_sim(&in);
            CHECK(att.runs >= base.runs - 2 && att.runs <= base.runs + 2, "seed %u: %d vs %d a day", sd, att.runs,
                  base.runs);
            CHECK(att.min_gap >= CTL_ATTN_ROUND_AGE_MS && !att.three_in_iv, "seed %u: gap %llu, %d", sd, att.min_gap,
                  att.three_in_iv);
            in.show_every = 7ul * 60000ul;       /* shown now and then */
            att = attn_sim(&in);
            CHECK(att.runs >= base.runs - 2 && att.runs <= base.runs + 2, "seed %u, every 7 min: %d vs %d", sd,
                  att.runs, base.runs);
        }
        /* rounds that announce (20 %): a decision restarts the deadline - an
         * announcing pulled round may bring the schedule forward by at most
         * one round; never more, never three rounds in one interval */
        in.announce_pct = 20;
        for (unsigned sd = 1; sd <= 20; sd++) {
            in.seed = sd;
            in.show_every = 0;
            base = attn_sim(&in);
            in.show_every = 10000ul;
            att = attn_sim(&in);
            CHECK(att.runs <= base.runs + att.pulled_ann + 2, "announce, seed %u: %d vs %d (+%d announcing pulls)", sd,
                  att.runs, base.runs, att.pulled_ann);
            CHECK(att.runs >= base.runs - 2, "announce, seed %u: %d vs %d", sd, att.runs, base.runs);
            CHECK(att.min_gap >= CTL_ATTN_ROUND_AGE_MS && !att.three_in_iv, "announce, seed %u: gap %llu, %d", sd,
                  att.min_gap, att.three_in_iv);
        }
        /* standby: 3-min interval, 20..90 s rounds */
        in.interval = 3ul * 60000ul;
        in.announce_pct = 0;
        in.seed = 3;
        in.show_every = 0;
        base = attn_sim(&in);
        in.show_every = 10000ul;
        att = attn_sim(&in);
        CHECK(att.runs >= base.runs - 2 && att.runs <= base.runs + 2 && !att.three_in_iv, "standby: %d vs %d a day",
              att.runs, base.runs);
        CHECK(att.shift_seen > 0 && att.shift_err == 0, "standby: %d of %d kept dues moved by more than the round",
              att.shift_err, att.shift_seen);
        /* 3.1.0 G4a (review of wp/v31-merge): 0..3 s at the loop top after
         * each round (the deferred work, M1's DoH contact) before the wait
         * arms. A pulled round's kept due moves by the round alone, never by
         * that time; the schedule keeps its properties */
        in.gap_max = 3000ul;
        for (unsigned iv = 0; iv < 2; iv++) {
            in.interval = iv ? 3ul * 60000ul : I;
            for (unsigned sd = 1; sd <= 10; sd++) {
                in.seed = sd;
                in.dmin = 20000ul; in.dmax = 90000ul;
                in.announce_pct = sd % 2 ? 0 : 20;
                in.show_every = 0;
                base = attn_sim(&in);
                in.show_every = 10000ul;
                att = attn_sim(&in);
                CHECK(att.pulled > 0 && att.shift_seen > 0 && att.shift_err == 0,
                      "gap, interval %lu, seed %u: %d of %d kept dues moved by the gap too (%d pulled)", in.interval,
                      sd, att.shift_err, att.shift_seen, att.pulled);
                CHECK(att.min_gap >= CTL_ATTN_ROUND_AGE_MS && !att.three_in_iv, "gap, seed %u: gap %llu, %d", sd,
                      att.min_gap, att.three_in_iv);
                /* a scheduled round's next due counts the gap (armed after
                 * it), a pulled round's does not: each pull may gain up to
                 * gap_max on the schedule, never more */
                CHECK(att.runs <= base.runs + att.pulled_ann + 2 +
                                  (int)((unsigned long long)att.pulled * in.gap_max / in.interval) &&
                      att.runs >= base.runs - 2,
                      "gap, interval %lu, seed %u: %d vs %d a day (%d pulled)", in.interval, sd, att.runs, base.runs,
                      att.pulled);
            }
        }
    }
}

static void test_watch_interval(void) {
    for (int m = 1; m <= 240; m++) {
        CHECK(ctl_watch_interval_ms(0, 0, m) == (unsigned long)m * 60000ul, "interval %d min", m);
        CHECK(ctl_watch_interval_ms(1, 0, m) == (unsigned long)(m < 3 ? m : 3) * 60000ul, "standby %d min", m);
    }
    CHECK(ctl_watch_interval_ms(0, 0, 1) == 60000ul && ctl_watch_interval_ms(1, 0, 1) == 60000ul, "1");
    CHECK(ctl_watch_interval_ms(0, 0, 2) == 120000ul && ctl_watch_interval_ms(1, 0, 2) == 120000ul, "2");
    CHECK(ctl_watch_interval_ms(0, 0, 3) == 180000ul && ctl_watch_interval_ms(1, 0, 3) == 180000ul, "3");
    CHECK(ctl_watch_interval_ms(0, 0, 240) == 240ul * 60000ul && ctl_watch_interval_ms(1, 0, 240) == 180000ul, "240");
    CHECK(ctl_watch_interval_ms(0, 0, 0) == 60000ul && ctl_watch_interval_ms(0, 0, -5) == 60000ul, "below 1: 1");
    CHECK(ctl_watch_interval_ms(0, 0, 241) == 240ul * 60000ul && ctl_watch_interval_ms(1, 0, 100000) == 180000ul,
          "above 240: 240");

    /* the standby back-off (review item 3) */
    for (int m = 1; m <= 240; m++)
        CHECK(ctl_watch_interval_ms(1, 1, m) == (unsigned long)m * 60000ul &&
              ctl_watch_interval_ms(0, 1, m) == (unsigned long)m * 60000ul, "back-off: full interval %d", m);
    CHECK(ctl_standby_backoff(0, CTL_SB_STANDBY, 1) == 1, "standby again after its own rescan: back off");
    CHECK(ctl_standby_backoff(1, CTL_SB_STANDBY, 0) == 0, "standby from another scan: short again");
    CHECK(ctl_standby_backoff(0, CTL_SB_STANDBY, 0) == 0, "first standby (from active): short");
    CHECK(ctl_standby_backoff(1, CTL_SB_ROUND_OK, 0) == 0, "a round that succeeded: short again");
    CHECK(ctl_standby_backoff(1, CTL_SB_RESTART, 0) == 0, "a command / network change: short again");
    CHECK(ctl_standby_backoff(1, 99, 0) == 1 && ctl_standby_backoff(0, 99, 1) == 0, "unknown event: unchanged");
    {
        int on = sb_rescans(1, 3600000ull), off = sb_rescans(0, 3600000ull);
        CHECK(on <= 6, "flaky standby with the back-off: %d full rescans an hour", on);
        CHECK(off >= 12, "without it: %d an hour (the reason for the back-off)", off);
        /* the flag set, then a round succeeds: the next interval is short */
        {
            int f = ctl_standby_backoff(0, CTL_SB_STANDBY, 1);
            CHECK(ctl_watch_interval_ms(1, f, 10) == 600000ul, "backed off: 10 min");
            f = ctl_standby_backoff(f, CTL_SB_ROUND_OK, 0);
            CHECK(ctl_watch_interval_ms(1, f, 10) == 180000ul, "after a good round: 3 min");
        }
    }

    /* the kept mark and the standby transition */
    {
        const unsigned long A = 10ul * 60000ul, S = ctl_watch_interval_ms(1, 0, 10);
        const unsigned long long now = 70000000ull;
        unsigned long long due, kept_due;
        unsigned long kept_iv;
        /* a round pulled forward 5 min early: the next due 15 min away, kept */
        due = kept_due = ctl_wd_next(now + 5ul * 60000ul, now, A);
        kept_iv = A;
        CHECK(due == now + 15ul * 60000ul, "kept due: old due + interval");
        CHECK(ctl_wd_is_kept(due, kept_due, kept_iv, A), "marked kept with this interval");
        CHECK(ctl_wd_arm(due, ctl_wd_is_kept(due, kept_due, kept_iv, A), now, A) == due, "the wait keeps it");
        /* the state becomes standby: the interval shrinks to 3 min, the mark no
         * longer holds (another interval), the deadline comes to one new interval */
        CHECK(!ctl_wd_is_kept(due, kept_due, kept_iv, S), "standby: not kept with another interval");
        CHECK(ctl_wd_arm(due, ctl_wd_is_kept(due, kept_due, kept_iv, S), now, S) == now + S,
              "standby: the deadline comes forward to 3 min");
        /* even a kept flag (mistaken caller) cannot hold it past two new intervals */
        CHECK(ctl_wd_arm(due, 1, now, S) == now + S, "standby: kept flag, still at most two new intervals");
        /* a plain 10-min deadline 8 min away becomes 3 min in standby */
        CHECK(ctl_wd_arm(now + 8ul * 60000ul, 0, now, S) == now + S, "standby: a plain deadline comes forward");
        /* back to active: a 3-min deadline stays (sooner is fine) */
        CHECK(ctl_wd_arm(now + 2ul * 60000ul, 0, now, A) == now + 2ul * 60000ul, "active again: the sooner due stays");
        /* the mark is for that due only */
        CHECK(!ctl_wd_is_kept(due + 1, kept_due, kept_iv, A), "another due: not kept");
        CHECK(!ctl_wd_is_kept(0, 0, A, A), "unarmed: not kept");
        CHECK(!ctl_wd_is_kept(due, 0, 0, A), "no mark (restart / drop): not kept");
        CHECK(ctl_wd_arm(due, ctl_wd_is_kept(due, 0, 0, A), now, A) == now + A,
              "a restart/drop cleared the mark: one interval at most");
    }
}

/* the yield counter's reset rule (K4 round 3) */
static void test_yield_reset(void) {
    CHECK(!ctl_net_yields_reset(1), "an interrupted start pending: the yields survive");
    CHECK(ctl_net_yields_reset(0), "the loop idles with nothing interrupted: reset");
}

/* ---------- K4-A: which changes end a start, and the bound ---------- */
static void test_net_yield(void) {
    int yields = 0, net, bounded = 0;
    /* scenario: a WSL / Hyper-V / Docker / VPN adapter flaps every ~30 s -
     * the event fires, but the id the network would get is the identified
     * one: the walk goes on and records (same id = same data); the change
     * stays pending for the loop */
    net = ctl_net_class(1, 1, 1);
    CHECK(net == CTL_NET_SAME, "A: flapping adapter, same id: SAME");
    for (int k = 0; k < 20; k++) {   /* every trial of a scan, every flap */
        CHECK(ctl_scan_go(0, net, yields) == CTL_GO, "A: flapping adapter: trial %d goes on", k);
        CHECK(ctl_may_record(1, 3, net, 0), "A: flapping adapter: trial %d recorded", k);
    }
    CHECK(ctl_scan_go(1, net, yields) == CTL_YIELD_CMD, "A: a click still comes first");
    /* scenario: a real network change (another gateway): the walk ends */
    net = ctl_net_class(1, 1, 0);
    CHECK(ctl_scan_go(0, net, 0) == CTL_YIELD_NET, "A: real change: yield");
    /* scenario: the id cannot be determined (no route right now): as another */
    net = ctl_net_class(1, 0, 1);
    CHECK(net == CTL_NET_OTHER, "A: id unknown: OTHER");
    CHECK(ctl_scan_go(0, net, 0) == CTL_YIELD_NET && !ctl_may_record(1, 3, net, 0), "A: id unknown: yield, no record");
    /* scenario: the bound - a network that keeps really changing: two
     * yields, then the third walk of the sequence finishes without records */
    net = CTL_NET_OTHER;
    for (yields = 0; ctl_scan_go(0, net, yields) == CTL_YIELD_NET; yields++) {
        CHECK(yields < 10, "A: the bound ends the yields");
        if (yields >= 10) break;
    }
    CHECK(yields == CTL_NET_YIELD_MAX && CTL_NET_YIELD_MAX == 2, "A: exactly two network yields (%d)", yields);
    CHECK(ctl_net_bounded(net, yields), "A: bound reached");
    bounded = ctl_net_bounded(net, yields);
    CHECK(!ctl_may_record(1, 3, net, bounded), "A: bound: nothing recorded");
    /* the bounded walk stays without records even when the id comes back */
    CHECK(!ctl_may_record(1, 3, CTL_NET_SAME, bounded) && !ctl_may_record(1, 3, CTL_NET_NONE, bounded),
          "A: bound: sticky for the walk");
    CHECK(ctl_scan_go(0, CTL_NET_OTHER, yields) == CTL_GO && ctl_scan_go(1, CTL_NET_OTHER, yields) == CTL_YIELD_CMD,
          "A: bound: the walk goes on, a click still yields");
    /* SAME / NONE never count toward the bound */
    CHECK(!ctl_net_bounded(CTL_NET_SAME, 5) && !ctl_net_bounded(CTL_NET_NONE, 5) && !ctl_net_bounded(CTL_NET_OTHER, 1),
          "A: bound only for another id after two yields");
}

/* ---------- a state without a decision in force (3.0.0, bug hunt F4 / F5) ---------- */
static void test_idle_check(void) {
    /* F4 scenario: offline shown, the link comes back with a network change
     * and the unblocked targets open without the engine - before, that was
     * "healthy" and offline stayed up to 30 s: now a start */
    CHECK(ctl_idle_check(CTL_SHOWN_OFFLINE, 0, 0) == CTL_CHK_START, "F4: offline is never healthy");
    /* F4 scenario: a driver error with an automatic retry (retry_due), the
     * targets open without the engine - before, the watchdog's OK kept the
     * error for good: now a start (the STANDBY rule decides there) */
    CHECK(ctl_idle_check(CTL_SHOWN_ERROR, 1, 0) == CTL_CHK_START, "F4: retried error starts");
    /* F4 scenario: "Bağlantı kontrol ediliyor…" left over while idle */
    CHECK(ctl_idle_check(CTL_SHOWN_BUSY, 0, 0) == CTL_CHK_START, "F4: leftover busy state starts");
    /* F1 scenario: a scan ended for the pending network change - the change
     * starts it once (not zero: a healthy-looking round must not keep the
     * scanning state; not two: the start clears the flag) */
    for (int sh = CTL_SHOWN_DECIDED; sh <= CTL_SHOWN_BUSY; sh++)
        for (int rd = 0; rd <= 1; rd++)
            CHECK(ctl_idle_check(sh, rd, 1) == CTL_CHK_START, "F1: an interrupted start always starts (%d %d)", sh, rd);
    /* F5 scenario: "Motor sürekli kapanıyor" / "Başlatılamadı" (retry_due 0,
     * "only a click can"): neither the watchdog nor a network change retries */
    CHECK(ctl_idle_check(CTL_SHOWN_ERROR, 0, 0) == CTL_CHK_HOLD, "F5: only a click retries");
    /* a decision in force is checked as before (active / partial / standby) */
    CHECK(ctl_idle_check(CTL_SHOWN_DECIDED, 0, 0) == CTL_CHK_HEALTH, "decided: health check");
    CHECK(ctl_idle_check(CTL_SHOWN_DECIDED, 1, 0) == CTL_CHK_HEALTH, "decided: retry_due is an error's flag only");
    CHECK(ctl_idle_check(CTL_SHOWN_BUSY + 1, 0, 0) == CTL_CHK_START, "an unknown class is no decision");
}

/* ---------- the managed state shown (3.0.0, bug hunt F2) ---------- */
static void test_managed_mismatch(void) {
    /* F2 scenario: managed -> rescan -> its re-check of the managed state is
     * cancelled by a site test; the window says "Bağlantı kontrol ediliyor…"
     * with no engine while the controller idles: wrong, a start follows */
    CHECK(ctl_managed_mismatch(CTL_VIEW_BUSY, 1, 1), "F2: busy behind a managed gate while idle");
    /* ... but not while a command or a network change is still to be handled */
    CHECK(!ctl_managed_mismatch(CTL_VIEW_BUSY, 1, 0), "F2: busy while work is queued: not yet");
    /* busy on an ordinary network is not this invariant's business */
    CHECK(!ctl_managed_mismatch(CTL_VIEW_BUSY, 0, 1), "busy, no managed gate");
    /* the rules that held before */
    CHECK(ctl_managed_mismatch(CTL_VIEW_MANAGED, 0, 1), "managed shown without the gate");
    CHECK(ctl_managed_mismatch(CTL_VIEW_MANAGED, 0, 0), "managed shown without the gate (queued work too)");
    CHECK(!ctl_managed_mismatch(CTL_VIEW_MANAGED, 1, 1), "managed shown with the gate");
    CHECK(ctl_managed_mismatch(CTL_VIEW_PROTECTED, 1, 0), "protection claimed behind a managed gate");
    CHECK(!ctl_managed_mismatch(CTL_VIEW_PROTECTED, 0, 1), "protection on an ordinary network");
    for (int idle = 0; idle <= 1; idle++) {
        CHECK(!ctl_managed_mismatch(CTL_VIEW_OTHER, 1, idle), "offline / error with a managed gate: legitimate");
        CHECK(!ctl_managed_mismatch(CTL_VIEW_OTHER, 0, idle), "offline / error, no gate");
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
    {   /* a hand-written Targets= entry is a user site, never required */
        const wchar_t *t[] = { L"discord.com", L"x.org" };
        const wchar_t *s[] = { L"a.com" };
        const wchar_t *wr[] = { L"discord.com" }, *wu[] = { L"a.com", L"x.org" };
        split(t, 2, s, 1, 1, req, user, &o);
        CHECK(same(req, o.nreq, wr, 1) && same(user, o.nuser, wu, 2), "hand-written entry is a user site");
    }
    {   /* Sites= empty: the other Targets= names are still user sites */
        const wchar_t *t[] = { L"discord.com", L"x.org" };
        const wchar_t *wr[] = { L"discord.com" }, *wu[] = { L"x.org" };
        split(t, 2, NULL, 0, 1, req, user, &o);
        CHECK(same(req, o.nreq, wr, 1) && same(user, o.nuser, wu, 1), "empty Sites=");
    }
    {   /* downgrade then upgrade: 2.2 wrote Sites=a.com, 2.1.0 then learned
         * y.com into Targets=; y.com must not become required */
        const wchar_t *t[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com", L"y.com" };
        const wchar_t *s[] = { L"a.com" };
        const wchar_t *wu[] = { L"a.com", L"y.com" };
        split(t, 4, s, 1, 1, req, user, &o);
        CHECK(same(req, o.nreq, B, 3) && same(user, o.nuser, wu, 2), "downgrade/upgrade: learned site stays a user site");
    }
    {   /* a hand-edited Targets= cut at 511 characters: the cut name is a site */
        const wchar_t *t[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com", L"some-long-na.co" };
        const wchar_t *s[] = { L"a.com" };
        split(t, 4, s, 1, 1, req, user, &o);
        CHECK(same(req, o.nreq, B, 3) && o.nuser == 2, "truncated entry is a user site");
    }
    {   /* a built-in the user took out of Targets= but listed in Sites= */
        const wchar_t *t[] = { L"www.roblox.com" };
        const wchar_t *s[] = { L"discord.com" };
        const wchar_t *wr[] = { L"www.roblox.com" };
        split(t, 1, s, 1, 1, req, user, &o);
        CHECK(same(req, o.nreq, wr, 1) && same(user, o.nuser, s, 1), "built-in listed as a site");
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
    {   /* cap: 8 in all (Sites= first, then the other Targets= names) */
        const wchar_t *t[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com", L"1.com", L"2.com",
                               L"3.com", L"4.com", L"5.com" };
        const wchar_t *s[] = { L"a.com", L"b.com", L"c.com" };
        const wchar_t *wu[] = { L"a.com", L"b.com", L"c.com", L"1.com", L"2.com" };
        split(t, 8, s, 3, 1, req, user, &o);
        CHECK(o.nreq == 3 && same(user, o.nuser, wu, 5) && o.dropped_user == 3, "total cap %d %d %d", o.nreq,
              o.nuser, o.dropped_user);
    }
    {   /* cap: at most max_req required (a longer built-in list) */
        const wchar_t *b8[] = { L"1.com", L"2.com", L"3.com", L"4.com", L"5.com", L"6.com", L"7.com", L"8.com" };
        ctl_split_targets(b8, 8, NULL, 0, 0, b8, 8, 6, 8, req, user, &o);
        CHECK(o.nreq == 6 && o.dropped_req == 2, "required cap %d %d", o.nreq, o.dropped_req);
    }
    {   /* nothing at all */
        split(NULL, 0, NULL, 0, 0, req, user, &o);
        CHECK(o.fallback && o.nreq == 3 && o.nuser == 0, "nothing");
    }
}

/* ---------- A10 ---------- */
static void test_rows(void) {
    wchar_t old[8][CTL_HOST_CAP];
    int ook[8] = { 1, 0, 1 }, oms[8] = { 120, -1, 300 }, ok[8], ms[8];
    const wchar_t *names[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com", L"new.com" };
    wcscpy(old[0], L"discord.com");
    wcscpy(old[1], L"www.roblox.com");
    wcscpy(old[2], L"www.wattpad.com");
    ctl_keep_rows((const wchar_t (*)[CTL_HOST_CAP])old, ook, oms, 3, names, 4, L"new.com", ok, ms);
    CHECK(ok[0] == 1 && ms[0] == 120 && ok[1] == 0 && ok[2] == 1 && ms[2] == 300, "rows kept");
    CHECK(ok[3] == 1 && ms[3] == -1, "new site marked open");
    /* a removed row disappears, the others keep their place in the new list */
    {
        const wchar_t *n2[] = { L"www.wattpad.com", L"discord.com" };
        ctl_keep_rows((const wchar_t (*)[CTL_HOST_CAP])old, ook, oms, 3, n2, 2, NULL, ok, ms);
        CHECK(ok[0] == 1 && ms[0] == 300 && ok[1] == 1 && ms[1] == 120, "reordered");
    }
    /* unknown host, no mark */
    {
        const wchar_t *n3[] = { L"x.com" };
        ctl_keep_rows((const wchar_t (*)[CTL_HOST_CAP])old, ook, oms, 3, n3, 1, NULL, ok, ms);
        CHECK(ok[0] == -1 && ms[0] == -1, "unknown row");
    }
    /* long names: rows hold them whole, so two names that differ only
     * after 63 characters keep their own results */
    {
        wchar_t l1[80], l2[80];
        const wchar_t *n4[2];
        for (int i = 0; i < 70; i++) l1[i] = L'a';
        l1[70] = 0;
        wcscpy(l2, l1);
        l2[66] = L'b';
        wcscpy(old[0], l1);
        wcscpy(old[1], l2);
        n4[0] = l2;
        n4[1] = l1;
        ctl_keep_rows((const wchar_t (*)[CTL_HOST_CAP])old, ook, oms, 2, n4, 2, NULL, ok, ms);
        CHECK(ok[0] == 0 && ms[0] == -1 && ok[1] == 1 && ms[1] == 120, "long names matched whole");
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

/* ---------- the scan's early stop (K2 review) ---------- */
static void test_scan_stop(void) {
    const long one = 1000000;
    /* a strong known method on a network with history: stop at once */
    CHECK(ctl_scan_stop_known(1, 3, 0, 800000, one) == 1, "4/4 stops");
    CHECK(ctl_scan_stop_known(1, 2, 0, 500000, one) == 1, "exactly the middle stops");
    /* a weak one that keeps working (about 1 of 3): keep exploring */
    CHECK(ctl_scan_stop_known(1, 3, 0, 180000, one) == 0, "weak keeps exploring");
    CHECK(ctl_scan_stop_known(1, 3, 0, 499999, one) == 0, "just below the middle");
    /* the old preconditions are unchanged */
    CHECK(ctl_scan_stop_known(0, 3, 0, 900000, one) == 0, "not known before");
    CHECK(ctl_scan_stop_known(1, 1, 0, 900000, one) == 0, "only one known");
    CHECK(ctl_scan_stop_known(1, 3, 1, 900000, one) == 0, "an extra trial was made");
}

/* ---------- home's scan codes (3.0.0) ---------- */
static void test_home_codes(void) {
    /* the provider changed its blocking: a broken method's rescan ended elsewhere */
    CHECK(ctl_new_method(1, 1, 0, 3, 1) == 1, "watchdog rescan, other preset, same network");
    CHECK(ctl_new_method(1, 1, 3, 3, 1) == 0, "same preset again");
    CHECK(ctl_new_method(1, 0, 0, 3, 1) == 0, "user's rescan / reconnect / extra trial: not broke");
    CHECK(ctl_new_method(1, 1, 0, 3, 0) == 0, "another network");
    CHECK(ctl_new_method(1, 1, -1, 3, 1) == 0, "nothing ran before");
    CHECK(ctl_new_method(0, 1, 0, 3, 1) == 0, "not the sequence's own decision");
    CHECK(ctl_new_method(1, 1, 0, -1, 1) == 0, "no preset");
    CHECK(ctl_scan_prev(1, 4, -1) == 4, "scan prev: the running engine");
    CHECK(ctl_scan_prev(1, 4, 2) == 4, "scan prev: a running engine beats the hint");
    CHECK(ctl_scan_prev(0, 4, 2) == 2, "scan prev: stopped by the watchdog: the hint");
    CHECK(ctl_scan_prev(0, -1, 2) == 2, "scan prev: no engine, hint");
    CHECK(ctl_scan_prev(0, -1, -1) == -1, "scan prev: nothing ran");
    CHECK(ctl_scan_prev(1, -1, 2) == -1, "scan prev: alive without a preset");
    CHECK(ctl_new_method(1, 1, ctl_scan_prev(0, -1, 0), 3, 1) == 1, "hint: the watchdog rescan raises the note");
    /* first run: once per sequence */
    CHECK(ctl_first_run(-1, 1, 0) == 1, "undecided, nothing learned");
    CHECK(ctl_first_run(-1, 1, 2) == 0, "undecided, learned");
    CHECK(ctl_first_run(1, 1, 1) == 1, "restarted after trial 1 was recorded: still the first run");
    CHECK(ctl_first_run(0, 1, 0) == 0, "latched 0 stays 0");
    CHECK(ctl_first_run(1, 0, 3) == 0, "another network: decided again (learned)");
    CHECK(ctl_first_run(0, 0, 0) == 1, "another network: decided again (nothing learned)");
}

/* ---------- timed pause (3.0.0) ---------- */
#define MIN_MS 60000ull

static void test_pause_cmd(void) {
    ctl_pause_t p = { 0, 0 };
    unsigned long long t0 = 5000000ull;
    /* the accepted range */
    CHECK(!ctl_pause_minutes_ok(0) && ctl_pause_minutes_ok(1) && ctl_pause_minutes_ok(60) &&
          ctl_pause_minutes_ok(1440) && !ctl_pause_minutes_ok(1441) && !ctl_pause_minutes_ok(-60) &&
          !ctl_pause_minutes_ok(2147483647L), "range 1..1440");
    /* refused: nothing changes, paused or not */
    CHECK(ctl_pause_cmd(&p, 0, 1, 0, t0) == CTL_PCMD_REFUSE && !p.timed, "0 refused");
    CHECK(ctl_pause_cmd(&p, 0, 1, 1441, t0) == CTL_PCMD_REFUSE && !p.timed, "1441 refused");
    CHECK(ctl_pause_cmd(&p, 0, 1, -5, t0) == CTL_PCMD_REFUSE && !p.timed, "negative refused");
    /* a timed pause from running */
    CHECK(ctl_pause_cmd(&p, 0, 1, 60, t0) == CTL_PCMD_PAUSE && p.timed && p.deadline == t0 + 60 * MIN_MS,
          "timed pause");
    /* refused while timed: the timer is kept */
    CHECK(ctl_pause_cmd(&p, 1, 1, 5000, t0 + 5) == CTL_PCMD_REFUSE && p.timed && p.deadline == t0 + 60 * MIN_MS,
          "refused keeps the timer");
    /* a second timed pause replaces the deadline (also a shorter one) */
    CHECK(ctl_pause_cmd(&p, 1, 1, 10, t0 + 30 * MIN_MS) == CTL_PCMD_RETIME && p.timed &&
          p.deadline == t0 + 40 * MIN_MS, "retime shorter");
    CHECK(ctl_pause_cmd(&p, 1, 1, 1440, t0 + 30 * MIN_MS) == CTL_PCMD_RETIME &&
          p.deadline == t0 + 30 * MIN_MS + 1440 * MIN_MS, "retime longest");
    /* a plain pause while timed: untimed */
    CHECK(ctl_pause_cmd(&p, 1, 0, 0, t0) == CTL_PCMD_UNTIME && !p.timed, "plain makes it untimed");
    /* and once more: ignored (the old "already paused") */
    CHECK(ctl_pause_cmd(&p, 1, 0, 0, t0) == CTL_PCMD_IGNORE && !p.timed, "plain twice ignored");
    /* the plain pause's minutes are never looked at */
    CHECK(ctl_pause_cmd(&p, 1, 0, 99999, t0) == CTL_PCMD_IGNORE && !p.timed, "plain ignores minutes");
    /* a timed pause while plainly paused: timed */
    CHECK(ctl_pause_cmd(&p, 1, 1, 60, t0) == CTL_PCMD_RETIME && p.timed && p.deadline == t0 + 60 * MIN_MS,
          "timed while plain");
    /* a plain pause from running clears a stale timer */
    p.timed = 1;
    p.deadline = 7;
    CHECK(ctl_pause_cmd(&p, 0, 0, 0, t0) == CTL_PCMD_PAUSE && !p.timed, "plain pause, stale timer cleared");
    /* paused flag 0 with a stale timer (ended by a rescan) and a plain pause
     * again later: never "untime" */
    p.timed = 1;
    CHECK(ctl_pause_cmd(&p, 0, 0, 0, t0) == CTL_PCMD_PAUSE, "not paused: a pause, not an untime");
}

static void test_pause_due(void) {
    ctl_pause_t p = { 0, 0 };
    unsigned long w;
    unsigned long long late, t0 = 1000ull, dl;
    /* not paused / untimed: nothing, infinite wait */
    CHECK(ctl_pause_due(&p, 0, 0, 0, t0, &w, &late) == CTL_PDUE_NONE && w == CTL_PAUSE_NO_WAIT && late == 0,
          "running");
    CHECK(ctl_pause_due(&p, 1, 0, 0, t0, &w, NULL) == CTL_PDUE_NONE && w == CTL_PAUSE_NO_WAIT, "plain paused");
    ctl_pause_cmd(&p, 0, 1, 60, t0);
    dl = p.deadline;
    /* never early: every moment before the deadline waits, at most a minute */
    for (unsigned long long now = t0; now < dl; now += 997) {
        ctl_pause_t q = p;
        ctl_pdue_t d = ctl_pause_due(&q, 1, 0, 0, now, &w, &late);
        if (d != CTL_PDUE_WAIT || w == 0 || w > CTL_PAUSE_POLL_MS || w > dl - now || !q.timed) {
            CHECK(0, "early or bad wait at %llu: d=%d w=%lu", now - t0, (int)d, w);
            break;
        }
    }
    {
        ctl_pause_t q = p;
        CHECK(ctl_pause_due(&q, 1, 0, 0, dl - 1, &w, NULL) == CTL_PDUE_WAIT && w == 1, "1 ms before");
        CHECK(ctl_pause_due(&q, 1, 0, 0, dl - 30000, &w, NULL) == CTL_PDUE_WAIT && w == 30000, "30 s before");
        CHECK(ctl_pause_due(&q, 1, 0, 0, t0, &w, NULL) == CTL_PDUE_WAIT && w == CTL_PAUSE_POLL_MS, "capped wait");
    }
    /* exactly at the deadline: resume, timer cleared, then nothing more */
    {
        ctl_pause_t q = p;
        CHECK(ctl_pause_due(&q, 1, 0, 0, dl, &w, &late) == CTL_PDUE_RESUME && late == 0 && !q.timed &&
              w == CTL_PAUSE_NO_WAIT, "at the deadline");
        CHECK(ctl_pause_due(&q, 1, 0, 0, dl + 5, &w, &late) == CTL_PDUE_NONE, "fires once");
    }
    /* a sleep that outlasts the deadline: GetTickCount64 went on during the
     * sleep, so the first look after the wake resumes (late = the overrun) */
    {
        ctl_pause_t q = p;
        unsigned long long wake = dl + 3ull * 3600000ull;
        CHECK(ctl_pause_due(&q, 1, 0, 0, wake, &w, &late) == CTL_PDUE_RESUME && late == 3ull * 3600000ull,
              "resumed at wake");
    }
    /* a short sleep: still waits for the rest */
    {
        ctl_pause_t q = p;
        CHECK(ctl_pause_due(&q, 1, 0, 0, t0 + 20 * MIN_MS, &w, NULL) == CTL_PDUE_WAIT && q.timed,
              "short sleep waits");
    }
    /* the wall clock is no input at all: the decision depends on the
     * monotonic now only (the display follows it, see test_pause_wall) */
    /* the conflicting-service question is open: unpaused, start held */
    {
        ctl_pause_t q = p;
        CHECK(ctl_pause_due(&q, 1, 1, 0, dl, &w, NULL) == CTL_PDUE_RESUME_HELD && !q.timed, "conflict: held");
        q = p;
        CHECK(ctl_pause_due(&q, 1, 1, 0, dl - 10, &w, NULL) == CTL_PDUE_WAIT && w == 10, "conflict: waits too");
    }
    /* exit in progress: nothing, the timer is not touched */
    {
        ctl_pause_t q = p;
        CHECK(ctl_pause_due(&q, 1, 0, 1, dl + 1, &w, NULL) == CTL_PDUE_NONE && q.timed, "quitting");
    }
    /* ended by "Devam et", a rescan, auto, a profile, "Yine de çalıştır":
     * paused is 0 - the timer is cleared and never fires later */
    {
        ctl_pause_t q = p;
        CHECK(ctl_pause_due(&q, 0, 0, 0, t0 + 5, &w, NULL) == CTL_PDUE_NONE && !q.timed, "resume clears");
        CHECK(ctl_pause_due(&q, 1, 0, 0, dl + 5, &w, NULL) == CTL_PDUE_NONE, "a later plain pause is untimed");
    }
    /* each state the controller can show while paused: ST_PAUSED with an
     * offline link, a managed network or a driver error underneath are all
     * the same inputs (paused, no conflict): RESUME, i.e. "Devam et"'s start,
     * whose prelude finds the offline link / the managed network / the error */
    {
        ctl_pause_t q = p;
        CHECK(ctl_pause_due(&q, 1, 0, 0, dl + 100, &w, &late) == CTL_PDUE_RESUME && late == 100,
              "paused (any underlying state)");
    }
    /* a deadline near the top of the clock does not wrap */
    {
        ctl_pause_t q = { 0, 0 };
        unsigned long long big = 0xFFFFFFFFFFFFFFFFull - 1441ull * MIN_MS;
        ctl_pause_cmd(&q, 0, 1, 1440, big);
        CHECK(q.deadline > big && ctl_pause_due(&q, 1, 0, 0, big, &w, NULL) == CTL_PDUE_WAIT, "no wrap");
    }
}

static void test_pause_wall(void) {
    ctl_pause_t p = { 0, 0 };
    unsigned long long utc = 133900000000000000ull, t0 = 777ull;   /* some day in 2025 */
    CHECK(ctl_pause_wall(&p, 1, t0, utc) == 0, "untimed: 0");
    ctl_pause_cmd(&p, 0, 1, 60, t0);
    CHECK(ctl_pause_wall(&p, 0, t0, utc) == 0, "not paused: 0");
    CHECK(ctl_pause_wall(&p, 1, t0, utc) == utc + 3600ull * 10000000ull, "an hour from now");
    /* 20 minutes later, wall clock set back by 2 hours: the shown end moves
     * with it (it is now + time left), the pause itself does not */
    {
        unsigned long long now = t0 + 20 * MIN_MS, wall = utc + 1200ull * 10000000ull - 7200ull * 10000000ull;
        CHECK(ctl_pause_wall(&p, 1, now, wall) == wall + 2400ull * 10000000ull, "clock set back");
        wall = utc + 1200ull * 10000000ull + 86400ull * 10000000ull;   /* forward a day */
        CHECK(ctl_pause_wall(&p, 1, now, wall) == wall + 2400ull * 10000000ull, "clock set forward");
    }
    /* past the deadline (before the controller acted): now */
    CHECK(ctl_pause_wall(&p, 1, p.deadline + 5, utc) == utc, "past: now");
    /* jitter is not a change; a real change and 0 are taken at once */
    CHECK(ctl_pause_wall_keep(utc, utc + 15000000ull) == utc, "1.5 s later kept");
    CHECK(ctl_pause_wall_keep(utc, utc - 15000000ull) == utc, "1.5 s earlier kept");
    CHECK(ctl_pause_wall_keep(utc, utc + 20000000ull) == utc + 20000000ull, "2 s taken");
    CHECK(ctl_pause_wall_keep(utc, 0) == 0, "0 taken");
    CHECK(ctl_pause_wall_keep(0, utc) == utc, "from 0 taken");
}

/* the minutes an update's hand-over passes on (--start-paused-for N) */
static void test_pause_left(void) {
    ctl_pause_t p = { 0, 0 };
    unsigned long long t0 = 123456ull;
    CHECK(ctl_pause_left_minutes(&p, 1, t0) == 0, "untimed: 0 (plain --start-paused)");
    ctl_pause_cmd(&p, 0, 1, 60, t0);
    CHECK(ctl_pause_left_minutes(&p, 0, t0) == 0, "not paused: 0");
    CHECK(ctl_pause_left_minutes(&p, 1, t0) == 60, "all of it");
    CHECK(ctl_pause_left_minutes(&p, 1, t0 + 1) == 60, "rounded up: 59:59.999 -> 60");
    CHECK(ctl_pause_left_minutes(&p, 1, t0 + MIN_MS) == 59, "a whole minute later: 59");
    CHECK(ctl_pause_left_minutes(&p, 1, t0 + 59 * MIN_MS + 1) == 1, "the last minute: 1");
    CHECK(ctl_pause_left_minutes(&p, 1, p.deadline - 1) == 1, "1 ms left: 1");
    CHECK(ctl_pause_left_minutes(&p, 1, p.deadline) == 1, "at the deadline: still 1, never 0");
    CHECK(ctl_pause_left_minutes(&p, 1, p.deadline + 10 * MIN_MS) == 1, "passed during the install: 1");
    /* never earlier than the old deadline: N minutes from any moment before
     * it end at or after it */
    for (unsigned long long now = t0; now < p.deadline; now += 7919) {
        long m = ctl_pause_left_minutes(&p, 1, now);
        if (m < 1 || m > 1440 || now + (unsigned long long)m * MIN_MS < p.deadline ||
            now + (unsigned long long)(m - 1) * MIN_MS >= p.deadline) {
            CHECK(0, "rounding at %llu: %ld", now - t0, m);
            break;
        }
    }
    /* the longest: 1440, and a timer set the same moment hands over 1440 */
    ctl_pause_cmd(&p, 1, 1, 1440, t0);
    CHECK(ctl_pause_left_minutes(&p, 1, t0) == 1440, "longest");
    p.deadline = t0 + 5000ull * MIN_MS;   /* cannot happen; clamped anyway */
    CHECK(ctl_pause_left_minutes(&p, 1, t0) == 1440, "clamped to 1440");
    /* what the new process does with N: the same timer as CMD_PAUSE_FOR */
    {
        ctl_pause_t q = { 0, 0 };
        unsigned long w;
        CHECK(ctl_pause_cmd(&q, 0, 1, 37, 5ull) == CTL_PCMD_PAUSE && q.deadline == 5ull + 37 * MIN_MS &&
              ctl_pause_due(&q, 1, 0, 0, 5ull + 37 * MIN_MS, &w, NULL) == CTL_PDUE_RESUME, "handed over timer runs out");
    }
}

/* ---------- removing a user site (3.0.0) ---------- */
/* What a row of g_ui.target holds for a list name: set_targets_ui's copy
 * (app.c), into a row of the real width. */
static void row_of(wchar_t *row, const wchar_t *name) {
    wcsncpy(row, name, CTL_HOST_CAP - 1);
    row[CTL_HOST_CAP - 1] = 0;
}

static void test_remove(void) {
    static const wchar_t *const req[] = { L"discord.com", L"www.roblox.com" };
    wchar_t x63[80], y[90], dot[90], d1[90], d2[90], row[CTL_HOST_CAP], cut[64], longest[CTL_HOST_CAP];
    const wchar_t *user[4];
    int idx;
    user[0] = L"wikipedia.org";
    user[1] = L"www.wattpad.com";   /* a built-in default that is a user site here */
    CHECK(ctl_site_remove_kind(L"wikipedia.org", req, 2, user, 2, &idx) == CTL_RM_USER && idx == 0, "user");
    CHECK(ctl_site_remove_kind(L"WikiPedia.ORG", req, 2, user, 2, &idx) == CTL_RM_USER && idx == 0,
          "case-insensitive");
    CHECK(ctl_site_remove_kind(L"www.wattpad.com", req, 2, user, 2, &idx) == CTL_RM_USER && idx == 1,
          "a default that is not required is a user site");
    CHECK(ctl_site_remove_kind(L"discord.com", req, 2, user, 2, &idx) == CTL_RM_BUILTIN && idx == -1, "built-in");
    CHECK(ctl_site_remove_kind(L"DISCORD.COM", req, 2, user, 2, &idx) == CTL_RM_BUILTIN, "built-in any case");
    CHECK(ctl_site_remove_kind(L"example.com", req, 2, user, 2, &idx) == CTL_RM_ABSENT && idx == -1, "absent");
    CHECK(ctl_site_remove_kind(L"", req, 2, user, 2, &idx) == CTL_RM_ABSENT, "empty");
    CHECK(ctl_site_remove_kind(NULL, req, 2, user, 2, &idx) == CTL_RM_ABSENT, "NULL");
    CHECK(ctl_site_remove_kind(L"wikipedia.or", req, 2, user, 2, &idx) == CTL_RM_ABSENT, "a prefix is not a match");
    CHECK(ctl_site_remove_kind(L"wikipedia.org", req, 2, user, 0, &idx) == CTL_RM_ABSENT, "no user sites");

    /* review case (a): X is exactly 63 characters, Y = X + more. "sil" on
     * Y's row must remove Y (with 64-character rows the row read X, and X
     * was removed) */
    wmemset(x63, L'a', 59);
    wcscpy(x63 + 59, L".com");                 /* 63 characters */
    wcscpy(y, x63);
    wcscat(y, L".tr");                         /* 66 characters, starts with X */
    user[2] = x63;
    user[3] = y;
    CHECK(wcslen(x63) == 63 && wcslen(y) == 66, "case (a) lengths");
    row_of(row, y);
    CHECK(!wcscmp(row, y), "case (a): the row holds Y whole");
    CHECK(ctl_site_remove_kind(row, req, 2, user, 4, &idx) == CTL_RM_USER && idx == 3, "case (a): Y removed, not X");
    row_of(row, x63);
    CHECK(ctl_site_remove_kind(row, req, 2, user, 4, &idx) == CTL_RM_USER && idx == 2, "case (a): X is X");
    /* review case (b): the 63rd character is '.' - a 63-character row ended
     * in '.', normalisation dropped it and nothing ever matched */
    wmemset(dot, L'b', 62);
    dot[62] = L'.';
    wcscpy(dot + 63, L"example.com");          /* 74 characters, '.' is the 63rd */
    user[2] = dot;
    row_of(row, dot);
    CHECK(!wcscmp(row, dot) && row[62] == L'.', "case (b): the row holds the whole name");
    CHECK(ctl_site_remove_kind(row, req, 2, user, 3, &idx) == CTL_RM_USER && idx == 2, "case (b): removable");
    /* two names differing only after position 63: each removes itself, and
     * their common 63-character start removes neither */
    wmemset(d1, L'c', 70);
    wcscpy(d1 + 70, L".com");
    wcscpy(d2, d1);
    d2[68] = L'd';
    user[2] = d1;
    user[3] = d2;
    wcsncpy(cut, d1, 63);
    cut[63] = 0;
    row_of(row, d1);
    CHECK(ctl_site_remove_kind(row, req, 2, user, 4, &idx) == CTL_RM_USER && idx == 2, "after 63: first");
    row_of(row, d2);
    CHECK(ctl_site_remove_kind(row, req, 2, user, 4, &idx) == CTL_RM_USER && idx == 3, "after 63: second");
    CHECK(ctl_site_remove_kind(cut, req, 2, user, 4, &idx) == CTL_RM_ABSENT && idx == -1,
          "after 63: the common start is no match");
    /* the longest list entry (CTL_HOST_CAP - 1 characters) fits a row whole */
    wmemset(longest, L'e', CTL_HOST_CAP - 5);
    wcscpy(longest + CTL_HOST_CAP - 5, L".com");
    user[2] = longest;
    row_of(row, longest);
    CHECK(wcslen(row) == CTL_HOST_CAP - 1 && ctl_site_remove_kind(row, req, 2, user, 3, &idx) == CTL_RM_USER &&
          idx == 2, "longest name");

    /* a name in both lists (never after ctl_split_targets): not removed */
    {
        const wchar_t *u3[1] = { L"discord.com" };
        CHECK(ctl_site_remove_kind(L"discord.com", req, 2, u3, 1, &idx) == CTL_RM_BUILTIN, "both: refused");
    }
    CHECK(ctl_host_eq(L"A.b", L"a.B") && !ctl_host_eq(L"a.b", L"a.bc") && !ctl_host_eq(NULL, L"a"),
          "host_eq");
    CHECK(ctl_host_find(user, 2, L"WWW.WATTPAD.COM") == 1 && ctl_host_find(user, 2, L"x") == -1, "host_find");
}

static void test_join(void) {
    static const wchar_t *const l[] = { L"a.com", L"b.com", L"c.com" };
    wchar_t out[64];
    CHECK(ctl_join_hosts(out, 64, l, 3, NULL, NULL) && !wcscmp(out, L"a.com,b.com,c.com"), "all");
    CHECK(ctl_join_hosts(out, 64, l, 3, L"B.COM", NULL) && !wcscmp(out, L"a.com,c.com"), "skip any case");
    CHECK(ctl_join_hosts(out, 64, l, 3, L"a.com", L"d.com") && !wcscmp(out, L"b.com,c.com,d.com"), "skip + add");
    CHECK(ctl_join_hosts(out, 64, l, 1, L"a.com", NULL) && !wcscmp(out, L""), "last one removed: empty");
    CHECK(ctl_join_hosts(out, 64, l, 0, NULL, NULL) && !wcscmp(out, L""), "empty list");
    CHECK(ctl_join_hosts(out, 64, l, 3, L"x.com", NULL) && !wcscmp(out, L"a.com,b.com,c.com"), "skip absent");
    /* "a.com,b.com,c.com" is 17 characters: 18 fit, 17 do not */
    CHECK(ctl_join_hosts(out, 18, l, 3, NULL, NULL) && !wcscmp(out, L"a.com,b.com,c.com"), "exact fit");
    CHECK(!ctl_join_hosts(out, 17, l, 3, NULL, NULL), "one short");
    CHECK(!ctl_join_hosts(out, 0, l, 3, NULL, NULL), "no room");
}

/* ---------- 3.0.0: "the provider changed its method" (plan 2.5 item 4) ---------- */
static void test_method_changed(void) {
    /* the case it exists for: 1 broke, same network, prev 0 failed targets
     * 0 and 2, preset 3 opened all three, both name-based */
    CHECK(ctl_method_changed(1, 1, 0, 3, 0x5u, 0x7u, 1) == 1, "all conditions: reduce");
    /* every condition is needed */
    CHECK(!ctl_method_changed(0, 1, 0, 3, 0x5u, 0x7u, 1), "not a broken method (user rescan, network change)");
    CHECK(!ctl_method_changed(1, 0, 0, 3, 0x5u, 0x7u, 1), "another network");
    CHECK(!ctl_method_changed(1, 1, -1, 3, 0x5u, 0x7u, 1), "nothing ran before");
    CHECK(!ctl_method_changed(1, 1, 0, -1, 0x5u, 0x7u, 1), "no other method opened them");
    CHECK(!ctl_method_changed(1, 1, 0, 0, 0x5u, 0x7u, 1), "the 'other' is the same method");
    CHECK(!ctl_method_changed(1, 1, 0, 3, 0u, 0x7u, 1), "prev did not fail again (or was not tried)");
    /* a plain outage: the failed targets fail with every method */
    CHECK(!ctl_method_changed(1, 1, 0, 3, 0x5u, 0x3u, 1), "the other did not open target 2");
    CHECK(!ctl_method_changed(1, 1, 0, 3, 0x5u, 0x0u, 1), "the other opened nothing");
    /* the diagnosis: only a known name-based block */
    CHECK(!ctl_method_changed(1, 1, 0, 3, 0x5u, 0x7u, 0), "not name-based");
    CHECK(!ctl_method_changed(1, 1, 0, 3, 0x5u, 0x7u, -1), "unknown diagnosis: as before");
    CHECK(!ctl_method_changed(1, 1, 0, 3, 0x5u, 0x7u, 2), "no other value counts");
    /* every combination of the flags: 1 only when all hold */
    for (int b = 0; b <= 1; b++)
    for (int s = 0; s <= 1; s++)
    for (int prev = -1; prev <= 1; prev++)
    for (int other = -1; other <= 1; other++)
    for (unsigned f = 0; f < 8; f++)
    for (unsigned o = 0; o < 8; o++)
    for (int d = -1; d <= 1; d++) {
        int want = b && s && prev >= 0 && other >= 0 && other != prev && f && !(f & ~o) && d == 1;
        CHECK(ctl_method_changed(b, s, prev, other, f, o, d) == want, "combination %d %d %d %d %u %u %d", b, s, prev,
              other, f, o, d);
    }
}

static ctl_diag_t dg(int verdict, int forged, int fail, int timeouts, int gap_ms, int ctl_tls) {
    ctl_diag_t d;
    d.verdict = verdict;
    d.forged = forged;
    d.https_fail = fail;
    d.timeouts = timeouts;
    d.gap_ms = gap_ms;
    d.ctl_tls = ctl_tls;
    return d;
}

static void test_diag_one(void) {
    ctl_diag_t d;
    /* DNS poisoning counts only with a forged answer */
    d = dg(DIAG_DNS_POISON, 1, DIAG_HTTPS_OK, 0, 0, 0);
    CHECK(ctl_diag_one(&d) == 1, "poison with a forged answer");
    d = dg(DIAG_DNS_POISON, 0, DIAG_HTTPS_OK, 0, 0, 1);
    CHECK(ctl_diag_one(&d) == 0, "poison without a forged answer");
    /* a reset counts */
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_RESET, 1, 0, 0);
    CHECK(ctl_diag_one(&d) == 1, "tls block, reset");
    /* a timeout: control completed TLS, two timeouts at least 2 s apart */
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 2, 2000, 1);
    CHECK(ctl_diag_one(&d) == 1, "tls timeout, two attempts 2 s apart, control ok");
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 3, 3500, 1);
    CHECK(ctl_diag_one(&d) == 1, "tls timeout, three attempts");
    /* the boundary: the schedule's 2000 ms less the slack (a start measured
     * a few ms early must not lose the verdict at random) */
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 2, CTL_DIAG_GAP_MS - CTL_DIAG_GAP_SLACK_MS, 1);
    CHECK(ctl_diag_one(&d) == 1, "tls timeout, attempts exactly gap - slack apart");
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 2, 1984, 1);
    CHECK(ctl_diag_one(&d) == 1, "tls timeout, 1984 ms (one tick early)");
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 2, CTL_DIAG_GAP_MS - CTL_DIAG_GAP_SLACK_MS - 1, 1);
    CHECK(ctl_diag_one(&d) == 0, "tls timeout, one ms under gap - slack");
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 2, 0, 1);
    CHECK(ctl_diag_one(&d) == 0, "tls timeout, two attempts at once");
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 2, 2000, 0);
    CHECK(ctl_diag_one(&d) == 0, "tls timeout, control did not complete TLS");
    /* the reviewer's case: a server with handshake timeouts recovers before
     * the next preset - the retry opened, one timeout only: no reduction */
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 1, 2000, 1);
    CHECK(ctl_diag_one(&d) == 0, "one timeout only (server recovered)");
    d = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 0, 0, 1);
    CHECK(ctl_diag_one(&d) == 0, "timeout without counted attempts");
    /* other failure kinds under a TLS verdict never count */
    {
        static const int no[] = { DIAG_HTTPS_OK, DIAG_HTTPS_CERT, DIAG_HTTPS_CONNECT, DIAG_HTTPS_NAME,
                                  DIAG_HTTPS_OTHER };
        for (size_t k = 0; k < sizeof(no) / sizeof(no[0]); k++) {
            d = dg(DIAG_TLS_BLOCK, 1, no[k], 2, 4000, 1);
            CHECK(ctl_diag_one(&d) == 0, "tls block with https_fail %d", no[k]);
        }
    }
    /* other verdicts never count, whatever the other facts say */
    {
        static const int no[] = { DIAG_OK, DIAG_NO_DNS, DIAG_IP_BLOCK, DIAG_CERT };
        for (size_t k = 0; k < sizeof(no) / sizeof(no[0]); k++) {
            d = dg(no[k], 1, DIAG_HTTPS_RESET, 2, 4000, 1);
            CHECK(ctl_diag_one(&d) == 0, "verdict %d", no[k]);
        }
    }
    d = dg(-1, 1, DIAG_HTTPS_RESET, 2, 4000, 1);
    CHECK(ctl_diag_one(&d) == -1, "unknown verdict");
}

static void test_diag_name_based(void) {
    ctl_diag_t v[4];
    v[0] = dg(DIAG_DNS_POISON, 1, DIAG_HTTPS_OK, 0, 0, 0);
    v[1] = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_RESET, 1, 0, 0);
    CHECK(ctl_diag_name_based(v, 2) == 1, "poison + reset: name-based");
    CHECK(ctl_diag_name_based(&v[1], 1) == 1, "reset alone");
    /* one target that does not count decides, even beside an unknown one */
    v[1] = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_TIMEOUT, 1, 0, 1);
    CHECK(ctl_diag_name_based(v, 2) == 0, "one single-timeout target: 0");
    v[0] = dg(-1, 0, 0, 0, 0, 0);
    CHECK(ctl_diag_name_based(v, 2) == 0, "single timeout beside an unknown one: still 0");
    v[1] = dg(DIAG_IP_BLOCK, 0, DIAG_HTTPS_CONNECT, 0, 0, 1);
    CHECK(ctl_diag_name_based(v, 2) == 0, "ip block beside an unknown one: 0");
    /* unknown (not run, cancelled, past the deadline) */
    v[1] = dg(DIAG_TLS_BLOCK, 0, DIAG_HTTPS_RESET, 1, 0, 0);
    CHECK(ctl_diag_name_based(v, 2) == -1, "one unknown: unknown");
    CHECK(ctl_diag_name_based(v, 0) == -1, "nothing diagnosed: unknown");
    CHECK(ctl_diag_name_based(v, -3) == -1, "negative count: unknown");
}

static void test_method_masks(void) {
    int opened[40], counted[40];
    for (int i = 0; i < 40; i++) { opened[i] = i % 3 == 0; counted[i] = i % 2 == 0; }
    /* targets 0..5: opened 0,3; counted 0,2,4 -> failed 2,4 */
    CHECK(ctl_fail_mask(opened, counted, 6) == ((1u << 2) | (1u << 4)), "fail mask");
    CHECK(ctl_open_mask(opened, 6) == ((1u << 0) | (1u << 3)), "open mask");
    CHECK(ctl_fail_mask(opened, counted, 0) == 0 && ctl_open_mask(opened, -1) == 0, "empty");
    /* an unreachable (not counted) target that did not open is not a failure */
    opened[1] = 0; counted[1] = 0;
    CHECK(!(ctl_fail_mask(opened, counted, 2) & 2u), "not counted: not failed");
    /* at most 32 bits, no shift past the width */
    CHECK(ctl_fail_mask(opened, counted, 40) == ctl_fail_mask(opened, counted, 32), "cut at 32");
    CHECK(ctl_open_mask(opened, 40) == ctl_open_mask(opened, 32), "cut at 32");
}

int main(void) {
    test_method_changed();
    test_diag_one();
    test_diag_name_based();
    test_method_masks();
    test_pause_cmd();
    test_pause_due();
    test_pause_wall();
    test_pause_left();
    test_remove();
    test_join();
    test_scan_stop();
    test_home_codes();
    test_health();
    test_watch();
    test_crash();
    test_records();
    test_netchange_during_start();
    test_net_yield();
    test_wd_deadline();
    test_attention();
    test_watch_interval();
    test_yield_reset();
    test_idle_check();
    test_managed_mismatch();
    test_slots();
    test_split();
    test_rows();
    test_mask();
    if (fails) printf("%d failures in %d checks\n", fails, checks);
    else printf("all passed (%d checks)\n", checks);
    return fails != 0;
}
