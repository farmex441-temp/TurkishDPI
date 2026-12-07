/* MSVC: /Isrc/app tests/startplan_test.c src/app/startplan.c */
/*
 * Tests the controller's start decisions in src/app/startplan.c (pure logic)
 * exhaustively: every combination of the inputs over their interesting
 * values (including the boundaries of every range) is checked against an
 * expected table written independently here, as the specification reads:
 *
 *   The full scan is used, for the FIRST reason that applies, in this order:
 *     manual_mode        automatic mode is off
 *     selftest           --selftest
 *     no_learned_preset  no preset with a success (best outside 0..count-1)
 *     still_learning     fewer than 2 presets with history
 *     no_dns_choice      no stored DNS choice (outside 0..dns_count-1)
 *     same_as_running    a network change, and best + stored DNS are exactly
 *                        what runs, and no block-page re-learning is due
 *   otherwise fast with best + stored DNS; "relearn" = hybrid and stale,
 *   reported only when the decision got past the DNS check.
 *
 * Plus the verification verdict and the deferred DNS restart, both over
 * full value ranges.
 */
#include <stdio.h>
#include <string.h>
#include "startplan.h"

static int fails, checks;

#define PRESETS 10
#define DNSES 6

static void check_decide(const startplan_in_t *in) {
    startplan_t got;
    const char *why;
    int fast = 0, relearn = 0;
    int best_ok = in->best >= 0 && in->best <= PRESETS - 1;
    int dns_ok = in->stored_dns >= 0 && in->stored_dns <= DNSES - 1;
    int due = in->hybrid != 0 && in->block_stale != 0;
    int same = in->network_change && in->running_preset == in->best &&
               in->running_dns == in->stored_dns;

    if (!in->auto_mode)        why = "manual_mode";
    else if (in->selftest)     why = "selftest";
    else if (!best_ok)         why = "no_learned_preset";
    else if (in->learned <= 1) why = "still_learning";
    else if (!dns_ok)          why = "no_dns_choice";
    else if (same && !due)     { why = "same_as_running"; relearn = 0; }
    else                       { why = "known_network"; fast = 1; relearn = due; }

    checks++;
    startplan_decide(in, &got);
    if (got.fast != fast || strcmp(got.why, why) != 0 ||
        (fast && (got.preset != in->best || got.dns != in->stored_dns || got.relearn != relearn)) ||
        (!fast && (got.preset != -1 || got.dns != -1)) ||
        (!strcmp(why, "same_as_running") && got.relearn != 0)) {
        if (fails < 20)
            printf("FAIL auto=%d st=%d best=%d learned=%d dns=%d hyb=%d stale=%d net=%d run=%d/%d -> "
                   "fast=%d %d/%d relearn=%d %s (want fast=%d relearn=%d %s)\n",
                   in->auto_mode, in->selftest, in->best, in->learned, in->stored_dns, in->hybrid,
                   in->block_stale, in->network_change, in->running_preset, in->running_dns, got.fast,
                   got.preset, got.dns, got.relearn, got.why, fast, relearn, why);
        fails++;
    }
}

int main(void) {
    static const int bests[] = { -2, -1, 0, 1, PRESETS - 1, PRESETS, PRESETS + 1 };
    static const int learneds[] = { -1, 0, 1, 2, 3, PRESETS };
    static const int dnses[] = { -2, -1, 0, 1, DNSES - 1, DNSES, DNSES + 1 };
    static const int runs[] = { -1, 0, 1, PRESETS - 1 };
    static const int run_dnses[] = { 0, 1, DNSES - 1 };
    startplan_in_t in;

    /* --- decide: every combination --- */
    memset(&in, 0, sizeof(in));
    in.preset_count = PRESETS;
    in.dns_count = DNSES;
    for (in.auto_mode = 0; in.auto_mode <= 1; in.auto_mode++)
    for (in.selftest = 0; in.selftest <= 1; in.selftest++)
    for (size_t b = 0; b < sizeof(bests) / sizeof(bests[0]); b++)
    for (size_t l = 0; l < sizeof(learneds) / sizeof(learneds[0]); l++)
    for (size_t d = 0; d < sizeof(dnses) / sizeof(dnses[0]); d++)
    for (in.hybrid = 0; in.hybrid <= 1; in.hybrid++)
    for (in.block_stale = 0; in.block_stale <= 1; in.block_stale++)
    for (in.network_change = 0; in.network_change <= 1; in.network_change++)
    for (size_t r = 0; r < sizeof(runs) / sizeof(runs[0]); r++)
    for (size_t rd = 0; rd < sizeof(run_dnses) / sizeof(run_dnses[0]); rd++) {
        in.best = bests[b];
        in.learned = learneds[l];
        in.stored_dns = dnses[d];
        in.running_preset = runs[r];
        in.running_dns = run_dnses[rd];
        check_decide(&in);
    }

    /* a few named cases, readable when something breaks */
    memset(&in, 0, sizeof(in));
    in.auto_mode = 1; in.best = 3; in.learned = 2; in.preset_count = PRESETS;
    in.stored_dns = 2; in.dns_count = DNSES; in.hybrid = 1; in.running_preset = -1;
    {
        startplan_t p;
        startplan_decide(&in, &p);
        if (!p.fast || p.preset != 3 || p.dns != 2 || p.relearn) { printf("FAIL learned == 2 is enough\n"); fails++; }
        in.learned = 1;
        startplan_decide(&in, &p);
        if (p.fast || strcmp(p.why, "still_learning")) { printf("FAIL learned == 1 explores\n"); fails++; }
        checks += 2;
    }

    /* --- verdict: every combination over small ranges --- */
    for (int n = -1; n <= 4; n++)
    for (int s = -1; s <= 5; s++)
    for (int cn = 0; cn <= 3; cn++)
    for (int co = 0; co <= cn; co++) {
        verify_t want = (n > 0 && s >= n) ? VERIFY_OK
                      : (cn > 0 && co == 0) ? VERIFY_LINK_SUSPECT : VERIFY_PRESET_FAILED;
        verify_t got = startplan_verdict(s, n, co, cn);
        checks++;
        if (got != want) {
            printf("FAIL verdict score=%d/%d control=%d/%d -> %d (want %d)\n", s, n, co, cn, got, want);
            fails++;
        }
    }

    /* --- deferred DNS restart: every combination --- */
    for (int o = -1; o < DNSES; o++)
    for (int nw = -1; nw < DNSES; nw++)
    for (int run = -1; run < 3; run++)
    for (int fp = -1; fp < 3; fp++) {
        int want = run >= 0 && fp == run && nw >= 0 && nw != o;
        checks++;
        if (startplan_dns_restart(o, nw, run, fp) != want) {
            printf("FAIL dns_restart old=%d new=%d running=%d fast=%d (want %d)\n", o, nw, run, fp, want);
            fails++;
        }
    }

    /* --- control result reuse: every combination over boundary values --- */
    {
        static const unsigned long ticks[] = { 0ul, 1ul, 9999ul, 10000ul, 10001ul, 0x7FFFFFFFul,
                                               0x80000000ul, 0xFFFFD8F0ul, 0xFFFFFFFFul };
        static const unsigned long engines[] = { 0ul, 1ul, 4242ul };
        for (int valid = 0; valid <= 1; valid++)
        for (size_t a = 0; a < sizeof(ticks) / sizeof(ticks[0]); a++)
        for (size_t b = 0; b < sizeof(ticks) / sizeof(ticks[0]); b++)
        for (size_t e1 = 0; e1 < 3; e1++)
        for (size_t e2 = 0; e2 < 3; e2++) {
            unsigned long then = ticks[a], now = ticks[b];
            unsigned long age = (unsigned long)(unsigned)(now - then);   /* 32-bit wrap */
            int want = valid && engines[e1] == engines[e2] && age < 10000ul;
            checks++;
            if (startplan_ctl_reuse(valid, then, now, engines[e1], engines[e2], 10000ul) != want) {
                printf("FAIL ctl_reuse valid=%d then=%lu now=%lu eng=%lu/%lu (want %d)\n", valid, then, now,
                       engines[e1], engines[e2], want);
                fails++;
            }
        }
        /* across the wrap: then just before, now just after 0 */
        checks += 2;
        if (!startplan_ctl_reuse(1, 0xFFFFF000ul, 0x00000100ul, 7, 7, 10000ul)) { printf("FAIL wrap fresh\n"); fails++; }
        if (startplan_ctl_reuse(1, 0x00000100ul, 0xFFFFF000ul, 7, 7, 10000ul)) { printf("FAIL backwards\n"); fails++; }
    }

    /* --- tickets: +1, never 0 --- */
    checks += 4;
    if (startplan_next_ticket(1u) != 2u) { printf("FAIL ticket 1\n"); fails++; }
    if (startplan_next_ticket(0xFFFFFFFEu) != 0xFFFFFFFFu) { printf("FAIL ticket max-1\n"); fails++; }
    if (startplan_next_ticket(0xFFFFFFFFu) != 1u) { printf("FAIL ticket wrap\n"); fails++; }
    if (startplan_next_ticket(0u) != 1u) { printf("FAIL ticket 0\n"); fails++; }

    /* --- finishing an interrupted start: every kind x mode x preset --- */
    for (int kind = -1; kind <= 5; kind++)
        for (int am = 0; am <= 1; am++)
            for (int p = -2; p <= PRESETS + 1; p++) {
                finish_t want = FINISH_SCAN, got = startplan_finish(kind, am, p, PRESETS);
                if (kind == STARTPLAN_ABORT_FAST && am) want = FINISH_FAST;
                else if (kind == STARTPLAN_ABORT_RESTART && p >= 0 && p < PRESETS) want = FINISH_RESTART;
                checks++;
                if (got != want) { printf("FAIL finish kind %d auto %d preset %d: %d want %d\n", kind, am, p, got, want); fails++; }
            }
    /* --- the redone restart: kept or full scan --- */
    for (int am = 0; am <= 1; am++)
        for (int nt = 0; nt <= 4; nt++)
            for (int s = -3; s <= 5; s++) {
                int want = s >= 0 && (!am || (nt > 0 && s >= nt));
                checks++;
                if (startplan_restart_kept(s, nt, am) != want) {
                    printf("FAIL restart_kept score %d of %d auto %d\n", s, nt, am);
                    fails++;
                }
            }

    /* --- one rule for announcing a checked preset (bug hunt F3) --- */
#define SETTLE(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL settle: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
    /* scenario: the payment toggle restarts the running preset while the line
     * is down - 0 of 3 opened. Before: "Kısmen aktif" + a balloon while
     * offline, g_last_score 0 and no watchdog failure for ~30 min. */
    SETTLE(startplan_settle(0, 3, 0, 0, -1) == SETTLE_CHECK_LINK, "F3: payment restart at 0/3: the link is asked first");
    SETTLE(startplan_settle(0, 3, 0, 0, 0) == SETTLE_OFFLINE, "F3: payment restart at 0/3, link down: offline");
    SETTLE(startplan_settle(0, 3, 0, 0, 1) == SETTLE_FALLBACK, "F3: payment restart at 0/3, link up: full scan");
    /* scenario: a site test found nothing and the restored preset (active
     * before) now opens 1 of 3 in automatic mode: the full scan, as
     * restart_checked does */
    SETTLE(startplan_settle(1, 3, 0, 0, -1) == SETTLE_FALLBACK, "F3: site test restore, was active, now partial: scan");
    SETTLE(startplan_settle(3, 3, 0, 0, -1) == SETTLE_ANNOUNCE, "F3: site test restore, full: announced");
    /* K4-B scenario: partial mode at 2/3 on this network; a site check finds
     * nothing (or the payment toggle restarts the preset) and the preset
     * opens 2/3 again: kept, no full scan - partial mode only rescans if it
     * gets worse */
    SETTLE(startplan_settle(2, 3, 0, 2, -1) == SETTLE_ANNOUNCE, "B: partial 2/3 restored at 2/3: kept");
    SETTLE(startplan_settle(3, 3, 0, 2, -1) == SETTLE_ANNOUNCE, "B: partial 2/3 restored at 3/3: announced");
    SETTLE(startplan_settle(2, 4, 0, 1, -1) == SETTLE_ANNOUNCE, "B: partial 1/4 restored better at 2/4: kept");
    SETTLE(startplan_settle(1, 3, 0, 2, -1) == SETTLE_FALLBACK, "B: partial 2/3 restored worse at 1/3: full scan");
    /* ... and a zero is still never announced, also after partial mode */
    SETTLE(startplan_settle(0, 3, 0, 2, -1) == SETTLE_CHECK_LINK, "B: partial before, 0 now: the link is asked");
    SETTLE(startplan_settle(0, 3, 0, 2, 1) == SETTLE_FALLBACK, "B: partial before, 0 now, link up: full scan");
    SETTLE(startplan_settle(0, 3, 1, 1, 1) == SETTLE_FALLBACK, "B: zero with everything kept: still fallback");
    for (int pb = 1; pb <= 3; pb++)   /* partial before, zero now: the link is asked whatever it was */
        SETTLE(startplan_settle(0, 3, 0, pb, -1) == SETTLE_CHECK_LINK &&
               startplan_settle(0, 3, 1, pb, -1) == SETTLE_CHECK_LINK, "B: partial %d before, 0 now: link asked", pb);
    /* scenario: the scan's best partial preset opens nothing at its own
     * check: never announced as partial; link down -> offline, link up ->
     * the no-winner path (stand-by check, fallback) */
    SETTLE(startplan_settle(0, 3, 1, 0, -1) == SETTLE_CHECK_LINK, "F3: best partial at 0: link asked");
    SETTLE(startplan_settle(0, 3, 1, 0, 1) == SETTLE_FALLBACK, "F3: best partial at 0, link up: no-winner path");
    SETTLE(startplan_settle(0, 3, 1, 0, 0) == SETTLE_OFFLINE, "F3: best partial at 0, link down: offline");
    SETTLE(startplan_settle(2, 3, 1, 0, -1) == SETTLE_ANNOUNCE, "F3: best partial at 2/3: announced as partial");
    /* manual mode keeps the user's partial preset (keep_partial = !auto) */
    SETTLE(startplan_settle(1, 3, 1, 0, -1) == SETTLE_ANNOUNCE, "manual: partial kept");
    /* every combination: zero is never announced; the link is asked only at
     * zero; a partial score not below partial_before is kept; for score > 0,
     * no partial before and keep_partial = !auto it is restart_kept */
    for (int kp = 0; kp <= 1; kp++)
        for (int pb = 0; pb <= 4; pb++)
            for (int nt = 0; nt <= 4; nt++)
                for (int s = -3; s <= 5; s++)
                    for (int l = -1; l <= 1; l++) {
                        settle_t g = startplan_settle(s, nt, kp, pb, l), want;
                        if (s < 0) want = SETTLE_FALLBACK;
                        else if (s == 0) want = l < 0 ? SETTLE_CHECK_LINK : l == 0 ? SETTLE_OFFLINE : SETTLE_FALLBACK;
                        else want = (nt > 0 && s >= nt) || kp || (pb > 0 && s >= pb) ? SETTLE_ANNOUNCE : SETTLE_FALLBACK;
                        SETTLE(g == want, "score %d of %d keep %d before %d link %d: %d want %d", s, nt, kp, pb, l, g,
                               want);
                        if (s > 0 && pb == 0)
                            SETTLE((g == SETTLE_ANNOUNCE) == startplan_restart_kept(s, nt, !kp),
                                   "agrees with restart_kept: score %d of %d auto %d", s, nt, !kp);
                        if (s == 0) SETTLE(g != SETTLE_ANNOUNCE, "zero never announced");
                    }
#undef SETTLE

    /* --- the command line: every form a caller of ours passes starts, the
     * rest is refused (a mistyped developer command must never become a real
     * start) --- */
    {
        static const struct { const char *who; const char *args[12]; startargs_t want; } cases[] = {
            /* valid forms, by who passes them */
            { "user: no arguments",                 { NULL }, STARTARGS_APP },
            { "logon task 1.0.0-3.x",              { "--tray", NULL }, STARTARGS_APP },
            { "engine child",                       { "--engine", "--stop-on-stdin-eof", "-5", "--resolver", "1.1.1.1", NULL }, STARTARGS_ENGINE },
            { "engine help",                        { "--engine", "--help", NULL }, STARTARGS_ENGINE },
            { "help",                               { "--help", NULL }, STARTARGS_HELP },
            { "help -h",                            { "-h", "x", NULL }, STARTARGS_HELP },
            { "help /?",                            { "/?", NULL }, STARTARGS_HELP },
            { "preview",                            { "--ui-preview", "active", "--lazy", "--shot", "a.bmp", NULL }, STARTARGS_PREVIEW },
            { "selftest",                           { "--selftest", NULL }, STARTARGS_SELFTEST },
            { "update 2.0.1/2.0.2: shown",          { NULL }, STARTARGS_APP },
            { "update 2.0.1/2.0.2: hidden",         { "--tray", NULL }, STARTARGS_APP },
            { "update 2.1.0: shown",                { "--updated-from", "2.1.0", "--ready-event", "0x1A4", "--instance-mutex", "0x2C8", NULL }, STARTARGS_APP },
            { "update 2.1.0: tray",                 { "--tray", "--updated-from", "2.1.0", "--ready-event", "0x1A4", "--instance-mutex", "0x2C8", NULL }, STARTARGS_APP },
            { "update 2.1.0: tray paused",          { "--tray", "--start-paused", "--updated-from", "2.1.0", "--ready-event", "0x1A4", "--instance-mutex", "0x2C8", NULL }, STARTARGS_APP },
            { "update 2.1.0: paused",               { "--start-paused", "--updated-from", "2.1.0", "--ready-event", "0x1A4", NULL }, STARTARGS_APP },
            { "update 3.0: timed pause",            { "--tray", "--start-paused", "--start-paused-for", "1440", "--updated-from", "3.0.0", "--ready-event", "0xFFFFFFFC", "--instance-mutex", "0x4", NULL }, STARTARGS_APP },
            { "update 3.0: timed pause, shown",     { "--start-paused", "--start-paused-for", "1", "--updated-from", "3.0.0", "--ready-event", "0xabc", NULL }, STARTARGS_APP },
            { "recovery start (broken)",            { "--tray", "--updated-from", "2.1.0", "--ready-event", "0x1A4", "--instance-mutex", "0x2C8", NULL }, STARTARGS_APP },
            { "pause-for without N",                { "--start-paused-for", NULL }, STARTARGS_APP },
            { "pause-for before an option",         { "--start-paused-for", "--tray", NULL }, STARTARGS_APP },
            /* words are ignored, as handover_parse always did (every case
             * here is run again below behind an unquoted logon-task path) */
            { "stray word",                         { "C:\\file.txt", NULL }, STARTARGS_APP },
            { "empty word",                         { "", NULL }, STARTARGS_APP },
            { "unquoted task path, split",          { "Files\\TurkishDPI\\TurkishDPI.exe", "--tray", NULL }, STARTARGS_APP },
            { "words between options",              { "--tray", "x", "--start-paused", NULL }, STARTARGS_APP },
            { "help after a word",                  { "x", "/?", NULL }, STARTARGS_HELP },
            { "selftest after a word",              { "x", "--selftest", "y", NULL }, STARTARGS_SELFTEST },
            /* refused */
            { "incident with a word",               { "--lazy", "x", "--ui-preview", "active", NULL }, STARTARGS_REFUSE },
            { "preview after a word",               { "x", "--ui-preview", "active", NULL }, STARTARGS_REFUSE },
            { "engine after a word",                { "x", "--engine", "--help", NULL }, STARTARGS_REFUSE },
            { "selftest with a later option",       { "--selftest", "x", "--tray", NULL }, STARTARGS_REFUSE },
            { "slash option",                       { "/tray", NULL }, STARTARGS_REFUSE },
            { "bare dash",                          { "-", NULL }, STARTARGS_REFUSE },
            { "help after an option",               { "--tray", "/?", NULL }, STARTARGS_REFUSE },
            { "preview flag first (the incident)",  { "--lazy", "--ui-preview", "active", NULL }, STARTARGS_REFUSE },
            { "preview not first",                  { "--tray", "--ui-preview", "active", NULL }, STARTARGS_REFUSE },
            { "preview flag alone",                 { "--shot", "x.bmp", NULL }, STARTARGS_REFUSE },
            { "selftest not first",                 { "--tray", "--selftest", NULL }, STARTARGS_REFUSE },
            { "selftest with more",                 { "--selftest", "--tray", NULL }, STARTARGS_REFUSE },
            { "engine not first",                   { "--tray", "--engine", NULL }, STARTARGS_REFUSE },
            { "help not first",                     { "--tray", "--help", NULL }, STARTARGS_REFUSE },
            { "unknown option",                     { "--trayy", NULL }, STARTARGS_REFUSE },
            { "case differs",                       { "--TRAY", NULL }, STARTARGS_REFUSE },
            { "updated-from missing",               { "--updated-from", NULL }, STARTARGS_REFUSE },
            { "updated-from letters",               { "--updated-from", "2.1.0-rc1", NULL }, STARTARGS_REFUSE },
            { "updated-from empty",                 { "--updated-from", "", NULL }, STARTARGS_REFUSE },
            { "updated-from 16 chars",              { "--updated-from", "1234567890123456", NULL }, STARTARGS_REFUSE },
            { "ready-event missing",                { "--ready-event", NULL }, STARTARGS_REFUSE },
            { "ready-event decimal",                { "--ready-event", "420", NULL }, STARTARGS_REFUSE },
            { "ready-event zero",                   { "--ready-event", "0x0", NULL }, STARTARGS_REFUSE },
            { "ready-event odd",                    { "--ready-event", "0x1A5", NULL }, STARTARGS_REFUSE },
            { "ready-event 9 digits",               { "--ready-event", "0x100000000", NULL }, STARTARGS_REFUSE },
            { "ready-event bare 0x",                { "--ready-event", "0x", NULL }, STARTARGS_REFUSE },
            { "mutex not hex",                      { "--instance-mutex", "0x1G4", NULL }, STARTARGS_REFUSE },
            { "pause-for 0",                        { "--start-paused-for", "0", NULL }, STARTARGS_REFUSE },
            { "pause-for 1441",                     { "--start-paused-for", "1441", NULL }, STARTARGS_REFUSE },
            { "pause-for 5 digits",                 { "--start-paused-for", "00001", NULL }, STARTARGS_REFUSE },
            { "pause-for word",                     { "--start-paused-for", "x", NULL }, STARTARGS_REFUSE },
            { "valid then unknown",                 { "--tray", "--updated-from", "2.1.0", "--lazy", NULL }, STARTARGS_REFUSE },
        };
        for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++)
            for (int split = 0; split <= 1; split++) {
                /* split: the logon task's unquoted <Command> "C:\Program
                 * Files\TurkishDPI\TurkishDPI.exe" arriving as two words -
                 * every form behaves the same, except that --engine and
                 * --ui-preview count only as argv[1] proper */
                char *argv[16];
                int argc = 1, n = 0;
                startargs_t want = cases[c].want;
                argv[0] = (char *)"C:\\Program";
                if (split) argv[argc++] = (char *)"Files\\TurkishDPI\\TurkishDPI.exe";
                while (cases[c].args[n]) argv[argc++] = (char *)cases[c].args[n++];
                argv[argc] = NULL;
                if (split && (want == STARTARGS_ENGINE || want == STARTARGS_PREVIEW)) want = STARTARGS_REFUSE;
                checks++;
                if (startplan_args(argc, argv) != want) {
                    printf("FAIL args \"%s\"%s: %d want %d\n", cases[c].who, split ? " (split path)" : "",
                           (int)startplan_args(argc, argv), (int)want);
                    fails++;
                }
            }
        /* boundaries of N: 1..1440 */
        for (int n = -1; n <= 1500; n++) {
            char buf[16], *argv[4] = { (char *)"x", (char *)"--start-paused-for", buf, NULL };
            snprintf(buf, sizeof(buf), "%d", n);
            checks++;
            if (startplan_args(3, argv) != (n >= 1 && n <= 1440 ? STARTARGS_APP : STARTARGS_REFUSE)) {
                printf("FAIL args pause-for %d\n", n);
                fails++;
            }
        }
        checks++;
        if (startplan_args(1, NULL) != STARTARGS_APP) { printf("FAIL args argc 1\n"); fails++; }
    }

    if (fails) printf("%d failures in %d checks\n", fails, checks);
    else printf("all passed (%d checks)\n", checks);
    return fails != 0;
}
