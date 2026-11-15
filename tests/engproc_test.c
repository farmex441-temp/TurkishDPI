/* MSVC: /Isrc/app /Isrc/engine tests/engproc_test.c advapi32.lib */
/*
 * TurkishDPI: the engine process control of src/app/engine_proc.c (start,
 * stop, job object, handle list, image check, cancel, graceful stop) against
 * real processes - no elevation, no driver, no network. The engine child is
 * this test exe itself: started as "<exe> --engine --stop-on-stdin-eof ARGS"
 * it plays the engine (mode from ENGPROC_MODE):
 *   ok     prints "Filter activated", waits for end-of-file on stdin, then
 *          "Engine stopping: stdin closed", a final STATS line,
 *          "Engine stopped", exit 0 (the contract in src/engine/engine.h)
 *   noeof  prints "Filter activated" and ignores stdin (never stops)
 *   hang   never prints "Filter activated", ignores stdin
 *   fail   prints "Error opening filter: 2", exit 1
 * Every child appends "<pid> <mode>" to ENGPROC_MARKER when it runs, so a
 * child that must never have been resumed is caught. ENGPROC_PROBE names an
 * inheritable event of the parent: a child that can signal it inherited a
 * handle it must not have.
 *
 *   engproc_test              all cases, 200 start/stop cycles
 *   engproc_test --cycles N   N cycles (e.g. 1000)
 *   engproc_test --sub MODE   (internal) an "app" that starts one engine and
 *                             sleeps, killed by the parent (kill-on-close)
 * Works in "engproc_test.dir" under the current directory and removes it.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- hooks: the calls engine_proc.c makes that a test must fail ---------- */
static int t_no_job_list;              /* the system does not know PROC_THREAD_ATTRIBUTE_JOB_LIST */
static DWORD t_assign_err;             /* AssignProcessToJobObject fails with this... */
static int t_assign_fail_count;        /* ...this many times */
static int t_fake_in_job;              /* IsProcessInJob(self) says yes */
static int t_bad_image;                /* the started image is some other file */

static BOOL WINAPI test_upta(LPPROC_THREAD_ATTRIBUTE_LIST l, DWORD f, DWORD_PTR a, PVOID v, SIZE_T s, PVOID p,
                             PSIZE_T r) {
    if (t_no_job_list && a == 0x0002000D) { SetLastError(ERROR_NOT_SUPPORTED); return FALSE; }
    return UpdateProcThreadAttribute(l, f, a, v, s, p, r);
}
static BOOL WINAPI test_assign(HANDLE j, HANDLE p) {
    if (t_assign_fail_count > 0) { t_assign_fail_count--; SetLastError(t_assign_err); return FALSE; }
    return AssignProcessToJobObject(j, p);
}
static BOOL WINAPI test_ipij(HANDLE p, HANDLE j, PBOOL r) {
    if (t_fake_in_job && p == GetCurrentProcess() && !j) { *r = TRUE; return TRUE; }
    return IsProcessInJob(p, j, r);
}
static BOOL WINAPI test_qfpin(HANDLE p, DWORD f, LPWSTR out, PDWORD n) {
    if (t_bad_image) {
        UINT k = GetSystemDirectoryW(out, *n);
        if (!k || k + 14 >= *n) return FALSE;
        wcscat(out, L"\\kernel32.dll");
        *n = (DWORD)wcslen(out);
        return TRUE;
    }
    return QueryFullProcessImageNameW(p, f, out, n);
}
#define UpdateProcThreadAttribute test_upta
#define AssignProcessToJobObject test_assign
#define IsProcessInJob test_ipij
#define QueryFullProcessImageNameW test_qfpin

#include "../src/app/engine_proc.c"   /* the code under test */

#undef UpdateProcThreadAttribute
#undef AssignProcessToJobObject
#undef IsProcessInJob
#undef QueryFullProcessImageNameW

/* ---------- what engine_proc.c links against (app.c, log.c, ui.c) ---------- */
wchar_t g_dir[MAX_PATH], g_exe[MAX_PATH];
HANDLE g_self_exe = INVALID_HANDLE_VALUE;
HANDLE g_job;
volatile LONG g_quitting;
int g_running_preset = -1, g_dns_hybrid = 1, g_n_block_ips = 1, g_payment_protect = 1;
char g_block_ips[8][16] = { "195.175.254.2" };
CRITICAL_SECTION g_lock;
ui_state_t g_ui;

static CRITICAL_SECTION log_cs;
static char logbuf[1 << 20];
static size_t loglen;

void log_write(const char *data, DWORD len) {
    EnterCriticalSection(&log_cs);
    if (loglen + len < sizeof(logbuf) - 1) {
        memcpy(logbuf + loglen, data, len);
        loglen += len;
        logbuf[loglen] = 0;
    }
    LeaveCriticalSection(&log_cs);
}
void log_line(const char *fmt, ...) {
    char b[1024];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(b, sizeof(b) - 2, fmt, ap);
    va_end(ap);
    if (n < 0 || n > (int)sizeof(b) - 3) n = (int)sizeof(b) - 3;
    b[n++] = '\r';
    b[n++] = '\n';
    log_write(b, (DWORD)n);
}
void ui_refresh(void) { }

static int log_has(const char *s) {
    int r;
    EnterCriticalSection(&log_cs);
    r = strstr(logbuf, s) != NULL;
    LeaveCriticalSection(&log_cs);
    return r;
}
static void log_clear(void) {
    EnterCriticalSection(&log_cs);
    loglen = 0;
    logbuf[0] = 0;
    LeaveCriticalSection(&log_cs);
}

/* ---------- the child ("engine") ---------- */
static void marker_append(const char *mode) {
    char path[MAX_PATH], line[64];
    DWORD w;
    HANDLE h;
    if (!GetEnvironmentVariableA("ENGPROC_MARKER", path, MAX_PATH)) return;
    h = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    snprintf(line, sizeof(line), "%lu %s\n", (unsigned long)GetCurrentProcessId(), mode);
    WriteFile(h, line, (DWORD)strlen(line), &w, NULL);
    CloseHandle(h);
}

static int child_main(void) {
    char mode[16] = "ok", probe[32];
    setvbuf(stdout, NULL, _IONBF, 0);
    GetEnvironmentVariableA("ENGPROC_MODE", mode, sizeof(mode));
    marker_append(mode);
    if (GetEnvironmentVariableA("ENGPROC_PROBE", probe, sizeof(probe))) {
        HANDLE h = (HANDLE)(ULONG_PTR)strtoull(probe, NULL, 16);
        printf("child: probe %s\n", SetEvent(h) ? "INHERITED" : "clean");
    }
    printf("TurkishDPI engine test\n");
    if (!strcmp(mode, "fail")) { printf("Error opening filter: 2\n"); return 1; }
    if (!strcmp(mode, "hang")) { Sleep(INFINITE); return 3; }
    printf("Filter activated\n");
    if (!strcmp(mode, "noeof")) { Sleep(INFINITE); return 3; }
    {
        char b[64];
        DWORD n;
        HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
        while (ReadFile(in, b, sizeof(b), &n, NULL) && n > 0) { }
    }
    printf("Engine stopping: stdin closed\n");
    printf("STATS packets=1 https=2 http=3 excluded=4 dns=5 maxpay=0\n");
    printf("Engine stopped\n");
    return 0;
}

/* ---------- parent set-up, as app.c does it ---------- */
static wchar_t g_marker[MAX_PATH];

static void app_setup(void) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jl;
    InitializeCriticalSection(&g_lock);
    InitializeCriticalSection(&log_cs);
    GetModuleFileNameW(NULL, g_exe, MAX_PATH);
    g_self_exe = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    g_job = CreateJobObjectW(NULL, NULL);
    ZeroMemory(&jl, sizeof(jl));
    jl.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &jl, sizeof(jl));
    g_engine_active = CreateEventW(NULL, TRUE, FALSE, NULL);
    GetCurrentDirectoryW(MAX_PATH, g_dir);
}

static void set_mode(const char *m) { SetEnvironmentVariableA("ENGPROC_MODE", m); }

/* lines of the marker file */
static int marker_lines(void) {
    char buf[65536];
    DWORD n = 0;
    int c = 0;
    HANDLE h = CreateFileW(g_marker, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ReadFile(h, buf, sizeof(buf) - 1, &n, NULL);
    CloseHandle(h);
    for (DWORD i = 0; i < n; i++) c += buf[i] == '\n';
    return c;
}
/* pid on the last line of the marker file, 0 if none */
static DWORD marker_last_pid(void) {
    char buf[65536];
    DWORD n = 0;
    int i;
    HANDLE h = CreateFileW(g_marker, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ReadFile(h, buf, sizeof(buf) - 1, &n, NULL);
    CloseHandle(h);
    buf[n] = 0;
    if (n < 2) return 0;
    for (i = (int)n - 2; i > 0 && buf[i - 1] != '\n'; i--) { }
    return (DWORD)strtoul(buf + i, NULL, 10);
}
/* 1 if process pid ends (or is gone) within ms */
static int pid_gone_within(DWORD pid, DWORD ms) {
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
    DWORD r;
    if (!p) return 1;
    r = WaitForSingleObject(p, ms);
    CloseHandle(p);
    return r == WAIT_OBJECT_0;
}

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { printf("FAIL %s:%d %s (%s)\n", __FILE__, __LINE__, what, #c); fails++; } } while (0)

static void reset_hooks(void) {
    t_no_job_list = 0; t_assign_err = 0; t_assign_fail_count = 0; t_fake_in_job = 0; t_bad_image = 0;
}

static int engine_in_our_job(void) {
    BOOL in = FALSE;
    return g_engine.hProcess && IsProcessInJob(g_engine.hProcess, g_job, &in) && in;
}

/* ---------- cases ---------- */
static void case_basic(HANDLE probe) {
    DWORD t0, ms, pid;
    log_clear();
    set_mode("ok");
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "start");
    CHECK(engine_in_our_job(), "engine in the job");
    pid = g_engine.dwProcessId;
    CHECK(log_has("--stop-on-stdin-eof") == 0, "the option is not part of the logged preset arguments");
    CHECK(strstr(g_running_args, "--stop-on-stdin-eof") == NULL, "nor of g_running_args");
    /* same arguments: the running engine is kept */
    CHECK(engine_start(0, 0) == ENGINE_START_OK && g_engine.dwProcessId == pid, "same arguments keep the engine");
    t0 = GetTickCount();
    engine_stop();
    ms = GetTickCount() - t0;
    printf("graceful stop: %lu ms\n", (unsigned long)ms);
    CHECK(ms < 500, "graceful stop well under a second");
    CHECK(log_has("Engine stopping: stdin closed") && log_has("Engine stopped\r\n"), "final lines logged");
    CHECK(log_has("engine stopped: exit code 0"), "exit code 0, not terminated");
    CHECK(g_ui.st_packets == 1 && g_ui.st_dns == 5, "final STATS line read");
    CHECK(log_has("child: probe clean") && !log_has("INHERITED"), "no other handle inherited");
    CHECK(WaitForSingleObject(probe, 0) == WAIT_TIMEOUT, "probe event untouched");
    CHECK(pid_gone_within(pid, 0), "engine process gone");
    CHECK(g_running_preset == -1 && !engine_alive(), "state cleared");
}

/* Windows 10 and later (GetSystemCpuSetInformation is new there) know
 * PROC_THREAD_ATTRIBUTE_JOB_LIST: the engine must be created inside the job. */
static void case_born_in_job(void) {
    int win10 = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetSystemCpuSetInformation") != NULL;
    log_clear();
    set_mode("ok");
    CHECK(engine_start(1, 0) == ENGINE_START_OK, "start");
    printf("start path: %s (Windows 10+: %d)\n", log_has("created in the job") ? "created in the job" :
                                                 log_has("assigned to the job") ? "assigned" : "?", win10);
    if (win10) CHECK(log_has("created in the job"), "born in the job");
    else CHECK(log_has("assigned to the job"), "assigned to the job");
    CHECK(engine_in_our_job(), "engine in the job");
    engine_stop();
}

static void case_legacy(void) {
    log_clear();
    reset_hooks();
    t_no_job_list = 1;
    set_mode("ok");
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "start without JOB_LIST");
    CHECK(log_has("assigned to the job"), "assigned after creation");
    CHECK(engine_in_our_job(), "engine in the job");
    engine_stop();
    CHECK(log_has("engine stopped: exit code 0"), "graceful");
    reset_hooks();
}

static void case_assign_fails(void) {
    int before = marker_lines();
    log_clear();
    reset_hooks();
    t_no_job_list = 1;
    t_assign_err = ERROR_INVALID_PARAMETER;
    t_assign_fail_count = 1;
    set_mode("ok");
    CHECK(engine_start(0, 0) == ENGINE_START_FAILED, "fails");
    CHECK(g_engine_err == ENGINE_ERR_JOB, "fatal code: job");
    CHECK(marker_lines() == before, "the child never ran");
    CHECK(!g_engine.hProcess, "nothing published");
    reset_hooks();
}

static void case_win7_breakaway(void) {
    int before = marker_lines(), r;
    log_clear();
    reset_hooks();
    t_no_job_list = 1;
    t_assign_err = ERROR_ACCESS_DENIED;   /* Windows 7: the app's own job is in the way */
    t_assign_fail_count = 1;
    t_fake_in_job = 1;
    set_mode("ok");
    r = engine_start(0, 0);
    if (r == ENGINE_START_OK) {
        CHECK(log_has("broke away, assigned to the job"), "breakaway path");
        CHECK(engine_in_our_job(), "engine in the job");
        engine_stop();
    } else {
        /* the test itself runs in a job that allows no breakaway */
        CHECK(r == ENGINE_START_FAILED && g_engine_err == ENGINE_ERR_JOB, "refused");
        CHECK(marker_lines() == before, "the child never ran");
    }
    printf("windows 7 path: %s\n", r == ENGINE_START_OK ? "broke away" : "refused (no breakaway allowed)");
    /* Windows 7 without breakaway: both assignments fail -> refused */
    log_clear();
    before = marker_lines();
    t_assign_fail_count = 2;
    CHECK(engine_start(0, 0) == ENGINE_START_FAILED && g_engine_err == ENGINE_ERR_JOB, "refused");
    CHECK(marker_lines() == before, "the child never ran");
    reset_hooks();
}

static void case_bad_image(void) {
    int before = marker_lines();
    log_clear();
    reset_hooks();
    t_bad_image = 1;
    set_mode("ok");
    CHECK(engine_start(0, 0) == ENGINE_START_FAILED, "refused");
    CHECK(g_engine_err == ENGINE_ERR_IMAGE, "fatal code: image");
    CHECK(log_has("not the locked exe"), "logged");
    CHECK(marker_lines() == before, "the child never ran");
    reset_hooks();
}

static void case_engine_error(void) {
    log_clear();
    set_mode("fail");
    CHECK(engine_start(0, 0) == ENGINE_START_FAILED, "fails");
    CHECK(g_engine_err == 2, "the engine's error code is read before the pipe closes");
}

static void case_noeof(void) {
    DWORD t0, ms;
    log_clear();
    set_mode("noeof");
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "start");
    t0 = GetTickCount();
    engine_stop();
    ms = GetTickCount() - t0;
    printf("stop of an engine that ignores stdin: %lu ms\n", (unsigned long)ms);
    CHECK(ms >= ENGINE_STOP_GRACE_MS - 50 && ms < ENGINE_STOP_GRACE_MS + 1500, "terminated after the grace time");
    CHECK(log_has("engine terminated: exit code 1"), "terminated");
}

static HANDLE g_cancel;
static DWORD WINAPI cancel_later(LPVOID p) {
    Sleep((DWORD)(ULONG_PTR)p);
    SetEvent(g_cancel);
    return 0;
}

static void case_cancel(void) {
    DWORD t0, ms, pid;
    HANDLE t;
    int before;
    g_cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
    engine_set_cancel_event(g_cancel);
    /* during the wait for "Filter activated" */
    log_clear();
    set_mode("hang");
    t = CreateThread(NULL, 0, cancel_later, (LPVOID)(ULONG_PTR)300, 0, NULL);
    t0 = GetTickCount();
    CHECK(engine_start(0, 0) == ENGINE_START_CANCELLED, "cancelled");
    ms = GetTickCount() - t0;
    printf("cancelled start returned after %lu ms (cancel at 300 ms)\n", (unsigned long)ms);
    CHECK(ms < 1000, "promptly");
    pid = marker_last_pid();
    CHECK(pid && pid_gone_within(pid, 1000), "no engine left running");
    CHECK(!g_engine.hProcess && g_running_preset == -1, "state cleared");
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    /* already signalled: nothing is started at all */
    before = marker_lines();
    set_mode("ok");
    CHECK(engine_start(0, 0) == ENGINE_START_CANCELLED, "cancelled before it starts");
    CHECK(marker_lines() == before, "nothing started");
    /* not signalled: unchanged behaviour */
    ResetEvent(g_cancel);
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "starts with the event set but not signalled");
    engine_stop();
    engine_set_cancel_event(NULL);
    CloseHandle(g_cancel);
}

/* The "app" dies: its engine must end by itself (job kill-on-close). */
static void case_app_killed(const char *mode, const char *what) {
    wchar_t cmd[MAX_PATH + 64];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    int before = marker_lines();
    DWORD pid = 0, t0;
    wchar_t wmode[16];
    MultiByteToWideChar(CP_ACP, 0, mode, -1, wmode, 16);
    _snwprintf(cmd, MAX_PATH + 63, L"\"%ls\" --sub %ls", g_exe, wmode);
    cmd[MAX_PATH + 63] = 0;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessW(g_exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CHECK(0, "sub-app started");
        return;
    }
    for (int i = 0; i < 200 && marker_lines() == before; i++) Sleep(20);
    pid = marker_lines() > before ? marker_last_pid() : 0;
    CHECK(pid != 0, "the sub-app's engine runs");
    if (!strcmp(mode, "ok")) Sleep(200);   /* past "Filter activated" */
    TerminateProcess(pi.hProcess, 9);
    WaitForSingleObject(pi.hProcess, 5000);
    t0 = GetTickCount();
    CHECK(pid && pid_gone_within(pid, 1000), what);
    printf("%s: engine gone %lu ms after the app died\n", what, (unsigned long)(GetTickCount() - t0));
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

static void case_cycles(int n) {
    DWORD h0 = 0, h1 = 0, t0, worst = 0;
    unsigned long long total = 0;
    int ok = 0;
    set_mode("ok");
    /* warm-up: thread pool, heap, etc. */
    if (engine_start(0, 0) == ENGINE_START_OK) engine_stop();
    log_clear();
    GetProcessHandleCount(GetCurrentProcess(), &h0);
    for (int i = 0; i < n; i++) {
        DWORD ms;
        if (engine_start(i & 1, 0) == ENGINE_START_OK) ok++;
        t0 = GetTickCount();
        engine_stop();
        ms = GetTickCount() - t0;
        total += ms;
        if (ms > worst) worst = ms;
        if ((i & 63) == 0) log_clear();
    }
    GetProcessHandleCount(GetCurrentProcess(), &h1);
    printf("%d start/stop cycles: %d started, handles %lu -> %lu, stop avg %.1f ms, worst %lu ms\n", n, ok,
           (unsigned long)h0, (unsigned long)h1, n ? (double)total / n : 0.0, (unsigned long)worst);
    CHECK(ok == n, "every cycle started");
    CHECK(h1 <= h0 + 2, "no handle growth");
}

static int sub_main(const char *mode) {
    app_setup();
    set_mode(mode);
    engine_start(0, 0);
    Sleep(INFINITE);
    return 0;
}

int main(int argc, char **argv) {
    wchar_t dir[MAX_PATH];
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE probe;
    char pv[32];
    int cycles = 200;
    if (argc >= 2 && !strcmp(argv[1], "--engine")) return child_main();
    if (argc >= 3 && !strcmp(argv[1], "--sub")) return sub_main(argv[2]);
    if (argc >= 3 && !strcmp(argv[1], "--cycles")) cycles = atoi(argv[2]);
    setvbuf(stdout, NULL, _IONBF, 0);

    GetCurrentDirectoryW(MAX_PATH, dir);
    wcscat(dir, L"\\engproc_test.dir");
    CreateDirectoryW(dir, NULL);
    _snwprintf(g_marker, MAX_PATH - 1, L"%ls\\marker.txt", dir);
    DeleteFileW(g_marker);
    SetEnvironmentVariableW(L"ENGPROC_MARKER", g_marker);
    app_setup();
    if (g_self_exe == INVALID_HANDLE_VALUE || !g_job) { printf("set-up failed\n"); return 2; }
    /* an inheritable handle the engine must NOT get */
    probe = CreateEventW(&sa, TRUE, FALSE, NULL);
    snprintf(pv, sizeof(pv), "%llx", (unsigned long long)(ULONG_PTR)probe);
    SetEnvironmentVariableA("ENGPROC_PROBE", pv);

    case_basic(probe);
    case_born_in_job();
    case_legacy();
    case_assign_fails();
    case_win7_breakaway();
    case_bad_image();
    case_engine_error();
    case_noeof();
    case_cancel();
    case_app_killed("hang", "app killed during the start");
    case_app_killed("noeof", "app killed while the engine runs (engine ignores stdin)");
    case_app_killed("ok", "app killed while the engine runs");
    case_cycles(cycles);

    CloseHandle(probe);
    DeleteFileW(g_marker);
    RemoveDirectoryW(dir);
    printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "OK", checks, fails);
    return fails ? 1 : 0;
}
