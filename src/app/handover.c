/*
 * TurkishDPI - hand-over to a freshly installed version (see handover.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0601   /* attribute lists, QueryFullProcessImageNameW */
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "handover.h"

/* 1 if process p runs the file held open as lock (volume + file ID; not by
 * name: the start path may use 8.3 names). */
static int image_is(HANDLE p, HANDLE lock) {
    wchar_t image[MAX_PATH * 2];
    DWORD il = MAX_PATH * 2;
    BY_HANDLE_FILE_INFORMATION a, b;
    HANDLE img;
    int same = 0;
    if (!QueryFullProcessImageNameW(p, 0, image, &il)) return 0;
    img = CreateFileW(image, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                      OPEN_EXISTING, 0, NULL);
    if (img == INVALID_HANDLE_VALUE) return 0;
    same = GetFileInformationByHandle(img, &a) && GetFileInformationByHandle(lock, &b) &&
           a.dwVolumeSerialNumber == b.dwVolumeSerialNumber && a.nFileIndexHigh == b.nFileIndexHigh &&
           a.nFileIndexLow == b.nFileIndexLow;
    CloseHandle(img);
    return same;
}

int handover_start(const wchar_t *exe, const wchar_t *args, const char *from, HANDLE image_lock, HANDLE mutex,
                   handover_t *h) {
    STARTUPINFOEXW si;
    PROCESS_INFORMATION pi;
    SIZE_T asz = 0;
    LPPROC_THREAD_ATTRIBUTE_LIST al = NULL;
    wchar_t cmd[MAX_PATH + 200], mx[40];
    int n, ok = 0, nh;
    HANDLE ev, list[2];
    DWORD mflags = 0;

    ZeroMemory(h, sizeof(*h));
    if (!from || strlen(from) > 15 || strspn(from, "0123456789.") != strlen(from)) return 0;
    /* unnamed, manual reset; inheritable only for this one CreateProcess and
     * only through the explicit list below */
    if (!(ev = CreateEventW(NULL, TRUE, FALSE, NULL))) return 0;
    mx[0] = 0;
    if (mutex) {
        _snwprintf(mx, 39, L" --instance-mutex 0x%lX", (unsigned long)(ULONG_PTR)mutex);
        mx[39] = 0;
        if (!GetHandleInformation(mutex, &mflags)) { CloseHandle(ev); return 0; }
    }
    n = _snwprintf(cmd, MAX_PATH + 199, L"\"%ls\"%ls%ls --updated-from %hs --ready-event 0x%lX%ls", exe,
                   args && args[0] ? L" " : L"", args ? args : L"", from,
                   (unsigned long)(ULONG_PTR)ev, mx);
    cmd[MAX_PATH + 199] = 0;
    if (n < 0 || n >= MAX_PATH + 199 || !SetHandleInformation(ev, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) ||
        (mutex && !SetHandleInformation(mutex, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))) {
        if (mutex) SetHandleInformation(mutex, HANDLE_FLAG_INHERIT, mflags & HANDLE_FLAG_INHERIT);
        CloseHandle(ev);
        return 0;
    }
    list[0] = ev;
    nh = 1;
    if (mutex) list[nh++] = mutex;
    InitializeProcThreadAttributeList(NULL, 1, 0, &asz);
    al = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(asz ? asz : 64);
    ZeroMemory(&si, sizeof(si));
    si.StartupInfo.cb = sizeof(si);
    if (al && InitializeProcThreadAttributeList(al, 1, 0, &asz)) {
        if (UpdateProcThreadAttribute(al, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, list, (SIZE_T)nh * sizeof(HANDLE),
                                      NULL, NULL)) {
            si.lpAttributeList = al;
            if (CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                               &si.StartupInfo, &pi)) {
                /* resumed only if it runs exactly the file we installed */
                if ((image_lock == NULL || image_lock == INVALID_HANDLE_VALUE || image_is(pi.hProcess, image_lock)) &&
                    ResumeThread(pi.hThread) != (DWORD)-1) {
                    ok = 1;
                    h->process = pi.hProcess;
                    h->pid = pi.dwProcessId;
                } else {
                    TerminateProcess(pi.hProcess, 1);
                    WaitForSingleObject(pi.hProcess, 5000);
                    CloseHandle(pi.hProcess);
                }
                CloseHandle(pi.hThread);
            }
        }
        DeleteProcThreadAttributeList(al);
    }
    free(al);
    SetHandleInformation(ev, HANDLE_FLAG_INHERIT, 0);
    if (mutex) SetHandleInformation(mutex, HANDLE_FLAG_INHERIT, mflags & HANDLE_FLAG_INHERIT);
    if (ok) h->ready = ev;
    else CloseHandle(ev);
    return ok;
}

int handover_wait(handover_t *h, DWORD timeout_ms) {
    HANDLE w[2];
    DWORD r;
    if (!h->process || !h->ready) return 0;
    w[0] = h->ready;      /* first: a confirmation counts even if it exits right after */
    w[1] = h->process;
    r = WaitForMultipleObjects(2, w, FALSE, timeout_ms);
    if (r == WAIT_OBJECT_0) return 1;
    if (r == WAIT_OBJECT_0 + 1) return WaitForSingleObject(h->ready, 0) == WAIT_OBJECT_0 ? 1 : 0;
    return r == WAIT_TIMEOUT ? -1 : 0;
}

int handover_kill(handover_t *h) {
    if (!h->process) return 1;
    TerminateProcess(h->process, 1);
    return WaitForSingleObject(h->process, 5000) == WAIT_OBJECT_0;
}

void handover_close(handover_t *h) {
    if (h->process) CloseHandle(h->process);
    if (h->ready) CloseHandle(h->ready);
    ZeroMemory(h, sizeof(*h));
}

/* ---------- the new process ---------- */
static int parse_hex(const char *s, unsigned long long *v) {
    unsigned long long x = 0;
    int digits = 0;
    if (s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) return 0;
    for (s += 2; *s; s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10
              : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : -1;
        if (d < 0 || ++digits > 8) return 0;
        x = x << 4 | (unsigned)d;
    }
    if (!digits || x == 0 || (x & 3)) return 0;
    *v = x;
    return 1;
}

int handover_parse_minutes(const char *s) {
    int v = 0, n = 0;
    if (!s) return 0;
    for (; s[n]; n++) {
        if (s[n] < '0' || s[n] > '9' || n >= 4) return 0;
        v = v * 10 + (s[n] - '0');
    }
    return n && v >= 1 && v <= HANDOVER_PAUSE_MAX_MIN ? v : 0;
}

void handover_parse(int argc, char **argv, handover_args_t *a) {
    memset(a, 0, sizeof(*a));
    for (int i = 1; i < argc; i++) {
        const char *s = argv[i];
        if (!strcmp(s, "--tray")) a->tray = 1;
        else if (!strcmp(s, "--start-paused")) a->start_paused = 1;
        else if (!strcmp(s, "--start-paused-for")) {
            /* paused in any case; timed only with a valid N (a missing or
             * malformed one: today's plain --start-paused); a following
             * option is never taken for N */
            a->start_paused = 1;
            if (i + 1 < argc && argv[i + 1][0] != '-') a->start_paused_for = handover_parse_minutes(argv[++i]);
        }
        else if (!strcmp(s, "--updated-from") && i + 1 < argc) {
            const char *v = argv[++i];
            size_t n = strlen(v);
            if (n && n < sizeof(a->from) && strspn(v, "0123456789.") == n) {
                memcpy(a->from, v, n + 1);
                a->updated = 1;
            }
        } else if (!strcmp(s, "--ready-event") && i + 1 < argc) {
            unsigned long long v;
            if (parse_hex(argv[++i], &v)) { a->ready = v; a->has_ready = 1; }
        } else if (!strcmp(s, "--instance-mutex") && i + 1 < argc) {
            unsigned long long v;
            if (parse_hex(argv[++i], &v)) { a->mutex = v; a->has_mutex = 1; }
        }
    }
}

typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } ho_ustr_t;
typedef LONG (NTAPI *nt_query_object_t)(HANDLE, int, PVOID, ULONG, PULONG);

/* value as a handle of ours to an object of type type ("Event", "Mutant")
 * that was INHERITED: it carries HANDLE_FLAG_INHERIT (the updater sets it for
 * the one CreateProcess; the loader's and our own internal handles do not
 * have it, so a crafted command line cannot point us at one of them). Its
 * inherit flag is cleared at once: never passed on. NULL when not. */
static HANDLE adopt(unsigned long long value, const wchar_t *type) {
    HANDLE h = (HANDLE)(ULONG_PTR)value;
    union { ho_ustr_t name; BYTE b[512]; LONGLONG align; } info;
    DWORD flags = 0;
    ULONG got = 0;
    size_t tl = wcslen(type);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    nt_query_object_t q = nt ? (nt_query_object_t)(void *)GetProcAddress(nt, "NtQueryObject") : NULL;
    if (!value || (value & 3) || value > 0xFFFFFFFFull || !q) return NULL;
    /* a handle in our table at all, and an inherited one */
    if (!GetHandleInformation(h, &flags) || !(flags & HANDLE_FLAG_INHERIT)) return NULL;
    /* ObjectTypeInformation (2): its type name */
    ZeroMemory(&info, sizeof(info));
    if (q(h, 2, &info, sizeof(info), &got) < 0 || !info.name.Buffer || info.name.Length != tl * sizeof(wchar_t) ||
        wcsncmp(info.name.Buffer, type, tl) != 0)
        return NULL;
    SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0);
    return h;
}

HANDLE handover_adopt(unsigned long long value) {
    return adopt(value, L"Event");
}

HANDLE handover_adopt_mutex(unsigned long long value) {
    return adopt(value, L"Mutant");
}

void handover_signal(HANDLE ready) {
    if (!ready) return;
    SetEvent(ready);
    CloseHandle(ready);
}
