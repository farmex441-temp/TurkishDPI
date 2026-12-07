/* MSVC: /Isrc/app /Isrc/engine tests/engproc_test.c src/app/statsline.c advapi32.lib */
/*
 * TurkishDPI: the engine process control of src/app/engine_proc.c (start,
 * stop, job object, handle list, image check, cancel, graceful stop) against
 * real processes - no elevation, no driver, no network. The engine child is
 * this test exe itself: started as "<exe> --engine --stop-on-stdin-eof ARGS"
 * it plays the engine (mode from ENGPROC_MODE):
 *   ok     prints "Engine: stdin watch active" and "Filter activated", waits
 *          for end-of-file on stdin, then "Engine stopping: stdin closed", a
 *          final STATS line, "Engine stopped", exit 0 (the contract in
 *          src/engine/engine.h)
 *   noeof  prints only "Filter activated" (no watcher) and ignores stdin
 *   hang   never prints "Filter activated", ignores stdin
 *   fail   prints "Error opening filter: 2", exit 1
 *   slowstart  like ok, 500 ms before the confirmation and activation
 *          (stdin is watched only once the filter is open, as in the engine)
 *   crash  confirms, prints "Filter activated", exits with 0xC0000005
 *   note   prints the engine's "--stop-on-stdin-eof ignored" note and
 *          "Filter activated", then ignores stdin
 *   liar   confirms, prints "Filter activated", then ignores stdin
 * The Windows 7 / outer-job paths and the start-path fallbacks are forced
 * with hooks on the Win32 calls engine_proc.c makes.
 * Every child appends "<pid> <mode>" to ENGPROC_MARKER when it runs, so a
 * child that must never have been resumed is caught. ENGPROC_PROBE names an
 * inheritable event of the parent: a child that can signal it inherited a
 * handle it must not have.
 *
 *   engproc_test              all cases, 200 start/stop cycles
 *   engproc_test --cycles N   N cycles (e.g. 1000)
 *   engproc_test --sub MODE [outside]   (internal) an "app" that starts one
 *                             engine and sleeps, killed by the parent; it runs
 *                             in a kill-on-close job of the test, so nothing
 *                             stays behind if the test itself dies
 * CI runs the default (short); 1000 cycles are for a manual run.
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
static int t_no_breakaway;             /* the outer job allows no breakaway */
static BOOL WINAPI test_cp(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inh,
                           DWORD flags, LPVOID env, LPCWSTR dir, LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi) {
    if (t_no_breakaway && (flags & CREATE_BREAKAWAY_FROM_JOB)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return CreateProcessW(app, cmd, pa, ta, inh, flags, env, dir, si, pi);
}
static int t_final_fail;               /* bit 0: no DOS path, bit 1: no volume GUID path */
static DWORD WINAPI test_gfpn(HANDLE h, LPWSTR out, DWORD n, DWORD flags) {
    int guid = (flags & VOLUME_NAME_GUID) != 0;
    if ((t_final_fail & 1) && !guid) { SetLastError(ERROR_PATH_NOT_FOUND); return 0; }
    if ((t_final_fail & 2) && guid) { SetLastError(ERROR_PATH_NOT_FOUND); return 0; }
    return GetFinalPathNameByHandleW(h, out, n, flags);
}
static DWORD t_os_major, t_os_minor;    /* RtlGetVersion says this (0: the real one) */
static LONG WINAPI test_rtlgv(OSVERSIONINFOW *v) {
    v->dwMajorVersion = t_os_major;
    v->dwMinorVersion = t_os_minor;
    return 0;
}
static FARPROC WINAPI test_gpa(HMODULE m, LPCSTR name) {
    if (t_os_major && !strcmp(name, "RtlGetVersion")) return (FARPROC)(void *)test_rtlgv;
    return GetProcAddress(m, name);
}
#define UpdateProcThreadAttribute test_upta
#define AssignProcessToJobObject test_assign
#define IsProcessInJob test_ipij
#define QueryFullProcessImageNameW test_qfpin
#define CreateProcessW test_cp
#define GetFinalPathNameByHandleW test_gfpn
#define GetProcAddress test_gpa

#include "../src/app/engine_proc.c"   /* the code under test */

#undef UpdateProcThreadAttribute
#undef AssignProcessToJobObject
#undef IsProcessInJob
#undef QueryFullProcessImageNameW
#undef CreateProcessW
#undef GetFinalPathNameByHandleW
#undef GetProcAddress

/* ---------- what engine_proc.c links against (app.c, log.c, ui.c) ---------- */
wchar_t g_dir[MAX_PATH], g_exe[MAX_PATH];
HANDLE g_self_exe = INVALID_HANDLE_VALUE;
HANDLE g_job;
volatile LONG g_quitting;
int g_running_preset = -1, g_dns_hybrid = 1, g_payment_protect = 1;
/* app.c's accessor: this network's learned block pages. t_blk_known 1: the
 * list t_blk (in ini order) is known; 0: nothing is known for this network
 * (count 0, as app.c returns it then). Default: one known address. */
static int t_blk_known = 1, t_blk_n = 1;
static const char *t_blk[8] = { "195.175.254.2" };
int block_ips_get(char out[8][16], int *known) {
    int n = t_blk_known ? t_blk_n : 0;
    if (known) *known = t_blk_known;
    if (out) {
        memset(out, 0, 8 * 16);
        for (int i = 0; i < n; i++) strcpy(out[i], t_blk[i]);
    }
    return n;
}
CRITICAL_SECTION g_lock;
ui_state_t g_ui;

static CRITICAL_SECTION log_cs;
static char logbuf[1 << 20];
static size_t loglen;

/* t_hold_activation: the reader logs every engine line before it acts on it,
 * so holding it here on "Filter activated" until the engine process has ended
 * makes engine_start's wait see the exit before the activation (the kernel
 * fixes a wait's result when the object is signalled, and the reader is still
 * held then). t_held: the hold happened and the process had ended. */
static volatile LONG t_hold_activation, t_held;
static void hold_activation(void) {
    HANDLE h = NULL;
    EnterCriticalSection(&g_lock);
    if (g_engine.hProcess)
        DuplicateHandle(GetCurrentProcess(), g_engine.hProcess, GetCurrentProcess(), &h, SYNCHRONIZE, FALSE, 0);
    LeaveCriticalSection(&g_lock);
    if (h) {
        if (WaitForSingleObject(h, 5000) == WAIT_OBJECT_0) InterlockedExchange(&t_held, 1);
        CloseHandle(h);
    }
}

void log_write(const char *data, DWORD len) {
    if (t_hold_activation && len >= 16 && !memcmp(data, "Filter activated", 16)) hold_activation();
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
        HANDLE h = (HANDLE)(ULONG_PTR)strtoul(probe, NULL, 10);
        printf("child: probe %s\n", SetEvent(h) ? "INHERITED" : "clean");
    }
    printf("TurkishDPI engine test\n");
    if (!strcmp(mode, "fail")) { printf("Error opening filter: 2\n"); return 1; }
    if (!strcmp(mode, "hang")) { Sleep(INFINITE); return 3; }
    /* like the real engine: stdin is watched only once the filter is open,
     * confirmed before "Filter activated" */
    if (!strcmp(mode, "slowstart")) Sleep(500);
    if (!strcmp(mode, "note")) {   /* what the engine prints when stdin is not a pipe */
        printf("Engine note: --stop-on-stdin-eof ignored, stdin is not a pipe\n");
        printf("Filter activated\n");
        Sleep(INFINITE);
        return 3;
    }
    if (!strcmp(mode, "noeof")) {   /* no watcher, no confirmation */
        printf("Filter activated\n");
        Sleep(INFINITE);
        return 3;
    }
    printf("Engine: stdin watch active\n");
    printf("Filter activated\n");
    /* a stand-in that confirms and then does not watch: what nothing could
     * save outside the job (the real engine's watcher reads until EOF) */
    if (!strcmp(mode, "liar")) { Sleep(INFINITE); return 3; }
    if (!strcmp(mode, "crash")) ExitProcess(0xC0000005u);   /* what a crash looks like from outside */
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
    t_no_breakaway = 0; t_final_fail = 0; t_os_major = t_os_minor = 0;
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

/* The --dns-block-ip arguments: this network's learned addresses in ini
 * order with hybrid DNS on and a known list; none when nothing is known for
 * this network; none with hybrid DNS off (even with a known list). */
static void case_block_ips(void) {
    log_clear();
    set_mode("ok");
    t_blk_known = 1; t_blk_n = 3;
    t_blk[0] = "195.175.254.2"; t_blk[1] = "10.0.0.7"; t_blk[2] = "81.212.3.4";
    g_dns_hybrid = 1;
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "start (hybrid, known list)");
    CHECK(strstr(g_running_args, " --dns-hybrid --dns-block-ip 195.175.254.2 --dns-block-ip 10.0.0.7"
                                 " --dns-block-ip 81.212.3.4") != NULL, "known list: every address, ini order");
    engine_stop();
    t_blk_known = 0;
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "start (hybrid, nothing known)");
    CHECK(strstr(g_running_args, "--dns-hybrid") && !strstr(g_running_args, "--dns-block-ip"),
          "nothing known: no --dns-block-ip");
    engine_stop();
    t_blk_known = 1;
    g_dns_hybrid = 0;
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "start (hybrid off)");
    CHECK(!strstr(g_running_args, "--dns-hybrid") && !strstr(g_running_args, "--dns-block-ip"),
          "hybrid off: no --dns-block-ip");
    engine_stop();
    g_dns_hybrid = 1;
    t_blk_n = 1; t_blk[0] = "195.175.254.2";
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

/* The app runs in a job that does not nest. win7: the system really cannot
 * nest jobs (RtlGetVersion 6.1 and no JOB_LIST): both parts are forced. */
static void hooks_outer_job(int breakaway_ok, int win7) {
    reset_hooks();
    t_no_job_list = 1;
    t_assign_err = ERROR_ACCESS_DENIED;
    t_assign_fail_count = 1000;   /* every assignment */
    t_fake_in_job = 1;
    t_no_breakaway = !breakaway_ok;
    t_os_major = win7 ? 6 : 10;
    t_os_minor = win7 ? 1 : 0;
}

/* nothing of this test's engines may be left: the last marker pid is gone */
static int last_engine_gone(DWORD ms) {
    DWORD pid = marker_last_pid();
    return pid && pid_gone_within(pid, ms);
}

static void case_win7(void) {
    int before, r;
    /* outer job allows breakaway: the engine leaves it and joins ours */
    log_clear();
    hooks_outer_job(1, 1);
    t_assign_fail_count = 1;
    set_mode("ok");
    r = engine_start(0, 0);
    CHECK(r == ENGINE_START_OK, "starts");
    if (log_has("broke away, assigned to the job")) {
        CHECK(engine_in_our_job(), "engine in the job");
        printf("windows 7 path: broke away\n");
    } else {
        /* the test's own (real) job forbids breakaway: outside, like below */
        CHECK(log_has("outside the job (outer job, no nesting)"), "outside");
        printf("windows 7 path: the real job here allows no breakaway, outside mode used\n");
    }
    engine_stop();
    /* breakaway allowed but our job still refuses it: a genuine job failure */
    log_clear();
    before = marker_lines();
    hooks_outer_job(1, 1);
    t_assign_fail_count = 2;
    r = engine_start(0, 0);
    if (log_has("outside the job")) {   /* (the real job here forbids the breakaway) */
        CHECK(r == ENGINE_START_OK, "outside");
        engine_stop();
    } else {
        CHECK(r == ENGINE_START_FAILED && g_engine_err == ENGINE_ERR_JOB, "refused");
        CHECK(marker_lines() == before, "the child never ran");
    }

    /* outer job, no nesting, no breakaway, engine confirms its stdin watch:
     * runs outside g_job */
    log_clear();
    hooks_outer_job(0, 1);
    set_mode("ok");
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "starts outside the job");
    CHECK(log_has("engine: pid") && log_has("outside the job (outer job, no nesting): stops when the app's pipe closes"),
          "logged");
    CHECK(log_has("Engine: stdin watch active"), "confirmation logged");
    CHECK(g_engine.hProcess && !engine_in_our_job(), "NOT in g_job");
    CHECK(g_engine_err == 0, "not an error");
    engine_stop();
    CHECK(log_has("engine stopped: exit code 0"), "graceful stop outside the job");

    /* outside, NO confirmation (the engine's note, or no watcher at all):
     * refused at activation, nothing left running */
    for (int m = 0; m < 2; m++) {
        log_clear();
        hooks_outer_job(0, 1);
        set_mode(m ? "noeof" : "note");
        CHECK(engine_start(0, 0) == ENGINE_START_FAILED && g_engine_err == ENGINE_ERR_JOB, "unconfirmed outside: refused");
        CHECK(log_has("outside the job without a confirmed stdin watch: terminated"), "logged");
        CHECK(last_engine_gone(1000), "nothing left running");
        CHECK(!g_engine.hProcess && !engine_alive(), "state cleared");
    }

    /* Windows 8 and later nest jobs: the same denial is a genuine failure */
    log_clear();
    before = marker_lines();
    hooks_outer_job(0, 0);
    set_mode("ok");
    CHECK(engine_start(0, 0) == ENGINE_START_FAILED && g_engine_err == ENGINE_ERR_JOB, "Windows 8+: refused");
    CHECK(log_has("our job refused it although jobs nest"), "logged");
    CHECK(marker_lines() == before, "nothing ran");
    reset_hooks();
}

/* inside the job an unconfirmed engine runs: logged only */
static void case_unconfirmed_inside(void) {
    log_clear();
    set_mode("noeof");
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "runs");
    CHECK(engine_in_our_job(), "in the job");
    CHECK(log_has("engine: no stdin watch confirmed"), "logged");
    engine_stop();   /* terminated after the grace time: no watcher */
    CHECK(log_has("engine terminated"), "terminated");
}

/* F6: the paths the engine is started from */
static void case_paths(void) {
    wchar_t saved[MAX_PATH], dir[MAX_PATH], p[MAX_PATH], other[MAX_PATH], *slash;
    DWORD drives;
    int letter = 0;
    wcscpy(saved, g_exe);
    wcscpy(dir, g_exe);
    slash = wcsrchr(dir, L'\\');
    *slash = 0;
    set_mode("ok");

    log_clear();
    reset_hooks();
    t_final_fail = 1;   /* no drive letter: the volume GUID path */
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "GUID path");
    CHECK(engine_in_our_job(), "in the job");
    engine_stop();

    t_final_fail = 3;   /* neither: the path the app was started with */
    log_clear();
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "g_exe");
    engine_stop();

    /* g_exe through a subst drive (DefineDosDevice: per session, no admin) */
    drives = GetLogicalDrives();
    for (int c = 'Z'; c >= 'M' && !letter; c--) if (!(drives & (1u << (c - 'A')))) letter = c;
    if (letter) {
        wchar_t dev[3] = { (wchar_t)letter, L':', 0 };
        if (DefineDosDeviceW(0, dev, dir)) {
            _snwprintf(g_exe, MAX_PATH - 1, L"%lc:%ls", (wint_t)letter, saved + wcslen(dir));
            log_clear();
            CHECK(engine_start(0, 0) == ENGINE_START_OK, "subst drive path");
            printf("subst path %ls: %s\n", g_exe, g_engine.hProcess ? "started" : "not started");
            engine_stop();
            DefineDosDeviceW(DDD_REMOVE_DEFINITION, dev, NULL);
        }
    }
    /* g_exe through a directory junction */
    {
        /* wide all the way (no ANSI conversion of the paths); a line that
         * does not fit skips the case instead of running a cut command */
        wchar_t cmdline[MAX_PATH * 2 + 64];
        int pn, cn;
        pn = _snwprintf(p, MAX_PATH - 1, L"%ls\\engproc_test.dir\\jn", g_dir);
        p[MAX_PATH - 1] = 0;
        cn = (pn < 0 || pn >= MAX_PATH - 1) ? -1
             : _snwprintf(cmdline, MAX_PATH * 2 + 63, L"cmd /c mklink /J \"%ls\" \"%ls\" >NUL", p, dir);
        cmdline[MAX_PATH * 2 + 63] = 0;
        if (cn < 0 || cn >= MAX_PATH * 2 + 63) {
            printf("note: junction command line too long, case skipped\n");
        } else if (_wsystem(cmdline) == 0) {
            _snwprintf(g_exe, MAX_PATH - 1, L"%ls%ls", p, saved + wcslen(dir));
            log_clear();
            CHECK(engine_start(0, 0) == ENGINE_START_OK, "junction path");
            printf("junction path %ls: %s\n", g_exe, g_engine.hProcess ? "started" : "not started");
            engine_stop();
            RemoveDirectoryW(p);
        } else {
            printf("note: no junction possible here, case skipped\n");
        }
    }
    /* g_exe with the \\?\ prefix */
    _snwprintf(g_exe, MAX_PATH - 1, L"\\\\?\\%ls", saved);
    log_clear();
    CHECK(engine_start(0, 0) == ENGINE_START_OK, "\\\\?\\ path");
    engine_stop();
    /* \\localhost\C$\... (an admin share: usually not reachable without admin) */
    if (saved[1] == L':') {
        _snwprintf(g_exe, MAX_PATH - 1, L"\\\\localhost\\%lc$%ls", (wint_t)saved[0], saved + 2);
        if (GetFileAttributesW(g_exe) != INVALID_FILE_ATTRIBUTES) {
            log_clear();
            CHECK(engine_start(0, 0) == ENGINE_START_OK, "admin share path");
            printf("admin share path %ls: %s\n", g_exe, g_engine.hProcess ? "started" : "not started");
            engine_stop();
        } else {
            printf("note: %ls not reachable without admin (%lu), case skipped\n", g_exe, GetLastError());
        }
    }
    /* g_exe names ANOTHER file (a copy): the image check refuses it */
    _snwprintf(other, MAX_PATH - 1, L"%ls\\engproc_test.dir\\other.exe", g_dir);
    if (CopyFileW(saved, other, FALSE)) {
        int before = marker_lines();
        wcscpy(g_exe, other);
        log_clear();
        CHECK(engine_start(0, 0) == ENGINE_START_FAILED && g_engine_err == ENGINE_ERR_IMAGE, "copy refused");
        CHECK(marker_lines() == before, "the copy never ran");
        DeleteFileW(other);
    }
    wcscpy(g_exe, saved);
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

/* "Filter activated", then a crash: started (confirmed is confirmed), and the
 * death is seen by the normal exit path. hold 1: the engine has ended before
 * the reader acts on the line, the order a busy machine can produce (it made
 * a CI run fail once); the outcome must not depend on it. */
static void crash_check(int hold) {
    HANDLE h;
    int r;
    log_clear();
    set_mode("crash");
    InterlockedExchange(&t_held, 0);
    InterlockedExchange(&t_hold_activation, hold);
    r = engine_start(0, 0);
    InterlockedExchange(&t_hold_activation, 0);
    if (hold) {
        CHECK(t_held, "held: the engine had ended before its activation line was acted on");
        CHECK(log_has("engine: filter activated, then exited at once"), "held: the late activation is logged");
    }
    if (r == ENGINE_START_OK) {
        h = engine_wait_handle();
        CHECK(h != NULL, "wait handle");
        if (h) { CHECK(WaitForSingleObject(h, 2000) == WAIT_OBJECT_0, "the crash is seen"); CloseHandle(h); }
        CHECK(!engine_alive(), "not alive");
        engine_stop();
        CHECK(log_has("engine had ended: exit code 0xC0000005 (crashed)"), "crash logged in hex");
    } else {
        CHECK(0, hold ? "start (held)" : "start");
        engine_stop();
    }
}

static void case_crash(void) {
    crash_check(0);
    crash_check(1);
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

/* Sub-apps run in this kill-on-close job: if the test dies, they and their
 * engines go with it. */
static HANDLE g_subjob;

/* The "app" dies: its engine must end by itself - by our job's kill-on-close,
 * or (outside: the app is in a job that does not nest) by stdin end-of-file.
 * survives: the stand-in ignores stdin, outside the job nothing can stop it
 * (the real engine cannot ignore it once its stdin watcher runs). */
static void case_app_killed(const char *mode, int outside, int survives, const char *what) {
    wchar_t cmd[MAX_PATH + 64];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    int before = marker_lines();
    DWORD pid = 0, t0;
    wchar_t wmode[16];
    MultiByteToWideChar(CP_ACP, 0, mode, -1, wmode, 16);
    _snwprintf(cmd, MAX_PATH + 63, L"\"%ls\" --sub %ls%ls", g_exe, wmode, outside ? L" outside" : L"");
    cmd[MAX_PATH + 63] = 0;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessW(g_exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        CHECK(0, "sub-app started");
        return;
    }
    if (!AssignProcessToJobObject(g_subjob, pi.hProcess)) {
        CHECK(0, "sub-app in the test's job");
        TerminateProcess(pi.hProcess, 1);
    }
    ResumeThread(pi.hThread);
    for (int i = 0; i < 200 && marker_lines() == before; i++) Sleep(20);
    pid = marker_lines() > before ? marker_last_pid() : 0;
    CHECK(pid != 0, "the sub-app's engine runs");
    if (strcmp(mode, "hang") && strcmp(mode, "slowstart")) Sleep(200);   /* past "Filter activated" */
    TerminateProcess(pi.hProcess, 9);
    WaitForSingleObject(pi.hProcess, 5000);
    t0 = GetTickCount();
    if (survives) {
        CHECK(pid && !pid_gone_within(pid, 1000), what);
        printf("%s: still running 1 s after the app died (expected for this stand-in), killed by the test\n", what);
        {
            HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
            if (h) { TerminateProcess(h, 1); CloseHandle(h); }
        }
    } else {
        CHECK(pid && pid_gone_within(pid, 1500), what);
        printf("%s: engine gone %lu ms after the app died\n", what, (unsigned long)(GetTickCount() - t0));
    }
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

static int sub_main(const char *mode, int outside) {
    app_setup();
    if (outside) hooks_outer_job(0, 1);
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
    if (argc >= 3 && !strcmp(argv[1], "--sub")) return sub_main(argv[2], argc >= 4 && !strcmp(argv[3], "outside"));
    if (argc >= 3 && !strcmp(argv[1], "--cycles")) cycles = atoi(argv[2]);
    setvbuf(stdout, NULL, _IONBF, 0);
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jl;
        g_subjob = CreateJobObjectW(NULL, NULL);
        ZeroMemory(&jl, sizeof(jl));
        jl.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!g_subjob || !SetInformationJobObject(g_subjob, JobObjectExtendedLimitInformation, &jl, sizeof(jl))) {
            printf("set-up failed (job)\n");
            return 2;
        }
    }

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
    /* handle values fit 32 bits (also on x64): a portable format */
    snprintf(pv, sizeof(pv), "%lu", (unsigned long)(ULONG_PTR)probe);
    SetEnvironmentVariableA("ENGPROC_PROBE", pv);

    case_basic(probe);
    case_born_in_job();
    case_block_ips();
    case_legacy();
    case_assign_fails();
    case_win7();
    case_unconfirmed_inside();
    case_paths();
    case_bad_image();
    case_engine_error();
    case_crash();
    case_noeof();
    case_cancel();
    case_app_killed("hang", 0, 0, "app killed during the start");
    case_app_killed("noeof", 0, 0, "app killed while the engine runs (engine ignores stdin)");
    case_app_killed("ok", 0, 0, "app killed while the engine runs");
    case_app_killed("slowstart", 1, 0, "outside the job: app killed during the start");
    case_app_killed("ok", 1, 0, "outside the job: app killed while the engine runs");
    case_app_killed("liar", 1, 1, "outside the job: a stand-in that confirms, then ignores stdin");
    case_cycles(cycles);

    CloseHandle(probe);
    DeleteFileW(g_marker);
    RemoveDirectoryW(dir);
    printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "OK", checks, fails);
    return fails ? 1 : 0;
}
