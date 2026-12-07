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

/* How long a graceful stop may take before the engine is terminated (the
 * number src/engine/engine.h states). A healthy engine needs a few ms: it
 * stops receiving and re-injects what WinDivert already queued (at most a
 * few thousand packets, well under 100 ms). Pause and exit must feel instant,
 * so 1 s is the most a user waits; an engine still busy after that is
 * terminated (what was left queued is dropped and retransmitted by TCP).
 * The engine's own drain limit (5 s) only matters when the app is gone. */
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
/* tests/presets_test.c carries a copy of this expansion: change both. */
static void build_args(int preset, int dns, char *out, size_t cap) {
    const char *src = PRESETS[preset].args;
    const char *tag = strstr(src, "{DNS}");
    char dnsargs[512];
    const dns_server_t *d = &DNS_SERVERS[dns];
    char blk[8][16];
    int nblk = g_dns_hybrid ? block_ips_get(blk, NULL) : 0;   /* this network's only */
    size_t n;

    snprintf(dnsargs, sizeof(dnsargs),
             "--resolver %s --resolver-port %u --resolver6 %s --resolver6-port %u%s",
             d->v4, d->port, d->v6, d->port, g_dns_hybrid ? " --dns-hybrid" : "");
    for (int i = 0; i < nblk; i++) {
        size_t l = strlen(dnsargs);
        snprintf(dnsargs + l, sizeof(dnsargs) - l, " --dns-block-ip %s", blk[i]);
    }
    if (tag)
        snprintf(out, cap, "%.*s%s%s", (int)(tag - src), src, dnsargs, tag + 5);
    else
        snprintf(out, cap, "%s", src);
    n = strlen(out);
    if (!g_payment_protect && n + 24 < cap)
        strcat(out, " --no-payment-exclude");
}

/* Each start gets a new generation; a reader acts on the app's shared state
 * ("Filter activated", the error code, the counters) only while its engine
 * is the newest one. A reader that was left behind (its pipe held open by a
 * third process, see engine_stop_ex) can then never confuse a later start. */
static volatile LONG g_engine_gen;
/* Generation of the newest engine that confirmed its stdin watch ("Engine:
 * stdin watch active", printed before "Filter activated"). */
static volatile LONG g_watch_confirmed;
static int g_engine_outside;          /* the running engine is not in g_job (controller thread) */

/* The running engine's last "Reset distance" note, value + 1 (0 = none seen
 * or not a number); reset at each engine start. */
static volatile LONG g_reset_blocker, g_reset_server;

void engine_reset_distance(int *blocker_hops, int *server_hops) {
    *blocker_hops = (int)g_reset_blocker - 1;
    *server_hops = (int)g_reset_server - 1;
}

/* One hop count of a "Reset distance" line: 1..3 digits ending at a space or
 * the line's end, 0..255 -> value + 1; anything else ("?", too long) -> 0
 * (unknown). No sscanf: nothing can overflow. */
static LONG hops_plus1(const char *s) {
    int v = 0, n = 0;
    while (s[n] >= '0' && s[n] <= '9') {
        if (n == 3) return 0;
        v = v * 10 + (s[n] - '0');
        n++;
    }
    if (n == 0 || (s[n] && s[n] != ' ') || v > 255) return 0;
    return v + 1;
}

typedef struct {
    HANDLE pipe;      /* read end of the engine's stdout (closed by the reader) */
    LONG gen;
} reader_ctx;

/* Reads the engine's stdout until the pipe breaks, i.e. until the engine has
 * exited (only the engine holds the write end: it is one of the two handles
 * it inherits), so its last lines ("Engine stopped", the final STATS) are
 * logged. Never blocks on anything but the pipe. Owns and frees ctx; touches
 * only process-lifetime globals, so it may outlive engine_stop safely. */
static DWORD WINAPI engine_reader(LPVOID p) {
    reader_ctx *ctx = (reader_ctx *)p;
    char buf[2048], line[514];
    size_t ll = 0;
    DWORD n;
    while (ReadFile(ctx->pipe, buf, sizeof(buf), &n, NULL) && n) {
        for (DWORD i = 0; i < n; i++) {
            int eol = buf[i] == '\n', current;
            if (!eol && buf[i] != '\r' && ll < sizeof(line) - 1) {
                line[ll++] = buf[i];
                if (ll < sizeof(line) - 1) continue;
                eol = 1;   /* over-long line: flush it, nothing is dropped */
            }
            if (!eol) continue;
            line[ll] = 0;
            current = ctx->gen == g_engine_gen;
            if (strncmp(line, "STATS ", 6) != 0) {   /* counters stay out of the log */
                line[ll] = '\r';
                line[ll + 1 < sizeof(line) ? ll + 1 : ll] = '\n';
                log_write(line, (DWORD)(ll + 2 <= sizeof(line) ? ll + 2 : ll + 1));
                line[ll] = 0;
            } else {
                unsigned long a = 0, b = 0, c = 0, d = 0, e = 0;
                if (current && sscanf(line + 6, "packets=%lu https=%lu http=%lu excluded=%lu dns=%lu",
                                      &a, &b, &c, &d, &e) == 5) {
                    int wrote = 0;
                    EnterCriticalSection(&g_lock);
                    /* the generation again, under the lock engine_start zeroes
                     * the counters under: an old engine's late line never
                     * lands after the new engine's reset */
                    if (ctx->gen == g_engine_gen) {
                        g_ui.st_packets = a; g_ui.st_https = b; g_ui.st_http = c;
                        g_ui.st_excluded = d; g_ui.st_dns = e;
                        g_ui.st_known = 1;
                        wrote = 1;
                    }
                    LeaveCriticalSection(&g_lock);
                    if (wrote) ui_refresh();
                }
                ll = 0;
                continue;
            }
            if (current && !strcmp(line, "Engine: stdin watch active")) {
                InterlockedExchange(&g_watch_confirmed, ctx->gen);
            } else if (current && strstr(line, "Filter activated")) {
                SetEvent(g_engine_active);
            } else if (current && !strncmp(line, "Error opening filter: ", 22)) {
                InterlockedExchange(&g_engine_err, atol(line + 22));
            } else if (current && strstr(line, "Reset distance: blocker_hops=")) {
                /* the diagnostic report's two numbers (value + 1, 0 = unknown) */
                const char *t = strstr(line, "server_hops=");
                InterlockedExchange(&g_reset_blocker, hops_plus1(strstr(line, "blocker_hops=") + 13));
                InterlockedExchange(&g_reset_server, t ? hops_plus1(t + 12) : 0);
            }
            ll = 0;
        }
    }
    CloseHandle(ctx->pipe);
    HeapFree(GetProcessHeap(), 0, ctx);
    return 0;
}

void engine_set_cancel_event(HANDLE ev) {
    InterlockedExchangePointer((PVOID volatile *)&g_cancel_ev, ev);
}

static int cancel_signalled(void) {
    HANDLE ev = g_cancel_ev;
    return ev && WaitForSingleObject(ev, 0) == WAIT_OBJECT_0;
}

/* The engine's two pipe ends are inheritable only from just before its
 * CreateProcess until just after it. Any other CreateProcess with
 * bInheritHandles=TRUE in that window would get copies of them, keep the
 * engine's stdout open (the reader never ends) or its stdin read end (harmless
 * for EOF, which needs every write end closed: ours is never inheritable).
 * Every other CreateProcess in the app uses bInheritHandles=FALSE and
 * inherits nothing; one that ever needs TRUE must hold this lock around
 * its CreateProcess (or use its own PROC_THREAD_ATTRIBUTE_HANDLE_LIST). */
static SRWLOCK g_spawn_lock = SRWLOCK_INIT;
void engine_spawn_lock(void) { AcquireSRWLockExclusive(&g_spawn_lock); }
void engine_spawn_unlock(void) { ReleaseSRWLockExclusive(&g_spawn_lock); }

/* A process created suspended that must never run: terminated and closed. */
static void kill_unstarted(PROCESS_INFORMATION *pi) {
    TerminateProcess(pi->hProcess, 1);
    WaitForSingleObject(pi->hProcess, 2000);
    CloseHandle(pi->hThread);
    CloseHandle(pi->hProcess);
    ZeroMemory(pi, sizeof(*pi));
}

/* "exit code 0" / "exit code 0xC0000005" (an NTSTATUS: a crash) */
static void log_exit(const char *how, DWORD code, DWORD ms) {
    if (code >= 0xC0000000u)
        log_line("engine %s: exit code 0x%08lX (crashed), %lu ms", how, code, ms);
    else
        log_line("engine %s: exit code %lu, %lu ms", how, code, ms);
}

/* graceful: close the engine's stdin and give it ENGINE_STOP_GRACE_MS to
 * stop by itself (see engine.h), then terminate; otherwise terminate at
 * once (a start that failed, timed out or was cancelled). Bounded: worst
 * case grace 1 s + 3 s for the terminated process + reader_ms (2 s) = 6 s;
 * normally a few ms. reader_ms: 0 when the caller already waited for the
 * reader (one bounded wait in total). */
static void engine_stop_ex(int graceful, DWORD reader_ms) {
    PROCESS_INFORMATION pi;
    HANDLE reader, in;
    DWORD t0 = GetTickCount(), code = 0;
    const char *how = "stopped";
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
    g_engine_outside = 0;
    /* slow part outside the lock, so painting never waits on it */
    if (pi.hProcess) {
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
    }
    if (in) CloseHandle(in);
    /* the pipe breaks with the process: the reader logs the last lines first.
     * If a third process holds a copy of the engine's stdout, the reader
     * cannot finish: it is left behind (it frees its own context, touches
     * only process-lifetime state and, being an old generation, no longer
     * changes the app's state). */
    if (reader) {
        if (WaitForSingleObject(reader, reader_ms) != WAIT_OBJECT_0)
            log_line("engine: stdout reader still blocked (pipe held elsewhere): left behind");
        CloseHandle(reader);
    }
    if (pi.hProcess) {
        GetExitCodeProcess(pi.hProcess, &code);
        log_exit(how, code, GetTickCount() - t0);
        CloseHandle(pi.hProcess);
        if (pi.hThread) CloseHandle(pi.hThread);
    }
}

void engine_stop(void) {
    engine_stop_ex(1, 2000);
}

/* Reads g_engine under g_lock: engine_stop on the UI thread (exit) may close
 * the handle meanwhile. The 0 ms wait is not a blocking wait. */
int engine_alive(void) {
    int alive;
    EnterCriticalSection(&g_lock);
    alive = g_engine.hProcess && WaitForSingleObject(g_engine.hProcess, 0) == WAIT_TIMEOUT;
    LeaveCriticalSection(&g_lock);
    return alive;
}

HANDLE engine_wait_handle(void) {
    HANDLE h = NULL;
    EnterCriticalSection(&g_lock);
    if (g_engine.hProcess &&
        !DuplicateHandle(GetCurrentProcess(), g_engine.hProcess, GetCurrentProcess(), &h, SYNCHRONIZE, FALSE, 0))
        h = NULL;
    LeaveCriticalSection(&g_lock);
    return h;
}

/* The job the engine lives in: killed when the app's last handle to it
 * closes (the app exits or dies), no breakaway for the engine or anything it
 * starts, and an engine that crashes ends at once instead of waiting in an
 * error dialog with the filter open (its exit code then says so: log_exit).
 * g_job is created by app.c; set up here (again) so a failed set-up there
 * cannot leave the engine unprotected. */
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

/*
 * Paths to start the engine from, best first (at most 3, no duplicates):
 *  1. the DOS path of the locked running exe (g_self_exe: opened at start-up
 *     without write/delete sharing), "\\?\" removed;
 *  2. its volume GUID path ("\\?\Volume{...}\..."): a volume without a drive
 *     letter (folder mount, VHD) has no DOS path;
 *  3. the path the app was started with (g_exe): e.g. a mapped network drive
 *     whose UNC form needs credentials only the non-elevated session has.
 * Whatever path is used, the started image is compared with g_self_exe
 * before it may run (image_is_self), so no fallback weakens the check.
 */
#define EXE_PATHS 3
static int self_exe_paths(wchar_t out[EXE_PATHS][MAX_PATH * 2]) {
    static const DWORD kinds[2] = { FILE_NAME_NORMALIZED | VOLUME_NAME_DOS, FILE_NAME_NORMALIZED | VOLUME_NAME_GUID };
    int k = 0;
    if (!g_self_exe || g_self_exe == INVALID_HANDLE_VALUE) return 0;
    for (int i = 0; i < 2; i++) {
        wchar_t buf[MAX_PATH * 2];
        const wchar_t *p = buf;
        DWORD n = GetFinalPathNameByHandleW(g_self_exe, buf, MAX_PATH * 2, kinds[i]);
        if (n == 0 || n >= MAX_PATH * 2) continue;
        if (i == 0 && !wcsncmp(buf, L"\\\\?\\UNC\\", 8)) {   /* \\?\UNC\server\share -> \\server\share */
            buf[6] = L'\\';
            p = buf + 6;
        } else if (i == 0 && !wcsncmp(buf, L"\\\\?\\", 4)) {
            p = buf + 4;
        }
        wcscpy(out[k++], p);
    }
    if (g_exe[0] && wcslen(g_exe) < MAX_PATH * 2) {
        int dup = 0;
        for (int i = 0; i < k; i++) dup |= !_wcsicmp(out[i], g_exe);
        if (!dup) wcscpy(out[k++], g_exe);
    }
    return k;
}

/*
 * 1 when the (suspended) process runs exactly the locked exe file: the file
 * found at the image path the system reports is compared with g_self_exe by
 * volume serial and file ID (as app_update_done does for the new exe).
 * Strength, honestly: this compares the file found at that path NOW - defense
 * in depth. The guarantee is that g_self_exe is open without delete sharing:
 * on NTFS the file cannot be renamed or replaced, nor can any folder above it
 * (a folder with an open file below it refuses a rename), so the path we
 * start from names this file while we run. A hard link to the locked file
 * CAN be made by the same user: it is the same file (same ID), so it passes,
 * rightly - it runs our exe.
 */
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

/* What engine_start hands to the spawn functions. */
typedef struct {
    wchar_t paths[EXE_PATHS][MAX_PATH * 2];
    int npaths;
    const wchar_t *wargs;
    HANDLE in, out;
} spawn_t;

/* CreateProcess, suspended and hidden, inheriting exactly sp->in and sp->out
 * (PROC_THREAD_ATTRIBUTE_HANDLE_LIST) and, with in_job, created inside g_job
 * (PROC_THREAD_ATTRIBUTE_JOB_LIST); each path of sp is tried in turn until
 * one starts. Returns 1 created, 0 failed (g_spawn_err), -1 the system does
 * not know the job attribute. */
static int create_engine(const spawn_t *sp, int in_job, DWORD extra, PROCESS_INFORMATION *pi) {
    HANDLE list[2];
    HANDLE jobs[1];
    STARTUPINFOEXW si;
    LPPROC_THREAD_ATTRIBUTE_LIST attr;
    SIZE_T sz = 0;
    int r = 0;
    list[0] = sp->in;
    list[1] = sp->out;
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
        si.StartupInfo.hStdInput = sp->in;
        si.StartupInfo.hStdOutput = sp->out;
        si.StartupInfo.hStdError = sp->out;
        si.lpAttributeList = attr;
        for (int i = 0; i < sp->npaths && r != 1; i++) {
            /* argv[0] (ignored by the engine) is the path used; no shell */
            wchar_t cmd[MAX_PATH * 2 + 1100];
            int n = _snwprintf(cmd, sizeof(cmd) / sizeof(cmd[0]) - 1, L"\"%ls\" --engine --stop-on-stdin-eof %ls",
                               sp->paths[i], sp->wargs);
            cmd[sizeof(cmd) / sizeof(cmd[0]) - 1] = 0;
            if (n < 0 || n >= (int)(sizeof(cmd) / sizeof(cmd[0])) - 1) {
                g_spawn_err = ERROR_FILENAME_EXCED_RANGE;
                continue;
            }
            /* bInheritHandles TRUE is required for the handle list: only the
             * two listed handles are inherited, nothing else the app has open */
            if (CreateProcessW(sp->paths[i], cmd, NULL, NULL, TRUE,
                               CREATE_NO_WINDOW | CREATE_SUSPENDED | ABOVE_NORMAL_PRIORITY_CLASS |
                               EXTENDED_STARTUPINFO_PRESENT | extra,
                               NULL, g_dir, &si.StartupInfo, pi)) {
                r = 1;
                if (i > 0) log_line("engine: started from path %d (%ls)", i + 1, sp->paths[i]);
            } else {
                g_spawn_err = GetLastError();
            }
        }
    }
    DeleteProcThreadAttributeList(attr);
    HeapFree(GetProcessHeap(), 0, attr);
    return r;
}

enum { SPAWN_OK = 0, SPAWN_OUTSIDE, SPAWN_FAILED, SPAWN_NO_JOB };

/*
 * Creates the engine suspended and, wherever possible, inside g_job:
 *  - Windows 10 and later: created inside the job (JOB_LIST), so there is no
 *    moment in which it exists outside it;
 *  - older systems (or when that fails): created suspended, then assigned;
 *    a process that cannot be assigned is terminated, never resumed;
 *  - only on systems that cannot nest jobs (older than Windows 8, which
 *    also have no JOB_LIST): the app itself runs in a job (Windows 7: Task
 *    Scheduler runs the logon task in its own job) that lets the engine
 *    neither in nor break away: SPAWN_OUTSIDE, the engine runs without
 *    g_job. It still cannot outlive the app: our end of its stdin is never
 *    inheritable, so it sees end-of-file and stops itself
 *    (--stop-on-stdin-eof) whenever the app exits or dies - engine_start
 *    accepts such an engine only when it confirmed its stdin watch before
 *    "Filter activated". On Windows 8 and later jobs nest: a denial there is
 *    unexpected and stays SPAWN_NO_JOB.
 *    Honest window: the engine is created suspended (the image check needs
 *    that). If the app dies between that and ResumeThread - a few ms, the
 *    image check and the reader start - the suspended engine never runs its
 *    watcher and stays until reboot: a process with no filter open, holding
 *    the exe image open (it cannot be deleted meanwhile). Nothing else can
 *    end it, as it is in no job of ours.
 * SPAWN_NO_JOB: our job could not take it for another reason.
 * how: what happened, for the log.
 */
typedef LONG (WINAPI *rtl_get_version_fn)(OSVERSIONINFOW *);
static int os_before_win8(void) {
    OSVERSIONINFOW v;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    /* RtlGetVersion tells the truth; GetVersionEx lies without a manifest entry */
    rtl_get_version_fn f = nt ? (rtl_get_version_fn)(void *)GetProcAddress(nt, "RtlGetVersion") : NULL;
    ZeroMemory(&v, sizeof(v));
    v.dwOSVersionInfoSize = sizeof(v);
    if (!f || f(&v) != 0) return 0;   /* unknown: assume jobs nest (no outside mode) */
    return v.dwMajorVersion < 6 || (v.dwMajorVersion == 6 && v.dwMinorVersion < 2);
}

static int spawn_in_job(const spawn_t *sp, PROCESS_INFORMATION *pi, const char **how) {
    int r = create_engine(sp, 1, 0, pi);
    int no_job_list = r == -1;
    BOOL in_a_job = FALSE;
    DWORD e;
    if (r == 1) { *how = "created in the job"; return SPAWN_OK; }
    if (r == 0) log_line("engine: creating it inside the job failed (%lu), assigning it instead", g_spawn_err);
    if (create_engine(sp, 0, 0, pi) != 1) return SPAWN_FAILED;
    if (AssignProcessToJobObject(g_job, pi->hProcess)) { *how = "assigned to the job"; return SPAWN_OK; }
    e = GetLastError();
    kill_unstarted(pi);
    if (e == ERROR_ACCESS_DENIED && IsProcessInJob(GetCurrentProcess(), NULL, &in_a_job) && in_a_job) {
        /* the app's own job is in the way (no nesting): break away from it */
        if (create_engine(sp, 0, CREATE_BREAKAWAY_FROM_JOB, pi) == 1) {
            if (AssignProcessToJobObject(g_job, pi->hProcess)) {
                *how = "broke away, assigned to the job";
                return SPAWN_OK;
            }
            g_spawn_err = GetLastError();
            kill_unstarted(pi);
            return SPAWN_NO_JOB;
        }
        /* the outer job allows no breakaway either */
        if (!no_job_list || !os_before_win8()) {
            log_line("engine: our job refused it although jobs nest on this system (%lu)", e);
            g_spawn_err = e;
            return SPAWN_NO_JOB;
        }
        if (create_engine(sp, 0, 0, pi) != 1) return SPAWN_FAILED;
        *how = "outside the job (outer job, no nesting): stops when the app's pipe closes";
        return SPAWN_OUTSIDE;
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
    /* controller thread only; too big for its stack budget. wargs is static
     * as well: sp.wargs points to it and sp outlives this call */
    static wchar_t wargs[1024];
    static spawn_t sp;
    HANDLE out_rd = NULL, out_wr = NULL, in_rd = NULL, in_wr = NULL;
    LONG ctx_gen;   /* ctx belongs to the reader once it runs */
    HANDLE t = NULL, th, wproc = NULL, wreader = NULL, waits[3], cancel = g_cancel_ev;
    PROCESS_INFORMATION pi;
    reader_ctx *ctx;
    const char *how = "";
    DWORD r, nw = 2;
    int s;

    EnterCriticalSection(&g_lock);
    g_ui.driver_err = 0;   /* an old driver error must not label a new failure */
    g_ui.app_err = 0;      /* nor an old start error of the app's own (JOB/IMAGE/SPAWN) */
    LeaveCriticalSection(&g_lock);
    /* nor make engine_fatal() stop on a failure before the engine ran */
    InterlockedExchange(&g_engine_err, 0);
    build_args(preset, dns, args, sizeof(args));
    /* Already running with exactly these arguments: keep it. Restarting
     * would only drop the user's connections for nothing (a watchdog or
     * rescan that ends on the same preset). --stop-on-stdin-eof is added to
     * every engine's command line (create_engine), never to args. */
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
    ZeroMemory(&sp, sizeof(sp));
    sp.npaths = self_exe_paths(sp.paths);
    if (!sp.npaths) {
        log_line("engine: the path of the locked exe could not be read (%lu): not started", GetLastError());
        start_refused(ENGINE_ERR_IMAGE);
        return ENGINE_START_FAILED;
    }
    if (!MultiByteToWideChar(CP_ACP, 0, args, -1, wargs, 1024)) return ENGINE_START_FAILED;
    sp.wargs = wargs;
    ctx = (reader_ctx *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*ctx));
    if (!ctx) return ENGINE_START_FAILED;
    log_line("starting engine: preset %d: %s", preset, args);

    /* Both pipes are created non-inheritable; only the child's two ends
     * become inheritable, and only while the engine is being created (under
     * the spawn lock); the handle list hands exactly those two over. */
    if (!CreatePipe(&out_rd, &out_wr, NULL, 0)) { HeapFree(GetProcessHeap(), 0, ctx); return ENGINE_START_FAILED; }
    if (!CreatePipe(&in_rd, &in_wr, NULL, 0)) {
        CloseHandle(out_rd); CloseHandle(out_wr);
        HeapFree(GetProcessHeap(), 0, ctx);
        return ENGINE_START_FAILED;
    }

    ResetEvent(g_engine_active);
    InterlockedExchange(&g_engine_err, 0);
    InterlockedExchange(&g_reset_blocker, 0);   /* a new engine run: its own reset distance */
    InterlockedExchange(&g_reset_server, 0);
    ctx_gen = ctx->gen = InterlockedIncrement(&g_engine_gen);   /* older readers stop acting from here */
    EnterCriticalSection(&g_lock);
    g_ui.st_packets = g_ui.st_https = g_ui.st_http = g_ui.st_excluded = g_ui.st_dns = 0;
    g_ui.st_known = 0;
    LeaveCriticalSection(&g_lock);
    ZeroMemory(&pi, sizeof(pi));
    sp.in = in_rd;
    sp.out = out_wr;
    engine_spawn_lock();
    if (SetHandleInformation(out_wr, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) &&
        SetHandleInformation(in_rd, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) {
        s = spawn_in_job(&sp, &pi, &how);
    } else {
        g_spawn_err = GetLastError();
        s = SPAWN_FAILED;
    }
    CloseHandle(out_wr);   /* the child's ends: the engine holds the only copies now */
    CloseHandle(in_rd);
    engine_spawn_unlock();
    if (s == SPAWN_FAILED || s == SPAWN_NO_JOB) {
        CloseHandle(out_rd); CloseHandle(in_wr);
        HeapFree(GetProcessHeap(), 0, ctx);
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
        HeapFree(GetProcessHeap(), 0, ctx);
        start_refused(ENGINE_ERR_IMAGE);
        return ENGINE_START_FAILED;
    }
    ctx->pipe = out_rd;
    t = CreateThread(NULL, 64 * 1024, engine_reader, ctx, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    /* own handles for the waits below: a concurrent engine_stop (the UI
     * thread on exit) may close the published ones meanwhile */
    if (!t || !DuplicateHandle(GetCurrentProcess(), pi.hProcess, GetCurrentProcess(), &wproc, SYNCHRONIZE, FALSE, 0) ||
        !DuplicateHandle(GetCurrentProcess(), t, GetCurrentProcess(), &wreader, SYNCHRONIZE, FALSE, 0)) {
        log_line("engine: no reader thread (%lu): not started", GetLastError());
        kill_unstarted(&pi);   /* the reader then sees the pipe break */
        if (t) {
            WaitForSingleObject(t, 2000);
            CloseHandle(t);
        } else {
            CloseHandle(out_rd);
            HeapFree(GetProcessHeap(), 0, ctx);
        }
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
    g_engine_outside = s == SPAWN_OUTSIDE;
    if (g_quitting || cancel_signalled()) {
        int quitting = g_quitting != 0;
        CloseHandle(th);   /* never resumed */
        engine_stop_ex(0, 2000);
        CloseHandle(wproc); CloseHandle(wreader);
        return quitting ? ENGINE_START_FAILED : ENGINE_START_CANCELLED;
    }
    ResumeThread(th);
    CloseHandle(th);

    waits[0] = g_engine_active;
    waits[1] = wproc;
    if (cancel) waits[nw++] = cancel;
    r = WaitForMultipleObjects(nw, waits, FALSE, ENGINE_START_WAIT_MS);
    /* The engine exited: let the reader finish the pipe first - before
     * g_engine_err is read (otherwise the reason is lost), and before the
     * outcome is decided: an engine that printed "Filter activated" and died
     * at once may exit before its reader has reached that line. Confirmed is
     * confirmed: it counts as started, whichever the wait saw first, and its
     * death is then seen by the normal exit path (the controller's wait on
     * engine_wait_handle: "engine exited unexpectedly", the crash rule). */
    if (r == WAIT_OBJECT_0 + 1) {
        WaitForSingleObject(wreader, 2000);
        if (WaitForSingleObject(g_engine_active, 0) == WAIT_OBJECT_0) {
            log_line("engine: filter activated, then exited at once");
            r = WAIT_OBJECT_0;
        }
    }
    /* "Engine: stdin watch active" comes before "Filter activated" on the
     * same pipe, read by one thread in order: decided here, at activation */
    if (r == WAIT_OBJECT_0 && g_watch_confirmed != ctx_gen) {
        if (g_engine_outside) {
            log_line("engine: outside the job without a confirmed stdin watch: terminated");
            CloseHandle(wproc); CloseHandle(wreader);
            engine_stop_ex(0, 2000);
            start_refused(ENGINE_ERR_JOB);
            return ENGINE_START_FAILED;
        }
        log_line("engine: no stdin watch confirmed (no graceful stop; the job still ends it)");
    }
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
        engine_stop_ex(0, 2000);
        return ENGINE_START_CANCELLED;
    }
    CloseHandle(wproc); CloseHandle(wreader);
    log_line("engine did not start (wait=%lu, err=%ld)", r, g_engine_err);
    /* one bounded reader wait in total: already done above when it exited */
    engine_stop_ex(0, r == WAIT_OBJECT_0 + 1 ? 0 : 2000);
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
        return L"Motor güvenli biçimde başlatılamadı: Windows iş nesnesi (job) kurulamadı. "
               L"Bilgisayarı yeniden başlatıp tekrar deneyin; sürerse TurkishDPI'ı kaldırıp yeniden indirin.";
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
