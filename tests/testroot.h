/*
 * Shared by upd_stage_test.c and upd_swap_test.c: the scratch folder of an
 * updater test.
 *
 *  - The folder is created with an explicit protected DACL (SYSTEM, the
 *    Administrators and the current user: full control, inherited), so the
 *    test works the same wherever the checkout lives. The updater gives the
 *    files it writes a DACL without DELETE for the user, so deleting them
 *    depends on FILE_DELETE_CHILD on the parent folder; in a folder where
 *    Users only have Modify (a checkout on D:\) the inherited rights do not
 *    include it and a test could neither replace nor remove those files.
 *  - The test works in a sub-folder whose name has spaces and letters outside
 *    code page 1252 (dotless i, s and g with a cedilla/breve, dotted capital
 *    I), created through the wide API, so the product's path handling is
 *    exercised with such a path on every run, wherever the checkout is
 *    (an ASCII-only CI runner included).
 */
#ifndef TESTROOT_H
#define TESTROOT_H

#include <windows.h>
#include <sddl.h>
#include <stdio.h>
#include <wchar.h>

static wchar_t g_testroot_parent[MAX_PATH];

/* cwd\base\<non-ASCII name> into out (MAX_PATH wide chars); rm(path) removes a tree.
 * Returns 1 on success. */
static int test_root_make(wchar_t *out, const wchar_t *base, void (*rm)(const wchar_t *)) {
    static const wchar_t SUB[] = L"T\u00fcrk\u00e7e klas\u00f6r \u0131\u015f\u011f\u0130";
    HANDLE tok = NULL;
    DWORD need = 0, n;
    TOKEN_USER *tu = NULL;
    wchar_t *sid = NULL, sddl[256];
    SECURITY_ATTRIBUTES sa;
    int ok = 0;
    n = GetCurrentDirectoryW(MAX_PATH, g_testroot_parent);
    if (!n || n + wcslen(base) + wcslen(SUB) + 80 >= MAX_PATH) return 0;
    wcscat(g_testroot_parent, L"\\");
    wcscat(g_testroot_parent, base);
    rm(g_testroot_parent);
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return 0;
    GetTokenInformation(tok, TokenUser, NULL, 0, &need);
    tu = (TOKEN_USER *)malloc(need ? need : 1);
    if (tu && GetTokenInformation(tok, TokenUser, tu, need, &need) && ConvertSidToStringSidW(tu->User.Sid, &sid)) {
        _snwprintf(sddl, 256, L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;%ls)", sid);
        sddl[255] = 0;
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = FALSE;
        sa.lpSecurityDescriptor = NULL;
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sa.lpSecurityDescriptor, NULL)) {
            ok = CreateDirectoryW(g_testroot_parent, &sa) != 0;
            LocalFree(sa.lpSecurityDescriptor);
        }
        LocalFree(sid);
    }
    free(tu);
    CloseHandle(tok);
    if (!ok) return 0;
    wcscpy(out, g_testroot_parent);
    wcscat(out, L"\\");
    wcscat(out, SUB);
    return CreateDirectoryW(out, NULL) != 0;
}

static void test_root_free(void (*rm)(const wchar_t *)) { rm(g_testroot_parent); }

#endif
