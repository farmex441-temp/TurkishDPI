/*
 * TurkishDPI - unreachable built-in targets (3.0.0, plan section 2.5 item 5),
 * the pure part: no Win32, no clock, no file I/O (tests/reach_test.c, also on
 * Linux under sanitizers). app.c gathers the facts, passes the time in and
 * stores the text.
 *
 * WHY: a built-in target that no method can open - its addresses take no TCP
 * connection (an IP-level block or a dead server) - made every method "fail"
 * and kept the controller in partial mode with every record going down. Such
 * a target stops counting against methods, but only on strict evidence, and
 * never so that a site a method COULD open is hidden. Only an IP verdict is
 * such evidence: a name that "does not exist" is not (the clean resolver's
 * NXDOMAIN is plain UDP that an on-path ISP can forge, and two forged answers
 * would have hidden a target and, with every target out, left the running
 * method unverified); built-in targets are well-known sites, a name that
 * really died is fixed by a new list:
 *
 *   - the test (probe_reach_many) runs with the engine STOPPED and only when
 *     none of OUR probes connected to the site in the last REACH_QUIET_MS (a
 *     blocker's residual block after a filtered handshake must not read as an
 *     IP block; the user's own browser connections cannot be seen); it
 *     resolves the name with BOTH resolvers (the network's and the clean one)
 *     and tries a TCP connection to port 443 of EVERY real address either gave
 *     (bogus addresses and learned block pages left out for both); a control
 *     name proves the clean resolver and the link in the same round;
 *   - a verdict (reach_classify): OPEN (a connection was accepted), IP (every
 *     address refused or timed out while the control name connected), NAME
 *     (no resolver gave an address, the clean resolver's own answer was an
 *     NXDOMAIN / NODATA - a time-out or SERVFAIL is not - and it resolved the
 *     control name in the same round: information for the log only, it never
 *     moves a target toward OUT), NONE (inconclusive: nothing changes);
 *   - honest limits: app.c runs the test only beside the block-page learning
 *     (the one moment the engine is stopped anyway) and only when a target's
 *     test is due. The learning runs when its result is older than 24 h (an
 *     empty result: 1 h) and only at a scan's start, so "about once a day per
 *     network" means at the first scan after that age - a day or more on a
 *     network where nothing blocks DNS, and never while no scan runs. Two
 *     agreeing verdicts therefore take at least two such scans, and the 1 h /
 *     6 h re-checks below are lower bounds, not a schedule. The test has a
 *     budget of 3.5 s from its own start (TCP connections 2.5 s): when a
 *     target is due it can add up to about 3.5 s to that scan's start (the
 *     engine is already off for the learning); a target whose test did not
 *     finish in the budget is left as it was. A block that injects RST on a
 *     SYN with the engine off can read as IP although a method would open the
 *     site - any probe round that opens it brings it back at once; the 60 s
 *     rule sees only our own probes;
 *   - the IP verdict must come out twice, at least REACH_PAIR_MIN_S (10 min)
 *     apart (and at most REACH_PAIR_MAX_S, else the pair starts over) before
 *     the target is OUT; a NAME verdict in between drops the pair (flapping
 *     never accumulates);
 *   - OUT is not a fixed exclusion: re-checks are due 1 h, 6 h, 24 h after
 *     marking, then every 3 days (reach_delay); an OPEN verdict, or ANY probe
 *     round in which the target opens (reach_seen), makes it count again at
 *     once;
 *   - an OUT target neither helps nor hurts a method (reach_score): a round
 *     that opens it counts it as opened; a round that does not is neutral;
 *   - when every built-in target is OUT the required set is empty: "nothing
 *     to verify" - the caller records nothing for any method (reach_score
 *     reports required = 0);
 *   - nothing here chooses a method: a verdict only changes what a target
 *     counts for. (DNS redirection without packet tricks is not a preset
 *     here at all; diagnosis never selects one.)
 *   - only the built-in targets are tracked; the user's sites (Sitelerim)
 *     never decide and never enter this state.
 *
 * Time: wall-clock Unix seconds passed in by the caller (the state is
 * stored). The state never goes backwards: hw is the latest time it saw; a
 * clock behind hw by at most REACH_BEHIND_MAX_S counts as hw (no progress, no
 * pair, no re-check falls due early); behind by more, the state is forgotten
 * (the target counts again: the safe direction) and starts from the new time.
 * Counters saturate; times are clamped to 0..REACH_TIME_MAX.
 *
 * Stored per network in [net_<id>] of the ini, key ur (reach_format_list):
 *
 *     ur = host,state,kind,suspect,first,since,next,rechecks[;host,...]
 *
 * hw is not stored (it would change the text on every probe round); on
 * reading it is rebuilt from the stored times (the latest of first, since and
 * the last re-check, next - reach_delay(rechecks)). A ninth number (written
 * by the first 3.0.0 builds) is read as hw.
 * only for built-in targets not in the default state (counting, not
 * suspect); the key is removed when every target is in it. host: the
 * built-in target's normalised name (never a user site's name); state 0 OK,
 * 1 PENDING, 2 OUT; kind 0 none, 1 IP (2 NAME was written by earlier 3.0.0
 * builds: such a PENDING / OUT entry is not valid and is dropped - the
 * target counts); suspect 0/1; first, since,
 * next: Unix seconds (0 = none); rechecks: re-checks done while OUT.
 * A version that does not know the key ignores it; an entry this version
 * cannot read is dropped (the target counts: the safe default); fields after
 * the eighth number are ignored.
 */
#ifndef TURKISHDPI_REACH_H
#define TURKISHDPI_REACH_H
#include <stddef.h>
#include <wchar.h>

#define REACH_MAX          8                 /* tracked targets (PROBE_MAX_HOSTS) */
#define REACH_HOST_CAP     128               /* a stored host name with its NUL (CTL_HOST_CAP) */
#define REACH_PAIR_MIN_S   600LL             /* two agreeing verdicts at least 10 min apart */
#define REACH_PAIR_MAX_S   (7LL * 86400LL)   /* ... and at most 7 days, else the pair starts over */
#define REACH_QUIET_MS     60000ULL          /* no connection to the site in the last 60 s */
#define REACH_BEHIND_MAX_S 86400LL           /* clock behind the state by more: state forgotten */
#define REACH_RECHECK_CAP  1000              /* re-checks counted at most */
#define REACH_TIME_MAX     253402300799LL    /* 9999-12-31 23:59:59 UTC */
#define REACH_TEXT_CAP     (REACH_MAX * (REACH_HOST_CAP + 8 * 13) + 1)   /* the ur= value (also a 9-field one) */

enum { REACH_OK = 0, REACH_PENDING = 1, REACH_OUT = 2 };              /* reach_t.state */
/* reach_t.kind: PENDING and OUT are always REACH_K_IP; REACH_K_NAME only
 * names the stored value of earlier 3.0.0 builds (read as not valid) */
enum { REACH_K_NONE = 0, REACH_K_IP = 1, REACH_K_NAME = 2 };
enum { REACH_V_NONE = 0, REACH_V_OPEN, REACH_V_IP, REACH_V_NAME };   /* a test's verdict */

/* What a call changed (for the EV line); REACH_EV_NONE = nothing worth a line. */
enum {
    REACH_EV_NONE = 0,
    REACH_EV_PENDING,    /* a first unreachable verdict (or the pair started over) */
    REACH_EV_OUT,        /* the second agreeing verdict: the target no longer counts */
    REACH_EV_RECHECK,    /* a re-check of an OUT target: still unreachable */
    REACH_EV_BACK,       /* an OUT target counts again (it opened, or connected) */
    REACH_EV_CLEARED,    /* a pending verdict was dropped (it opened, or connected) */
    REACH_EV_CLOCK       /* the clock went back by more than a day: state forgotten */
};

typedef struct {
    int state;            /* REACH_OK / REACH_PENDING / REACH_OUT                     */
    int kind;             /* REACH_K_IP with PENDING and OUT, else 0                    */
    int suspect;          /* OK: failed in a probe round since it last opened / tested */
    long long first;      /* PENDING: time of the first verdict of the pair            */
    long long since;      /* OUT: time it was marked unreachable                        */
    long long next;       /* OUT: earliest time of the next re-check                    */
    int rechecks;         /* OUT: re-checks done (saturates at REACH_RECHECK_CAP)       */
    long long hw;         /* latest time this state has seen (never moves back)         */
} reach_t;

/* What one test found about one target (probe_reach_many fills it; probe.h
 * names it by its tag only, so files that include probe.h - ui.c has a
 * reach_t of its own - do not see this header). */
typedef struct reach_facts {
    int complete;    /* every step ran to its end (not cut by a deadline / cancel)       */
    int sys_n;       /* A records from the network's resolver (0 none or the query failed) */
    int sys_real;    /* of which neither a learned block page nor a bogus address        */
    int clean_n;     /* A records from the clean resolver                                 */
    int clean_nx;    /* the clean resolver's own answer: NXDOMAIN or NODATA (not a time-out) */
    int naddr;       /* distinct real addresses a TCP connection to 443 was tried on      */
    int tcp_ok;      /* of which accepted it                                              */
    int ctl_clean;   /* the clean resolver resolved the control name in this round        */
    int ctl_tcp;     /* a TCP connection to the control name's address worked this round  */
    int finished;    /* the test of this target ran to its end (not stopped at the budget):
                      * an unfinished one is not applied at all - the target stays as it was */
} reach_facts_t;

/* The default state: counts, not suspect, nothing seen. */
void reach_init(reach_t *r);

/* The verdict of one test (rules above; first match wins):
 *   not complete                                   -> NONE
 *   a connection was accepted                      -> OPEN
 *   no A record from either resolver               -> NAME if clean_nx and ctl_clean,
 *                                                     else NONE (NAME is information
 *                                                     only: see reach_verdict)
 *   real addresses tried, none accepted            -> IP if ctl_tcp, else NONE
 *   otherwise (only forged / no usable address)    -> NONE */
int reach_classify(const reach_facts_t *f);

/* A probe round's result for this target (any method, or without the
 * engine). opened: back to OK at once (BACK from OUT, CLEARED from PENDING);
 * not opened: an OK target becomes suspect. Returns REACH_EV_*. */
int reach_seen(reach_t *r, int opened, long long now);

/* A test's verdict (REACH_V_*). NONE changes nothing; OPEN: back to OK, not
 * suspect; IP: OK -> PENDING; PENDING at least REACH_PAIR_MIN_S after the
 * first (and within REACH_PAIR_MAX_S) -> OUT, too old -> PENDING anew, too
 * early -> unchanged; OUT -> a re-check: rechecks + 1, next = now +
 * reach_delay(rechecks). NAME never moves a target toward OUT (a forged
 * NXDOMAIN): on PENDING the pair is dropped (OK, suspect: CLEARED), on OK and
 * OUT nothing changes (an OUT target's re-check stays due). Returns
 * REACH_EV_*. */
int reach_verdict(reach_t *r, int verdict, long long now);

/* 1 when a test is due: OK and suspect; PENDING and REACH_PAIR_MIN_S since
 * the first verdict; OUT and its re-check time reached. */
int reach_due(const reach_t *r, long long now);

/* The 60 s rule on the caller's monotonic clock (ms): 1 when no connection
 * to the site was made in the last REACH_QUIET_MS. last_ms 0 = none known. */
int reach_quiet(unsigned long long last_ms, unsigned long long now_ms);

/* Seconds from a check of an OUT target to the next one, after `done`
 * re-checks: 0 -> 1 h (the first re-check after marking), 1 -> 6 h,
 * 2 -> 24 h, more -> 3 days. */
long long reach_delay(int done);

/* 1 when the target counts toward a method's score (not OUT). */
int reach_counts(const reach_t *r);

/* What a probe round of n targets is worth (opened[i] 1/0):
 *   *required = targets that count (OK / PENDING) or opened (a target that
 *               opens always counts);
 *   required == 0           -> n  (nothing to verify: no target can say a
 *                                  method failed; the caller records nothing)
 *   no counting target open -> 0  (nothing opened: the preset or the link?)
 *   else                    -> the opened ones + the OUT ones that did not
 *                              open (neutral), i.e. n means "every target
 *                              that counts opened".
 * n is clamped to 0..REACH_MAX. required may be NULL. */
int reach_score(const int *opened, const reach_t *r, int n, int *required);

/* The ur= text for n targets (hosts[i] with r[i]): only entries not in the
 * default state, ';'-separated; "" when none. Returns the length, or 0 with
 * out[0] = 0 when cap is too small (REACH_TEXT_CAP always fits). Host names
 * that are not plain [a-z0-9.-] names are skipped. */
size_t reach_format_list(const wchar_t *const *hosts, const reach_t *r, int n, wchar_t *out, size_t cap);

/* Reads an ur= text: r[i] gets the entry naming hosts[i] (ASCII case-
 * insensitive), the default state when there is none or it is not valid.
 * Returns how many targets got a stored state. s may be NULL. */
int reach_parse_list(const wchar_t *s, const wchar_t *const *hosts, int n, reach_t *r);

/* stable short names for the log */
const char *reach_ev_code(int ev);
const char *reach_v_code(int verdict);
const char *reach_kind_code(int kind);

#endif
