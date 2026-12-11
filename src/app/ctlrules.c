/*
 * TurkishDPI - controller rules (see ctlrules.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "ctlrules.h"
#include "diag.h"   /* the diag_t values only (no code of diag.c) */
#include <stddef.h>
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

int ctl_net_class(int pending, int peek_known, int peek_same) {
    if (!pending) return CTL_NET_NONE;
    return peek_known && peek_same ? CTL_NET_SAME : CTL_NET_OTHER;   /* unknown counts as another */
}

int ctl_net_bounded(int net, int net_yields) {
    return net == CTL_NET_OTHER && net_yields >= CTL_NET_YIELD_MAX;
}

ctl_go_t ctl_scan_go(int cmd_pending, int net, int net_yields) {
    if (cmd_pending) return CTL_YIELD_CMD;   /* a click first: it replaces or finishes the start */
    if (net == CTL_NET_OTHER && !ctl_net_bounded(net, net_yields)) return CTL_YIELD_NET;
    return CTL_GO;                            /* nothing, the same network, or the bound reached */
}

int ctl_may_record(int learn_allowed, int required, int net, int bounded) {
    return learn_allowed && required > 0 && net != CTL_NET_OTHER && !bounded;
}

int ctl_net_yields_reset(int aborted) {
    return !aborted;
}

unsigned long long ctl_wd_arm(unsigned long long due, int kept, unsigned long long now, unsigned long interval_ms) {
    unsigned long long limit = (kept ? 2ull : 1ull) * interval_ms;
    if (!due) return now + interval_ms;                  /* unarmed */
    /* one interval at most (a shorter interval was set meanwhile: standby, a
     * setting); a kept due (ctl_wd_next after a pulled-forward round, the
     * same interval) up to two, so the regular phase survives the wait */
    if (due > now + limit) return now + interval_ms;
    return due;
}

int ctl_wd_is_kept(unsigned long long due, unsigned long long kept_due, unsigned long kept_iv,
                   unsigned long interval_ms) {
    return due != 0 && due == kept_due && kept_iv == interval_ms;
}

unsigned long long ctl_wd_kept_shift(unsigned long long due, unsigned long long ran_at, unsigned long long now,
                                     unsigned long interval_ms) {
    unsigned long long d = now > ran_at ? now - ran_at : 0;
    if (d > interval_ms) d = interval_ms;
    return due ? due + d : 0;
}

unsigned long ctl_wd_arm_step(unsigned long long *due, unsigned long long *kept_due, unsigned long kept_iv,
                              unsigned long long *ran_at, unsigned long long *ran_end, unsigned long long now,
                              unsigned long interval_ms) {
    int kept = ctl_wd_is_kept(*due, *kept_due, kept_iv, interval_ms);
    /* the round's end as stamped at the loop top (not the time spent on the
     * deferred work and the DoH contact after it); unknown or later: now */
    unsigned long long end = *ran_end && *ran_end <= now ? *ran_end : now;
    if (kept && *ran_at)   /* the first wait after the pulled-forward round: add its length */
        *due = *kept_due = ctl_wd_kept_shift(*due, *ran_at, end, interval_ms);
    *ran_at = *ran_end = 0;   /* consumed by every arm: never a stale length later */
    *due = ctl_wd_arm(*due, kept, now, interval_ms);
    if (*due != *kept_due) *kept_due = 0;   /* moved: no longer the kept due */
    return ctl_wd_left(*due, now);
}

unsigned long ctl_watch_interval_ms(int standby, int backoff, int watchdog_min) {
    int m = watchdog_min < 1 ? 1 : watchdog_min > 240 ? 240 : watchdog_min;
    if (standby && !backoff && m > CTL_STANDBY_WATCH_MIN) m = CTL_STANDBY_WATCH_MIN;
    return (unsigned long)m * 60000ul;
}

int ctl_standby_backoff(int flag, int ev, int from_standby_rescan) {
    switch (ev) {
    case CTL_SB_STANDBY:  return from_standby_rescan != 0;   /* standby again after its own rescan */
    case CTL_SB_ROUND_OK: return 0;
    case CTL_SB_RESTART:  return 0;
    default:              return flag != 0;
    }
}

ctl_attn_r ctl_attention(const ctl_attn_t *in) {
    unsigned long long now = in->now;
    if (in->paused) return CTL_ATTN_PAUSED;
    if (in->conflict) return CTL_ATTN_CONFLICT;
    if (in->net_pending) return CTL_ATTN_NET;          /* a start follows the change anyway */
    if (in->start_due) return CTL_ATTN_START;
    if (in->aborted) return CTL_ATTN_BUSY;             /* a start waits to be finished */
    if (in->managed) return CTL_ATTN_MANAGED;
    if (!in->decided) return CTL_ATTN_STATE;           /* offline has its own poll; busy states are busy */
    if (in->required <= 0) return CTL_ATTN_NOTHING;    /* "Doğrulanamıyor": nothing to verify */
    if (!in->wd_due || !in->interval_ms) return CTL_ATTN_UNARMED;
    /* a show from before the last round: left over, not a look now */
    if (!in->show_tick || (in->round_tick && in->show_tick <= in->round_tick)) return CTL_ATTN_STALE;
    /* a stamp after now (the clock seems to have gone back) counts as now */
    if (in->round_tick && (in->round_tick >= now || now - in->round_tick < CTL_ATTN_ROUND_AGE_MS))
        return CTL_ATTN_FRESH;
    if (in->attn_last && (in->attn_last >= now || now - in->attn_last < in->interval_ms))
        return CTL_ATTN_RECENT;                        /* at most one per interval */
    if (in->wd_due <= now || in->wd_due - now < CTL_ATTN_DUE_SOON_MS)
        return CTL_ATTN_SOON;                          /* the scheduled round comes anyway */
    return CTL_ATTN_ACCEPT;
}

unsigned long long ctl_wd_next(unsigned long long old_due, unsigned long long now, unsigned long interval_ms) {
    unsigned long long base, next;
    if (!interval_ms) return 0;                          /* nothing to keep: armed afresh */
    if (!old_due) return now + interval_ms;              /* no phase: one interval from now */
    base = old_due > now + interval_ms ? now + interval_ms : old_due;   /* interval shortened */
    next = base + interval_ms;
    return next <= now ? now + interval_ms : next;       /* the old due long past: from now */
}

unsigned long ctl_wd_left(unsigned long long due, unsigned long long now) {
    unsigned long long d;
    if (now >= due) return 0;
    d = due - now;
    return d > 0xFFFFFFFEull ? 0xFFFFFFFEul : (unsigned long)d;   /* never INFINITE */
}

unsigned long ctl_wait_left(unsigned long long start, unsigned long total_ms, unsigned long long now) {
    unsigned long long end = start + total_ms;
    if (now < start) return total_ms;          /* a clock that went back: the whole wait, never more */
    return now >= end ? 0 : (unsigned long)(end - now);
}

ctl_chk_t ctl_idle_check(int shown, int retry_due, int aborted) {
    if (aborted) return CTL_CHK_START;                   /* a start nothing finished */
    switch (shown) {
    case CTL_SHOWN_DECIDED: return CTL_CHK_HEALTH;
    case CTL_SHOWN_ERROR:   return retry_due ? CTL_CHK_START : CTL_CHK_HOLD;   /* only a click retries */
    default:                return CTL_CHK_START;        /* offline, leftovers: no decision */
    }
}

int ctl_managed_mismatch(int view, int gm, int idle) {
    if (view == CTL_VIEW_MANAGED) return !gm;
    if (!gm) return 0;
    return view == CTL_VIEW_PROTECTED || (view == CTL_VIEW_BUSY && idle);
}

ctl_trial_t ctl_zero_trial(int ctl_on, int ctl_off) {
    if (ctl_on > 0) return CTL_TRIAL_RECORD;          /* the link works with the engine */
    if (ctl_off < 0) return CTL_TRIAL_CHECK_OFF;      /* engine or link: ask without it */
    return ctl_off > 0 ? CTL_TRIAL_RECORD : CTL_TRIAL_LINK_DOWN;
}

ctl_wdl_t ctl_wd_link(int ctl_on, int had_engine, int ctl_off) {
    if (ctl_on > 0) return CTL_WDL_RESCAN;                     /* the link works with the engine */
    if (ctl_off < 0) return had_engine ? CTL_WDL_CHECK_OFF : CTL_WDL_OFFLINE;
    return ctl_off > 0 ? CTL_WDL_RESCAN : CTL_WDL_OFFLINE;      /* only without it: the engine broke it */
}

int ctl_trial_record(int ok, int preset, int wd_failed) {
    return ok || preset < 0 || preset != wd_failed;
}

int ctl_scan_stop_known(int known_before, int learned_before, int extra, long score_q, long one) {
    if (!known_before || learned_before <= 1 || extra != 0) return 0;
    return score_q * 2 >= one;   /* a weak method keeps exploring */
}

int ctl_new_method(int from_scan, int broke, int prev, int p, int same_net) {
    return from_scan && broke && prev >= 0 && p >= 0 && p != prev && same_net;
}

int ctl_scan_prev(int alive, int running, int hint) {
    if (alive) return running >= 0 ? running : -1;     /* the engine that runs now */
    return hint >= 0 ? hint : -1;                      /* the watchdog stopped it for its re-check */
}

int ctl_first_run(int latched, int same_net, int learned) {
    if (latched >= 0 && same_net) return latched != 0;
    return learned == 0;
}

int ctl_method_changed(int broke, int same_net, int prev, int other, unsigned failed, unsigned other_open,
                       int diag) {
    if (!broke || !same_net || prev < 0 || other < 0 || other == prev) return 0;
    if (failed == 0) return 0;                       /* prev did not fail again in this scan */
    if ((failed & ~other_open) != 0) return 0;       /* the other method did not open them all */
    return diag == 1;                                /* only a name-based block, and only when known */
}

int ctl_diag_one(const ctl_diag_t *d) {
    if (d->verdict < 0) return -1;
    if (d->verdict == DIAG_DNS_POISON) return d->forged > 0;
    if (d->verdict != DIAG_TLS_BLOCK) return 0;
    if (d->https_fail == DIAG_HTTPS_RESET) return 1;
    if (d->https_fail == DIAG_HTTPS_TIMEOUT)
        return d->ctl_tls && d->timeouts >= 2 && d->gap_ms >= CTL_DIAG_GAP_MS - CTL_DIAG_GAP_SLACK_MS;
    return 0;
}

int ctl_diag_name_based(const ctl_diag_t *v, int n) {
    int unknown = 0;
    if (n <= 0) return -1;
    for (int i = 0; i < n; i++) {
        int r = ctl_diag_one(&v[i]);
        if (r == 0) return 0;
        if (r < 0) unknown = 1;
    }
    return unknown ? -1 : 1;
}

unsigned ctl_fail_mask(const int *opened, const int *counted, int n) {
    unsigned m = 0;
    if (n > 32) n = 32;
    for (int i = 0; i < n; i++)
        if (counted[i] && !opened[i]) m |= 1u << i;
    return m;
}

unsigned ctl_open_mask(const int *opened, int n) {
    unsigned m = 0;
    if (n > 32) n = 32;
    for (int i = 0; i < n; i++)
        if (opened[i]) m |= 1u << i;
    return m;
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

void ctl_keep_rows(const wchar_t (*old_names)[CTL_HOST_CAP], const int *old_ok, const int *old_ms, int nold,
                   const wchar_t *const *names, int n, const wchar_t *mark, int *ok, int *ms) {
    for (int i = 0; i < n; i++) {
        int j;
        ok[i] = ms[i] = -1;
        for (j = 0; j < nold; j++)
            if (!wcsncmp(old_names[j], names[i], CTL_HOST_CAP - 1)) break;   /* whole names */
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

/* ---------- timed pause ---------- */
int ctl_pause_minutes_ok(long minutes) {
    return minutes >= CTL_PAUSE_MIN_MINUTES && minutes <= CTL_PAUSE_MAX_MINUTES;
}

ctl_pcmd_t ctl_pause_cmd(ctl_pause_t *p, int paused, int timed_cmd, long minutes, unsigned long long now) {
    int was_timed = paused && p->timed;
    if (timed_cmd && !ctl_pause_minutes_ok(minutes)) return CTL_PCMD_REFUSE;
    if (timed_cmd) {
        p->timed = 1;
        p->deadline = now + (unsigned long long)minutes * 60000ull;
        return paused ? CTL_PCMD_RETIME : CTL_PCMD_PAUSE;
    }
    p->timed = 0;
    p->deadline = 0;
    if (!paused) return CTL_PCMD_PAUSE;
    return was_timed ? CTL_PCMD_UNTIME : CTL_PCMD_IGNORE;
}

ctl_pdue_t ctl_pause_due(ctl_pause_t *p, int paused, int conflict_wait, int quitting, unsigned long long now,
                         unsigned long *wait_ms, unsigned long long *late_ms) {
    *wait_ms = CTL_PAUSE_NO_WAIT;
    if (late_ms) *late_ms = 0;
    if (!paused) {             /* ended by another command: the timer goes with it */
        p->timed = 0;
        p->deadline = 0;
        return CTL_PDUE_NONE;
    }
    if (!p->timed || quitting) return CTL_PDUE_NONE;
    if (now < p->deadline) {
        unsigned long long left = p->deadline - now;
        *wait_ms = left < CTL_PAUSE_POLL_MS ? (unsigned long)left : CTL_PAUSE_POLL_MS;
        return CTL_PDUE_WAIT;
    }
    if (late_ms) *late_ms = now - p->deadline;
    p->timed = 0;
    p->deadline = 0;
    return conflict_wait ? CTL_PDUE_RESUME_HELD : CTL_PDUE_RESUME;
}

unsigned long long ctl_pause_wall(const ctl_pause_t *p, int paused, unsigned long long now,
                                  unsigned long long now_utc) {
    unsigned long long left;
    if (!paused || !p->timed) return 0;
    left = p->deadline > now ? p->deadline - now : 0;
    return now_utc + left * 10000ull;     /* ms -> 100 ns */
}

unsigned long long ctl_pause_wall_keep(unsigned long long shown, unsigned long long computed) {
    const unsigned long long two_s = 20000000ull;
    if (!computed || !shown) return computed;
    if (computed >= shown ? computed - shown < two_s : shown - computed < two_s) return shown;
    return computed;
}

long ctl_pause_left_minutes(const ctl_pause_t *p, int paused, unsigned long long now) {
    unsigned long long left, m;
    if (!paused || !p->timed) return 0;
    left = p->deadline > now ? p->deadline - now : 0;
    m = left / 60000ull + (left % 60000ull != 0);
    if (m < CTL_PAUSE_MIN_MINUTES) m = CTL_PAUSE_MIN_MINUTES;
    if (m > CTL_PAUSE_MAX_MINUTES) m = CTL_PAUSE_MAX_MINUTES;
    return (long)m;
}

/* ---------- removing a user site ---------- */
static wchar_t ascii_lower(wchar_t c) {
    return c >= L'A' && c <= L'Z' ? (wchar_t)(c - L'A' + L'a') : c;
}

int ctl_host_eq(const wchar_t *a, const wchar_t *b) {
    if (!a || !b) return 0;
    for (size_t i = 0;; i++) {
        wchar_t x = ascii_lower(a[i]), y = ascii_lower(b[i]);
        if (x != y) return 0;
        if (!x) return 1;
    }
}

int ctl_host_find(const wchar_t *const *list, int n, const wchar_t *host) {
    for (int i = 0; i < n; i++)
        if (ctl_host_eq(list[i], host)) return i;
    return -1;
}

ctl_rm_t ctl_site_remove_kind(const wchar_t *host, const wchar_t *const *req, int nreq,
                              const wchar_t *const *user, int nuser, int *idx) {
    int u;
    *idx = -1;
    if (!host || !host[0]) return CTL_RM_ABSENT;
    /* exact names only; a built-in one wins (removing it is refused) */
    if (ctl_host_find(req, nreq, host) >= 0) return CTL_RM_BUILTIN;
    if ((u = ctl_host_find(user, nuser, host)) < 0) return CTL_RM_ABSENT;
    *idx = u;
    return CTL_RM_USER;
}

int ctl_join_hosts(wchar_t *out, size_t cap, const wchar_t *const *list, int n, const wchar_t *skip,
                   const wchar_t *add) {
    size_t used = 0;
    if (!cap) return 0;
    out[0] = 0;
    for (int i = 0; i <= n; i++) {
        const wchar_t *h = i < n ? list[i] : add;
        size_t len;
        if (!h || (skip && ctl_host_eq(h, skip))) continue;
        len = wcslen(h);
        if (used + len + 2 > cap) return 0;
        if (used) out[used++] = L',';
        memcpy(out + used, h, len * sizeof(wchar_t));
        used += len;
        out[used] = 0;
    }
    return 1;
}
