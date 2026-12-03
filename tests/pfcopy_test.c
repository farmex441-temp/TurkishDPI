/* MSVC: /DUPD_TEST /Isrc/app /Isrc/engine /Itests tests/pfcopy_test.c src/app/updpkg.c src/app/updplan.c advapi32.lib shell32.lib ole32.lib uuid.lib ws2_32.lib */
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
#include <ctype.h>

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
    int wl;
    zero.QuadPart = 0;
    wl = snprintf(want, sizeof(want), "PIN:%ls", name);
    if (wl < 0 || (size_t)wl >= sizeof(want)) return 0;   /* a name that long is never pinned */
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

/* ---- an independent, crude check for the mutation loop ----
 * On the raw (single-byte) document, case-insensitively: no NUL, no "<!",
 * no "<?" but a leading "<?xml"; exactly one "<exec", "<command"; at most one
 * "<arguments"; no other action element; the text after "<command>" (exactly
 * that tag) up to "</command>", trimmed of white space and one pair of
 * quotes, is the exe; the arguments text, if any, after "<arguments>" is
 * empty or --tray. Whatever sys_task_command_kind calls PROTECTED must pass. */
static size_t ci_count(const char *lo, const char *s) {
    size_t n = 0;
    for (const char *p = lo; (p = strstr(p, s)) != NULL; p++) n++;
    return n;
}
/* "<name" not followed by another name character (so "<exec" is not
 * "<executiontimelimit") */
static size_t tag_count(const char *lo, const char *s) {
    size_t n = 0, l = strlen(s);
    for (const char *p = lo; (p = strstr(p, s)) != NULL; p++)
        if (!isalnum((unsigned char)p[l]) && !strchr("_:.-", p[l] ? p[l] : 'x')) n++;
    return n;
}
static int crude_trim_eq(const char *a, const char *b, const char *want, int unquote) {
    while (a < b && (*a == ' ' || *a == '\t' || *a == '\r' || *a == '\n')) a++;
    while (b > a && (b[-1] == ' ' || b[-1] == '\t' || b[-1] == '\r' || b[-1] == '\n')) b--;
    if (unquote && b - a >= 2 && *a == '"' && b[-1] == '"') { a++; b--; }
    return (size_t)(b - a) == strlen(want) && !memcmp(a, want, (size_t)(b - a)) && !memchr(a, '&', (size_t)(b - a));
}
static int crude_protected(const char *doc, size_t len, const wchar_t *exe) {
    static char lo[70000];
    char want[MAX_PATH * 2];
    const char *c, *e, *s;
    size_t i;
    size_t o = 0;
    if (len >= sizeof(lo)) return 0;
    for (i = 0; i < len; i++) {
        size_t j = i;
        if (!doc[i]) return 0;
        /* white space right before a '>' ("<Command >") is not significant */
        while (j < len && strchr(" \t\r\n", doc[j]) && doc[j]) j++;
        if (j > i && j < len && doc[j] == '>') { i = j - 1; continue; }
        lo[o++] = (char)tolower((unsigned char)doc[i]);
    }
    lo[o] = 0;
    {
        int wl = snprintf(want, sizeof(want), "%ls", exe);
        if (wl < 0 || (size_t)wl >= sizeof(want)) return 0;   /* never compare a cut path */
    }
    for (i = 0; want[i]; i++) want[i] = (char)tolower((unsigned char)want[i]);
    if (strstr(lo, "<!")) return 0;
    s = lo;
    while (*s == ' ' || *s == '\r' || *s == '\n' || *s == '\t') s++;
    if (strstr(lo, "<?") && (ci_count(lo, "<?") != 1 || strncmp(s, "<?xml", 5))) return 0;
    if (tag_count(lo, "<exec") != 1 || tag_count(lo, "<command") != 1 || tag_count(lo, "<arguments") > 1 ||
        strstr(lo, "<comhandler") || strstr(lo, "<sendemail") || strstr(lo, "<showmessage"))
        return 0;
    if (!(c = strstr(lo, "<command>")) || !(e = strstr(c, "</command>"))) return 0;
    if (!crude_trim_eq(c + 9, e, want, 1)) return 0;
    if ((c = strstr(lo, "<arguments"))) {
        if (strncmp(c, "<arguments>", 11) || !(e = strstr(c, "</arguments>"))) return 0;
        if (!crude_trim_eq(c + 11, e, "", 0) && !crude_trim_eq(c + 11, e, "--tray", 0)) return 0;
    }
    return 1;
}
/* random byte flips / inserts / deletes over a genuine document */
static void mutate_check(const char *doc, size_t len, const wchar_t *exe) {
    static const char POOL[] = "<>/!?\"= -_[]&;#xEeCcAaOoMmDdNnRrGgUuSsTt0\r\n\t";
    static char m[70000];
    unsigned long seed = 12345;
    int still = 0, bad = 0;
    if (len + 8 >= sizeof(m)) return;
    for (int it = 0; it < 30000; it++) {
        size_t n = len;
        int ops = 1 + it % 3;
        memcpy(m, doc, len);
        for (int o = 0; o < ops; o++) {
            size_t pos;
            char c;
            seed = seed * 1103515245ul + 12345ul;
            pos = (size_t)((seed >> 8) % (n ? n : 1));
            seed = seed * 1103515245ul + 12345ul;
            c = (seed >> 8) % 50 == 0 ? 0 : POOL[(seed >> 12) % (sizeof(POOL) - 1)];
            switch ((seed >> 20) % 3) {
            case 0: m[pos] = c; break;
            case 1: memmove(m + pos + 1, m + pos, n - pos); m[pos] = c; n++; break;
            default: if (n > 1) { memmove(m + pos, m + pos + 1, n - pos - 1); n--; } break;
            }
        }
        if (sys_task_command_kind(m, n, exe) == AS_TASK_PROTECTED) {
            still++;
            if (!crude_protected(m, n, exe)) {
                if (bad++ < 3) {
                    size_t d = 0;
                    while (d < n && d < len && m[d] == doc[d]) d++;
                    d = d > 60 ? d - 60 : 0;
                    printf("  mutation %d called PROTECTED wrongly, from byte %u: %.*s\n", it, (unsigned)d,
                           (int)(n - d < 160 ? n - d : 160), m + d);
                }
            }
        }
    }
    printf("mutations: 30000, still PROTECTED %d, of those failing the crude check %d\n", still, bad);
    EXPECT(bad == 0, "mutations: PROTECTED only for genuine documents");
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
              AS_TASK_ELSEWHERE, "numeric entity" },
            { T("<Exec><Arguments>--tray</Arguments></Exec>"), AS_TASK_UNREADABLE, "no command" },
            { "ERROR: The system cannot find the file specified.\r\n", AS_TASK_UNREADABLE, "not XML" },
            /* the third review's inputs: all must be "not protected" */
#define PFX "C:\\Program Files\\TurkishDPI\\TurkishDPI.exe"
#define EVIL "C:\\Users\\u\\evil.exe"
            { T("<Exec><Command>" PFX "</Command></Exec><Exec id=\"b\"><Command>" EVIL "</Command></Exec>"),
              AS_TASK_ELSEWHERE, "1: second Exec with an id attribute" },
            { T("<Exec id=\"a\"><Command>" PFX "</Command></Exec><Exec id=\"b\"><Command>" EVIL "</Command></Exec>"),
              AS_TASK_ELSEWHERE, "1: both Exec with id attributes" },
            { T("<Exec id=\"a\"><Command>" PFX "</Command></Exec>"), AS_TASK_ELSEWHERE, "Exec with an attribute" },
            { T("<Exec/><Exec><Command>" PFX "</Command></Exec>"), AS_TASK_ELSEWHERE, "an empty Exec as well" },
            { T("<!-- <Exec><Command>" PFX "</Command></Exec> --><Exec id=\"b\"><Command>" EVIL "</Command></Exec>"),
              AS_TASK_ELSEWHERE, "2: ours in a comment, the real Exec evil" },
            { T("<![CDATA[<Exec><Command>" PFX "</Command></Exec>]]><Exec id=\"x\"><Command>" EVIL "</Command></Exec>"),
              AS_TASK_ELSEWHERE, "2: ours in CDATA, the real Exec evil" },
            { T("<Exec><Command>" PFX "</Command></Exec><!-- -->"), AS_TASK_ELSEWHERE, "any comment" },
            { T("<Exec><Command a=\"1\">" EVIL "</Command><!--<Command>" PFX "</Command>--></Exec>"),
              AS_TASK_ELSEWHERE, "3: Command with an attribute + ours in a comment" },
            { T("<Exec><Command a=\"1\">" PFX "</Command></Exec>"), AS_TASK_ELSEWHERE, "Command with an attribute" },
            { T("<Exec><Command>" PFX "</Command><Arguments xml:space=\"preserve\">--ui-preview a --shot C:\\Windows\\x.bmp</Arguments></Exec>"),
              AS_TASK_ELSEWHERE, "4: Arguments with an attribute" },
            { T("<Exec><Command>" PFX "</Command><Arguments >--engine --exclude C:\\u\\l.txt</Arguments ></Exec>"),
              AS_TASK_ELSEWHERE, "4: <Arguments > with other arguments" },
            { T("<Exec><Command>" PFX "</Command><Arguments>--tray</Arguments><Arguments>--x</Arguments></Exec>"),
              AS_TASK_ELSEWHERE, "4: two Arguments elements" },
            { T("<Exec><Command>" PFX "</Command><Arguments >--tray</Arguments ></Exec>"),
              AS_TASK_PROTECTED, "<Arguments > (white space only) with --tray" },
            { T("<Exec><Command>" PFX "</Command><Command>" EVIL "</Command></Exec>"), AS_TASK_ELSEWHERE, "two Commands" },
            { T("<Exec><Command>" PFX "<x/></Command></Exec>"), AS_TASK_ELSEWHERE, "an element inside Command" },
            { T("<Exec><Command>" PFX "</Command><Foo>1</Foo></Exec>"), AS_TASK_ELSEWHERE, "unknown Exec child" },
            { T("<Exec><Command>" PFX "</Command><WorkingDirectory>C:\\Users\\u\\Downloads</WorkingDirectory></Exec>"),
              AS_TASK_PROTECTED, "WorkingDirectory (does not matter for our exe)" },
            { T("<Exec><Command>" PFX "</Command></Exec><Foo/>"), AS_TASK_ELSEWHERE, "another Actions child" },
            { T("<exec><command>" PFX "</command></exec>"), AS_TASK_ELSEWHERE, "lowercase tags" },
            { T("<Exec><Command>&quot;" PFX "&quot;</Command></Exec>"), AS_TASK_PROTECTED, "&quot;-quoted ours" },
            { T("<Exec><Command>C:\\Program Files\\TurkishDPI\\TurkishDP&#x49;.exe</Command></Exec>"),
              AS_TASK_ELSEWHERE, "hex numeric entity" },
            { T("<Exec><Command>C:\\PROGRA~1\\TURKIS~1\\TURKIS~1.EXE</Command></Exec>"), AS_TASK_ELSEWHERE, "8.3 path" },
            { T("<Exec><Command>\\\\?\\" PFX "</Command></Exec>"), AS_TASK_ELSEWHERE, "\\\\?\\ prefix" },
            { T("<Exec><Command>C:/Program Files/TurkishDPI/TurkishDPI.exe</Command></Exec>"), AS_TASK_ELSEWHERE, "forward slashes" },
            { T("<Exec><Command>C:\\Program Files\\x\\..\\TurkishDPI\\TurkishDPI.exe</Command></Exec>"), AS_TASK_ELSEWHERE, ".. segment" },
            { T("<Exec><Command>" PFX ".</Command></Exec>"), AS_TASK_ELSEWHERE, "trailing dot" },
            { T("<Exec><Command>\"" PFX " \"</Command></Exec>"), AS_TASK_ELSEWHERE, "quoted, inner trailing space" },
            { "<?xml version=\"1.0\"?><?evil x?><Task><Actions><Exec><Command>" PFX "</Command></Exec></Actions></Task>",
              AS_TASK_ELSEWHERE, "a second processing instruction" },
            { "<?xml version=\"1.0\"?><!DOCTYPE Task [<!ENTITY e \"x\">]><Task><Actions><Exec><Command>" PFX "</Command></Exec></Actions></Task>",
              AS_TASK_ELSEWHERE, "DOCTYPE / ENTITY" },
            { "<Task><Actions><Exec><Command>" PFX "</Command></Exec></Actions><Actions><Exec><Command>" EVIL "</Command></Exec></Actions></Task>",
              AS_TASK_ELSEWHERE, "two Actions elements" },
            { "<Task><X><Actions><Exec><Command>" PFX "</Command></Exec></Actions></X></Task>",
              AS_TASK_ELSEWHERE, "Actions not a child of Task" },
            { "<Task><Actions><Exec><Command>" PFX "</Command></Exec></Actions>", AS_TASK_ELSEWHERE, "unclosed Task" },
            { "<Task><Actions><Exec><Command>" PFX "</Command></Exec></Actions></Task></Task>",
              AS_TASK_ELSEWHERE, "an extra end tag" },
            { "<Task><Actions><Exec><Command>" PFX "</Command></Exec></Actions></Task><ComHandler/>",
              AS_TASK_ELSEWHERE, "a COM handler outside Actions" },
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
        /* 5: a NUL byte and then a second plain Exec (decoded with its length) */
        {
            static const char a[] = "<Task><Actions><Exec><Command>" PFX "</Command></Exec>";
            static const char b[] = "<Exec><Command>" EVIL "</Command></Exec></Actions></Task>";
            static char z[512];
            memcpy(z, a, sizeof(a) - 1);
            z[sizeof(a) - 1] = 0;
            memcpy(z + sizeof(a), b, sizeof(b) - 1);
            EXPECT(sys_task_command_kind(z, sizeof(a) + sizeof(b) - 1, PF) != AS_TASK_PROTECTED, "5: NUL then a 2nd Exec");
        }
        /* the XML autostart_register writes (its template, a sample account) */
        {
            static const char reg[] =
                "<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
                "<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
                "  <RegistrationInfo><Description>TurkishDPI</Description></RegistrationInfo>\r\n"
                "  <Triggers><LogonTrigger><Enabled>true</Enabled><UserId>PC\\user</UserId>"
                "<Delay>PT10S</Delay></LogonTrigger></Triggers>\r\n"
                "  <Principals><Principal id=\"Author\"><UserId>PC\\user</UserId>"
                "<LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel>"
                "</Principal></Principals>\r\n"
                "  <Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
                "<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
                "<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
                "<AllowHardTerminate>true</AllowHardTerminate><StartWhenAvailable>true</StartWhenAvailable>"
                "<RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>"
                "<IdleSettings><StopOnIdleEnd>false</StopOnIdleEnd><RestartOnIdle>false</RestartOnIdle></IdleSettings>"
                "<AllowStartOnDemand>true</AllowStartOnDemand><Enabled>true</Enabled><Hidden>false</Hidden>"
                "<RunOnlyIfIdle>false</RunOnlyIfIdle><WakeToRun>false</WakeToRun>"
                "<ExecutionTimeLimit>PT0S</ExecutionTimeLimit><Priority>7</Priority></Settings>\r\n"
                "  <Actions Context=\"Author\"><Exec><Command>" PFX "</Command><Arguments>--tray</Arguments>"
                "</Exec></Actions>\r\n"
                "</Task>\r\n";
            EXPECT(sys_task_command_kind(reg, sizeof(reg) - 1, PF) == AS_TASK_PROTECTED, "autostart_register's XML");
            mutate_check(reg, sizeof(reg) - 1, PF);
        }
        /* the real logon task of this machine, if there is one (read-only query) */
        {
            static char out[65536];
            wchar_t inst[MAX_PATH];
            size_t n = 0;
            FILE *p = _popen("schtasks /Query /TN \"TurkishDPI\" /XML 2>NUL", "rb");
            if (p) {
                n = fread(out, 1, sizeof(out) - 1, p);
                _pclose(p);
            }
            if (n > 100 && sys_install_dir(inst, MAX_PATH) && wcscat(inst, L"\\TurkishDPI.exe")) {
                int k = sys_task_command_kind(out, n, inst);
                /* a 32-bit test sees "Program Files (x86)"; the installed copy
                 * here may be the x64 one in the native Program Files */
                if (k != AS_TASK_PROTECTED) {
                    wchar_t pf64[MAX_PATH];
                    DWORD l = GetEnvironmentVariableW(L"ProgramW6432", pf64, MAX_PATH);
                    if (l && l < MAX_PATH - 32) {
                        _snwprintf(inst, MAX_PATH - 1, L"%ls\\TurkishDPI\\TurkishDPI.exe", pf64);
                        inst[MAX_PATH - 1] = 0;
                        k = sys_task_command_kind(out, n, inst);
                    }
                }
                printf("this machine's TurkishDPI logon task: %s\n", k == AS_TASK_PROTECTED ? "PROTECTED" :
                       k == AS_TASK_ELSEWHERE ? "elsewhere" : "unreadable");
                EXPECT(k == AS_TASK_PROTECTED, "the real logon task");
                mutate_check(out, n, inst);
            } else {
                printf("note: no TurkishDPI logon task readable here, case skipped\n");
            }
        }
#undef PFX
#undef EVIL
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
