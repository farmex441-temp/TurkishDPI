/*
 * TurkishDPI - automatic updates: the update thread (check GitHub on a
 * schedule, download and verify off the controller, stage the files in the
 * admin-only folder, pick a quiet moment), the install from the stage on the
 * controller thread with the hand-over to the new version and its rollback,
 * the install of a staged update at start (before the engine), and the
 * restart / exit on the UI thread. Files: system.c; decisions: updplan.c;
 * the hand-over itself: handover.c.
 *
 *   automatic ("Otomatik güncelle" on, default)        one-click (off)
 *   check every 6 h (jitter, back-off on failures)     the same check
 *   download + verify + stage at once                  banner "Güncelle →"
 *   install at a quiet moment (updplan_moment) or      click: download + verify
 *   at the next start, or "Şimdi kur →"                + stage, then install
 *
 * Install: engine stopped, files swapped (all or nothing), window and tray
 * icon away, single-instance mutex released, the new exe started with
 * --updated-from and an inherited ready event; it confirms once its
 * controller runs. Confirmed: the old process exits. Not confirmed within
 * HANDOVER_WAIT_MS (or it exited): it is ended, the previous files are put
 * back, the tag is remembered as failed (UpdateFailedTag, not retried
 * automatically; a newer release clears it), the mutex, tray icon and
 * protection come back. No browser is ever opened from here.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "app_int.h"
#include "system.h"
#include "version.h"
#include "updplan.h"
#include "handover.h"

static wchar_t g_stage_dir[MAX_PATH];
static HANDLE g_upd_wake;                 /* auto-reset: a request for the update thread */
static volatile LONG g_upd_req;           /* REQ_* bits */
#define REQ_CHECK    1                    /* check now (the user asked)              */
#define REQ_DOWNLOAD 2                    /* download + install (a click, one-click) */
#define REQ_SETTING  4                    /* "Otomatik güncelle" changed             */
static volatile LONG g_staged_tick;       /* GetTickCount() when staged, 0 none      */
static volatile LONG g_fails;              /* consecutive failures (update thread; the controller adds install failures) */

static unsigned long long unix_now(void) {
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return u.QuadPart / 10000000ull - 11644473600ull;
}

/* ---------- what the window shows ---------- */
static void ui_update(const wchar_t *tag, int state, const wchar_t *why) {
    EnterCriticalSection(&g_lock);
    if (tag) { wcsncpy(g_ui.update_tag, tag, 31); g_ui.update_tag[31] = 0; }
    g_ui.update_state = state;
    if (why) { wcsncpy(g_ui.update_why, why, 63); g_ui.update_why[63] = 0; }
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

static void ui_update_clear(void) {
    EnterCriticalSection(&g_lock);
    g_ui.update_tag[0] = 0;
    g_ui.update_state = UPD_UI_OFFER;
    g_ui.update_why[0] = 0;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

static void ui_failed(const wchar_t *tag, const wchar_t *fmt) {
    wchar_t w[64];
    _snwprintf(w, 63, fmt, tag ? tag : L"");
    w[63] = 0;
    ui_update(tag && tag[0] ? tag : L"-", UPD_UI_FAILED, w);
}

/* The staged/offered state the banner shows for tag. */
static void ui_ready(const wchar_t *tag) {
    ui_update(tag, g_auto_update ? UPD_UI_STAGED : UPD_UI_OFFER, L"");
}

/* ---------- ini memory ---------- */
static void failed_tag(char *out, size_t cap) {
    wchar_t w[32];
    ini_str(L"UpdateFailedTag", w, 32);
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL)) out[0] = 0;
}

static void to_utf8(const wchar_t *w, char *out, size_t cap) {
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL)) out[0] = 0;
}

/* ---------- the moment (update thread) ---------- */
static int quns_now(void) {
    typedef HRESULT (WINAPI *quns_fn)(int *);
    static quns_fn f;
    static int tried;
    int s = 0;
    if (!tried) {   /* shell32 is loaded already (tray icon); Vista and later */
        HMODULE sh = GetModuleHandleW(L"shell32.dll");
        f = sh ? (quns_fn)(void *)GetProcAddress(sh, "SHQueryUserNotificationState") : NULL;
        tried = 1;
    }
    if (!f || FAILED(f(&s))) return UPDPLAN_QUNS_UNKNOWN;
    return s;
}

static DWORD idle_ms_now(void) {
    LASTINPUTINFO li;
    li.cbSize = sizeof(li);
    if (!GetLastInputInfo(&li)) return 0;
    return GetTickCount() - li.dwTime;
}

/* Every minute while an update is staged (automatic mode): install now? */
static void consider_install(void) {
    static int last = -1;
    updplan_facts_t f;
    LONG st = g_staged_tick;
    int m;
    if (!st) return;
    f.auto_mode = g_auto_update;
    f.user_asked = 0;
    f.controller_busy = !app_controller_idle();
    f.conflict_hold = app_conflict_hold();
    f.quns = quns_now();
    f.window_in_use = ui_window_in_use();
    f.idle_ms = idle_ms_now();
    f.staged_ms = GetTickCount() - (DWORD)st;
    m = updplan_moment(&f);
    if (m != last) {
        log_line("update: moment: %s (quns %d, idle %lu s)", updplan_moment_name(m), f.quns,
                 (unsigned long)(f.idle_ms / 1000));
        last = m;
    }
    if (m == UPDPLAN_INSTALL && post_cmd_if_idle(CMD_UPDATE, UPD_CMD_AUTO))
        log_line("update: quiet moment, installing");
}

/* ---------- check + stage (update thread) ---------- */
/* user: the user asked (a click); install_after: a one-click download whose
 * install follows at once. */
static void check_and_stage(int user, int install_after) {
    wchar_t tag[32], staged[32];
    char tag_a[32], failed[32];
    const char *why = "";
    int r = sys_check_update(tag, 32);
    unsigned long long now = unix_now();
    {
        wchar_t b[24];
        _snwprintf(b, 23, L"%I64u", now);
        b[23] = 0;
        ini_set_str(L"UpdateLastCheck", b);   /* last attempt, whatever came of it */
    }
    if (r < 0) {
        InterlockedIncrement(&g_fails);
        log_line("update: check failed (%d in a row)", (int)g_fails);
        /* a staged update stays offered: the check does not matter for it */
        if (g_staged_tick && !install_after) {
            if (user) {
                wchar_t st[32];
                if (sys_update_staged(g_stage_dir, st, 32)) ui_ready(st);
            }
            return;
        }
        if (updplan_show_failure(user || install_after, (int)g_fails))
            ui_failed(NULL, L"Güncellemeler denetlenemedi");
        return;
    }
    EnterCriticalSection(&g_lock);
    g_ui.update_checked = (long long)now;
    LeaveCriticalSection(&g_lock);
    if (r == 0) {
        int stale;
        InterlockedExchange(&g_fails, 0);
        log_line("update: up to date");
        EnterCriticalSection(&g_lock);
        stale = g_ui.update_state == UPD_UI_FAILED || g_ui.update_state == UPD_UI_BUSY;
        LeaveCriticalSection(&g_lock);
        /* nothing newer: an old failure or "checking" line goes */
        if (user || install_after || stale) ui_update_clear();
        else ui_refresh();
        return;
    }
    to_utf8(tag, tag_a, sizeof(tag_a));
    failed_tag(failed, sizeof(failed));
    if (updplan_failed_cleared(tag_a, failed)) {
        log_line("update: %s is newer than the rolled-back %s: tried again", tag_a, failed);
        ini_set_str(L"UpdateFailedTag", NULL);
        failed[0] = 0;
    }
    if (!install_after && !user && !updplan_tag_allowed(tag_a, failed)) {
        log_line("update: %s was rolled back before: not installed automatically", tag_a);
        ui_failed(tag, L"%ls açılmadı; eski sürüme dönüldü");
        return;
    }
    if (user && !updplan_tag_allowed(tag_a, failed)) {
        log_line("update: %s rolled back before; tried again on request", tag_a);
        ini_set_str(L"UpdateFailedTag", NULL);
    }
    if (!g_auto_update && !install_after) {           /* one-click mode: offer it */
        log_line("update: %s available", tag_a);
        InterlockedExchange(&g_fails, 0);
        ui_update(tag, UPD_UI_OFFER, L"");
        return;
    }
    if (sys_update_staged(g_stage_dir, staged, 32) && !wcscmp(staged, tag)) {
        log_line("update: %s already staged", tag_a);
    } else {
        if (install_after) ui_update(tag, UPD_UI_BUSY, L"");
        log_line("update: downloading %s", tag_a);
        if (!sys_update_stage(tag, g_stage_dir, &why)) {
            InterlockedIncrement(&g_fails);
            log_line("update: failed (%s) (%d in a row)", why, (int)g_fails);
            if (updplan_show_failure(user || install_after, (int)g_fails))
                ui_failed(tag, strncmp(why, "download", 8) ? L"Güncelleme doğrulanamadı" : L"Güncelleme indirilemedi");
            else if (install_after)
                ui_update(tag, UPD_UI_OFFER, L"");
            return;
        }
        log_line("update: %s downloaded, verified and staged", tag_a);
    }
    InterlockedExchange(&g_fails, 0);
    InterlockedExchange(&g_staged_tick, (LONG)(GetTickCount() | 1));
    ui_ready(tag);
    if (install_after) post_cmd(CMD_UPDATE, UPD_CMD_STAGED);
}

/* Waits until the first decision (protection up, or offline/error), at
 * most 10 minutes: the check must never delay the engine start. 0 = exit. */
static int wait_protection_decided(void) {
    for (int i = 0; i < 40; i++) {
        state_kind_t k;
        EnterCriticalSection(&g_lock);
        k = g_ui.kind;
        LeaveCriticalSection(&g_lock);
        if (k != ST_STARTING && k != ST_SCANNING) return 1;
        if (WaitForSingleObject(g_quit_event, 15000) == WAIT_OBJECT_0) return 0;
    }
    return 1;
}

DWORD WINAPI update_thread(LPVOID u) {
    unsigned long long last = 0, first;
    wchar_t b[24], tag[32];
    /* one jitter per run: the due time stays put between wake-ups */
    const uint32_t rnd = ((uint32_t)GetTickCount() * 2654435761u) ^ ((uint32_t)GetCurrentProcessId() * 40503u);
    (void)u;
    /* Waits on events instead of sleeping: the thread ends at once on exit,
     * and nothing here looks like a long "sleep to outwait a sandbox". */
    if (WaitForSingleObject(g_quit_event, 20000) == WAIT_OBJECT_0) return 0;
    /* the previous files of an update (gone from memory by now) */
    sys_update_cleanup(g_exe);
    /* an update staged by an earlier run (not installed at start: switched
     * off, or a file was in use) */
    if (sys_update_staged(g_stage_dir, tag, 32)) {
        InterlockedExchange(&g_staged_tick, (LONG)(GetTickCount() | 1));
        ui_ready(tag);
    }
    if (!wait_protection_decided()) return 0;
    ini_str(L"UpdateLastCheck", b, 24);
    last = b[0] ? _wcstoui64(b, NULL, 10) : 0;
    first = unix_now() + UPDPLAN_FIRST_DELAY_S;
    for (;;) {
        HANDLE w[2];
        unsigned long long now = unix_now(), next;
        DWORD wait = INFINITE, r;
        LONG req;
        int periodic = ini_int(L"CheckUpdates", 1) != 0;
        int user_check, setting_check = 0;
        next = updplan_next_check(now, last, (int)g_fails, rnd);
        if (next < first) next = first;
        if (periodic) wait = next <= now ? 0 : next - now > 3600 ? 3600000u : (DWORD)((next - now) * 1000u);
        if (g_staged_tick && g_auto_update && wait > 60000) wait = 60000;   /* look for a quiet moment */
        w[0] = g_quit_event;
        w[1] = g_upd_wake;
        r = WaitForMultipleObjects(2, w, FALSE, wait);
        if (r == WAIT_OBJECT_0 || g_quitting) return 0;
        req = InterlockedExchange(&g_upd_req, 0);
        now = unix_now();
        user_check = (req & REQ_CHECK) != 0;
        if (req & REQ_SETTING) {
            /* the banner follows the switch: staged <-> offered */
            if (sys_update_staged(g_stage_dir, tag, 32)) {
                if (!g_staged_tick) InterlockedExchange(&g_staged_tick, (LONG)(GetTickCount() | 1));
                ui_ready(tag);
            }
            /* switched on: look now (as the schedule would - not a click,
             * so a rolled-back release stays remembered) */
            setting_check = g_auto_update != 0;
        }
        if (req & REQ_DOWNLOAD) {
            check_and_stage(1, 1);
            last = now;
        } else if (user_check || setting_check || (periodic && now >= next)) {
            check_and_stage(user_check, 0);
            last = now;
        }
        if (g_auto_update) consider_install();
    }
}

void update_init(void) {
    _snwprintf(g_stage_dir, MAX_PATH - 1, L"%ls\\update", g_dir);
    g_stage_dir[MAX_PATH - 1] = 0;
    g_upd_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
}

static void wake(LONG bits) {
    InterlockedOr(&g_upd_req, bits);
    if (g_upd_wake) SetEvent(g_upd_wake);
}

void update_check_request(int user) {
    if (user) {
        wchar_t tag[32];
        EnterCriticalSection(&g_lock);
        wcscpy(tag, g_ui.update_tag);
        LeaveCriticalSection(&g_lock);
        ui_update(tag[0] ? tag : L"-", UPD_UI_BUSY, L"");
        /* one-click mode, a known release ("Yeniden dene" after a failed
         * download or install): download and install again, as the first
         * click did */
        if (!g_auto_update && tag[0] && wcscmp(tag, L"-")) {
            log_line("update: retry requested");
            wake(REQ_DOWNLOAD);
            return;
        }
        log_line("update: check requested");
    }
    wake(REQ_CHECK);
}

void update_setting_changed(void) {
    log_line("update: automatic updates %s", g_auto_update ? "on" : "off");
    wake(REQ_SETTING);
}

/* ---------- the hand-over (controller thread, or app_main at start) ---------- */
/* After a rollback: the tag is not tried again automatically. */
static void remember_failed(const wchar_t *tag) {
    ini_set_str(L"UpdateFailedTag", tag);
}

/* Starts the installed version and waits for it. 1 confirmed (txn
 * committed, stage removed; the caller exits), 0 rolled back (*g_self_exe
 * locked again, mutex back), -1 the old files could not be put back. */
static int hand_over(upd_txn_t *txn, const wchar_t *tag, int quiet, int paused) {
    handover_t h;
    wchar_t args[40];
    const char *why = "";
    int started, r = -1, existed = 0;
    void *self = INVALID_HANDLE_VALUE;
    char tag_a[32];
    to_utf8(tag, tag_a, sizeof(tag_a));
    _snwprintf(args, 39, L"%ls%ls%ls", quiet ? L"--tray" : L"", quiet && paused ? L" " : L"",
               paused ? L"--start-paused" : L"");
    args[39] = 0;
    /* the new process must find no running instance */
    if (g_mutex) { CloseHandle(g_mutex); g_mutex = NULL; }
    engine_spawn_lock();               /* no other inheritable handle meanwhile */
    started = handover_start(g_exe, args, TURKISHDPI_VERSION_A, (HANDLE)sys_update_txn_lock(txn), &h);
    engine_spawn_unlock();
    if (started) {
        /* after a click the new window may come to the front (we may: the
         * user just acted in ours); after an automatic install it stays in
         * the tray */
        if (!quiet) AllowSetForegroundWindow(h.pid);
        log_line("update: %s started (pid %lu), waiting for its confirmation", tag_a, (unsigned long)h.pid);
        r = handover_wait(&h, HANDOVER_WAIT_MS);
    } else {
        log_line("update: %s could not be started", tag_a);
    }
    if (r == 1) {
        log_line("update: %s confirmed its start", tag_a);
        handover_close(&h);
        sys_update_commit(txn);
        sys_update_unstage(g_stage_dir);
        return 1;
    }
    if (started) {
        log_line("update: %s %s: ending it and rolling back", tag_a,
                 r == 0 ? "exited before confirming" : "did not confirm in time");
        handover_kill(&h);
        handover_close(&h);
    }
    if (!sys_update_rollback(txn, &self, &why)) {
        log_line("update: rollback failed (%s)", why);
        return -1;
    }
    g_self_exe = (HANDLE)self;
    g_mutex = app_instance_mutex(&existed);
    if (!g_mutex || existed) log_line("update: single-instance lock not taken back%s", existed ? " (another instance)" : "");
    remember_failed(tag);
    sys_update_unstage(g_stage_dir);
    InterlockedExchange(&g_staged_tick, 0);
    log_line("update: rolled back to " TURKISHDPI_VERSION_A "; %s is not installed automatically again", tag_a);
    return 0;
}

/* -2 (or a rollback that failed): the exe's name may not hold the running
 * version. Last resort: the verified staged exe; else tell the user. Never
 * returns. On the controller thread the UI thread does the telling. */
static void broken(int on_controller) {
    void *lock = INVALID_HANDLE_VALUE;
    const char *why = "";
    if (sys_update_recover(g_stage_dir, g_exe, &lock, &why)) {
        handover_t h;
        log_line("update: recovered: the staged version is in place, starting it");
        if (g_mutex) { CloseHandle(g_mutex); g_mutex = NULL; }
        engine_spawn_lock();
        if (handover_start(g_exe, L"--tray", TURKISHDPI_VERSION_A, (HANDLE)lock, &h)) {
            engine_spawn_unlock();
            if (handover_wait(&h, HANDOVER_WAIT_MS) == 1) {
                handover_close(&h);
                sys_update_unstage(g_stage_dir);
                log_line("update: the recovered version confirmed its start");
                if (on_controller) {
                    InterlockedExchange(&g_quitting, 1);
                    PostMessageW(ui_hwnd(), WM_UPDATE_DONE, UPD_DONE_EXIT, 0);
                    return;
                }
                ExitProcess(0);
            }
            handover_kill(&h);
            handover_close(&h);
        } else {
            engine_spawn_unlock();
        }
        CloseHandle((HANDLE)lock);
    }
    log_line("update: broken off and not recoverable (%s)", why);
    if (on_controller) {
        InterlockedExchange(&g_quitting, 1);
        PostMessageW(ui_hwnd(), WM_UPDATE_DONE, UPD_DONE_BROKEN, 0);
        return;
    }
    app_update_done(UPD_DONE_BROKEN, 0);
}

/* Installs the staged update now. user: clicked. 0 = the controller ends. */
static int install_now(int user) {
    wchar_t tag[32];
    char tag_a[32], failed[32];
    const char *why = "";
    upd_txn_t *txn = NULL;
    int busy = 0, r, quiet, paused = g_paused, shown;
    if (!sys_update_staged(g_stage_dir, tag, 32)) {
        log_line("update: nothing verified is staged");
        InterlockedExchange(&g_staged_tick, 0);
        ui_update_clear();
        return 1;
    }
    to_utf8(tag, tag_a, sizeof(tag_a));
    failed_tag(failed, sizeof(failed));
    if (!user && !updplan_tag_allowed(tag_a, failed)) return 1;
    ui_update(tag, UPD_UI_BUSY, L"");
    log_line("update: installing %s (%s)", tag_a, user ? "requested" : "automatic");
    engine_stop();
    r = sys_update_install_staged(g_stage_dir, (void **)&g_self_exe, g_exe, &txn, &busy, &why);
    if (r == 1) {
        /* a click from the open window brings the window back; an automatic
         * install never shows one (--tray) */
        shown = user && IsWindowVisible(ui_hwnd()) && !IsIconic(ui_hwnd());
        quiet = !shown;
        ui_hide_for_exit();
        switch (hand_over(txn, tag, quiet, paused)) {
        case 1:
            InterlockedExchange(&g_quitting, 1);
            PostMessageW(ui_hwnd(), WM_UPDATE_DONE, UPD_DONE_EXIT, 0);
            return 0;
        case 0:
            PostMessageW(ui_hwnd(), WM_UPDATE_DONE, UPD_DONE_RESTORE, shown);
            ui_failed(tag, L"%ls açılmadı; eski sürüme dönüldü");
            app_protection_restart();
            return 1;
        default:
            broken(1);
            return 0;
        }
    }
    log_line("update: failed (%s)", why);
    if (r == -2) {
        broken(1);
        return 0;
    }
    if (r == 0 && busy) {
        /* the set could not be replaced now: kept, tried at the next start */
        log_line("update: %s stays staged for the next start", tag_a);
        ui_ready(tag);
    } else {
        /* refused or broken: fetched again later; a package that is refused
         * as such is not tried again automatically */
        if (r == -1) remember_failed(tag);
        InterlockedExchange(&g_staged_tick, 0);
        sys_update_unstage(g_stage_dir);
        InterlockedIncrement(&g_fails);
        if (updplan_show_failure(user, (int)g_fails) || r == -1) ui_failed(tag, L"Güncelleme kurulamadı");
        else ui_update_clear();
    }
    app_protection_restart();
    return 1;
}

int update_command(LONG arg) {
    if (arg == UPD_CMD_USER) {
        wchar_t tag[32];
        if (sys_update_staged(g_stage_dir, tag, 32)) return install_now(1);
        /* one-click: download first (update thread), install when staged */
        EnterCriticalSection(&g_lock);
        wcscpy(tag, g_ui.update_tag);
        LeaveCriticalSection(&g_lock);
        ui_update(tag[0] ? tag : L"-", UPD_UI_BUSY, L"");
        log_line("update: download requested");
        wake(REQ_DOWNLOAD);
        return 1;
    }
    if (arg == UPD_CMD_AUTO && !g_auto_update) return 1;
    return install_now(arg == UPD_CMD_STAGED);
}

/* ---------- at start ---------- */
void update_at_start(int quiet) {
    wchar_t tag[32];
    char tag_a[32], failed[32];
    const char *why = "";
    upd_txn_t *txn = NULL;
    int busy = 0, r;
    if (!g_auto_update) return;               /* one-click mode: the thread offers it */
    if (!sys_update_staged(g_stage_dir, tag, 32)) return;
    to_utf8(tag, tag_a, sizeof(tag_a));
    failed_tag(failed, sizeof(failed));
    if (!updplan_tag_allowed(tag_a, failed)) {
        sys_update_unstage(g_stage_dir);
        return;
    }
    log_line("update: %s is staged: installed before the engine starts", tag_a);
    log_line("update: installing %s (at start)", tag_a);
    r = sys_update_install_staged(g_stage_dir, (void **)&g_self_exe, g_exe, &txn, &busy, &why);
    if (r == 1) {
        switch (hand_over(txn, tag, quiet, 0)) {
        case 1:
            log_line("exit (updated)");
            ExitProcess(0);
            return;   /* not reached */
        case 0:
            ui_failed(tag, L"%ls açılmadı; eski sürüme dönüldü");
            return;
        default:
            broken(0);
            return;
        }
    }
    log_line("update: not installed at start (%s)", why);
    if (r == -2) { broken(0); return; }
    if (!busy) {
        if (r == -1) remember_failed(tag);
        sys_update_unstage(g_stage_dir);
    }
}

void update_started_by_handover(const char *from, int confirmed) {
    EnterCriticalSection(&g_lock);
    if (!MultiByteToWideChar(CP_UTF8, 0, from, -1, g_ui.updated_from, 16)) g_ui.updated_from[0] = 0;
    g_ui.updated_from[15] = 0;
    LeaveCriticalSection(&g_lock);
    log_line("update: started by version %s (%s)", from, confirmed ? "confirming" : "no valid ready event");
}

/*
 * UI thread, WM_UPDATE_DONE:
 *   UPD_DONE_EXIT     the new version runs: stop what is left and exit;
 *   UPD_DONE_RESTORE  rolled back: the tray icon (and the window, show) again;
 *   UPD_DONE_BROKEN   the previous version could not be put back and the
 *                     staged one did not start: plain text, no browser, exit.
 */
void app_update_done(int how, int show) {
    if (how == UPD_DONE_RESTORE) {
        ui_restore_after_update(show);
        return;
    }
    ui_hide_for_exit();
    apply_pending_payment(stop_controller(5000));
    engine_stop();
    if (how == UPD_DONE_EXIT) {
        log_line("exit (updated)");
        ExitProcess(0);
    }
    log_line("update: stopped; the app must be downloaded again");
    MessageBoxW(NULL, L"Güncelleme tamamlanamadı ve önceki sürüm geri yüklenemedi. TurkishDPI kapatılıyor.\n\n"
                      L"Lütfen TurkishDPI'ı yeniden indirin:\n" TURKISHDPI_RELEASES_URL,
                L"TurkishDPI", MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    ExitProcess(1);
}
