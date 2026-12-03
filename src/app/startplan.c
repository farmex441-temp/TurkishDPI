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
