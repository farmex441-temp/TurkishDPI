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

/* ---------- a confirmed watchdog failure ---------- */
/* 1: record it against the running preset - only when the link works
 * (link_ok > 0) and no network change waits to be identified (it would go
 * into the previous network's statistics). */
int ctl_record_confirmed_fail(int link_ok, int net_pending);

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

/* A watchdog failure of preset wd_failed (-1 none) was just recorded and a
 * rescan / manual start follows: its own failed trial of that preset is not
 * recorded a second time. 1 = record this trial. */
int ctl_trial_record(int ok, int preset, int wd_failed);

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
 * Required (built-in control) targets:
 *   Sites= present  -> the Targets= entries that are not in Sites=
 *                      (Targets= may still hold a 2.1.0 ini's learned sites:
 *                      they are user sites from the first write of Sites=)
 *   Sites= missing  -> the Targets= entries that are built-in defaults (an
 *                      older ini: every other entry was learned or added by
 *                      hand and becomes a user site)
 *   none left       -> the built-in defaults (fallback = 1); never empty.
 * At most max_req (extra entries: dropped_req). User sites: Sites= (or, old
 * format, the Targets= entries that are not built-in), without those that
 * are required, until required + user reach max_total (extra: dropped_user).
 * req[] and user[] point at the given strings.
 */
typedef struct { int nreq, nuser, dropped_req, dropped_user, fallback; } ctl_split_t;
void ctl_split_targets(const wchar_t *const *t, int nt, const wchar_t *const *s, int ns, int has_sites,
                       const wchar_t *const *b, int nb, int max_req, int max_total,
                       const wchar_t **req, const wchar_t **user, ctl_split_t *out);

/*
 * The window's result rows after the list changed (a site was learned or
 * removed): a row keeps its result when its host was shown before (old
 * names as the window holds them: at most 63 characters), a new row is
 * unknown (-1), and the row of `mark` (NULL: none) is "opens" (1, its
 * latency kept if known).
 */
void ctl_keep_rows(const wchar_t (*old_names)[64], const int *old_ok, const int *old_ms, int nold,
                   const wchar_t *const *names, int n, const wchar_t *mark, int *ok, int *ms);

/* Bit i set when now[i] differs from saved[i] (n <= 32): config_save
 * writes only those keys. */
unsigned ctl_changed_mask(const int *saved, const int *now, int n);

#endif
