/*
 * TurkishDPI - controller rules (watchdog, partial mode, scan trials, crash
 * restart, target lists), kept pure so they can be unit tested
 * (tests/ctlrules_test.c). No Win32 and no globals here: the controller
 * (app.c) and config.c gather the inputs and act.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_CTLRULES_H
#define TURKISHDPI_CTLRULES_H
#include <wchar.h>

/* ---------- health check verdict (watchdog, network change) ---------- */
/*
 * Partial mode ("Kısmen aktif" / "Çalışan profil bulunamadı"): the state was
 * entered with last_score of nreq built-in targets open.
 *   - every built-in target opens now          -> FULL: back to "active"
 *   - fewer open than last_score               -> FAIL: worse, the second
 *                                                 strike and a rescan follow
 *   - more than last_score (not all)           -> OK, the streak restarts
 *   - the same as last_score                   -> "not better": streak + 1;
 *     STALE (rescan) once the streak reaches CTL_PARTIAL_STREAK << min(rescans, 4)
 *     (3, 6, 12, 24, 48 checks: a network where no preset works is not
 *     rescanned - ten trials, ten records - every half hour for ever)
 *   - and whatever the streak, STALE once since_s >= CTL_PARTIAL_MAX_S.
 * The threshold is never 0: at last_score 0 a round with nothing open is
 * "not better", never "healthy" for good.
 * Outside partial mode: OK when every built-in target opens, else FAIL.
 * nreq < 1 counts as 1. streak_out: the streak after this check (0 unless
 * the verdict is OK in partial mode with an equal score).
 */
#define CTL_PARTIAL_STREAK 3
#define CTL_PARTIAL_MAX_S  (6ul * 3600ul)
typedef enum { CTL_HEALTH_OK, CTL_HEALTH_FAIL, CTL_HEALTH_FULL, CTL_HEALTH_STALE } ctl_health_t;
ctl_health_t ctl_health(int partial, int last_score, int score, int nreq, int streak, int rescans,
                        unsigned long since_s, int *streak_out);

/* ---------- one watchdog check, with leaving and re-entering partial ---------- */
/*
 * The watchdog's state between checks (app.c keeps one; partial/last_score
 * mirror the window state, the rest is carried here):
 *   grace        checks left after a recovery from partial mode in which a
 *                drop to a score no worse than grace_score re-enters partial
 *                quietly (no failure recorded, no rescan, no balloon)
 *   hold         checks left after such a quiet re-entry before partial mode
 *                may be left again
 * phase: CTL_PHASE_FIRST the scheduled check, CTL_PHASE_FAIL_RECHECK the
 * re-check 20 s after a failed one, CTL_PHASE_FULL_RECHECK the re-check
 * 20 s after a full round in partial mode.
 *
 * Partial mode:
 *   every built-in target opens
 *     hold > 0                 -> OK (counted as better; streak 0)
 *     first check              -> RECHECK (nothing changes yet)
 *     re-check of a full round -> RECOVER: partial = 0, grace =
 *                                 CTL_RECOVER_GRACE, grace_score = last_score
 *     re-check of a failure    -> OK (not a confirmed full round)
 *   otherwise ctl_health (FAIL worse, STALE, OK with the streak).
 * Active:
 *   every built-in target opens -> OK
 *   grace > 0 and score >= grace_score -> REPARTIAL: partial = 1, last_score
 *                                 = grace_score, streak 0, grace 0, hold =
 *                                 CTL_RECOVER_HOLD
 *   otherwise                   -> FAIL (a drop below the old partial score,
 *                                 or after the grace: a normal failure)
 * grace and hold count scheduled checks only (phase FIRST). The caller acts:
 * RECHECK / FAIL -> the 20 s re-check; RECOVER -> announce "active";
 * REPARTIAL -> partial again without a balloon; STALE -> rescan.
 */
#define CTL_RECOVER_GRACE 6
#define CTL_RECOVER_HOLD  6
#define CTL_PHASE_FIRST        0
#define CTL_PHASE_FAIL_RECHECK 1
#define CTL_PHASE_FULL_RECHECK 2
/* Accepted for 2.2.0: the grace compares counts only, so a different
 * built-in target failing during it (same number open) also re-enters
 * partial quietly. */
#define CTL_NET_LEN 40
/* net: the network the state belongs to ("" none yet) */
typedef struct { int partial, last_score, streak, rescans, grace, grace_score, hold; wchar_t net[CTL_NET_LEN]; } ctl_watch_t;
typedef enum { CTL_W_OK, CTL_W_FAIL, CTL_W_STALE, CTL_W_RECHECK, CTL_W_RECOVER, CTL_W_REPARTIAL } ctl_watch_act_t;
ctl_watch_act_t ctl_watch_step(ctl_watch_t *w, int score, int nreq, unsigned long since_s, int phase);
/* Everything cleared (grace, hold, grace score, streak, rescans, network):
 * a scan, a pause, a manual start, standby, error, offline. */
void ctl_watch_reset(ctl_watch_t *w);
/* The state's network: 1 the same (or none stored yet), 0 another one: the
 * state is reset (it belonged to the other network). net is stored either way. */
int ctl_watch_net(ctl_watch_t *w, const wchar_t *net);
/* After a step, running: a preset runs. Without one there is no partial mode
 * to leave or re-enter: REPARTIAL -> FAIL, RECOVER -> OK, both with the
 * state reset (left over from before standby / an error). */
ctl_watch_act_t ctl_watch_running(ctl_watch_t *w, ctl_watch_act_t a, int running);

/* ---------- a confirmed watchdog failure ---------- */
/* 1: record it against the running preset - only when the link works
 * (link_ok > 0) and no change to another network waits to be identified
 * (it would go into the previous network's statistics; app.c passes
 * net_class() == CTL_NET_OTHER, so a change that keeps the id records). */
int ctl_record_confirmed_fail(int link_ok, int net_pending);

/* ---------- a network change during a start (3.0.0) ---------- */
/*
 * smart_network_id() names the network identified last; an address-change
 * event (any adapter: WSL, Hyper-V, Docker and VPN adapters too) only says
 * that something changed. At a decision point app.c classifies a pending
 * change (ctl_net_class) by peeking at the id the network would get now
 * (smart_network_peek, no side effect):
 *   NONE   no change pending;
 *   SAME   a change is pending but the id is the identified one: the same
 *          network, the same data - the start goes on and may record; the
 *          change stays pending for the loop afterwards;
 *   OTHER  another id, or none could be determined: results would go into
 *          the previous network's data.
 *   ctl_scan_go - may a start go on to its next step (a scan's next trial,
 *     its DNS choice or block-page learning, its winner's announcement, a
 *     fast start's verdict)? A queued command comes first (YIELD_CMD), then
 *     OTHER (YIELD_NET). Both end the start through the one exit of an
 *     interrupted scan; the loop then handles the command or the change, and
 *     the change's own handling starts protection once on the network it
 *     identifies (an interrupted start is no decision: ctl_idle_check).
 *     The bound (ctl_net_bounded): after CTL_NET_YIELD_MAX network yields in
 *     one start sequence (net_yields; app.c resets it when the controller is
 *     idle with no interrupted start) OTHER no longer yields - a network that
 *     keeps changing could otherwise keep protection from ever being decided.
 *     That walk then records nothing (bounded, sticky for the walk), finishes
 *     and announces; the change is handled after it.
 *   Accepted limits (the check is made at decision points, not per packet):
 *     (a) A -> B -> A inside one probe round: the round's score was partly
 *         measured on B, the peek afterwards sees A again (SAME) and the
 *         score is recorded into A. Rare (two changes within seconds) and
 *         one record among many; accepted.
 *     (b) the bounded walk on B runs with A's block-page list and DNS choice
 *         (loaded when A was identified) for the seconds until
 *         network_change identifies B and loads B's.
 *   ctl_may_record - may a result go into this network's data (a trial's
 *     record, the incumbent, the fast start's success, a reduced record, the
 *     health record, the block-page addresses and their time, the DNS
 *     choice)? Only when the network's kind allows learning (learn_allowed),
 *     something is to verify (required > 0; reach.h - callers storing what is
 *     not about a method pass 1), the network is not OTHER (NONE or SAME: the
 *     identified id is the network the result was measured on) and the walk
 *     is not bounded.
 */
enum { CTL_NET_NONE = 0, CTL_NET_SAME, CTL_NET_OTHER };
#define CTL_NET_YIELD_MAX 2
typedef enum { CTL_GO, CTL_YIELD_CMD, CTL_YIELD_NET } ctl_go_t;
int ctl_net_class(int pending, int peek_known, int peek_same);
int ctl_net_bounded(int net, int net_yields);
ctl_go_t ctl_scan_go(int cmd_pending, int net, int net_yields);
int ctl_may_record(int learn_allowed, int required, int net, int bounded);
/* The yield count and the bound's mark start from nothing again (1) when the
 * controller loop idles with no interrupted start (aborted 0); while an
 * interrupted start waits to be finished they survive (0). */
int ctl_net_yields_reset(int aborted);

/* ---------- the watchdog's absolute deadline (g_wd_due, 3.0.0 K4) ----------
 * The loop's wait used to restart the full interval on every wake-up, so
 * address events (or anything else) arriving more often than the interval
 * kept the watchdog from ever running. The deadline is absolute instead:
 *   ctl_wd_arm  - the deadline to wait for: due as it is (0 = unarmed:
 *                 now + interval); a deadline more than one interval away
 *                 (the interval was shortened: standby, a setting) comes
 *                 forward to now + interval, except a KEPT one (kept != 0:
 *                 the due ctl_wd_next set after a round pulled forward by
 *                 the attention check, with the interval it was set with -
 *                 app.c's g_wd_kept), which may lie up to two intervals
 *                 away. A kept mark made with another interval is not a
 *                 kept mark (app.c passes 0), so a shorter interval
 *                 (standby) brings any deadline to one new interval;
 *   ctl_wd_left - ms until due (0 when reached; never INFINITE);
 *   ctl_wd_next - the seam for a watchdog round run outside its schedule
 *                 (3.1.0 A4's attention check, ctl_attention): the round
 *                 runs now and the next due is old_due + interval, i.e. the
 *                 regular phase is kept. old_due later than one interval
 *                 from now (interval shortened) counts as now + interval;
 *                 a result not after now (old due long past) becomes
 *                 now + interval; old_due 0 gives now + interval; interval
 *                 0 gives 0 (armed afresh).
 * app.c keeps it in one place (wd_arm / wd_restart / wd_ran / wd_drop, and
 * g_wd_next / g_wd_kept for the seam): armed while the loop watches a
 * decision, restarted by every announced decision (announce) and after a
 * command, restarted when the watchdog runs (or kept in phase when g_wd_next
 * is set, which marks the result kept), dropped while paused, offline or in
 * the managed state; a wake for a same-id network event does not move it.
 * A restart or a drop clears the kept mark. */
unsigned long long ctl_wd_arm(unsigned long long due, int kept, unsigned long long now, unsigned long interval_ms);
/* The kept flag for ctl_wd_arm: due is the very due marked kept (kept_due,
 * set by wd_ran from ctl_wd_next) and the interval is the one it was set
 * with (kept_iv); 0 for an unarmed due or no mark. */
int ctl_wd_is_kept(unsigned long long due, unsigned long long kept_due, unsigned long kept_iv,
                   unsigned long interval_ms);
/* A kept due moved by the pulled-forward round's own length (ran_at: when
 * it began, now: the first wait after it; at most one interval): a
 * scheduled round's next due counts from its END (wd_ran clears the due,
 * the wait after the round arms now + interval), so the round that replaces
 * it must not gain its length - otherwise each pull-forward would bring the
 * schedule a round length closer and add rounds over a day. A ran_at after
 * now adds nothing. */
unsigned long long ctl_wd_kept_shift(unsigned long long due, unsigned long long ran_at, unsigned long long now,
                                     unsigned long interval_ms);
/* The loop's arm in one step (app.c wd_arm): *due, *kept_due, *ran_at and
 * *ran_end are app.c's g_wd_due / g_wd_kept / g_wd_ran_at / g_wd_ran_end,
 * kept_iv g_wd_kept_iv. A kept due is first moved by the round's length
 * (ctl_wd_kept_shift from *ran_at to *ran_end; *ran_end 0 or after now
 * counts as now); then ctl_wd_arm; a due that moved loses the kept mark.
 * *ran_end is the round's end, stamped at the loop top before the deferred
 * work and M1's DoH contact (3.1.0 G4a), so neither counts as the round.
 * ran_at and ran_end are consumed by EVERY arm - used when the due is kept,
 * dropped otherwise (the interval changed, the mark is gone) - so a later
 * kept due never gets a stale round length. Returns the ms to wait
 * (ctl_wd_left). */
unsigned long ctl_wd_arm_step(unsigned long long *due, unsigned long long *kept_due, unsigned long kept_iv,
                              unsigned long long *ran_at, unsigned long long *ran_end, unsigned long long now,
                              unsigned long interval_ms);
unsigned long long ctl_wd_next(unsigned long long old_due, unsigned long long now, unsigned long interval_ms);
unsigned long ctl_wd_left(unsigned long long due, unsigned long long now);

/* ---------- the watchdog's interval (3.1.0 A4) ----------
 * WatchdogMinutes (clamped 1..240) in ms; in standby (ST_STANDBY: no engine,
 * a round is only the probes) at most 3 minutes, so a block that appears
 * while standing by is noticed sooner. Every place that needs the watchdog
 * interval (wd_arm, ctl_wd_next, ctl_attention) takes it from here.
 * backoff (the standby back-off flag, below): the full WatchdogMinutes in
 * standby too. */
#define CTL_STANDBY_WATCH_MIN 3
unsigned long ctl_watch_interval_ms(int standby, int backoff, int watchdog_min);

/* The standby back-off (one flag, app.c g_sb_backoff): a flaky line could
 * otherwise cycle standby -> two failed rounds -> full rescan -> standby
 * every 3 minutes. The flag after an event:
 *   CTL_SB_STANDBY  standby was decided (set_state's entry): set when the
 *                   scan that decided it was a watchdog rescan begun in
 *                   standby (from_standby_rescan), else cleared;
 *   CTL_SB_ROUND_OK a watchdog round, or network_change's health check,
 *                   succeeded: cleared;
 *   CTL_SB_RESTART  a command, an announced decision: cleared.
 * A network event by itself does not touch it (no look-up of its own):
 * network_change ends in a start whose decision clears it (announce ->
 * wd_restart, or standby -> wd_standby_entered outside the standby
 * rescan), in a successful health check (ROUND_OK), or in a state other
 * than standby (offline, error, managed), where the flag does not change
 * the interval and the next standby decision clears it. */
enum { CTL_SB_STANDBY = 1, CTL_SB_ROUND_OK, CTL_SB_RESTART };
int ctl_standby_backoff(int flag, int ev, int from_standby_rescan);

/* ---------- the attention check (3.1.0 A4) ----------
 * When the window is shown (ui_show_as -> app_attention -> g_attn_event)
 * the NEXT scheduled watchdog round may be pulled forward: it runs now
 * instead of at wd_due, and the one after it stays at wd_due + interval
 * (ctl_wd_next), so the rounds per hour, the every-6th health record and
 * partial mode's thresholds see the same number of rounds. Not an extra
 * check. ctl_attention says whether it is pulled forward now:
 * CTL_ATTN_ACCEPT, or the first reason (in this order) it is not. A refusal
 * changes nothing (the deadline stays, nothing is logged). Ticks are
 * GetTickCount64 values; a round or attention stamp later than now (a clock
 * that seems to go back) counts as just now, i.e. refuses - the safe side
 * (no traffic). show_tick is when the window was shown (app_attention): a
 * show not after the last probe round is STALE (the event was left set
 * while the loop did not watch it - offline, paused, managed, a scan - and
 * a round has run since), as is a show never stamped (0). attn_last is the
 * END of the last pulled-forward round (not its start): "one per interval"
 * then has the period of the schedule itself (a scheduled round's next due
 * counts from its end), so a window shown all the time adds no rounds. */
#define CTL_ATTN_ROUND_AGE_MS 120000ul   /* the last probe round at least this old */
#define CTL_ATTN_DUE_SOON_MS  30000ul    /* the scheduled round coming anyway */
typedef struct {
    unsigned long long now;
    unsigned long long wd_due;       /* the armed deadline; 0 = none */
    unsigned long interval_ms;       /* ctl_watch_interval_ms */
    unsigned long long round_tick;   /* the last probe round's end; 0 = none yet */
    unsigned long long attn_last;    /* the end of the last pulled-forward round; 0 = never */
    unsigned long long show_tick;    /* the last show (app_attention); 0 = none */
    int decided;                    /* shown state is active / partial / standby */
    int paused;                      /* paused, a timed pause included */
    int conflict;                    /* the conflicting-service question is open */
    int net_pending;                 /* a network change waits */
    int start_due;                   /* a start is due (g_start_due) */
    int aborted;                     /* an interrupted start waits to be finished */
    int managed;                     /* the managed-network state */
    int required;                    /* built-in targets that count (0 = "Doğrulanamıyor") */
} ctl_attn_t;
typedef enum {
    CTL_ATTN_ACCEPT = 0,
    CTL_ATTN_PAUSED, CTL_ATTN_CONFLICT, CTL_ATTN_NET, CTL_ATTN_START, CTL_ATTN_BUSY, CTL_ATTN_MANAGED,
    CTL_ATTN_STATE, CTL_ATTN_NOTHING, CTL_ATTN_UNARMED, CTL_ATTN_STALE, CTL_ATTN_FRESH, CTL_ATTN_RECENT,
    CTL_ATTN_SOON
} ctl_attn_r;
ctl_attn_r ctl_attention(const ctl_attn_t *in);
/* What is left of a wait of total_ms begun at start (the watchdog's re-check
 * after a wake-up that does not end it): 0 when over. */
unsigned long ctl_wait_left(unsigned long long start, unsigned long total_ms, unsigned long long now);

/* ---------- a state without a decision in force (3.0.0) ---------- */
/*
 * What a network change (after its link check) and the watchdog do with the
 * state the window shows (app.c maps g_ui.kind to CTL_SHOWN_*):
 *   DECIDED  active / partial / standby: a decision is in force -> HEALTH
 *            (its check: healthy keeps it, a failure starts; STANDBY's rule
 *            - the targets open without the engine - is unchanged)
 *   OFFLINE  nothing runs                                     -> START
 *   ERROR    with retry_due (the controller retries by itself) -> START;
 *            without it ("Motor sürekli kapanıyor", "Başlatılamadı" after
 *            three refusals: app.h, "0 = only a click can")     -> HOLD,
 *            for the watchdog and for a network change alike
 *   BUSY     starting / scanning / the managed state of another network
 *            while the controller idles: a leftover              -> START
 *   aborted  a start was interrupted and nothing finished it (e.g. one that
 *            ended for a pending network change, ctl_scan_go)  -> START
 * A state without a running decision is never "healthy": targets that open
 * without the engine say nothing about it - the start that follows decides.
 */
enum { CTL_SHOWN_DECIDED, CTL_SHOWN_OFFLINE, CTL_SHOWN_ERROR, CTL_SHOWN_BUSY };
typedef enum { CTL_CHK_HEALTH, CTL_CHK_START, CTL_CHK_HOLD } ctl_chk_t;
ctl_chk_t ctl_idle_check(int shown, int retry_due, int aborted);

/* ---------- the managed state shown (3.0.0) ---------- */
/*
 * The controller loop's invariant between the window and the gate
 * (netgate_managed: gm). view: CTL_VIEW_* of the state shown; idle: no
 * command queued and no network change pending (the loop handles those
 * next). 1 = wrong, a start puts it right (its prelude re-checks the gate):
 *   "Bu ağda kapalı" (MANAGED) shown without a managed gate;
 *   a managed gate behind a state that claims protection (PROTECTED: active,
 *   partial, standby);
 *   a managed gate behind a busy state (BUSY: scanning, starting) while the
 *   controller idles - an interrupted start that nothing finished.
 * Offline / error / paused with a managed gate are legitimate (OTHER).
 */
enum { CTL_VIEW_MANAGED, CTL_VIEW_PROTECTED, CTL_VIEW_BUSY, CTL_VIEW_OTHER };
int ctl_managed_mismatch(int view, int gm, int idle);

/* ---------- a scan trial that opened no built-in target ---------- */
/*
 * ctl_on: control sites with the engine running (1 / 0); ctl_off: without
 * it (-1 not probed yet).
 *   RECORD      the link works: the preset failed (also when the control
 *               sites only open without the engine: it broke everything)
 *   CHECK_OFF   stop the engine and probe the control sites again
 *   LINK_DOWN   no link at all: record nothing, go offline
 */
typedef enum { CTL_TRIAL_RECORD, CTL_TRIAL_CHECK_OFF, CTL_TRIAL_LINK_DOWN } ctl_trial_t;
ctl_trial_t ctl_zero_trial(int ctl_on, int ctl_off);

/* ---------- the watchdog's failure: offline, or the engine? (3.1.0) ----------
 * After a watchdog failure confirmed twice (or a stale partial state) the
 * loop either rescans or goes offline. ctl_on: the control sites as last
 * measured (1 / 0; with the engine when one ran); had_engine: an engine ran
 * when they were measured; ctl_off: probed again after the engine was
 * stopped (-1 not yet).
 *   RESCAN     the link works - with the engine, or only without it (the
 *              engine broke every connection: that is never "offline")
 *   CHECK_OFF  stop the engine and probe the control sites again
 *   OFFLINE    no link, and none without an engine either: offline
 */
typedef enum { CTL_WDL_RESCAN, CTL_WDL_CHECK_OFF, CTL_WDL_OFFLINE } ctl_wdl_t;
ctl_wdl_t ctl_wd_link(int ctl_on, int had_engine, int ctl_off);

/* A watchdog failure of preset wd_failed (-1 none) was just recorded and a
 * rescan / manual start follows: its own failed trial of that preset is not
 * recorded a second time. 1 = record this trial. */
int ctl_trial_record(int ok, int preset, int wd_failed);

/* ---------- the scan's early stop ---------- */
/*
 * A trial of a preset that was already known on this network opened every
 * built-in target, and no extra trial was made yet (extra == 0): the scan
 * stops at once when more than one preset is known here (learned_before > 1)
 * - unless the working preset's reliability (learn_score_q, millionths, after
 * this success was recorded) is below the middle (score_q < one / 2): a weak
 * method that keeps working (1 of 3) must not keep the untried ones from
 * ever being tried. Then the walk goes on; the caller's limit of at most two
 * extra trials after a winner still holds. 1 = stop now.
 */
int ctl_scan_stop_known(int known_before, int learned_before, int extra, long score_q, long one);

/* ---------- home's scan codes (3.0.0) ---------- */
/*
 * A "scan sequence" is a full scan plus the scans or restarts that finish it
 * after an interruption (app.c finish_interrupted_scan); it ends with its
 * decision.
 * ctl_new_method - "Sağlayıcı engelleme yöntemini değiştirdi": 1 only when
 *   the decision is the sequence's own (from_scan), the sequence was started
 *   because the running method stopped working (broke: app.c why_broke),
 *   prev (-1 none) ran when it began, p differs from it, on the same network.
 *   A user's rescan, a reconnect or a faster preset found by the scan's own
 *   extra trials is no "provider changed its blocking".
 * ctl_first_run - the first-run latch: decided once per sequence (latched -1
 *   undecided, else 0/1) and kept on the same network, whatever the trials
 *   recorded meanwhile (an interrupted first scan stays the first run); else
 *   1 when nothing is learned on this network (learned == 0).
 */
int ctl_new_method(int from_scan, int broke, int prev, int p, int same_net);
/* ctl_scan_prev - the preset a new scan sequence counts as "ran before"
 *   (g_scan_prev): the running engine's (alive), else hint (the preset the
 *   watchdog stopped for its re-check without the engine, -1 none), else -1.
 *   Only ctl_new_method and the method check read it. */
int ctl_scan_prev(int alive, int running, int hint);
int ctl_first_run(int latched, int same_net, int learned);

/* ---------- "the provider changed its method" (3.0.0, plan 2.5 item 4) ---------- */
/*
 * In ONE scan (a scan sequence started because the running method stopped
 * working):
 *   broke      the scan was started because the method that ran stopped
 *              working (app.c why_broke: watchdog, stale partial mode);
 *   same_net   it runs on the network where that method ran;
 *   prev       that method (-1 none ran);
 *   failed     the built-in targets (bit i = target i) that COUNT
 *              (reach_counts) and did not open in prev's own trial of this
 *              scan: it "fails again" (0 = prev was not tried in this scan,
 *              or it opened every counting target);
 *   other      another method (-1 none yet) whose trial of this scan opened
 *              every counting target; other_open: the targets it opened;
 *   diag       ctl_diag_name_based of the failed targets, diagnosed while
 *              prev's engine ran: 1 every one is a name-based block, 0 not,
 *              -1 unknown (not run, cancelled, inconclusive).
 * 1 = reduce prev's record on this network to ~4 effective results
 * (learn_reduce), nothing else. Every condition is needed: a plain site
 * outage fails with every method (no other opens the failed targets), an
 * IP block / dead server / missing name is not name-based, and without a
 * diagnosis nothing changes (exactly the behaviour before 3.0.0).
 */
int ctl_method_changed(int broke, int same_net, int prev, int other, unsigned failed, unsigned other_open,
                       int diag);
/* The diagnosis of one failed target, as app.c's method_diag gathers it
 * (one diagnosis, at most CTL_DIAG_DEADLINE_MS in total, prev's engine on). */
#define CTL_DIAG_DEADLINE_MS  4500
#define CTL_DIAG_GAP_MS       2000  /* two timed-out attempts this far apart (as really started) */
#define CTL_DIAG_GAP_SLACK_MS 100   /* ...less this much: thread start-up and timer granularity */
typedef struct {
    int verdict;      /* diag_t of diag_classify, -1 = not available (timed out, cancelled) */
    int forged;       /* the network's resolver gave a bogus / block-page address (sys_bogus > 0) */
    int https_fail;   /* diag_https_t of the first HTTPS attempt */
    int timeouts;     /* HTTPS attempts of the target that ended in DIAG_HTTPS_TIMEOUT (0..2) */
    int gap_ms;       /* between the real starts of the two attempts (QueryPerformanceCounter) */
    int ctl_tls;      /* the control site completed TLS (an HTTPS answer) in the same diagnosis */
} ctl_diag_t;
/* Is ONE target's failure a name-based block? 1 yes, 0 no, -1 unknown:
 *   verdict < 0                       -> -1
 *   DIAG_DNS_POISON                   -> 1 only with a forged answer (a resolver
 *                                        that merely failed is not poisoning)
 *   DIAG_TLS_BLOCK + DIAG_HTTPS_RESET -> 1 (an injected reset)
 *   DIAG_TLS_BLOCK + DIAG_HTTPS_TIMEOUT -> 1 only when the control site
 *                                        completed TLS in the same diagnosis and
 *                                        the target timed out in two attempts at
 *                                        least CTL_DIAG_GAP_MS - CTL_DIAG_GAP_SLACK_MS
 *                                        apart (one slow or recovering server is
 *                                        not a block)
 *   anything else (OTHER, CONNECT, NAME, CERT, IP_BLOCK, NO_DNS, OK) -> 0 */
int ctl_diag_one(const ctl_diag_t *d);
/* All n failed targets: 0 when any is 0, else -1 when any is -1 (or n <= 0),
 * else 1. */
int ctl_diag_name_based(const ctl_diag_t *v, int n);
/* Bit i set for each of the first n (<= 32) targets with counted[i] != 0
 * and opened[i] == 0. */
unsigned ctl_fail_mask(const int *opened, const int *counted, int n);
/* Bit i set for each of the first n (<= 32) targets with opened[i] != 0. */
unsigned ctl_open_mask(const int *opened, int n);

/* ---------- engine crash ---------- */
/*
 * fails: crashes close together, this one included. Automatic mode: up to 3
 * the preset that ran is restarted and kept only if every built-in target
 * opens (otherwise the full scan, startplan_restart_kept), then the full
 * scan. Manual mode: the user's preset is started again (manual start), more
 * than 3 -> give up (error state).
 * p_out: the preset to restart (RESTART / MANUAL), -1 otherwise.
 */
typedef enum { CTL_CRASH_RESTART, CTL_CRASH_MANUAL, CTL_CRASH_SCAN, CTL_CRASH_GIVE_UP } ctl_crash_t;
ctl_crash_t ctl_crash_action(int auto_mode, int fails, int running, int preset, int preset_count, int *p_out);

/* ---------- the fast start's single probe round ---------- */
/* Slots of max (PROBE_MAX_HOSTS) hosts: at least min(nctl, 2) control sites,
 * then the built-in targets, then the user's sites, then more control sites. */
void ctl_fast_slots(int nreq, int nuser, int nctl, int max, int *req, int *user, int *ctl);

/* ---------- built-in targets and the user's sites ---------- */
/*
 * t: entries of the ini's Targets= (normalised, no duplicates); s: entries of
 * Sites= (has_sites: the key exists); b: the built-in default targets.
 * One rule for both formats (with or without Sites=):
 *   required  = the built-in defaults that Targets= names (in its order);
 *               none named -> the built-in defaults (fallback = 1), so the
 *               set is never empty; at most max_req (extra: dropped_req);
 *   user      = Sites= (has_sites), then every other name in Targets= - a
 *               2.1.0 ini's learned sites, a site a 2.1.0 learned after a
 *               downgrade, a hand-written entry - without duplicates or
 *               required ones, until required + user reach max_total
 *               (extra: dropped_user).
 * So no name the user or a site test added can ever become required.
 * req[] and user[] point at the given strings.
 */
typedef struct { int nreq, nuser, dropped_req, dropped_user, fallback; } ctl_split_t;
void ctl_split_targets(const wchar_t *const *t, int nt, const wchar_t *const *s, int ns, int has_sites,
                       const wchar_t *const *b, int nb, int max_req, int max_total,
                       const wchar_t **req, const wchar_t **user, ctl_split_t *out);

/*
 * Room for one watched host name with its terminator, everywhere a list
 * entry is produced or held: config.c's load_hosts normalises every Targets=
 * / Sites= entry into CTL_HOST_CAP characters (probe_normalize_host refuses
 * a name that does not fit), so no list entry is longer than
 * CTL_HOST_CAP - 1 = 127 characters, and g_ui.target's rows (app.h,
 * UI_HOST_CAP, checked equal in app.c) hold every one of them uncut.
 */
#define CTL_HOST_CAP 128

/*
 * The window's result rows after the list changed (a site was learned or
 * removed): a row keeps its result when its host was shown before (old
 * names as the window holds them: whole names), a new row is unknown (-1),
 * and the row of `mark` (NULL: none) is "opens" (1, its latency kept if
 * known).
 */
void ctl_keep_rows(const wchar_t (*old_names)[CTL_HOST_CAP], const int *old_ok, const int *old_ms, int nold,
                   const wchar_t *const *names, int n, const wchar_t *mark, int *ok, int *ms);

/* Bit i set when now[i] differs from saved[i] (n <= 32): config_save
 * writes only those keys. */
unsigned ctl_changed_mask(const int *saved, const int *now, int n);

/* ---------- timed pause ("1 saat duraklat", 3.0.0) ---------- */
/*
 * A timed pause is the normal pause (engine stopped, nothing started or
 * recorded) plus a deadline. The deadline is kept on the MONOTONIC clock the
 * caller passes as `now` (app.c: GetTickCount64, milliseconds, which counts
 * time in sleep / hibernation and ignores changes of the wall clock):
 *   - it is never reached early (now >= deadline is the only way out);
 *   - a sleep that outlasts the deadline resumes at wake (the clock went on
 *     during the sleep; QueryUnbiasedInterruptTime would not have, and the
 *     pause would have grown by the length of the sleep);
 *   - setting the wall clock back or forward neither shortens nor extends it.
 * Nothing is persisted: a new process starts without a timer (a plain
 * restart is not paused; a start after an update with --start-paused is a
 * plain, untimed pause).
 */
#define CTL_PAUSE_MIN_MINUTES 1
#define CTL_PAUSE_MAX_MINUTES 1440
/* the longest single wait of the controller while a timed pause runs: a
 * missed wake-up or a wait that does not count sleep (Windows 8+ waits use
 * unbiased time) is late by at most this much */
#define CTL_PAUSE_POLL_MS 60000ul
#define CTL_PAUSE_NO_WAIT 0xFFFFFFFFul   /* INFINITE */
typedef struct {
    int timed;                       /* 1: deadline is valid             */
    unsigned long long deadline;     /* monotonic ms (GetTickCount64)    */
} ctl_pause_t;
/* 1 when minutes is a valid timed-pause length (1..1440). */
int ctl_pause_minutes_ok(long minutes);

/*
 * A pause command. timed_cmd: the timed command (minutes must be valid),
 * else the plain pause (minutes ignored). paused: the app is paused now.
 *   timed, minutes invalid      -> REFUSE (nothing changes)
 *   not paused                  -> PAUSE  (timer set when timed, else cleared)
 *   paused, timed               -> RETIME (the deadline is replaced, also when
 *                                  the pause was untimed)
 *   paused, plain, was timed    -> UNTIME (timer cleared: paused until resumed)
 *   paused, plain, untimed      -> IGNORE (as before: "already paused")
 */
typedef enum { CTL_PCMD_PAUSE, CTL_PCMD_RETIME, CTL_PCMD_UNTIME, CTL_PCMD_IGNORE, CTL_PCMD_REFUSE } ctl_pcmd_t;
ctl_pcmd_t ctl_pause_cmd(ctl_pause_t *p, int paused, int timed_cmd, long minutes, unsigned long long now);

/*
 * The controller's look at the timer, at every pass of its loop when no
 * command waits (commands come first: a click at the deadline wins).
 *   not paused (a resume, rescan, auto, profile choice or "Yine de
 *   çalıştır" ended the pause)  -> NONE, the timer is cleared
 *   no timer, or quitting       -> NONE
 *   now < deadline              -> WAIT, *wait_ms = min(left, CTL_PAUSE_POLL_MS)
 *   otherwise the timer is cleared and the pause ends exactly as a user's
 *   "Devam et" would in that state:
 *     conflict_wait (the conflicting-service question is open)
 *                               -> RESUME_HELD (unpaused, the start still
 *                                  waits for the answer)
 *     else                      -> RESUME (the normal start: its prelude
 *                                  finds an offline link, a managed network
 *                                  or a driver error, as after a click)
 * *wait_ms is CTL_PAUSE_NO_WAIT unless WAIT; *late_ms (may be NULL) is how
 * long after the deadline the resume is decided (0 unless RESUME*).
 */
typedef enum { CTL_PDUE_NONE, CTL_PDUE_WAIT, CTL_PDUE_RESUME, CTL_PDUE_RESUME_HELD } ctl_pdue_t;
ctl_pdue_t ctl_pause_due(ctl_pause_t *p, int paused, int conflict_wait, int quitting, unsigned long long now,
                         unsigned long *wait_ms, unsigned long long *late_ms);

/*
 * For display: the wall-clock time (FILETIME units: 100 ns since 1601, UTC)
 * at which the timed pause ends = now_utc + time left on the monotonic
 * clock; 0 when not paused or untimed. Recomputed by the controller on every
 * pass (at least every CTL_PAUSE_POLL_MS), so after a change of the wall
 * clock the shown time follows within a minute. ctl_pause_wall_keep: the
 * value to show given the one shown now - the shown one is kept while the new
 * one is within 2 s of it (no refresh for timing jitter), 0 is taken at once.
 */
unsigned long long ctl_pause_wall(const ctl_pause_t *p, int paused, unsigned long long now,
                                  unsigned long long now_utc);
unsigned long long ctl_pause_wall_keep(unsigned long long shown, unsigned long long computed);

/*
 * The minutes a timed pause still has, for an update's hand-over
 * (--start-paused-for N): the time left rounded UP to whole minutes (the
 * new process never resumes before the old deadline), at least 1 (a
 * deadline that passed during the install is a minute more, not a pause
 * without an end) and at most CTL_PAUSE_MAX_MINUTES. 0 when not paused or
 * untimed (then a plain --start-paused, as before).
 */
long ctl_pause_left_minutes(const ctl_pause_t *p, int paused, unsigned long long now);

/* ---------- removing a user site ("Sitelerim": sil, 3.0.0) ---------- */
/* Host names compare equal ignoring ASCII case (the lists hold
 * probe_normalize_host's form: lower case, punycode - pure ASCII). */
int ctl_host_eq(const wchar_t *a, const wchar_t *b);
/* Index of host in list (ctl_host_eq), -1 when absent. */
int ctl_host_find(const wchar_t *const *list, int n, const wchar_t *host);

/*
 * Which watched host a removal request names. host: the whole name as the
 * UI's row holds it (g_ui.target rows are never cut, CTL_HOST_CAP),
 * normalised by the caller. Only an exact, ASCII-case-insensitive match
 * counts - never a prefix.
 *   a built-in required target  -> BUILTIN (never removed; checked first, so
 *                                a name in both lists - never the case after
 *                                ctl_split_targets - is not removed)
 *   a user site                 -> USER, *idx its index in user[]
 *   none                        -> ABSENT (a no-op that still answers)
 */
typedef enum { CTL_RM_ABSENT, CTL_RM_BUILTIN, CTL_RM_USER } ctl_rm_t;
ctl_rm_t ctl_site_remove_kind(const wchar_t *host, const wchar_t *const *req, int nreq,
                              const wchar_t *const *user, int nuser, int *idx);

/*
 * The list joined with ',' without the entries equal to skip (ctl_host_eq;
 * NULL: none), plus add (NULL: none). 0 when it would not fit in cap
 * characters with its terminator (out is then not to be saved); out is
 * always terminated when cap > 0.
 */
int ctl_join_hosts(wchar_t *out, size_t cap, const wchar_t *const *list, int n, const wchar_t *skip,
                   const wchar_t *add);

#endif
