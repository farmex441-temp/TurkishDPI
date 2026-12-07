/*
 * TurkishDPI - per-network learning, the pure part (no Win32, no file I/O).
 *
 * smart.c is the Win32 shell around this: it finds the network (gateway MAC),
 * reads and writes the [net_<id>] section of TurkishDPI.ini and passes the
 * current day in. Everything that decides something lives here so that it
 * can be unit tested (tests/learn_test.c), also on Linux under sanitizers.
 * All arithmetic is integer: the same results with every compiler and FPU.
 *
 * Stored record, key e<N> of [net_<id>] (N = preset index, presets.h):
 *
 *     e<N> = trials,ok,ms,day,t100,o100[,fs]
 *
 *   trials  whole results, the v2.0.2 field: 1..20 once the preset was tried
 *           on this network (never 0 again, however old the results are)
 *   ok      whole successes, the v2.0.2 field: >= 1 once it ever worked here
 *   ms      smoothed TCP+TLS set-up time of its successes, 0 = not measured
 *   day     day of the latest result (days since 1970-01-01, UTC), 0 =
 *           unknown; never moved backwards (a clock set back leaves it alone)
 *   t100    results with their age weight, in 1/100 of a result (1..2000)
 *   o100    successes with their age weight, in 1/100 (0..t100)
 *   fs      (2.2, optional) day a verified fast start last counted as a
 *           success (learn_update_fast); written only when set, so a record
 *           without it keeps its six-field text
 *
 * trials/ok are the successes and failures of t100/o100, each rounded (half
 * a failure up, half a success down), kept >= 1 as "tried"/"worked" flags, so
 * v2.0.2 (which reads "%d,%d,%d") still sees a sane record. v2.0.x wrote
 * "trials,ok,ms": read with the same meaning (t100 = 100 * trials), taken as
 * today's, rewritten with all six fields when smart.c loads it. A stored
 * t100/o100 that does not match trials/ok (hand edits) is ignored and
 * rebuilt from trials/ok. A seventh field that is not a plain day, and any
 * field after the seventh, belong to a later version: such a value is not
 * rewritten on load. A value that is not a list of plain decimal numbers
 * reads as "never tried" and is left untouched in the file.
 *
 * Forgetting: every new result first multiplies the old weighted counts by
 * 0.95 (so about 20 results carry the record: t100 never passes 2000), and
 * the calendar halves them every LEARN_HALF_LIFE days without results. One
 * step never applies more than LEARN_MAX_STEP_AGE days of calendar ageing,
 * so a clock that jumps ahead cannot wipe the history in one go.
 */
#ifndef TURKISHDPI_LEARN_H
#define TURKISHDPI_LEARN_H
#include <stddef.h>
#include <wchar.h>

#define LEARN_MAX_TRIALS   20      /* weighted history bound (0.95 forgetting: t100 <= 2000) */
#define LEARN_HALF_LIFE    14      /* days after which an unrefreshed result weighs half */
/* Most days of calendar ageing applied in one step (and in a score): the
 * weight never drops below 0.5^(61/14) = 3197/65536 = 0.0488. 61, not 60:
 * the smallest cap at which a full history of failures (2000/100, the bound)
 * ages below one result (2000 * 0.0488 = 97.6 < 100; at 60: 102.5), so an
 * entirely stale failure record returns to "no evidence" (learn_class)
 * instead of staying "failed" until it is tried again. A full history of
 * successes keeps 0.98 of a result: one jump cannot erase it. */
#define LEARN_MAX_STEP_AGE 61
/* Wilson score below which a record that also carries at least one result's
 * weight of failures no longer counts as "worked" (learn_class): 0.01, i.e.
 * LEARN_TIER / 10. Numbers: one success aged to the cap scores 0.0465 and
 * 1 of 20 scores 0.019 (both above: real, if weak, evidence of working);
 * 20 successes followed by 300 failures over 100 days leave o100 = 5 of
 * t100 = 1554 in v2.2's first draft, 0.00014 (below: a dead preset). */
#define LEARN_SCORE_FLOOR  (LEARN_TIER / 10)
#define LEARN_MAX_MS       60000   /* a stored speed above this is damaged: clamped */
#define LEARN_DAY_NONE     0       /* "no day stored" (records of v2.0.x) */
#define LEARN_MAX_DAY      200000  /* year 2517; a larger day is damaged: ignored */
#define LEARN_SCORE_ONE    1000000 /* scores are integers in millionths */
#define LEARN_TIER         100000  /* reliability band treated as "equally reliable" (0.10) */
#define LEARN_MAX_NETWORKS 32      /* [net_*] sections kept in the ini */
#define LEARN_MAX_PRESETS  64      /* upper bound for n in the order functions */
#define LEARN_VALUE_CAP    64      /* wide chars, enough for any formatted record */
#define LEARN_ID_CAP       40      /* wide chars of a network id incl. the NUL */

typedef struct {
    int trials, ok, ms;
    int day;                       /* LEARN_DAY_NONE when unknown */
    int t100, o100;                /* 0, 0 with trials > 0: not known, rebuilt from trials/ok */
    int fast_day;                  /* day of the last counted fast-start success, 0 = none */
} learn_rec_t;

/* ---- one record ------------------------------------------------------- */

/* Parses a stored value into a safe record (counts in range, ok <= trials).
 * Returns 0 when the value is empty or not a record (*r = never tried; the
 * caller leaves such a key alone), 1 for a record, 2 for a record carrying a
 * later version's fields or a seventh field that is not a valid day (fs = 0;
 * not rewritten on load). */
int learn_parse(const wchar_t *s, learn_rec_t *r);

/* Canonical text "trials,ok,ms,day,t100,o100" (",fs" appended when fast_day
 * is set); "" for a never-tried record. Returns the length, or 0 with
 * out[0] = 0 when cap is too small. */
size_t learn_format(const learn_rec_t *r, wchar_t *out, size_t cap);

/* What smart.c does to a loaded record before comparing texts: exact counts
 * filled in, a missing day (v2.0.x) becomes today. A day after today (the
 * clock is behind) is kept as it is: it counts as age 0 until today passes
 * it, and the record is not rewritten for it. */
void learn_fix_loaded(learn_rec_t *r, int today);

/* Calendar ageing to today: successes and failures are each multiplied by
 * 0.5^(age / LEARN_HALF_LIFE) in 1/100 steps (so their ratio is kept and no
 * count grows), with age = today - day capped at LEARN_MAX_STEP_AGE (a day
 * after today: age 0). day becomes today only when today is later. trials/ok
 * keep their "tried"/"worked" meaning. */
void learn_age(learn_rec_t *r, int today);

/* Adds one result: ages the record to today, multiplies the old counts by
 * 0.95, counts the result, and on success blends avg_ms (> 0) in. */
void learn_update(learn_rec_t *r, int ok, int avg_ms, int today);

/* A verified fast start's success: counted (learn_update(r, 1, avg_ms,
 * today)) only when none was counted on this day yet, so the preset in use
 * is not pushed towards 100% by every resume and network change. Returns 1
 * when counted, 0 when skipped (record unchanged; also when today is not a
 * valid day). The day is kept in fast_day (the record's seventh field). */
int learn_update_fast(learn_rec_t *r, int avg_ms, int today);

/* "The provider changed its method" (3.0.0, plan 2.5 item 4; the decision is
 * ctl_method_changed): the record of the method that stopped working is cut
 * to about LEARN_REDUCE_T100 / 100 = 4 effective results, so the next few
 * results decide its place instead of its long history. In the module's own
 * terms: the record is first aged to today (learn_age: the calendar half-
 * life), then, when it weighs more than cap100 hundredths, both counts are
 * scaled by cap100 / t100 - successes rounded DOWN and failures to nearest,
 * as every ageing step does - so the success RATE is kept (up to rounding)
 * and only the weight shrinks; trials/ok follow (the "tried" / "worked"
 * flags stay); ms, day and fs are not changed (day only by the ageing). A
 * record already within cap100 (or never tried) is left exactly as it was.
 * The 0.95 forgetting of later results then works on the smaller weight:
 * t100 grows back towards 2000 by itself (x 0.95 + 100 per result).
 * Returns 1 when the record was reduced. cap100 is clamped to 1..2000. */
#define LEARN_REDUCE_T100 400
int learn_reduce(learn_rec_t *r, int cap100, int today);

/* Reliability: the Wilson lower bound (z = 1) of the success rate of the
 * counts aged to today, in millionths. With O, F, T = successes, failures,
 * results in 1/100: (O + 50 - sqrt(100 O F / T + 2500)) / (T + 100).
 * 0 = no success that still weighs (never tried, or only failures);
 * 1/1 = 0.50, 4/4 = 0.80, 20/20 = 0.95; always below LEARN_SCORE_ONE. */
long learn_score_q(const learn_rec_t *r, int today);
double learn_score(const learn_rec_t *r, int today);   /* the same / 1e6 */

/* 1 when the preset was ever tried on this network (ageing never resets it). */
int learn_known(const learn_rec_t *r, int today);

/* Evidence class of a record today (the order inside a tier, the incumbent,
 * learn_best):
 *   WORKED  a success that still weighs (o100 > 0) and either a score of at
 *           least LEARN_SCORE_FLOOR or, when successes were at least half
 *           of the results, less than one result's weight of failures (a
 *           faded success with nothing against it; a faded mostly-failing
 *           record is NONE, so idling never revives a dead preset);
 *   FAILED  at least one result's weight of failures and no success worth
 *           the floor;
 *   NONE    the rest: never tried, or everything faded below one result.
 * A success never moves a record to a later class (WORKED < NONE < FAILED). */
enum { LEARN_CLASS_WORKED = 0, LEARN_CLASS_NONE = 1, LEARN_CLASS_FAILED = 2 };
int learn_class(const learn_rec_t *r, int today);

/* ---- presets ------------------------------------------------------------ */

/* Best-first order of n (<= LEARN_MAX_PRESETS) presets:
 *  1. reliability tiers: the most reliable remaining preset (learn_score_q)
 *     and every preset within LEARN_TIER of it form one tier, which comes
 *     before the rest;
 *     A FAILED record (learn_class) ranks with score 0.
 *  2. inside a tier, WORKED presets with a measured speed come first, in
 *     speed groups: the fastest remaining one and every preset at most 25%
 *     slower (the fastest is not more than 20% faster) form a group; inside
 *     a group, index order;
 *  3. then the rest of the tier by class, each in the hand-tuned index
 *     order: WORKED without a measured speed, NONE, FAILED. So a new network
 *     gets the index order, and over the whole order no NONE preset comes
 *     before a WORKED one and no FAILED preset before any other.
 *  4. The incumbent (the preset in use, -1 = none) is moved to the front when
 *     it is WORKED, is in the first tier and no preset
 *     of the first tier is more than 20% faster than it. So a challenger
 *     takes the lead only by being more than 20% faster (or clearly more
 *     reliable), and the old leader gets it back only the same way: between
 *     the two margins nothing changes, whatever the noise.
 * n <= 0 does nothing; n above the bound is cut to it (order[] past it untouched). */
void learn_order(const learn_rec_t *recs, int n, int today, int incumbent, int *order);

/* First preset of learn_order if it is WORKED (learn_class), else -1. A
 * preset that keeps failing drops to -1 once its successes no longer reach
 * LEARN_SCORE_FLOOR; calendar ageing alone keeps a success when successes
 * were at least half of the results. */
int learn_best(const learn_rec_t *recs, int n, int today, int incumbent);

/* Number of presets learn_known reports. */
int learn_count_known(const learn_rec_t *recs, int n, int today);

/* ---- network sections --------------------------------------------------- */

/* Which [net_*] sections to delete so at most `cap` remain. used_day[i] is the
 * section's last-use day, keep[i] marks sections never dropped (the network
 * in use, net_unknown, a section stamped in this run). Lower days go first;
 * among equal days, earlier entries (as listed in the file). At most
 * max_drop are dropped (the oldest; < 0 = no limit). Sets drop[i] to 1 or 0,
 * returns the count. */
int learn_prune_pick(const int *used_day, const unsigned char *keep, int n, int cap, int max_drop,
                     unsigned char *drop);

/* Last-use day of a section for pruning, from its stored u (0 = missing) or,
 * for a v2.0.2 section without u, from app.c's bt= (the time of the last
 * block-page learning there; app.c writes it as seconds since 1601, so the
 * caller converts it with learn_unix_from_1601 first: bt_secs is Unix
 * seconds, 0 = missing). A u or bt after today (the clock is behind) counts
 * as today and is not rewritten (*stamp = 0): the day never moves backwards.
 * Without either, or with a damaged u, it is today and *stamp is set: the
 * caller writes u = today and does not drop the section in this run, so it
 * ages from the day pruning first saw it (a v2.0.2 section is never
 * "oldest" just for having no u). */
int learn_prune_day(int stored_u, long long bt_secs, int today, int *stamp);

/* ---- network id ---------------------------------------------------------- */

enum {
    LEARN_SRC_UNKNOWN = 0,  /* nothing found: "unknown" */
    LEARN_SRC_MAC,          /* default gateway's MAC (IPv4 ARP or IPv6 neighbour) */
    LEARN_SRC_PREV,         /* MAC not resolved now, same connection as before: last id */
    LEARN_SRC_GW,           /* MAC not resolved: IPv4 gateway address (v2.0 rule) */
    LEARN_SRC_IFACE         /* point-to-point default route (PPPoE, VPN): adapter */
};

typedef struct {
    int has_route;                  /* a default route exists */
    int gw_family;                  /* 0 on-link (no next hop), 4 or 6 */
    unsigned char gw_addr[16];      /* next hop (IPv4: first 4 bytes, network order) */
    unsigned int if_index;          /* interface of the route */
    unsigned long long conn;        /* creation time of the local address in use, 0 = unknown */
    int has_mac;                    /* next hop's MAC known */
    unsigned char mac[6];
    int has_guid;
    unsigned char if_guid[16];      /* the adapter's interface GUID (local only) */
} learn_net_t;

/* Remembered between two look-ups in one process (never stored). */
typedef struct {
    int valid;
    int used;                       /* already bridged one failed look-up */
    int gw_family;
    unsigned char gw_addr[16];
    unsigned int if_index;
    unsigned long long conn;
    wchar_t id[LEARN_ID_CAP];
} learn_net_memo_t;

/* The id of the network described by *n, written to out (LEARN_ID_CAP).
 * Returns a LEARN_SRC_* value. The memo (may be NULL) is set by every
 * MAC-based id. It stands in for a failed MAC look-up only once in a row and
 * only when gateway, adapter and the local address's creation time (non-zero)
 * are all unchanged: a reconnect, even to another network with the same
 * gateway address, re-creates the address. */
int learn_net_id(const learn_net_t *n, learn_net_memo_t *memo, wchar_t *out);

/* ---- the peek's cache (smart_network_peek, 3.0.0 K4) ----------------------
 * A peek costs a neighbour look-up of the gateway, which resolves
 * synchronously (seconds when the gateway does not answer). Its answer is
 * kept for the cheap route tuple it was computed for: the default route
 * (interface, next hop), the local source address and that address's
 * creation time (a reconnect re-creates it, even to another network with the
 * same gateway address) and the gateway's MAC as the neighbour table holds it
 * right now without asking the network (GetIpNetEntry2, Reachable or
 * Permanent only): two routers with the same address behind the same
 * address object differ there, so the cache only saves the blocking
 * resolution. A tuple without a route, with an unknown creation time (0) or
 * without such a MAC is never cached, and only a MAC-based answer
 * (LEARN_SRC_MAC) is stored: "unknown" and the fall-backs used when the MAC
 * could not be read for a moment (LEARN_SRC_PREV / _GW / _IFACE) are asked
 * again on the next peek. An entry is kept LEARN_PEEK_TTL_MS at most. app.c
 * drops the cache whenever it consumes the address-change event, on resume
 * and whenever the network is identified. */
#define LEARN_PEEK_TTL_MS 30000ull

typedef struct {
    int has_route;
    int family;                     /* of the next hop: 0 on-link, 4 or 6 */
    unsigned int if_index;
    unsigned char next_hop[16];     /* zero-filled past the family's length */
    int src_family;                 /* 4 or 6, 0 unknown */
    unsigned char src[16];
    unsigned long long stamp;       /* source address creation time, 0 unknown */
    int has_mac;                    /* the gateway's MAC from the neighbour table */
    unsigned char mac[6];
} learn_route_key_t;

typedef struct {
    int valid;
    unsigned long long at;          /* when it was stored (ms, monotonic) */
    learn_route_key_t key;
    wchar_t id[LEARN_ID_CAP];
} learn_peek_cache_t;

/* 1 when the two tuples name the same route, connection and gateway MAC */
int learn_route_key_eq(const learn_route_key_t *a, const learn_route_key_t *b);
/* 1 when an answer for k may be cached (route, creation time and MAC known) */
int learn_route_key_cacheable(const learn_route_key_t *k);
/* -1 miss (look up and learn_peek_put); 1 the cached id (copied to out, cap
 * >= 1). A miss when the key differs, the entry is older than
 * LEARN_PEEK_TTL_MS or the clock went back. */
int learn_peek_get(const learn_peek_cache_t *c, const learn_route_key_t *k, unsigned long long now, wchar_t *out,
                   size_t cap);
/* Stores the answer (src: LEARN_SRC_*) for k at now; anything but a MAC-based
 * id for a cacheable tuple drops the cache instead. */
void learn_peek_put(learn_peek_cache_t *c, const learn_route_key_t *k, int src, const wchar_t *id,
                    unsigned long long now);
void learn_peek_drop(learn_peek_cache_t *c);

/* ---- helpers ------------------------------------------------------------- */

/* Days since 1970-01-01 for a Unix time; values before 1970 give LEARN_DAY_NONE. */
int learn_day_from_unix(long long secs);
/* Unix seconds for seconds since 1601-01-01 (FILETIME / 10^7, the unit of
 * app.c's bt=); 0 ("missing") for anything not after 1970-01-01 or too
 * large to be a time. */
long long learn_unix_from_1601(unsigned long long secs1601);

/* One key/value of an ini section change; value NULL removes the key. */
typedef struct {
    const wchar_t *key;
    const wchar_t *value;
} learn_kv_t;

/* Merges changes into a section as GetPrivateProfileSection returns it
 * ("k=v\0k=v\0\0", len = characters before the final NUL, 0 = empty) and
 * writes the result for WritePrivateProfileSection: lines whose key (ASCII
 * case-insensitive, spaces around it ignored) is changed are replaced or
 * dropped, every other line is kept as is, new keys are appended. Returns
 * the characters written including both final NULs, 0 if cap is too small. */
size_t learn_section_merge(const wchar_t *sec, size_t len, const learn_kv_t *kv, int nkv,
                           wchar_t *out, size_t cap);

/* Value of one key in such a section block, copied to out (cap > 0). Returns
 * 1 when found (empty value possible), 0 otherwise (out = ""). */
int learn_section_get(const wchar_t *sec, size_t len, const wchar_t *key, wchar_t *out, size_t cap);

#endif
