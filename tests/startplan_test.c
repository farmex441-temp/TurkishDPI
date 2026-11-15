/* MSVC: /Isrc/app tests/startplan_test.c src/app/startplan.c */
/*
 * Tests the controller's start decisions in src/app/startplan.c (pure logic):
 * when a start may take the fast path on a known network, how the one
 * verification round is judged, and when a deferred DNS measurement restarts
 * the engine.
 */
#include <stdio.h>
#include <string.h>
#include "startplan.h"

static int fails;

/* A settled known network: auto mode, preset 3 proven, 4 presets with
 * history, DNS 2 stored, hybrid DNS on, block-page addresses fresh. */
static startplan_in_t known(void) {
    startplan_in_t in;
    memset(&in, 0, sizeof(in));
    in.auto_mode = 1;
    in.best = 3;
    in.learned = 4;
    in.preset_count = 10;
    in.stored_dns = 2;
    in.dns_count = 5;
    in.hybrid = 1;
    in.running_preset = -1;
    in.running_dns = 0;
    return in;
}

static void expect_plan(const char *name, startplan_in_t in, int fast, int preset, int dns, int relearn,
                        const char *why) {
    startplan_t p;
    startplan_decide(&in, &p);
    if (p.fast != fast || p.preset != preset || p.dns != dns || p.relearn != relearn || strcmp(p.why, why)) {
        printf("FAIL %s: fast=%d preset=%d dns=%d relearn=%d why=%s (want %d %d %d %d %s)\n", name, p.fast,
               p.preset, p.dns, p.relearn, p.why, fast, preset, dns, relearn, why);
        fails++;
    }
}

static void expect_verdict(int score, int n, int cok, int cn, verify_t want) {
    verify_t got = startplan_verdict(score, n, cok, cn);
    if (got != want) {
        printf("FAIL verdict score=%d/%d control=%d/%d -> %d (want %d)\n", score, n, cok, cn, got, want);
        fails++;
    }
}

static void expect_restart(int old_dns, int new_dns, int running, int fast, int want) {
    if (startplan_dns_restart(old_dns, new_dns, running, fast) != want) {
        printf("FAIL dns_restart old=%d new=%d running=%d fast=%d (want %d)\n", old_dns, new_dns, running,
               fast, want);
        fails++;
    }
}

int main(void) {
    startplan_in_t in;

    /* --- decide --- */
    expect_plan("known network", known(), 1, 3, 2, 0, "known_network");

    in = known(); in.auto_mode = 0;
    expect_plan("manual mode", in, 0, -1, -1, 0, "manual_mode");
    in = known(); in.selftest = 1;
    expect_plan("selftest", in, 0, -1, -1, 0, "selftest");
    in = known(); in.best = -1;
    expect_plan("nothing proven", in, 0, -1, -1, 0, "no_learned_preset");
    in = known(); in.best = 10;
    expect_plan("best out of range", in, 0, -1, -1, 0, "no_learned_preset");
    in = known(); in.learned = 1;   /* auto_scan would still explore here */
    expect_plan("one preset learned", in, 0, -1, -1, 0, "still_learning");
    in = known(); in.stored_dns = -1;
    expect_plan("no dns choice", in, 0, -1, -1, 0, "no_dns_choice");
    in = known(); in.stored_dns = 5;   /* a value from an edited ini */
    expect_plan("dns out of range", in, 0, -1, -1, 0, "no_dns_choice");
    in = known(); in.stored_dns = 0;   /* 0 is a real choice */
    expect_plan("dns 0", in, 1, 3, 0, 0, "known_network");

    /* block-page addresses due: learned first (the engine is off or failing) */
    in = known(); in.block_stale = 1;
    expect_plan("block ips stale", in, 1, 3, 2, 1, "known_network");
    /* without hybrid DNS the engine does not use them: never relearned */
    in = known(); in.block_stale = 1; in.hybrid = 0;
    expect_plan("stale, hybrid off", in, 1, 3, 2, 0, "known_network");

    /* network change: the engine that just failed is not started again */
    in = known(); in.network_change = 1; in.running_preset = 3; in.running_dns = 2;
    expect_plan("network: same as running", in, 0, -1, -1, 0, "same_as_running");
    in = known(); in.network_change = 1; in.running_preset = 1; in.running_dns = 2;
    expect_plan("network: other preset", in, 1, 3, 2, 0, "known_network");
    in = known(); in.network_change = 1; in.running_preset = 3; in.running_dns = 4;
    expect_plan("network: other dns", in, 1, 3, 2, 0, "known_network");
    in = known(); in.network_change = 1; in.running_preset = 3; in.running_dns = 2; in.block_stale = 1;
    expect_plan("network: same, but new block ips", in, 1, 3, 2, 1, "known_network");
    in = known(); in.network_change = 1; in.running_preset = -1;
    expect_plan("network: nothing ran", in, 1, 3, 2, 0, "known_network");
    /* the same preset at a start (not a network change) is just the plan */
    in = known(); in.running_preset = 3; in.running_dns = 2;
    expect_plan("resume: same as before", in, 1, 3, 2, 0, "known_network");

    /* --- verdict --- */
    expect_verdict(3, 3, 2, 2, VERIFY_OK);
    expect_verdict(3, 3, 0, 2, VERIFY_OK);             /* targets open: controls do not matter */
    expect_verdict(4, 3, 0, 0, VERIFY_OK);
    expect_verdict(2, 3, 2, 2, VERIFY_PRESET_FAILED);   /* partial is not good enough here */
    expect_verdict(0, 3, 1, 2, VERIFY_PRESET_FAILED);
    expect_verdict(0, 3, 0, 2, VERIFY_LINK_SUSPECT);    /* nothing at all: link or engine */
    expect_verdict(2, 3, 0, 2, VERIFY_LINK_SUSPECT);
    expect_verdict(0, 3, 0, 0, VERIFY_PRESET_FAILED);   /* no control fitted: the scan checks */
    expect_verdict(0, 0, 0, 2, VERIFY_LINK_SUSPECT);    /* no targets never counts as success */
    expect_verdict(0, 0, 2, 2, VERIFY_PRESET_FAILED);

    /* --- deferred DNS restart --- */
    expect_restart(2, 2, 3, 3, 0);    /* confirmed: the engine is kept */
    expect_restart(2, 4, 3, 3, 1);    /* clearly faster one: restart the fast preset */
    expect_restart(2, 4, 1, 3, 0);    /* something else runs now (site test, crash) */
    expect_restart(2, 4, -1, 3, 0);   /* paused / stopped */
    expect_restart(2, 4, -1, -1, 0);
    expect_restart(2, -1, 3, 3, 0);

    printf(fails ? "%d failures\n" : "all passed\n", fails);
    return fails != 0;
}
