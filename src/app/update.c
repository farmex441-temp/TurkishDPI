/*
 * TurkishDPI - automatic updates: the update thread (check GitHub on a
 * schedule, download and verify off the controller, stage the files in the
 * admin-only folder, watch for a moment that interrupts nobody), the install
 * from the stage on the controller thread with the hand-over to the new
 * version and its rollback, the install of a staged update at start (before
 * the engine), the repair of a transaction a killed process left open, and
 * the restart / exit on the UI thread. Files: system.c; decisions:
 * updplan.c; the hand-over itself: handover.c.
 *
 *   automatic ("Otomatik güncelle" on, default)        one-click (off)
 *   check every 6 h (jitter, back-off on failures)     the same check
 *   download + verify + stage at once                  banner "Güncelle →"
 *   install at the next start (before the engine), or  click: download + verify
 *   while the screen has been locked for a minute, or  + stage, then install
 *   "Şimdi kur →" (updplan_moment: never in a game)
 *
 * Install: engine stopped, files swapped (all or nothing, journaled),
 * window and tray icon away, the new exe started with --updated-from, an
 * inherited ready event and the inherited single-instance mutex (the name
 * never disappears); it confirms once its controller runs. Confirmed: the
 * old process exits. Not confirmed within HANDOVER_WAIT_MS (90 s), or it
 * exited: it is ended, the previous files are put back, the tag gets a
 * strike (UpdateFailedTag / UpdateFailedCount / UpdateFailedKind; a slow
 * start gets a second chance at the next start, anything else and a second
 * strike block the tag until a newer release or a click), tray icon and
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
static HANDLE g_upd_thread;               /* the update thread (update_shutdown joins it) */
static volatile LONG g_upd_req;           /* REQ_* bits */
#define REQ_CHECK    1                    /* check now (the user asked)              */
#define REQ_DOWNLOAD 2                    /* download + install (a click, one-click) */
#define REQ_SETTING  4                    /* "Otomatik güncelle" changed             */
static volatile LONG g_staged_tick;       /* GetTickCount() when staged, 0 none      */
static volatile LONG g_fails;             /* consecutive failures (update thread; the controller adds install failures) */
/* This run gave up installing automatically (a WinDivert file was in use,
 * or the new version was too slow once): the next start or a click does it. */
static volatile LONG g_next_start_only;

/* g_fails after one result (updplan_fails_after); the controller (install
 * failures) and the update thread both write it. Returns the new count. */
static int fails_note(int result) {
    LONG o, n;
    do {
        o = g_fails;
        n = (LONG)updplan_fails_after((int)o, result);
    } while (InterlockedCompareExchange(&g_fails, n, o) != o);
    return (int)n;
}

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
    g_ui.update_current = 0;          /* a release is known, or the check / install failed */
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

/* The banner line for a stage-1 failure, by its kind (system.c's why). */
static const wchar_t *stage_failure_text(const char *why) {
    if (!strncmp(why, "download", 8)) return L"Güncelleme indirilemedi";
    if (strstr(why, "stage") || strstr(why, "write") || strstr(why, "stopped"))
        return L"Güncelleme kaydedilemedi";
    return L"Güncelleme doğrulanamadı";
}

/* ---------- ini memory of a release that failed ---------- */
static void to_utf8(const wchar_t *w, char *out, size_t cap) {
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL)) out[0] = 0;
}

typedef struct { char tag[32]; int strikes; int package; } failed_t;   /* package: refused, never started */

static void failed_read(failed_t *f) {
    wchar_t w[32];
    ini_str(L"UpdateFailedTag", w, 32);
    to_utf8(w, f->tag, sizeof(f->tag));
    f->strikes = ini_int(L"UpdateFailedCount", f->tag[0] ? UPDPLAN_STRIKES : 0);   /* 2.1.0 memory without a count: blocked */
    ini_str(L"UpdateFailedKind", w, 32);
    f->package = !wcscmp(w, L"package");
}

static void failed_clear(void) {
    ini_set_str(L"UpdateFailedTag", NULL);
    ini_set_str(L"UpdateFailedCount", NULL);
    ini_set_str(L"UpdateFailedKind", NULL);
}

/* A strike for tag; returns the count now stored. */
static int failed_strike(const wchar_t *tag, int outcome, int package) {
    failed_t f;
    char t[32];
    wchar_t b[12];
    int n;
    failed_read(&f);
    to_utf8(tag, t, sizeof(t));
    n = updplan_strike(!strcmp(t, f.tag) ? f.strikes : 0, outcome);
    _snwprintf(b, 11, L"%d", n);
    b[11] = 0;
    ini_set_str(L"UpdateFailedTag", tag);
    ini_set_str(L"UpdateFailedCount", b);
    ini_set_str(L"UpdateFailedKind", package ? L"package" : L"start");
    return n;
}

/* The banner line for a blocked tag: "{tag} kurulamadı" (a rolled-back
 * start) or "{tag} dosyası eksik" (the package lacked a file). The notice is
 * one line beside "Yeniden dene" and must fit with a tag as long as
 * "v12.10.11" (V3-SPEC 10, notice.upd.rolledback / notice.upd.package); the
 * log keeps the full story. */
static void ui_blocked(const wchar_t *tag, int package) {
    ui_failed(tag, package ? L"%ls dosyası eksik" : L"%ls kurulamadı");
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

/* The foreground window is the desktop or the taskbar (or there is none):
 * no application - a windowed game included - is in front. */
static int shell_foreground(void) {
    wchar_t cls[32];
    HWND w = GetForegroundWindow();
    if (!w) return 1;
    if (!GetClassNameW(w, cls, 32)) return 0;
    return !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd");
}

/* Every 15 s while an update is staged (automatic mode): install now? */
static void consider_install(void) {
    static int last = -1;
    static DWORD np_since;                 /* QUNS_NOT_PRESENT seen without a break since */
    updplan_facts_t f;
    LONG st = g_staged_tick;
    int m;
    DWORD now = GetTickCount();
    if (!st) { np_since = 0; return; }
    f.auto_mode = g_auto_update;
    f.user_asked = 0;
    f.next_start_only = g_next_start_only != 0;
    f.controller_busy = !app_controller_idle();
    f.conflict_hold = app_conflict_hold();
    f.quns = quns_now();
    if (f.quns == UPDPLAN_QUNS_NOT_PRESENT) {
        if (!np_since) np_since = now | 1;
        f.not_present_ms = now - np_since;
    } else {
        np_since = 0;
        f.not_present_ms = 0;
    }
    f.window_in_use = ui_window_in_use();
    f.shell_foreground = shell_foreground();
    f.idle_ms = idle_ms_now();
    f.staged_ms = now - (DWORD)st;
    m = updplan_moment(&f);
    if (m != last) {
        log_line("update: moment: %s (quns %d)", updplan_moment_name(m), f.quns);
        last = m;
    }
    if (m == UPDPLAN_INSTALL && post_cmd_if_idle(CMD_UPDATE, UPD_CMD_AUTO))
        log_line("update: %s, installing", f.quns == UPDPLAN_QUNS_NOT_PRESENT
                                               ? "nobody at the screen for a minute" : "a week staged, an idle desktop");
}

/* ---------- check + stage (update thread) ---------- */
/* Drops the staged update (withdrawn, replaced, or not newer any more). */
static void drop_stage(const char *why) {
    log_line("update: staged update dropped (%s)", why);
    sys_update_unstage(g_stage_dir);
    InterlockedExchange(&g_staged_tick, 0);
}

/* user: the user asked (a click); install_after: a one-click download whose
 * install follows at once. */
static void check_and_stage(int user, int install_after) {
    wchar_t tag[32], staged[32];
    char tag_a[32], staged_a[32];
    failed_t fl;
    const char *why = "";
    int r, have_stage;
    unsigned long long now;
    EnterCriticalSection(&g_lock);
    g_ui.update_current = 0;          /* "· güncel" only for the answer of this check */
    LeaveCriticalSection(&g_lock);
    r = sys_check_update(tag, 32);
    now = unix_now();
    {
        wchar_t b[24];
        _snwprintf(b, 23, L"%I64u", now);
        b[23] = 0;
        ini_set_str(L"UpdateLastCheck", b);   /* last attempt, whatever came of it */
    }
    if (r < 0) {
        int n = fails_note(UPDPLAN_R_FAILED);
        log_line("update: check failed (%d in a row)", n);
        /* a staged update stays offered: the check does not matter for it */
        if (g_staged_tick && !install_after) {
            if (user && sys_update_staged(g_stage_dir, staged, 32)) ui_ready(staged);
            return;
        }
        if (updplan_show_failure(user || install_after, n))
            ui_failed(NULL, L"Güncellemeler denetlenemedi");
        return;
    }
    EnterCriticalSection(&g_lock);
    g_ui.update_checked = (long long)now;
    g_ui.update_current = r == 0;     /* r > 0: a newer release is known */
    LeaveCriticalSection(&g_lock);
    /* g_fails is reset only when nothing is left to do or the release is
     * staged: a download/verify failure after a successful check keeps
     * counting (back-off, banner after UPDPLAN_SHOW_FAILS) */
    have_stage = sys_update_staged(g_stage_dir, staged, 32);
    to_utf8(have_stage ? staged : L"", staged_a, sizeof(staged_a));
    if (r == 0) {
        fails_note(UPDPLAN_R_DONE);
        log_line("update: up to date");
        /* a staged or offered release that is no longer newer (withdrawn) goes */
        if (have_stage && !updplan_keep_staged(0, "", staged_a)) drop_stage("the release is not newer any more");
        ui_update_clear();
        return;
    }
    to_utf8(tag, tag_a, sizeof(tag_a));
    if (have_stage && !updplan_keep_staged(1, tag_a, staged_a)) {
        drop_stage("another release is the latest now");
        have_stage = 0;
    }
    failed_read(&fl);
    if (updplan_failed_cleared(tag_a, fl.tag)) {
        log_line("update: %s is newer than the failed %s: tried again", tag_a, fl.tag);
        failed_clear();
        failed_read(&fl);
    }
    if (!updplan_tag_allowed(tag_a, fl.tag, fl.strikes)) {
        if (!user && !install_after) {
            fails_note(UPDPLAN_R_DONE);       /* nothing to fetch: not a failure of this run */
            log_line("update: %s failed before: not installed automatically", tag_a);
            if (have_stage) drop_stage("its release failed before");
            ui_blocked(tag, fl.package);
            return;
        }
        log_line("update: %s failed before; tried again on request", tag_a);
        failed_clear();
    }
    if (!g_auto_update && !install_after) {           /* one-click mode: offer it */
        fails_note(UPDPLAN_R_DONE);
        log_line("update: %s available", tag_a);
        if (have_stage) InterlockedExchange(&g_staged_tick, (LONG)(GetTickCount() | 1));
        ui_update(tag, UPD_UI_OFFER, L"");
        return;
    }
    if (have_stage) {
        log_line("update: %s already staged", tag_a);
    } else {
        if (install_after) ui_update(tag, UPD_UI_BUSY, L"");
        log_line("update: downloading %s", tag_a);
        if (!sys_update_stage(tag, g_stage_dir, &why)) {
            int n = fails_note(UPDPLAN_R_FAILED);
            log_line("update: failed (%s) (%d in a row)", why, n);
            if (updplan_show_failure(user || install_after, n))
                ui_failed(tag, stage_failure_text(why));
            else if (install_after)
                ui_update(tag, UPD_UI_OFFER, L"");
            return;
        }
        log_line("update: %s downloaded, verified and staged", tag_a);
    }
    fails_note(UPDPLAN_R_DONE);
    if (!g_staged_tick) InterlockedExchange(&g_staged_tick, (LONG)(GetTickCount() | 1));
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
    sys_update_cleanup_in(g_stage_dir, g_exe);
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
        /* staged: watch for a locked screen (a minute without a break) */
        if (g_staged_tick && g_auto_update && !g_next_start_only && wait > 15000) wait = 15000;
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
             * so a failed release stays remembered) */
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

void update_start_thread(void) {
    g_upd_thread = CreateThread(NULL, 64 * 1024, update_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
}

void update_shutdown(DWORD wait_ms) {
    /* g_quit_event is set by the caller (stop_controller): the thread ends at
     * its next wait; a download in a blocking call may take longer - then
     * at least no stage write starts any more */
    sys_update_stage_stop();
    if (g_upd_thread && WaitForSingleObject(g_upd_thread, wait_ms) != WAIT_OBJECT_0)
        log_line("update: update thread still busy at exit (no stage write starts)");
}

static void wake(LONG bits) {
    InterlockedOr(&g_upd_req, bits);
    if (g_upd_wake) SetEvent(g_upd_wake);
}

void update_check_request(int how) {
    wchar_t tag[32];
    int state;
    EnterCriticalSection(&g_lock);
    wcscpy(tag, g_ui.update_tag);
    state = g_ui.update_tag[0] ? g_ui.update_state : -1;
    LeaveCriticalSection(&g_lock);
    if (how == UPD_CHECK_RETRY && state == UPD_UI_FAILED && !g_auto_update && tag[0] && wcscmp(tag, L"-")) {
        /* "Yeniden dene" in one-click mode after a failed download or
         * install: download and install again, as the first click did */
        ui_update(tag, UPD_UI_BUSY, L"");
        log_line("update: retry requested");
        wake(REQ_DOWNLOAD);
        return;
    }
    if (how != UPD_CHECK_AUTO) {
        /* a check only checks: an offered or staged release stays offered */
        if (state != UPD_UI_OFFER && state != UPD_UI_STAGED) ui_update(tag[0] ? tag : L"-", UPD_UI_BUSY, L"");
        log_line("update: check requested");
        wake(REQ_CHECK);
        return;
    }
    wake(REQ_CHECK);
}

void update_setting_changed(void) {
    log_line("update: automatic updates %s", g_auto_update ? "on" : "off");
    wake(REQ_SETTING);
}

/* ---------- the hand-over (controller thread, or app_main at start) ---------- */
/* The killed child's tray icon would stay in the notification area until the
 * mouse passes over it: remove it while its window still exists. */
static BOOL CALLBACK child_tray_proc(HWND w, LPARAM lp) {
    DWORD pid = 0;
    wchar_t cls[32];
    GetWindowThreadProcessId(w, &pid);
    if (pid == (DWORD)lp && GetClassNameW(w, cls, 32) && !wcscmp(cls, L"TurkishDPI_main")) {
        NOTIFYICONDATAW n;
        ZeroMemory(&n, sizeof(n));
        n.cbSize = sizeof(n);
        n.hWnd = w;
        n.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &n);
        return FALSE;
    }
    return TRUE;
}

/* Starts the installed version and waits for it. 1 confirmed (txn
 * committed, stage removed; the caller exits), 0 rolled back (*g_self_exe
 * locked again; *outcome UPDPLAN_HO_*), -1 the old files could not be put
 * back. The single-instance mutex is never released: the child inherits it
 * (--instance-mutex) and this process keeps its own handle until it exits,
 * so no other instance can start in between.
 * paused: the new process comes up paused; during a timed pause (controller
 * thread: app_pause_minutes_left) with the minutes left ("--start-paused
 * --start-paused-for N", 3.0.0), so it resumes when this one would have. A
 * rollback leaves this process running with its own timer untouched. */
static int hand_over(upd_txn_t *txn, const wchar_t *tag, int quiet, int paused, int *outcome) {
    handover_t h;
    wchar_t args[64], timed[32];
    const char *why = "";
    int started, r = -1;
    long left = paused ? app_pause_minutes_left() : 0;
    void *self = INVALID_HANDLE_VALUE;
    char tag_a[32];
    *outcome = UPDPLAN_HO_HARD;
    to_utf8(tag, tag_a, sizeof(tag_a));
    timed[0] = 0;
    if (left >= 1 && left <= HANDOVER_PAUSE_MAX_MIN) {
        _snwprintf(timed, 31, L" --start-paused-for %ld", left);
        timed[31] = 0;
    }
    _snwprintf(args, 63, L"%ls%ls%ls%ls", quiet ? L"--tray" : L"", quiet && paused ? L" " : L"",
               paused ? L"--start-paused" : L"", paused ? timed : L"");
    args[63] = 0;
    if (timed[0] && paused) log_line("update: the timed pause is handed over (%ld minute(s) left)", left);
    engine_spawn_lock();               /* no other inheritable handle meanwhile */
    started = handover_start(g_exe, args, TURKISHDPI_VERSION_A, (HANDLE)sys_update_txn_lock(txn), g_mutex, &h);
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
        failed_clear();
        return 1;
    }
    if (started) {
        *outcome = r == 0 ? UPDPLAN_HO_HARD : UPDPLAN_HO_TIMEOUT;
        log_line("update: %s %s: ending it and rolling back", tag_a,
                 r == 0 ? "exited before confirming" : "did not confirm in time");
        EnumWindows(child_tray_proc, (LPARAM)h.pid);
        handover_kill(&h);
        handover_close(&h);
    }
    if (!sys_update_rollback(txn, &self, &why)) {
        log_line("update: rollback failed (%s)", why);
        return -1;
    }
    g_self_exe = (HANDLE)self;
    log_line("update: rolled back to " TURKISHDPI_VERSION_A);
    return 0;
}

/* After a rollback: the strike, and what stays staged. */
static void after_rollback(const wchar_t *tag, int outcome) {
    char tag_a[32];
    int n = failed_strike(tag, outcome, 0);
    to_utf8(tag, tag_a, sizeof(tag_a));
    if (n < UPDPLAN_STRIKES) {
        /* too slow once: kept staged for the next start - not a minute later */
        InterlockedExchange(&g_next_start_only, 1);
        log_line("update: %s was too slow to confirm (strike %d of %d): tried again at the next start", tag_a, n,
                 UPDPLAN_STRIKES);
        ui_failed(tag, L"%ls açılamadı; sonraki açılışta denenecek");
    } else {
        sys_update_unstage(g_stage_dir);
        InterlockedExchange(&g_staged_tick, 0);
        log_line("update: %s is not installed automatically again (strike %d)", tag_a, n);
        ui_blocked(tag, 0);
    }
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
        engine_spawn_lock();
        if (handover_start(g_exe, L"--tray", TURKISHDPI_VERSION_A, (HANDLE)lock, g_mutex, &h)) {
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
            EnumWindows(child_tray_proc, (LPARAM)h.pid);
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
    char tag_a[32];
    failed_t fl;
    const char *why = "";
    upd_txn_t *txn = NULL;
    int busy = 0, r, quiet, paused = g_paused, shown, outcome;
    if (!user && g_next_start_only) return 1;
    if (!sys_update_staged(g_stage_dir, tag, 32)) {
        log_line("update: nothing verified is staged");
        InterlockedExchange(&g_staged_tick, 0);
        ui_update_clear();
        return 1;
    }
    to_utf8(tag, tag_a, sizeof(tag_a));
    failed_read(&fl);
    if (!user && !updplan_tag_allowed(tag_a, fl.tag, fl.strikes)) return 1;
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
        switch (hand_over(txn, tag, quiet, paused, &outcome)) {
        case 1:
            InterlockedExchange(&g_quitting, 1);
            PostMessageW(ui_hwnd(), WM_UPDATE_DONE, UPD_DONE_EXIT, 0);
            return 0;
        case 0:
            after_rollback(tag, outcome);
            PostMessageW(ui_hwnd(), WM_UPDATE_DONE, UPD_DONE_RESTORE, shown);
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
        /* the set could not be replaced now: kept for the next start, and no
         * further automatic attempt in this run (each would stop the engine) */
        InterlockedExchange(&g_next_start_only, 1);
        log_line("update: %s stays staged for the next start (no further automatic attempt in this run)", tag_a);
        ui_ready(tag);
    } else if (r == -1) {
        /* a package that lacks what this system needs: refused as such */
        failed_strike(tag, UPDPLAN_HO_HARD, 1);
        InterlockedExchange(&g_staged_tick, 0);
        sys_update_unstage(g_stage_dir);
        ui_blocked(tag, 1);
    } else {
        /* broken (a staged file changed): fetched again later */
        InterlockedExchange(&g_staged_tick, 0);
        sys_update_unstage(g_stage_dir);
        if (updplan_show_failure(user, fails_note(UPDPLAN_R_FAILED))) ui_failed(tag, L"Güncelleme kurulamadı");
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
void update_repair_at_start(void) {
    const char *what = "";
    int r = sys_update_repair(g_stage_dir, g_exe, &what);
    if (r == 4) log_line("update: %s", what);
    else if (r) log_line("update: an interrupted install was found: %s", what);
}

void update_at_start(int quiet) {
    wchar_t tag[32];
    char tag_a[32];
    failed_t fl;
    const char *why = "";
    upd_txn_t *txn = NULL;
    int busy = 0, r, outcome;
    if (!g_auto_update) return;               /* one-click mode: the thread offers it */
    if (!sys_update_staged(g_stage_dir, tag, 32)) return;
    to_utf8(tag, tag_a, sizeof(tag_a));
    failed_read(&fl);
    if (!updplan_tag_allowed(tag_a, fl.tag, fl.strikes)) {
        sys_update_unstage(g_stage_dir);
        return;
    }
    log_line("update: %s is staged: installed before the engine starts", tag_a);
    log_line("update: installing %s (at start)", tag_a);
    r = sys_update_install_staged(g_stage_dir, (void **)&g_self_exe, g_exe, &txn, &busy, &why);
    if (r == 1) {
        switch (hand_over(txn, tag, quiet, 0, &outcome)) {
        case 1:
            log_line("exit (updated)");
            ExitProcess(0);
            return;   /* not reached */
        case 0:
            after_rollback(tag, outcome);
            return;
        default:
            broken(0);
            return;
        }
    }
    log_line("update: not installed at start (%s)", why);
    if (r == -2) { broken(0); return; }
    if (r == -1) {
        failed_strike(tag, UPDPLAN_HO_HARD, 1);
        sys_update_unstage(g_stage_dir);
    } else if (!busy) {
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
    update_shutdown(3000);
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
