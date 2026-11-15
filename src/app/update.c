/*
 * TurkishDPI - one-click update glue: the update check thread, CMD_UPDATE
 * (update_install, controller thread) and the restart into the new exe
 * (app_update_done, UI thread). Download and install: system.c.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#include "app_int.h"
#include "system.h"
#include "version.h"

/* One-click update: the new exe, opened without write/delete sharing until
 * it has been started (sys_update_install). */
static HANDLE g_update_lock = INVALID_HANDLE_VALUE;

DWORD WINAPI update_thread(LPVOID u) {
    (void)u;
    /* Waits on an event instead of sleeping: the thread ends at once on exit,
     * and nothing here looks like a long "sleep to outwait a sandbox". */
    if (WaitForSingleObject(g_quit_event, 20000) == WAIT_OBJECT_0) return 0;
    /* the previous exe of a one-click update (gone from memory by now) */
    sys_update_cleanup(g_exe);
    if (!ini_int(L"CheckUpdates", 1)) return 0;
    for (;;) {
        wchar_t tag[32];
        if (sys_check_update(tag, 32)) {
            EnterCriticalSection(&g_lock);
            wcscpy(g_ui.update_tag, tag);
            LeaveCriticalSection(&g_lock);
            ui_refresh();
            log_line("update available");
            return 0;
        }
        for (int h = 0; h < 24; h++)   /* once a day, checked hourly */
            if (WaitForSingleObject(g_quit_event, 3600u * 1000u) == WAIT_OBJECT_0) return 0;
    }
}

/* CMD_UPDATE (controller thread): download, verify and put the new release
 * in place; the UI thread then restarts into it (app_update_done). */
void update_install(void) {
    wchar_t tag[32];
    void *lock = INVALID_HANDLE_VALUE;
    const char *why = "";
    int r;
    EnterCriticalSection(&g_lock);
    wcscpy(tag, g_ui.update_tag);
    if (tag[0]) g_ui.update_state = 1;
    LeaveCriticalSection(&g_lock);
    if (!tag[0]) return;
    ui_refresh();
    log_line("update: installing %ls", tag);
    r = sys_update_install(tag, (void **)&g_self_exe, g_exe, &lock, &why);
    if (r == 1) {
        log_line("update: %ls is in place, restarting", tag);
        g_update_lock = (HANDLE)lock;
        InterlockedExchange(&g_quitting, 1);   /* start nothing more: the UI restarts us */
        PostMessageW(ui_hwnd(), WM_UPDATE_DONE, 1, 0);
        return;
    }
    log_line("update: failed (%s)", why);
    if (r == -2) {
        InterlockedExchange(&g_quitting, 1);
        PostMessageW(ui_hwnd(), WM_UPDATE_DONE, 2, 0);
        return;
    }
    EnterCriticalSection(&g_lock);
    g_ui.update_state = 2;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
    /* the release changes WinDivert: that takes the zip from the page */
    if (r == -1) app_open_url(TURKISHDPI_RELEASES_URL);
}

/*
 * UI thread, after update_install: how 1 = the new exe is in place, start it;
 * 2 = the update broke off after the running exe was moved aside.
 * Everything is stopped first and the single-instance mutex released, so the
 * new version (whatever it does at start) finds no running instance.
 */
void app_update_done(int how) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t cmd[MAX_PATH + 32], image[MAX_PATH * 2];
    DWORD il = MAX_PATH * 2;
    /* read before hiding: it decides --tray for the new process */
    int hidden = !IsWindowVisible(ui_hwnd()), started = 0;
    /* window and tray icon away first: the controller is stopping, so its
     * buttons would only post commands nobody runs */
    ui_hide_for_exit();
    apply_pending_payment(stop_controller(5000));
    engine_stop();
    if (how != 1 || g_update_lock == INVALID_HANDLE_VALUE) {
        /* The running exe was moved aside: the file now at its name may not
         * be the verified one, so do not tell the user to open it again. */
        log_line("update: stopped, opening the releases page for a manual download");
        MessageBoxW(NULL, L"Güncelleme tamamlanamadı. TurkishDPI kapatılıyor.\n\n"
                          L"Son sürümü GitHub'daki sürümler sayfasından indirin. "
                          L"Tamam'a basınca sayfa açılır.",
                    L"TurkishDPI", MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
        app_open_url(TURKISHDPI_RELEASES_URL);
        ExitProcess(1);
    }
    if (g_mutex) { ReleaseMutex(g_mutex); CloseHandle(g_mutex); g_mutex = NULL; }
    _snwprintf(cmd, MAX_PATH + 31, L"\"%ls\"%ls", g_exe, hidden ? L" --tray" : L"");
    cmd[MAX_PATH + 31] = 0;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    /* started suspended and resumed only if the process runs exactly the
     * file we wrote and still hold locked */
    if (CreateProcessW(g_exe, cmd, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        /* same file? compared by volume and file ID, not by name (the start
         * path may use 8.3 names) */
        BY_HANDLE_FILE_INFORMATION a, b;
        HANDLE img = INVALID_HANDLE_VALUE;
        if (QueryFullProcessImageNameW(pi.hProcess, 0, image, &il))
            img = CreateFileW(image, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, 0, NULL);
        if (img != INVALID_HANDLE_VALUE && GetFileInformationByHandle(img, &a) &&
            GetFileInformationByHandle(g_update_lock, &b) && a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
            a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow &&
            ResumeThread(pi.hThread) != (DWORD)-1) {
            started = 1;
        } else {
            TerminateProcess(pi.hProcess, 1);
        }
        if (img != INVALID_HANDLE_VALUE) CloseHandle(img);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    log_line(started ? "update: new version started" : "update: new version could not be started");
    if (!started)
        MessageBoxW(NULL, L"Yeni sürüm kuruldu ama başlatılamadı. TurkishDPI.exe'yi yeniden açın.",
                    L"TurkishDPI", MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    ExitProcess(0);
}
