/*
 * TurkishDPI - per-network learning, the pure part (no Win32, no file I/O).
 *
 * smart.c is the Win32 shell around this: it finds the network (gateway MAC),
 * reads and writes the [net_<id>] section of TurkishDPI.ini and passes the
 * current day in. Everything that decides something lives here so that it
 * can be unit tested (tests/learn_test.c), also on Linux under sanitizers.
 *
 * Stored record, key e<N> of [net_<id>] (N = preset index, presets.h):
 *
 *     e<N> = trials,ok,ms,day
 *
 *   trials  results recorded for the preset on this network (0..20)
 *   ok      how many of them opened every target (0..trials)
 *   ms      smoothed TCP+TLS set-up time of its successes, 0 = not measured
 *   day     day of the last result (days since 1970-01-01, UTC)
 *
 * v2.0.x wrote "trials,ok,ms" (no day). Such a record is read with the same
 * meaning and taken as being from today; it is rewritten with a day on the
 * next write (smart.c upgrades the current network's records when it loads
 * them, once). Fields after the fourth are ignored (room for later versions);
 * a value that is not a list of plain decimal numbers is a damaged record
 * and reads as "never tried".
 */
#ifndef TURKISHDPI_LEARN_H
#define TURKISHDPI_LEARN_H
#include <stddef.h>
#include <wchar.h>

#define LEARN_MAX_TRIALS   20      /* history cap: reaching it halves both counts */
#define LEARN_HALF_LIFE    14      /* days after which an unrefreshed result weighs half */
#define LEARN_MAX_MS       60000   /* a stored speed above this is damaged: clamped */
#define LEARN_DAY_NONE     0       /* "no day stored" (records of v2.0.x) */
#define LEARN_MAX_DAY      200000  /* year 2517; a larger day is damaged: ignored */
#define LEARN_TIER         0.10    /* reliability band treated as "equally reliable" */
#define LEARN_MAX_NETWORKS 32      /* [net_*] sections kept in the ini */
#define LEARN_MAX_PRESETS  64      /* upper bound for n in the order functions */
#define LEARN_VALUE_CAP    48      /* wide chars, enough for any formatted record */
#define LEARN_ID_CAP       40      /* wide chars of a network id incl. the NUL */

typedef struct {
    int trials, ok, ms;
    int day;                       /* LEARN_DAY_NONE when unknown */
} learn_rec_t;

/* ---- one record ------------------------------------------------------- */

/* Parses a stored value. Always leaves a safe record in *r (counts in range,
 * ok <= trials, no overflow). Returns 1 when the value held a record, 0 when
 * it was empty or damaged (then *r is "never tried"). */
int learn_parse(const wchar_t *s, learn_rec_t *r);

/* Canonical text of a record: "trials,ok,ms,day" (no day field when day is
 * LEARN_DAY_NONE). A record without trials formats as "" (the key can go).
 * Returns the length, or 0 with out[0] = 0 when cap is too small. */
size_t learn_format(const learn_rec_t *r, wchar_t *out, size_t cap);

/* Brings an old record to today: counts multiplied by
 * 0.5^(age / LEARN_HALF_LIFE) and rounded, day set to today (a record without
 * a day or from the future is taken as today's). */
void learn_age(learn_rec_t *r, int today);

/* Adds one result: ages the record to today, halves the counts if the cap is
 * reached, counts the trial, and on success blends avg_ms (> 0) into ms. */
void learn_update(learn_rec_t *r, int ok, int avg_ms, int today);

/* Reliability as used for the order: (ok + 1) / (trials + 2) with the counts
 * aged to today (not rounded). 0.5 = nothing known; always in (0, 1). */
double learn_score(const learn_rec_t *r, int today);

/* 1 when the record still holds at least half a trial after ageing. */
int learn_known(const learn_rec_t *r, int today);

/* ---- presets ------------------------------------------------------------ */

/* Best-first order of n (<= LEARN_MAX_PRESETS) presets:
 *  1. reliability tiers: the most reliable remaining preset and every preset
 *     within LEARN_TIER of it form one tier, which comes before the rest;
 *  2. inside a tier, presets with a measured speed first, in speed groups:
 *     the fastest remaining one and every preset at most 25% slower (i.e. the
 *     fastest is not more than 20% faster, the rule of auto_scan) form a
 *     group, which comes before the slower ones;
 *  3. inside a group, and for unmeasured presets, the hand-tuned index order.
 * n <= 0 does nothing; n above the bound is cut to it (order[] past it untouched). */
void learn_order(const learn_rec_t *recs, int n, int today, int *order);

/* First preset of learn_order if it has at least one (aged) success, else -1. */
int learn_best(const learn_rec_t *recs, int n, int today);

/* Number of presets learn_known reports. */
int learn_count_known(const learn_rec_t *recs, int n, int today);

/* ---- network sections --------------------------------------------------- */

/* Which [net_*] sections to delete so at most `cap` remain. used_day[i] is the
 * section's last-use day (LEARN_DAY_NONE = unknown: oldest), current[i] marks
 * the network in use (never dropped). Among equal days, earlier entries (as
 * listed in the file) go first. Sets drop[i] to 1 or 0, returns the count. */
int learn_prune_pick(const int *used_day, const unsigned char *current, int n, int cap,
                     unsigned char *drop);

/* ---- network id ---------------------------------------------------------- */

enum {
    LEARN_SRC_UNKNOWN = 0,  /* nothing found: "unknown" */
    LEARN_SRC_MAC,          /* default gateway's MAC (IPv4 ARP or IPv6 neighbour) */
    LEARN_SRC_PREV,         /* MAC not resolved now, same gateway as before: last id */
    LEARN_SRC_GW,           /* MAC not resolved: IPv4 gateway address (v2.0 rule) */
    LEARN_SRC_IFACE         /* point-to-point default route (PPPoE, VPN): adapter */
};

typedef struct {
    int has_route;                  /* a default route exists */
    int gw_family;                  /* 0 on-link (no next hop), 4 or 6 */
    unsigned char gw_addr[16];      /* next hop (IPv4: first 4 bytes, network order) */
    unsigned int if_index;          /* interface of the route */
    int has_mac;                    /* next hop's MAC known */
    unsigned char mac[6];
    int has_guid;
    unsigned char if_guid[16];      /* the adapter's interface GUID (local only) */
} learn_net_t;

/* Remembered between two look-ups in one process (never stored). */
typedef struct {
    int valid;
    int gw_family;
    unsigned char gw_addr[16];
    unsigned int if_index;
    wchar_t id[LEARN_ID_CAP];
} learn_net_memo_t;

/* The id of the network described by *n, written to out (LEARN_ID_CAP).
 * Returns a LEARN_SRC_* value. The memo (may be NULL) is updated after every
 * MAC-based id and used when the MAC cannot be resolved right now. */
int learn_net_id(const learn_net_t *n, learn_net_memo_t *memo, wchar_t *out);

/* ---- helpers ------------------------------------------------------------- */

/* Days since 1970-01-01 for a Unix time; values before 1970 give LEARN_DAY_NONE. */
int learn_day_from_unix(long long secs);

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
