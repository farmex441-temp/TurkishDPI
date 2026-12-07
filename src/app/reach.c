/*
 * TurkishDPI - unreachable built-in targets, pure part. The rules and the
 * stored format are in reach.h. No Win32, no clock, no floating point.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "reach.h"
#include <string.h>

#define FIELDS 7   /* numbers after the host that are written (an eighth, hw, is read) */

static long long clamp_t(long long t) {
    return t < 0 ? 0 : t > REACH_TIME_MAX ? REACH_TIME_MAX : t;
}

void reach_init(reach_t *r) {
    memset(r, 0, sizeof(*r));
}

static int is_default(const reach_t *r) {
    return r->state == REACH_OK && !r->suspect;
}

/* Any state (also one a caller filled by hand or one read from the file)
 * made consistent; an impossible one becomes the default (it counts). */
static void sane(reach_t *r) {
    long long hw;
    r->first = clamp_t(r->first);
    r->since = clamp_t(r->since);
    r->next = clamp_t(r->next);
    r->hw = clamp_t(r->hw);
    if (r->rechecks < 0) r->rechecks = 0;
    if (r->rechecks > REACH_RECHECK_CAP) r->rechecks = REACH_RECHECK_CAP;
    r->suspect = r->suspect != 0;
    switch (r->state) {
    case REACH_OK:
        r->kind = REACH_K_NONE;
        r->first = r->since = r->next = 0;
        r->rechecks = 0;
        break;
    case REACH_PENDING:
        /* only an IP verdict makes a target unreachable: a NAME state (written
         * by earlier 3.0.0 builds) is not valid - the target counts */
        if (r->kind != REACH_K_IP || r->first <= 0) goto reset;
        r->since = r->next = 0;
        r->rechecks = 0;
        r->suspect = 0;
        break;
    case REACH_OUT:
        if (r->kind != REACH_K_IP || r->since <= 0 || r->next <= 0) goto reset;
        r->first = 0;
        r->suspect = 0;
        break;
    default:
        goto reset;
    }
    /* the latest time the state has seen is at least every time it holds
     * (hw is not stored: this rebuilds it on reading) */
    if (r->first > r->hw) r->hw = r->first;
    if (r->since > r->hw) r->hw = r->since;
    if (r->state == REACH_OUT && r->next - reach_delay(r->rechecks) > r->hw)
        r->hw = r->next - reach_delay(r->rechecks);
    return;
reset:
    hw = r->hw;
    reach_init(r);
    r->hw = hw;
}

/*
 * The state's "now". The clock never moves the state backwards: a time
 * behind the latest one seen (hw) by at most REACH_BEHIND_MAX_S counts as hw
 * (no progress); behind by more, the state is forgotten - the target counts
 * again, the safe direction - and hw restarts from the new time.
 */
static long long clock_in(reach_t *r, long long now, int *ev) {
    now = clamp_t(now);
    if (now >= r->hw) {
        r->hw = now;
        return now;
    }
    if (r->hw - now > REACH_BEHIND_MAX_S) {
        if (!is_default(r) && ev) *ev = REACH_EV_CLOCK;
        reach_init(r);
        r->hw = now;
        return now;
    }
    return r->hw;
}

/* back to the default state, keeping the time seen */
static int back_to_ok(reach_t *r, int ev) {
    int was = r->state;
    long long hw = r->hw;
    reach_init(r);
    r->hw = hw;
    return was == REACH_OUT ? REACH_EV_BACK : was == REACH_PENDING ? REACH_EV_CLEARED : ev;
}

int reach_classify(const reach_facts_t *f) {
    if (!f->complete) return REACH_V_NONE;
    if (f->tcp_ok > 0) return REACH_V_OPEN;
    if (f->sys_n <= 0 && f->clean_n <= 0) return f->clean_nx && f->ctl_clean ? REACH_V_NAME : REACH_V_NONE;
    if (f->naddr > 0) return f->ctl_tcp ? REACH_V_IP : REACH_V_NONE;
    return REACH_V_NONE;
}

int reach_seen(reach_t *r, int opened, long long now) {
    int ev = REACH_EV_NONE;
    sane(r);
    clock_in(r, now, &ev);
    if (opened) return back_to_ok(r, ev);
    if (r->state == REACH_OK) r->suspect = 1;
    return ev;
}

long long reach_delay(int done) {
    static const long long D[] = { 3600LL, 6LL * 3600LL, 24LL * 3600LL, 72LL * 3600LL };
    if (done < 0) done = 0;
    if (done > 3) done = 3;
    return D[done];
}

int reach_verdict(reach_t *r, int verdict, long long now) {
    int ev = REACH_EV_NONE, kind;
    long long t;
    sane(r);
    t = clock_in(r, now, &ev);
    switch (verdict) {
    case REACH_V_OPEN: return back_to_ok(r, ev);
    case REACH_V_IP:   kind = REACH_K_IP;   break;
    case REACH_V_NAME:
        /* "no such name" never moves a target toward OUT: the clean
         * resolver's NXDOMAIN / NODATA is plain UDP, an on-path ISP can forge
         * it. It is information only (the caller logs it); a pending IP pair
         * is dropped by it - a different verdict in between starts the pair
         * over - and the target stays due for a test (suspect) */
        if (r->state == REACH_PENDING) {
            long long hw = r->hw;
            reach_init(r);
            r->hw = hw;
            r->suspect = 1;
            return REACH_EV_CLEARED;
        }
        return ev;                          /* OK / OUT: nothing changes (an OUT target stays due) */
    default:           return ev;           /* inconclusive: nothing changes */
    }
    if (r->state == REACH_OUT) {
        if (r->rechecks < REACH_RECHECK_CAP) r->rechecks++;
        r->kind = kind;
        r->next = clamp_t(t + reach_delay(r->rechecks));
        return REACH_EV_RECHECK;
    }
    if (r->state == REACH_PENDING && r->kind == kind && t - r->first <= REACH_PAIR_MAX_S) {
        if (t - r->first < REACH_PAIR_MIN_S) return ev;   /* too early: the first one stays */
        r->state = REACH_OUT;
        r->since = t;
        r->first = 0;
        r->rechecks = 0;
        r->next = clamp_t(t + reach_delay(0));
        r->suspect = 0;
        return REACH_EV_OUT;
    }
    /* the first verdict, another kind, or a first one too old: (re)start the pair */
    r->state = REACH_PENDING;
    r->kind = kind;
    r->first = t;
    r->suspect = 0;
    return REACH_EV_PENDING;
}

int reach_due(const reach_t *rin, long long now) {
    reach_t r = *rin;
    int ev = REACH_EV_NONE;
    long long t;
    sane(&r);
    t = clock_in(&r, now, &ev);
    switch (r.state) {
    case REACH_OK:      return r.suspect;
    case REACH_PENDING: return t - r.first >= REACH_PAIR_MIN_S;
    default:            return t >= r.next;
    }
}

int reach_quiet(unsigned long long last_ms, unsigned long long now_ms) {
    if (last_ms == 0) return 1;
    if (now_ms < last_ms) return 0;
    return now_ms - last_ms >= REACH_QUIET_MS;
}

int reach_counts(const reach_t *rin) {
    reach_t r = *rin;
    sane(&r);
    return r.state != REACH_OUT;
}

int reach_score(const int *opened, const reach_t *r, int n, int *required) {
    int req = 0, open = 0, neutral = 0;
    if (n < 0) n = 0;
    if (n > REACH_MAX) n = REACH_MAX;
    for (int i = 0; i < n; i++) {
        if (opened[i]) {
            req++;
            open++;
        } else if (reach_counts(&r[i])) {
            req++;
        } else {
            neutral++;
        }
    }
    if (required) *required = req;
    if (req == 0) return n;
    if (open == 0) return 0;
    return open + neutral;
}

/* ---- the stored text ---------------------------------------------------- */

static int host_char(wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'.' ||
           c == L'-';
}

/* 1 for a plain host name of 1..REACH_HOST_CAP-1 characters */
static int host_ok(const wchar_t *h) {
    size_t n = 0;
    if (!h) return 0;
    while (n < REACH_HOST_CAP && h[n]) {
        if (!host_char(h[n])) return 0;
        n++;
    }
    return n > 0 && n < REACH_HOST_CAP;
}

static wchar_t lower(wchar_t c) {
    return c >= L'A' && c <= L'Z' ? (wchar_t)(c - L'A' + L'a') : c;
}

/* host (NUL-terminated) equals s[a..b) ignoring ASCII case */
static int host_eq(const wchar_t *host, const wchar_t *s, size_t a, size_t b) {
    size_t k = 0;
    while (a + k < b) {
        if (k >= REACH_HOST_CAP || !host[k] || lower(host[k]) != lower(s[a + k])) return 0;
        k++;
    }
    return k < REACH_HOST_CAP && host[k] == 0;
}

static int put_ch(wchar_t *out, size_t cap, size_t *p, wchar_t c) {
    if (*p + 1 >= cap) return 0;
    out[(*p)++] = c;
    return 1;
}

static int put_num(wchar_t *out, size_t cap, size_t *p, long long v) {
    wchar_t tmp[24];
    int n = 0;
    unsigned long long u = v < 0 ? 0 : (unsigned long long)v;
    do {
        tmp[n++] = (wchar_t)(L'0' + (int)(u % 10));
        u /= 10;
    } while (u && n < 24);
    while (n > 0)
        if (!put_ch(out, cap, p, tmp[--n])) return 0;
    return 1;
}

size_t reach_format_list(const wchar_t *const *hosts, const reach_t *rin, int n, wchar_t *out, size_t cap) {
    size_t p = 0;
    int any = 0;
    if (!cap) return 0;
    out[0] = 0;
    if (n < 0) n = 0;
    if (n > REACH_MAX) n = REACH_MAX;
    for (int i = 0; i < n; i++) {
        reach_t r = rin[i];
        long long f[FIELDS];
        sane(&r);
        if (is_default(&r) || !host_ok(hosts[i])) continue;
        if (any && !put_ch(out, cap, &p, L';')) goto full;
        for (size_t k = 0; k < REACH_HOST_CAP && hosts[i][k]; k++)
            if (!put_ch(out, cap, &p, hosts[i][k])) goto full;
        f[0] = r.state; f[1] = r.kind; f[2] = r.suspect; f[3] = r.first;
        f[4] = r.since; f[5] = r.next; f[6] = r.rechecks;
        for (int k = 0; k < FIELDS; k++)
            if (!put_ch(out, cap, &p, L',') || !put_num(out, cap, &p, f[k])) goto full;
        any = 1;
    }
    out[p] = 0;
    return p;
full:
    out[0] = 0;
    return 0;
}

/* One entry s[a..b): host,f0,...,f6[,hw][,later fields]. Returns 1 and fills
 * h0 and h1 (the host's range) and r when it is a valid entry. */
static int parse_entry(const wchar_t *s, size_t a, size_t b, size_t *h0, size_t *h1, reach_t *r) {
    long long f[FIELDS + 1];
    size_t i = a;
    int nf = 0;
    while (i < b && s[i] != L',') {
        if (!host_char(s[i])) return 0;
        i++;
    }
    if (i == a || i - a >= REACH_HOST_CAP || i >= b) return 0;
    *h0 = a;
    *h1 = i;
    while (i < b && nf < FIELDS + 1) {
        long long v = 0;
        size_t d = 0;
        i++;                                        /* the ',' */
        while (i < b && s[i] >= L'0' && s[i] <= L'9') {
            v = v * 10 + (s[i] - L'0');
            if (v > REACH_TIME_MAX) v = REACH_TIME_MAX + 1;   /* saturates: no overflow */
            i++;
            d++;
        }
        if (!d || v > REACH_TIME_MAX) return 0;
        if (i < b && s[i] != L',') return 0;
        f[nf++] = v;
    }
    if (nf < FIELDS) return 0;
    /* an eighth number is hw (first 3.0.0 builds); later ones belong to a
     * later version: ignored */
    if (f[0] > REACH_OUT || f[1] > REACH_K_NAME || f[2] > 1) return 0;
    reach_init(r);
    r->state = (int)f[0];
    r->kind = (int)f[1];
    r->suspect = (int)f[2];
    r->first = f[3];
    r->since = f[4];
    r->next = f[5];
    r->rechecks = f[6] > REACH_RECHECK_CAP ? REACH_RECHECK_CAP : (int)f[6];
    r->hw = nf > FIELDS ? f[FIELDS] : 0;
    {
        reach_t c = *r;
        sane(&c);
        /* an entry that sane() had to turn into another state is not valid */
        if (c.state != r->state) return 0;
        *r = c;
    }
    return 1;
}

int reach_parse_list(const wchar_t *s, const wchar_t *const *hosts, int n, reach_t *r) {
    size_t len = 0, a = 0;
    unsigned char got[REACH_MAX];
    int found = 0;
    if (n < 0) n = 0;
    if (n > REACH_MAX) n = REACH_MAX;
    for (int i = 0; i < n; i++) {
        reach_init(&r[i]);
        got[i] = 0;
    }
    if (!s) return 0;
    while (len < (size_t)REACH_TEXT_CAP * 4 && s[len]) len++;
    while (a < len) {
        size_t b = a, h0, h1;
        reach_t e;
        while (b < len && s[b] != L';') b++;
        if (parse_entry(s, a, b, &h0, &h1, &e)) {
            for (int i = 0; i < n; i++) {
                if (got[i] || !host_ok(hosts[i]) || !host_eq(hosts[i], s, h0, h1)) continue;
                r[i] = e;                           /* the first entry for a name wins */
                got[i] = 1;
                found++;
                break;
            }
        }
        a = b + 1;
    }
    return found;
}

const char *reach_ev_code(int ev) {
    switch (ev) {
    case REACH_EV_PENDING: return "pending";
    case REACH_EV_OUT:     return "out";
    case REACH_EV_RECHECK: return "recheck";
    case REACH_EV_BACK:    return "back";
    case REACH_EV_CLEARED: return "cleared";
    case REACH_EV_CLOCK:   return "clock";
    default:               return "none";
    }
}

const char *reach_v_code(int v) {
    switch (v) {
    case REACH_V_OPEN: return "open";
    case REACH_V_IP:   return "ip";
    case REACH_V_NAME: return "name";
    default:           return "none";
    }
}

const char *reach_kind_code(int kind) {
    return kind == REACH_K_IP ? "ip" : kind == REACH_K_NAME ? "name" : "none";
}
