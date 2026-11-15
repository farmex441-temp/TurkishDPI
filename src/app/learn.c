/*
 * TurkishDPI - per-network learning, pure part. See learn.h for the stored
 * format and the rules. No Win32, no file I/O, no floating-point library
 * calls (the ageing weights are a fixed table), so the results are the same
 * with every compiler and C runtime.
 */
#include "learn.h"
#include <string.h>

/* ---- ageing weight ---------------------------------------------------------
 * 0.5^(age / LEARN_HALF_LIFE) in units of 1/65536: a table for one half-life,
 * one right shift per further half-life. Non-increasing in age (the table's
 * last entry, 34431, is above the next period's first, 32768), 0 after
 * 17 half-lives. */
#define W_ONE 65536
static const int W_TAB[LEARN_HALF_LIFE] = {
    65536, 62370, 59358, 56490, 53761, 51165, 48693, 46341, 44102, 41972, 39945, 38015, 36179, 34431
};

static int age_of(const learn_rec_t *r, int today) {
    /* no day (v2.0.x) or a day in the future (clock set back): as today's */
    if (r->day == LEARN_DAY_NONE || r->day >= today) return 0;
    return today - r->day;
}

static long long weight(int age) {
    int q = age / LEARN_HALF_LIFE;
    if (age <= 0) return W_ONE;
    if (q >= 17) return 0;
    return (long long)(W_TAB[age % LEARN_HALF_LIFE] >> q);
}

/* Counts are kept safe by learn_parse/learn_update; still clamp here so a
 * record a caller filled by hand cannot break the arithmetic. */
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void sanitize(learn_rec_t *r) {
    r->trials = clampi(r->trials, 0, LEARN_MAX_TRIALS);
    r->ok = clampi(r->ok, 0, r->trials);
    r->ms = clampi(r->ms, 0, LEARN_MAX_MS);
    if (r->day < 0 || r->day > LEARN_MAX_DAY) r->day = LEARN_DAY_NONE;
}

/* ---- one record ------------------------------------------------------------ */

#define FIELD_SAT 1000000000LL   /* digits beyond this saturate (no overflow) */

static int is_space(wchar_t c) { return c == L' ' || c == L'\t'; }

int learn_parse(const wchar_t *s, learn_rec_t *r) {
    long long f[4] = { 0, 0, 0, 0 };
    int nf = 0;
    const wchar_t *p = s;

    r->trials = r->ok = r->ms = 0;
    r->day = LEARN_DAY_NONE;
    if (!p) return 0;
    while (is_space(*p)) p++;
    if (!*p) return 0;
    while (nf < 4) {
        long long v = 0;
        if (*p < L'0' || *p > L'9') return 0;          /* "-5", "+5", "x", ",," */
        while (*p >= L'0' && *p <= L'9') {
            v = v * 10 + (*p - L'0');
            if (v > FIELD_SAT) v = FIELD_SAT;
            p++;
        }
        f[nf++] = v;
        if (*p == L',') {
            p++;
            continue;                                   /* after the 4th: ignored */
        }
        while (is_space(*p)) p++;
        if (*p) return 0;                               /* "12x", "1e5", "5 trailing" */
        break;
    }
    if (f[1] > f[0]) f[1] = f[0];
    if (f[0] > LEARN_MAX_TRIALS) {                      /* keep the ratio */
        f[1] = f[1] * LEARN_MAX_TRIALS / f[0];
        f[0] = LEARN_MAX_TRIALS;
    }
    r->trials = (int)f[0];
    r->ok = (int)f[1];
    r->ms = (int)(f[2] > LEARN_MAX_MS ? LEARN_MAX_MS : f[2]);
    r->day = f[3] > LEARN_MAX_DAY ? LEARN_DAY_NONE : (int)f[3];
    return 1;
}

static size_t put_uint(wchar_t *out, size_t pos, size_t cap, unsigned v) {
    wchar_t tmp[12];
    size_t n = 0;
    if (pos == (size_t)-1) return pos;
    do { tmp[n++] = (wchar_t)(L'0' + v % 10); v /= 10; } while (v);
    if (pos + n + 1 >= cap) return (size_t)-1;          /* room for a ',' or the NUL */
    while (n) out[pos++] = tmp[--n];
    return pos;
}

size_t learn_format(const learn_rec_t *rin, wchar_t *out, size_t cap) {
    learn_rec_t r = *rin;
    size_t p = 0;
    if (!cap) return 0;
    out[0] = 0;
    sanitize(&r);
    if (r.trials == 0) return 0;
    p = put_uint(out, p, cap, (unsigned)r.trials);
    if (p != (size_t)-1) out[p++] = L',';
    p = put_uint(out, p, cap, (unsigned)r.ok);
    if (p != (size_t)-1) out[p++] = L',';
    p = put_uint(out, p, cap, (unsigned)r.ms);
    if (r.day != LEARN_DAY_NONE) {
        if (p != (size_t)-1) out[p++] = L',';
        p = put_uint(out, p, cap, (unsigned)r.day);
    }
    if (p == (size_t)-1) { out[0] = 0; return 0; }
    out[p] = 0;
    return p;
}

static int aged_count(int count, long long w) {
    return (int)((count * w + W_ONE / 2) >> 16);
}

void learn_age(learn_rec_t *r, int today) {
    long long w;
    sanitize(r);
    w = weight(age_of(r, today));
    if (w != W_ONE) {
        /* rounding is monotonic, so ok <= trials still holds */
        r->trials = aged_count(r->trials, w);
        r->ok = aged_count(r->ok, w);
    }
    if (today > 0 && today <= LEARN_MAX_DAY) r->day = today;
}

void learn_update(learn_rec_t *r, int ok, int avg_ms, int today) {
    learn_age(r, today);
    /* Cap the history so the network can "change its mind" (ISP updates DPI). */
    if (r->trials >= LEARN_MAX_TRIALS) {
        r->trials /= 2;
        r->ok /= 2;
    }
    r->trials++;
    if (ok) {
        r->ok++;
        if (avg_ms > 0) {
            if (avg_ms > LEARN_MAX_MS) avg_ms = LEARN_MAX_MS;
            r->ms = r->ms ? (r->ms * 7 + avg_ms * 3) / 10 : avg_ms;
        }
    }
}

/* aged counts in 1/65536 */
static void eff(const learn_rec_t *rin, int today, long long *t, long long *o) {
    learn_rec_t r = *rin;
    long long w;
    sanitize(&r);
    w = weight(age_of(&r, today));
    *t = r.trials * w;
    *o = r.ok * w;
}

double learn_score(const learn_rec_t *r, int today) {
    long long t, o;
    eff(r, today, &t, &o);
    return (double)(o + W_ONE) / (double)(t + 2 * W_ONE);
}

int learn_known(const learn_rec_t *r, int today) {
    long long t, o;
    eff(r, today, &t, &o);
    return t >= W_ONE / 2;
}

/* ---- order ------------------------------------------------------------------ */

void learn_order(const learn_rec_t *recs, int n, int today, int *order) {
    double score[LEARN_MAX_PRESETS];
    int ms[LEARN_MAX_PRESETS];                 /* 0 = no measured success */
    unsigned char left[LEARN_MAX_PRESETS], in_tier[LEARN_MAX_PRESETS];
    int k = 0;

    if (n <= 0) return;
    if (n > LEARN_MAX_PRESETS) n = LEARN_MAX_PRESETS;
    for (int i = 0; i < n; i++) {
        long long t, o;
        eff(&recs[i], today, &t, &o);
        score[i] = (double)(o + W_ONE) / (double)(t + 2 * W_ONE);
        ms[i] = (o >= W_ONE / 2) ? clampi(recs[i].ms, 0, LEARN_MAX_MS) : 0;
        left[i] = 1;
    }
    while (k < n) {
        /* 1. tier: the most reliable remaining preset and every one within LEARN_TIER */
        double top = -1.0;
        for (int i = 0; i < n; i++)
            if (left[i] && score[i] > top) top = score[i];
        for (int i = 0; i < n; i++)
            in_tier[i] = left[i] && score[i] >= top - LEARN_TIER - 1e-12;
        /* 2. measured presets in speed groups, fastest group first */
        for (;;) {
            int anchor = -1;
            for (int i = 0; i < n; i++)
                if (in_tier[i] && ms[i] > 0 && (anchor < 0 || ms[i] < ms[anchor])) anchor = i;
            if (anchor < 0) break;
            /* 3. inside a group: index order */
            for (int i = 0; i < n; i++)
                if (in_tier[i] && ms[i] > 0 && (long long)ms[i] * 8 <= (long long)ms[anchor] * 10) {
                    order[k++] = i;
                    in_tier[i] = left[i] = 0;
                }
        }
        /* then the tier's presets without a measured speed, in index order */
        for (int i = 0; i < n; i++)
            if (in_tier[i]) {
                order[k++] = i;
                in_tier[i] = left[i] = 0;
            }
    }
}

int learn_best(const learn_rec_t *recs, int n, int today) {
    int order[LEARN_MAX_PRESETS];
    long long t, o;
    if (n <= 0) return -1;
    learn_order(recs, n, today, order);
    eff(&recs[order[0]], today, &t, &o);
    return o >= W_ONE / 2 ? order[0] : -1;
}

int learn_count_known(const learn_rec_t *recs, int n, int today) {
    int k = 0;
    for (int i = 0; i < n; i++) k += learn_known(&recs[i], today);
    return k;
}

/* ---- network sections ---------------------------------------------------- */

int learn_prune_pick(const int *used_day, const unsigned char *current, int n, int cap,
                     unsigned char *drop) {
    int kept = n, dropped = 0;
    if (cap < 0) cap = 0;
    for (int i = 0; i < n; i++) drop[i] = 0;
    while (kept > cap) {
        int v = -1;
        for (int i = 0; i < n; i++)
            if (!drop[i] && !current[i] && (v < 0 || used_day[i] < used_day[v])) v = i;
        if (v < 0) break;                 /* only current ones left */
        drop[v] = 1;
        kept--;
        dropped++;
    }
    return dropped;
}

/* ---- network id ------------------------------------------------------------ */

static void hex_bytes(wchar_t *out, size_t pos, const unsigned char *b, int n) {
    static const wchar_t hx[] = L"0123456789abcdef";
    for (int i = 0; i < n; i++) {
        out[pos++] = hx[b[i] >> 4];
        out[pos++] = hx[b[i] & 15];
    }
    out[pos] = 0;
}

static int all_bytes(const unsigned char *b, int n, unsigned char v) {
    for (int i = 0; i < n; i++)
        if (b[i] != v) return 0;
    return 1;
}

int learn_net_id(const learn_net_t *n, learn_net_memo_t *memo, wchar_t *out) {
    int alen = n->gw_family == 4 ? 4 : n->gw_family == 6 ? 16 : 0;
    int has_gw = alen && !all_bytes(n->gw_addr, alen, 0);
    int has_mac = n->has_mac && !all_bytes(n->mac, 6, 0) && !all_bytes(n->mac, 6, 0xff);

    if (!n->has_route) goto unknown;
    if (has_gw) {
        if (has_mac) {
            hex_bytes(out, 0, n->mac, 6);          /* the v2.0 id, unchanged */
            if (memo) {
                memo->valid = 1;
                memo->gw_family = n->gw_family;
                memcpy(memo->gw_addr, n->gw_addr, sizeof(memo->gw_addr));
                memo->if_index = n->if_index;
                memcpy(memo->id, out, sizeof(memo->id));
            }
            return LEARN_SRC_MAC;
        }
        if (memo && memo->valid && memo->gw_family == n->gw_family && memo->if_index == n->if_index &&
            !memcmp(memo->gw_addr, n->gw_addr, (size_t)alen)) {
            memcpy(out, memo->id, sizeof(memo->id));
            out[LEARN_ID_CAP - 1] = 0;
            return LEARN_SRC_PREV;
        }
        if (n->gw_family == 4) {
            out[0] = L'g';
            out[1] = L'w';
            hex_bytes(out, 2, n->gw_addr, 4);      /* the v2.0 fallback, unchanged */
            return LEARN_SRC_GW;
        }
        goto unknown;
    }
    if (n->has_guid && !all_bytes(n->if_guid, 16, 0)) {
        /* On-link default route (PPPoE, VPN tunnels): the adapter is the best
         * stable thing there is. Only a 48-bit FNV-1a hash of its local GUID
         * is stored, which says nothing outside this computer. */
        unsigned long long h = 1469598103934665603ULL;
        unsigned char b[6];
        for (int i = 0; i < 16; i++) {
            h ^= n->if_guid[i];
            h *= 1099511628211ULL;
        }
        for (int i = 0; i < 6; i++) b[i] = (unsigned char)(h >> (8 * (5 - i)));
        out[0] = L'i';
        out[1] = L'f';
        hex_bytes(out, 2, b, 6);
        return LEARN_SRC_IFACE;
    }
unknown:
    memcpy(out, L"unknown", sizeof(L"unknown"));
    return LEARN_SRC_UNKNOWN;
}

/* ---- helpers ---------------------------------------------------------------- */

int learn_day_from_unix(long long secs) {
    long long d;
    if (secs < 0) return LEARN_DAY_NONE;
    d = secs / 86400;
    return d > LEARN_MAX_DAY ? LEARN_DAY_NONE : (int)d;
}

static wchar_t lower(wchar_t c) { return (c >= L'A' && c <= L'Z') ? (wchar_t)(c - L'A' + L'a') : c; }

/* line[0..n) is the text before '=': does it name key? */
static int key_eq(const wchar_t *line, size_t n, const wchar_t *key) {
    size_t a = 0, b = n, k = wcslen(key);
    while (a < b && is_space(line[a])) a++;
    while (b > a && is_space(line[b - 1])) b--;
    if (b - a != k) return 0;
    for (size_t i = 0; i < k; i++)
        if (lower(line[a + i]) != lower(key[i])) return 0;
    return 1;
}

/* Next line of a section block: start at *pos, returns its length (0 = end),
 * *eq = offset of the first '=' or (size_t)-1. */
static size_t next_line(const wchar_t *sec, size_t len, size_t *pos, size_t *eq) {
    size_t s = *pos, i = s;
    *eq = (size_t)-1;
    if (s >= len || !sec[s]) return 0;
    while (i < len && sec[i]) {
        if (*eq == (size_t)-1 && sec[i] == L'=') *eq = i - s;
        i++;
    }
    *pos = i + 1;
    return i - s;
}

static int put(wchar_t *out, size_t *p, size_t cap, const wchar_t *s, size_t n) {
    if (*p + n > cap) return 0;
    memcpy(out + *p, s, n * sizeof(wchar_t));
    *p += n;
    return 1;
}

size_t learn_section_merge(const wchar_t *sec, size_t len, const learn_kv_t *kv, int nkv,
                           wchar_t *out, size_t cap) {
    unsigned char used[64];
    size_t pos = 0, p = 0, n, eq;
    static const wchar_t nul = 0, is = L'=';

    if (nkv < 0 || nkv > 64) return 0;
    memset(used, 0, sizeof(used));
    while ((n = next_line(sec, len, &pos, &eq)) > 0) {
        int hit = -1;
        if (eq != (size_t)-1)
            for (int k = 0; k < nkv; k++)
                if (key_eq(sec + pos - n - 1, eq, kv[k].key)) { hit = k; break; }
        if (hit < 0) {
            if (!put(out, &p, cap, sec + pos - n - 1, n) || !put(out, &p, cap, &nul, 1)) return 0;
            continue;
        }
        if (used[hit]) continue;              /* a duplicate line of a changed key: dropped */
        used[hit] = 1;
        if (!kv[hit].value) continue;
        if (!put(out, &p, cap, kv[hit].key, wcslen(kv[hit].key)) || !put(out, &p, cap, &is, 1) ||
            !put(out, &p, cap, kv[hit].value, wcslen(kv[hit].value)) || !put(out, &p, cap, &nul, 1))
            return 0;
    }
    for (int k = 0; k < nkv; k++) {
        if (used[k] || !kv[k].value) continue;
        if (!put(out, &p, cap, kv[k].key, wcslen(kv[k].key)) || !put(out, &p, cap, &is, 1) ||
            !put(out, &p, cap, kv[k].value, wcslen(kv[k].value)) || !put(out, &p, cap, &nul, 1))
            return 0;
    }
    if (p == 0 && !put(out, &p, cap, &nul, 1)) return 0;   /* empty block: "\0\0" */
    if (!put(out, &p, cap, &nul, 1)) return 0;
    return p;
}

int learn_section_get(const wchar_t *sec, size_t len, const wchar_t *key, wchar_t *out, size_t cap) {
    size_t pos = 0, n, eq;
    if (!cap) return 0;
    out[0] = 0;
    while ((n = next_line(sec, len, &pos, &eq)) > 0) {
        const wchar_t *line = sec + pos - n - 1;
        if (eq != (size_t)-1 && key_eq(line, eq, key)) {
            size_t vl = n - eq - 1;
            if (vl >= cap) vl = cap - 1;
            memcpy(out, line + eq + 1, vl * sizeof(wchar_t));
            out[vl] = 0;
            return 1;
        }
    }
    return 0;
}
