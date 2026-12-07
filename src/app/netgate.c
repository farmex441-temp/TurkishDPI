/*
 * TurkishDPI - the "managed network" gate (see netgate.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "netgate.h"
#include <string.h>

void netgate_reset(netgate_t *g) {
    memset(g, 0, sizeof(*g));
    g->kind = NET_UNKNOWN;
    g->note = NET_UNKNOWN;
}

int netgate_net(netgate_t *g, const wchar_t *net, int override_on) {
    int same = !g->net[0] || wcscmp(g->net, net) == 0;
    if (!same) netgate_reset(g);
    wcsncpy(g->net, net, NETGATE_NET_LEN - 1);
    g->net[NETGATE_NET_LEN - 1] = 0;
    /* never clears an override held in memory on the same network (one whose
     * ini write failed, or one kept in memory on purpose) */
    g->override_on = g->override_on || override_on != 0;
    if (g->override_on && g->phase != NG_IDLE) {   /* the override ends a managed state */
        g->phase = NG_IDLE;
        g->kind = NET_UNKNOWN;
    }
    return same;
}

static netgate_act_t to_idle(netgate_t *g, netgate_act_t a) {
    g->phase = NG_IDLE;
    g->kind = NET_UNKNOWN;
    return a;
}

netgate_act_t netgate_result(netgate_t *g, int kind, int n_ok, int confirming) {
    netkind_t k = (netkind_t)kind;
    g->run++;
    if (netkind_managed(k)) {
        if (g->override_on) {
            g->note = NET_UNKNOWN;
            return to_idle(g, NG_ACT_OVERRIDDEN);
        }
        switch (g->phase) {
        case NG_MANAGED:
            g->kind = k;              /* two managed runs in a row: managed it stays */
            return NG_ACT_STAY;
        case NG_PENDING:
            if (confirming && k == g->kind) {
                g->phase = NG_MANAGED;
                g->note = NET_UNKNOWN;
                return NG_ACT_ENTER;
            }
            if (confirming) return to_idle(g, NG_ACT_NONE);   /* disagreeing pair: no new round */
            g->kind = k;              /* a new first verdict */
            return NG_ACT_CONFIRM;
        default:
            if (confirming) return to_idle(g, NG_ACT_NONE);   /* nothing to confirm */
            g->phase = NG_PENDING;
            g->kind = k;
            return NG_ACT_CONFIRM;
        }
    }
    if (g->phase == NG_MANAGED) {
        int proxy = g->kind == NET_MANAGED_PROXY;
        switch (k) {
        case NET_OPEN:
            if (proxy || n_ok >= NETGATE_LEAVE_MIN_OK) {
                g->note = NET_UNKNOWN;
                return to_idle(g, NG_ACT_LEAVE);
            }
            return NG_ACT_STAY;
        case NET_INTERCEPT_LOCAL_AV:
            if (!proxy) return NG_ACT_STAY;
            g->note = NET_UNKNOWN;
            return to_idle(g, NG_ACT_LEAVE);
        case NET_CAPTIVE:
        case NET_CLOCK:
            if (!proxy) return NG_ACT_STAY;
            g->note = k;
            return to_idle(g, NG_ACT_NOTE);
        default:   /* UNKNOWN */
            return proxy ? to_idle(g, NG_ACT_LEAVE_OFFLINE) : NG_ACT_STAY;
        }
    }
    switch (k) {
    case NET_CAPTIVE:
    case NET_CLOCK:
        g->note = k;
        return to_idle(g, NG_ACT_NOTE);
    case NET_OPEN:
    case NET_INTERCEPT_LOCAL_AV:
        g->note = NET_UNKNOWN;
        return to_idle(g, NG_ACT_NONE);
    default:   /* UNKNOWN: no visible change; a confirmation that got it ends the attempt */
        if (confirming && g->phase == NG_PENDING) return to_idle(g, NG_ACT_NONE);
        return NG_ACT_NONE;
    }
}

netgate_act_t netgate_gap(netgate_t *g, netgate_act_t a, int engine_running, unsigned long long now_ms) {
    if (a != NG_ACT_CONFIRM || !engine_running || !g->stop_valid) return a;
    if (now_ms >= g->stop_at && now_ms - g->stop_at >= NETGATE_CONFIRM_GAP_MS) return a;
    return to_idle(g, NG_ACT_DEFERRED);   /* the pending verdict is dropped */
}

void netgate_confirmed(netgate_t *g, netgate_act_t a, int kind, unsigned long long now_ms) {
    /* only a conclusive "not managed" opens the gap: the internet works
     * (OPEN) or a local filter explains the certificates (LOCAL_AV) */
    if (a != NG_ACT_ENTER && (kind == NET_OPEN || kind == NET_INTERCEPT_LOCAL_AV)) {
        g->stop_valid = 1;
        g->stop_at = now_ms;
        return;
    }
    if (a == NG_ACT_ENTER) {   /* managed now: a later first verdict is confirmed at once */
        g->stop_valid = 0;
        g->stop_at = 0;
    }
    /* UNKNOWN, a disagreeing managed kind, captive / clock: the gap is left as
     * it was - none opened, an older one not extended */
}

int netgate_managed(const netgate_t *g) {
    return g->phase == NG_MANAGED && !g->override_on;
}

unsigned netgate_allowed(const netgate_t *g) {
    if (netgate_managed(g)) return netkind_allowed((netkind_t)g->kind);
    if (g->note == NET_CAPTIVE || g->note == NET_CLOCK) return netkind_allowed((netkind_t)g->note);
    return NK_ALLOW_ALL;
}

unsigned long netgate_recheck_ms(const netgate_t *g) {
    if (!netgate_managed(g)) return 0;
    return g->kind == NET_MANAGED_PROXY ? NETGATE_RECHECK_PROXY_MS : NETGATE_RECHECK_INTERCEPT_MS;
}

void netgate_link_ok(netgate_t *g) {
    g->note = NET_UNKNOWN;
}

void netgate_cancel(netgate_t *g) {
    if (g->phase == NG_PENDING) to_idle(g, NG_ACT_NONE);
}

void netgate_override(netgate_t *g) {
    g->override_on = 1;
    g->note = NET_UNKNOWN;
    to_idle(g, NG_ACT_NONE);
}

const char *netgate_act_code(netgate_act_t a) {
    switch (a) {
    case NG_ACT_NONE:          return "none";
    case NG_ACT_CONFIRM:       return "confirm";
    case NG_ACT_ENTER:         return "enter";
    case NG_ACT_STAY:          return "stay";
    case NG_ACT_LEAVE:         return "leave";
    case NG_ACT_LEAVE_OFFLINE: return "leave_offline";
    case NG_ACT_NOTE:          return "note";
    case NG_ACT_OVERRIDDEN:    return "overridden";
    case NG_ACT_DEFERRED:      return "deferred";
    default:                   return "?";
    }
}

void netgate_scrub_proxy(netkind_facts_t *f, int same_user) {
    if (same_user == 1) return;
    f->proxy_autodetect = f->proxy_pac = f->proxy_manual = f->proxy_local = f->proxy_unknown = 0;
}

void netgate_issuer_groups(const unsigned long long *ids, int n, int *groups) {
    int next = 1;
    for (int i = 0; i < n; i++) {
        groups[i] = 0;
        if (!ids[i]) continue;
        for (int j = 0; j < i; j++)
            if (ids[j] == ids[i]) { groups[i] = groups[j]; break; }
        if (!groups[i]) groups[i] = next++;
    }
}

int netgate_ok_count(const netkind_facts_t *f) {
    int n = 0, m = f->nctl < 0 ? 0 : f->nctl > NETKIND_MAX_CTL ? NETKIND_MAX_CTL : f->nctl;
    for (int i = 0; i < m; i++) n += f->ctl[i].https == DIAG_HTTPS_OK;
    return n;
}

int m1_allowed(const netgate_t *g) {
    return g && g->phase == NG_IDLE && !g->override_on && g->note == NET_UNKNOWN;
}

int m1_parental(int valid, int kind, const netkind_facts_t *f) {
    static const char *const PARENTAL[] = { "qustodio", "netnanny", "adguard" };
    int n;
    if (!valid || !f || kind != NET_INTERCEPT_LOCAL_AV) return 0;
    n = f->nctl < 0 ? 0 : f->nctl > NETKIND_MAX_CTL ? NETKIND_MAX_CTL : f->nctl;
    for (int i = 0; i < n; i++) {
        const char *v = netkind_av_name(f->ctl[i].av);
        if (!v) continue;
        for (size_t k = 0; k < sizeof(PARENTAL) / sizeof(PARENTAL[0]); k++)
            if (strcmp(v, PARENTAL[k]) == 0) return 1;
    }
    return 0;
}
