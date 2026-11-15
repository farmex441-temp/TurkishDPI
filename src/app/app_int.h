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
extern char g_block_ips[8][16];
extern int g_n_block_ips;
/* app.c: state updates (worker thread -> UI), probing, exit */
void set_state(state_kind_t k, const wchar_t *status, const wchar_t *detail);
void set_targets_ui(const int *ok, const int *ms);
int  notify(const wchar_t *title, const wchar_t *text);
int  targets_score(int *avg_ms);
int  stop_controller(DWORD wait_ms);
void apply_pending_payment(int controller_stopped);
void ui_hide_for_exit(void);

/* log.c */
extern CRITICAL_SECTION g_log_lock;
void log_write(const char *data, DWORD len);
void log_line(const char *fmt, ...);
void log_rotate(void);

/* config.c */
extern const wchar_t *g_targets[PROBE_MAX_HOSTS], *g_control[PROBE_MAX_HOSTS];
extern int g_ntargets, g_ncontrol;
int  ini_int(const wchar_t *key, int def);
void config_load(void);
void config_save(void);
int  targets_add(const wchar_t *host);

/* engine_proc.c */
extern PROCESS_INFORMATION g_engine;
extern char g_running_args[1024];
extern HANDLE g_engine_active;
extern volatile LONG g_engine_err;
void engine_stop(void);
int  engine_alive(void);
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
void update_install(void);

/* selftest.c */
extern int g_selftest;
void selftest_finish(void);

#endif
