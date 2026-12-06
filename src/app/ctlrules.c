/*
 * TurkishDPI - controller rules (see ctlrules.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "ctlrules.h"
#include <string.h>

ctl_health_t ctl_health(int partial, int last_score, int score, int nreq, int streak, int rescans,
                        unsigned long since_s, int *streak_out) {
    int n = nreq < 1 ? 1 : nreq;
    int shift = rescans < 0 ? 0 : rescans > 4 ? 4 : rescans;
    *streak_out = 0;
    if (!partial) return score >= n ? CTL_HEALTH_OK : CTL_HEALTH_FAIL;
    if (score >= n) return CTL_HEALTH_FULL;           /* every built-in target again */
    if (score < last_score) return CTL_HEALTH_FAIL;   /* worse than when it was decided */
    if (since_s >= CTL_PARTIAL_MAX_S) return CTL_HEALTH_STALE;
    if (score > last_score) return CTL_HEALTH_OK;     /* better, not full: wait and see */
    if (streak < 0) streak = 0;
    if (streak + 1 >= (CTL_PARTIAL_STREAK << shift)) return CTL_HEALTH_STALE;
    *streak_out = streak + 1;
    return CTL_HEALTH_OK;
}

ctl_watch_act_t ctl_watch_step(ctl_watch_t *w, int score, int nreq, unsigned long since_s, int phase) {
    int n = nreq < 1 ? 1 : nreq, first = phase == CTL_PHASE_FIRST, st, held, graced;
    if (w->partial) {
        held = w->hold > 0;
        if (first && held) w->hold--;   /* this check is one of the held ones */
        if (score >= n) {
            if (since_s >= CTL_PARTIAL_MAX_S) return CTL_W_STALE;
            if (held || phase == CTL_PHASE_FAIL_RECHECK) {
                w->streak = 0;
                return CTL_W_OK;
            }
            if (first) return CTL_W_RECHECK;
            w->partial = 0;
            w->grace = CTL_RECOVER_GRACE;
            w->grace_score = w->last_score;
            w->streak = 0;
            w->hold = 0;
            w->rescans = 0;
            return CTL_W_RECOVER;
        }
        switch (ctl_health(1, w->last_score, score, nreq, w->streak, w->rescans, since_s, &st)) {
        case CTL_HEALTH_FAIL:  return CTL_W_FAIL;
        case CTL_HEALTH_STALE: w->streak = 0; return CTL_W_STALE;
        default:               w->streak = st; return CTL_W_OK;
        }
    }
    graced = w->grace > 0;
    if (first && graced) w->grace--;   /* this check is one of the graced ones */
    if (score >= n) return CTL_W_OK;
    if (graced && score >= w->grace_score) {
        w->partial = 1;
        w->last_score = w->grace_score;
        w->streak = 0;
        w->grace = 0;
        w->hold = CTL_RECOVER_HOLD;
        return CTL_W_REPARTIAL;
    }
    return CTL_W_FAIL;
}

void ctl_watch_reset(ctl_watch_t *w) {
    memset(w, 0, sizeof(*w));
}

int ctl_watch_net(ctl_watch_t *w, const wchar_t *net) {
    int same = !w->net[0] || wcscmp(w->net, net) == 0;
    if (!same) ctl_watch_reset(w);
    wcsncpy(w->net, net, CTL_NET_LEN - 1);
    w->net[CTL_NET_LEN - 1] = 0;
    return same;
}

ctl_watch_act_t ctl_watch_running(ctl_watch_t *w, ctl_watch_act_t a, int running) {
    if (running || (a != CTL_W_REPARTIAL && a != CTL_W_RECOVER)) return a;
    /* nothing runs (standby, error): no partial mode to leave or re-enter;
     * the state is left over from before - a short round is a failure */
    ctl_watch_reset(w);
    return a == CTL_W_REPARTIAL ? CTL_W_FAIL : CTL_W_OK;
}

int ctl_record_confirmed_fail(int link_ok, int net_pending) {
    return link_ok > 0 && !net_pending;
}

ctl_trial_t ctl_zero_trial(int ctl_on, int ctl_off) {
    if (ctl_on > 0) return CTL_TRIAL_RECORD;          /* the link works with the engine */
    if (ctl_off < 0) return CTL_TRIAL_CHECK_OFF;      /* engine or link: ask without it */
    return ctl_off > 0 ? CTL_TRIAL_RECORD : CTL_TRIAL_LINK_DOWN;
}

int ctl_trial_record(int ok, int preset, int wd_failed) {
    return ok || preset < 0 || preset != wd_failed;
}

int ctl_scan_stop_known(int known_before, int learned_before, int extra, long score_q, long one) {
    if (!known_before || learned_before <= 1 || extra != 0) return 0;
    return score_q * 2 >= one;   /* a weak method keeps exploring */
}

ctl_crash_t ctl_crash_action(int auto_mode, int fails, int running, int preset, int preset_count, int *p_out) {
    int user = preset >= 0 && preset < preset_count ? preset : 0;
    *p_out = -1;
    if (fails > 3) return auto_mode ? CTL_CRASH_SCAN : CTL_CRASH_GIVE_UP;
    if (!auto_mode) {           /* always the user's preset (the crashed one may
                                 * have been a candidate of a scan or site test) */
        *p_out = user;
        return CTL_CRASH_MANUAL;
    }
    *p_out = running >= 0 && running < preset_count ? running : user;
    return CTL_CRASH_RESTART;
}

void ctl_fast_slots(int nreq, int nuser, int nctl, int max, int *req, int *user, int *ctl) {
    int c, r, u, left;
    if (nreq < 0) nreq = 0;
    if (nuser < 0) nuser = 0;
    if (nctl < 0) nctl = 0;
    if (max < 0) max = 0;
    c = nctl < 2 ? nctl : 2;
    if (c > max) c = max;
    r = nreq < max - c ? nreq : max - c;
    left = max - c - r;
    u = nuser < left ? nuser : left;
    left -= u;
    c += nctl - c < left ? nctl - c : left;
    *req = r;
    *user = u;
    *ctl = c;
}

static int in_list(const wchar_t *const *list, int n, const wchar_t *x) {
    for (int i = 0; i < n; i++)
        if (!wcscmp(list[i], x)) return 1;
    return 0;
}

void ctl_split_targets(const wchar_t *const *t, int nt, const wchar_t *const *s, int ns, int has_sites,
                       const wchar_t *const *b, int nb, int max_req, int max_total,
                       const wchar_t **req, const wchar_t **user, ctl_split_t *out) {
    int nr = 0, nu = 0;
    out->dropped_req = out->dropped_user = out->fallback = 0;
    if (!has_sites) ns = 0;
    /* required: the built-in defaults Targets= names, in its order */
    for (int i = 0; i < nt; i++) {
        if (!in_list(b, nb, t[i]) || in_list(req, nr, t[i])) continue;
        if (nr < max_req) req[nr++] = t[i];
        else out->dropped_req++;
    }
    if (nr == 0) {              /* the required set is never empty */
        out->fallback = 1;
        for (int i = 0; i < nb && nr < max_req; i++)
            if (!in_list(req, nr, b[i])) req[nr++] = b[i];
    }
    /* user sites: Sites=, then every other name in Targets= (a learned or
     * hand-written site, also one a 2.1.0 added after a downgrade) */
    for (int pass = 0; pass < 2; pass++) {
        const wchar_t *const *c = pass ? t : s;
        int nc = pass ? nt : ns;
        for (int i = 0; i < nc; i++) {
            if (in_list(req, nr, c[i]) || in_list(user, nu, c[i])) continue;
            if (nr + nu < max_total) user[nu++] = c[i];
            else out->dropped_user++;
        }
    }
    out->nreq = nr;
    out->nuser = nu;
}

void ctl_keep_rows(const wchar_t (*old_names)[64], const int *old_ok, const int *old_ms, int nold,
                   const wchar_t *const *names, int n, const wchar_t *mark, int *ok, int *ms) {
    for (int i = 0; i < n; i++) {
        int j;
        ok[i] = ms[i] = -1;
        for (j = 0; j < nold; j++)
            if (!wcsncmp(old_names[j], names[i], 63)) break;
        if (j < nold) {
            ok[i] = old_ok[j];
            ms[i] = old_ms[j];
        }
        if (mark && !wcscmp(names[i], mark)) ok[i] = 1;
    }
}

unsigned ctl_changed_mask(const int *saved, const int *now, int n) {
    unsigned m = 0;
    for (int i = 0; i < n && i < 32; i++)
        if (saved[i] != now[i]) m |= 1u << i;
    return m;
}
