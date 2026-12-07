/*
 * TurkishDPI - per-network learning, pure part. See learn.h for the stored
 * format and the rules. No Win32, no file I/O and no floating point in any
 * decision (the ageing weights are a fixed table, scores are integers), so
 * the results are the same with every compiler, FPU mode and C runtime.
 */
#include "learn.h"
#include <string.h>
#include <wchar.h>

/* ---- ageing weight ---------------------------------------------------------
 * 0.5^(age / LEARN_HALF_LIFE) in units of 1/65536: a table for one half-life,
 * one right shift per further half-life. Non-increasing in age (the table's
 * last entry, 34431, is above the next period's first, 32768). The age is
 * capped at LEARN_MAX_STEP_AGE, so the weight never drops below 3197 (0.0488):
 * one clock jump cannot erase a record. */
#define W_ONE 65536
/* 0.95: every new result's factor for the old ones. 62260 = 0.950012, a
 * hair above 0.95 (62259 is a hair below), so that rounding successes down
 * still gives 0.95 * 100 = 95 and 0.95 * 2000 = 1900 exactly: a stream of
 * successes reaches t100 = 2000, and the bound holds (t <= 2000 gives at
 * most 1900.52 -> 1900, plus 100). */
#define W_FORGET 62260
static const int W_TAB[LEARN_HALF_LIFE] = {
    65536, 62370, 59358, 56490, 53761, 51165, 48693, 46341, 44102, 41972, 39945, 38015, 36179, 34431
};

#define CAP100 (LEARN_MAX_TRIALS * 100)

static int valid_day(int d) { return d > 0 && d <= LEARN_MAX_DAY; }

static int age_of(const learn_rec_t *r, int today) {
    /* no day (v2.0.x), no valid today, or a day after today (the clock is
     * behind): age 0 */
    if (r->day == LEARN_DAY_NONE || !valid_day(today) || r->day >= today) return 0;
    return today - r->day > LEARN_MAX_STEP_AGE ? LEARN_MAX_STEP_AGE : today - r->day;
}

static long long weight(int age) {
    if (age <= 0) return W_ONE;
    if (age > LEARN_MAX_STEP_AGE) age = LEARN_MAX_STEP_AGE;
    return (long long)(W_TAB[age % LEARN_HALF_LIFE] >> (age / LEARN_HALF_LIFE));
}

/* the day of the latest result: moves forward only */
static void advance_day(learn_rec_t *r, int today) {
    if (valid_day(today) && (r->day == LEARN_DAY_NONE || today > r->day)) r->day = today;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* whole results from the exact counts; trials/ok stay >= 1 as flags */
static void whole(learn_rec_t *r, int worked) {
    /* successes and failures rounded each (a half success down, a half
     * failure up): v2.0.2 never sees a failure vanish */
    int o = (r->o100 + 49) / 100, f = (r->t100 - r->o100 + 50) / 100;
    if (worked && o < 1) o = 1;                  /* "worked here" flag */
    if (!worked) o = 0;
    r->trials = clampi(o + f, 1, LEARN_MAX_TRIALS);
    r->ok = clampi(o, 0, r->trials - (f > 0 && r->trials > 1));
}

/* Any record (also one a caller filled by hand) made consistent. */
static void norm(learn_rec_t *r) {
    r->trials = clampi(r->trials, 0, LEARN_MAX_TRIALS);
    r->ok = clampi(r->ok, 0, r->trials);
    r->ms = clampi(r->ms, 0, LEARN_MAX_MS);
    if (r->day < 0 || r->day > LEARN_MAX_DAY) r->day = LEARN_DAY_NONE;
    if (r->fast_day < 0 || r->fast_day > LEARN_MAX_DAY) r->fast_day = 0;
    if (r->trials == 0) {
        r->t100 = r->o100 = 0;
        return;
    }
    if (r->t100 <= 0) {                      /* exact counts not known: from the whole ones */
        r->t100 = r->trials * 100;
        r->o100 = r->ok * 100;
    }
    r->t100 = clampi(r->t100, 1, CAP100);
    r->o100 = clampi(r->o100, 0, r->t100);
    if (r->ok == 0) r->o100 = 0;
}

/* ---- one record ------------------------------------------------------------ */

#define FIELD_SAT 1000000000LL   /* digits beyond this saturate (no overflow) */
#define NFIELDS 6                /* the fields every record has (fast_day is optional) */

static int is_space(wchar_t c) { return c == L' ' || c == L'\t'; }
static int is_digit(wchar_t c) { return c >= L'0' && c <= L'9'; }

static long long digits(const wchar_t **pp) {
    const wchar_t *p = *pp;
    long long v = 0;
    while (is_digit(*p)) {
        v = v * 10 + (*p - L'0');
        if (v > FIELD_SAT) v = FIELD_SAT;
        p++;
    }
    *pp = p;
    return v;
}

int learn_parse(const wchar_t *s, learn_rec_t *r) {
    long long f[NFIELDS] = { 0, 0, 0, 0, 0, 0 };
    int nf = 0, more = 0, tail = 0, fast = 0;
    const wchar_t *p = s;

    memset(r, 0, sizeof(*r));
    if (!p) return 0;
    while (is_space(*p)) p++;
    if (!*p) return 0;
    while (nf < NFIELDS) {
        if (!is_digit(*p)) return 0;                    /* "-5", "+5", "x", ",,", "1,2," */
        f[nf++] = digits(&p);
        if (*p == L',') {
            p++;
            if (nf == NFIELDS) tail = 1;                /* a seventh field follows */
            continue;
        }
        while (is_space(*p)) p++;
        if (*p) return 0;                               /* "12x", "1e5", "150.5" */
        break;
    }
    if (tail) {
        /* the seventh field is fast_day when it is a plain day; anything
         * else (and every field after it) is a later version's: kept */
        long long v;
        int nd = is_digit(*p);
        v = digits(&p);
        if (nd && *p == L',') {
            more = 1;
        } else {
            while (is_space(*p)) p++;
            if (!nd || *p) {                            /* "x", "", "12x": not a day */
                more = 1;
                v = 0;
            }
        }
        if (v < 1 || v > LEARN_MAX_DAY) {
            /* field 7 is reserved for fs: 0 or an impossible day is "no
             * fast-start day", but the value is not ours to rewrite */
            more = 1;
            v = 0;
        }
        fast = (int)v;
    }
    if (f[1] > f[0]) f[1] = f[0];
    if (f[0] > LEARN_MAX_TRIALS) {                      /* keep the ratio */
        f[1] = f[1] * LEARN_MAX_TRIALS / f[0];
        f[0] = LEARN_MAX_TRIALS;
        nf = nf < 4 ? nf : 4;                           /* exact counts no longer match */
    }
    r->trials = (int)f[0];
    r->ok = (int)f[1];
    r->ms = (int)(f[2] > LEARN_MAX_MS ? LEARN_MAX_MS : f[2]);
    r->day = f[3] > LEARN_MAX_DAY ? LEARN_DAY_NONE : (int)f[3];
    r->fast_day = fast;
    if (nf == NFIELDS && r->trials > 0 && f[4] >= 1 && f[4] <= CAP100 && f[5] <= f[4]) {
        /* exact counts only when they match the whole ones (else rebuilt) */
        learn_rec_t c = *r;
        c.t100 = (int)f[4];
        c.o100 = (int)f[5];
        whole(&c, r->ok > 0);
        if (c.trials == r->trials && c.ok == r->ok && (r->ok > 0 || f[5] == 0)) {
            r->t100 = c.t100;
            r->o100 = c.o100;
        }
    }
    norm(r);
    return more ? 2 : 1;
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
    unsigned v[NFIELDS + 1];
    int nv = NFIELDS;
    size_t p = 0;
    if (!cap) return 0;
    out[0] = 0;
    norm(&r);
    if (r.trials == 0) return 0;
    v[0] = (unsigned)r.trials; v[1] = (unsigned)r.ok; v[2] = (unsigned)r.ms;
    v[3] = (unsigned)r.day; v[4] = (unsigned)r.t100; v[5] = (unsigned)r.o100;
    if (r.fast_day > 0) v[nv++] = (unsigned)r.fast_day;   /* appended only when set */
    for (int i = 0; i < nv; i++) {
        if (i && p != (size_t)-1) out[p++] = L',';
        p = put_uint(out, p, cap, v[i]);
    }
    if (p == (size_t)-1) { out[0] = 0; return 0; }
    out[p] = 0;
    return p;
}

void learn_fix_loaded(learn_rec_t *r, int today) {
    norm(r);
    /* a v2.0.x record (no day) counts as today's; a day after today stays */
    if (r->trials && r->day == LEARN_DAY_NONE && valid_day(today)) r->day = today;
}

static int aged(int x, long long w) {
    return (int)((x * w + W_ONE / 2) >> 16);
}

/* Both counts multiplied by w / 65536 (the ratio is kept, nothing grows); a
 * record never ages to "untried". Failures are rounded to nearest (a half
 * failure is not lost), successes are rounded DOWN: with rounding to
 * nearest, 0.95 * x rounds back to x for x <= 10, so a preset that fails
 * forever would keep a success of a few hundredths for good (the first v2.2
 * draft: o100 = 5 after 20 successes and 300 failures). Rounded down, every
 * success count shrinks by at least one per result until it reaches 0.
 * (Small failure counts may stick at <= 10 hundredths the same way; that is
 * far below one result and never counts as evidence: learn_class.) */
static void scale(learn_rec_t *r, long long w) {
    int o, f;
    if (w == W_ONE) return;
    o = (int)((r->o100 * w) >> 16);
    f = aged(r->t100 - r->o100, w);
    /* Successes that were at least half of the results keep 1/100 (the
     * record does not turn from "worked" into "failed" by ageing alone; a
     * preset that keeps failing has more failures than that, so nothing
     * sticks); otherwise a record aged to nothing keeps 1/100 of a failure
     * and stays "tried". */
    if (o == 0 && r->o100 > 0 && r->o100 >= r->t100 - r->o100) o = 1;
    if (o + f == 0) f = 1;
    r->o100 = o;
    r->t100 = o + f;
    whole(r, r->ok > 0);
}

void learn_age(learn_rec_t *r, int today) {
    norm(r);
    if (r->trials == 0) return;
    scale(r, weight(age_of(r, today)));
    advance_day(r, today);
}

void learn_update(learn_rec_t *r, int ok, int avg_ms, int today) {
    int worked;
    norm(r);
    if (r->trials) {
        /* calendar ageing and the 0.95 of the new result in one step: the
         * weighted history stays below CAP100 by itself (t <= 2000 gives
         * at most 1900 + 100), so the network can "change its mind" */
        long long w = (weight(age_of(r, today)) * W_FORGET + W_ONE / 2) >> 16;
        scale(r, w);
    }
    worked = r->ok > 0 || ok;
    r->t100 += 100;
    if (ok) {
        r->o100 += 100;
        if (avg_ms > 0) {
            if (avg_ms > LEARN_MAX_MS) avg_ms = LEARN_MAX_MS;
            r->ms = r->ms ? (r->ms * 7 + avg_ms * 3) / 10 : avg_ms;
        }
    }
    if (r->t100 > CAP100) {                       /* not reachable; kept as a guard */
        if (r->o100 > CAP100) r->o100 = CAP100;
        r->t100 = CAP100;
    }
    whole(r, worked);
    advance_day(r, today);
}

int learn_update_fast(learn_rec_t *r, int avg_ms, int today) {
    norm(r);
    if (!valid_day(today) || r->fast_day == today) return 0;
    learn_update(r, 1, avg_ms, today);
    /* a rate limit, not history: simply the day of the last counted one
     * (after the clock went back, the first fast start of the "new" day
     * counts again) */
    r->fast_day = today;
    return 1;
}

int learn_reduce(learn_rec_t *rin, int cap100, int today) {
    learn_rec_t r = *rin;
    int o, f, t;
    if (cap100 < 1) cap100 = 1;
    if (cap100 > CAP100) cap100 = CAP100;
    norm(&r);
    if (r.trials == 0) return 0;
    learn_age(&r, today);
    if (r.t100 <= cap100) return 0;            /* already light: left exactly as it was */
    t = r.t100;
    /* the same rounding as an ageing step (scale): successes down, failures
     * to nearest; cap100 * 2000 fits an int easily */
    o = (int)((long long)r.o100 * cap100 / t);
    f = (int)(((long long)(t - r.o100) * cap100 + t / 2) / t);
    if (o == 0 && r.o100 > 0 && r.o100 >= t - r.o100) o = 1;   /* as scale(): no "worked" lost by rounding */
    if (o + f == 0) f = 1;
    if (o + f > cap100) f = cap100 - o;        /* rounding never adds weight */
    r.o100 = o;
    r.t100 = o + f;
    whole(&r, r.ok > 0);
    *rin = r;
    return 1;
}

/* ---- reliability: Wilson lower bound (z = 1) --------------------------------- */

static unsigned long long isqrt64(unsigned long long x) {
    unsigned long long r = 0, b = 1ULL << 62;
    while (b > x) b >>= 2;
    while (b) {
        if (x >= r + b) {
            x -= r + b;
            r = (r >> 1) + b;
        } else {
            r >>= 1;
        }
        b >>= 2;
    }
    return r;
}

/* o, t: successes and results in 1/(100 * W_ONE) of a result (t <= CAP100 *
 * W_ONE). In hundredths, (O + 50 - sqrt(100 O F / T + 2500)) / (T + 100);
 * here everything is W_ONE times larger:
 *   x = 100 o f / t * W + 2500 W^2   (< 2^50)
 *   num = o + 50 W - isqrt(x)         (> 0 whenever o > 0)
 * so the only rounding is the integer square root's (well below 1e-6). */
static long wilson(long long o, long long t) {
    const unsigned long long W = W_ONE;
    unsigned long long uo, uf, ut, x, root, num;
    if (t <= 0 || o <= 0) return 0;
    if (o > t) o = t;
    uo = (unsigned long long)o;
    ut = (unsigned long long)t;
    uf = ut - uo;
    x = 100ULL * uo * uf / ut * W + 2500ULL * W * W;   /* 100 o f <= 1.8e18 < 2^64 */
    root = isqrt64(x);
    num = uo + 50ULL * W;
    if (root >= num) return 0;
    num -= root;
    return (long)(num * (unsigned long long)LEARN_SCORE_ONE / (ut + 100ULL * W));
}

static long score_of(const learn_rec_t *rin, int today) {
    learn_rec_t r = *rin;
    long long w;
    norm(&r);
    w = weight(age_of(&r, today));
    return wilson(r.o100 * w, r.t100 * w);
}

long learn_score_q(const learn_rec_t *r, int today) { return score_of(r, today); }

double learn_score(const learn_rec_t *r, int today) { return score_of(r, today) / (double)LEARN_SCORE_ONE; }

int learn_known(const learn_rec_t *r, int today) {
    (void)today;
    return clampi(r->trials, 0, LEARN_MAX_TRIALS) > 0;
}

/* ---- evidence class ------------------------------------------------------- */

/* r normalised, w its weight today, s its Wilson score (learn.h, learn_class):
 *  worked: a success that still weighs (o100 > 0) and either a score of at
 *          least LEARN_SCORE_FLOOR or, with successes at least half of the
 *          results, less than one result's weight of failures (a faded
 *          success with nothing against it is still a success: "proven
 *          before untried");
 *  failed: at least one result's weight of failures and no success worth
 *          the floor;
 *  none:   the rest (never tried, or every result faded below one). */
static int classify(const learn_rec_t *r, long long w, long s) {
    int failures = (long long)(r->t100 - r->o100) * w >= 100LL * W_ONE;
    /* the "nothing against it" exception only when successes were at least
     * half (as in scale): with the age cap every failure history weighs
     * less than one result after ~60 idle days, and a dead preset must not
     * come back as WORKED just by being left alone */
    if (r->o100 > 0 &&
        (s >= LEARN_SCORE_FLOOR || (!failures && r->o100 >= r->t100 - r->o100)))
        return LEARN_CLASS_WORKED;
    return failures ? LEARN_CLASS_FAILED : LEARN_CLASS_NONE;
}

int learn_class(const learn_rec_t *rin, int today) {
    learn_rec_t r = *rin;
    long long w;
    norm(&r);
    w = weight(age_of(&r, today));
    return classify(&r, w, wilson(r.o100 * w, r.t100 * w));
}

/* ---- order ------------------------------------------------------------------ */

void learn_order(const learn_rec_t *recs, int n, int today, int incumbent, int *order) {
    long score[LEARN_MAX_PRESETS], top = -1;
    int ms[LEARN_MAX_PRESETS];                 /* 0 = not "worked" or not measured */
    unsigned char left[LEARN_MAX_PRESETS], in_tier[LEARN_MAX_PRESETS], cls[LEARN_MAX_PRESETS];
    int k = 0;

    if (n <= 0) return;
    if (n > LEARN_MAX_PRESETS) n = LEARN_MAX_PRESETS;
    for (int i = 0; i < n; i++) {
        learn_rec_t r = recs[i];
        long long w;
        norm(&r);
        w = weight(age_of(&r, today));
        score[i] = wilson(r.o100 * w, r.t100 * w);
        cls[i] = (unsigned char)classify(&r, w, score[i]);
        /* a failed record ranks with score 0 (it is below the floor anyway):
         * so it can never share a tier with a worked one above an untried one */
        if (cls[i] == LEARN_CLASS_FAILED) score[i] = 0;
        ms[i] = cls[i] == LEARN_CLASS_WORKED ? r.ms : 0;
        left[i] = 1;
        if (score[i] > top) top = score[i];
    }
    while (k < n) {
        /* 1. tier: the most reliable remaining preset and every one within LEARN_TIER */
        long t = -1;
        for (int i = 0; i < n; i++)
            if (left[i] && score[i] > t) t = score[i];
        for (int i = 0; i < n; i++)
            in_tier[i] = left[i] && score[i] >= t - LEARN_TIER;
        /* 2. measured presets in speed groups, fastest group first; inside
         * a group: index order */
        for (;;) {
            int anchor = -1;
            for (int i = 0; i < n; i++)
                if (in_tier[i] && ms[i] > 0 && (anchor < 0 || ms[i] < ms[anchor])) anchor = i;
            if (anchor < 0) break;
            for (int i = 0; i < n; i++)
                if (in_tier[i] && ms[i] > 0 && (long long)ms[i] * 8 <= (long long)ms[anchor] * 10) {
                    order[k++] = i;
                    in_tier[i] = left[i] = 0;
                }
        }
        /* 3. the rest of the tier by class, each in index order */
        for (int c = LEARN_CLASS_WORKED; c <= LEARN_CLASS_FAILED; c++)
            for (int i = 0; i < n; i++)
                if (in_tier[i] && cls[i] == c) {
                    order[k++] = i;
                    in_tier[i] = left[i] = 0;
                }
    }
    /* 4. the incumbent keeps the lead unless clearly beaten */
    if (incumbent >= 0 && incumbent < n && order[0] != incumbent &&
        cls[incumbent] == LEARN_CLASS_WORKED && score[incumbent] >= top - LEARN_TIER) {
        int beaten = 0, pos = 0;
        if (ms[incumbent] > 0)
            for (int i = 0; i < n; i++)
                if (i != incumbent && score[i] >= top - LEARN_TIER && ms[i] > 0 &&
                    (long long)ms[i] * 10 < (long long)ms[incumbent] * 8)
                    beaten = 1;
        if (!beaten) {
            while (order[pos] != incumbent) pos++;
            for (; pos > 0; pos--) order[pos] = order[pos - 1];
            order[0] = incumbent;
        }
    }
}

int learn_best(const learn_rec_t *recs, int n, int today, int incumbent) {
    int order[LEARN_MAX_PRESETS];
    if (n <= 0) return -1;
    learn_order(recs, n, today, incumbent, order);
    return learn_class(&recs[order[0]], today) == LEARN_CLASS_WORKED ? order[0] : -1;
}

int learn_count_known(const learn_rec_t *recs, int n, int today) {
    int k = 0;
    for (int i = 0; i < n; i++) k += learn_known(&recs[i], today);
    return k;
}

/* ---- network sections ---------------------------------------------------- */

int learn_prune_pick(const int *used_day, const unsigned char *keep, int n, int cap, int max_drop,
                     unsigned char *drop) {
    int kept = n, dropped = 0;
    if (cap < 0) cap = 0;
    for (int i = 0; i < n; i++) drop[i] = 0;
    while (kept > cap && (max_drop < 0 || dropped < max_drop)) {
        int v = -1;
        for (int i = 0; i < n; i++)
            if (!drop[i] && !keep[i] && (v < 0 || used_day[i] < used_day[v])) v = i;
        if (v < 0) break;                 /* only kept ones left */
        drop[v] = 1;
        kept--;
        dropped++;
    }
    return dropped;
}

int learn_prune_day(int stored_u, long long bt_secs, int today, int *stamp) {
    *stamp = 0;
    if (today <= 0 || today > LEARN_MAX_DAY) return stored_u > 0 ? stored_u : 0;
    if (stored_u > 0 && stored_u <= today) return stored_u;
    if (stored_u > today && stored_u <= LEARN_MAX_DAY) return today;   /* clock behind: kept */
    if (stored_u == 0 && bt_secs > 0) {          /* v2.0.2: block-page learning time */
        int d = learn_day_from_unix(bt_secs);
        if (d > 0 && d <= today) return d;
        if (d > today) return today;             /* clock behind: not stamped */
    }
    *stamp = 1;
    return today;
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
                memo->conn = n->conn;
                memo->used = 0;
                memcpy(memo->id, out, sizeof(memo->id));
            }
            return LEARN_SRC_MAC;
        }
        /* A failed MAC look-up on what is still the same connection (same
         * gateway, adapter and local address object) is bridged once; the
         * next look-up must succeed again. */
        if (memo && memo->valid && !memo->used && n->conn && memo->conn == n->conn &&
            memo->gw_family == n->gw_family && memo->if_index == n->if_index &&
            !memcmp(memo->gw_addr, n->gw_addr, (size_t)alen)) {
            memcpy(out, memo->id, sizeof(memo->id));
            out[LEARN_ID_CAP - 1] = 0;
            memo->used = 1;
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

static size_t fam_len(int family) {
    return family == 4 ? 4u : family == 6 ? 16u : 0u;
}

int learn_route_key_eq(const learn_route_key_t *a, const learn_route_key_t *b) {
    return a->has_route == b->has_route && a->family == b->family && a->if_index == b->if_index &&
           !memcmp(a->next_hop, b->next_hop, fam_len(a->family)) && a->src_family == b->src_family &&
           !memcmp(a->src, b->src, fam_len(a->src_family)) && a->stamp == b->stamp &&
           a->has_mac == b->has_mac && (!a->has_mac || !memcmp(a->mac, b->mac, 6));
}

/* no creation time: a reconnect could not be told; no MAC from the table:
 * two routers with one address could not be told */
int learn_route_key_cacheable(const learn_route_key_t *k) {
    return k->has_route && k->stamp != 0 && k->has_mac;
}

int learn_peek_get(const learn_peek_cache_t *c, const learn_route_key_t *k, unsigned long long now, wchar_t *out,
                   size_t cap) {
    if (!c->valid || !learn_route_key_cacheable(k) || !learn_route_key_eq(&c->key, k)) return -1;
    if (now < c->at || now - c->at >= LEARN_PEEK_TTL_MS) return -1;   /* old, or the clock went back */
    if (out && cap) {
        size_t n = wcslen(c->id);
        if (n >= cap) n = cap - 1;
        memcpy(out, c->id, n * sizeof(wchar_t));
        out[n] = 0;
    }
    return 1;
}

void learn_peek_put(learn_peek_cache_t *c, const learn_route_key_t *k, int src, const wchar_t *id,
                    unsigned long long now) {
    size_t n;
    if (!learn_route_key_cacheable(k) || src != LEARN_SRC_MAC || !id || !id[0]) {
        learn_peek_drop(c);   /* a fall-back answer is asked again next time */
        return;
    }
    c->key = *k;
    c->at = now;
    n = wcslen(id);
    if (n >= LEARN_ID_CAP) n = LEARN_ID_CAP - 1;
    memcpy(c->id, id, n * sizeof(wchar_t));
    c->id[n] = 0;
    c->valid = 1;
}

void learn_peek_drop(learn_peek_cache_t *c) {
    memset(c, 0, sizeof(*c));
}

/* ---- helpers ---------------------------------------------------------------- */

long long learn_unix_from_1601(unsigned long long secs1601) {
    const unsigned long long off = 11644473600ull;   /* 1601-01-01 -> 1970-01-01 */
    if (secs1601 <= off || secs1601 - off > 86400ull * LEARN_MAX_DAY) return 0;
    return (long long)(secs1601 - off);
}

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
