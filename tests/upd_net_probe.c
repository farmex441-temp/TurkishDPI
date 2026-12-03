/*
 * TurkishDPI: manual check of stage 1 against the PUBLISHED release (not in
 * the unit-test list: it needs the network). No elevation, nothing
 * installed anywhere real: it asks GitHub for the latest release, downloads
 * that release's SHA256SUMS.txt and package with the app's own code
 * (http_get, redirects, deadlines), verifies and stages it into
 * "upd_net_probe\update" under the current directory, reads the stage back,
 * installs it from the stage into "upd_net_probe\app" (a dummy running exe
 * there), rolls back, installs again and commits. 1 API request + 2
 * downloads per run.
 *
 *   x86_64-w64-mingw32-gcc -DUPD_TEST -Isrc/app -Isrc/engine -Itests tests/upd_net_probe.c src/app/updpkg.c \
 *       src/app/updplan.c src/app/sysdll.c -ladvapi32 -lshell32 -lole32 -luuid -lws2_32 -o upd_net_probe.exe
 *   upd_net_probe.exe [tag]       (default: the latest release)
 */
#include "system.c"
#include <wincrypt.h>

int probe_tcp_connect_ms(unsigned long ip, unsigned short port, DWORD timeout_ms) {
    (void)ip; (void)port; (void)timeout_ms;
    return -2;
}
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
static int stub_secure(const wchar_t *dir, int users_read) {
    (void)users_read;
    CreateDirectoryW(dir, NULL);
    return GetFileAttributesW(dir) != INVALID_FILE_ATTRIBUTES;
}

int main(int argc, char **argv) {
    wchar_t root[MAX_PATH], stage[MAX_PATH], app[MAX_PATH], exe[MAX_PATH], tag[32] = L"", got[32];
    const char *why = "";
    upd_txn_t *txn = NULL;
    HANDLE self;
    int r, busy = 0, fails = 0;
    DWORD t0;
    if (!sysdll_init()) { printf("sysdll_init failed\n"); return 2; }
    GetCurrentDirectoryW(MAX_PATH - 40, root);
    wcscat(root, L"\\upd_net_probe");
    CreateDirectoryW(root, NULL);
    path_join(stage, MAX_PATH, root, L"update");
    path_join(app, MAX_PATH, root, L"app");
    stage_secure = stub_secure;
    installed_this_ver = (uint64_t)1 << 48;           /* "this build" is 1.0.0: any release is newer */

    if (argc > 1) {
        MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, tag, 32);
    } else {
        r = sys_check_update(tag, 32);
        printf("sys_check_update: %d (%ls) - 1 newer than this build " TURKISHDPI_VERSION_A ", 0 up to date\n", r, tag);
        if (r < 0) return 1;
        if (r == 0) wcscpy(tag, L"v" TURKISHDPI_VERSION_W);   /* the latest is this version's tag */
    }
    t0 = GetTickCount();
    r = sys_update_stage(tag, stage, &why);
    printf("sys_update_stage(%ls): %d (%s) in %lu ms\n", tag, r, why, (unsigned long)(GetTickCount() - t0));
    if (!r) return 1;
    r = sys_update_staged(stage, got, 32);
    printf("sys_update_staged: %d (%ls)\n", r, got);
    fails += !(r == 1 && !wcscmp(got, tag));
    {   /* after a "restart": the manifest on disk alone */
        stage_mem_set(NULL);
        r = sys_update_staged(stage, got, 32);
        printf("sys_update_staged after a restart: %d (%ls)\n", r, got);
        fails += !(r == 1 && !wcscmp(got, tag));
    }

    /* install into a dummy app folder (old WinDivert files that differ) */
    CreateDirectoryW(app, NULL);
    path_join(exe, MAX_PATH, app, L"TurkishDPI.exe");
    {
        static const char *names[] = { "TurkishDPI.exe", "WinDivert.dll", "WinDivert64.sys" };
        for (int i = 0; i < 3; i++) {
            wchar_t p[MAX_PATH], w[32];
            DWORD n;
            HANDLE h;
            MultiByteToWideChar(CP_UTF8, 0, names[i], -1, w, 32);
            path_join(p, MAX_PATH, app, w);
            h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            WriteFile(h, "old", 3, &n, NULL);
            CloseHandle(h);
        }
    }
    for (int round = 0; round < 2; round++) {
        self = CreateFileW(exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        r = sys_update_install_staged(stage, (void **)&self, exe, &txn, &busy, &why);
        printf("install_staged (round %d): %d busy %d (%s)\n", round, r, busy, why);
        if (r != 1) { fails++; break; }
        if (round == 0) {
            HANDLE back = INVALID_HANDLE_VALUE;
            r = sys_update_rollback(txn, (void **)&back, &why);
            printf("rollback: %d (%s)\n", r, why);
            fails += r != 1;
            if (back != INVALID_HANDLE_VALUE) CloseHandle(back);
            sys_update_cleanup(exe);
        } else {
            sys_update_commit(txn);
            sys_update_cleanup(exe);
            printf("committed\n");
        }
    }
    {
        unsigned char *a = NULL, *b = NULL, ha[32], hb[32];
        size_t al = 0, bl = 0;
        wchar_t sreal[MAX_PATH * 2], areal[MAX_PATH * 2];
        HANDLE d1 = open_dir_real(stage, sreal, MAX_PATH * 2), d2 = open_dir_real(app, areal, MAX_PATH * 2);
        int same = read_plain(sreal, L"TurkishDPI.exe", UPD_MAX_ENTRY, &a, &al) &&
                   read_plain(areal, L"TurkishDPI.exe", UPD_MAX_ENTRY, &b, &bl) && al == bl &&
                   sha256_mem(a, al, ha) && sha256_mem(b, bl, hb) && !memcmp(ha, hb, 32);
        printf("installed exe == staged exe: %d (%lu bytes, version %llx)\n", same, (unsigned long)bl,
               b ? (unsigned long long)upd_pe_file_version(b, bl) : 0ull);
        fails += !same;
        free(a); free(b);
        CloseHandle(d1); CloseHandle(d2);
    }
    printf(fails ? "upd_net_probe: %d FAILED\n" : "upd_net_probe: ok\n", fails);
    return fails != 0;
}
