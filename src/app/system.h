#ifndef TURKISHDPI_SYSTEM_H
#define TURKISHDPI_SYSTEM_H
#include <stddef.h>
#include <wchar.h>

int  sys_find_rival(wchar_t *name_out, size_t cap);   /* another bypass/VPN tool running */
int  sys_proxy_broken(void);                           /* manual proxy -> dead local port */
int  sys_proxy_repair(void);
/* The latest GitHub release: 1 newer than this build (tag_out = its tag),
 * 0 up to date, -1 the check failed (network, no answer). */
int  sys_check_update(wchar_t *tag_out, size_t cap);
void sys_uninstall(const wchar_t *data_dir);
/* admin-owned, protected DACL; users_read for folders users must run from */
int  sys_secure_dir(const wchar_t *dir, int users_read);
/* objects this process creates are owned by Administrators */
int  sys_set_default_owner(void);
/* Protected %ProgramFiles%\TurkishDPI copy used by the elevated logon task. */
int  sys_install_dir(wchar_t *out, size_t cap);
/* self_exe: handle to the running exe file (see g_self_exe in app.c) */
/* existing / existing_ver: the verdict on the protected copy that was there
 * before this call - checked by the rules used for a copy it makes (folder
 * secured; exe, DLL and the driver this system loads present, plain
 * single-link Administrators/SYSTEM-owned files; for a copy not newer than
 * this build, DLL and drivers matching this build's pins - a newer copy is
 * judged by structure only): 1 complete, 0 not (or not checked), -1 cannot
 * tell (a file stayed held by another process); its exe's file version. */
int  sys_install_copy(void *self_exe, const wchar_t *running_exe, wchar_t *installed_exe, size_t cap,
                      int *existing, unsigned long long *existing_ver);
/* What the existing logon task runs (sys_task_command_kind). */
enum { AS_TASK_NONE = 0, AS_TASK_PROTECTED, AS_TASK_ELSEWHERE, AS_TASK_UNREADABLE };
int  sys_task_command_kind(const char *xml, size_t len, const wchar_t *installed_exe);
/* What to do with the logon task after sys_install_copy (pure):
 *   REGISTER           the copy is this exe's: (re-)register the task for it
 *   REGISTER_EXISTING  the copy failed, but the protected copy that is there
 *                      is complete and at least 2.0.0: (re-)register for it
 *   KEEP               the copy failed, the one there cannot be judged now
 *                      (existing = -1) and the task is known to run it
 *   DELETE             a task exists and nothing above applies
 *   NONE               no task and nothing to register
 * task: AS_TASK_*; pass AS_TASK_UNREADABLE for "exists, not looked at". */
enum { AS_PLAN_NONE = 0, AS_PLAN_REGISTER, AS_PLAN_REGISTER_EXISTING, AS_PLAN_DELETE, AS_PLAN_KEEP };
int  sys_autostart_plan(int copy_ok, int existing, unsigned long long existing_ver, int task);
void sys_uninstall_install_dir(const wchar_t *running_exe);
/*
 * ---------- updates (system.c) ----------
 * Stage 1 (update thread): download release tag (e.g. L"v2.1.1") - checksums
 * and package, the package checked against SHA256SUMS.txt, the exe checked
 * (this CPU, file version == tag, newer than this build) - and stage the
 * files with a manifest in stage_dir (the admin-only %ProgramData%\TurkishDPI
 * \update, secured with sys_secure_dir rules). Downloads have a budget (30 s
 * checksums, 3 min package) checked before every blocking network call; one
 * call started just before the budget ends can still run past it (worst case
 * per call: http_get in system.c). 1 staged, 0 failed (stage left empty).
 * why: short English reason for the log (static text, update thread only).
 */
int  sys_update_stage(const wchar_t *tag, const wchar_t *stage_dir, const char **why);
/* 1 if stage_dir holds a complete staged update whose files match its
 * manifest (and the copy this process kept in memory), for a version newer
 * than this build: tag_out = its tag. 0 otherwise; what was there and did
 * not verify (or is not newer any more) is removed. */
int  sys_update_staged(const wchar_t *stage_dir, wchar_t *tag_out, size_t cap);
void sys_update_unstage(const wchar_t *stage_dir);

/*
 * Stage 2 (controller; the engine must be stopped): installs the staged
 * update into the running exe's folder - the exe and the WinDivert files the
 * package changes, all or nothing (system.c, upd_install_files).
 * self_exe: the running exe's lock handle (read, no write/delete sharing, as
 * lock_self_exe opens it); given up on success; on 0/-1 *self_exe is again a
 * valid lock of the running exe (possibly another handle, one that also has
 * DELETE access).
 * Returns 1 with *txn: the new files are in place, the old ones moved aside
 * and held; sys_update_txn_lock is the new exe locked read-only without
 * write/delete sharing. Start it, then sys_update_commit (it came up) or
 * sys_update_rollback (it did not). 0 failed, nothing changed (*busy: a
 * WinDivert file was in use: keep the update staged for the next start);
 * a staged file that did not verify is removed. -1 refused (the package lacks
 * WinDivert.dll or this system's driver). -2 a file could not be put back or
 * the running exe could not be locked again: *self_exe invalid, the folder
 * is NOT verified - never start what is under the exe's name; try
 * sys_update_recover.
 */
typedef struct upd_txn upd_txn_t;
int  sys_update_install_staged(const wchar_t *stage_dir, void **self_exe, const wchar_t *running_exe,
                               upd_txn_t **txn, int *busy, const char **why);
void *sys_update_txn_lock(upd_txn_t *txn);
/* The new version confirmed its start: the licence/read-me texts are
 * replaced, the old files stay aside (<name>.<n>.old, sys_update_cleanup);
 * frees txn (its lock handle is closed too: keep nothing from it). */
void sys_update_commit(upd_txn_t *txn);
/* The new version did not confirm (its process has ended): the new files
 * are moved aside and the old ones put back. 1 done, *self_exe = the old
 * exe's lock again; 0 not (why). Frees txn either way. */
int  sys_update_rollback(upd_txn_t *txn, void **self_exe, const char **why);
/* After -2: put the staged (verified) exe and WinDivert files in place and
 * lock the exe: 1 with *lock_out (start it), 0 not possible. */
int  sys_update_recover(const wchar_t *stage_dir, const wchar_t *running_exe, void **lock_out, const char **why);
/* At start, before the engine, whatever AutoUpdate says: an install
 * transaction that a killed process left open (journal in the stage folder)
 * is completed (the new exe it put in place runs: missing WinDivert files
 * added from the stage) or undone (the exe it started from runs: the
 * WinDivert files it moved aside put back) - only when the running exe is
 * the very file the journal names, and only for files whose identity is the
 * journaled one (updplan.h, updplan_journal_action / _wd_step). 0 nothing to
 * do, 1 completed, 2 undone (both: files that were not the journaled ones
 * left alone and named in what), 3 journal dropped, no file touched
 * (unusable, 2.1.0's for this folder, or not this exe's and older than
 * UPDPLAN_JOURNAL_KEEP_S), 4 a journal that is not this exe's left in place,
 * no file touched, -1 files in use (tried again next time). Not called in
 * --selftest or in a process an update started (updplan_repair_at_start).
 * Relies on app.c's lock of the running exe (lock_self_exe) being held.
 * what: one line for the log. */
int  sys_update_repair(const wchar_t *stage_dir, const wchar_t *running_exe, const char **what);
/* Exit / uninstall: no stage write starts any more (one in progress ends first). */
void sys_update_stage_stop(void);
/* Removes the leftovers of an update next to the exe (exact names only).
 * sys_update_cleanup_in keeps the "<name>.<n>.old" files that a journal in
 * stage_dir may still need (a repair kept for retry); sys_update_cleanup is
 * the same without a stage folder (tests). */
void sys_update_cleanup_in(const wchar_t *stage_dir, const wchar_t *running_exe);
void sys_update_cleanup(const wchar_t *running_exe);

#endif
