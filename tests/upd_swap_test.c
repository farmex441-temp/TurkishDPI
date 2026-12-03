/* MSVC: /DUPD_TEST /Isrc/app /Isrc/engine /Itests tests/upd_swap_test.c src/app/updpkg.c src/app/updplan.c advapi32.lib shell32.lib ole32.lib uuid.lib ws2_32.lib */
/*
 * TurkishDPI: the install half of an update (upd_install_files, commit and
 * rollback in src/app/system.c) against real files - no elevation, no
 * network, no running TurkishDPI. A dummy "TurkishDPI.exe" in a fresh folder
 * under the current directory plays the running exe: it is locked the way
 * app.c's lock_self_exe does (read, sharing only reads). Next to it stand
 * "WinDivert.dll" and "WinDivert64.sys" (the driver a 64-bit Windows loads;
 * this test assumes one). A hook inside the install plays the other
 * (same-user) process at the risky moments: it squats a name, holds or
 * changes a new file, holds an old one. Every case checks what is left under
 * each name byte for byte, the ".old" files, the temp files and whether the
 * lock handed back really locks:
 *   - success with the WinDivert files kept / replaced / added; commit (the
 *     texts are replaced only then) and rollback (every file byte for byte
 *     as before, the old exe locked again);
 *   - a failure injected at every step of the WinDivert and exe swaps: all
 *     or nothing, never a new exe with old WinDivert files or the reverse;
 *   - a WinDivert file in use: nothing changed and "busy" (kept staged);
 *   - a package without WinDivert.dll or the driver: refused;
 *   - a file mapped as an image (as a loaded driver or a running exe is):
 *     it cannot be written or deleted but can be renamed, so the swap moves
 *     it aside; the cleanup leaves it while mapped and removes it after;
 *   - the cleanup patterns, path_join/wfmt at the exact-fit boundary.
 *
 *   gcc -DUPD_TEST -Isrc/app -Isrc/engine -Itests tests/upd_swap_test.c src/app/updpkg.c src/app/updplan.c \
 *       -ladvapi32 -lshell32 -lole32 -luuid -lws2_32 -o upd_swap_test
 *   (CI: the upd_swap_test line in .github/scripts/build-tests.sh)
 * Runs from any working directory: it works in "upd_swap_test" under the
 * current directory and removes it; it never touches an installed copy.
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
int windivert_file_pinned(const wchar_t *name) { (void)name; return 0; }
int windivert_handle_ok(HANDLE f, const wchar_t *name) { (void)f; (void)name; return 0; }
int sha256_mem(const void *data, size_t len, unsigned char out[32]) {
    (void)data; (void)len; memset(out, 0, 32);
    return 0;
}

/* ---------- helpers ---------- */
static int fails;
static const char *g_case = "";
#define EXPECT(c, what) do { if (!(c)) { printf("FAIL: %s: %s\n", g_case, what); fails++; } } while (0)

static wchar_t g_root[MAX_PATH], g_dir[MAX_PATH], g_exe[MAX_PATH];
static const wchar_t *EXE = L"TurkishDPI.exe", *DLL = L"WinDivert.dll", *SYS = L"WinDivert64.sys";
static const char *OLD_EXE = "MZ old exe 2.0.1", *NEW_EXE = "MZ new exe 2.0.2 (longer)";
static const char *OLD_DLL = "old WinDivert.dll", *OLD_SYS = "old WinDivert64.sys";
static const char *NEW_DLL = "new WinDivert.dll 2.2.3", *NEW_SYS = "new WinDivert64.sys 2.2.3";

static void put_bytes(const wchar_t *name, const void *bytes, size_t n) {
    wchar_t p[MAX_PATH];
    DWORD w;
    HANDLE h;
    path_join(p, MAX_PATH, g_dir, name);
    h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { printf("cannot write %ls\n", p); exit(2); }
    WriteFile(h, bytes, (DWORD)n, &w, NULL);
    CloseHandle(h);
}
static void put_file(const wchar_t *name, const char *bytes) { put_bytes(name, bytes, strlen(bytes)); }

/* 1 same bytes, 0 different, -1 missing */
static int file_is(const wchar_t *name, const char *bytes) {
    wchar_t p[MAX_PATH];
    char buf[256];
    DWORD got = 0;
    HANDLE h;
    path_join(p, MAX_PATH, g_dir, name);
    h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    ReadFile(h, buf, sizeof(buf), &got, NULL);
    CloseHandle(h);
    return got == strlen(bytes) && !memcmp(buf, bytes, got);
}

/* Entries "<stem>.<digits>.old" for this stem; *matching of them hold bytes. */
static int count_old_of(const wchar_t *stem, const char *bytes, int *matching, int *dirs) {
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    int n = 0;
    size_t sl = wcslen(stem);
    if (matching) *matching = 0;
    if (dirs) *dirs = 0;
    path_join(pat, MAX_PATH, g_dir, L"*");
    f = FindFirstFileW(pat, &fd);
    if (f == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!upd_leftover(fd.cFileName, EXE) || wcsstr(fd.cFileName, L".upd-new")) continue;
        if (_wcsnicmp(fd.cFileName, stem, sl) || fd.cFileName[sl] != L'.') continue;
        n++;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (dirs) (*dirs)++; continue; }
        if (bytes && matching && file_is(fd.cFileName, bytes) == 1) (*matching)++;
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    return n;
}
static int count_old(const char *bytes, int *matching, int *dirs) { return count_old_of(EXE, bytes, matching, dirs); }

static int count_upd_new(void) {
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    int n = 0;
    path_join(pat, MAX_PATH, g_dir, L"*.upd-new");
    f = FindFirstFileW(pat, &fd);
    if (f == INVALID_HANDLE_VALUE) return 0;
    do n++; while (FindNextFileW(f, &fd));
    FindClose(f);
    return n;
}

/* all entries of the folder */
static int count_all(void) {
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    int n = 0;
    path_join(pat, MAX_PATH, g_dir, L"*");
    f = FindFirstFileW(pat, &fd);
    if (f == INVALID_HANDLE_VALUE) return 0;
    do if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) n++; while (FindNextFileW(f, &fd));
    FindClose(f);
    return n;
}

static void rm_tree(const wchar_t *dir) {
    wchar_t pat[MAX_PATH], p[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    path_join(pat, MAX_PATH, dir, L"*");
    f = FindFirstFileW(pat, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            path_join(p, MAX_PATH, dir, fd.cFileName);
            SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                rm_tree(p);
            else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveDirectoryW(p);
            else
                DeleteFileW(p);
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    RemoveDirectoryW(dir);
}

/* A fresh folder holding the "running" exe, a licence and (wd) the two
 * WinDivert files, and its lock like app.c's lock_self_exe (with_delete:
 * also DELETE access). */
static HANDLE setup(const char *name, int wd, int with_delete) {
    wchar_t wname[96];
    HANDLE h;
    g_case = name;
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 96);
    path_join(g_dir, MAX_PATH, g_root, wname);
    rm_tree(g_dir);
    CreateDirectoryW(g_dir, NULL);
    put_file(EXE, OLD_EXE);
    put_file(L"LICENSE", "old licence");
    if (wd) { put_file(DLL, OLD_DLL); put_file(SYS, OLD_SYS); }
    path_join(g_exe, MAX_PATH, g_dir, EXE);
    h = CreateFileW(g_exe, GENERIC_READ | (with_delete ? DELETE : 0), FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { printf("cannot lock %ls\n", g_exe); exit(2); }
    return h;
}

/* the folder holds exactly the files setup made (wd: with WinDivert) */
static int is_original(int wd) {
    return file_is(EXE, OLD_EXE) == 1 && file_is(L"LICENSE", "old licence") == 1 &&
           (wd ? file_is(DLL, OLD_DLL) == 1 && file_is(SYS, OLD_SYS) == 1
               : file_is(DLL, "x") == -1 && file_is(SYS, "x") == -1) &&
           count_upd_new() == 0;
}

/* 1 if h is a valid handle to the file at path that keeps others from
 * writing, renaming or deleting it. */
static int locks(HANDLE h, const wchar_t *path) {
    HANDLE w, d;
    int ok;
    if (h == INVALID_HANDLE_VALUE || h == NULL) return 0;
    w = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    d = CreateFileW(path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok = w == INVALID_HANDLE_VALUE && d == INVALID_HANDLE_VALUE;
    if (w != INVALID_HANDLE_VALUE) CloseHandle(w);
    if (d != INVALID_HANDLE_VALUE) CloseHandle(d);
    {   /* and it is that file */
        BY_HANDLE_FILE_INFORMATION a, b;
        HANDLE r = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, 0, NULL);
        ok = ok && r != INVALID_HANDLE_VALUE && GetFileInformationByHandle(r, &a) &&
             GetFileInformationByHandle(h, &b) && same_file(&a, &b);
        if (r != INVALID_HANDLE_VALUE) CloseHandle(r);
    }
    return ok;
}

/* The package: exe, WinDivert.dll (dll), WinDivert64.sys (sys), a new
 * licence; NULL = not in the package. Copies (the install takes them). */
static const char *g_pkg[UPD_NITEMS];
static size_t g_pkg_len[UPD_NITEMS];
static void package(const char *dll, const char *sys) {
    for (int i = 0; i < UPD_NITEMS; i++) g_pkg[i] = NULL;
    memset(g_pkg_len, 0, sizeof(g_pkg_len));
    g_pkg[0] = NEW_EXE;
    g_pkg[UPDPLAN_IDX_DLL] = dll;
    g_pkg[UPDPLAN_IDX_SYS64] = sys;
    g_pkg[4] = "new licence";
    for (int i = 0; i < UPD_NITEMS; i++) if (g_pkg[i]) g_pkg_len[i] = strlen(g_pkg[i]);
}
static const unsigned char *g_raw_sys;   /* a binary driver stand-in (the mapped-image case) */
static size_t g_raw_sys_len;

/* ---------- the other process ---------- */
static void (*g_hook)(int step, const wchar_t *real, const wchar_t *base);
static HANDLE volatile g_held = INVALID_HANDLE_VALUE;
static int g_folder_renamed = -1;

void upd_test_hook(int step, const wchar_t *real, const wchar_t *base) {
    if (g_hook) g_hook(step, real, base);
}

static void release_held(void) {   /* also called from release_later's thread */
    HANDLE h = (HANDLE)InterlockedExchangePointer((PVOID volatile *)&g_held, INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

static HANDLE open_in_dir(const wchar_t *name, DWORD access, DWORD share) {
    wchar_t p[MAX_PATH];
    path_join(p, MAX_PATH, g_dir, name);
    return CreateFileW(p, access, share, NULL, OPEN_EXISTING, 0, NULL);
}

static void hook_squat_file(int step, const wchar_t *real, const wchar_t *base) {
    (void)real; (void)base;
    if (step == UPD_STEP_MOVED_ASIDE) put_file(EXE, "squatter");
}
static void hook_squat_dir(int step, const wchar_t *real, const wchar_t *base) {
    (void)real; (void)base;
    if (step == UPD_STEP_MOVED_ASIDE) CreateDirectoryW(g_exe, NULL);
}
static void hook_hold_new_sharing_delete(int step, const wchar_t *real, const wchar_t *base) {
    (void)real; (void)base;
    if (step == UPD_STEP_NEW_IN_PLACE)
        g_held = open_in_dir(EXE, GENERIC_READ | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
}
static void hook_hold_new_no_delete(int step, const wchar_t *real, const wchar_t *base) {
    (void)real; (void)base;
    if (step == UPD_STEP_NEW_IN_PLACE)
        g_held = open_in_dir(EXE, GENERIC_READ | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE);
}
/* The attacker the product defends against is unprivileged code of the same
 * user. The test may run elevated (CI's windows runner): its own token then
 * has Administrators enabled and the files' "Administrators: full control"
 * ACE would let it write. So the write attempt runs impersonating a
 * restricted copy of our token: Administrators deny-only, every privilege
 * but SeChangeNotify removed - the same user, unprivileged, whether the test
 * runs elevated or not (unelevated, Administrators is deny-only already). */
static HANDLE g_unpriv_tok;   /* impersonation token, made once */
static BYTE g_admins_sid[SECURITY_MAX_SID_SIZE];

static int unpriv_token(void) {
    HANDLE tok = NULL, rtok = NULL;
    DWORD n = sizeof(g_admins_sid);
    SID_AND_ATTRIBUTES deny;
    int ok;
    if (g_unpriv_tok) return 1;
    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, g_admins_sid, &n)) return 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &tok)) return 0;
    deny.Sid = (PSID)g_admins_sid;
    deny.Attributes = 0;
    ok = CreateRestrictedToken(tok, DISABLE_MAX_PRIVILEGE, 1, &deny, 0, NULL, 0, NULL, &rtok) &&
         DuplicateTokenEx(rtok, TOKEN_IMPERSONATE | TOKEN_QUERY, NULL, SecurityImpersonation, TokenImpersonation,
                          &g_unpriv_tok);
    if (!ok) g_unpriv_tok = NULL;
    if (rtok) CloseHandle(rtok);
    CloseHandle(tok);
    return ok;
}

/* open_in_dir as the unprivileged same user; *err: GetLastError of the open
 * (0 if it opened). Fails the test loudly if the impersonation cannot be set
 * up or is not in effect - never falls back to our own (maybe elevated) token. */
static HANDLE open_in_dir_unprivileged(const wchar_t *name, DWORD access, DWORD share, DWORD *err) {
    HANDLE h = INVALID_HANDLE_VALUE;
    BOOL admin = TRUE;
    *err = ERROR_INVALID_FUNCTION;
    if (!unpriv_token()) {
        printf("FAIL: %s: cannot make the unprivileged token (error %lu)\n", g_case, GetLastError());
        fails++;
        return h;
    }
    if (!SetThreadToken(NULL, g_unpriv_tok)) {
        printf("FAIL: %s: cannot impersonate the unprivileged token (error %lu)\n", g_case, GetLastError());
        fails++;
        return h;
    }
    if (!CheckTokenMembership(NULL, (PSID)g_admins_sid, &admin) || admin) {
        printf("FAIL: %s: impersonation not in effect (Administrators still enabled)\n", g_case);
        fails++;
    } else {
        h = open_in_dir(name, access, share);
        *err = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    }
    if (!RevertToSelf()) {
        printf("FAIL: %s: RevertToSelf failed (error %lu)\n", g_case, GetLastError());
        exit(2);
    }
    return h;
}

static int g_write_opened = -1;   /* the other process got write access (1) or not (0) */
static DWORD g_write_err;         /* why not (GetLastError of its open) */
static void try_write_unprivileged(const wchar_t *name) {
    DWORD w;
    HANDLE h = open_in_dir_unprivileged(name, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                        &g_write_err);
    g_write_opened = h != INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE) { WriteFile(h, "X", 1, &w, NULL); CloseHandle(h); }
}
static void hook_modify_new(int step, const wchar_t *real, const wchar_t *base) {
    (void)real; (void)base;
    if (step == UPD_STEP_NEW_IN_PLACE) try_write_unprivileged(EXE);
}
static void hook_swap_new(int step, const wchar_t *real, const wchar_t *base) {
    (void)real; (void)base;
    if (step == UPD_STEP_NEW_IN_PLACE) {
        wchar_t other[MAX_PATH];
        path_join(other, MAX_PATH, g_dir, L"other.bin");
        MoveFileExW(g_exe, other, 0);
        put_file(EXE, NEW_EXE);   /* same bytes, another file */
    }
}
static void hook_hold_old(int step, const wchar_t *real, const wchar_t *base) {
    (void)real; (void)base;
    if (step == UPD_STEP_UNLOCKED)
        g_held = open_in_dir(EXE, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
}
static DWORD WINAPI release_later(LPVOID unused) {
    (void)unused;
    Sleep(300);
    release_held();
    return 0;
}
static void hook_hold_old_briefly(int step, const wchar_t *real, const wchar_t *base) {
    hook_hold_old(step, real, base);
    if (step == UPD_STEP_UNLOCKED) CloseHandle(CreateThread(NULL, 0, release_later, NULL, 0, NULL));
}
static void hook_rename_folder(int step, const wchar_t *real, const wchar_t *base) {
    (void)base;
    if (step == UPD_STEP_MOVED_ASIDE) {
        wchar_t to[MAX_PATH];
        wfmt(to, MAX_PATH, L"%ls-moved", real);
        g_folder_renamed = MoveFileExW(real, to, 0) != 0;
        if (g_folder_renamed) MoveFileExW(to, real, 0);
    }
}

/* WinDivert steps: g_wd_target names the file the hook acts on */
static const wchar_t *g_wd_target;
static void hook_wd_hold_old(int step, const wchar_t *real, const wchar_t *name) {
    (void)real;
    /* before the old file is opened for the move: an engine still holds it
     * (sharing reads and writes, not delete) */
    if (step == UPD_STEP_WD_WRITTEN && !_wcsicmp(name, g_wd_target))
        g_held = open_in_dir(g_wd_target, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE);
}
static void hook_wd_squat(int step, const wchar_t *real, const wchar_t *name) {
    (void)real;
    if (step == UPD_STEP_WD_ASIDE && !_wcsicmp(name, g_wd_target)) put_file(g_wd_target, "squatter");
}
static void hook_wd_modify(int step, const wchar_t *real, const wchar_t *name) {
    (void)real;
    if (step == UPD_STEP_WD_IN_PLACE && !_wcsicmp(name, g_wd_target)) try_write_unprivileged(g_wd_target);
}
static void hook_wd_hold_new_no_delete(int step, const wchar_t *real, const wchar_t *name) {
    (void)real;
    if (step == UPD_STEP_WD_IN_PLACE && !_wcsicmp(name, g_wd_target))
        g_held = open_in_dir(g_wd_target, GENERIC_READ | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE);
}

static int run(HANDLE *self, upd_txn_t **txn, int *busy, const char **why) {
    unsigned char *data[UPD_NITEMS];
    size_t len[UPD_NITEMS];
    int rc;
    for (int i = 0; i < UPD_NITEMS; i++) {
        const unsigned char *src = (const unsigned char *)g_pkg[i];
        size_t n = g_pkg_len[i];
        if (i == UPDPLAN_IDX_SYS64 && g_raw_sys) { src = g_raw_sys; n = g_raw_sys_len; }
        data[i] = NULL;
        len[i] = 0;
        if (!src) continue;
        data[i] = (unsigned char *)malloc(n);
        memcpy(data[i], src, n);
        len[i] = n;
    }
    rc = upd_install_files(self, g_exe, data, len, txn, busy, why);
    for (int i = 0; i < UPD_NITEMS; i++) EXPECT(data[i] == NULL, "the install took the buffers over");
    g_hook = NULL;
    return rc;
}

static void finish(HANDLE self, HANDLE lock) {
    release_held();
    if (self != INVALID_HANDLE_VALUE) CloseHandle(self);
    if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
    rm_tree(g_dir);
}

/* A failure case: rc 0 (not busy unless want_busy), the folder exactly as
 * before, the running exe locked again; the cleanup then leaves nothing but
 * the original files. */
static void expect_undone(int rc, HANDLE self, upd_txn_t *txn, int busy, int want_busy, const char *why) {
    EXPECT(rc == 0, why);
    EXPECT(txn == NULL, "no transaction");
    EXPECT(busy == want_busy, want_busy ? "busy reported" : "not busy");
    release_held();
    EXPECT(is_original(1), "every file as before");
    EXPECT(locks(self, g_exe), "running exe locked again");
    CloseHandle(self);
    {   /* hook_swap_new's moved file is the other process's, not ours */
        wchar_t p[MAX_PATH];
        path_join(p, MAX_PATH, g_dir, L"other.bin");
        DeleteFileW(p);
    }
    sys_update_cleanup(g_exe);
    EXPECT(count_all() == 4 && is_original(1), "cleanup leaves exactly the original files");
}

int main(void) {
    HANDLE self, lock;
    upd_txn_t *txn;
    const char *why;
    int rc, match, dirs, busy;
    DWORD n = GetCurrentDirectoryW(MAX_PATH, g_root);
    if (!n || n >= MAX_PATH - 40) return 2;
    if (needed_driver_index() != UPDPLAN_IDX_SYS64) {
        printf("this test needs 64-bit Windows (WinDivert64.sys)\n");
        return 2;
    }
    wcscat(g_root, L"\\upd_swap_test");
    rm_tree(g_root);
    CreateDirectoryW(g_root, NULL);

    /* ---- pure helpers ---- */
    {
        wchar_t b[10];
        g_case = "path_join";
        EXPECT(path_join(b, 10, L"abc", L"defgh") && !wcscmp(b, L"abc\\defgh"), "9 characters fit in 10");
        EXPECT(!path_join(b, 10, L"abc", L"defghi") && b[0] == 0, "exactly 10 characters do not fit");
        EXPECT(!path_join(b, 10, L"abc", L"defghijklmnop") && b[0] == 0, "longer does not fit");
        EXPECT(wfmt(b, 10, L"%ls.%lu", L"a", 1234567ul) && !wcscmp(b, L"a.1234567"), "wfmt fits");
        EXPECT(!wfmt(b, 9, L"%ls.%lu", L"a", 1234567ul), "wfmt exact count refused");
        EXPECT(!wfmt(b, 0, L"x"), "zero capacity");
    }
    {
        static const wchar_t *yes[] = {
            L"TurkishDPI.exe.123.old", L"turkishdpi.EXE.0.OLD", L"TurkishDPI.exe.4294967295.old",
            L"TurkishDPI.exe.upd-new", L"LICENSE.upd-new", L"WinDivert64.sys.upd-new", L"benioku.TXT.upd-new",
            L"WinDivert.dll.12.old", L"WinDivert64.sys.4294967295.old", L"windivert32.SYS.7.old",
        };
        static const wchar_t *no[] = {
            L"TurkishDPI.exe.old", L"TurkishDPI.exe..old", L"TurkishDPI.exe.12a.old", L"TurkishDPI.exe.12345678901.old",
            L"TurkishDPI.exe.backup.old", L"notes.old", L"TurkishDPI.exe.123.old.txt", L"Other.exe.123.old",
            L"photo.jpg.upd-new", L".upd-new", L"TurkishDPI.exe.123.upd-new", L"LICENSEX.upd-new", L"xTurkishDPI.exe.1.old",
            L"LICENSE.12.old", L"BENIOKU.txt.3.old", L"WinDivert.dll.old", L"WinDivert.dll.x1.old", L"xWinDivert.dll.1.old",
            L"WinDivert64.sys.12345678901.old", L".1.old", L"1.old", L"WinDivert.dll.1.old.1",
        };
        g_case = "cleanup patterns";
        for (size_t i = 0; i < sizeof(yes) / sizeof(yes[0]); i++) {
            if (!upd_leftover(yes[i], EXE)) printf("  wrongly not ours: %ls\n", yes[i]);
            EXPECT(upd_leftover(yes[i], EXE), "ours");
        }
        for (size_t i = 0; i < sizeof(no) / sizeof(no[0]); i++) {
            if (upd_leftover(no[i], EXE)) printf("  wrongly ours: %ls\n", no[i]);
            EXPECT(!upd_leftover(no[i], EXE), "not ours");
        }
    }

    /* ---- success, WinDivert unchanged; commit replaces the texts ---- */
    for (int del = 0; del < 2; del++) {
        self = setup(del ? "success, lock with DELETE" : "success", 1, del);
        package(OLD_DLL, OLD_SYS);
        rc = run(&self, &txn, &busy, &why);
        EXPECT(rc == 1 && txn, why);
        lock = (HANDLE)sys_update_txn_lock(txn);
        EXPECT(file_is(EXE, NEW_EXE) == 1, "new exe under the name");
        EXPECT(count_old(OLD_EXE, &match, NULL) == 1 && match == 1, "old exe kept as <name>.<n>.old");
        EXPECT(file_is(DLL, OLD_DLL) == 1 && file_is(SYS, OLD_SYS) == 1 && count_old_of(DLL, NULL, NULL, NULL) == 0 &&
               count_old_of(SYS, NULL, NULL, NULL) == 0, "same WinDivert files: not touched");
        EXPECT(count_upd_new() == 0, "no temp files");
        EXPECT(file_is(L"LICENSE", "old licence") == 1, "texts not before the commit");
        EXPECT(self == INVALID_HANDLE_VALUE, "old lock given up");
        EXPECT(locks(lock, g_exe), "new exe locked");
        {   /* the old exe stays held until commit/rollback: no cleanup may take it */
            sys_update_cleanup(g_exe);
            EXPECT(count_old(OLD_EXE, &match, NULL) == 1 && match == 1, "old exe survives a cleanup while held");
        }
        sys_update_commit(txn);
        EXPECT(file_is(L"LICENSE", "new licence") == 1, "texts replaced at commit");
        if (!del) {   /* cleanup removes exactly our leftovers */
            put_file(L"notes.old", "x");
            put_file(L"TurkishDPI.exe.backup.old", "x");
            put_file(L"photo.jpg.upd-new", "x");
            put_file(L"LICENSE.upd-new", "x");
            put_file(L"TurkishDPI.exe.upd-new", "x");
            put_file(L"LICENSE.5.old", "x");
            sys_update_cleanup(g_exe);
            EXPECT(count_old(NULL, NULL, NULL) == 0, "cleanup removed <name>.<n>.old");
            EXPECT(file_is(L"LICENSE.upd-new", "x") == -1 && file_is(L"TurkishDPI.exe.upd-new", "x") == -1,
                   "cleanup removed our .upd-new files");
            EXPECT(file_is(L"notes.old", "x") == 1 && file_is(L"TurkishDPI.exe.backup.old", "x") == 1 &&
                   file_is(L"photo.jpg.upd-new", "x") == 1 && file_is(L"LICENSE.5.old", "x") == 1,
                   "cleanup left the user's files alone");
            EXPECT(file_is(EXE, NEW_EXE) == 1, "cleanup kept the exe");
        }
        finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
    }

    /* ---- WinDivert replaced; commit and rollback ---- */
    for (int rb = 0; rb < 2; rb++) {
        self = setup(rb ? "WinDivert replaced, rolled back" : "WinDivert replaced, committed", 1, 0);
        package(NEW_DLL, NEW_SYS);
        rc = run(&self, &txn, &busy, &why);
        EXPECT(rc == 1 && txn, why);
        EXPECT(file_is(EXE, NEW_EXE) == 1 && file_is(DLL, NEW_DLL) == 1 && file_is(SYS, NEW_SYS) == 1, "new set in place");
        EXPECT(count_old_of(DLL, OLD_DLL, &match, NULL) == 1 && match == 1, "old DLL aside");
        EXPECT(count_old_of(SYS, OLD_SYS, &match, NULL) == 1 && match == 1, "old driver aside");
        EXPECT(locks((HANDLE)sys_update_txn_lock(txn), g_exe), "new exe locked");
        {   /* the new WinDivert files cannot be written or deleted meanwhile */
            HANDLE w = open_in_dir(SYS, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
            EXPECT(w == INVALID_HANDLE_VALUE, "new driver held against writes");
            if (w != INVALID_HANDLE_VALUE) CloseHandle(w);
            /* ... but read with sharing reads (as the engine's pin check does) */
            w = open_in_dir(SYS, GENERIC_READ, FILE_SHARE_READ);
            EXPECT(w != INVALID_HANDLE_VALUE, "new driver readable by the new engine");
            if (w != INVALID_HANDLE_VALUE) CloseHandle(w);
        }
        if (!rb) {
            sys_update_commit(txn);
            sys_update_cleanup(g_exe);
            EXPECT(count_all() == 4 && file_is(DLL, NEW_DLL) == 1 && file_is(SYS, NEW_SYS) == 1 &&
                   file_is(L"LICENSE", "new licence") == 1, "after commit + cleanup: the new set only");
            finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
        } else {
            HANDLE back = INVALID_HANDLE_VALUE;
            rc = sys_update_rollback(txn, (void **)&back, &why);
            EXPECT(rc == 1, why);
            EXPECT(is_original(1), "rollback: every file byte for byte as before");
            EXPECT(locks(back, g_exe), "rollback: the old exe locked again");
            EXPECT(count_old(NEW_EXE, &match, NULL) == 1 && match == 1, "new exe aside");
            CloseHandle(back);
            sys_update_cleanup(g_exe);
            EXPECT(count_all() == 4 && is_original(1), "rollback + cleanup: exactly the original files");
            finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
        }
    }

    /* ---- WinDivert added (none in the folder), rolled back ---- */
    self = setup("WinDivert added, rolled back", 0, 0);
    package(NEW_DLL, NEW_SYS);
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == 1 && file_is(DLL, NEW_DLL) == 1 && file_is(SYS, NEW_SYS) == 1, why);
    {
        HANDLE back = INVALID_HANDLE_VALUE;
        rc = sys_update_rollback(txn, (void **)&back, &why);
        EXPECT(rc == 1 && is_original(0) && locks(back, g_exe), "rollback removes the added files");
        CloseHandle(back);
        sys_update_cleanup(g_exe);
        EXPECT(count_all() == 2, "rollback + cleanup: exe and licence only");
    }
    finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);

    /* ---- refused: the package lacks a WinDivert file this system needs ---- */
    self = setup("package without WinDivert.dll", 1, 0);
    package(NULL, NEW_SYS);
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == -1 && !txn && is_original(1) && locks(self, g_exe), "refused, nothing moved");
    finish(self, INVALID_HANDLE_VALUE);
    self = setup("package without the driver", 1, 0);
    package(NEW_DLL, NULL);
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == -1 && is_original(1) && locks(self, g_exe), "refused, nothing moved");
    finish(self, INVALID_HANDLE_VALUE);

    /* ---- a failure at every WinDivert step: all or nothing ---- */
    {
        static const struct { const char *name; void (*hook)(int, const wchar_t *, const wchar_t *); int dll;
                              int busy; } F[] = {
            { "DLL held by an engine", hook_wd_hold_old, 1, 1 },
            { "driver held by an engine (DLL already swapped)", hook_wd_hold_old, 0, 1 },
            { "DLL name squatted after the move", hook_wd_squat, 1, 0 },
            { "driver name squatted after the move", hook_wd_squat, 0, 0 },
            { "new driver held open (no delete sharing)", hook_wd_hold_new_no_delete, 0, 0 },
        };
        for (size_t i = 0; i < sizeof(F) / sizeof(F[0]); i++) {
            self = setup(F[i].name, 1, 0);
            package(NEW_DLL, NEW_SYS);
            g_wd_target = F[i].dll ? DLL : SYS;
            g_hook = F[i].hook;
            rc = run(&self, &txn, &busy, &why);
            if (F[i].hook == hook_wd_hold_new_no_delete) {
                /* the placed driver cannot be taken away while held: the old
                 * one cannot come back -> -2, nothing handed back */
                EXPECT(rc == -2 || rc == 0, why);
                if (rc == 0) expect_undone(rc, self, txn, busy, 0, why);
                else {
                    EXPECT(self == INVALID_HANDLE_VALUE && !txn, "-2: no handles handed back");
                    EXPECT(file_is(EXE, OLD_EXE) == 1, "the exe was never touched");
                    release_held();
                }
                finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
                continue;
            }
            expect_undone(rc, self, txn, busy, F[i].busy, why);
            finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
        }
    }

    /* ---- the same user cannot write the files we just placed (protected
     * DACL, Users read+execute only): an attempt to change them between our
     * write and our lock fails and the update goes through untouched ---- */
    {
        static const struct { const char *name; void (*hook)(int, const wchar_t *, const wchar_t *); const wchar_t *t; } M[] = {
            { "new DLL written to after placing", hook_wd_modify, NULL },
            { "new driver written to after placing", hook_wd_modify, NULL },
            { "new exe written to before the lock", hook_modify_new, NULL },
        };
        for (size_t i = 0; i < sizeof(M) / sizeof(M[0]); i++) {
            self = setup(M[i].name, 1, 0);
            package(NEW_DLL, NEW_SYS);
            g_wd_target = i == 0 ? DLL : SYS;
            g_write_opened = -1;
            g_write_err = 0;
            g_hook = M[i].hook;
            rc = run(&self, &txn, &busy, &why);
            EXPECT(g_write_opened == 0, "write access refused to the same user");
            if (g_write_opened == 0 && g_write_err != ERROR_ACCESS_DENIED) {
                printf("FAIL: %s: refused for another reason (error %lu, want access denied)\n", g_case, g_write_err);
                fails++;
            }
            EXPECT(rc == 1 && file_is(EXE, NEW_EXE) == 1 && file_is(DLL, NEW_DLL) == 1 && file_is(SYS, NEW_SYS) == 1,
                   "the update went through with the right bytes");
            if (txn) sys_update_commit(txn);
            finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
        }
    }
    {   /* and the user can still delete them (and the folder): the right comes from the folder */
        self = setup("user deletes the installed files", 1, 0);
        package(NEW_DLL, NEW_SYS);
        rc = run(&self, &txn, &busy, &why);
        EXPECT(rc == 1, why);
        if (txn) sys_update_commit(txn);
        {
            wchar_t p[MAX_PATH];
            path_join(p, MAX_PATH, g_dir, DLL);
            EXPECT(DeleteFileW(p) != 0, "DeleteFile on a new file works for the user");
        }
        finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
    }

    /* ---- the exe steps, with WinDivert changed too: undone together ---- */
    {
        static const struct { const char *name; void (*hook)(int, const wchar_t *, const wchar_t *); } E[] = {
            { "exe, squatter file after the move", hook_squat_file },
            { "exe, new exe swapped before the lock", hook_swap_new },
        };
        for (size_t i = 0; i < sizeof(E) / sizeof(E[0]); i++) {
            self = setup(E[i].name, 1, 0);
            package(NEW_DLL, NEW_SYS);
            g_hook = E[i].hook;
            rc = run(&self, &txn, &busy, &why);
            expect_undone(rc, self, txn, busy, 0, why);
            finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
        }
    }

    /* What keeps the folder from being renamed during an update is not the
     * folder handle (open_dir_real shares delete) but NTFS: a folder, or
     * any folder above it, cannot be renamed while something inside is open
     * - and the update always holds the old exe and the new file open. */
    {
        wchar_t a[MAX_PATH], b[MAX_PATH], f[MAX_PATH], to[MAX_PATH];
        HANDLE fh, dh;
        g_case = "folder rename vs. open handles";
        path_join(a, MAX_PATH, g_root, L"outer");
        path_join(b, MAX_PATH, a, L"inner");
        path_join(f, MAX_PATH, b, L"file.bin");
        CreateDirectoryW(a, NULL);
        CreateDirectoryW(b, NULL);
        fh = CreateFileW(f, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, NULL);
        dh = CreateFileW(b, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        EXPECT(fh != INVALID_HANDLE_VALUE && dh != INVALID_HANDLE_VALUE, "set-up");
        wfmt(to, MAX_PATH, L"%ls-moved", b);
        EXPECT(!MoveFileExW(b, to, 0), "folder with an open file inside: rename refused");
        wfmt(to, MAX_PATH, L"%ls-moved", a);
        EXPECT(!MoveFileExW(a, to, 0), "its parent: rename refused");
        CloseHandle(fh);
        wfmt(to, MAX_PATH, L"%ls-moved", b);
        EXPECT(MoveFileExW(b, to, 0) != 0, "nothing open inside: the delete-sharing folder handle does not block it");
        CloseHandle(dh);
        rm_tree(a);
    }

    self = setup("folder cannot be renamed during the update", 1, 0);
    package(NEW_DLL, NEW_SYS);
    g_hook = hook_rename_folder;
    rc = run(&self, &txn, &busy, &why);
    EXPECT(g_folder_renamed == 0, "folder rename refused (our handles inside are open)");
    EXPECT(rc == 1 && file_is(EXE, NEW_EXE) == 1, why);
    sys_update_commit(txn);
    finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);

    self = setup("squatter directory after the move", 1, 0);
    package(OLD_DLL, OLD_SYS);
    g_hook = hook_squat_dir;
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == 0 && is_original(1), "original back under its name");
    EXPECT(count_old(NULL, NULL, &dirs) == 1 && dirs == 1 && count_upd_new() == 0, "directory moved aside");
    EXPECT(locks(self, g_exe), "original locked again");
    finish(self, INVALID_HANDLE_VALUE);

    /* the new file is held open (with delete sharing) before the lock */
    self = setup("new exe held open", 1, 0);
    package(NEW_DLL, NEW_SYS);
    g_hook = hook_hold_new_sharing_delete;
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == 0 && is_original(1), "every file back");
    EXPECT(count_old(NEW_EXE, &match, NULL) == 1 && match == 1 && count_upd_new() == 0, "held file moved aside");
    EXPECT(locks(self, g_exe), "locked");
    finish(self, INVALID_HANDLE_VALUE);

    /* the only state the updater cannot repair: the name is held without
     * delete sharing - -2, and the old exe is still there as .old; the
     * WinDivert files are put back all the same */
    self = setup("new exe held without delete sharing", 1, 0);
    package(NEW_DLL, NEW_SYS);
    g_hook = hook_hold_new_no_delete;
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == -2 && strstr(why, "could not be put back"), why);
    EXPECT(self == INVALID_HANDLE_VALUE && !txn, "no handles handed back");
    release_held();
    EXPECT(count_old(OLD_EXE, &match, NULL) == 1 && match == 1 && count_upd_new() == 0, "old exe kept as .old");
    EXPECT(file_is(DLL, OLD_DLL) == 1 && file_is(SYS, OLD_SYS) == 1, "WinDivert files put back");
    finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);

    /* with app.c's read-only lock the running exe is unlocked for a moment */
    self = setup("running exe held briefly while unlocked", 1, 0);
    package(NEW_DLL, NEW_SYS);
    g_hook = hook_hold_old_briefly;
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == 1 && file_is(EXE, NEW_EXE) == 1 && locks((HANDLE)sys_update_txn_lock(txn), g_exe), why);
    sys_update_commit(txn);
    finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);

    self = setup("running exe held while unlocked", 1, 0);
    package(NEW_DLL, NEW_SYS);
    g_hook = hook_hold_old;
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == -2 && self == INVALID_HANDLE_VALUE, "lock lost: -2");
    release_held();
    EXPECT(is_original(1) && count_old(NULL, NULL, NULL) == 0, "nothing moved, WinDivert put back");
    finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);

    /* a rollback while the new exe is still held (its process not gone):
     * nothing can be put back - reported, never pretended */
    self = setup("rollback while the new exe is held", 1, 0);
    package(NEW_DLL, NEW_SYS);
    rc = run(&self, &txn, &busy, &why);
    EXPECT(rc == 1, why);
    if (rc == 1) {
        HANDLE back = INVALID_HANDLE_VALUE;
        HANDLE held = open_in_dir(EXE, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE);
        rc = sys_update_rollback(txn, (void **)&back, &why);
        EXPECT(rc == 0 && back == INVALID_HANDLE_VALUE, "rollback refused while held");
        if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
        EXPECT(file_is(EXE, NEW_EXE) == 1 && count_old(OLD_EXE, &match, NULL) == 1 && match == 1,
               "the new exe stays, the old one is still aside");
    }
    finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);

    /* ---- a file mapped as an image (a loaded driver, a running exe) ---- */
    {
        wchar_t me[MAX_PATH], sysp[MAX_PATH], aside[MAX_PATH];
        unsigned char *img = NULL;
        DWORD got = 0;
        HANDLE f, map = NULL, w;
        void *view = NULL;
        LARGE_INTEGER sz;
        g_case = "mapped image";
        /* this test exe's bytes stand in for the old driver: a valid PE */
        GetModuleFileNameW(NULL, me, MAX_PATH);
        f = CreateFileW(me, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f != INVALID_HANDLE_VALUE && GetFileSizeEx(f, &sz) && (img = (unsigned char *)malloc((size_t)sz.QuadPart)))
            ReadFile(f, img, (DWORD)sz.QuadPart, &got, NULL);
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        self = setup("mapped image", 1, 0);
        put_bytes(SYS, img, got);
        path_join(sysp, MAX_PATH, g_dir, SYS);
        f = CreateFileW(sysp, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) map = CreateFileMappingW(f, NULL, PAGE_READONLY | SEC_IMAGE, 0, 0, NULL);
        if (map) view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);     /* only the image section stays, like a loaded driver */
        EXPECT(img && got > 0 && view != NULL, "mapped as an image");
        /* the pattern: no write, no delete, but a rename */
        w = CreateFileW(sysp, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        EXPECT(w == INVALID_HANDLE_VALUE, "a mapped image cannot be opened for writing");
        if (w != INVALID_HANDLE_VALUE) CloseHandle(w);
        EXPECT(!DeleteFileW(sysp), "a mapped image cannot be deleted");
        path_join(aside, MAX_PATH, g_dir, L"probe.renamed");
        EXPECT(MoveFileExW(sysp, aside, 0) && MoveFileExW(aside, sysp, 0), "a mapped image can be renamed (and back)");
        /* the swap moves it aside and puts the new one in place */
        package(NEW_DLL, NEW_SYS);
        rc = run(&self, &txn, &busy, &why);
        EXPECT(rc == 1 && file_is(SYS, NEW_SYS) == 1, why);
        EXPECT(count_old_of(SYS, NULL, NULL, NULL) == 1, "the mapped driver moved aside");
        if (rc == 1) {   /* the rollback puts the mapped file back by rename */
            HANDLE back = INVALID_HANDLE_VALUE;
            rc = sys_update_rollback(txn, (void **)&back, &why);
            EXPECT(rc == 1 && file_is(EXE, OLD_EXE) == 1 && file_is(DLL, OLD_DLL) == 1, why);
            {
                wchar_t p[MAX_PATH];
                HANDLE r;
                BY_HANDLE_FILE_INFORMATION fi;
                LARGE_INTEGER s2;
                path_join(p, MAX_PATH, g_dir, SYS);
                r = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
                EXPECT(r != INVALID_HANDLE_VALUE && GetFileInformationByHandle(r, &fi) && GetFileSizeEx(r, &s2) &&
                       (DWORD)s2.QuadPart == got, "the mapped driver is back under its name");
                if (r != INVALID_HANDLE_VALUE) CloseHandle(r);
            }
            if (back != INVALID_HANDLE_VALUE) CloseHandle(back);
        }
        /* now the swap again and commit: the mapped old driver stays aside;
         * cleanup cannot delete it while mapped, does after */
        self = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        package(NEW_DLL, NEW_SYS);
        rc = run(&self, &txn, &busy, &why);
        EXPECT(rc == 1, why);
        sys_update_commit(txn);
        sys_update_cleanup(g_exe);
        EXPECT(count_old_of(SYS, NULL, NULL, NULL) == 1, "cleanup leaves the still mapped driver");
        EXPECT(count_old(NULL, NULL, NULL) == 0 && count_old_of(DLL, NULL, NULL, NULL) == 0, "the rest is gone");
        if (view) UnmapViewOfFile(view);
        if (map) CloseHandle(map);
        sys_update_cleanup(g_exe);
        EXPECT(count_old_of(SYS, NULL, NULL, NULL) == 0, "unmapped: the next cleanup removes it");
        free(img);
        finish(INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE);
    }

    rm_tree(g_root);
    g_case = "";
    printf(fails ? "%d failures\n" : "all passed\n", fails);
    return fails != 0;
}
