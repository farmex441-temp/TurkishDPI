/*
 * TurkishDPI - the engine child process (TurkishDPI.exe --engine ...):
 * command line from a preset, start (inside the job object, only its own
 * pipe handles, the verified image of the locked exe), graceful stop (stdin
 * end-of-file), the stdout reader (log lines, STATS, "Filter activated",
 * driver errors) and the window text for a driver error.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "app_int.h"
#include "presets.h"

/* Attribute numbers newer than the Windows 7 SDK target, defined by value
 * (ProcThreadAttributeValue(n, FALSE, TRUE, FALSE)). JOB_LIST exists from
 * Windows 10; older systems reject it in UpdateProcThreadAttribute. */
#ifndef PROC_THREAD_ATTRIBUTE_HANDLE_LIST
#define PROC_THREAD_ATTRIBUTE_HANDLE_LIST 0x00020002
#endif
#ifndef PROC_THREAD_ATTRIBUTE_JOB_LIST
#define PROC_THREAD_ATTRIBUTE_JOB_LIST 0x0002000D
#endif

/* How long a graceful stop may take before the engine is terminated. The
 * engine needs a few ms (it stops receiving and re-injects what WinDivert
 * already queued); its own drain limit is 5 s, ours is shorter so pause and
 * exit stay quick even when something is wrong. */
#define ENGINE_STOP_GRACE_MS 1000
#define ENGINE_START_WAIT_MS 10000

static HANDLE g_reader;               /* engine stdout reader thread */
static HANDLE g_engine_stdin;         /* write end of the engine's stdin: closing it stops the engine */
static HANDLE volatile g_cancel_ev;   /* engine_set_cancel_event */
static DWORD g_spawn_err;             /* Win32 error of the last failed process creation */

PROCESS_INFORMATION g_engine;
char g_running_args[1024];     /* arguments of the running engine */
HANDLE g_engine_active;
volatile LONG g_engine_err = 0;

/* ---------- engine process control ---------- */
static void build_args(int preset, int dns, char *out, size_t cap) {
    const char *src = PRESETS[preset].args;
    const char *tag = strstr(src, "{DNS}");
    char dnsargs[512];
    const dns_server_t *d = &DNS_SERVERS[dns];
    size_t n;

    snprintf(dnsargs, sizeof(dnsargs),
             "--dns-addr %s --dns-port %u --dnsv6-addr %s --dnsv6-port %u%s",
             d->v4, d->port, d->v6, d->port, g_dns_hybrid ? " --dns-hybrid" : "");
    for (int i = 0; g_dns_hybrid && i < g_n_block_ips; i++) {
        size_t l = strlen(dnsargs);
        snprintf(dnsargs + l, sizeof(dnsargs) - l, " --dns-block-ip %s", g_block_ips[i]);
    }
    if (tag)
        snprintf(out, cap, "%.*s%s%s", (int)(tag - src), src, dnsargs, tag + 5);
    else
        snprintf(out, cap, "%s", src);
    n = strlen(out);
    if (!g_payment_protect && n + 24 < cap)
        strcat(out, " --no-payment-exclude");
}

/* Reads the engine's stdout until the pipe breaks, i.e. until the engine has
 * exited (only the engine holds the write end: it is the one inheritable
 * handle it gets), so its last lines ("Engine stopped", the final STATS) are
 * always seen. Never blocks on anything but the pipe. */
static DWORD WINAPI engine_reader(LPVOID p) {
    HANDLE pipe = (HANDLE)p;
    char buf[2048], line[514];
    size_t ll = 0;
    DWORD n;
    while (ReadFile(pipe, buf, sizeof(buf), &n, NULL) && n) {
        for (DWORD i = 0; i < n; i++) {
            int eol = buf[i] == '\n';
            if (!eol && buf[i] != '\r' && ll < sizeof(line) - 1) {
                line[ll++] = buf[i];
                if (ll < sizeof(line) - 1) continue;
                eol = 1;   /* over-long line: flush it, nothing is dropped */
            }
            if (eol) {
                line[ll] = 0;
                if (strncmp(line, "STATS ", 6) != 0) {   /* counters stay out of the log */
                    line[ll] = '\r';
                    line[ll + 1 < sizeof(line) ? ll + 1 : ll] = '\n';
                    log_write(line, (DWORD)(ll + 2 <= sizeof(line) ? ll + 2 : ll + 1));
                    line[ll] = 0;
                }
                if (!strncmp(line, "STATS ", 6)) {
                    unsigned long a = 0, b = 0, c = 0, d = 0, e = 0;
                    if (sscanf(line + 6, "packets=%lu https=%lu http=%lu excluded=%lu dns=%lu",
                               &a, &b, &c, &d, &e) == 5) {
                        EnterCriticalSection(&g_lock);
                        g_ui.st_packets = a; g_ui.st_https = b; g_ui.st_http = c;
                        g_ui.st_excluded = d; g_ui.st_dns = e;
                        LeaveCriticalSection(&g_lock);
                        ui_refresh();
                    }
                    ll = 0;
                    continue;
                }
                if (strstr(line, "Filter activated"))
                    SetEvent(g_engine_active);
                else if (!strncmp(line, "Error opening filter: ", 22))
                    InterlockedExchange(&g_engine_err, atol(line + 22));
                ll = 0;
            }
        }
    }
    CloseHandle(pipe);
    return 0;
}

void engine_set_cancel_event(HANDLE ev) {
    InterlockedExchangePointer((PVOID volatile *)&g_cancel_ev, ev);
}

static int cancel_signalled(void) {
    HANDLE ev = g_cancel_ev;
    return ev && WaitForSingleObject(ev, 0) == WAIT_OBJECT_0;
}

/* A process created suspended that must never run: terminated and closed. */
static void kill_unstarted(PROCESS_INFORMATION *pi) {
    TerminateProcess(pi->hProcess, 1);
    WaitForSingleObject(pi->hProcess, 2000);
    CloseHandle(pi->hThread);
    CloseHandle(pi->hProcess);
    ZeroMemory(pi, sizeof(*pi));
}

/* graceful: close the engine's stdin and give it ENGINE_STOP_GRACE_MS to
 * stop by itself (see engine.h), then terminate; otherwise terminate at
 * once (a start that failed, timed out or was cancelled). Bounded: at most
 * the grace time + 3 s + 2 s for the reader, normally a few ms. */
static void engine_stop_ex(int graceful) {
    PROCESS_INFORMATION pi;
    HANDLE reader, in;
    EnterCriticalSection(&g_lock);
    pi = g_engine;
    ZeroMemory(&g_engine, sizeof(g_engine));
    reader = g_reader;
    g_reader = NULL;
    in = g_engine_stdin;
    g_engine_stdin = NULL;
    g_running_preset = -1;
    g_running_args[0] = 0;
    LeaveCriticalSection(&g_lock);
    /* slow part outside the lock, so painting never waits on it */
    if (pi.hProcess) {
        DWORD t0 = GetTickCount(), code = 0;
        const char *how = "stopped";
        int ended = WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0;
        if (in) CloseHandle(in);   /* end-of-file on the engine's stdin */
        in = NULL;
        if (ended) {
            how = "had ended";
        } else if (!graceful || WaitForSingleObject(pi.hProcess, ENGINE_STOP_GRACE_MS) != WAIT_OBJECT_0) {
            how = "terminated";
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 3000);
        }
        /* the pipe breaks with the process: the reader logs its last lines first */
        if (reader) WaitForSingleObject(reader, 2000);
        GetExitCodeProcess(pi.hProcess, &code);
        log_line("engine %s: exit code %lu, %lu ms", how, code, GetTickCount() - t0);
        CloseHandle(pi.hProcess);
        if (pi.hThread) CloseHandle(pi.hThread);
    }
    if (in) CloseHandle(in);
    if (reader) {
        WaitForSingleObject(reader, 2000);
        CloseHandle(reader);
    }
}

void engine_stop(void) {
    engine_stop_ex(1);
}

int engine_alive(void) {
    return g_engine.hProcess && WaitForSingleObject(g_engine.hProcess, 0) == WAIT_TIMEOUT;
}

/* The job the engine lives in: killed when the app's last handle to it
 * closes (the app exits or dies), no breakaway for the engine or anything it
 * starts, and an engine that crashes ends at once instead of waiting in an
 * error dialog with the filter open. g_job is created by app.c; set up here
 * (again) so a failed set-up there cannot leave the engine unprotected. */
static int job_ready(void) {
    const DWORD want = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
    const DWORD never = JOB_OBJECT_LIMIT_BREAKAWAY_OK | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jl;
    if (!g_job) g_job = CreateJobObjectW(NULL, NULL);
    if (!g_job) return 0;
    ZeroMemory(&jl, sizeof(jl));
    if (!QueryInformationJobObject(g_job, JobObjectExtendedLimitInformation, &jl, sizeof(jl), NULL))
        return 0;
    if ((jl.BasicLimitInformation.LimitFlags & want) == want && !(jl.BasicLimitInformation.LimitFlags & never))
        return 1;
    jl.BasicLimitInformation.LimitFlags = (jl.BasicLimitInformation.LimitFlags | want) & ~never;
    return SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &jl, sizeof(jl)) != 0;
}

/* Real DOS path of the locked running exe (g_self_exe: opened at start-up
 * without write/delete sharing, so this file cannot be renamed, replaced or
 * changed while we run). Not g_exe: a path string taken once at start-up. */
static int self_exe_path(wchar_t *out, size_t cap) {
    wchar_t buf[MAX_PATH * 2];
    const wchar_t *p = buf;
    DWORD n;
    if (!g_self_exe || g_self_exe == INVALID_HANDLE_VALUE) return 0;
    n = GetFinalPathNameByHandleW(g_self_exe, buf, MAX_PATH * 2, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n == 0 || n >= MAX_PATH * 2) return 0;
    if (!wcsncmp(buf, L"\\\\?\\UNC\\", 8)) {   /* \\?\UNC\server\share -> \\server\share */
        buf[6] = L'\\';
        p = buf + 6;
    } else if (!wcsncmp(buf, L"\\\\?\\", 4)) {
        p = buf + 4;
    }
    if (wcslen(p) >= cap) return 0;
    wcscpy(out, p);
    return 1;
}

/* 1 when the (suspended) process runs exactly the locked exe file: compared
 * by volume serial and file ID, as app_update_done does for the new exe. */
static int image_is_self(HANDLE proc) {
    wchar_t image[MAX_PATH * 2];
    DWORD il = MAX_PATH * 2;
    BY_HANDLE_FILE_INFORMATION a, b;
    HANDLE img;
    int same;
    if (!QueryFullProcessImageNameW(proc, 0, image, &il)) return 0;
    img = CreateFileW(image, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                      NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (img == INVALID_HANDLE_VALUE) return 0;
    same = GetFileInformationByHandle(img, &a) && GetFileInformationByHandle(g_self_exe, &b) &&
           a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
           a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
    CloseHandle(img);
    return same;
}

/* One CreateProcess, suspended and hidden, that inherits exactly in and out
 * (PROC_THREAD_ATTRIBUTE_HANDLE_LIST) and, with in_job, is created inside
 * g_job (PROC_THREAD_ATTRIBUTE_JOB_LIST). Returns 1 created, 0 failed
 * (g_spawn_err), -1 the system does not know the job attribute. */
static int create_engine(const wchar_t *exe, wchar_t *cmd, HANDLE in, HANDLE out, int in_job, DWORD extra,
                         PROCESS_INFORMATION *pi) {
    HANDLE list[2];
    HANDLE jobs[1];
    STARTUPINFOEXW si;
    LPPROC_THREAD_ATTRIBUTE_LIST attr;
    SIZE_T sz = 0;
    int r = 0;
    list[0] = in;
    list[1] = out;
    jobs[0] = g_job;
    InitializeProcThreadAttributeList(NULL, 2, 0, &sz);
    attr = sz ? (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, sz) : NULL;
    if (!attr || !InitializeProcThreadAttributeList(attr, 2, 0, &sz)) {
        g_spawn_err = GetLastError();
        if (attr) HeapFree(GetProcessHeap(), 0, attr);
        return 0;
    }
    if (!UpdateProcThreadAttribute(attr, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, list, sizeof(list), NULL, NULL)) {
        g_spawn_err = GetLastError();
    } else if (in_job &&
               !UpdateProcThreadAttribute(attr, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, jobs, sizeof(jobs), NULL, NULL)) {
        g_spawn_err = GetLastError();
        r = -1;
    } else {
        ZeroMemory(&si, sizeof(si));
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.StartupInfo.wShowWindow = SW_HIDE;
        si.StartupInfo.hStdInput = in;
        si.StartupInfo.hStdOutput = out;
        si.StartupInfo.hStdError = out;
        si.lpAttributeList = attr;
        /* bInheritHandles TRUE is required for the handle list: only the two
         * listed handles are inherited, nothing else the app has open */
        if (CreateProcessW(exe, cmd, NULL, NULL, TRUE,
                           CREATE_NO_WINDOW | CREATE_SUSPENDED | ABOVE_NORMAL_PRIORITY_CLASS |
                           EXTENDED_STARTUPINFO_PRESENT | extra,
                           NULL, g_dir, &si.StartupInfo, pi))
            r = 1;
        else
            g_spawn_err = GetLastError();
    }
    DeleteProcThreadAttributeList(attr);
    HeapFree(GetProcessHeap(), 0, attr);
    return r;
}

enum { SPAWN_OK = 0, SPAWN_FAILED, SPAWN_NO_JOB };

/*
 * Creates the engine suspended and inside g_job; never returns a process
 * outside the job:
 *  - Windows 10 and later: created inside the job (JOB_LIST), so there is no
 *    moment in which it exists outside it;
 *  - older systems (or when that fails): created suspended, then assigned;
 *    a process that cannot be assigned is terminated, never resumed;
 *  - Windows 7 cannot nest jobs: when the app itself runs in a job,
 *    assigning fails with ERROR_ACCESS_DENIED; if that job allows breakaway
 *    the engine is created out of it (CREATE_BREAKAWAY_FROM_JOB) and then
 *    assigned to ours; if it does not, the engine is not started at all.
 * how: what happened, for the log.
 */
static int spawn_in_job(const wchar_t *exe, wchar_t *cmd, HANDLE in, HANDLE out, PROCESS_INFORMATION *pi,
                        const char **how) {
    int r = create_engine(exe, cmd, in, out, 1, 0, pi);
    BOOL in_a_job = FALSE;
    DWORD e;
    if (r == 1) { *how = "created in the job"; return SPAWN_OK; }
    if (r == 0) log_line("engine: creating it inside the job failed (%lu), assigning it instead", g_spawn_err);
    if (create_engine(exe, cmd, in, out, 0, 0, pi) != 1) return SPAWN_FAILED;
    if (AssignProcessToJobObject(g_job, pi->hProcess)) { *how = "assigned to the job"; return SPAWN_OK; }
    e = GetLastError();
    kill_unstarted(pi);
    if (e == ERROR_ACCESS_DENIED && IsProcessInJob(GetCurrentProcess(), NULL, &in_a_job) && in_a_job) {
        /* Windows 7: the app's own job is in the way (no nesting) */
        if (create_engine(exe, cmd, in, out, 0, CREATE_BREAKAWAY_FROM_JOB, pi) != 1) {
            log_line("engine: the app runs in a job that allows no breakaway (%lu)", g_spawn_err);
            g_spawn_err = e;
            return SPAWN_NO_JOB;
        }
        if (AssignProcessToJobObject(g_job, pi->hProcess)) { *how = "broke away, assigned to the job"; return SPAWN_OK; }
        e = GetLastError();
        kill_unstarted(pi);
    }
    g_spawn_err = e;
    return SPAWN_NO_JOB;
}

/* Fatal for engine_fatal() in app.c (any code but 87): no preset can fix
 * these. Application-defined codes (bit 29) never collide with Windows'. */
static void start_refused(long code) {
    InterlockedExchange(&g_engine_err, code);
}

/*
 * Returns ENGINE_START_OK when the filter is active, ENGINE_START_FAILED on
 * failure (g_engine_err may be set), ENGINE_START_CANCELLED when the event
 * of engine_set_cancel_event was signalled first (then no engine runs).
 */
int engine_start(int preset, int dns) {
    char args[1024];
    wchar_t cmd[2048], wargs[1024], exe[MAX_PATH];
    HANDLE out_rd = NULL, out_wr = NULL, in_rd = NULL, in_wr = NULL;
    HANDLE t = NULL, th, wproc = NULL, wreader = NULL, waits[3], cancel = g_cancel_ev;
    PROCESS_INFORMATION pi;
    const char *how = "";
    DWORD r, nw = 2;
    int n, s;

    EnterCriticalSection(&g_lock);
    g_ui.driver_err = 0;   /* an old driver error must not label a new failure */
    LeaveCriticalSection(&g_lock);
    /* nor make engine_fatal() stop on a failure before the engine ran */
    InterlockedExchange(&g_engine_err, 0);
    build_args(preset, dns, args, sizeof(args));
    /* Already running with exactly these arguments: keep it. Restarting
     * would only drop the user's connections for nothing (a watchdog or
     * rescan that ends on the same preset). --stop-on-stdin-eof is added to
     * every engine's command line below, never to args. */
    if (g_running_preset >= 0 && engine_alive() && !strcmp(args, g_running_args)) {
        g_running_preset = preset;
        return ENGINE_START_OK;
    }
    engine_stop();
    if (g_quitting) return ENGINE_START_FAILED;
    if (cancel_signalled()) return ENGINE_START_CANCELLED;
    if (!job_ready()) {
        log_line("engine: the job object could not be set up (%lu): not started", GetLastError());
        start_refused(ENGINE_ERR_JOB);
        return ENGINE_START_FAILED;
    }
    if (!self_exe_path(exe, MAX_PATH)) {
        log_line("engine: the path of the locked exe could not be read (%lu): not started", GetLastError());
        start_refused(ENGINE_ERR_IMAGE);
        return ENGINE_START_FAILED;
    }
    if (!MultiByteToWideChar(CP_ACP, 0, args, -1, wargs, 1024)) return ENGINE_START_FAILED;
    n = _snwprintf(cmd, 2047, L"\"%ls\" --engine --stop-on-stdin-eof %ls", exe, wargs);
    cmd[2047] = 0;
    if (n < 0 || n >= 2047) return ENGINE_START_FAILED;
    log_line("starting engine: preset %d: %s", preset, args);

    /* Both pipes are created non-inheritable; only the child's two ends
     * become inheritable, and the handle list hands exactly those over. */
    if (!CreatePipe(&out_rd, &out_wr, NULL, 0)) return ENGINE_START_FAILED;
    if (!CreatePipe(&in_rd, &in_wr, NULL, 0)) {
        CloseHandle(out_rd); CloseHandle(out_wr);
        return ENGINE_START_FAILED;
    }
    if (!SetHandleInformation(out_wr, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) ||
        !SetHandleInformation(in_rd, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) {
        CloseHandle(out_rd); CloseHandle(out_wr); CloseHandle(in_rd); CloseHandle(in_wr);
        return ENGINE_START_FAILED;
    }

    ResetEvent(g_engine_active);
    InterlockedExchange(&g_engine_err, 0);
    EnterCriticalSection(&g_lock);
    g_ui.st_packets = g_ui.st_https = g_ui.st_http = g_ui.st_excluded = g_ui.st_dns = 0;
    LeaveCriticalSection(&g_lock);
    ZeroMemory(&pi, sizeof(pi));
    s = spawn_in_job(exe, cmd, in_rd, out_wr, &pi, &how);
    CloseHandle(out_wr);   /* the child's ends: the engine holds the only copies now */
    CloseHandle(in_rd);
    if (s != SPAWN_OK) {
        CloseHandle(out_rd); CloseHandle(in_wr);
        if (s == SPAWN_NO_JOB) {
            log_line("engine: could not be put into the job (%lu): not started", g_spawn_err);
            start_refused(ENGINE_ERR_JOB);
        } else {
            log_line("CreateProcess failed: %lu", g_spawn_err);
            start_refused(ENGINE_ERR_SPAWN);
        }
        return ENGINE_START_FAILED;
    }
    if (!image_is_self(pi.hProcess)) {
        log_line("engine: the started image is not the locked exe: terminated");
        kill_unstarted(&pi);
        CloseHandle(out_rd); CloseHandle(in_wr);
        start_refused(ENGINE_ERR_IMAGE);
        return ENGINE_START_FAILED;
    }
    t = CreateThread(NULL, 64 * 1024, engine_reader, out_rd, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    /* own handles for the waits below: a concurrent engine_stop (the UI
     * thread on exit) may close the published ones meanwhile */
    if (!t || !DuplicateHandle(GetCurrentProcess(), pi.hProcess, GetCurrentProcess(), &wproc, SYNCHRONIZE, FALSE, 0) ||
        !DuplicateHandle(GetCurrentProcess(), t, GetCurrentProcess(), &wreader, SYNCHRONIZE, FALSE, 0)) {
        log_line("engine: no reader thread (%lu): not started", GetLastError());
        kill_unstarted(&pi);   /* the reader then sees the pipe break */
        if (t) { WaitForSingleObject(t, 2000); CloseHandle(t); } else CloseHandle(out_rd);
        if (wproc) CloseHandle(wproc);
        CloseHandle(in_wr);
        return ENGINE_START_FAILED;
    }
    log_line("engine: pid %lu, %s", pi.dwProcessId, how);
    /* publish before it runs, so a concurrent engine_stop() always sees it;
     * the thread handle stays here (only this function resumes it) */
    th = pi.hThread;
    pi.hThread = NULL;
    EnterCriticalSection(&g_lock);
    g_engine = pi;
    g_reader = t;
    g_engine_stdin = in_wr;
    LeaveCriticalSection(&g_lock);
    if (g_quitting || cancel_signalled()) {
        int quitting = g_quitting != 0;
        CloseHandle(th);   /* never resumed */
        engine_stop_ex(0);
        CloseHandle(wproc); CloseHandle(wreader);
        return quitting ? ENGINE_START_FAILED : ENGINE_START_CANCELLED;
    }
    ResumeThread(th);
    CloseHandle(th);

    waits[0] = g_engine_active;
    waits[1] = wproc;
    if (cancel) waits[nw++] = cancel;
    r = WaitForMultipleObjects(nw, waits, FALSE, ENGINE_START_WAIT_MS);
    if (r == WAIT_OBJECT_0) {
        CloseHandle(wproc); CloseHandle(wreader);
        g_running_preset = preset;
        memcpy(g_running_args, args, sizeof(g_running_args));
        EnterCriticalSection(&g_lock);
        g_ui.started_tick = GetTickCount();
        LeaveCriticalSection(&g_lock);
        /* No settling sleep: the engine prints "Filter activated" only after
         * WinDivertOpen returned (the filter is installed and packets queue
         * for it) and after it flushed the DNS cache. */
        return ENGINE_START_OK;
    }
    if (r == WAIT_OBJECT_0 + 2) {
        log_line("engine start cancelled");
        CloseHandle(wproc); CloseHandle(wreader);
        engine_stop_ex(0);
        return ENGINE_START_CANCELLED;
    }
    /* The engine printed its error and exited: let the reader finish the
     * pipe before g_engine_err is read, otherwise the reason is lost. */
    if (r == WAIT_OBJECT_0 + 1)
        WaitForSingleObject(wreader, 2000);
    CloseHandle(wproc); CloseHandle(wreader);
    log_line("engine did not start (wait=%lu, err=%ld)", r, g_engine_err);
    engine_stop_ex(0);
    return ENGINE_START_FAILED;
}

/* The driver WinDivert loads on this system (as in sys_install_copy and
 * windivert_dyn.c): a 32-bit build on 64-bit Windows needs the 64-bit one. */
static const wchar_t *needed_driver(void) {
#ifdef _WIN64
    return L"WinDivert64.sys";
#else
    typedef BOOL (WINAPI *wow_fn)(HANDLE, PBOOL);
    BOOL wow = FALSE;
    wow_fn f = (wow_fn)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process");
    if (f) f(GetCurrentProcess(), &wow);
    return wow ? L"WinDivert64.sys" : L"WinDivert32.sys";
#endif
}

/* Text for a driver error; never NULL. Controller thread only (static buffer). */
const wchar_t *windivert_error_text(long e) {
    static wchar_t buf[160];
    switch (e) {
    /* each text fits g_ui.detail (159 chars) and four lines of the window */
    case 2:
        _snwprintf(buf, 159, L"%ls bulunamadı. Zip'teki tüm dosyaları exe ile aynı klasöre "
                             L"çıkarın; dosya varsa antivirüs karantinasına bakın.", needed_driver());
        buf[159] = 0;
        return buf;
    case 126:  return L"WinDivert.dll bulunamadı. Zip'teki tüm dosyaları exe ile aynı klasöre "
                      L"çıkarın; dosya varsa antivirüs karantinasına bakın.";
    case 1920: return L"WinDivert dosyalarına erişilemiyor: antivirüs engellemiş ya da başka bir "
                      L"program kullanıyor olabilir.";
    case 5:    return L"Yönetici izni gerekiyor. Programı yönetici olarak çalıştırın.";
    case 577:  return L"Sürücü imzası doğrulanamadı. Windows güncellemelerini yükleyin.";
    case 654:  return L"Başka sürümde bir WinDivert sürücüsü yüklü (eski GoodbyeDPI/zapret?). "
                      L"Onları kapatıp bilgisayarı yeniden başlatın.";
    case 1275: return L"Sürücü bir güvenlik yazılımı tarafından engellendi (ör. Kaspersky).";
    case 1753: return L"Base Filtering Engine (BFE) hizmeti kapalı. Hizmetler'den açın.";
    case 193:  return L"WinDivert.dll bu Windows'a uymuyor (x64/x86 zip'i karışmış olabilir). "
                      L"Doğru zip'i indirin.";
    case 1006: return L"WinDivert dosyaları beklenenler değil (değiştirilmiş ya da başka sürüm), "
                      L"güvenlik için yüklenmedi. Resmi zip'i yeniden indirin.";
    case 50:   return L"ARM işlemcili Windows desteklenmiyor: WinDivert sürücüsünün ARM64 sürümü yok. "
                      L"x64 veya x86 işlemcili bir bilgisayar gerekir.";
    case ENGINE_ERR_JOB:
        return L"Motor korumalı başlatılamadı: TurkishDPI başka bir programın iş nesnesi (job) içinde "
               L"çalışıyor. TurkishDPI'ı doğrudan başlatın.";
    case ENGINE_ERR_IMAGE:
        return L"Motor başlatılmadı: başlatılan dosya çalışan TurkishDPI.exe değildi (güvenlik "
               L"denetimi). TurkishDPI'ı kapatıp yeniden açın.";
    case ENGINE_ERR_SPAWN:
        _snwprintf(buf, 159, L"Motor işlemi başlatılamadı (Windows hatası %lu). Antivirüs "
                             L"TurkishDPI.exe'yi engellemiş olabilir.", g_spawn_err);
        buf[159] = 0;
        return buf;
    default:
        /* the log has nothing more than the code: say what to try */
        _snwprintf(buf, 159, L"WinDivert sürücüsü açılamadı (hata %ld). Başka bir WinDivert aracı "
                             L"(GoodbyeDPI, zapret) çalışıyorsa kapatıp yeniden deneyin.", e);
        buf[159] = 0;
        return buf;
    }
}
