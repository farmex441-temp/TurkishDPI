/*
 * TurkishDPI - the app's log file (%ProgramData%\TurkishDPI\TurkishDPI.log):
 * timestamped lines, rotation at 1 MB. g_log_lock keeps file I/O off g_lock.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>
#include "app_int.h"

CRITICAL_SECTION g_log_lock;   /* file I/O never blocks the UI's g_lock */

/* ---------- logging ---------- */
#define LOG_MAX_BYTES (1024 * 1024)

void log_write(const char *data, DWORD len) {
    HANDLE f;
    DWORD w;
    LARGE_INTEGER size;
    int rotate = 0;
    EnterCriticalSection(&g_log_lock);
    f = CreateFileW(g_log, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        WriteFile(f, data, len, &w, NULL);
        /* rotated while running too: an instance that stays up for months
         * must not grow the log without bound */
        rotate = GetFileSizeEx(f, &size) && size.QuadPart > LOG_MAX_BYTES;
        CloseHandle(f);
    }
    if (rotate) {
        wchar_t old[MAX_PATH];
        _snwprintf(old, MAX_PATH - 1, L"%ls.old", g_log);
        old[MAX_PATH - 1] = 0;
        MoveFileExW(g_log, old, MOVEFILE_REPLACE_EXISTING);
    }
    LeaveCriticalSection(&g_log_lock);
}

void log_line(const char *fmt, ...) {
    char buf[1024];
    SYSTEMTIME t;
    va_list ap;
    int n;
    GetLocalTime(&t);
    n = snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d [app] ",
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    va_start(ap, fmt);
    n += vsnprintf(buf + n, sizeof(buf) - (size_t)n - 3, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(buf) - 3) n = (int)sizeof(buf) - 3;
    buf[n++] = '\r'; buf[n++] = '\n';
    log_write(buf, (DWORD)n);
}

void log_rotate(void) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExW(g_log, GetFileExInfoStandard, &a) &&
        (a.nFileSizeHigh || a.nFileSizeLow > 1024 * 1024)) {
        wchar_t old[MAX_PATH];
        swprintf(old, MAX_PATH, L"%ls.old", g_log);
        MoveFileExW(g_log, old, MOVEFILE_REPLACE_EXISTING);
    }
}
