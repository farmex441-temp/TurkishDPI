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
 *     e<N> = trials,ok,ms,day,t100,o100
 *
 *   trials  whole results, the v2.0.2 field: 1..20 once the preset was tried
 *           on this network (never 0 again, however old the results are)
 *   ok      whole successes, the v2.0.2 field: >= 1 once it ever worked here
 *   ms      smoothed TCP+TLS set-up time of its successes, 0 = not measured
 *   day     day of the last result (days since 1970-01-01, UTC), 0 = unknown
 *   t100    results with their age weight, in 1/100 of a result (1..2000)
 *   o100    successes with their age weight, in 1/100 (0..t100)
 *
 * trials/ok are the successes and failures of t100/o100, each rounded (half
 * a failure up, half a success down), kept >= 1 as "tried"/"worked" flags, so
 * v2.0.2 (which reads "%d,%d,%d") still sees a sane record. v2.0.x wrote
 * "trials,ok,ms": read with the same meaning (t100 = 100 * trials), taken as
 * today's, rewritten with all six fields when smart.c loads it. A stored
 * t100/o100 that does not match trials/ok (hand edits) is ignored and
 * rebuilt from trials/ok. Fields after the sixth are kept: such a value is
 * not rewritten on load. A value that is not a list of plain decimal numbers
 * reads as "never tried" and is left untouched in the file.
 */
#ifndef TURKISHDPI_LEARN_H
#define TURKISHDPI_LEARN_H
#include <stddef.h>
#include <wchar.h>

#define LEARN_MAX_TRIALS   20      /* history cap: over it both counts are halved */
#define LEARN_HALF_LIFE    14      /* days after which an unrefreshed result weighs half */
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
} learn_rec_t;

/* ---- one record ------------------------------------------------------- */

/* Parses a stored value into a safe record (counts in range, ok <= trials).
 * Returns 0 when the value is empty or not a record (*r = never tried; the
 * caller leaves such a key alone), 1 for a record, 2 for a record with
 * fields after the sixth (a later version's: not rewritten on load). */
int learn_parse(const wchar_t *s, learn_rec_t *r);

/* Canonical text "trials,ok,ms,day,t100,o100"; "" for a never-tried record.
 * Returns the length, or 0 with out[0] = 0 when cap is too small. */
size_t learn_format(const learn_rec_t *r, wchar_t *out, size_t cap);

/* What smart.c does to a loaded record before comparing texts: exact counts
 * filled in, and a missing day or one after today (clock was set back)
 * becomes today, so the record ages normally from now on. */
void learn_fix_loaded(learn_rec_t *r, int today);

/* Brings a record to today: successes and failures are each multiplied by
 * 0.5^(age / LEARN_HALF_LIFE) in 1/100 steps (so their ratio is kept and no
 * count grows), day set to today. trials/ok keep their "tried"/"worked"
 * meaning. */
void learn_age(learn_rec_t *r, int today);

/* Adds one result: ages the record to today, halves both counts when the cap
 * would be passed, counts the trial, and on success blends avg_ms (> 0) in. */
void learn_update(learn_rec_t *r, int ok, int avg_ms, int today);

/* Reliability (o + 1) / (t + 2) of the counts aged to today, in millionths.
 * LEARN_SCORE_ONE / 2 = nothing known; always in (0, LEARN_SCORE_ONE). */
long learn_score_q(const learn_rec_t *r, int today);
double learn_score(const learn_rec_t *r, int today);   /* the same / 1e6 */

/* 1 when the preset was ever tried on this network (ageing never resets it). */
int learn_known(const learn_rec_t *r, int today);

/* ---- presets ------------------------------------------------------------ */

/* Best-first order of n (<= LEARN_MAX_PRESETS) presets:
 *  1. reliability tiers: the most reliable remaining preset and every preset
 *     within LEARN_TIER of it form one tier, which comes before the rest;
 *  2. inside a tier, presets that ever worked and have a measured speed come
 *     first, in speed groups: the fastest remaining one and every preset at
 *     most 25% slower (the fastest is not more than 20% faster) form a group;
 *  3. inside a group, and for the rest of the tier, the hand-tuned index order.
 *  4. The incumbent (the preset in use, -1 = none) is moved to the front when
 *     it ever worked, is in the first tier and no preset of the first tier is
 *     more than 20% faster than it. So a challenger takes the lead only by
 *     being more than 20% faster (or clearly more reliable), and the old
 *     leader gets it back only the same way: between the two margins nothing
 *     changes, whatever the noise.
 * n <= 0 does nothing; n above the bound is cut to it (order[] past it untouched). */
void learn_order(const learn_rec_t *recs, int n, int today, int incumbent, int *order);

/* First preset of learn_order if it ever worked on this network, else -1.
 * Ageing alone never turns a result into -1. */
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
 * seconds, 0 = missing). Without either, or with a damaged
 * or future u, it is today and *stamp is set: the caller writes u = today and
 * does not drop the section in this run, so it ages from the day pruning
 * first saw it (a v2.0.2 section is never "oldest" just for having no u). */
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
