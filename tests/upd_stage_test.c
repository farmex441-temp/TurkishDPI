/* MSVC: /DUPD_TEST /Isrc/app /Isrc/engine /Itests tests/upd_stage_test.c src/app/updpkg.c src/app/updplan.c advapi32.lib shell32.lib ole32.lib uuid.lib ws2_32.lib */
/*
 * TurkishDPI: the staged update (src/app/system.c) against real files - no
 * elevation, no network. The stage folder is a plain folder under the
 * current directory (sys_secure_dir needs admin: swapped for a stand-in, the
 * UPD_TEST stage_secure switch); SHA-256 comes from the Windows CryptoAPI
 * here (the app's own comes from bcrypt in windivert_dyn.c). The exe of the
 * package is a minimal PE image with a version resource (as updpkg_test
 * makes them), so the real package checks run (CPU, version == tag, newer).
 *   - stage, then "is a verified update staged?" (tag), from memory and
 *     after a "restart" (memory forgotten, the manifest on disk alone);
 *   - any staged byte changed, a file missing, a file added, the manifest
 *     changed under the copy in memory, a version not newer any more: not
 *     staged, and the folder is emptied (fetched again later);
 *   - install from the stage into a folder with a "running" exe; a staged
 *     file changed before the install: nothing installed, stage emptied;
 *   - recovery after -2: the staged exe put under the exe's name, also over
 *     a squatter; impossible while the name is held without delete sharing.
 *
 *   gcc -DUPD_TEST -Isrc/app -Isrc/engine -Itests tests/upd_stage_test.c src/app/updpkg.c src/app/updplan.c \
 *       -ladvapi32 -lshell32 -lole32 -luuid -lws2_32 -o upd_stage_test
 */
#include "system.c"   /* the code under test, with UPD_TEST hooks */
#include <wincrypt.h>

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
void upd_test_hook(int step, const wchar_t *real, const wchar_t *base) { (void)step; (void)real; (void)base; }
int sha256_mem(const void *data, size_t len, unsigned char out[32]) {
    HCRYPTPROV p = 0;
    HCRYPTHASH h = 0;
    DWORD n = 32;
    int ok = CryptAcquireContextW(&p, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) &&
             CryptCreateHash(p, CALG_SHA_256, 0, 0, &h) && CryptHashData(h, (const BYTE *)data, (DWORD)len, 0) &&
             CryptGetHashParam(h, HP_HASHVAL, out, &n, 0) && n == 32;
    if (h) CryptDestroyHash(h);
    if (p) CryptReleaseContext(p, 0);
    return ok;
}

/* ---------- helpers ---------- */
static int fails, checks;
static const char *g_case = "";
#define EXPECT(c, what) do { checks++; if (!(c)) { printf("FAIL: %s: %s\n", g_case, what); fails++; } } while (0)

static wchar_t g_root[MAX_PATH], g_stage[MAX_PATH], g_dir[MAX_PATH], g_exe[MAX_PATH];

static int stub_secure(const wchar_t *dir, int users_read) {
    (void)users_read;
    CreateDirectoryW(dir, NULL);
    return (GetFileAttributesW(dir) & FILE_ATTRIBUTE_DIRECTORY) != 0 && GetFileAttributesW(dir) != INVALID_FILE_ATTRIBUTES;
}

static void put32(unsigned char *p, uint32_t v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }

/* A minimal PE image with RT_VERSION -> 1 -> 0x409 -> VS_VERSIONINFO of
 * version (tests/updpkg_test.c's make_pe without the decoy). */
#define PE_CAP 0x2000
static size_t make_pe(unsigned char *b, int plus, uint64_t version) {
    static const char key[] = "VS_VERSION_INFO";
    const size_t rsrc_raw = 0x400, rsz = 0x58 + 92;
    size_t s, r, v, opt_size = plus ? 0xF0 : 0xE0, dd = 0x58 + (plus ? 112 : 96);
    memset(b, 0, PE_CAP);
    b[0] = 'M'; b[1] = 'Z';
    put32(b + 0x3C, 0x40);
    memcpy(b + 0x40, "PE\0\0", 4);
    put16(b + 0x44, plus ? 0x8664 : 0x14c);
    put16(b + 0x46, 2);
    put16(b + 0x54, (unsigned)opt_size);
    put16(b + 0x58, plus ? 0x20b : 0x10b);
    put32(b + dd - 4, 16);
    put32(b + dd + 16, 0x3000);
    put32(b + dd + 20, (uint32_t)rsz);
    s = 0x58 + opt_size;
    memcpy(b + s, ".text", 5);
    put32(b + s + 8, 0x40); put32(b + s + 12, 0x1000); put32(b + s + 16, 0x40); put32(b + s + 20, 0x1A0);
    s += 40;
    memcpy(b + s, ".rsrc", 5);
    put32(b + s + 8, (uint32_t)rsz); put32(b + s + 12, 0x3000); put32(b + s + 16, (uint32_t)rsz);
    put32(b + s + 20, (uint32_t)rsrc_raw);
    r = rsrc_raw;
    put16(b + r + 14, 1);         put32(b + r + 0x10, 16);    put32(b + r + 0x14, 0x80000000u | 0x18);
    put16(b + r + 0x18 + 14, 1);  put32(b + r + 0x28, 1);     put32(b + r + 0x2C, 0x80000000u | 0x30);
    put16(b + r + 0x30 + 14, 1);  put32(b + r + 0x40, 0x409); put32(b + r + 0x44, 0x48);
    put32(b + r + 0x48, 0x3000 + 0x58);
    put32(b + r + 0x4C, 92);
    v = r + 0x58;
    put16(b + v, 92);
    put16(b + v + 2, 52);
    for (size_t i = 0; i < sizeof(key); i++) b[v + 6 + 2 * i] = (unsigned char)key[i];
    put32(b + v + 40, 0xFEEF04BDu);
    put32(b + v + 44, 0x10000);
    put32(b + v + 48, (uint32_t)(version >> 32));
    put32(b + v + 52, (uint32_t)version);
    return v + 92;
}

static unsigned char g_pe[PE_CAP];
static size_t g_pe_len;
static unsigned char *g_data[UPD_NITEMS];
static size_t g_len[UPD_NITEMS];

static void package(uint64_t ver) {
    static const char *dll = "WinDivert.dll of the release", *sys = "WinDivert64.sys of the release";
#ifdef _WIN64
    g_pe_len = make_pe(g_pe, 1, ver);
#else
    g_pe_len = make_pe(g_pe, 0, ver);
#endif
    memset(g_data, 0, sizeof(g_data));
    memset(g_len, 0, sizeof(g_len));
    g_data[0] = g_pe; g_len[0] = g_pe_len;
    g_data[UPDPLAN_IDX_DLL] = (unsigned char *)dll; g_len[UPDPLAN_IDX_DLL] = strlen(dll);
    g_data[UPDPLAN_IDX_SYS64] = (unsigned char *)sys; g_len[UPDPLAN_IDX_SYS64] = strlen(sys);
    g_data[4] = (unsigned char *)"licence 9"; g_len[4] = 9;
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
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) rm_tree(p);
            else DeleteFileW(p);
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    RemoveDirectoryW(dir);
}

static int count_in(const wchar_t *dir) {
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    int n = 0;
    path_join(pat, MAX_PATH, dir, L"*");
    f = FindFirstFileW(pat, &fd);
    if (f == INVALID_HANDLE_VALUE) return 0;
    do if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) n++; while (FindNextFileW(f, &fd));
    FindClose(f);
    return n;
}

static void write_at(const wchar_t *dir, const wchar_t *name, const void *b, size_t n) {
    wchar_t p[MAX_PATH];
    DWORD w;
    HANDLE h;
    path_join(p, MAX_PATH, dir, name);
    /* files the updater made have a protected DACL (no write for us): replaced,
     * as an admin could; in the real admin-only stage folder nobody else can */
    DeleteFileW(p);
    h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { printf("cannot write %ls\n", p); exit(2); }
    WriteFile(h, b, (DWORD)n, &w, NULL);
    CloseHandle(h);
}

/* 1 if dir\name holds exactly b[0..n) */
static int holds(const wchar_t *dir, const wchar_t *name, const void *b, size_t n) {
    wchar_t p[MAX_PATH];
    unsigned char buf[PE_CAP + 16];
    DWORD got = 0;
    HANDLE h;
    path_join(p, MAX_PATH, dir, name);
    h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ReadFile(h, buf, sizeof(buf), &got, NULL);
    CloseHandle(h);
    return got == n && !memcmp(buf, b, n);
}

static int stage(const char *tag) {
    const char *why = "";
    int ok = stage_write(g_stage, tag, g_data, g_len, &why);
    if (!ok) printf("  stage_write: %s\n", why);
    return ok;
}

static int staged_tag_is(const wchar_t *want) {
    wchar_t tag[32];
    int r = sys_update_staged(g_stage, tag, 32);
    return want ? r == 1 && !wcscmp(tag, want) : r == 0 && tag[0] == 0;
}

/* a folder with a "running" exe and the old WinDivert files; its lock */
static HANDLE exe_folder(const char *name) {
    wchar_t w[64];
    HANDLE h;
    MultiByteToWideChar(CP_UTF8, 0, name, -1, w, 64);
    path_join(g_dir, MAX_PATH, g_root, w);
    rm_tree(g_dir);
    CreateDirectoryW(g_dir, NULL);
    write_at(g_dir, L"TurkishDPI.exe", "MZ running exe", 14);
    write_at(g_dir, L"WinDivert.dll", "old dll", 7);
    write_at(g_dir, L"WinDivert64.sys", "old sys", 7);
    path_join(g_exe, MAX_PATH, g_dir, L"TurkishDPI.exe");
    h = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) exit(2);
    return h;
}

int main(void) {
    const uint64_t V999 = 0x0009000900090000ull;
    DWORD n = GetCurrentDirectoryW(MAX_PATH, g_root);
    if (!n || n >= MAX_PATH - 40) return 2;
    wcscat(g_root, L"\\upd_stage_test");
    rm_tree(g_root);
    CreateDirectoryW(g_root, NULL);
    path_join(g_stage, MAX_PATH, g_root, L"update");
    stage_secure = stub_secure;
    installed_this_ver = (uint64_t)2 << 48;        /* "this build" is 2.0.0 */
    g_repair_busy_budget_ms = 300;                 /* the repair's wait for held files, shortened */

    g_case = "nothing staged";
    EXPECT(staged_tag_is(NULL), "no folder: nothing");
    CreateDirectoryW(g_stage, NULL);
    EXPECT(staged_tag_is(NULL), "empty folder: nothing");

    g_case = "stage and find";
    package(V999);
    write_at(g_stage, L"leftover.bin", "x", 1);
    EXPECT(stage("v9.9.9"), "staged");
    EXPECT(count_in(g_stage) == 5, "exe, two WinDivert files, a licence, the manifest - and nothing else");
    EXPECT(holds(g_stage, L"TurkishDPI.exe", g_pe, g_pe_len), "the exe staged byte for byte");
    EXPECT(staged_tag_is(L"v9.9.9"), "found from memory + disk");
    stage_mem_set(NULL);                             /* "restart": the manifest alone */
    EXPECT(staged_tag_is(L"v9.9.9"), "found after a restart");

    g_case = "a staged byte changed";
    {
        unsigned char bad[PE_CAP];
        memcpy(bad, g_pe, g_pe_len);
        bad[g_pe_len - 1] ^= 1;
        write_at(g_stage, L"TurkishDPI.exe", bad, g_pe_len);
        EXPECT(staged_tag_is(NULL), "not staged");
        EXPECT(count_in(g_stage) == 0, "stage emptied");
    }

    g_case = "a staged file missing";
    EXPECT(stage("v9.9.9"), "staged");
    {
        wchar_t p[MAX_PATH];
        path_join(p, MAX_PATH, g_stage, L"WinDivert64.sys");
        DeleteFileW(p);
    }
    EXPECT(staged_tag_is(NULL) && count_in(g_stage) == 0, "not staged, emptied");

    g_case = "a file added next to the staged ones";
    EXPECT(stage("v9.9.9"), "staged");
    write_at(g_stage, L"evil.dll", "x", 1);
    EXPECT(staged_tag_is(L"v9.9.9"), "still the staged update (the extra file is never read)");

    g_case = "manifest changed under the copy in memory";
    EXPECT(stage("v9.9.9"), "staged");
    {   /* a consistent set for another version, written behind our back */
        unsigned char pe2[PE_CAP];
        updplan_manifest_t m;
        char txt[UPDPLAN_MANIFEST_MAX];
        size_t tl;
        size_t l2;
#ifdef _WIN64
        l2 = make_pe(pe2, 1, 0x0009000900080000ull);
#else
        l2 = make_pe(pe2, 0, 0x0009000900080000ull);
#endif
        write_at(g_stage, L"TurkishDPI.exe", pe2, l2);
        memset(&m, 0, sizeof(m));
        strcpy(m.tag, "v9.9.8");
        m.have[0] = 1; m.size[0] = (uint32_t)l2; sha256_mem(pe2, l2, m.sha[0]);
        tl = updplan_manifest_write(&m, txt, sizeof(txt));
        write_at(g_stage, L"staged.txt", txt, tl);
        EXPECT(staged_tag_is(NULL), "refused while this process remembers another manifest");
        EXPECT(count_in(g_stage) == 0, "emptied");
    }

    g_case = "not newer than this build any more";
    EXPECT(stage("v9.9.9"), "staged");
    installed_this_ver = V999;
    EXPECT(staged_tag_is(NULL) && count_in(g_stage) == 0, "a staged update of this very version is removed");
    installed_this_ver = (uint64_t)2 << 48;

    g_case = "exe version differs from the tag";
    EXPECT(stage("v9.9.8"), "staged (stage_write itself checks nothing)");
    EXPECT(staged_tag_is(NULL), "but it is not a valid staged update");

    g_case = "stage folder is a file";
    {
        wchar_t keep[MAX_PATH];
        const char *why = "";
        wcscpy(keep, g_stage);
        path_join(g_stage, MAX_PATH, g_root, L"afile");
        write_at(g_root, L"afile", "x", 1);
        EXPECT(!stage_write(g_stage, "v9.9.9", g_data, g_len, &why), "refused");
        wcscpy(g_stage, keep);
    }

    /* ---- install from the stage ---- */
    g_case = "install from the stage";
    {
        HANDLE self = exe_folder("app1");
        upd_txn_t *txn = NULL;
        int busy = 0, rc;
        const char *why = "";
        EXPECT(stage("v9.9.9"), "staged");
        rc = sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why);
        EXPECT(rc == 1 && txn, why);
        EXPECT(holds(g_dir, L"TurkishDPI.exe", g_pe, g_pe_len), "the staged exe installed");
        EXPECT(holds(g_dir, L"WinDivert.dll", g_data[1], g_len[1]) &&
               holds(g_dir, L"WinDivert64.sys", g_data[2], g_len[2]), "the staged WinDivert files installed");
        if (txn) sys_update_commit(txn);
        EXPECT(holds(g_dir, L"LICENSE", "licence 9", 9), "texts at commit");
        sys_update_unstage(g_stage);
        EXPECT(count_in(g_stage) == 0, "unstaged");
        rm_tree(g_dir);
    }

    g_case = "a staged file changed before the install";
    {
        HANDLE self = exe_folder("app2");
        upd_txn_t *txn = NULL;
        int busy = 0, rc;
        const char *why = "";
        EXPECT(stage("v9.9.9"), "staged");
        write_at(g_stage, L"WinDivert.dll", "planted dll", 11);
        rc = sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why);
        EXPECT(rc == 0 && !txn, "nothing installed");
        EXPECT(holds(g_dir, L"TurkishDPI.exe", "MZ running exe", 14) && holds(g_dir, L"WinDivert.dll", "old dll", 7),
               "the folder untouched");
        EXPECT(count_in(g_stage) == 0, "stage emptied (fetched again later)");
        EXPECT(self != INVALID_HANDLE_VALUE, "running exe still locked");
        CloseHandle(self);
        rm_tree(g_dir);
    }

    /* ---- a transaction a killed process left open (journal) ---- */
    for (int which = 0; which < 2; which++) {
        HANDLE self = exe_folder(which ? "journal-new" : "journal-old");
        upd_txn_t *txn = NULL;
        int busy = 0, rc;
        const char *why = "", *what = "";
        wchar_t jp[MAX_PATH];
        g_case = which ? "killed after the swap, the new version starts" : "killed during the swap, the old version starts";
        EXPECT(stage("v9.9.9"), "staged");
        rc = sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why);
        EXPECT(rc == 1 && txn, why);
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        EXPECT(GetFileAttributesW(jp) != INVALID_FILE_ATTRIBUTES, "journal open while the transaction is");
        txn_free(txn);                                  /* "killed": handles gone, files as they are */
        if (!which) {
            /* emulate a kill before the exe step: the old exe under its name again */
            wchar_t pat[MAX_PATH], from[MAX_PATH];
            WIN32_FIND_DATAW fd;
            HANDLE f;
            path_join(pat, MAX_PATH, g_dir, L"TurkishDPI.exe.*.old");
            f = FindFirstFileW(pat, &fd);
            EXPECT(f != INVALID_HANDLE_VALUE, "old exe aside");
            if (f != INVALID_HANDLE_VALUE) {
                path_join(from, MAX_PATH, g_dir, fd.cFileName);
                FindClose(f);
                EXPECT(MoveFileExW(from, g_exe, MOVEFILE_REPLACE_EXISTING) != 0, "old exe back (emulated)");
            }
            EXPECT(holds(g_dir, L"WinDivert.dll", g_data[1], g_len[1]), "the new DLL is in place: a mixed set");
            rc = sys_update_repair(g_stage, g_exe, &what);
            EXPECT(rc == 2, what);
            EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7) && holds(g_dir, L"WinDivert64.sys", "old sys", 7),
                   "the old WinDivert files are back");
        } else {
            wchar_t p[MAX_PATH];
            installed_this_ver = 0x0009000900090000ull;   /* "this build" is the new version */
            path_join(p, MAX_PATH, g_dir, L"WinDivert64.sys");
            SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
            EXPECT(DeleteFileW(p) != 0, "a new file removed by someone");
            rc = sys_update_repair(g_stage, g_exe, &what);
            EXPECT(rc == 1, what);
            EXPECT(strstr(what, "1 added") != NULL, what);
            EXPECT(holds(g_dir, L"WinDivert64.sys", g_data[2], g_len[2]) &&
                   holds(g_dir, L"WinDivert.dll", g_data[1], g_len[1]), "the new set completed from the stage");
            installed_this_ver = (uint64_t)2 << 48;
        }
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "journal removed");
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 0, "nothing left to repair");
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "journal for another folder";
    {
        HANDLE self = exe_folder("journal-other"), self2;
        upd_txn_t *txn = NULL;
        int busy = 0;
        const char *why = "", *what = "";
        wchar_t keep_exe[MAX_PATH], keep_dir[MAX_PATH], jp[MAX_PATH];
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        txn_free(txn);                                  /* "killed" in the middle */
        wcscpy(keep_exe, g_exe);
        wcscpy(keep_dir, g_dir);
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        /* the copy in another folder (the logon task's) starts first */
        self2 = exe_folder("journal-elsewhere");
        CloseHandle(self2);
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 4, what);
        EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7), "the other folder untouched");
        EXPECT(GetFileAttributesW(jp) != INVALID_FILE_ATTRIBUTES, "the journal is left for its own copy");
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 4, "and again at the next start of the other copy");
        rm_tree(g_dir);
        /* then the copy the journal names starts (the old version): repaired */
        wcscpy(g_exe, keep_exe);
        wcscpy(g_dir, keep_dir);
        {   /* emulate the kill before the exe step: the old exe under its name */
            wchar_t pat[MAX_PATH], from[MAX_PATH];
            WIN32_FIND_DATAW fd;
            HANDLE f;
            path_join(pat, MAX_PATH, g_dir, L"TurkishDPI.exe.*.old");
            f = FindFirstFileW(pat, &fd);
            if (f != INVALID_HANDLE_VALUE) {
                path_join(from, MAX_PATH, g_dir, fd.cFileName);
                FindClose(f);
                MoveFileExW(from, g_exe, MOVEFILE_REPLACE_EXISTING);
            }
        }
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 2, what);
        EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7) && holds(g_dir, L"WinDivert64.sys", "old sys", 7),
               "its own copy put its old WinDivert files back");
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "journal removed by its own copy");
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "an old journal for another folder";
    {
        HANDLE self = exe_folder("journal-old-other"), self2, h;
        upd_txn_t *txn = NULL;
        int busy = 0;
        const char *why = "", *what = "";
        wchar_t jp[MAX_PATH];
        unsigned char *txt = NULL;
        size_t tl = 0;
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        txn_free(txn);
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        /* the same journal, written UPDPLAN_JOURNAL_KEEP_S + 1 h ago (the
         * updater's own file is read-only for us: rewritten as an admin could) */
        EXPECT(read_plain(g_stage, L"journal.txt", 4096, &txt, &tl), "journal readable");
        if (txt) {
            FILETIME ft;
            ULARGE_INTEGER u;
            write_at(g_stage, L"journal.txt", txt, tl);
            free(txt);
            GetSystemTimeAsFileTime(&ft);
            u.LowPart = ft.dwLowDateTime;
            u.HighPart = ft.dwHighDateTime;
            u.QuadPart -= ((unsigned long long)UPDPLAN_JOURNAL_KEEP_S + 3600u) * 10000000ull;
            ft.dwLowDateTime = u.LowPart;
            ft.dwHighDateTime = u.HighPart;
            h = CreateFileW(jp, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            EXPECT(h != INVALID_HANDLE_VALUE && SetFileTime(h, NULL, NULL, &ft), "journal made old");
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
        rm_tree(g_dir);
        self2 = exe_folder("journal-old-elsewhere");
        CloseHandle(self2);
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 3, what);
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "an old foreign journal is dropped");
        EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7), "the other folder untouched");
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "a stage write clears a foreign journal (it never blocks staging)";
    {
        HANDLE self = exe_folder("journal-stage"), self2;
        upd_txn_t *txn = NULL;
        int busy = 0;
        const char *why = "", *what = "";
        wchar_t jp[MAX_PATH];
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        txn_free(txn);
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        rm_tree(g_dir);
        self2 = exe_folder("journal-stage-elsewhere");
        CloseHandle(self2);
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 4, what);
        EXPECT(stage("v9.9.9") && staged_tag_is(L"v9.9.9"), "a new stage is written");
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "and the foreign journal went with the old stage");
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "a journal with a value that does not fit is dropped, never cut";
    for (int kind = 0; kind < 3; kind++) {
        static char j[8192], k[8192];
        HANDLE self = exe_folder("journal-long"), h;
        upd_txn_t *txn = NULL;
        int busy = 0;
        const char *why = "", *what = "";
        wchar_t jp[MAX_PATH];
        DWORD got = 0;
        char *tl, *nl;
        size_t pre, rest, filler;
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        txn_free(txn);                                  /* "killed" */
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        h = CreateFileW(jp, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        EXPECT(h != INVALID_HANDLE_VALUE, "journal readable");
        if (h != INVALID_HANDLE_VALUE) { ReadFile(h, j, sizeof(j) - 1, &got, NULL); CloseHandle(h); }
        j[got] = 0;
        tl = strstr(j, "\ntag v9.9.9\n");
        EXPECT(tl != NULL, "journal has the tag line");
        if (!tl) { sys_update_unstage(g_stage); rm_tree(g_dir); continue; }
        nl = tl + strlen("\ntag v9.9.9");                /* the tag line's newline */
        pre = (size_t)(nl - j);
        rest = strlen(nl);
        /* k = j[0..pre) + filler + j[pre..]; kind 0 puts the filler into the
         * tag (40 characters, the buffer holds 31), the others add a line */
        filler = kind == 0 ? 34 : kind == 1 ? 17 + 900 + 1 : 1500 + 1;
        if (pre + filler + rest >= sizeof(k)) { EXPECT(0, "journal size"); break; }
        memcpy(k, j, pre);
        if (kind == 0) {
            memset(k + pre, '9', filler);
            memcpy(k + pre + filler, nl, rest + 1);
        } else {
            memcpy(k + pre, nl, rest);
            if (kind == 1) {        /* a WinDivert aside longer than any file name */
                memcpy(k + pre + rest, "wd WinDivert.dll ", 17);
                memset(k + pre + rest + 17, 'a', 900);
            } else {                /* a line longer than the line buffer: not read in part */
                memset(k + pre + rest, 'z', 1500);
            }
            k[pre + rest + filler - 1] = '\n';
            k[pre + rest + filler] = 0;
        }
        write_at(g_stage, L"journal.txt", k, strlen(k));
        EXPECT(holds(g_dir, L"WinDivert.dll", g_data[1], g_len[1]), "the new DLL is in place: a mixed set");
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 3, what);
        EXPECT(holds(g_dir, L"WinDivert.dll", g_data[1], g_len[1]), "nothing was acted on");
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "journal dropped");
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    /* ---- S3: a journal acted on by another copy of the program ----
     * An install into a folder that lacked this system's driver (ADD) is
     * killed before the exe step; the old version's exe is back under its
     * name. Then the folder is replaced by a freshly extracted copy of the
     * same old version that ships the driver (new files, new file IDs). The
     * journal's transaction belongs to the exe that is gone: nothing of the
     * fresh copy may be deleted or replaced. */
    g_case = "S3: a fresh copy of the old version in the same folder";
    {
        HANDLE self = exe_folder("journal-fresh"), h2;
        upd_txn_t *txn = NULL;
        int busy = 0, rc;
        const char *why = "", *what = "";
        wchar_t jp[MAX_PATH], p[MAX_PATH];
        path_join(p, MAX_PATH, g_dir, L"WinDivert64.sys");
        CloseHandle(self);
        DeleteFileW(p);                                  /* the old folder had no driver: the update ADDs it */
        self = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        EXPECT(stage("v9.9.9"), "staged");
        rc = sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why);
        EXPECT(rc == 1 && txn, why);
        txn_free(txn);                                   /* "killed" */
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        EXPECT(GetFileAttributesW(jp) != INVALID_FILE_ATTRIBUTES, "journal left");
        /* the folder replaced by a fresh extraction of the old version */
        rm_tree(g_dir);
        CreateDirectoryW(g_dir, NULL);
        write_at(g_dir, L"TurkishDPI.exe", "MZ running exe", 14);
        write_at(g_dir, L"WinDivert.dll", "old dll", 7);
        write_at(g_dir, L"WinDivert64.sys", g_data[2], g_len[2]);   /* the fresh copy ships the driver */
        h2 = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        rc = sys_update_repair(g_stage, g_exe, &what);
        printf("  repair rc %d: %s\n", rc, what);
        EXPECT(holds(g_dir, L"WinDivert64.sys", g_data[2], g_len[2]), "the fresh copy's driver is still there");
        EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7), "the fresh copy's DLL untouched");
        EXPECT(rc == 4, "the journal is not this exe's: kept, nothing touched");
        EXPECT(GetFileAttributesW(jp) != INVALID_FILE_ATTRIBUTES, "journal kept until it expires");
        if (h2 != INVALID_HANDLE_VALUE) CloseHandle(h2);
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "S3: a copy extracted over the folder keeps the put-aside files";
    {
        HANDLE self = exe_folder("journal-over"), h2;
        upd_txn_t *txn = NULL;
        int busy = 0, rc;
        const char *why = "", *what = "";
        wchar_t jp[MAX_PATH];
        EXPECT(stage("v9.9.9"), "staged");
        rc = sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why);
        EXPECT(rc == 1 && txn, why);
        txn_free(txn);                                   /* "killed" after the swap: the new exe in place */
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        /* an old copy extracted over it: exe, DLL and driver written anew;
         * the put-aside "<name>.<n>.old" files stay */
        write_at(g_dir, L"TurkishDPI.exe", "MZ running exe", 14);
        write_at(g_dir, L"WinDivert.dll", "fresh dll", 9);
        write_at(g_dir, L"WinDivert64.sys", "fresh sys", 9);
        h2 = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        rc = sys_update_repair(g_stage, g_exe, &what);
        printf("  repair rc %d: %s\n", rc, what);
        EXPECT(holds(g_dir, L"WinDivert.dll", "fresh dll", 9) && holds(g_dir, L"WinDivert64.sys", "fresh sys", 9),
               "the extracted files are not replaced by the stale put-aside ones");
        EXPECT(rc == 4, "not this exe's journal: kept");
        if (h2 != INVALID_HANDLE_VALUE) CloseHandle(h2);
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "S3: the journal names the exe, its files and what was moved";
    {
        HANDLE self = exe_folder("journal-format");
        upd_txn_t *txn = NULL;
        int busy = 0;
        const char *why = "";
        unsigned char *txt = NULL, sha[32];
        size_t tl = 0;
        updplan_journal_t j;
        BY_HANDLE_FILE_INFORMATION fi;
        GetFileInformationByHandle(self, &fi);
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        EXPECT(read_plain(g_stage, L"journal.txt", 65536, &txt, &tl), "journal readable");
        if (txt) txt[tl] = 0;                           /* read_plain allocates one byte more */
        EXPECT(txt && updplan_journal_parse((const char *)txt, tl, &j) == UPDPLAN_JF_V2, "a valid format 2 journal");
        if (txt && j.format == UPDPLAN_JF_V2) {
            /* the read-only lock makes the exe step try twice: one exeaside line */
            {
                const char *a = strstr((const char *)txt, "\nexeaside ");
                EXPECT(a && !strstr(a + 1, "\nexeaside "), "one exeaside line");
            }
            EXPECT(!strcmp(j.tag, "v9.9.9") && !strcmp(j.from, "v2.0.0") && !strcmp(j.exe, "TurkishDPI.exe"), "head");
            EXPECT(j.self.vol == fi.dwVolumeSerialNumber &&
                   j.self.id == ((uint64_t)fi.nFileIndexHigh << 32 | fi.nFileIndexLow), "self = the running exe's file");
            sha256_mem("MZ running exe", 14, sha);
            EXPECT(!memcmp(j.self.sha, sha, 32), "self = the running exe's bytes");
            sha256_mem(g_pe, g_pe_len, sha);
            EXPECT(!memcmp(j.newexe.sha, sha, 32), "new = the staged exe's bytes");
            EXPECT(j.nwd == 2 && !j.wd[0].added && !j.wd[1].added, "two replaced WinDivert files");
            sha256_mem("old dll", 7, sha);
            EXPECT(j.wd[0].idx == UPDPLAN_IDX_DLL && !memcmp(j.wd[0].oldf.sha, sha, 32), "the old DLL's bytes");
            sha256_mem(g_data[1], g_len[1], sha);
            EXPECT(!memcmp(j.wd[0].newf.sha, sha, 32), "the new DLL's bytes");
            EXPECT(j.exeaside[0] != 0, "exe aside");
        }
        free(txt);
        if (txn) sys_update_commit(txn);
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    /* a transaction killed before the exe step (old exe back under its name),
     * then something changes in the folder; the old exe starts */
    for (int k = 0; k < 5; k++) {
        static const char *names[] = {
            "S3: the old version runs, the put-aside DLL changed: left alone",
            "S3: the old version runs, another DLL at the name: left alone",
            "S3: the old version runs, the DLL's name is empty: put back",
            "S3: the exe overwritten in place with other bytes: nothing touched",
            "S3: the new version runs, a WinDivert file replaced by another: left alone",
        };
        HANDLE self = exe_folder("journal-s3"), h;
        upd_txn_t *txn = NULL;
        int busy = 0, rc;
        const char *why = "", *what = "";
        wchar_t jp[MAX_PATH], pat[MAX_PATH], aside[MAX_PATH], p[MAX_PATH];
        WIN32_FIND_DATAW fd;
        g_case = names[k];
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        txn_free(txn);
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        if (k < 4) {   /* the old exe back under its name (a kill before the exe step) */
            path_join(pat, MAX_PATH, g_dir, L"TurkishDPI.exe.*.old");
            h = FindFirstFileW(pat, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                path_join(aside, MAX_PATH, g_dir, fd.cFileName);
                FindClose(h);
                MoveFileExW(aside, g_exe, MOVEFILE_REPLACE_EXISTING);
            }
        }
        path_join(pat, MAX_PATH, g_dir, L"WinDivert.dll.*.old");
        h = FindFirstFileW(pat, &fd);
        EXPECT(h != INVALID_HANDLE_VALUE, "the old DLL aside");
        if (h == INVALID_HANDLE_VALUE) { sys_update_unstage(g_stage); rm_tree(g_dir); continue; }
        FindClose(h);
        path_join(p, MAX_PATH, g_dir, L"WinDivert.dll");
        if (k == 0) write_at(g_dir, fd.cFileName, "old dll", 7);          /* same bytes, another file */
        if (k == 1 || k == 4) write_at(g_dir, L"WinDivert.dll", "user dll", 8);
        if (k == 2) { SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL); DeleteFileW(p); }
        if (k == 3) {   /* the same file (ID), other bytes */
            DWORD wr;
            h = CreateFileW(g_exe, GENERIC_WRITE, FILE_SHARE_READ, NULL, TRUNCATE_EXISTING, 0, NULL);
            EXPECT(h != INVALID_HANDLE_VALUE, "exe opened for writing");
            if (h != INVALID_HANDLE_VALUE) { WriteFile(h, "MZ other exe", 12, &wr, NULL); CloseHandle(h); }
        }
        if (k == 4) installed_this_ver = 0x0009000900090000ull;
        h = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);   /* the app's lock */
        rc = sys_update_repair(g_stage, g_exe, &what);
        printf("  repair rc %d: %s\n", rc, what);
        switch (k) {
        case 0:
            EXPECT(rc == 2 && strstr(what, "left alone") && strstr(what, "WinDivert.dll"), what);
            EXPECT(holds(g_dir, L"WinDivert.dll", g_data[1], g_len[1]), "the DLL at the name stays");
            EXPECT(holds(g_dir, fd.cFileName, "old dll", 7), "the changed aside file stays");
            EXPECT(holds(g_dir, L"WinDivert64.sys", "old sys", 7), "the driver (unchanged aside) put back");
            break;
        case 1:
            EXPECT(rc == 2 && strstr(what, "left alone") && strstr(what, "WinDivert.dll"), what);
            EXPECT(holds(g_dir, L"WinDivert.dll", "user dll", 8), "the other DLL stays");
            EXPECT(holds(g_dir, fd.cFileName, "old dll", 7), "the old DLL stays aside");
            EXPECT(holds(g_dir, L"WinDivert64.sys", "old sys", 7), "the driver put back");
            break;
        case 2:
            EXPECT(rc == 2 && !strstr(what, "left alone") && strstr(what, "2 WinDivert"), what);
            EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7) && holds(g_dir, L"WinDivert64.sys", "old sys", 7),
                   "both put back");
            break;
        case 3:
            EXPECT(rc == 4, what);
            EXPECT(holds(g_dir, L"WinDivert.dll", g_data[1], g_len[1]) && holds(g_dir, fd.cFileName, "old dll", 7),
                   "nothing touched");
            break;
        case 4:
            EXPECT(rc == 1 && strstr(what, "left alone") && strstr(what, "WinDivert.dll"), what);
            EXPECT(holds(g_dir, L"WinDivert.dll", "user dll", 8), "the other DLL stays");
            EXPECT(holds(g_dir, L"WinDivert64.sys", g_data[2], g_len[2]), "the new driver stays");
            break;
        }
        EXPECT((GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES) == (rc != 4), "journal removed after acting, kept otherwise");
        installed_this_ver = (uint64_t)2 << 48;
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "S3: a 2.1.0 journal for this folder is dropped, nothing touched";
    {
        HANDLE self = exe_folder("journal-v1");
        const char *what = "";
        char j[1024], d[MAX_PATH * 3];
        wchar_t real[MAX_PATH * 2], jp[MAX_PATH];
        HANDLE dh = open_dir_real(g_dir, real, MAX_PATH * 2);
        CloseHandle(dh);
        WideCharToMultiByte(CP_UTF8, 0, real, -1, d, sizeof(d), NULL, NULL);
        write_at(g_dir, L"WinDivert.dll.77.old", "older dll", 9);
        snprintf(j, sizeof(j), "TurkishDPI update journal 1\ntag v9.9.9\ndir %s\nexe TurkishDPI.exe\n"
                               "wd WinDivert.dll WinDivert.dll.77.old\nwd WinDivert64.sys -\n", d);
        CreateDirectoryW(g_stage, NULL);
        write_at(g_stage, L"journal.txt", j, strlen(j));
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 3, what);
        printf("  %s\n", what);
        EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7) && holds(g_dir, L"WinDivert64.sys", "old sys", 7) &&
               holds(g_dir, L"WinDivert.dll.77.old", "older dll", 9), "nothing touched (2.1.0's repair would delete the driver)");
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "journal dropped");
        /* the same journal naming another folder: kept for that copy */
        snprintf(j, sizeof(j), "TurkishDPI update journal 1\ntag v9.9.9\ndir C:\\elsewhere\nexe TurkishDPI.exe\n");
        write_at(g_stage, L"journal.txt", j, strlen(j));
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 4, what);
        /* a later format: not read, kept */
        snprintf(j, sizeof(j), "TurkishDPI update journal 3\nwhatever comes later\n");
        write_at(g_stage, L"journal.txt", j, strlen(j));
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 4, what);
        write_at(g_stage, L"journal.txt", "garbage\n", 8);
        EXPECT(sys_update_repair(g_stage, g_exe, &what) == 3, what);
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "garbage dropped");
        CloseHandle(self);
        rm_tree(g_dir);
    }
    /* F1 (review): a repair kept for retry must still find its aside files
     * after the cleanup that runs 20 s after start */
    g_case = "F1: retry, cleanup, retry: the old DLL comes back";
    {
        HANDLE self = exe_folder("journal-f1"), held, h, lock;
        upd_txn_t *txn = NULL;
        int busy = 0, rc;
        const char *why = "", *what = "";
        wchar_t jp[MAX_PATH], pat[MAX_PATH], from[MAX_PATH], p[MAX_PATH], dll_aside[MAX_PATH];
        WIN32_FIND_DATAW fd;
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        txn_free(txn);                                   /* killed */
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        path_join(pat, MAX_PATH, g_dir, L"TurkishDPI.exe.*.old");
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {                 /* killed before the exe step */
            path_join(from, MAX_PATH, g_dir, fd.cFileName);
            FindClose(h);
            MoveFileExW(from, g_exe, MOVEFILE_REPLACE_EXISTING);
        }
        path_join(pat, MAX_PATH, g_dir, L"WinDivert.dll.*.old");
        h = FindFirstFileW(pat, &fd);
        EXPECT(h != INVALID_HANDLE_VALUE, "old DLL aside");
        if (h != INVALID_HANDLE_VALUE) FindClose(h);
        wcscpy(dll_aside, fd.cFileName);
        lock = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        path_join(p, MAX_PATH, g_dir, L"WinDivert.dll");
        held = CreateFileW(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);   /* held, no sharing */
        EXPECT(held != INVALID_HANDLE_VALUE, "new DLL held");
        {
            DWORD t0 = GetTickCount();
            rc = sys_update_repair(g_stage, g_exe, &what);
            printf("  repair rc %d (%lu ms): %s\n", rc, (unsigned long)(GetTickCount() - t0), what);
            EXPECT(GetTickCount() - t0 < 3000, "the wait stays within the (shortened) budget");
        }
        EXPECT(rc == -1, "held: tried again later");
        EXPECT(GetFileAttributesW(jp) != INVALID_FILE_ATTRIBUTES, "journal kept for the retry");
        write_at(g_dir, L"WinDivert64.sys.12.old", "unlisted", 8);      /* not in the journal */
        write_at(g_dir, L"TurkishDPI.exe.upd-new", "tmp", 3);
        sys_update_cleanup_in(g_stage, g_exe);                           /* 20 s after start */
        EXPECT(holds(g_dir, dll_aside, "old dll", 7), "the journaled aside survives the cleanup");
        path_join(p, MAX_PATH, g_dir, L"WinDivert64.sys.12.old");
        EXPECT(GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES, "an unlisted aside is removed");
        path_join(p, MAX_PATH, g_dir, L"TurkishDPI.exe.upd-new");
        EXPECT(GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES, "an unfinished write is removed");
        CloseHandle(held);                               /* released */
        rc = sys_update_repair(g_stage, g_exe, &what);
        printf("  repair rc %d: %s\n", rc, what);
        EXPECT(rc == 2, "the rollback finishes");
        EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7) && holds(g_dir, L"WinDivert64.sys", "old sys", 7),
               "the old set is back");
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "journal removed");
        if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "F1: a journal the cleanup cannot read or that names another folder";
    {
        HANDLE self = exe_folder("journal-f1b");
        wchar_t p[MAX_PATH];
        CreateDirectoryW(g_stage, NULL);
        write_at(g_stage, L"journal.txt", "garbage\n", 8);
        write_at(g_dir, L"WinDivert.dll.5.old", "x", 1);
        write_at(g_dir, L"TurkishDPI.exe.6.old", "x", 1);
        sys_update_cleanup_in(g_stage, g_exe);
        EXPECT(holds(g_dir, L"WinDivert.dll.5.old", "x", 1) && holds(g_dir, L"TurkishDPI.exe.6.old", "x", 1),
               "unusable journal: no .old removed this run");
        {
            static const char other[] = "TurkishDPI update journal 1\ntag v9.9.9\ndir C:\\elsewhere\nexe TurkishDPI.exe\n";
            write_at(g_stage, L"journal.txt", other, sizeof(other) - 1);
        }
        sys_update_cleanup_in(g_stage, g_exe);
        path_join(p, MAX_PATH, g_dir, L"WinDivert.dll.5.old");
        EXPECT(GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES, "another folder's journal: removed");
        sys_update_unstage(g_stage);
        CloseHandle(self);
        rm_tree(g_dir);
    }
    /* F2 (review): an added WinDivert file goes aside when it is exactly the
     * file the update wrote */
    g_case = "F2: rollback moves the added driver aside";
    for (int k = 0; k < 2; k++) {
        HANDLE self = exe_folder("journal-f2"), h;
        upd_txn_t *txn = NULL;
        int busy = 0, rc;
        const char *why = "", *what = "";
        wchar_t p[MAX_PATH], pat[MAX_PATH], from[MAX_PATH];
        WIN32_FIND_DATAW fd;
        path_join(p, MAX_PATH, g_dir, L"WinDivert64.sys");
        CloseHandle(self);
        DeleteFileW(p);                                  /* the folder lacks it: ADD */
        self = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        txn_free(txn);
        path_join(pat, MAX_PATH, g_dir, L"TurkishDPI.exe.*.old");
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            path_join(from, MAX_PATH, g_dir, fd.cFileName);
            FindClose(h);
            MoveFileExW(from, g_exe, MOVEFILE_REPLACE_EXISTING);
        }
        if (k == 1) write_at(g_dir, L"WinDivert64.sys", g_data[2], g_len[2]);   /* same bytes, another file */
        h = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        rc = sys_update_repair(g_stage, g_exe, &what);
        printf("  repair rc %d: %s\n", rc, what);
        EXPECT(rc == 2, what);
        EXPECT(holds(g_dir, L"WinDivert.dll", "old dll", 7), "the old DLL back");
        if (k == 0) {
            EXPECT(GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES, "the added driver is gone from its name");
            EXPECT(strstr(what, "1 added one(s) moved aside") != NULL, what);
            path_join(pat, MAX_PATH, g_dir, L"WinDivert64.sys.*.old");
            {
                HANDLE f2 = FindFirstFileW(pat, &fd);
                EXPECT(f2 != INVALID_HANDLE_VALUE, "... moved aside, not deleted");
                if (f2 != INVALID_HANDLE_VALUE) FindClose(f2);
            }
        } else {
            EXPECT(holds(g_dir, L"WinDivert64.sys", g_data[2], g_len[2]), "another file with the same bytes stays");
            EXPECT(strstr(what, "left alone") != NULL, what);
        }
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "commit and rollback close the journal";
    for (int rb = 0; rb < 2; rb++) {
        HANDLE self = exe_folder(rb ? "journal-rb" : "journal-commit"), back = INVALID_HANDLE_VALUE;
        upd_txn_t *txn = NULL;
        int busy = 0;
        const char *why = "";
        wchar_t jp[MAX_PATH];
        EXPECT(stage("v9.9.9"), "staged");
        EXPECT(sys_update_install_staged(g_stage, (void **)&self, g_exe, &txn, &busy, &why) == 1, why);
        if (rb) { EXPECT(sys_update_rollback(txn, (void **)&back, &why) == 1, why); if (back != INVALID_HANDLE_VALUE) CloseHandle(back); }
        else sys_update_commit(txn);
        path_join(jp, MAX_PATH, g_stage, L"journal.txt");
        EXPECT(GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES, "no journal after the end of the transaction");
        sys_update_unstage(g_stage);
        rm_tree(g_dir);
    }
    g_case = "no stage write after stop";
    {
        const char *why = "";
        EXPECT(stage_write(g_stage, "v9.9.9", g_data, g_len, &why) == 1, "writes before");
        sys_update_stage_stop();
        EXPECT(!stage_write(g_stage, "v9.9.9", g_data, g_len, &why) && strstr(why, "stopped"), "refused after");
        InterlockedExchange(&g_stage_stopped, 0);
    }

    /* ---- recovery after -2 ---- */
    g_case = "recover: the exe's name is empty";
    {
        HANDLE self = exe_folder("app3"), lock = INVALID_HANDLE_VALUE;
        wchar_t aside[MAX_PATH];
        const char *why = "";
        EXPECT(stage("v9.9.9"), "staged");
        CloseHandle(self);
        path_join(aside, MAX_PATH, g_dir, L"TurkishDPI.exe.5.old");
        MoveFileExW(g_exe, aside, 0);                  /* where -2 leaves the old exe */
        EXPECT(sys_update_recover(g_stage, g_exe, (void **)&lock, &why) == 1, why);
        EXPECT(holds(g_dir, L"TurkishDPI.exe", g_pe, g_pe_len), "the staged exe is in place");
        EXPECT(holds(g_dir, L"WinDivert64.sys", g_data[2], g_len[2]), "and the staged driver");
        {
            HANDLE w = CreateFileW(g_exe, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   NULL, OPEN_EXISTING, 0, NULL);
            EXPECT(lock != INVALID_HANDLE_VALUE && w == INVALID_HANDLE_VALUE, "locked against writes");
            if (w != INVALID_HANDLE_VALUE) CloseHandle(w);
        }
        if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
        rm_tree(g_dir);
    }
    g_case = "recover: over a squatter";
    {
        HANDLE self = exe_folder("app4"), lock = INVALID_HANDLE_VALUE;
        const char *why = "";
        CloseHandle(self);
        write_at(g_dir, L"TurkishDPI.exe", "squatter", 8);
        EXPECT(sys_update_recover(g_stage, g_exe, (void **)&lock, &why) == 1, why);
        EXPECT(holds(g_dir, L"TurkishDPI.exe", g_pe, g_pe_len), "the staged exe replaced the squatter");
        if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
        rm_tree(g_dir);
    }
    g_case = "recover: the name held without delete sharing";
    {
        HANDLE self = exe_folder("app5"), lock = INVALID_HANDLE_VALUE, held;
        const char *why = "";
        CloseHandle(self);
        held = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        EXPECT(sys_update_recover(g_stage, g_exe, (void **)&lock, &why) == 0 && lock == INVALID_HANDLE_VALUE,
               "impossible: reported");
        EXPECT(holds(g_dir, L"TurkishDPI.exe", "MZ running exe", 14), "the held file untouched");
        CloseHandle(held);
        rm_tree(g_dir);
    }

    rm_tree(g_root);
    g_case = "";
    printf("upd_stage_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
