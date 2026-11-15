/* MSVC: /DUPD_TEST /Isrc/app /Isrc/engine /Itests tests/pfcopy_test.c src/app/updpkg.c advapi32.lib shell32.lib ole32.lib uuid.lib ws2_32.lib */
/*
 * TurkishDPI: the logon task's protected copy (src/app/system.c) - no
 * elevation, never the real %ProgramFiles%\TurkishDPI:
 *   - sys_autostart_plan: what happens to the task when this exe could not
 *     be copied (the "copy without its driver deleted the task" issue);
 *   - installed_set_ok: is the copy already there complete (exe, DLL, the
 *     driver this system loads, plain single-link files, pins), against real
 *     files in "pfcopy_test.dir" under the current directory;
 *     (pins for a copy not newer than this build, structure only for a
 *     newer one; a file held by another process is "cannot tell", -1);
 *   - remove_stale_new: only "<known name>.new" is removed.
 * The pins are stand-ins: a "pinned" file holds "PIN:<its name>". Files a
 * test makes are owned by the user, so the owner check is swapped for a
 * switch (installed_owner_ok, UPD_TEST only).
 */
#include "system.c"   /* the code under test, with UPD_TEST hooks */

/* ---------- stand-ins for what system.c links against ---------- */
int probe_tcp_connect_ms(unsigned long ip, unsigned short port, DWORD timeout_ms) {
    (void)ip; (void)port; (void)timeout_ms;
    return -2;
}
void sysdll_winhttp_tls(void *session) { (void)session; }
sd_WinHttpOpen_t sd_WinHttpOpen;
sd_WinHttpCloseHandle_t sd_WinHttpCloseHandle;
sd_WinHttpConnect_t sd_WinHttpConnect;
sd_WinHttpOpenRequest_t sd_WinHttpOpenRequest;
sd_WinHttpQueryHeaders_t sd_WinHttpQueryHeaders;
sd_WinHttpQueryOption_t sd_WinHttpQueryOption;
sd_WinHttpReadData_t sd_WinHttpReadData;
sd_WinHttpQueryDataAvailable_t sd_WinHttpQueryDataAvailable;
sd_WinHttpReceiveResponse_t sd_WinHttpReceiveResponse;
sd_WinHttpSendRequest_t sd_WinHttpSendRequest;
sd_WinHttpSetOption_t sd_WinHttpSetOption;
sd_WinHttpSetTimeouts_t sd_WinHttpSetTimeouts;
void upd_test_hook(int step, const wchar_t *real, const wchar_t *base) { (void)step; (void)real; (void)base; }
int sha256_mem(const void *data, size_t len, unsigned char out[32]) {
    (void)data; (void)len; memset(out, 0, 32);
    return 0;
}

static int g_pin_drivers = 1;   /* this "build" pins the drivers */
int windivert_file_pinned(const wchar_t *name) {
    return g_pin_drivers && (!_wcsicmp(name, L"WinDivert64.sys") || !_wcsicmp(name, L"WinDivert32.sys"));
}
/* "pinned contents": the file holds PIN:<name> */
int windivert_handle_ok(HANDLE f, const wchar_t *name) {
    char want[64], got[64];
    DWORD n = 0;
    LARGE_INTEGER zero;
    zero.QuadPart = 0;
    snprintf(want, sizeof(want), "PIN:%ls", name);
    SetFilePointerEx(f, zero, NULL, FILE_BEGIN);
    if (!ReadFile(f, got, sizeof(got) - 1, &n, NULL)) return 0;
    got[n] = 0;
    SetFilePointerEx(f, zero, NULL, FILE_BEGIN);
    return !strcmp(got, want);
}
static int g_owner_ok = 1;
static int test_owner_ok(HANDLE h) { (void)h; return g_owner_ok; }

/* ---------- helpers ---------- */
static int fails, checks;
static const char *g_case = "";
#define EXPECT(c, what) do { checks++; if (!(c)) { printf("FAIL: %s: %s\n", g_case, what); fails++; } } while (0)
static wchar_t g_d[MAX_PATH];

static void put(const wchar_t *name, const char *bytes) {
    wchar_t p[MAX_PATH];
    DWORD w;
    HANDLE h;
    path_join(p, MAX_PATH, g_d, name);
    h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { printf("cannot write %ls\n", p); exit(2); }
    WriteFile(h, bytes, (DWORD)strlen(bytes), &w, NULL);
    CloseHandle(h);
}
static void del(const wchar_t *name) {
    wchar_t p[MAX_PATH];
    path_join(p, MAX_PATH, g_d, name);
    DeleteFileW(p);
}
static int exists(const wchar_t *name) {
    wchar_t p[MAX_PATH];
    path_join(p, MAX_PATH, g_d, name);
    return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}
/* a PE with a real VERSIONINFO (Windows' own, version 6+/10.x) as "TurkishDPI.exe" */
static void put_versioned_exe(void) {
    wchar_t src[MAX_PATH], dst[MAX_PATH];
    UINT n = GetSystemDirectoryW(src, MAX_PATH);
    if (!n || n + 14 >= MAX_PATH) exit(2);
    wcscat(src, L"\\kernel32.dll");
    path_join(dst, MAX_PATH, g_d, INSTALL_EXE);
    if (!CopyFileW(src, dst, FALSE)) { printf("cannot copy kernel32.dll\n"); exit(2); }
}
static void complete_set(void) {
    put_versioned_exe();
    put(L"WinDivert.dll", "PIN:WinDivert.dll");
    put(L"WinDivert64.sys", "PIN:WinDivert64.sys");
    del(L"WinDivert32.sys");
    if (!_wcsicmp(install_needed_driver(), L"WinDivert32.sys")) put(L"WinDivert32.sys", "PIN:WinDivert32.sys");
}
static int check(unsigned long long *ver) {
    return installed_set_ok(g_d, ver);
}

static HANDLE g_holder;
static DWORD WINAPI release_after(LPVOID p) {
    Sleep((DWORD)(ULONG_PTR)p);
    CloseHandle(g_holder);
    return 0;
}

int main(void) {
    unsigned long long v = 0;
    const wchar_t *needed = install_needed_driver();
    DWORD n = GetCurrentDirectoryW(MAX_PATH, g_d);
    if (!n || n >= MAX_PATH - 40) return 2;
    wcscat(g_d, L"\\pfcopy_test.dir");
    CreateDirectoryW(g_d, NULL);
    installed_owner_ok = test_owner_ok;

    /* ---- the decision ---- */
    g_case = "plan";
    for (int task = AS_TASK_NONE; task <= AS_TASK_UNREADABLE; task++) {
        int del_or_none = task == AS_TASK_NONE ? AS_PLAN_NONE : AS_PLAN_DELETE;
        EXPECT(sys_autostart_plan(1, 0, 0, task) == AS_PLAN_REGISTER, "copy made: register for it");
        EXPECT(sys_autostart_plan(1, 1, 0x0002000200000000ull, task) == AS_PLAN_REGISTER, "copy made wins");
        EXPECT(sys_autostart_plan(1, -1, 0, task) == AS_PLAN_REGISTER, "copy made wins over cannot tell");
        EXPECT(sys_autostart_plan(0, 1, 0x0002000200000000ull, task) == AS_PLAN_REGISTER_EXISTING,
               "copy failed, complete 2.0.2 there: register for it");
        EXPECT(sys_autostart_plan(0, 1, 0x0002000000000000ull, task) == AS_PLAN_REGISTER_EXISTING, "2.0.0 is enough");
        EXPECT(sys_autostart_plan(0, 1, 0x0003000000000000ull, task) == AS_PLAN_REGISTER_EXISTING, "newer is fine");
        EXPECT(sys_autostart_plan(0, 1, 0x00010002ffffffffull, task) == del_or_none,
               "1.x (GoodbyeDPI-derived) is never kept");
        EXPECT(sys_autostart_plan(0, 1, 0, task) == del_or_none, "unknown version");
        EXPECT(sys_autostart_plan(0, 0, 0x0002000200000000ull, task) == del_or_none, "incomplete copy");
        /* cannot tell: kept only when the task provably runs the protected copy */
        EXPECT(sys_autostart_plan(0, -1, 0x0002000200000000ull, task) ==
               (task == AS_TASK_PROTECTED ? AS_PLAN_KEEP : del_or_none), "cannot tell");
        EXPECT(sys_autostart_plan(0, -1, 0, task) == (task == AS_TASK_PROTECTED ? AS_PLAN_KEEP : del_or_none),
               "cannot tell, version unknown");
    }

    /* ---- what the task runs ---- */
    g_case = "task command";
    {
        static const wchar_t *PF = L"C:\\Program Files\\TurkishDPI\\TurkishDPI.exe";
        static const struct { const char *xml; int kind; const char *what; } X[] = {
#define T(body) "<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n<Task version=\"1.2\"><Actions Context=\"Author\">" body "</Actions></Task>\r\n"
            { T("<Exec><Command>C:\\Program Files\\TurkishDPI\\TurkishDPI.exe</Command><Arguments>--tray</Arguments></Exec>"),
              AS_TASK_PROTECTED, "ours, as autostart_register writes it" },
            { T("<Exec>\r\n  <Command>c:\\program files\\turkishdpi\\TURKISHDPI.EXE</Command>\r\n</Exec>"),
              AS_TASK_PROTECTED, "case-insensitive, no arguments, white space" },
            { T("<Exec><Command>\"C:\\Program Files\\TurkishDPI\\TurkishDPI.exe\"</Command><Arguments>--tray</Arguments></Exec>"),
              AS_TASK_PROTECTED, "quoted command" },
            { T("<Exec><Command>C:\\Users\\u\\Downloads\\TurkishDPI\\TurkishDPI.exe</Command><Arguments>--tray</Arguments></Exec>"),
              AS_TASK_ELSEWHERE, "v1.1.0 style: the extraction folder" },
            { T("<Exec><Command>%ProgramFiles%\\TurkishDPI\\TurkishDPI.exe</Command></Exec>"),
              AS_TASK_ELSEWHERE, "environment variable: not provably ours" },
            { T("<Exec><Command>C:\\Program Files\\TurkishDPI\\TurkishDPI.exe</Command><Arguments>--tray --x</Arguments></Exec>"),
              AS_TASK_ELSEWHERE, "other arguments" },
            { T("<Exec><Command>C:\\Program Files\\TurkishDPI\\TurkishDPI.exe.bat</Command></Exec>"),
              AS_TASK_ELSEWHERE, "a longer path" },
            { T("<Exec><Command>C:\\Program Files\\TurkishDPI\\TurkishDPI.exe</Command></Exec>"
                "<Exec><Command>C:\\Users\\u\\evil.exe</Command></Exec>"),
              AS_TASK_ELSEWHERE, "a second action" },
            { T("<Exec><Command>C:\\Program Files\\TurkishDPI\\TurkishDPI.exe</Command></Exec><ComHandler><ClassId>{1}</ClassId></ComHandler>"),
              AS_TASK_ELSEWHERE, "a COM handler as well" },
            { T("<Exec><Command>C:\\Program Files\\TurkishDPI&#92;TurkishDPI.exe</Command></Exec>"),
              AS_TASK_UNREADABLE, "numeric entity: not read (never kept)" },
            { T("<Exec><Arguments>--tray</Arguments></Exec>"), AS_TASK_UNREADABLE, "no command" },
            { "ERROR: The system cannot find the file specified.\r\n", AS_TASK_UNREADABLE, "not XML" },
#undef T
        };
        for (size_t i = 0; i < sizeof(X) / sizeof(X[0]); i++) {
            int k = sys_task_command_kind(X[i].xml, strlen(X[i].xml), PF);
            if (k != X[i].kind) printf("  %s: got %d\n", X[i].what, k);
            EXPECT(k == X[i].kind, X[i].what);
        }
        /* an entity in OUR path */
        {
            const char *amp = "<Task><Actions><Exec><Command>C:\\A&amp;B\\TurkishDPI.exe</Command></Exec></Actions></Task>";
            EXPECT(sys_task_command_kind(amp, strlen(amp), L"C:\\A&B\\TurkishDPI.exe") == AS_TASK_PROTECTED, "&amp;");
        }
        /* UTF-16 with a byte-order mark, as some tools write it */
        {
            static const wchar_t wx[] = L"\xFEFF<Task><Actions><Exec><Command>C:\\Program Files\\TurkishDPI\\"
                                        L"TurkishDPI.exe</Command></Exec></Actions></Task>";
            EXPECT(sys_task_command_kind((const char *)wx, sizeof(wx) - sizeof(wchar_t), PF) == AS_TASK_PROTECTED,
                   "UTF-16");
        }
        EXPECT(sys_task_command_kind("", 0, PF) == AS_TASK_UNREADABLE, "empty");
        /* the real schtasks output (a system task, read-only query) */
        {
            static char out[65536];
            size_t n = 0;
            FILE *p = _popen("schtasks /Query /TN \"\\Microsoft\\Windows\\Defrag\\ScheduledDefrag\" /XML 2>NUL", "rb");
            if (p) {
                n = fread(out, 1, sizeof(out) - 1, p);
                _pclose(p);
            }
            if (n > 100) {
                EXPECT(sys_task_command_kind(out, n, PF) == AS_TASK_ELSEWHERE, "real output: a command is found");
                printf("real schtasks /XML output: %u bytes, parsed\n", (unsigned)n);
            } else {
                printf("note: no schtasks output here, real-output case skipped\n");
            }
        }
    }

    /* ---- the copy that is there: this version or older (the pins apply) ---- */
    installed_this_ver = 0xFFFF000000000000ull;   /* the kernel32.dll stand-in exe is older */
    g_case = "complete";
    complete_set();
    EXPECT(check(&v) == 1, "complete set accepted");
    EXPECT((v >> 48) >= 6, "exe version read through the handle");
    printf("exe version read: %u.%u.%u.%u (needed driver %ls)\n", (unsigned)(v >> 48), (unsigned)(v >> 32 & 0xFFFF),
           (unsigned)(v >> 16 & 0xFFFF), (unsigned)(v & 0xFFFF), needed);

    g_case = "needed driver missing";
    del(needed);
    EXPECT(check(&v) == 0, "refused");
    complete_set();

    g_case = "needed driver foreign";
    put(needed, "something else");
    EXPECT(check(&v) == 0, "refused");
    complete_set();

    g_case = "DLL missing";
    del(L"WinDivert.dll");
    EXPECT(check(&v) == 0, "refused");
    complete_set();

    g_case = "DLL foreign";
    put(L"WinDivert.dll", "PIN:other");
    EXPECT(check(&v) == 0, "refused");
    complete_set();

    g_case = "DLL is a directory";
    {
        wchar_t p[MAX_PATH];
        del(L"WinDivert.dll");
        path_join(p, MAX_PATH, g_d, L"WinDivert.dll");
        CreateDirectoryW(p, NULL);
        EXPECT(check(&v) == 0, "refused");
        RemoveDirectoryW(p);
    }
    complete_set();

    g_case = "other driver present";
    if (_wcsicmp(needed, L"WinDivert32.sys")) {
        put(L"WinDivert32.sys", "PIN:WinDivert32.sys");
        EXPECT(check(&v) == 1, "a pinned extra driver is fine");
        put(L"WinDivert32.sys", "foreign");
        EXPECT(check(&v) == 0, "a foreign extra driver is not");
    }
    complete_set();

    g_case = "build without pins";
    g_pin_drivers = 0;
    EXPECT(check(&v) == 0, "never complete (sys_install_copy installs no unpinned driver)");
    g_pin_drivers = 1;

    g_case = "exe missing";
    del(INSTALL_EXE);
    EXPECT(check(&v) == 0 && v == 0, "refused, no version");
    complete_set();

    g_case = "exe without version";
    put(INSTALL_EXE, "MZ not a real exe");
    EXPECT(check(&v) == 1 && v == 0, "files fine, version unknown");
    EXPECT(sys_autostart_plan(0, 1, v, 1) == AS_PLAN_DELETE, "so the task goes");
    complete_set();

    g_case = "exe with a second name";
    {
        wchar_t a[MAX_PATH], b[MAX_PATH];
        path_join(a, MAX_PATH, g_d, INSTALL_EXE);
        path_join(b, MAX_PATH, g_d, L"link.exe");
        DeleteFileW(b);
        if (CreateHardLinkW(b, a, NULL)) {
            EXPECT(check(&v) == 0, "refused");
            DeleteFileW(b);
        } else {
            printf("note: no hard link possible here (%lu), case skipped\n", GetLastError());
        }
    }

    g_case = "owner not Administrators/SYSTEM";
    g_owner_ok = 0;
    EXPECT(check(&v) == 0, "refused");
    g_owner_ok = 1;

    /* held by another process (an antivirus scan): "cannot tell", never "incomplete" */
    {
        static const wchar_t *held[] = { INSTALL_EXE, L"WinDivert.dll", L"WinDivert64.sys" };
        for (size_t i = 0; i < sizeof(held) / sizeof(held[0]); i++) {
            wchar_t p[MAX_PATH];
            DWORD t0, ms;
            HANDLE t;
            g_case = "file held open by another process (no read sharing)";
            path_join(p, MAX_PATH, g_d, held[i]);
            g_holder = CreateFileW(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
            t0 = GetTickCount();
            EXPECT(check(&v) == -1, "cannot tell");
            ms = GetTickCount() - t0;
            EXPECT(ms >= INSTALLED_BUSY_MS - 100 && ms < INSTALLED_BUSY_MS + 1000, "bounded at about 3 s");
            printf("%ls held: cannot tell after %lu ms\n", held[i], (unsigned long)ms);
            CloseHandle(g_holder);
            g_holder = CreateFileW(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
            t = CreateThread(NULL, 0, release_after, (LPVOID)(ULONG_PTR)300, 0, NULL);
            EXPECT(check(&v) == 1, "accepted once it is released");
            WaitForSingleObject(t, INFINITE);
            CloseHandle(t);
        }
        /* a definite fault wins over a held file */
        {
            wchar_t p[MAX_PATH];
            put(L"WinDivert.dll", "PIN:other");
            path_join(p, MAX_PATH, g_d, needed);
            g_holder = CreateFileW(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
            g_case = "foreign DLL, driver held";
            EXPECT(check(&v) == 0, "incomplete");
            CloseHandle(g_holder);
            complete_set();
        }
    }

    /* ---- a NEWER copy (updated in place): structure only ---- */
    installed_this_ver = 0x0002000100000000ull;   /* this "build": 2.1.0; the exe there is 10.x */
    g_case = "newer copy";
    complete_set();
    EXPECT(check(&v) == 1, "complete");
    put(L"WinDivert.dll", "a newer WinDivert");
    put(needed, "a newer driver");
    EXPECT(check(&v) == 1, "other pins than ours: still complete (structure)");
    put(L"WinDivert32.sys", "anything");
    EXPECT(check(&v) == 1, "a driver this system does not load is not looked at");
    del(L"WinDivert32.sys");
    g_pin_drivers = 0;
    EXPECT(check(&v) == 1, "this build's pins do not matter");
    g_pin_drivers = 1;
    del(needed);
    EXPECT(check(&v) == 0, "the driver this system loads must be there");
    complete_set();
    del(L"WinDivert.dll");
    EXPECT(check(&v) == 0, "the DLL must be there");
    complete_set();
    g_owner_ok = 0;
    EXPECT(check(&v) == 0, "owner still checked");
    g_owner_ok = 1;
    {
        wchar_t a[MAX_PATH], b[MAX_PATH];
        path_join(a, MAX_PATH, g_d, L"WinDivert.dll");
        path_join(b, MAX_PATH, g_d, L"link.dll");
        DeleteFileW(b);
        if (CreateHardLinkW(b, a, NULL)) {
            EXPECT(check(&v) == 0, "single link still checked");
            DeleteFileW(b);
        }
    }
    installed_this_ver = 0xFFFF000000000000ull;
    complete_set();

    /* ---- leftovers of a copy cut short ---- */
    g_case = "stale .new";
    put(L"TurkishDPI.exe.new", "x");
    put(L"WinDivert.dll.new", "x");
    put(L"WinDivert64.sys.new", "x");
    put(L"BENIOKU.txt.new", "x");
    put(L"notes.txt.new", "x");
    put(L"TurkishDPI.exe.new.new", "x");
    remove_stale_new(g_d);
    EXPECT(!exists(L"TurkishDPI.exe.new") && !exists(L"WinDivert.dll.new") && !exists(L"WinDivert64.sys.new") &&
           !exists(L"BENIOKU.txt.new"), "ours removed");
    EXPECT(exists(L"notes.txt.new") && exists(L"TurkishDPI.exe.new.new"), "nothing else");
    EXPECT(exists(INSTALL_EXE) && exists(L"WinDivert.dll"), "the copy itself untouched");

    /* clean up */
    {
        static const wchar_t *left[] = { L"TurkishDPI.exe", L"WinDivert.dll", L"WinDivert64.sys", L"WinDivert32.sys",
                                         L"notes.txt.new", L"TurkishDPI.exe.new.new" };
        for (size_t i = 0; i < sizeof(left) / sizeof(left[0]); i++) del(left[i]);
        RemoveDirectoryW(g_d);
    }
    printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "OK", checks, fails);
    return fails ? 1 : 0;
}
