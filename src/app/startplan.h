/*
 * TurkishDPI - start decisions of the controller (fast start on a known
 * network), kept pure so they can be unit tested (tests/startplan_test.c).
 * No Win32 here: the controller (app.c) gathers the inputs and acts.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_STARTPLAN_H
#define TURKISHDPI_STARTPLAN_H

/* What the controller knows when it is about to (re)start protection. */
typedef struct {
    int auto_mode;        /* automatic preset choice on (manual mode: never fast) */
    int selftest;         /* --selftest always runs the full scan                 */
    int best;             /* smart_best(): best preset with a success, -1 none    */
    int learned;          /* smart_learned_count(): presets with history here     */
    int preset_count;
    int stored_dns;       /* smart_get_dns(-1): this network's DNS choice, -1 none */
    int dns_count;
    int hybrid;           /* hybrid DNS on: the engine needs block-page addresses */
    int block_stale;      /* block-page addresses due for re-learning (hybrid only) */
    int network_change;   /* triggered by a network change after a failed check   */
    int running_preset;   /* what runs now (-1 none); only used with network_change */
    int running_dns;
} startplan_in_t;

typedef struct {
    int fast;             /* 1: start `preset` with `dns` at once, verify with one round */
    int preset, dns;
    int relearn;          /* learn the block-page addresses first (engine off anyway) */
    const char *why;      /* short log code: why fast, or why the full scan */
} startplan_t;

void startplan_decide(const startplan_in_t *in, startplan_t *out);

/* Verdict of the one verification round (targets and control sites probed
 * together, through the freshly started engine). */
typedef enum {
    VERIFY_OK,            /* every target opened: keep it                         */
    VERIFY_PRESET_FAILED, /* the link works, the preset did not: full scan        */
    VERIFY_LINK_SUSPECT   /* control sites failed too: link down or engine broke
                             everything - stop the engine, let the scan tell     */
} verify_t;

verify_t startplan_verdict(int score, int ntargets, int ctl_ok, int ctl_probed);

/* Deferred DNS measurement after a fast start: 1 when the engine must be
 * restarted with the new server (pick_dns already applied its 20% rule).
 * Only the preset the fast path started is restarted, and only when the
 * choice actually changed: a measurement that confirms the running server
 * never touches the engine. */
int startplan_dns_restart(int old_dns, int new_dns, int running_preset, int fast_preset);

/* Reuse of the last control-site result instead of a new probe round: only
 * when there is one (valid), it was taken with the same engine process
 * (engine ids equal; 0 = no engine) and less than fresh_ms ago (tick counts,
 * wrap-around safe; a "now" before "then" is never fresh). */
int startplan_ctl_reuse(int valid, unsigned long then_tick, unsigned long now_tick,
                        unsigned long then_engine, unsigned long now_engine, unsigned long fresh_ms);

/* The ticket after t for the command queue: t + 1, skipping 0 (0 means
 * "dropped" to post_cmd's callers), so after 0xFFFFFFFF comes 1. */
unsigned startplan_next_ticket(unsigned t);

/*
 * Finishing a start that a command interrupted (finish_interrupted_scan).
 * kind: what was interrupted -
 *   STARTPLAN_ABORT_FULL     a scan or a manual start (also the default),
 *   STARTPLAN_ABORT_FAST     a fast start before it fell back to the scan,
 *   STARTPLAN_ABORT_RESTART  the restart of one decided preset (a setting
 *                            changed, the deferred DNS switch, a scan's winner,
 *                            the restore after a site test) - restart_preset.
 * Returns how to finish it: the full scan (in manual mode that re-checks the
 * user's preset), the fast start again (automatic mode only), or the restart
 * of that preset again (any mode, a valid preset only).
 */
#define STARTPLAN_ABORT_FULL    1
#define STARTPLAN_ABORT_FAST    2
#define STARTPLAN_ABORT_RESTART 3
typedef enum { FINISH_SCAN, FINISH_FAST, FINISH_RESTART } finish_t;
finish_t startplan_finish(int kind, int auto_mode, int restart_preset, int preset_count);

/* The redone restart was verified with score of ntargets: 1 keep it
 * (announce), 0 fall back to the full scan. Every target open keeps it; in
 * manual mode the user's preset is kept whatever it scores (as a manual start
 * does). A start that failed or a cancelled check never gets here. */
int startplan_restart_kept(int score, int ntargets, int auto_mode);

/*
 * The one rule for what the check of ONE started preset may announce: a
 * restart (restart_checked: finishing an interrupted restart, an engine
 * crash), the restart for a changed setting (restart_running), the restore
 * after a site test without a find, and the scan's best partial preset.
 * score: the check's score (targets_score; < 0 = no usable check); link: the
 * link check after a round that opened nothing (app.c trial_link_ok): -1 not
 * asked yet, 0 down, 1 works. keep_partial: a partial score may be announced
 * - a restart in manual mode (the user's preset, as startplan_restart_kept)
 * and the scan's own best partial decision; 0 for a restart in automatic
 * mode (as startplan_restart_kept: only a full score is kept).
 * partial_before: a restart of what ran in partial mode on this network - the
 * score that partial state had (> 0), else 0. Partial mode only rescans if it
 * gets worse: the restored / restarted preset at the same or a better partial
 * score is announced again in automatic mode too (a site check that finds
 * nothing, a payment-protection toggle cost no full scan).
 *   score < 0                        -> FALLBACK
 *   score 0, link not asked          -> CHECK_LINK
 *   score 0, link down               -> OFFLINE  (the check showed it; nothing recorded)
 *   score 0, link works              -> FALLBACK (a zero score is never "Kısmen aktif",
 *                                       whatever keep_partial / partial_before say)
 *   every target (ntargets > 0)      -> ANNOUNCE
 *   partial, >= partial_before > 0   -> ANNOUNCE (not worse than the partial state)
 *   partial                          -> ANNOUNCE if keep_partial, else FALLBACK
 * FALLBACK: a restart runs the full scan (in manual mode that re-checks the
 * user's preset); the scan's best partial preset goes the no-winner way
 * (stand-by check, then the fallback preset). For score > 0, partial_before
 * 0 and keep_partial = !auto_mode the answer is ANNOUNCE exactly when
 * startplan_restart_kept.
 */
typedef enum { SETTLE_ANNOUNCE, SETTLE_CHECK_LINK, SETTLE_OFFLINE, SETTLE_FALLBACK } settle_t;
settle_t startplan_settle(int score, int ntargets, int keep_partial, int partial_before, int link);

/*
 * What TurkishDPI.exe does with its command line (main in app.c). The valid
 * forms, and who passes them:
 *   (none)                    the user (Explorer, a shortcut)
 *   --tray                    the logon task (every version since 1.0.0), the
 *                             one-click update of 2.0.1 / 2.0.2
 *   --engine ...              the app's own engine child (engine_proc.c);
 *                             the engine parses the rest
 *   --help | -h | /?          a message box (the rest is ignored)
 *   --ui-preview ...          developer tool; it parses the rest
 *   --selftest                alone
 *   hand-over options in any order (handover.h; 2.1.0 and later updaters,
 *   their recovery start): --tray, --start-paused, --start-paused-for [N],
 *   --updated-from X.Y.Z, --ready-event 0x<H>, --instance-mutex 0x<H>
 * Words (arguments that do not start with '-' or '/') are ignored, as
 * handover_parse always did: the logon task's <Command> is an unquoted path,
 * and if it ever arrived split ("Files\TurkishDPI\TurkishDPI.exe --tray") or
 * a file were dropped on the exe, the app starts as before. --engine and
 * --ui-preview count only as argv[1] proper; --help / -h / /? and --selftest
 * only as the first option (words before them ignored), --selftest with no
 * other option. Anything else - an unknown option (the preview's own flags
 * included), an option whose value does not parse, a known option in a place
 * where it is not valid - is STARTARGS_REFUSE: the app must not start (no
 * window, engine or data folder, no message box), so a mistyped developer
 * command can never become a real, elevated start. Pure.
 */
typedef enum {
    STARTARGS_APP,        /* the app; handover_parse reads the options */
    STARTARGS_ENGINE,
    STARTARGS_HELP,
    STARTARGS_PREVIEW,
    STARTARGS_SELFTEST,
    STARTARGS_REFUSE
} startargs_t;
/* The longest timed pause N of --start-paused-for (app.c checks it equals
 * HANDOVER_PAUSE_MAX_MIN). */
#define STARTPLAN_PAUSE_MAX_MIN 1440
startargs_t startplan_args(int argc, char **argv);

#endif
