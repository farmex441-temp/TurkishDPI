/*
 * TurkishDPI - start decisions of the controller (see startplan.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "startplan.h"

/*
 * Fast start: only on a network where learning has already settled (a preset
 * with a success, and more than one preset with history - the same rule that
 * lets auto_scan stop exploring at once), with this network's own DNS choice
 * stored. Everything else gets the full scan, as before.
 */
void startplan_decide(const startplan_in_t *in, startplan_t *out) {
    out->fast = 0;
    out->preset = -1;
    out->dns = -1;
    out->relearn = 0;
    if (!in->auto_mode)                                  { out->why = "manual_mode"; return; }
    if (in->selftest)                                    { out->why = "selftest"; return; }
    if (in->best < 0 || in->best >= in->preset_count)    { out->why = "no_learned_preset"; return; }
    if (in->learned < 2)                                 { out->why = "still_learning"; return; }
    if (in->stored_dns < 0 || in->stored_dns >= in->dns_count) { out->why = "no_dns_choice"; return; }
    out->relearn = in->hybrid && in->block_stale;
    /* A network change calls this only after the running engine failed its
     * check on the new network: starting the very same thing again would just
     * repeat that failure. */
    if (in->network_change && in->running_preset == in->best && in->running_dns == in->stored_dns &&
        !out->relearn) {
        out->why = "same_as_running";
        return;
    }
    out->fast = 1;
    out->preset = in->best;
    out->dns = in->stored_dns;
    out->why = "known_network";
}

verify_t startplan_verdict(int score, int ntargets, int ctl_ok, int ctl_probed) {
    if (ntargets > 0 && score >= ntargets) return VERIFY_OK;
    /* never blame the preset for a dead link (and never call a link dead
     * while our own engine could be what broke it: the scan checks again
     * without the engine) */
    if (ctl_probed > 0 && ctl_ok == 0) return VERIFY_LINK_SUSPECT;
    return VERIFY_PRESET_FAILED;
}

int startplan_dns_restart(int old_dns, int new_dns, int running_preset, int fast_preset) {
    return running_preset >= 0 && running_preset == fast_preset && new_dns >= 0 && new_dns != old_dns;
}

int startplan_ctl_reuse(int valid, unsigned long then_tick, unsigned long now_tick,
                        unsigned long then_engine, unsigned long now_engine, unsigned long fresh_ms) {
    unsigned long age = (now_tick - then_tick) & 0xFFFFFFFFul;   /* 32-bit tick counts */
    if (!valid || then_engine != now_engine) return 0;
    /* an age in the upper half is a "now" before "then", not a long wait */
    if (age >= 0x80000000ul) return 0;
    return age < fresh_ms;
}

unsigned startplan_next_ticket(unsigned t) {
    t++;
    return t ? t : 1u;
}

finish_t startplan_finish(int kind, int auto_mode, int restart_preset, int preset_count) {
    if (kind == STARTPLAN_ABORT_FAST && auto_mode) return FINISH_FAST;
    if (kind == STARTPLAN_ABORT_RESTART && restart_preset >= 0 && restart_preset < preset_count)
        return FINISH_RESTART;
    return FINISH_SCAN;
}

int startplan_restart_kept(int score, int ntargets, int auto_mode) {
    if (score < 0) return 0;
    if (!auto_mode) return 1;
    return ntargets > 0 && score >= ntargets;
}

settle_t startplan_settle(int score, int ntargets, int keep_partial, int partial_before, int link) {
    if (score < 0) return SETTLE_FALLBACK;
    if (score == 0) {                       /* nothing opened: the preset, or the link? */
        if (link < 0) return SETTLE_CHECK_LINK;
        return link == 0 ? SETTLE_OFFLINE : SETTLE_FALLBACK;
    }
    if (ntargets > 0 && score >= ntargets) return SETTLE_ANNOUNCE;
    /* partial mode only rescans if it gets worse */
    if (partial_before > 0 && score >= partial_before) return SETTLE_ANNOUNCE;
    return keep_partial ? SETTLE_ANNOUNCE : SETTLE_FALLBACK;
}

/* The value checks mirror handover_parse (handover.c): what it would drop as
 * malformed is refused here. */
static int sa_eq(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

static int sa_version(const char *s) {          /* X.Y.Z: digits and dots, 1..15 */
    int n = 0;
    for (; s[n]; n++)
        if (n >= 15 || !((s[n] >= '0' && s[n] <= '9') || s[n] == '.')) return 0;
    return n > 0;
}

static int sa_handle(const char *s) {           /* 0x + 1..8 hex, non-zero, multiple of 4 */
    unsigned long v = 0;
    int n = 0;
    if (s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) return 0;
    for (s += 2; *s; s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10
              : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : -1;
        if (d < 0 || ++n > 8) return 0;
        v = v << 4 | (unsigned long)d;
    }
    return n && v && !(v & 3);
}

static int sa_minutes(const char *s) {          /* 1..STARTPLAN_PAUSE_MAX_MIN, 1-4 digits */
    int v = 0, n = 0;
    for (; s[n]; n++) {
        if (s[n] < '0' || s[n] > '9' || n >= 4) return 0;
        v = v * 10 + (s[n] - '0');
    }
    return n && v >= 1 && v <= STARTPLAN_PAUSE_MAX_MIN;
}

/* an option: starts with '-' or '/'; anything else is a word */
static int sa_opt(const char *s) {
    return s[0] == '-' || s[0] == '/';
}

startargs_t startplan_args(int argc, char **argv) {
    const char *a1;
    if (argc < 2 || !argv) return STARTARGS_APP;
    int first = 0;                 /* the first option (0: none) */
    a1 = argv[1];
    if (!a1) return STARTARGS_REFUSE;
    /* these two hand the rest to their own parser: argv[1] proper only */
    if (sa_eq(a1, "--engine")) return STARTARGS_ENGINE;
    if (sa_eq(a1, "--ui-preview")) return STARTARGS_PREVIEW;
    for (int i = 1; i < argc && !first; i++) {
        if (!argv[i]) return STARTARGS_REFUSE;
        if (sa_opt(argv[i])) first = i;
    }
    if (!first) return STARTARGS_APP;       /* words only: ignored, as ever */
    a1 = argv[first];
    if (sa_eq(a1, "--help") || sa_eq(a1, "-h") || sa_eq(a1, "/?")) return STARTARGS_HELP;
    if (sa_eq(a1, "--selftest")) {          /* no other option with it */
        for (int i = first + 1; i < argc; i++)
            if (!argv[i] || sa_opt(argv[i])) return STARTARGS_REFUSE;
        return STARTARGS_SELFTEST;
    }
    for (int i = first; i < argc; i++) {
        const char *s = argv[i];
        if (!s) return STARTARGS_REFUSE;
        if (!sa_opt(s)) continue;           /* a word (e.g. an unquoted path's piece): ignored */
        if (sa_eq(s, "--tray") || sa_eq(s, "--start-paused")) continue;
        if (sa_eq(s, "--start-paused-for")) {
            /* N is optional (a plain pause without it); a following word
             * that is not an option must be a valid N */
            if (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-' && !sa_minutes(argv[++i]))
                return STARTARGS_REFUSE;
            continue;
        }
        if (i + 1 >= argc || !argv[i + 1]) return STARTARGS_REFUSE;
        if (sa_eq(s, "--updated-from")) {
            if (!sa_version(argv[++i])) return STARTARGS_REFUSE;
        } else if (sa_eq(s, "--ready-event") || sa_eq(s, "--instance-mutex")) {
            if (!sa_handle(argv[++i])) return STARTARGS_REFUSE;
        } else {
            return STARTARGS_REFUSE;
        }
    }
    return STARTARGS_APP;
}
