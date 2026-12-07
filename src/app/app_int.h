/*
 * TurkishDPI - declarations shared by the app's own modules (app.c, log.c,
 * config.c, engine_proc.c, autostart.c, update.c, selftest.c). Not part of
 * the UI <-> controller contract: that is app.h.
 */
#ifndef TURKISHDPI_APP_INT_H
#define TURKISHDPI_APP_INT_H
#include <windows.h>
#include "app.h"

/* app.c: process-wide state */
extern wchar_t g_dir[MAX_PATH], g_exe[MAX_PATH];
extern HANDLE g_self_exe;
extern HANDLE g_mutex;
extern HANDLE g_job, g_cmd_event, g_net_event, g_resume_event, g_quit_event;
extern volatile LONG g_quitting;
extern int g_dns, g_running_preset, g_quiet_start;
extern int g_watchdog_min;
extern int g_dns_hybrid;
/* The learned block-page addresses of the CURRENT network (app.c): copies
 * up to 8 into out and returns the count; *known (may be NULL): 1 when the
 * list belongs to this network and its learning has run here (an ini "bt"
 * time exists), 0 when nothing is known for this network - then the count
 * is 0, and a reader must treat "forged?" as unknown, never as "no". The
 * list is (re)loaded from the ini when the network id differs from the one
 * it was loaded for (g_block_ips_net). Controller thread only: the list, its
 * network id and "known" are plain statics without a lock, and a call may
 * reload them from the ini (load_block_ips) - a second thread could read a
 * half-written list or reload it under the controller. For this reason its
 * callers report_fill and engine_start/build_args (engine_proc.c) run on the
 * controller thread only too; probe threads get a copy (reach plan, diagnosis
 * jobs). */
int block_ips_get(char out[8][16], int *known);
/* app.c: state updates (worker thread -> UI), probing, exit */
void set_state(state_kind_t k, const wchar_t *status, const wchar_t *detail);
/* ok/ms: one entry per watched host, the built-in targets (g_targets) first,
 * then the user's sites (g_sites); NULL: every row unknown. */
void set_targets_ui(const int *ok, const int *ms);
/* The rows after the lists changed: known results kept, mark (NULL: none)
 * shown as opening (ctl_keep_rows). */
void targets_ui_keep(const wchar_t *mark);
int  notify(const wchar_t *title, const wchar_t *text);
int  targets_score(int *avg_ms);
/* 3.0.0: the last probe round of the built-in targets as measured: how many
 * of the counting ones opened, how many count (reach.h; unreachable ones do
 * not), and (all, may be NULL) how many opened in all. */
void targets_last_raw(int *opened, int *counting, int *all);
int  stop_controller(DWORD wait_ms);
void apply_pending_payment(int controller_stopped);
void ui_hide_for_exit(void);
/* Any thread, advisory (the controller checks again when it pops the
 * command): the controller waits for work - no activity, no command queued,
 * no deferred work, no pending network change, no interrupted start, no
 * site test to repeat. */
int  app_controller_idle(void);
int  app_conflict_hold(void);           /* the conflicting-service question is open */
/* post_cmd, but only when app_controller_idle() holds at that moment (checked
 * and queued under g_lock); 0 = not posted. */
unsigned post_cmd_if_idle(LONG cmd, LONG arg);
/* Controller: protection back on after an update that was not installed
 * (or rolled back): the normal start (nothing while paused). */
void app_protection_restart(void);
/* Controller: an automatic install now would interrupt work: an
 * interrupted start, deferred work or a network change waits. */
int  app_update_blocked(void);
/* Controller: the minutes a timed pause still has (ctl_pause_left_minutes,
 * 1..1440), 0 when not paused or untimed: an update's hand-over passes them
 * on as --start-paused-for N (3.0.0). */
long app_pause_minutes_left(void);

/* log.c */
extern CRITICAL_SECTION g_log_lock;
void log_write(const char *data, DWORD len);
void log_line(const char *fmt, ...);
void log_rotate(void);

/* config.c: g_targets are the built-in control targets (the defaults that
 * ini Targets= names): only they decide whether a preset works; g_sites are
 * the user's sites (ini Sites= plus any other Targets= name, "Sitelerim"):
 * probed and shown, never deciding. g_ntargets >= 1,
 * g_ntargets <= PROBE_MAX_HOSTS - 2, g_ntargets + g_nsites <= PROBE_MAX_HOSTS. */
extern const wchar_t *g_targets[PROBE_MAX_HOSTS], *g_sites[PROBE_MAX_HOSTS], *g_control[PROBE_MAX_HOSTS];
extern int g_ntargets, g_nsites, g_ncontrol;
int  ini_int(const wchar_t *key, int def);
void ini_str(const wchar_t *key, wchar_t *out, DWORD cap);   /* "" when missing */
void ini_set_str(const wchar_t *key, const wchar_t *v);     /* v NULL: removed */
void config_load(void);
void config_save(void);
/* 3.0.0 home (controller thread, CMD_AUTOSTART_OFFERED): the first-run
 * autostart offer was answered; ini AutostartOffered=1, g_ui.autostart_offered.
 * An ini without the key reads as offered when it holds any learned network
 * ([net_*] section: an installation from before 3.0.0), else as not offered;
 * the first config_save writes what was read (like every other key). */
void config_autostart_offered(void);
int  targets_add(const wchar_t *host);      /* a user site; 1 added or already watched */
/* a user site only (controller thread, CMD_SITE_REMOVE); removed: its full
 * name (may be NULL). See config.c. */
enum { TARGETS_RM_DONE = 1, TARGETS_RM_ABSENT = 0, TARGETS_RM_BUILTIN = -1, TARGETS_RM_FAILED = -2 };
int  targets_remove(const wchar_t *host, wchar_t *removed, size_t cap);

/* engine_proc.c */
extern PROCESS_INFORMATION g_engine;
extern char g_running_args[1024];
extern HANDLE g_engine_active;
extern volatile LONG g_engine_err;
void engine_stop(void);
int  engine_alive(void);
/* The engine's last "Reset distance" note (the last engine started), -1 = none / unknown. */
void engine_reset_distance(int *blocker_hops, int *server_hops);
/* A duplicate of the running engine's process handle (SYNCHRONIZE) for the
 * controller's wait, or NULL; the caller closes it. Unlike g_engine.hProcess
 * it cannot be closed under the wait by engine_stop on another thread. */
HANDLE engine_wait_handle(void);
/* Held while the engine's pipe ends are inheritable. Every other
 * CreateProcess in the app uses bInheritHandles=FALSE; one that ever needs
 * TRUE must hold this lock around it (or use its own handle list). */
void engine_spawn_lock(void);
void engine_spawn_unlock(void);
/* engine_start results: 1 the filter is active, 0 failed (g_engine_err may
 * be set), -1 cancelled through the event of engine_set_cancel_event (no
 * engine runs then). Note -1 is non-zero: test "== ENGINE_START_OK". */
#define ENGINE_START_OK         1
#define ENGINE_START_FAILED     0
#define ENGINE_START_CANCELLED (-1)
int  engine_start(int preset, int dns);
/* ev: a MANUAL-reset event (only waited on here, never reset) that makes
 * engine_start give up promptly; NULL = none (the default). It must stay
 * valid until it is replaced or cleared. */
void engine_set_cancel_event(HANDLE ev);
/* g_engine_err codes set by the app itself when the engine process could not
 * be started safely (application-defined: bit 29, never a Windows code);
 * engine_fatal treats them like driver errors: no preset can fix them. */
#define ENGINE_ERR_JOB   0x20000101L   /* not inside the job object */
#define ENGINE_ERR_IMAGE 0x20000102L   /* not the locked exe (path or image check) */
#define ENGINE_ERR_SPAWN 0x20000103L   /* CreateProcess failed */
const wchar_t *windivert_error_text(long e);

/* autostart.c */
DWORD run_hidden(const wchar_t *exe, const wchar_t *args);
void autostart_query(void);
void autostart_migrate(void);

/* update.c */
DWORD WINAPI update_thread(LPVOID u);
void update_init(void);                  /* app_main, before any thread */
/* app_main, before the window and the controller: a verified staged update
 * is installed now (nothing runs yet). Returns only when this process goes
 * on (nothing staged, refused, or rolled back); exits after a confirmed
 * hand-over. */
void update_at_start(int quiet);
/* Controller: CMD_UPDATE (arg UPD_CMD_*). 0 = the controller must end (the
 * new version runs, or the process is exiting). */
int  update_command(LONG arg);
void update_check_request(int how);      /* controller: CMD_UPDATE_CHECK (UPD_CHECK_*) */
void update_start_thread(void);          /* app_main: the update thread */
/* exit / uninstall / after a hand-over: no stage write starts any more, the
 * thread is joined (bounded; g_quit_event must be set) */
void update_shutdown(DWORD wait_ms);
/* app_main, before the engine, whatever AutoUpdate says: an install that a
 * killed process left open is completed or undone (system.c's journal) */
void update_repair_at_start(void);
void update_setting_changed(void);       /* controller: after CMD_AUTOUPDATE */
/* app.c's main: this process was started by an update (handover.h) */
void update_started_by_handover(const char *from, int confirmed);

/* selftest.c */
extern int g_selftest;
void selftest_finish(void);

#endif
