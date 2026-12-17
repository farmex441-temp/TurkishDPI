/*
 * TurkishDPI - the "managed network" gate: what the controller does with the
 * network-kind verdicts (netkind.h). Pure: no Win32, no globals; app.c runs
 * the probes and acts (tests/netgate_test.c).
 *
 * When a verdict is collected (app.c): only after a failure - a confirmed
 * control-site failure (start prelude, network change, a trial with the link
 * down), a site test whose control check failed or whose site was refused
 * with a certificate error - and, while the managed state holds, for its
 * re-checks. Never on the healthy path, never periodically while all works.
 *
 * The rules (netgate_result; n_ok = control sites that answered):
 *  - UNKNOWN never changes a visible state.
 *  - A first MANAGED_* verdict changes nothing visible: CONFIRM - the caller
 *    stops the engine, waits NETGATE_CONFIRM_WAIT_MS (interruptible; a
 *    network change cancels it) and runs a confirmation (confirming = 1).
 *    Only a confirmation with the SAME managed kind enters the managed state
 *    (ENTER). A confirmation that disagrees (another kind, OPEN, UNKNOWN,
 *    ...) ends the attempt (NONE / NOTE): no loop of confirmations.
 *  - Managed state, kind MANAGED_INTERCEPT (strong evidence): re-checked
 *    every NETGATE_RECHECK_INTERCEPT_MS and on a network event; left only
 *    after a run that gives OPEN with at least NETGATE_LEAVE_MIN_OK control
 *    sites answering (LEAVE: a normal start follows); anything else STAY.
 *  - Managed state, kind MANAGED_PROXY (weaker: a home line whose WAN just
 *    dropped while a leftover remote proxy is set looks the same):
 *    re-checked every NETGATE_RECHECK_PROXY_MS and on every network event,
 *    left on the first run that is not MANAGED_PROXY: OPEN / LOCAL_AV ->
 *    LEAVE (normal start), UNKNOWN -> LEAVE_OFFLINE (the normal offline
 *    path, which waits for the connection), CAPTIVE / CLOCK -> NOTE.
 *  - In the managed state a run with the OTHER managed kind stays managed
 *    and takes that kind over (two managed runs in a row).
 *  - CAPTIVE / CLOCK: NOTE (the caller shows the offline state with that
 *    note; netkind_allowed: engine and proxy repair allowed, no search, no
 *    records). The note is cleared by the next working control check
 *    (netgate_link_ok) or an OPEN / LOCAL_AV verdict.
 *  - The user's override ("Yine de çalıştır", per network): every managed
 *    verdict is OVERRIDDEN - logged, no confirmation, no state.
 *  - Confirmation gap (S5, netgate_gap / netgate_confirmed): a confirmation
 *    stops the running engine for 20 s. After a COMPLETED confirmation that
 *    came out conclusively not managed (OPEN or LOCAL_AV; an UNKNOWN or the
 *    other managed kind opens no gap, so a borderline real managed network
 *    is not held off), a new first managed verdict within
 *    NETGATE_CONFIRM_GAP_MS on the same network is DEFERRED - noted (EV line),
 *    no stop, the engine keeps running - but only while an engine runs (with
 *    none running a confirmation costs nothing and is never deferred). A
 *    cancelled confirmation (a click, a network change) and an ENTER do not
 *    open the gap: on a real school network a click during the 20 s wait must
 *    not leave protection running for 10 minutes. Re-checks of the managed
 *    state and confirmation runs are never deferred.
 * A different network id resets everything (netgate_net).
 */
#ifndef TURKISHDPI_NETGATE_H
#define TURKISHDPI_NETGATE_H
#include <stddef.h>
#include <wchar.h>
#include "netkind.h"

#define NETGATE_NET_LEN 40                                /* >= LEARN_ID_CAP (asserted in app.c) */
#define NETGATE_CONFIRM_WAIT_MS 20000u                    /* the watchdog's re-check wait */
#define NETGATE_RECHECK_INTERCEPT_MS (30ul * 60ul * 1000ul)
#define NETGATE_RECHECK_PROXY_MS (2ul * 60ul * 1000ul)
#define NETGATE_LEAVE_MIN_OK 2
#define NETGATE_CONFIRM_GAP_MS 600000ull                  /* 10 min between confirmation stops */

enum { NG_IDLE = 0, NG_PENDING, NG_MANAGED };

typedef struct {
    wchar_t net[NETGATE_NET_LEN];   /* the network the state belongs to ("" none yet) */
    int phase;                      /* NG_*                                          */
    int kind;                       /* netkind_t: the pending / managed kind          */
    int note;                       /* NET_CAPTIVE / NET_CLOCK shown, else NET_UNKNOWN */
    int override_on;                /* the user's "Yine de çalıştır" on this network   */
    int run;                        /* verdicts on this network so far (log only)     */
    int stop_valid;                 /* stop_at holds a completed confirmation          */
    unsigned long long stop_at;     /* its time (ms, monotonic): netgate_gap           */
} netgate_t;

typedef enum {
    NG_ACT_NONE,           /* nothing visible changes                                  */
    NG_ACT_CONFIRM,        /* first managed verdict: confirmation run, engine stopped  */
    NG_ACT_ENTER,          /* two agreeing runs: the managed state                     */
    NG_ACT_STAY,           /* managed, and stays so                                    */
    NG_ACT_LEAVE,          /* managed state left: a normal start follows               */
    NG_ACT_LEAVE_OFFLINE,  /* managed state left: the normal offline path              */
    NG_ACT_NOTE,           /* captive / clock: show g->note                            */
    NG_ACT_OVERRIDDEN,     /* a managed verdict, but the user's override is on         */
    NG_ACT_DEFERRED        /* a first managed verdict inside the confirmation gap:
                            * noted, the engine keeps running (netgate_gap)          */
} netgate_act_t;

void netgate_reset(netgate_t *g);
/* The state's network. A different id than the stored one resets the state
 * (returns 0); the same id (or none stored yet) keeps it (returns 1). The
 * override flag the caller read for this network is added (OR): on the same
 * network an override already held in memory is never cleared (its ini
 * write may have failed, or it is kept in memory only on purpose). */
int netgate_net(netgate_t *g, const wchar_t *net, int override_on);
/* One verdict (cancelled runs are never passed in). confirming: this is the
 * confirmation run after NG_ACT_CONFIRM. n_ok: control sites that answered. */
netgate_act_t netgate_result(netgate_t *g, int kind, int n_ok, int confirming);
/* The confirmation gap, applied to netgate_result's action for a run that is
 * not a confirmation: NG_ACT_CONFIRM becomes NG_ACT_DEFERRED (the pending
 * verdict is dropped, phase idle) when an engine runs and the last completed
 * confirmation on this network was less than NETGATE_CONFIRM_GAP_MS ago (a
 * clock behind the stamp counts as inside). Any other action is returned
 * unchanged. now_ms: a monotonic clock. */
netgate_act_t netgate_gap(netgate_t *g, netgate_act_t a, int engine_running, unsigned long long now_ms);
/* A confirmation run completed with action a and verdict kind (never for a
 * cancelled one): a conclusive non-managed verdict (NET_OPEN,
 * NET_INTERCEPT_LOCAL_AV) starts the gap at now_ms; NG_ACT_ENTER clears it;
 * anything else (UNKNOWN, the other managed kind, captive / clock) leaves it
 * as it was. */
void netgate_confirmed(netgate_t *g, netgate_act_t a, int kind, unsigned long long now_ms);
/* What the controller may do now (NK_ALLOW_* bits). */
unsigned netgate_allowed(const netgate_t *g);
/* 1 while the managed state holds (and no override). */
int netgate_managed(const netgate_t *g);
/* Re-check interval of the managed state in ms, 0 when not managed. */
unsigned long netgate_recheck_ms(const netgate_t *g);
/* A control check worked: a captive / clock note is over. */
void netgate_link_ok(netgate_t *g);
/* The confirmation (its wait or its run) was cancelled - a command, exit or
 * a network change came: the pending verdict is dropped, nothing shown. */
void netgate_cancel(netgate_t *g);
/* "Yine de çalıştır": the managed state ends and is skipped from now on. */
void netgate_override(netgate_t *g);
const char *netgate_act_code(netgate_act_t a);   /* stable short name for the log */

/* Proxy facts are the elevated process's HKCU: unless the process user is
 * provably the interactive shell user (same_user == 1) they are not the
 * logged-in user's settings and are treated as absent (MANAGED_PROXY then
 * cannot fire; the proxy hints neither). */
void netgate_scrub_proxy(netkind_facts_t *f, int same_user);
/* The diagnostic report's issuer groups (report_site_t.issuer_group): an id
 * of 0 (no certificate seen) gives 0; equal non-zero ids get the same number
 * 1, 2, ... in order of first appearance. The ids (hashes) themselves never
 * leave memory. n >= 0; groups has n slots. */
void netgate_issuer_groups(const unsigned long long *ids, int n, int *groups);
/* Control sites that answered (https == DIAG_HTTPS_OK). */
int netgate_ok_count(const netkind_facts_t *f);

/*
 * M1, the encrypted-DNS measurement (dohm.h, docs/design/D1-SIFRELI-DNS.md
 * 4.2). m1_allowed: the gate allows its DoH contacts only in the plain state:
 * phase NG_IDLE (never pending, never managed), no override, no captive /
 * clock note. (netgate_allowed cannot be used: it allows everything while
 * pending, overridden or for every non-managed kind.)
 * m1_parental: 1 when the network-kind run kept for this network (valid) said
 * NET_INTERCEPT_LOCAL_AV and a control site's root names a parental-control /
 * filtering vendor (qustodio, netnanny, adguard): the household's own filter,
 * M1 makes no DoH contact there. f may be NULL when !valid.
 */
int m1_allowed(const netgate_t *g);
int m1_parental(int valid, int kind, const netkind_facts_t *f);

#endif
