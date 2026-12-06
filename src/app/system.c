/*
 * TurkishDPI - checks of the rest of the system (ideas from Shroudly's
 * autopilot): other bypass tools fighting over the same connections, a system
 * proxy left pointing at a program that is gone, update availability, and a
 * clean uninstall.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <tlhelp32.h>
#define INTERNET_OPTION_REFRESH 37
#define INTERNET_OPTION_SETTINGS_CHANGED 39
#include <shellapi.h>
#include <aclapi.h>
#include <sddl.h>
#include <shlobj.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include "syslib.h"
#include "sysdll.h"
#include "app.h"
#include "system.h"
#include "probe.h"
#include "updpkg.h"
#include "updplan.h"
#include "version.h"

/* ---------- other bypass / VPN tools ---------- */
static const struct { const wchar_t *exe, *name; } RIVALS[] = {
    { L"goodbyedpi.exe",          L"GoodbyeDPI" },
    { L"winws.exe",               L"zapret (winws)" },
    { L"ciadpi.exe",              L"ByeDPI" },
    { L"byedpi.exe",              L"ByeDPI" },
    { L"spoofdpi.exe",            L"SpoofDPI" },
    { L"Shroudly.exe",            L"Shroudly" },
    { L"shroudly-core.exe",       L"Shroudly" },
    { L"shroudly-core-adv.exe",   L"Shroudly" },
    { L"SplitWire.exe",           L"SplitWire" },
    { L"warp-svc.exe",            L"Cloudflare WARP" },
    { L"Cloudflare WARP.exe",     L"Cloudflare WARP" },
    { L"psiphon3.exe",            L"Psiphon" },
    { L"v2rayN.exe",              L"v2rayN" },
    { L"xray.exe",                L"Xray" },
    { L"sing-box.exe",            L"sing-box" },
    { L"Hiddify.exe",             L"Hiddify" },
};

int sys_find_rival(wchar_t *name_out, size_t cap) {
    PROCESSENTRY32W pe;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    int found = 0;
    if (snap == INVALID_HANDLE_VALUE) return 0;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            for (size_t i = 0; i < sizeof(RIVALS) / sizeof(RIVALS[0]) && !found; i++) {
                if (!_wcsicmp(pe.szExeFile, RIVALS[i].exe)) {
                    wcsncpy(name_out, RIVALS[i].name, cap - 1);
                    name_out[cap - 1] = 0;
                    found = 1;
                }
            }
        } while (!found && Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

/* ---------- system proxy pointing at nothing ---------- */
static const wchar_t *INET_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings";

static int port_listening(const char *host, unsigned short port) {
    struct in_addr a;
    int ms;
    if (inet_pton(AF_INET, host, &a) != 1) return 1;   /* cannot tell: assume fine */
    ms = probe_tcp_connect_ms(a.s_addr, port, 400);
    return ms >= 0 || ms == -2;                        /* no socket: assume fine */
}

/* 1 if the user's manual proxy points at this computer and nothing listens there. */
int sys_proxy_broken(void) {
    HKEY k;
    DWORD enable = 0, sz = sizeof(enable);
    wchar_t server[512];
    DWORD ssz = sizeof(server);
    int broken = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, INET_KEY, 0, KEY_READ, &k) != ERROR_SUCCESS) return 0;
    if (RegQueryValueExW(k, L"ProxyEnable", NULL, NULL, (BYTE *)&enable, &sz) == ERROR_SUCCESS &&
        enable &&
        RegQueryValueExW(k, L"ProxyServer", NULL, NULL, (BYTE *)server, &ssz) == ERROR_SUCCESS) {
        /* forms: "127.0.0.1:1080", "http=127.0.0.1:8080;https=...", "localhost:10808" */
        wchar_t *p = server, *hostp, *colon;
        server[511] = 0;
        if ((hostp = wcsstr(p, L"https=")) != NULL) p = hostp + 6;
        else if ((hostp = wcschr(p, L'=')) != NULL) p = hostp + 1;
        if (!_wcsnicmp(p, L"127.0.0.1:", 10) || !_wcsnicmp(p, L"localhost:", 10)) {
            colon = wcschr(p, L':');
            if (colon) {
                int port = _wtoi(colon + 1);
                if (port > 0 && port < 65536 && !port_listening("127.0.0.1", (unsigned short)port))
                    broken = 1;
            }
        }
    }
    RegCloseKey(k);
    return broken;
}

int sys_proxy_repair(void) {
    HKEY k;
    DWORD zero = 0;
    typedef BOOL (WINAPI *set_opt_fn)(HINTERNET, DWORD, LPVOID, DWORD);
    HMODULE wi;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, INET_KEY, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return 0;
    RegSetValueExW(k, L"ProxyEnable", 0, REG_DWORD, (const BYTE *)&zero, sizeof(zero));
    RegCloseKey(k);
    /* Tell running programs the settings changed (address is kept for the user). */
    wi = load_system_dll(L"wininet.dll");
    if (wi) {
        set_opt_fn f = (set_opt_fn)(void *)GetProcAddress(wi, "InternetSetOptionW");
        if (f) {
            f(NULL, INTERNET_OPTION_SETTINGS_CHANGED, NULL, 0);
            f(NULL, INTERNET_OPTION_REFRESH, NULL, 0);
        }
    }
    return 1;
}

/* ---------- updates ---------- */
/* This build's version packed like a Windows file version (build 0). */
static unsigned long long own_version(void) {
    return (unsigned long long)TURKISHDPI_VER_MAJOR << 48 | (unsigned long long)TURKISHDPI_VER_MINOR << 32 |
           (unsigned long long)TURKISHDPI_VER_PATCH << 16;
}

/* 1 if tag is a strict "vX.Y.Z" (upd_tag_parse) newer than this build. */
static int version_newer(const char *tag) {
    uint64_t v;
    return upd_tag_parse(tag, &v) && v > own_version();
}

int sys_check_update(wchar_t *tag_out, size_t cap) {
    HINTERNET s, c = NULL, r = NULL;
    char buf[8192];
    DWORD total = 0, n;
    int found = -1;                  /* no answer with a tag_name: failed */
    if (cap) tag_out[0] = 0;
    s = WinHttpOpen(L"TurkishDPI/" TURKISHDPI_VERSION_W, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return -1;
    sysdll_winhttp_tls(s);
    WinHttpSetTimeouts(s, 8000, 8000, 8000, 8000);
    c = WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (c) r = WinHttpOpenRequest(c, L"GET", TURKISHDPI_RELEASE_API, NULL, WINHTTP_NO_REFERER,
                                  WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", (DWORD)-1L,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(r, NULL)) {
        while (total < sizeof(buf) - 1 && WinHttpReadData(r, buf + total, sizeof(buf) - 1 - total, &n) && n)
            total += n;
        buf[total] = 0;
        {
            char *t = strstr(buf, "\"tag_name\"");
            if (t && (t = strchr(t + 10, '"')) != NULL) {
                char tag[32];
                int i = 0;
                t++;
                while (*t && *t != '"' && i < 31) tag[i++] = *t++;
                tag[i] = 0;
                found = 0;           /* an answer: up to date unless newer */
                if (upd_tag_ok(tag) && version_newer(tag) && cap &&
                    MultiByteToWideChar(CP_UTF8, 0, tag, -1, tag_out, (int)cap) > 0)
                    found = 1;
            }
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return found;
}

/* ---------- folder security ---------- */
/*
 * Threat: TurkishDPI runs elevated, so every folder it writes to or deletes
 * from must be one that no ordinary process can influence - including
 * processes of the same user (they run with the same user SID, so "owned by
 * the current user" is NOT trusted). Only BUILTIN\Administrators and SYSTEM
 * count as trusted owners. All checks and deletions work on open handles
 * whose real location is verified (GetFinalPathNameByHandle), so a junction
 * or symlink swapped in at the last moment cannot redirect them.
 */
static PSID new_admins_sid(void) {
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID sid = NULL;
    if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, &sid))
        return NULL;
    return sid;
}

static int owner_is_trusted(PSID owner) {
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID admins = new_admins_sid(), system = NULL;
    int ok = 0;
    if (owner && admins) ok |= EqualSid(owner, admins);
    if (owner && AllocateAndInitializeSid(&nt, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &system)) {
        ok |= EqualSid(owner, system);
        FreeSid(system);
    }
    if (admins) FreeSid(admins);
    return ok;
}

/* Everything this process creates is owned by Administrators, whatever the
 * "default owner for objects created by administrators" policy says. */
int sys_set_default_owner(void) {
    HANDLE tok;
    TOKEN_OWNER o;
    int ok = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_DEFAULT | TOKEN_QUERY, &tok)) return 0;
    o.Owner = new_admins_sid();
    if (o.Owner) {
        ok = SetTokenInformation(tok, TokenOwner, &o, sizeof(o)) != 0;
        FreeSid(o.Owner);
    }
    CloseHandle(tok);
    return ok;
}

/*
 * Bounded wide formatting that fails unless the whole result fits with its
 * terminator. _snwprintf/_vsnwprintf (msvcrt and ucrt) return count without
 * terminating when the output is exactly count characters, and -1 when it is
 * longer; a C99-style implementation returns the full length. "n >= 0 &&
 * n < cap" is right for all three, so a name is never silently cut short.
 */
static int wfmt(wchar_t *out, size_t cap, const wchar_t *fmt, ...) {
    va_list ap;
    int n;
    if (!cap) return 0;
    va_start(ap, fmt);
    n = _vsnwprintf(out, cap, fmt, ap);
    va_end(ap);
    out[cap - 1] = 0;
    if (n < 0 || (size_t)n >= cap) { out[0] = 0; return 0; }
    return 1;
}

/* dir\name into out[cap]; 0 (and an empty out) when it does not fit. */
static int path_join(wchar_t *out, size_t cap, const wchar_t *dir, const wchar_t *name) {
    return wfmt(out, cap, L"%ls\\%ls", dir, name);
}

/* Real path of an open handle ("\\?\" prefix removed). */
static int final_path(HANDLE h, wchar_t *out, DWORD cap) {
    DWORD n = GetFinalPathNameByHandleW(h, out, cap, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n == 0 || n >= cap) return 0;
    if (!wcsncmp(out, L"\\\\?\\UNC\\", 8)) return 0;          /* never a network path */
    if (!wcsncmp(out, L"\\\\?\\", 4)) memmove(out, out + 4, (wcslen(out + 4) + 1) * sizeof(wchar_t));
    return 1;
}

/* 1 if p is root itself (allow_equal) or something inside it. */
static int path_within(const wchar_t *p, const wchar_t *root, int allow_equal) {
    size_t n = wcslen(root);
    if (_wcsnicmp(p, root, n) != 0) return 0;
    return p[n] == L'\\' || (allow_equal && p[n] == 0);
}

static HANDLE open_entry(const wchar_t *path, DWORD access) {
    return CreateFileW(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

/*
 * Deletes exactly the object at path - a link itself, never what it points
 * to - after checking that its real location is root or inside root.
 * Returns 1 when it is gone (or was never there).
 */
static int delete_object(const wchar_t *path, const wchar_t *root, int allow_equal) {
    wchar_t real[MAX_PATH * 2];
    FILE_DISPOSITION_INFO di;
    int ok = 0;
    HANDLE h = open_entry(path, DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES);
    /* a file whose DACL grants DELETE only through the folder (FILE_DELETE_
     * CHILD) but not FILE_WRITE_ATTRIBUTES: delete it without clearing the
     * read-only attribute (which only that right would allow) */
    if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED)
        h = open_entry(path, DELETE | FILE_READ_ATTRIBUTES);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
    }
    if (final_path(h, real, MAX_PATH * 2) && path_within(real, root, allow_equal)) {
        FILE_BASIC_INFO bi;
        int cleared = 0;
        if (GetFileInformationByHandleEx(h, FileBasicInfo, &bi, sizeof(bi)) &&
            (bi.FileAttributes & FILE_ATTRIBUTE_READONLY)) {
            bi.FileAttributes &= ~(DWORD)FILE_ATTRIBUTE_READONLY;
            cleared = SetFileInformationByHandle(h, FileBasicInfo, &bi, sizeof(bi)) != 0;
        }
        di.DeleteFile = TRUE;
        ok = SetFileInformationByHandle(h, FileDispositionInfo, &di, sizeof(di)) != 0;
        if (!ok && cleared) {   /* not deleted after all: leave the file as it was */
            bi.FileAttributes |= FILE_ATTRIBUTE_READONLY;
            SetFileInformationByHandle(h, FileBasicInfo, &bi, sizeof(bi));
        }
    }
    CloseHandle(h);
    return ok;
}

/*
 * Deletes dir and everything in it, never leaving root. delay_ok: a file in
 * use (the running exe) is moved aside and deleted at the next reboot - only
 * allowed in admin-only folders, where nobody can swap the path meanwhile.
 * Returns 1 when everything is gone or scheduled.
 */
static int delete_tree_in(const wchar_t *dir, const wchar_t *root, int delay_ok) {
    wchar_t pat[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    int ok = 1, pending = 0;
    if (!path_join(pat, MAX_PATH, dir, L"*")) return 0;
    f = FindFirstFileW(pat, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (!path_join(path, MAX_PATH, dir, fd.cFileName)) { ok = 0; continue; }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                ok &= delete_object(path, root, 0);         /* the link, never its target */
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                ok &= delete_tree_in(path, root, delay_ok);
            } else if (!delete_object(path, root, 0)) {
                wchar_t aside[MAX_PATH];
                if (!delay_ok) { ok = 0; continue; }
                /* in use: rename, then delete the renamed file at reboot (a
                 * reinstall under the original name survives the reboot) */
                if (wfmt(aside, MAX_PATH, L"%ls.%lu.del", path, GetTickCount()) &&
                    MoveFileExW(path, aside, 0) && MoveFileExW(aside, NULL, MOVEFILE_DELAY_UNTIL_REBOOT))
                    pending = 1;
                else
                    ok = 0;
            }
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    if (!delete_object(dir, root, 1)) {
        /* still holds a file scheduled for deletion: the folder goes at the
         * same reboot - only if it is empty then */
        if (delay_ok && pending) MoveFileExW(dir, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
        else ok = 0;
    }
    return ok;
}

/* Owner of an entry (opened without following links); 1 trusted, 0 not, -1 unknown. */
static int entry_trusted(const wchar_t *path) {
    PSID owner = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    int r = -1;
    HANDLE h = open_entry(path, READ_CONTROL | FILE_READ_ATTRIBUTES);
    if (h == INVALID_HANDLE_VALUE) return -1;
    if (GetSecurityInfo(h, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, NULL, NULL, NULL, &sd)
        == ERROR_SUCCESS) {
        r = owner_is_trusted(owner);
        LocalFree(sd);
    }
    CloseHandle(h);
    return r;
}

static int open_dir_checked(const wchar_t *dir, HANDLE *out, PSID *owner_trusted_flag_dummy) {
    (void)owner_trusted_flag_dummy;
    *out = CreateFileW(dir, READ_CONTROL | WRITE_DAC | WRITE_OWNER | FILE_READ_ATTRIBUTES,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (*out == INVALID_HANDLE_VALUE) return 0;
    {
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(*out, &info) ||
            !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            CloseHandle(*out);
            *out = INVALID_HANDLE_VALUE;
            return 0;
        }
    }
    return 1;
}

static int handle_owner_trusted(HANDLE h) {
    PSID owner = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    int r = 0;
    if (GetSecurityInfo(h, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, NULL, NULL, NULL, &sd)
        == ERROR_SUCCESS) {
        r = owner_is_trusted(owner);
        LocalFree(sd);
    }
    return r;
}

/*
 * Creates/locks a folder for this elevated process: owner Administrators,
 * protected DACL with SYSTEM + Administrators full control, Users
 * read/execute only when users_read (the Program Files copy must be runnable;
 * the data folder holds network history and is admin-only), and an Owner
 * Rights entry so an owner gets no implicit right to change permissions.
 *
 * A folder somebody else created first may still be open in their process
 * with rights they got before it was locked: it is moved aside and a fresh
 * one is created. Entries inside that are not owned by Administrators/SYSTEM
 * are removed (handle-checked); if anything cannot be verified or removed the
 * folder is reported unsafe (0) and the caller must not use it.
 */
int sys_secure_dir(const wchar_t *dir, int users_read) {
    static const wchar_t *SDDL_USERS =
        L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)(A;OICI;0x1200a9;;;OW)";
    static const wchar_t *SDDL_ADMIN =
        L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;OW)";
    PSECURITY_DESCRIPTOR sd = NULL;
    PACL dacl = NULL;
    BOOL present = FALSE, def = FALSE;
    PSID admins = NULL;
    HANDLE h;
    wchar_t root[MAX_PATH * 2];
    int ok = 0;

    CreateDirectoryW(dir, NULL);
    if (!open_dir_checked(dir, &h, NULL)) return 0;
    if (!handle_owner_trusted(h)) {
        wchar_t aside[MAX_PATH];
        CloseHandle(h);
        /* fails while the other process holds it open without delete sharing */
        if (!wfmt(aside, MAX_PATH, L"%ls.untrusted-%lu", dir, GetTickCount()) || !MoveFileExW(dir, aside, 0))
            return 0;
        if (!CreateDirectoryW(dir, NULL)) return 0;
        if (!open_dir_checked(dir, &h, NULL)) return 0;
        if (!handle_owner_trusted(h)) { CloseHandle(h); return 0; }
    }
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(users_read ? SDDL_USERS : SDDL_ADMIN,
                                                             SDDL_REVISION_1, &sd, NULL) &&
        GetSecurityDescriptorDacl(sd, &present, &dacl, &def) && (admins = new_admins_sid()) != NULL) {
        ok = SetSecurityInfo(h, SE_FILE_OBJECT,
                             OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION |
                             PROTECTED_DACL_SECURITY_INFORMATION,
                             admins, NULL, dacl, NULL) == ERROR_SUCCESS;
    }
    if (admins) FreeSid(admins);
    if (sd) LocalFree(sd);
    if (ok) ok = final_path(h, root, MAX_PATH * 2);
    CloseHandle(h);
    if (!ok) return 0;

    {
        wchar_t pat[MAX_PATH], path[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE f;
        PACL empty = NULL;
        BYTE acl_buf[64];
        if (InitializeAcl((PACL)acl_buf, sizeof(acl_buf), ACL_REVISION)) empty = (PACL)acl_buf;
        if (!path_join(pat, MAX_PATH, root, L"*")) return 0;
        f = FindFirstFileW(pat, &fd);
        if (f != INVALID_HANDLE_VALUE) {
            do {
                int t;
                if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                if (!path_join(path, MAX_PATH, root, fd.cFileName)) { ok = 0; continue; }
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                    if (!delete_object(path, root, 0)) ok = 0;
                    continue;
                }
                t = entry_trusted(path);
                if (t == 1) {
                    /* ours: make it inherit the folder's (new) permissions */
                    if (empty)
                        SetNamedSecurityInfoW(path, SE_FILE_OBJECT,
                                              DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                                              NULL, NULL, empty, NULL);
                    continue;
                }
                /* someone else's (or unreadable): remove, never trust it */
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    wchar_t sub[MAX_PATH * 2];
                    HANDLE sh = open_entry(path, FILE_READ_ATTRIBUTES);
                    int inside = 0;
                    if (sh != INVALID_HANDLE_VALUE) {
                        inside = final_path(sh, sub, MAX_PATH * 2) && path_within(sub, root, 0);
                        CloseHandle(sh);
                    }
                    if (!inside || !delete_tree_in(path, sub, 0)) ok = 0;
                } else if (!delete_object(path, root, 0)) {
                    ok = 0;
                }
            } while (FindNextFileW(f, &fd));
            FindClose(f);
        }
    }
    return ok;
}

/* ---------- protected install folder (autostart runs from there) ---------- */
int sys_install_dir(wchar_t *out, size_t cap) {
    wchar_t *pf = NULL;
    int ok = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_ProgramFiles, 0, NULL, &pf))) {
        ok = path_join(out, cap, pf, L"TurkishDPI");
        CoTaskMemFree(pf);
    }
    return ok;
}

/* 1 if both open files have identical contents (a read error counts as different). */
static int same_contents(HANDLE fa, HANDLE fb) {
    static unsigned char ba[65536], bb[65536];   /* controller thread only */
    LARGE_INTEGER sa, sb, zero;
    DWORD ra, rb;
    zero.QuadPart = 0;
    if (!GetFileSizeEx(fa, &sa) || !GetFileSizeEx(fb, &sb) || sa.QuadPart != sb.QuadPart) return 0;
    if (!SetFilePointerEx(fa, zero, NULL, FILE_BEGIN) || !SetFilePointerEx(fb, zero, NULL, FILE_BEGIN))
        return 0;
    for (;;) {
        if (!ReadFile(fa, ba, sizeof(ba), &ra, NULL) || !ReadFile(fb, bb, sizeof(bb), &rb, NULL))
            return 0;
        if (ra != rb || memcmp(ba, bb, ra) != 0) return 0;
        if (!ra) return 1;
    }
}

/* Writes the whole contents of an open file to dst (via dst.new, swapped in). */
static int copy_from_handle(HANDLE src, const wchar_t *dst) {
    static unsigned char buf[65536];
    wchar_t tmp[MAX_PATH];
    LARGE_INTEGER zero;
    HANDLE out;
    DWORD r, w;
    int ok = 1;
    zero.QuadPart = 0;
    if (!SetFilePointerEx(src, zero, NULL, FILE_BEGIN)) return 0;
    if (!wfmt(tmp, MAX_PATH, L"%ls.new", dst)) return 0;
    out = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE) return 0;
    while (ok) {
        if (!ReadFile(src, buf, sizeof(buf), &r, NULL)) { ok = 0; break; }
        if (!r) break;
        ok = WriteFile(out, buf, r, &w, NULL) && w == r;
    }
    ok = ok && FlushFileBuffers(out);
    CloseHandle(out);
    if (ok && MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 1;
    DeleteFileW(tmp);
    return 0;
}

/* Copies src (an open file) to dst unless dst already holds the same bytes. */
static int install_one(HANDLE src, const wchar_t *dst) {
    HANDLE cur = CreateFileW(dst, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    int same = 0;
    if (cur != INVALID_HANDLE_VALUE) {
        same = same_contents(src, cur);
        CloseHandle(cur);
    }
    return same || copy_from_handle(src, dst);   /* a loaded driver file cannot be replaced */
}

/* File version of an open PE file from its VERSIONINFO resource (major<<48 |
 * minor<<32 | patch<<16 | build), read through the handle with the parser
 * the updater uses (updpkg.c); 0 when it has none or cannot be read. */
static unsigned long long handle_pe_version(HANDLE f) {
    LARGE_INTEGER size, zero;
    unsigned char *buf;
    DWORD got = 0;
    unsigned long long v = 0;
    zero.QuadPart = 0;
    if (!GetFileSizeEx(f, &size) || size.QuadPart <= 0 || size.QuadPart > 64 * 1024 * 1024) return 0;
    if (!SetFilePointerEx(f, zero, NULL, FILE_BEGIN)) return 0;
    buf = (unsigned char *)malloc((size_t)size.QuadPart);
    if (!buf) return 0;
    if (ReadFile(f, buf, (DWORD)size.QuadPart, &got, NULL) && got == (DWORD)size.QuadPart)
        v = upd_pe_file_version(buf, got);
    free(buf);
    SetFilePointerEx(f, zero, NULL, FILE_BEGIN);
    return v;
}

/* src/engine/windivert_dyn.c */
int windivert_file_pinned(const wchar_t *name);
int windivert_handle_ok(HANDLE f, const wchar_t *name);

/* What sys_install_copy puts into the protected folder (the exe comes last,
 * from the running exe's lock handle). */
static const struct { const wchar_t *name; int required; } INSTALL_FILES[] = {
    { L"WinDivert.dll", 1 }, { L"WinDivert64.sys", 0 }, { L"WinDivert32.sys", 0 },
    { L"LICENSE", 0 }, { L"NOTICE", 0 }, { L"THIRD_PARTY_LICENSES.txt", 0 },
    { L"WinDivert-LICENSE.txt", 0 }, { L"BENIOKU.txt", 0 },
};
#define INSTALL_EXE L"TurkishDPI.exe"

/* The driver WinDivert loads on this system: a 32-bit build on 64-bit
 * Windows needs the 64-bit one. */
static const wchar_t *install_needed_driver(void) {
#ifdef _WIN64
    return L"WinDivert64.sys";
#else
    BOOL wow = FALSE;
    IsWow64Process(GetCurrentProcess(), &wow);
    return wow ? L"WinDivert64.sys" : L"WinDivert32.sys";
#endif
}

#ifdef UPD_TEST
/* tests/pfcopy_test.c: files a test makes are owned by the user, not by
 * Administrators; the test swaps this check */
static int (*installed_owner_ok)(HANDLE h) = handle_owner_trusted;
#define INSTALLED_OWNER_OK(h) installed_owner_ok(h)
#else
#define INSTALLED_OWNER_OK(h) handle_owner_trusted(h)
#endif

#ifdef UPD_TEST
/* tests/pfcopy_test.c: "this build's version" for the newer/older rule */
static unsigned long long installed_this_ver;   /* 0 = own_version() */
#define THIS_VERSION() (installed_this_ver ? installed_this_ver : own_version())
#else
#define THIS_VERSION() own_version()
#endif

/* How long a file of the protected copy may be held by another process (an
 * antivirus scan) before it counts as "cannot tell", for one whole check. */
#define INSTALLED_BUSY_MS 3000

/*
 * dir\name opened for reading, denying writes and deletes, without following
 * a link. 1 (*out open): a plain file with one name, owned by Administrators
 * or SYSTEM; 0: not there; -1: there but not acceptable; -2: held by another
 * process without read sharing until deadline (GetTickCount) - cannot tell.
 */
static int open_installed(const wchar_t *dir, const wchar_t *name, HANDLE *out, DWORD deadline) {
    wchar_t p[MAX_PATH];
    BY_HANDLE_FILE_INFORMATION fi;
    HANDLE h;
    *out = INVALID_HANDLE_VALUE;
    if (!path_join(p, MAX_PATH, dir, name)) return -1;
    for (;;) {
        DWORD e;
        h = CreateFileW(p, GENERIC_READ | READ_CONTROL, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                        FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h != INVALID_HANDLE_VALUE) break;
        e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return 0;
        if (e != ERROR_SHARING_VIOLATION) return -1;
        if ((LONG)(GetTickCount() - deadline) >= 0) return -2;
        Sleep(50);
    }
    if (!GetFileInformationByHandle(h, &fi) || fi.nNumberOfLinks != 1 ||
        (fi.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        !INSTALLED_OWNER_OK(h)) {
        CloseHandle(h);
        return -1;
    }
    *out = h;
    return 1;
}

/*
 * Is the protected copy in dir complete, by the rules sys_install_copy
 * applies when it makes one?
 *  - always: TurkishDPI.exe, WinDivert.dll and the driver this system loads
 *    are there, each a plain single-link file owned by Administrators or
 *    SYSTEM (opened without following links, writes and deletes denied while
 *    it is checked; the exe's handle is held until the end, the others are
 *    closed after their own check);
 *  - a copy of this version or older: the DLL and the drivers (also a pinned
 *    one this system does not load, if present) match this build's SHA-256
 *    pins; a build without pins never has a complete copy (sys_install_copy
 *    installs no unpinned driver);
 *  - a NEWER copy (an update in place): structure only - its pins are not
 *    known here, and the folder is admin-only.
 * Returns 1 complete, 0 not, -1 cannot tell (a file stayed held by another
 * process for INSTALLED_BUSY_MS). *ver: the exe's file version, 0 when it has
 * none or cannot be read; set whatever the result.
 */
static int installed_set_ok(const wchar_t *dir, unsigned long long *ver) {
    static const wchar_t *const DRIVERS[] = { L"WinDivert64.sys", L"WinDivert32.sys" };
    const wchar_t *needed = install_needed_driver();
    DWORD deadline = GetTickCount() + INSTALLED_BUSY_MS;
    HANDLE exe, h;
    int ok = 1, busy = 0, newer, r;
    *ver = 0;
    r = open_installed(dir, INSTALL_EXE, &exe, deadline);
    if (r == -2) return -1;
    if (r != 1) return 0;
    *ver = handle_pe_version(exe);
    newer = *ver > THIS_VERSION();
    r = open_installed(dir, L"WinDivert.dll", &h, deadline);
    if (r == -2) {
        busy = 1;
    } else if (r != 1) {
        ok = 0;
    } else {
        if (!newer) ok = windivert_handle_ok(h, L"WinDivert.dll");
        CloseHandle(h);
    }
    for (size_t i = 0; ok && i < sizeof(DRIVERS) / sizeof(DRIVERS[0]); i++) {
        int is_needed = !_wcsicmp(DRIVERS[i], needed);
        if (newer && !is_needed) continue;
        if (!newer && !windivert_file_pinned(DRIVERS[i])) {
            if (is_needed) ok = 0;
            continue;
        }
        r = open_installed(dir, DRIVERS[i], &h, deadline);
        if (r == -2) { busy = 1; continue; }
        if (r == 0) {
            if (is_needed) ok = 0;
            continue;
        }
        ok = r == 1 && (newer || windivert_handle_ok(h, DRIVERS[i]));
        if (r == 1) CloseHandle(h);
    }
    CloseHandle(exe);
    if (!ok) return 0;
    return busy ? -1 : 1;
}

/* Removes <known name>.new left in the protected folder by a copy that was
 * cut short (copy_from_handle's temp files; install_one reuses one only when
 * that file has to be copied again). Only those names, through the
 * handle-based delete that never leaves the folder. */
static void remove_stale_new(const wchar_t *dir) {
    wchar_t root[MAX_PATH * 2], p[MAX_PATH];
    HANDLE dh = open_entry(dir, FILE_READ_ATTRIBUTES);
    int ok;
    if (dh == INVALID_HANDLE_VALUE) return;
    ok = final_path(dh, root, MAX_PATH * 2);
    CloseHandle(dh);
    if (!ok) return;
    for (size_t i = 0; i <= sizeof(INSTALL_FILES) / sizeof(INSTALL_FILES[0]); i++) {
        const wchar_t *name = i < sizeof(INSTALL_FILES) / sizeof(INSTALL_FILES[0]) ? INSTALL_FILES[i].name
                                                                                    : INSTALL_EXE;
        if (wfmt(p, MAX_PATH, L"%ls\\%ls.new", root, name)) delete_object(p, root, 0);
    }
}

/* 2.0.0: the first release with TurkishDPI's own engine (1.x carried
 * GoodbyeDPI-derived code, which the owner wants gone everywhere). */
#define KEEP_MIN_VERSION ((unsigned long long)2 << 48)


int sys_autostart_plan(int copy_ok, int existing, unsigned long long existing_ver, int task) {
    if (copy_ok) return AS_PLAN_REGISTER;
    if (existing < 0) {
        /* Cannot tell (a file held open - by an antivirus scan, or by any
         * program of the user: the folder is readable by Users). Leaving the
         * task alone is safe only when it is KNOWN to run the protected copy;
         * otherwise a held file would keep a legacy task that runs elevated
         * from a writable folder. */
        if (task == AS_TASK_PROTECTED) return AS_PLAN_KEEP;
        return task == AS_TASK_NONE ? AS_PLAN_NONE : AS_PLAN_DELETE;
    }
    if (existing > 0 && existing_ver >= KEEP_MIN_VERSION) return AS_PLAN_REGISTER_EXISTING;
    return task == AS_TASK_NONE ? AS_PLAN_NONE : AS_PLAN_DELETE;
}

/* ---------- what the logon task runs ----------
 * A strict allow-list over the task XML: anything it does not recognise is
 * "not ours". A tiny tokenizer over the element tags; every rule is checked
 * in one place in task_kind_wide. */

typedef struct {
    const wchar_t *name;     /* element name (not terminated) */
    size_t nlen;
    int end, empty, attrs;   /* </x>, <x/>, carries any attribute */
    size_t lt, after;        /* index of '<', index after '>' */
} xtag;

static int xml_name_char(wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
           c == L'_' || c == L':' || c == L'-' || c == L'.';
}

static int xml_space(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n';
}

/* The tag starting at x[i] == '<'. 1 parsed, 0 not a plain element tag. A
 * '<' never occurs inside an attribute value or text in well-formed XML
 * (comments, CDATA and processing instructions are refused beforehand), so
 * every '<' starts a tag. */
static int xml_tag(const wchar_t *x, size_t n, size_t i, xtag *t) {
    size_t j = i + 1;
    ZeroMemory(t, sizeof(*t));
    t->lt = i;
    if (j < n && x[j] == L'/') { t->end = 1; j++; }
    t->name = x + j;
    while (j < n && xml_name_char(x[j])) j++;
    t->nlen = (size_t)(x + j - t->name);
    if (!t->nlen) return 0;
    for (; j < n && x[j] != L'>'; j++) {
        if (xml_space(x[j])) continue;
        if (x[j] == L'/' && j + 1 < n && x[j + 1] == L'>' && !t->end) { t->empty = 1; continue; }
        if (t->end) return 0;   /* nothing but white space in an end tag */
        t->attrs = 1;
    }
    if (j >= n) return 0;
    t->after = j + 1;
    return 1;
}

static int xml_is(const xtag *t, const wchar_t *name) {
    size_t l = wcslen(name);
    return t->nlen == l && !wcsncmp(t->name, name, l);   /* case-sensitive, as the schema */
}

/* Text x[a..b): the five predefined entities resolved (any other entity: 0),
 * surrounding XML white space removed, then one pair of double quotes. */
static int xml_text(const wchar_t *x, size_t a, size_t b, wchar_t *out, size_t cap, int unquote) {
    static const struct { const wchar_t *e; wchar_t c; } ENT[] = {
        { L"&amp;", L'&' }, { L"&lt;", L'<' }, { L"&gt;", L'>' }, { L"&quot;", L'"' }, { L"&apos;", L'\'' },
    };
    size_t o = 0, s = 0;
    while (a < b) {
        wchar_t c = x[a];
        size_t step = 1;
        if (c == L'&') {
            size_t k;
            for (k = 0; k < sizeof(ENT) / sizeof(ENT[0]); k++) {
                size_t l = wcslen(ENT[k].e);
                if (b - a >= l && !wcsncmp(x + a, ENT[k].e, l)) { c = ENT[k].c; step = l; break; }
            }
            if (k == sizeof(ENT) / sizeof(ENT[0])) return 0;   /* numeric or other entity */
        }
        if (o + 1 >= cap) return 0;
        out[o++] = c;
        a += step;
    }
    out[o] = 0;
    while (s < o && xml_space(out[s])) s++;
    while (o > s && xml_space(out[o - 1])) o--;
    if (unquote && o - s >= 2 && out[s] == L'"' && out[o - 1] == L'"') { s++; o--; }
    memmove(out, out + s, (o - s) * sizeof(wchar_t));
    out[o - s] = 0;
    return 1;
}

#define XML_MAX_DEPTH 32

/*
 * x[0..n): the decoded task XML. PROTECTED only when ALL of these hold:
 *  - no NUL before n; no comment, CDATA, DOCTYPE, ENTITY or processing
 *    instruction other than one leading "<?xml ...?>";
 *  - every tag parses and the tags nest properly;
 *  - exactly one Actions element, a child of the root Task element; it has
 *    exactly one child element: an Exec without attributes; no other Exec,
 *    ComHandler, SendEmail or ShowMessage element anywhere;
 *  - the Exec's children: exactly one Command, at most one Arguments, at
 *    most one WorkingDirectory - each without attributes and holding text
 *    only. WorkingDirectory does not matter for our exe: its static imports
 *    are KnownDLLs/System32, WinDivert.dll is loaded from the exe's own
 *    folder with pinned hashes, and every other dynamic load goes through
 *    load_system_dll (System32);
 *  - the Command text (five predefined entities only, white space and one
 *    pair of quotes trimmed) is installed_exe, compared case-insensitively;
 *    the Arguments text is empty or exactly "--tray".
 * Tag names are compared case-sensitively. UNREADABLE when there is no
 * Actions element or no Command at all; otherwise ELSEWHERE.
 */
static int task_kind_wide(const wchar_t *x, size_t n, const wchar_t *installed_exe) {
    const xtag *stack[XML_MAX_DEPTH];
    xtag tags[XML_MAX_DEPTH];          /* the open elements' tags */
    xtag t, cmd_open, args_open;
    size_t i = 0, depth = 0;
    int actions = 0, actions_children = 0, execs = 0, commands = 0, arguments = 0, workdirs = 0;
    int have_cmd = 0, have_args = 0;
    wchar_t cmd[MAX_PATH * 2], args[64];
    ZeroMemory(&cmd_open, sizeof(cmd_open));
    ZeroMemory(&args_open, sizeof(args_open));
    args[0] = 0;
    if (wcslen(x) != n) return AS_TASK_ELSEWHERE;           /* a NUL inside */
    if (i < n && x[i] == 0xFEFF) i++;
    while (i < n && xml_space(x[i])) i++;
    if (n - i >= 5 && !wcsncmp(x + i, L"<?xml", 5)) {
        const wchar_t *e = wcsstr(x + i, L"?>");
        if (!e) return AS_TASK_UNREADABLE;
        for (size_t k = i + 1; x + k < e; k++)
            if (x[k] == L'<' || x[k] == L'>') return AS_TASK_ELSEWHERE;   /* a malformed declaration */
        i = (size_t)(e - x) + 2;
    }
    for (; i < n; i++) {
        const xtag *parent;
        if (x[i] != L'<') continue;
        if (i + 1 < n && (x[i + 1] == L'!' || x[i + 1] == L'?')) return AS_TASK_ELSEWHERE;
        if (!xml_tag(x, n, i, &t)) return AS_TASK_ELSEWHERE;
        i = t.after - 1;
        parent = depth ? stack[depth - 1] : NULL;
        if (t.end) {
            if (!parent || parent->nlen != t.nlen || wcsncmp(parent->name, t.name, t.nlen)) return AS_TASK_ELSEWHERE;
            /* the text of a Command / Arguments ends here (text only: checked below) */
            if (xml_is(&t, L"Command") && depth >= 2 && xml_is(stack[depth - 2], L"Exec")) {
                if (!xml_text(x, cmd_open.after, t.lt, cmd, sizeof(cmd) / sizeof(cmd[0]), 1)) return AS_TASK_ELSEWHERE;
                have_cmd = 1;
            } else if (xml_is(&t, L"Arguments") && depth >= 2 && xml_is(stack[depth - 2], L"Exec")) {
                if (!xml_text(x, args_open.after, t.lt, args, sizeof(args) / sizeof(args[0]), 0)) return AS_TASK_ELSEWHERE;
                have_args = 1;
            }
            depth--;
            continue;
        }
        /* a start tag */
        if (xml_is(&t, L"Exec")) execs++;
        if (xml_is(&t, L"ComHandler") || xml_is(&t, L"SendEmail") || xml_is(&t, L"ShowMessage"))
            return AS_TASK_ELSEWHERE;
        if (xml_is(&t, L"Actions")) {
            actions++;
            if (t.empty || depth != 1 || !xml_is(stack[0], L"Task")) return AS_TASK_ELSEWHERE;
        }
        if (parent && xml_is(parent, L"Actions")) {
            actions_children++;
            if (!xml_is(&t, L"Exec") || t.attrs || t.empty) return AS_TASK_ELSEWHERE;
        }
        if (parent && xml_is(parent, L"Exec")) {
            if (t.attrs || t.empty) return AS_TASK_ELSEWHERE;
            if (xml_is(&t, L"Command")) { commands++; cmd_open = t; }
            else if (xml_is(&t, L"Arguments")) { arguments++; args_open = t; }
            else if (xml_is(&t, L"WorkingDirectory")) workdirs++;
            else return AS_TASK_ELSEWHERE;
        }
        /* text only inside the Exec's children */
        if (parent && depth >= 2 && xml_is(stack[depth - 2], L"Exec")) return AS_TASK_ELSEWHERE;
        if (t.empty) continue;
        if (depth >= XML_MAX_DEPTH) return AS_TASK_UNREADABLE;
        tags[depth] = t;
        stack[depth] = &tags[depth];
        depth++;
    }
    if (depth) return AS_TASK_ELSEWHERE;                     /* unclosed elements */
    if (!actions || !commands) return AS_TASK_UNREADABLE;
    if (actions != 1 || actions_children != 1 || execs != 1 || commands != 1 || arguments > 1 || workdirs > 1 ||
        !have_cmd || (arguments && !have_args))
        return AS_TASK_ELSEWHERE;
    if (_wcsicmp(cmd, installed_exe) != 0) return AS_TASK_ELSEWHERE;
    if (args[0] && wcscmp(args, L"--tray") != 0) return AS_TASK_ELSEWHERE;
    return AS_TASK_PROTECTED;
}

/*
 * What the logon task runs, from `schtasks /Query /XML` output (raw bytes):
 * AS_TASK_PROTECTED only by the rules of task_kind_wide (its single action
 * runs installed_exe with no arguments or "--tray"); AS_TASK_UNREADABLE when
 * no command can be found; AS_TASK_ELSEWHERE for everything else. UTF-16
 * (BOM) or single-byte text: schtasks writes the console code page when
 * redirected, so both the OEM and the ANSI code page are tried - a path that
 * matches in neither counts as elsewhere.
 */
int sys_task_command_kind(const char *xml, size_t len, const wchar_t *installed_exe) {
    static wchar_t w[32768];   /* controller thread only */
    static const UINT CPS[2] = { CP_OEMCP, CP_ACP };
    int best = AS_TASK_UNREADABLE;
    if (!xml || !len || !installed_exe || !installed_exe[0]) return AS_TASK_UNREADABLE;
    if (len >= 2 && (unsigned char)xml[0] == 0xFF && (unsigned char)xml[1] == 0xFE) {
        size_t n = (len - 2) / 2;
        if (n >= sizeof(w) / sizeof(w[0])) return AS_TASK_UNREADABLE;
        memcpy(w, xml + 2, n * 2);
        w[n] = 0;
        return task_kind_wide(w, n, installed_exe);
    }
    if (len >= sizeof(w) / sizeof(w[0])) return AS_TASK_UNREADABLE;
    for (int i = 0; i < 2; i++) {
        int n = MultiByteToWideChar(CPS[i], 0, xml, (int)len, w, (int)(sizeof(w) / sizeof(w[0])) - 1);
        int k;
        if (n <= 0) continue;
        w[n] = 0;
        k = task_kind_wide(w, (size_t)n, installed_exe);
        if (k == AS_TASK_PROTECTED) return k;
        if (k == AS_TASK_ELSEWHERE) best = k;
    }
    return best;
}



/*
 * Copies the program (exe, WinDivert DLL + driver, licences) into the
 * admin-only %ProgramFiles%\TurkishDPI and returns the exe path there.
 *
 * Why: the logon task starts TurkishDPI elevated without a UAC prompt. If it
 * pointed at the folder the zip was extracted to (usually Downloads, which
 * any program of the user can write), replacing TurkishDPI.exe or planting a
 * DLL there would give that program administrator rights at the next logon.
 *
 * The exe is copied from self_exe: a handle to the running image's file
 * opened at start-up without delete sharing, so the file cannot be renamed
 * away and replaced by another "TurkishDPI.exe" before it is copied. Every
 * other file is opened without write/delete sharing and copied from that
 * handle; WinDivert.dll must match the SHA-256 pinned at build time.
 */
int sys_install_copy(HANDLE self_exe, const wchar_t *running_exe, wchar_t *installed_exe, size_t cap,
                     int *existing, unsigned long long *existing_ver) {
    wchar_t dst_dir[MAX_PATH], src_dir[MAX_PATH], src[MAX_PATH], dst[MAX_PATH];
    wchar_t *slash;
    int have_driver = 0;
    /* the driver WinDivert loads on this system must be part of the copy */
    const wchar_t *needed_driver = install_needed_driver();

    *existing = 0;
    *existing_ver = 0;
    if (self_exe == NULL || self_exe == INVALID_HANDLE_VALUE) return 0;
    if (!sys_install_dir(dst_dir, MAX_PATH)) return 0;
    if (!GetFullPathNameW(running_exe, MAX_PATH, src_dir, NULL)) return 0;
    if (!(slash = wcsrchr(src_dir, L'\\'))) return 0;
    *slash = 0;
    if (!path_join(installed_exe, cap, dst_dir, INSTALL_EXE)) return 0;
    if (!_wcsicmp(src_dir, dst_dir)) return 1;        /* already running from there */
    if (!sys_secure_dir(dst_dir, 1)) return 0;         /* admin-owned, runnable by users */
    remove_stale_new(dst_dir);
    /* That copy may have been updated in place (one-click update while the
     * logon task ran it): an older exe started from elsewhere never
     * replaces it. The task keeps pointing at the newer copy - only if that
     * copy is complete (the version is read from a checked handle). */
    /* The verdict on the copy that is there is also handed back: when this
     * copy fails, the caller decides on it without a second check (and
     * without paying the busy wait twice). Files copied below before a
     * failure are this build's pinned ones, the exe comes last: the verdict
     * cannot get worse through them. */
    {
        unsigned long long have = 0;
        int complete = installed_set_ok(dst_dir, &have);
        *existing = complete;
        *existing_ver = have;
        if (have > THIS_VERSION()) {
            /* -1 (a file held by another process): the caller decides */
            if (complete != 1) SetLastError(complete < 0 ? ERROR_SHARING_VIOLATION : ERROR_FILE_NOT_FOUND);
            return complete == 1;
        }
    }

    for (size_t i = 0; i < sizeof(INSTALL_FILES) / sizeof(INSTALL_FILES[0]); i++) {
        HANDLE h;
        int ok, is_driver = wcsstr(INSTALL_FILES[i].name, L".sys") != NULL;
        BY_HANDLE_FILE_INFORMATION fi;
        /* only drivers whose hash is pinned in this build are ever installed */
        if (is_driver && !windivert_file_pinned(INSTALL_FILES[i].name)) continue;
        if (!path_join(src, MAX_PATH, src_dir, INSTALL_FILES[i].name) || !path_join(dst, MAX_PATH, dst_dir, INSTALL_FILES[i].name))
            return 0;
        h = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                        FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            if (INSTALL_FILES[i].required || (is_driver && !_wcsicmp(INSTALL_FILES[i].name, needed_driver))) return 0;
            continue;
        }
        /* a plain file with one name: no link, and no hard link that could
         * make us copy some other (protected) file into a readable folder */
        if (!GetFileInformationByHandle(h, &fi) || fi.nNumberOfLinks != 1 ||
            (fi.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
            CloseHandle(h);
            if (INSTALL_FILES[i].required || (is_driver && !_wcsicmp(INSTALL_FILES[i].name, needed_driver))) return 0;
            continue;
        }
        /* never install a foreign DLL or driver: hash checked on this handle */
        if (!windivert_handle_ok(h, INSTALL_FILES[i].name)) {
            CloseHandle(h);
            return 0;
        }
        if (is_driver && !_wcsicmp(INSTALL_FILES[i].name, needed_driver)) have_driver = 1;
        ok = install_one(h, dst);
        CloseHandle(h);
        if (!ok) return 0;
    }
    /* the exe last: a task only ever points at a complete set of files */
    return have_driver && path_join(dst, MAX_PATH, dst_dir, INSTALL_EXE) && install_one(self_exe, dst);
}

/* Deletes one of our own (admin-only) folders: only an admin-owned folder,
 * never anything outside it. */
static void sys_delete_dir(const wchar_t *dir) {
    HANDLE h;
    wchar_t root[MAX_PATH * 2];
    int ours;
    if (!open_dir_checked(dir, &h, NULL)) return;
    ours = handle_owner_trusted(h) && final_path(h, root, MAX_PATH * 2);
    CloseHandle(h);
    if (ours) delete_tree_in(root, root, 1);
}

void sys_uninstall_install_dir(const wchar_t *running_exe) {
    wchar_t dir[MAX_PATH];
    DWORD attr;
    (void)running_exe;
    if (!sys_install_dir(dir, MAX_PATH)) return;
    attr = GetFileAttributesW(dir);
    /* the running exe (if it is this copy) goes at the next reboot */
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) &&
        !(attr & FILE_ATTRIBUTE_REPARSE_POINT))
        sys_delete_dir(dir);
}

void sys_uninstall(const wchar_t *data_dir) {
    DWORD attr = GetFileAttributesW(data_dir);
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (scm) {
        static const wchar_t *svcs[] = { L"WinDivert", L"WinDivert14", L"TurkishDPI" };
        for (size_t i = 0; i < sizeof(svcs) / sizeof(svcs[0]); i++) {
            SC_HANDLE s = OpenServiceW(scm, svcs[i], SERVICE_STOP | DELETE);
            SERVICE_STATUS st;
            if (s) {
                ControlService(s, SERVICE_CONTROL_STOP, &st);
                DeleteService(s);
                CloseServiceHandle(s);
            }
        }
        CloseServiceHandle(scm);
    }
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) &&
        !(attr & FILE_ATTRIBUTE_REPARSE_POINT))
        sys_delete_dir(data_dir);
}

/* ---------- updates: download, stage, install ---------- */
/*
 * A newer release is installed over the running copy, in the folder it runs
 * from (the extracted zip, or the Program Files copy the logon task uses), in
 * two stages:
 *   1. (update thread) download SHA256SUMS.txt and the package, check the
 *      package against it, check the exe (CPU, version == tag, newer), and
 *      STAGE the files in the admin-only stage folder (sys_update_stage);
 *   2. (controller, at a quiet moment, engine stopped) re-verify the staged
 *      files against the manifest and swap them in (sys_update_install_staged);
 *      the caller then starts the new exe and either commits (it came up) or
 *      rolls back (it did not).
 *
 * What is trusted: the release files come over HTTPS from github.com (and
 * the *.githubusercontent.com host GitHub redirects downloads to); the zip
 * must match its line in the same release's SHA256SUMS.txt. The files are not
 * code-signed, so this guards against a broken or altered download on the
 * way, not against someone who controls the GitHub repository itself.
 *
 * The exe's folder may be writable by ordinary programs of the user
 * (Downloads), while this process is elevated. So every file is written
 * under a new name created without following links, checked to be inside
 * the folder, moved into place by a handle-relative rename, re-opened
 * denying writes and deletes and compared byte by byte. The previous files
 * are moved aside and kept open until the new version has confirmed its
 * start.
 */
int sha256_mem(const void *data, size_t len, unsigned char out[32]);   /* windivert_dyn.c */

#ifdef _WIN64
#define UPD_ARCH "x64"
#define UPD_MACHINE 0x8664u
#else
#define UPD_ARCH "x86"
#define UPD_MACHINE 0x14cu
#endif

/* https on github.com or *.githubusercontent.com (release downloads redirect there). */
static int url_allowed(const wchar_t *url) {
    static const wchar_t sfx[] = L".githubusercontent.com";
    const size_t sl = sizeof(sfx) / sizeof(sfx[0]) - 1;
    const wchar_t *h, *end;
    size_t n;
    if (_wcsnicmp(url, L"https://", 8)) return 0;
    h = url + 8;
    end = h + wcscspn(h, L"/:?#@\\");
    if (*end != L'/') return 0;               /* no port, user info or odd separators */
    n = (size_t)(end - h);
    if (n == 10 && !_wcsnicmp(h, L"github.com", 10)) return 1;
    return n > sl && !_wcsnicmp(end - sl, sfx, sl);
}

/*
 * GET https://github.com<path>, following up to 3 redirects by hand (each
 * target checked with url_allowed before we connect to it); at most cap
 * bytes into a malloc'ed buffer.
 *
 * total_ms bounds the download: a click on "Güncelle" waits for it, and
 * WinHTTP's own per-phase timeouts (and its automatic redirects, which start
 * a whole new resolve/connect/send/receive inside ReceiveResponse) would let
 * a slow or throttled network hold the update for minutes or hours.
 * So redirects are followed here, the deadline is checked before every
 * blocking call (no call starts after it), and every timeout that call can
 * use is set to min(time left, its maximum), never 0 (WinHTTP's "infinite"):
 *   WinHttpSendRequest        resolve <= 10 s, connect <= 15 s (once per
 *                             address the name resolves to), send <= 30 s;
 *                             the TLS handshake inside it uses the send and
 *                             receive timeouts (<= 30 s each) per network
 *                             operation - it is NOT known to be bounded as a
 *                             whole (not measured), only per receive/send
 *   WinHttpReceiveResponse    <= 30 s (receive timeout and
 *                             WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, default
 *                             90 s; that option may be unsupported on old
 *                             systems, then the receive timeout still holds)
 *   WinHttpQueryDataAvailable waits for the next data: <= one receive
 *                             timeout (<= 30 s)
 *   WinHttpReadData           asks only for what QueryDataAvailable reported,
 *                             which is already buffered: returns at once. (A
 *                             large ReadData would keep receiving until its
 *                             buffer is full - the receive timeout applies to
 *                             each internal receive, not to the call - so a
 *                             drip-fed body could hold one call for minutes.)
 * True worst case: the deadline plus one call started just before it -
 * SendRequest: 10 + 15 s (+15 s per extra address) + its send/handshake
 * operations (each <= 30 s, their number not bounded by us); the others
 * <= 30 s. The calls without network I/O (WinHttpOpen/Connect/OpenRequest,
 * QueryHeaders/QueryOption/SetOption) are not bounded separately.
 * Returns HG_OK, HG_FAIL, HG_TIMEOUT or HG_TOO_BIG; *detail is a short
 * English reason for every failure ("HTTP 404", "error 12175", "redirect
 * refused", "too many redirects", "took longer than 30 seconds", "too
 * large") - never a URL (the signed redirect URL must not be logged).
 */
enum { HG_OK = 1, HG_FAIL = 0, HG_TIMEOUT = -1, HG_TOO_BIG = -2 };
#ifndef WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT
#define WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT 7
#endif

/* ms until deadline (0 = passed), never more than 0x7FFFFFFF */
static DWORD ms_left(ULONGLONG deadline) {
    ULONGLONG now = GetTickCount64();
    if (now >= deadline) return 0;
    return deadline - now > 0x7FFFFFFFull ? 0x7FFFFFFFu : (DWORD)(deadline - now);
}

/* min(left, max), at least 1: a WinHTTP timeout of 0 means "infinite" */
static int capped(DWORD left, int max) {
    int v = left < (DWORD)max ? (int)left : max;
    return v < 1 ? 1 : v;
}

/* Caps every timeout of request r to the time left. */
static void hop_timeouts(HINTERNET r, DWORD left) {
    DWORD rr = (DWORD)capped(left, 30000);
    WinHttpSetTimeouts(r, capped(left, 10000), capped(left, 15000), capped(left, 30000), capped(left, 30000));
    /* header phase (default 90 s); may be unsupported on old systems: the
     * receive timeout above still applies, so a failure is ignored */
    WinHttpSetOption(r, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &rr, sizeof(rr));
}

static int http_get(const char *path_a, size_t cap, DWORD total_ms, unsigned char **out, size_t *len,
                    const char **detail) {
    static char det[64];   /* update thread only */
    wchar_t url[4096], host[256];
    HINTERNET s, c = NULL, r = NULL;
    unsigned char *buf = NULL;
    size_t n = 0, have = 0;
    const size_t limit = cap + 1;   /* room to see that a body is longer than cap */
    const ULONGLONG deadline = GetTickCount64() + total_ms;
    DWORD err = 0;                  /* GetLastError() of the failing call */
    int rc = HG_FAIL, hop;
    *out = NULL;
    *len = 0;
    *detail = "failed";
    {   /* the path is UTF-8 in our own code */
        wchar_t p[1024];
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path_a, -1, p, 1024) ||
            !wfmt(url, 4096, L"https://github.com%ls", p)) {
            *detail = "bad path";
            return HG_FAIL;
        }
    }
    s = WinHttpOpen(L"TurkishDPI/" TURKISHDPI_VERSION_W, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) {
        snprintf(det, sizeof(det), "error %lu", (unsigned long)GetLastError());
        *detail = det;
        return HG_FAIL;
    }
    sysdll_winhttp_tls(s);

    for (hop = 0;; hop++) {
        DWORD status = 0, sz = sizeof(status), left, nofollow = WINHTTP_DISABLE_REDIRECTS;
        const wchar_t *h, *path;
        size_t hl;
        if (hop == 4) { *detail = "too many redirects"; break; }
        if (!url_allowed(url)) { *detail = "redirect refused"; break; }   /* hop 0 is always allowed */
        h = url + 8;
        path = wcschr(h, L'/');                               /* url_allowed: present, no port */
        hl = (size_t)(path - h);
        if (hl >= sizeof(host) / sizeof(host[0])) { *detail = "redirect refused"; break; }
        memcpy(host, h, hl * sizeof(wchar_t));
        host[hl] = 0;
        if ((left = ms_left(deadline)) == 0) { rc = HG_TIMEOUT; break; }
        if (!(c = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0)) ||
            !(r = WinHttpOpenRequest(c, L"GET", path, NULL, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)) ||
            !WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &nofollow, sizeof(nofollow))) {
            err = GetLastError();
            break;
        }
        hop_timeouts(r, left);
        if (!WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
            err = GetLastError();
            if (!ms_left(deadline)) rc = HG_TIMEOUT;
            break;
        }
        if ((left = ms_left(deadline)) == 0) { rc = HG_TIMEOUT; break; }
        hop_timeouts(r, left);
        if (!WinHttpReceiveResponse(r, NULL)) {
            err = GetLastError();
            if (!ms_left(deadline)) rc = HG_TIMEOUT;
            break;
        }
        if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX)) {
            err = GetLastError();
            break;
        }
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            DWORD lsz = sizeof(url) - sizeof(wchar_t);
            /* absolute https URL expected; a relative, over-long or missing
             * Location is refused (url_allowed on the next round) */
            if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, url, &lsz,
                                     WINHTTP_NO_HEADER_INDEX)) {
                *detail = "redirect refused";
                break;
            }
            url[lsz / sizeof(wchar_t) < 4095 ? lsz / sizeof(wchar_t) : 4095] = 0;
            WinHttpCloseHandle(r);
            r = NULL;
            WinHttpCloseHandle(c);
            c = NULL;
            continue;
        }
        if (status != 200) {
            snprintf(det, sizeof(det), "HTTP %lu", (unsigned long)status);
            *detail = det;
            break;
        }
        rc = HG_OK;
        for (;;) {
            DWORD got = 0, avail = 0, rt, want;
            if ((left = ms_left(deadline)) == 0) { rc = HG_TIMEOUT; break; }
            rt = (DWORD)capped(left, 30000);
            WinHttpSetOption(r, WINHTTP_OPTION_RECEIVE_TIMEOUT, &rt, sizeof(rt));
            /* waits for the next data, at most one receive timeout */
            if (!WinHttpQueryDataAvailable(r, &avail)) {
                err = GetLastError();
                rc = ms_left(deadline) ? HG_FAIL : HG_TIMEOUT;
                break;
            }
            if (!avail) break;                               /* end of the body */
            if (n == have) {
                size_t nc = have ? have * 2 : 256 * 1024;
                unsigned char *nb;
                if (have >= limit) { rc = HG_TOO_BIG; break; }   /* more than cap bytes */
                if (nc > limit) nc = limit;
                nb = (unsigned char *)realloc(buf, nc);
                if (!nb) { *detail = "out of memory"; rc = HG_FAIL; break; }
                buf = nb;
                have = nc;
            }
            /* only what is buffered already: this returns at once */
            want = have - n < avail ? (DWORD)(have - n) : avail;
            if (!WinHttpReadData(r, buf + n, want, &got)) {
                err = GetLastError();
                rc = ms_left(deadline) ? HG_FAIL : HG_TIMEOUT;
                break;
            }
            if (!got) break;
            n += got;
        }
        if (rc == HG_OK && n > cap) rc = HG_TOO_BIG;
        break;
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    if (rc == HG_TIMEOUT) {
        snprintf(det, sizeof(det), "took longer than %lu seconds", (unsigned long)(total_ms / 1000));
        *detail = det;
    } else if (rc == HG_TOO_BIG) {
        *detail = "too large";
    } else if (rc == HG_FAIL && err) {
        snprintf(det, sizeof(det), "error %lu", (unsigned long)err);
        *detail = det;
    }
    if (rc != HG_OK) { free(buf); return rc; }
    *detail = "";
    *out = buf;
    *len = n;
    return HG_OK;
}

/* ---------- files and folders of an update ---------- */
/* dir opened without following a link; its real path in real. Files are
 * renamed relative to this handle. */
static HANDLE open_dir_real(const wchar_t *dir, wchar_t *real, DWORD cap) {
    BY_HANDLE_FILE_INFORMATION fi;
    HANDLE h;
    /* Full sharing on purpose. Paths built from real stay valid because NTFS
     * refuses to rename a folder (or any folder above it) while a handle to
     * something inside it is open - and during an update we always hold one
     * (the running exe's lock, or the staged files we read). Denying delete
     * sharing here would add nothing and would only make this open fail
     * whenever another process holds the folder with DELETE access. That NTFS
     * rule was verified on NTFS only (not on FAT/exFAT or network shares);
     * everywhere the code relies on its own later checks instead - final
     * paths, path_within and file IDs on the handles it acts on. */
    h = CreateFileW(dir, FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return h;
    if (!GetFileInformationByHandle(h, &fi) || !(fi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (fi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || !final_path(h, real, cap)) {
        CloseHandle(h);
        return INVALID_HANDLE_VALUE;
    }
    return h;
}

/* The folder the exe runs from (see open_dir_real). */
static HANDLE open_update_dir(const wchar_t *running_exe, wchar_t *real, DWORD cap) {
    wchar_t dir[MAX_PATH], *slash;
    if (!GetFullPathNameW(running_exe, MAX_PATH, dir, NULL) || !(slash = wcsrchr(dir, L'\\')))
        return INVALID_HANDLE_VALUE;
    *slash = 0;
    return open_dir_real(dir, real, cap);
}

/*
 * Renames the open file f to dir\name: name only, resolved relative to the
 * dir handle, so the target is the folder we opened whatever its path is
 * now. NtSetInformationFile, because SetFileInformationByHandle treats the
 * name as a full Win32 path and rejects a bare name with ERROR_INVALID_NAME
 * (123) even when RootDirectory is set. ntdll is in every process already.
 */
typedef struct { union { LONG Status; PVOID Pointer; } u; ULONG_PTR Information; } upd_iosb_t;
typedef LONG (NTAPI *nt_set_info_t)(HANDLE, upd_iosb_t *, PVOID, ULONG, int);
#define UPD_FILE_RENAME_INFORMATION 10
#define UPD_ST_ACCESS_DENIED     ((LONG)0xC0000022L)
#define UPD_ST_NAME_COLLISION    ((LONG)0xC0000035L)
#define UPD_ST_SHARING_VIOLATION ((LONG)0xC0000043L)

/* Returns the NTSTATUS (>= 0 success; STATUS_ACCESS_DENIED when f lacks
 * DELETE access, STATUS_OBJECT_NAME_COLLISION when the name is taken and
 * replace is 0). */
static LONG rename_in_st(HANDLE f, HANDLE dirh, const wchar_t *name, int replace) {
    union { FILE_RENAME_INFO ri; BYTE b[sizeof(FILE_RENAME_INFO) + MAX_PATH * sizeof(wchar_t)]; } u;
    static volatile nt_set_info_t set_info;
    upd_iosb_t io;
    size_t n = wcslen(name);
    if (n == 0 || n >= MAX_PATH || wcschr(name, L'\\') || wcschr(name, L'/') || wcschr(name, L':'))
        return (LONG)0xC0000033L;   /* STATUS_OBJECT_NAME_INVALID */
    if (!set_info) {
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        set_info = nt ? (nt_set_info_t)(void *)GetProcAddress(nt, "NtSetInformationFile") : NULL;
        if (!set_info) return (LONG)0xC0000002L;   /* STATUS_NOT_IMPLEMENTED */
    }
    ZeroMemory(&u, sizeof(u));
    u.ri.ReplaceIfExists = replace ? TRUE : FALSE;
    u.ri.RootDirectory = dirh;
    u.ri.FileNameLength = (DWORD)(n * sizeof(wchar_t));
    memcpy(u.ri.FileName, name, n * sizeof(wchar_t));
    return set_info(f, &io, &u.ri, (ULONG)(sizeof(FILE_RENAME_INFO) + n * sizeof(wchar_t)),
                    UPD_FILE_RENAME_INFORMATION);
}

static int rename_in(HANDLE f, HANDLE dirh, const wchar_t *name, int replace) {
    return rename_in_st(f, dirh, name, replace) >= 0;
}

/* 1 if the open file holds exactly data[0..len) (read from the start).
 * Any thread (the update thread stages, the controller installs). */
static int handle_equals(HANDLE h, const unsigned char *data, size_t len) {
    LARGE_INTEGER size, zero;
    size_t pos = 0;
    unsigned char *buf;
    int same = 1;
    zero.QuadPart = 0;
    if (!GetFileSizeEx(h, &size) || (unsigned long long)size.QuadPart != len ||
        !SetFilePointerEx(h, zero, NULL, FILE_BEGIN))
        return 0;
    if (!(buf = (unsigned char *)malloc(65536))) return 0;
    while (pos < len) {
        DWORD want = (DWORD)(len - pos > 65536 ? 65536 : len - pos), got = 0;
        if (!ReadFile(h, buf, want, &got, NULL) || got != want || memcmp(buf, data + pos, got)) { same = 0; break; }
        pos += got;
    }
    free(buf);
    return same;
}

/* 1 if dir\name is a plain file (no link) with exactly these bytes. */
static int file_equals(const wchar_t *real, const wchar_t *name, const unsigned char *data, size_t len) {
    wchar_t path[MAX_PATH];
    BY_HANDLE_FILE_INFORMATION fi;
    HANDLE h;
    int same;
    if (!path_join(path, MAX_PATH, real, name)) return 0;
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    same = GetFileInformationByHandle(h, &fi) && !(fi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           handle_equals(h, data, len);
    CloseHandle(h);
    return same;
}

static void discard(HANDLE h) {
    FILE_DISPOSITION_INFO di;
    di.DeleteFile = TRUE;
    SetFileInformationByHandle(h, FileDispositionInfo, &di, sizeof(di));
    CloseHandle(h);
}

/*
 * Writes data to a new file dir\name (a leftover of that name, or a link,
 * is removed first) and returns its handle (write + delete access, no
 * sharing), or INVALID_HANDLE_VALUE.
 *
 * The file gets its own protected DACL instead of the folder's inherited
 * one: SYSTEM and Administrators full control, Users (users_read) and the
 * owner (OWNER RIGHTS: no implicit WRITE_DAC for whoever owns it) read and
 * execute only. In a user-writable folder (Downloads) the same user's
 * programs could otherwise open the new exe, DLL or driver for writing - or
 * map a writable section - between our write and our read-only lock and
 * change bytes after the comparison; now they cannot open it for writing at
 * all. The user can still delete or rename it (and the whole folder later):
 * that right comes from the folder (FILE_DELETE_CHILD), not from the file.
 * Our own elevated process replaces it at the next update (Administrators:
 * full control). The owner is the token's default owner (Administrators,
 * sys_set_default_owner).
 */
static HANDLE write_new(const wchar_t *real, const wchar_t *name, const unsigned char *data, size_t len,
                        int users_read) {
    static const wchar_t *SDDL_FILE_USERS = L"D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;0x1200a9;;;BU)(A;;0x1200a9;;;OW)";
    static const wchar_t *SDDL_FILE_ADMIN = L"D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;0x1200a9;;;OW)";
    wchar_t path[MAX_PATH], fp[MAX_PATH * 2];
    SECURITY_ATTRIBUTES sa;
    PSECURITY_DESCRIPTOR sd = NULL;
    size_t pos = 0;
    HANDLE h;
    if (!path_join(path, MAX_PATH, real, name)) return INVALID_HANDLE_VALUE;
    if (!delete_object(path, real, 0)) return INVALID_HANDLE_VALUE;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(users_read ? SDDL_FILE_USERS : SDDL_FILE_ADMIN,
                                                              SDDL_REVISION_1, &sd, NULL))
        return INVALID_HANDLE_VALUE;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = sd;
    sa.bInheritHandle = FALSE;
    h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE | DELETE, 0, &sa, CREATE_NEW,
                    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    LocalFree(sd);
    if (h == INVALID_HANDLE_VALUE) return h;
    if (!final_path(h, fp, MAX_PATH * 2) || !path_within(fp, real, 0)) { discard(h); return INVALID_HANDLE_VALUE; }
    while (pos < len) {
        DWORD chunk = (DWORD)(len - pos > (1u << 20) ? (1u << 20) : len - pos), w = 0;
        if (!WriteFile(h, data + pos, chunk, &w, NULL) || w != chunk) { discard(h); return INVALID_HANDLE_VALUE; }
        pos += w;
    }
    if (!FlushFileBuffers(h)) { discard(h); return INVALID_HANDLE_VALUE; }
    return h;
}

/* Replaces dir\name with data unless it already holds those bytes. */
static int replace_file(HANDLE dirh, const wchar_t *real, const wchar_t *name,
                        const unsigned char *data, size_t len) {
    wchar_t tmp[MAX_PATH];
    HANDLE h;
    if (file_equals(real, name, data, len)) return 1;
    if (!wfmt(tmp, MAX_PATH, L"%ls.upd-new", name)) return 0;
    if ((h = write_new(real, tmp, data, len, 1)) == INVALID_HANDLE_VALUE) return 0;
    if (!rename_in(h, dirh, name, 1)) { discard(h); return 0; }
    CloseHandle(h);
    return 1;
}

/* The package's files (updplan.h): index 0 the exe, 1-3 WinDivert, then texts. */
#define UPD_NITEMS UPDPLAN_NITEMS
#define UPD_ITEMS UPDPLAN_ITEMS

static void item_wname(int i, wchar_t *out, int cap) {
    if (!MultiByteToWideChar(CP_UTF8, 0, UPD_ITEMS[i].name, -1, out, cap)) out[0] = 0;
}

static int same_file(const BY_HANDLE_FILE_INFORMATION *a, const BY_HANDLE_FILE_INFORMATION *b) {
    return a->dwVolumeSerialNumber == b->dwVolumeSerialNumber && a->nFileIndexHigh == b->nFileIndexHigh &&
           a->nFileIndexLow == b->nFileIndexLow;
}

/* Opens path for a move: read + delete access, sharing only reads (nobody
 * else may write, rename or delete it while we hold it), no link followed;
 * a plain single-link file whose real path is path; was (if given): it must
 * be that file. A scanner, or a process that just ended, may hold the file
 * for a moment: short retries for up to busy_ms. *sharing: the last failure
 * was a sharing violation (the file stays held). */
static HANDLE open_for_move(const wchar_t *path, const BY_HANDLE_FILE_INFORMATION *was, DWORD busy_ms, int *sharing) {
    DWORD t0 = GetTickCount();
    if (sharing) *sharing = 0;
    for (;;) {
        BY_HANDLE_FILE_INFORMATION fi;
        wchar_t fp[MAX_PATH * 2];
        HANDLE h = CreateFileW(path, GENERIC_READ | DELETE | SYNCHRONIZE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
                               NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            if (GetFileInformationByHandle(h, &fi) && (!was || same_file(&fi, was)) && fi.nNumberOfLinks == 1 &&
                !(fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
                final_path(h, fp, MAX_PATH * 2) && !_wcsicmp(fp, path))
                return h;
            CloseHandle(h);
            return INVALID_HANDLE_VALUE;          /* another file, or not a plain one */
        }
        if (GetLastError() != ERROR_SHARING_VIOLATION) return INVALID_HANDLE_VALUE;
        if (GetTickCount() - t0 >= busy_ms) {
            if (sharing) *sharing = 1;
            return INVALID_HANDLE_VALUE;
        }
        Sleep(50);
    }
}

/* Re-opens the running exe like lock_self_exe (read, no write/delete
 * sharing) and checks it is the same file as before; a few short retries. */
static HANDLE relock_self(const wchar_t *running_exe, const BY_HANDLE_FILE_INFORMATION *was) {
    for (int i = 0; i < 20; i++) {
        BY_HANDLE_FILE_INFORMATION fi;
        HANDLE h = CreateFileW(running_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            if (GetFileInformationByHandle(h, &fi) && same_file(&fi, was)) return h;
            CloseHandle(h);
            return INVALID_HANDLE_VALUE;
        }
        if (GetLastError() != ERROR_SHARING_VIOLATION) return INVALID_HANDLE_VALUE;
        Sleep(50);
    }
    return INVALID_HANDLE_VALUE;
}

/* Renames the open file f to a free "<base>.<number>.old" in dirh (the name
 * sys_update_cleanup removes at the next start). Returns the NTSTATUS of the
 * last attempt (>= 0 on success). */
static LONG rename_aside(HANDLE f, HANDLE dirh, const wchar_t *base) {
    LONG st = (LONG)0xC0000033L;   /* STATUS_OBJECT_NAME_INVALID */
    DWORD t = GetTickCount();
    for (DWORD k = 0; k < 8; k++) {
        wchar_t name[MAX_PATH];
        if (!wfmt(name, MAX_PATH, L"%ls.%lu.old", base, (unsigned long)(t + k))) return st;
        st = rename_in_st(f, dirh, name, 0);
        if (st >= 0 || st != UPD_ST_NAME_COLLISION) return st;   /* only a name collision is worth another try */
    }
    return st;
}

/*
 * Puts the original file (open handle ho) back under its name, whatever sits
 * there now: a plain file that nobody holds open is replaced by the rename
 * itself; anything else (a file held open with delete sharing, a link, a
 * directory) is opened without following links, checked to be in the
 * folder, and renamed aside first. Fails only when the name cannot be freed
 * (held open without delete sharing, or a directory with open files).
 * A squatter DIRECTORY moved aside to "<name>.<n>.old" stays there for good:
 * sys_update_cleanup skips directories (no recursive deletes in a folder
 * that may be Downloads).
 */
static int put_back(HANDLE ho, HANDLE dirh, const wchar_t *real, const wchar_t *base) {
    wchar_t path[MAX_PATH], fp[MAX_PATH * 2];
    if (!path_join(path, MAX_PATH, real, base)) return 0;
    for (int attempt = 0; attempt < 4; attempt++) {
        HANDLE h;
        int moved = 0;
        if (rename_in(ho, dirh, base, 1)) return 1;
        h = open_entry(path, DELETE | FILE_READ_ATTRIBUTES);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD e = GetLastError();
            if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) continue;   /* gone meanwhile */
            return 0;
        }
        /* exactly real\base: the entry itself, in this folder */
        if (final_path(h, fp, MAX_PATH * 2) && !_wcsicmp(fp, path)) moved = rename_aside(h, dirh, base) >= 0;
        CloseHandle(h);
        if (!moved) return 0;
    }
    return 0;
}


/* ---------- the install journal ----------
 * While an install transaction is open, "journal.txt" in the admin-only stage
 * folder says what it is doing, rewritten as a whole BEFORE each step (format
 * 2, updplan.h: tag, from, dir, exe, the running exe's and the new exe's
 * identity - volume serial, file ID, SHA-256 - then one "wd" line per
 * WinDivert file with the identities of the file written and of the file
 * moved aside, then "exeaside"). It is removed by commit and rollback and
 * when a failed install has undone itself. A process killed in between
 * (power loss, Task Manager) leaves it; the next start (sys_update_repair,
 * before the engine, whatever AutoUpdate says) acts on it only for the very
 * exe it belongs to (updplan_journal_action). The test build without a
 * stage folder (g_journal_real empty) keeps no journal. */
#define JOURNAL_NAME L"journal.txt"
static wchar_t g_journal_dir[MAX_PATH];     /* stage folder, set by sys_update_install_staged */
static char g_journal_tag[32];
static wchar_t g_journal_real[MAX_PATH * 2];
static char g_journal[UPDPLAN_JOURNAL_MAX];
static size_t g_journal_len;

static int journal_write(void) {
    wchar_t tmp[MAX_PATH], dst[MAX_PATH];
    HANDLE h;
    if (!g_journal_real[0]) return 1;
    if (!path_join(tmp, MAX_PATH, g_journal_real, JOURNAL_NAME L".new") ||
        !path_join(dst, MAX_PATH, g_journal_real, JOURNAL_NAME))
        return 0;
    if ((h = write_new(g_journal_real, JOURNAL_NAME L".new", (const unsigned char *)g_journal, g_journal_len, 0)) ==
        INVALID_HANDLE_VALUE)
        return 0;
    CloseHandle(h);
    /* the admin-only stage folder: a path-based replace is safe there */
    return MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

/* Appends line[0..n) (one or more complete lines) and writes the journal. */
static int journal_append(const char *line, size_t n) {
    if (!g_journal_real[0]) return 1;
    if (!n || n > sizeof(g_journal) - g_journal_len) return 0;
    memcpy(g_journal + g_journal_len, line, n);
    g_journal_len += n;
    return journal_write();
}

/* SHA-256 of an open file's whole content, read from the start (at most
 * UPD_MAX_ENTRY bytes). */
static int handle_sha256(HANDLE h, unsigned char sha[32]) {
    LARGE_INTEGER size, zero;
    unsigned char *buf;
    size_t pos = 0, len;
    int ok;
    zero.QuadPart = 0;
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 0 || (unsigned long long)size.QuadPart > UPD_MAX_ENTRY ||
        !SetFilePointerEx(h, zero, NULL, FILE_BEGIN))
        return 0;
    len = (size_t)size.QuadPart;
    if (!(buf = (unsigned char *)malloc(len ? len : 1))) return 0;
    while (pos < len) {
        DWORD want = (DWORD)(len - pos > (1u << 20) ? (1u << 20) : len - pos), got = 0;
        if (!ReadFile(h, buf + pos, want, &got, NULL) || got != want) { free(buf); return 0; }
        pos += got;
    }
    ok = sha256_mem(buf, len, sha);
    free(buf);
    return ok;
}

static void fid_of(const BY_HANDLE_FILE_INFORMATION *fi, const unsigned char sha[32], updplan_fid_t *f) {
    f->vol = fi->dwVolumeSerialNumber;
    f->id = (uint64_t)fi->nFileIndexHigh << 32 | fi->nFileIndexLow;
    memcpy(f->sha, sha, 32);
}

/* The identity of a file written from data (fi: its handle's information). */
static int fid_of_data(const BY_HANDLE_FILE_INFORMATION *fi, const unsigned char *data, size_t len, updplan_fid_t *f) {
    unsigned char sha[32];
    if (!sha256_mem(data, len, sha)) return 0;
    fid_of(fi, sha, f);
    return 1;
}

/* The identity of an open file (information + content). */
static int fid_of_handle(HANDLE h, updplan_fid_t *f) {
    BY_HANDLE_FILE_INFORMATION fi;
    unsigned char sha[32];
    if (!GetFileInformationByHandle(h, &fi) || !handle_sha256(h, sha)) return 0;
    fid_of(&fi, sha, f);
    return 1;
}

static int to_utf8_strict(const wchar_t *w, char *out, int cap) {
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, -1, out, cap, NULL, NULL) > 0;
}

/* Opens the journal for a transaction in folder real, exe base: self = the
 * running exe (its lock), new_fi/data/len = the new exe written under a
 * temporary name (the rename into place keeps its file ID). Everything up to
 * the "new" line is written at once. 0: cannot (then nothing may change). */
static int journal_begin(const wchar_t *real, const wchar_t *base, HANDLE self, const BY_HANDLE_FILE_INFORMATION *new_fi,
                         const unsigned char *data, size_t len) {
    char ureal[UPDPLAN_JOURNAL_STR], ubase[UPDPLAN_JOURNAL_STR], from[32];
    updplan_fid_t sf, nf;
    unsigned long long v = THIS_VERSION();
    HANDLE d;
    size_t n;
    g_journal_real[0] = 0;
    g_journal_len = 0;
    if (!g_journal_dir[0]) return 1;            /* no stage folder (tests): no journal */
    snprintf(from, sizeof(from), "v%u.%u.%u", (unsigned)(v >> 48 & 0xFFFF), (unsigned)(v >> 32 & 0xFFFF),
             (unsigned)(v >> 16 & 0xFFFF));
    if (!to_utf8_strict(real, ureal, sizeof(ureal)) || !to_utf8_strict(base, ubase, sizeof(ubase)) ||
        !fid_of_handle(self, &sf) || !fid_of_data(new_fi, data, len, &nf))
        return 0;
    n = updplan_journal_head(g_journal, sizeof(g_journal), g_journal_tag, from, ureal, ubase, &sf, &nf);
    if (!n) return 0;
    if ((d = open_dir_real(g_journal_dir, g_journal_real, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) {
        g_journal_real[0] = 0;
        return 0;
    }
    CloseHandle(d);
    g_journal_len = n;
    if (!journal_write()) {
        g_journal_real[0] = 0;
        g_journal_len = 0;
        return 0;
    }
    return 1;
}

static void journal_end(void) {
    wchar_t p[MAX_PATH];
    if (g_journal_real[0] && path_join(p, MAX_PATH, g_journal_real, JOURNAL_NAME))
        delete_object(p, g_journal_real, 0);
    g_journal_real[0] = 0;
    g_journal_len = 0;
}

/* A free "<base>.<number>.old" name in real (picked before the rename, so
 * the journal can name it first). */
static int pick_aside(const wchar_t *real, const wchar_t *base, wchar_t *out, size_t cap) {
    DWORD t = GetTickCount();
    for (DWORD k = 0; k < 64; k++) {
        wchar_t p[MAX_PATH];
        if (!wfmt(out, cap, L"%ls.%lu.old", base, (unsigned long)(t + k)) || !path_join(p, MAX_PATH, real, out))
            return 0;
        if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) return 1;
    }
    return 0;
}

/* rename_aside, with the aside name journaled before the rename: a "wd"
 * line for WinDivert file wd_idx (newf: the file the transaction writes
 * there, oldf: f, the file moved aside), or with wd_idx < 0 the "exeaside"
 * line. The line is journaled exactly once: a failed attempt takes it back
 * (the next line written replaces it), so a retry - or the second attempt of
 * the exe step after a read-only lock - never repeats a line (a journal with
 * a repeated line is unusable). Returns the NTSTATUS (>= 0 success). */
static LONG rename_aside_logged(HANDLE f, HANDLE dirh, const wchar_t *real, const wchar_t *base, int wd_idx,
                                const updplan_fid_t *newf, const updplan_fid_t *oldf) {
    wchar_t aside[MAX_PATH];
    char ua[UPDPLAN_JOURNAL_STR], line[UPDPLAN_JOURNAL_STR + 512];
    LONG st = (LONG)0xC0000033L;
    size_t mark = g_journal_len;
    for (int attempt = 0; attempt < 4; attempt++) {
        size_t n;
        if (!pick_aside(real, base, aside, MAX_PATH)) break;
        if (!to_utf8_strict(aside, ua, sizeof(ua))) break;
        n = wd_idx >= 0 ? updplan_journal_wd(line, sizeof(line), wd_idx, ua, newf, oldf)
                        : updplan_journal_exeaside(line, sizeof(line), ua);
        g_journal_len = mark;
        if (!n || !journal_append(line, n)) { st = (LONG)0xC0000001L; break; }   /* not journaled, not moved */
        st = rename_in_st(f, dirh, aside, 0);
        if (st >= 0) return st;
        if (st != UPD_ST_NAME_COLLISION) break;        /* only a name collision is worth another try */
    }
    g_journal_len = mark;
    return st;
}

#ifdef UPD_TEST
/* tests/upd_swap_test.c: plays the other process at these points (step,
 * the folder, the exe's name; for UPD_STEP_WD_* the WinDivert file's name) */
enum { UPD_STEP_UNLOCKED = 1, UPD_STEP_MOVED_ASIDE, UPD_STEP_NEW_IN_PLACE, UPD_STEP_WD_WRITTEN,
       UPD_STEP_WD_ASIDE, UPD_STEP_WD_IN_PLACE, UPD_STEP_EXE_WRITTEN };
void upd_test_hook(int step, const wchar_t *real, const wchar_t *base);
#define UPD_HOOK(step) upd_test_hook((step), real, base)
#define UPD_HOOK_WD(step, name) upd_test_hook((step), real, (name))
/* stage folders in a test are the user's: sys_secure_dir would need admin */
static int (*stage_secure)(const wchar_t *dir, int users_read) = sys_secure_dir;
#define STAGE_SECURE(d) stage_secure((d), 0)
#else
#define UPD_HOOK(step) ((void)0)
#define UPD_HOOK_WD(step, name) ((void)0)
#define STAGE_SECURE(d) sys_secure_dir((d), 0)
#endif

/* How long a WinDivert file may stay held (by the engine that just exited,
 * a scanner) before the update gives up for now and keeps it staged. */
#define WD_BUSY_MS 3000
/* How long a file of the new version may stay held after its process was
 * ended (rollback). */
#define ROLLBACK_BUSY_MS 5000

/* ---------- the install transaction ---------- */
/* One WinDivert file the update changed. */
typedef struct {
    wchar_t name[32];
    HANDLE old_h;                       /* the previous file under its aside name (REPLACE), else invalid */
    HANDLE new_h;                       /* the new file: read, sharing reads */
    BY_HANDLE_FILE_INFORMATION new_fi;
} upd_wd_t;

struct upd_txn {
    HANDLE dirh;
    wchar_t real[MAX_PATH * 2], base[MAX_PATH];
    HANDLE old_exe;                     /* the previous exe under its aside name: read + DELETE, sharing reads */
    HANDLE lock;                        /* the new exe: read, sharing reads */
    BY_HANDLE_FILE_INFORMATION new_fi;
    int nwd;
    upd_wd_t wd[3];
    unsigned char *data[UPD_NITEMS];    /* the package (texts replaced at commit) */
    size_t dlen[UPD_NITEMS];
};

/*
 * Takes away the new file at real\name (the file whose ID is fi; its own
 * handle already closed) and puts old (if valid) back under the name. The
 * new file is renamed aside, not deleted: a driver or exe image that is
 * still mapped can be renamed but not deleted; the aside name is removed by
 * sys_update_cleanup. Returns 1 when the name holds the old file again (or,
 * without an old one, is free of ours).
 */
static int undo_place(HANDLE dirh, const wchar_t *real, const wchar_t *name, const BY_HANDLE_FILE_INFORMATION *fi,
                      HANDLE old) {
    wchar_t path[MAX_PATH];
    HANDLE h;
    if (!path_join(path, MAX_PATH, real, name)) return 0;
    h = open_for_move(path, fi, ROLLBACK_BUSY_MS, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        LONG st = rename_aside(h, dirh, name);
        CloseHandle(h);
        if (st < 0 && old == INVALID_HANDLE_VALUE) return 0;
    } else if (old == INVALID_HANDLE_VALUE) {
        /* gone already, or another file by now: not ours to remove */
        DWORD a = GetFileAttributesW(path);
        return a == INVALID_FILE_ATTRIBUTES;
    }
    if (old == INVALID_HANDLE_VALUE) return 1;
    return put_back(old, dirh, real, name);
}

/* Undoes the WinDivert files of t from the last one; 1 if all are back. */
static int wd_undo(upd_txn_t *t) {
    int ok = 1;
    while (t->nwd > 0) {
        upd_wd_t *w = &t->wd[--t->nwd];
        if (w->new_h != INVALID_HANDLE_VALUE) { CloseHandle(w->new_h); w->new_h = INVALID_HANDLE_VALUE; }
        if (!undo_place(t->dirh, t->real, w->name, &w->new_fi, w->old_h)) ok = 0;
        if (w->old_h != INVALID_HANDLE_VALUE) { CloseHandle(w->old_h); w->old_h = INVALID_HANDLE_VALUE; }
    }
    return ok;
}

/*
 * Puts data under t->real\name: REPLACE moves the file there aside first
 * (kept open in w->old_h so it can come back), ADD expects the name free.
 * The new file is written under "<name>.upd-new", renamed in, then reopened
 * read-only sharing only reads (w->new_h: nobody writes, renames or deletes
 * it until commit) and compared byte by byte. 1 done (w filled), 0 nothing
 * changed; *busy: the old file stayed held (in use) - worth another try
 * later.
 */
static int wd_place(upd_txn_t *t, int idx, const wchar_t *name, int replace, const unsigned char *data, size_t len,
                    upd_wd_t *w, int *busy, const char **why) {
    wchar_t tmp[MAX_PATH], path[MAX_PATH], fp[MAX_PATH * 2];
    const wchar_t *real = t->real;
    BY_HANDLE_FILE_INFORMATION fi;
    HANDLE hw, ho = INVALID_HANDLE_VALUE, h;
    updplan_fid_t nf, of;
    char line[512];
    size_t ln;
    int sharing = 0;
    ZeroMemory(w, sizeof(*w));
    w->old_h = w->new_h = INVALID_HANDLE_VALUE;
    if (wcslen(name) >= 32 || !wfmt(tmp, MAX_PATH, L"%ls.upd-new", name) || !path_join(path, MAX_PATH, real, name)) {
        *why = "WinDivert file name";
        return 0;
    }
    wcscpy(w->name, name);
    memset(&nf, 0, sizeof(nf));
    memset(&of, 0, sizeof(of));
    /* the identities go into the journal (none in a test without a stage folder) */
    if ((hw = write_new(real, tmp, data, len, 1)) == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(hw, &w->new_fi) ||
        (g_journal_real[0] && !fid_of_data(&w->new_fi, data, len, &nf))) {
        if (hw != INVALID_HANDLE_VALUE) discard(hw);
        *why = "write WinDivert file";
        return 0;
    }
    UPD_HOOK_WD(UPD_STEP_WD_WRITTEN, name);
    if (replace) {
        /* the old file's identity is taken on the handle that moves it
         * (sharing only reads: it cannot change until it is aside) */
        ho = open_for_move(path, NULL, WD_BUSY_MS, &sharing);
        if (ho == INVALID_HANDLE_VALUE || (g_journal_real[0] && !fid_of_handle(ho, &of)) ||
            rename_aside_logged(ho, t->dirh, real, name, idx, &nf, &of) < 0) {
            if (ho != INVALID_HANDLE_VALUE) CloseHandle(ho);
            discard(hw);
            if (sharing) *busy = 1;
            *why = sharing ? "WinDivert file in use" : "move WinDivert file aside";
            return 0;
        }
        UPD_HOOK_WD(UPD_STEP_WD_ASIDE, name);
    } else if (!(ln = updplan_journal_wd(line, sizeof(line), idx, NULL, &nf, NULL)) || !journal_append(line, ln)) {
        discard(hw);
        *why = "journal";
        return 0;
    }
    if (!rename_in(hw, t->dirh, name, 0)) {
        discard(hw);
        if (ho != INVALID_HANDLE_VALUE && !put_back(ho, t->dirh, real, name)) {
            *why = "WinDivert file could not be put back";
            w->old_h = ho;                     /* the caller reports it; kept as <name>.<n>.old */
            return -1;
        }
        if (ho != INVALID_HANDLE_VALUE) CloseHandle(ho);
        *why = "move WinDivert file in place";
        return 0;
    }
    CloseHandle(hw);                           /* write access must go before the read lock */
    UPD_HOOK_WD(UPD_STEP_WD_IN_PLACE, name);
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(h, &fi) || !same_file(&fi, &w->new_fi) ||
        fi.nNumberOfLinks != 1 || (fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
        !final_path(h, fp, MAX_PATH * 2) || _wcsicmp(fp, path) != 0 || !handle_equals(h, data, len)) {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        if (!undo_place(t->dirh, real, name, &w->new_fi, ho)) {
            *why = "WinDivert file changed after writing; the old one could not be put back";
            w->old_h = ho;
            return -1;
        }
        if (ho != INVALID_HANDLE_VALUE) CloseHandle(ho);
        *why = "WinDivert file changed or held open after writing";
        return 0;
    }
    w->old_h = ho;
    w->new_h = h;
    return 1;
}

/* Frees a transaction (handles closed; files stay as they are). */
static void txn_free(upd_txn_t *t) {
    if (!t) return;
    for (int i = 0; i < t->nwd; i++) {
        if (t->wd[i].old_h != INVALID_HANDLE_VALUE) CloseHandle(t->wd[i].old_h);
        if (t->wd[i].new_h != INVALID_HANDLE_VALUE) CloseHandle(t->wd[i].new_h);
    }
    if (t->old_exe != INVALID_HANDLE_VALUE) CloseHandle(t->old_exe);
    if (t->lock != INVALID_HANDLE_VALUE) CloseHandle(t->lock);
    if (t->dirh != INVALID_HANDLE_VALUE) CloseHandle(t->dirh);
    for (int i = 0; i < UPD_NITEMS; i++) free(t->data[i]);
    free(t);
}

/* The driver WinDivert loads on this system (index into UPD_ITEMS). */
static int needed_driver_index(void) {
    return wcscmp(install_needed_driver(), L"WinDivert32.sys") == 0 ? UPDPLAN_IDX_SYS32 : UPDPLAN_IDX_SYS64;
}

/*
 * Installs the checked package (data/dlen as in UPD_ITEMS, data[0] = the
 * exe; the transaction takes the buffers over, also on failure) into the
 * folder the running exe is in. The engine must be stopped.
 * self_exe: the running exe's lock (read, no write/delete sharing). app.c's
 * lock_self_exe opens it read-only - and must stay that way: a freshly
 * updated process locks its exe while the old one still holds the update
 * lock - so it is closed and re-opened with DELETE access for the move. The
 * handle handed back after a failed update already has DELETE access; such
 * a handle is used for the move directly.
 *
 * Order: the new exe is written under a temporary name; the WinDivert files
 * the package changes (updplan_swap_plan) are swapped one by one (old ones
 * moved aside and kept open, new ones placed and verified); then the exe is
 * swapped. Any failure before the end undoes everything done so far, so the
 * folder never holds a new exe with old WinDivert files or the other way
 * round. Texts (licences, read-me) are only replaced by sys_update_commit.
 *
 * Invariant for the exe: from the moment the running exe is moved aside
 * until the end, a handle to it (sharing only reads) stays open, so it
 * cannot be changed, replaced or held by anyone else, and every failure
 * puts it back under its name - replacing or moving away whatever sits
 * there - and keeps that handle as the new lock.
 *
 * Returns 1 with *txn_out (new files in place, old ones kept aside and open:
 * sys_update_commit or sys_update_rollback); 0 failed, everything as before,
 * *self_exe valid (*busy: a WinDivert file was in use - keep the update
 * staged and try again when nothing is loaded); -1 refused (the package lacks
 * WinDivert.dll or this system's driver), nothing touched; -2 the running exe
 * (or a WinDivert file) could not be put back or the exe could not be locked
 * again: *self_exe invalid, the folder's state is not verified - see
 * sys_update_recover.
 */
static int upd_install_files(HANDLE *self_exe, const wchar_t *running_exe, unsigned char *data[],
                             const size_t dlen[], upd_txn_t **txn_out, int *busy, const char **why) {
    static char why_buf[160];
    wchar_t tmp[MAX_PATH], cur[MAX_PATH], wname[64], fp[MAX_PATH * 2];
    wchar_t *real, *base;
    const wchar_t *slash;
    BY_HANDLE_FILE_INFORMATION self_fi, fi;
    HANDLE hn = INVALID_HANDLE_VALUE, ho = INVALID_HANDLE_VALUE, lock;
    int in_zip[UPD_NITEMS], folder[UPD_NITEMS], action[UPD_NITEMS];
    LONG st;
    int rc = 0;
    upd_txn_t *t;

    *txn_out = NULL;
    *busy = 0;
    *why = "";
    if (!(t = (upd_txn_t *)calloc(1, sizeof(*t)))) {
        for (int i = 0; i < UPD_NITEMS; i++) { free(data[i]); data[i] = NULL; }
        *why = "out of memory";
        return 0;
    }
    t->old_exe = t->lock = t->dirh = INVALID_HANDLE_VALUE;
    for (int i = 0; i < UPD_NITEMS; i++) { t->data[i] = data[i]; t->dlen[i] = dlen[i]; data[i] = NULL; }
    real = t->real;
    base = t->base;

    /* 1. where we run from: the folder (it cannot be renamed while our lock
     * on the exe inside it is open, see open_dir_real), and the exe's real
     * (long) name in it taken from its locked handle - the start path may
     * use 8.3 names */
    if ((t->dirh = open_update_dir(running_exe, real, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) {
        *why = "open folder";
        goto out;
    }
    if (!final_path(*self_exe, fp, MAX_PATH * 2) || !path_within(fp, real, 0) ||
        !(slash = wcsrchr(fp, L'\\')) || slash != fp + wcslen(real) || wcslen(slash + 1) + 24 >= MAX_PATH) {
        *why = "exe path";
        goto out;
    }
    wcscpy(base, slash + 1);
    if (!path_join(cur, MAX_PATH, real, base) || !wfmt(tmp, MAX_PATH, L"%ls.upd-new", base)) {
        *why = "exe path";
        goto out;
    }

    /* 2. which WinDivert files change: the zip is checked against
     * SHA256SUMS.txt like the exe, so its WinDivert files are trusted as
     * much; the set must be complete for this system */
    for (int i = 0; i < UPD_NITEMS; i++) {
        wchar_t p[MAX_PATH];
        DWORD attr;
        in_zip[i] = t->data[i] != NULL;
        folder[i] = UPDPLAN_F_ABSENT;
        if (UPD_ITEMS[i].kind != UPDPLAN_WINDIVERT) continue;
        item_wname(i, wname, 64);
        if (!path_join(p, MAX_PATH, real, wname)) { *why = "exe path"; goto out; }
        attr = GetFileAttributesW(p);
        if (attr == INVALID_FILE_ATTRIBUTES &&
            (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND))
            continue;
        /* present (or not readable): same bytes, or it is replaced */
        folder[i] = t->data[i] && file_equals(real, wname, t->data[i], t->dlen[i]) ? UPDPLAN_F_SAME : UPDPLAN_F_DIFFERS;
    }
    if (!updplan_swap_plan(in_zip, folder, needed_driver_index(), action)) {
        *why = "package lacks WinDivert.dll or this system's driver";
        rc = -1;
        goto out;
    }

    /* 3. the new exe, written under a temporary name (no sharing) */
    if ((hn = write_new(real, tmp, t->data[0], t->dlen[0], 1)) == INVALID_HANDLE_VALUE ||
        !GetFileInformationByHandle(hn, &t->new_fi)) {
        *why = "write exe";
        goto out;
    }
    if (!GetFileInformationByHandle(*self_exe, &self_fi)) { *why = "self info"; goto out; }
    UPD_HOOK(UPD_STEP_EXE_WRITTEN);

    /* the journal first: from here on files change */
    if (!journal_begin(real, base, *self_exe, &t->new_fi, t->data[0], t->dlen[0])) { *why = "journal"; goto out; }

    /* 4. the WinDivert files, all or nothing */
    for (int i = 0; i < UPD_NITEMS; i++) {
        int r;
        if (action[i] != UPDPLAN_A_REPLACE && action[i] != UPDPLAN_A_ADD) continue;
        item_wname(i, wname, 64);
        r = wd_place(t, i, wname, action[i] == UPDPLAN_A_REPLACE, t->data[i], t->dlen[i], &t->wd[t->nwd], busy, why);
        if (r == 1) { t->nwd++; continue; }
        if (r < 0) {
            /* a WinDivert file could not be put back: undo the others, the
             * exe was not touched (it is still the running one, locked) */
            t->nwd++;
            wd_undo(t);
            snprintf(why_buf, sizeof(why_buf), "%s", *why);
            *why = why_buf;
            rc = -2;
            CloseHandle(*self_exe);
            *self_exe = INVALID_HANDLE_VALUE;
            goto out;
        }
        if (!wd_undo(t)) {
            *why = "WinDivert files could not be put back";
            rc = -2;
            CloseHandle(*self_exe);
            *self_exe = INVALID_HANDLE_VALUE;
        }
        goto out;
    }

    /* 5. the running exe moved aside; ho stays open until commit/rollback */
    st = rename_aside_logged(*self_exe, t->dirh, real, base, -1, NULL, NULL);
    if (st >= 0) {
        ho = *self_exe;                     /* DELETE access (handed back by a failed
                                             * update): no unlocked moment at all */
        *self_exe = INVALID_HANDLE_VALUE;
    } else if (st == UPD_ST_ACCESS_DENIED) {   /* lock_self_exe's read-only lock */
        /* it denies delete sharing, so it must go before a DELETE handle can
         * be opened; the gap is closed again by open_for_move, which shares
         * only reads */
        CloseHandle(*self_exe);
        *self_exe = INVALID_HANDLE_VALUE;
        UPD_HOOK(UPD_STEP_UNLOCKED);
        ho = open_for_move(cur, &self_fi, 1000, NULL);
        if (ho == INVALID_HANDLE_VALUE) {
            *why = "running exe busy or not found in its folder";
            *self_exe = relock_self(running_exe, &self_fi);
            if (*self_exe == INVALID_HANDLE_VALUE) {
                *why = "running exe busy or replaced; it could not be locked again";
                rc = -2;
            }
            goto undo_wd;
        }
        if (rename_aside_logged(ho, t->dirh, real, base, -1, NULL, NULL) < 0) {
            *why = "move running exe aside";
            *self_exe = ho;                 /* reads shared only: a valid lock */
            ho = INVALID_HANDLE_VALUE;
            goto undo_wd;
        }
    } else {
        *why = "move running exe aside";    /* nothing moved, *self_exe untouched */
        goto undo_wd;
    }
    UPD_HOOK(UPD_STEP_MOVED_ASIDE);

    /* 6. the new exe under the exe's name */
    if (!rename_in(hn, t->dirh, base, 0)) { *why = "move new exe in place"; goto restore; }
    CloseHandle(hn);                        /* write access must go before the lock below */
    hn = INVALID_HANDLE_VALUE;
    UPD_HOOK(UPD_STEP_NEW_IN_PLACE);

    /* 7. the file that will be started: our file (same ID), locked against
     * changes, one link, no reparse point, at the exe's path, same bytes */
    lock = CreateFileW(cur, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (lock == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(lock, &fi) || !same_file(&fi, &t->new_fi) ||
        fi.nNumberOfLinks != 1 || (fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
        !final_path(lock, fp, MAX_PATH * 2) || _wcsicmp(fp, cur) != 0 || !handle_equals(lock, t->data[0], t->dlen[0])) {
        if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
        *why = "new exe changed or held open after writing";
        goto restore;
    }
    t->old_exe = ho;                        /* kept for a rollback */
    ho = INVALID_HANDLE_VALUE;
    t->lock = lock;
    *txn_out = t;
    t = NULL;
    rc = 1;
    goto out;

restore:
    /* our new file goes (by its handle, wherever it is named now) and the
     * original comes back under its name; ho then is the lock again */
    if (hn != INVALID_HANDLE_VALUE) { discard(hn); hn = INVALID_HANDLE_VALUE; }
    if (put_back(ho, t->dirh, real, base)) {
        *self_exe = ho;
        ho = INVALID_HANDLE_VALUE;
    } else {
        snprintf(why_buf, sizeof(why_buf), "%s; the running exe could not be put back", *why);
        *why = why_buf;
        rc = -2;
    }
undo_wd:
    if (!wd_undo(t) && rc == 0) {
        /* the exe is the old one again, but WinDivert is not: never mix */
        snprintf(why_buf, sizeof(why_buf), "%s; WinDivert files could not be put back", *why);
        *why = why_buf;
        if (*self_exe != INVALID_HANDLE_VALUE) { CloseHandle(*self_exe); *self_exe = INVALID_HANDLE_VALUE; }
        rc = -2;
    }
out:
    if (hn != INVALID_HANDLE_VALUE) discard(hn);
    if (ho != INVALID_HANDLE_VALUE) CloseHandle(ho);
    if (t) txn_free(t);
    /* undone (or nothing done): no open transaction; -2 keeps the journal
     * for the next start; 1 keeps it until commit or rollback */
    if (rc == 0 || rc == -1) journal_end();
    return rc;
}

void *sys_update_txn_lock(upd_txn_t *txn) {
    return txn ? (void *)txn->lock : INVALID_HANDLE_VALUE;
}

void sys_update_commit(upd_txn_t *t) {
    wchar_t wname[64];
    if (!t) return;
    /* texts (licences, read-me), only now: best effort */
    for (int i = 0; i < UPD_NITEMS; i++) {
        if (UPD_ITEMS[i].kind != UPDPLAN_TEXT || !t->data[i]) continue;
        item_wname(i, wname, 64);
        replace_file(t->dirh, t->real, wname, t->data[i], t->dlen[i]);
    }
    /* the previous files stay as <name>.<n>.old (sys_update_cleanup) */
    txn_free(t);
    journal_end();
}

int sys_update_rollback(upd_txn_t *t, void **self_exe, const char **why) {
    int ok;
    *self_exe = INVALID_HANDLE_VALUE;
    *why = "";
    if (!t) { *why = "no update"; return 0; }
    /* the exe first: the old one comes back under its name and its handle
     * (read + DELETE, sharing reads) is the lock again */
    CloseHandle(t->lock);
    t->lock = INVALID_HANDLE_VALUE;
    ok = undo_place(t->dirh, t->real, t->base, &t->new_fi, t->old_exe);
    if (ok) {
        *self_exe = t->old_exe;
        t->old_exe = INVALID_HANDLE_VALUE;
    } else {
        *why = "the previous exe could not be put back";
    }
    if (!wd_undo(t)) {
        if (ok) *why = "the previous WinDivert files could not be put back";
        ok = 0;
    }
    txn_free(t);
    if (ok) journal_end();     /* else the next start repairs what it can */
    return ok;
}

/* ---------- the staged update (admin-only folder) ---------- */
/*
 * Stage 1 writes the verified package files and a manifest (updplan.h) into
 * the stage folder (%ProgramData%\TurkishDPI\update, admin-only: secured by
 * sys_secure_dir, which also removes anything not owned by Administrators
 * or SYSTEM). The manifest is also kept in memory: stage 2 installs only
 * files whose size and SHA-256 match it (and the copy in memory, when this
 * process staged them), so a file changed or swapped since stage 1 is never
 * installed; anything that does not match is removed and fetched again.
 */
#define STAGE_MANIFEST L"staged.txt"
static SRWLOCK g_stage_lock = SRWLOCK_INIT;
/* The stage folder's files: the update thread writes them while the
 * controller may be reading them for an install. Held around every write,
 * read and clear of the folder (never around a download); not re-entrant. */
static SRWLOCK g_stage_files = SRWLOCK_INIT;
#define STAGE_FILES_LOCK()   AcquireSRWLockExclusive(&g_stage_files)
#define STAGE_FILES_UNLOCK() ReleaseSRWLockExclusive(&g_stage_files)
static volatile LONG g_stage_stopped;   /* sys_update_stage_stop: no stage write any more */
static updplan_manifest_t g_stage_mem;
static int g_stage_mem_valid;

/* Reads dir\name (a plain single-link file, read while nobody may write it)
 * into a malloc'ed buffer of at most cap bytes. */
static int read_plain(const wchar_t *real, const wchar_t *name, size_t cap, unsigned char **out, size_t *len) {
    wchar_t path[MAX_PATH];
    BY_HANDLE_FILE_INFORMATION fi;
    LARGE_INTEGER size;
    unsigned char *buf = NULL;
    size_t pos = 0;
    HANDLE h;
    *out = NULL;
    *len = 0;
    if (!path_join(path, MAX_PATH, real, name)) return 0;
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    if (!GetFileInformationByHandle(h, &fi) || fi.nNumberOfLinks != 1 ||
        (fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
        !GetFileSizeEx(h, &size) || size.QuadPart < 0 || (unsigned long long)size.QuadPart > cap ||
        !(buf = (unsigned char *)malloc((size_t)size.QuadPart + 1))) {
        CloseHandle(h);
        return 0;
    }
    while (pos < (size_t)size.QuadPart) {
        DWORD want = (DWORD)((size_t)size.QuadPart - pos > (1u << 20) ? (1u << 20) : (size_t)size.QuadPart - pos), got = 0;
        if (!ReadFile(h, buf + pos, want, &got, NULL) || got != want) { free(buf); CloseHandle(h); return 0; }
        pos += got;
    }
    CloseHandle(h);
    *out = buf;
    *len = pos;
    return 1;
}

/* Removes every entry of the stage folder (files by handle, our own
 * subfolders by delete_tree_in; never following links). */
static void stage_clear(const wchar_t *real) {
    wchar_t pat[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    if (!path_join(pat, MAX_PATH, real, L"*")) return;
    f = FindFirstFileW(pat, &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (!path_join(path, MAX_PATH, real, fd.cFileName)) continue;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            delete_tree_in(path, real, 0);
        else
            delete_object(path, real, 0);
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}

static void stage_mem_set(const updplan_manifest_t *m) {
    AcquireSRWLockExclusive(&g_stage_lock);
    if (m) g_stage_mem = *m;
    g_stage_mem_valid = m != NULL;
    ReleaseSRWLockExclusive(&g_stage_lock);
}

/* 1 if m agrees with the copy kept in memory (or there is none). */
static int stage_mem_agrees(const updplan_manifest_t *m) {
    int ok;
    AcquireSRWLockShared(&g_stage_lock);
    ok = !g_stage_mem_valid || updplan_manifest_equal(&g_stage_mem, m);
    ReleaseSRWLockShared(&g_stage_lock);
    return ok;
}

void sys_update_unstage(const wchar_t *stage_dir) {
    wchar_t real[MAX_PATH * 2];
    HANDLE dirh;
    STAGE_FILES_LOCK();
    stage_mem_set(NULL);
    dirh = open_dir_real(stage_dir, real, MAX_PATH * 2);
    if (dirh != INVALID_HANDLE_VALUE) {
        stage_clear(real);
        CloseHandle(dirh);
    }
    STAGE_FILES_UNLOCK();
}

/*
 * Checks a package (data/dlen as UPD_ITEMS) for this build: the exe is for
 * this CPU, its file version is exactly the tag's and newer than this build
 * (a release built from an un-bumped version.h would otherwise update every
 * user in a loop; an older exe under a newer tag would be a downgrade; the
 * build number is not compared).
 */
static int package_ok(const char *tag, unsigned char *const data[], const size_t dlen[], const char **why) {
    uint64_t tag_ver = 0, exe_ver;
    if (!upd_tag_parse(tag, &tag_ver)) { *why = "bad tag"; return 0; }
    if (!data[0]) { *why = "no exe in package"; return 0; }
    if (upd_pe_machine(data[0], dlen[0]) != UPD_MACHINE) { *why = "exe for another CPU"; return 0; }
    exe_ver = upd_pe_file_version(data[0], dlen[0]);
    if ((exe_ver & ~0xFFFFull) != tag_ver) { *why = "exe version differs from the tag"; return 0; }
    if (tag_ver <= THIS_VERSION()) { *why = "release is not newer than this version"; return 0; }
    return 1;
}

/*
 * Reads the staged update: manifest (agreeing with the memory copy), every
 * file it lists with exactly its size and SHA-256, nothing else trusted.
 * data[i] malloc'ed (caller frees) or NULL. 1 ok (m filled), 0 not.
 */
static int stage_read(const wchar_t *real, updplan_manifest_t *m, unsigned char *data[], size_t dlen[],
                      const char **why) {
    unsigned char *txt = NULL, sha[32];
    size_t tl = 0;
    wchar_t wname[64];
    for (int i = 0; i < UPD_NITEMS; i++) { data[i] = NULL; dlen[i] = 0; }
    if (!read_plain(real, STAGE_MANIFEST, UPDPLAN_MANIFEST_MAX, &txt, &tl)) { *why = "no staged update"; return 0; }
    if (!updplan_manifest_parse((const char *)txt, tl, m)) { free(txt); *why = "staged manifest broken"; return 0; }
    free(txt);
    if (!stage_mem_agrees(m)) { *why = "staged manifest changed"; return 0; }
    for (int i = 0; i < UPD_NITEMS; i++) {
        if (!m->have[i]) continue;
        item_wname(i, wname, 64);
        if (!read_plain(real, wname, UPD_MAX_ENTRY, &data[i], &dlen[i]) || dlen[i] != m->size[i] ||
            !sha256_mem(data[i], dlen[i], sha) || memcmp(sha, m->sha[i], 32)) {
            for (int k = 0; k <= i; k++) { free(data[k]); data[k] = NULL; }
            *why = "staged file changed or missing";
            return 0;
        }
    }
    return 1;
}

/* Writes the package into the (cleared, secured) stage folder; the
 * manifest last, under a temporary name renamed in. */
static int stage_write(const wchar_t *stage_dir, const char *tag, unsigned char *const data[], const size_t dlen[],
                       const char **why) {
    wchar_t real[MAX_PATH * 2], wname[64];
    char txt[UPDPLAN_MANIFEST_MAX];
    updplan_manifest_t m;
    size_t tl;
    HANDLE dirh, h;
    int ok = 0;
    stage_mem_set(NULL);
    if (g_stage_stopped) { *why = "stopped (exit or uninstall)"; return 0; }
    if (!STAGE_SECURE(stage_dir)) { *why = "stage folder not secure"; return 0; }
    if ((dirh = open_dir_real(stage_dir, real, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) { *why = "open stage folder"; return 0; }
    stage_clear(real);
    memset(&m, 0, sizeof(m));
    snprintf(m.tag, sizeof(m.tag), "%s", tag);
    for (int i = 0; i < UPD_NITEMS; i++) {
        if (!data[i]) continue;
        if (!dlen[i] || dlen[i] > UPD_MAX_ENTRY || !sha256_mem(data[i], dlen[i], m.sha[i])) { *why = "hash staged file"; goto out; }
        item_wname(i, wname, 64);
        if ((h = write_new(real, wname, data[i], dlen[i], 0)) == INVALID_HANDLE_VALUE) { *why = "write staged file"; goto out; }
        CloseHandle(h);
        m.have[i] = 1;
        m.size[i] = (uint32_t)dlen[i];
    }
    if (!(tl = updplan_manifest_write(&m, txt, sizeof(txt)))) { *why = "staged manifest"; goto out; }
    if ((h = write_new(real, STAGE_MANIFEST L".new", (const unsigned char *)txt, tl, 0)) == INVALID_HANDLE_VALUE) {
        *why = "write staged manifest";
        goto out;
    }
    if (!rename_in(h, dirh, STAGE_MANIFEST, 1)) { discard(h); *why = "write staged manifest"; goto out; }
    CloseHandle(h);
    stage_mem_set(&m);
    ok = 1;
out:
    if (!ok) stage_clear(real);
    CloseHandle(dirh);
    return ok;
}

/*
 * Stage 1 download: SHA256SUMS.txt and the package, the package's SHA-256
 * checked against it, the UPD_ITEMS extracted (data[i] malloc'ed or NULL
 * when absent; caller frees) and checked (package_ok). 1 ok, 0 failed (why).
 * The update thread only (http_get).
 */
static int upd_fetch(const char *tag, unsigned char *data[], size_t dlen[], const char **why) {
    char path[256], asset[96];
    unsigned char *sums = NULL, *zip = NULL, want[32], got[32];
    size_t sums_len = 0, zip_len = 0;
    static char why_buf[96];   /* update thread only */
    const char *detail = "";
    int ok = 0;

    if (!upd_tag_ok(tag)) { *why = "bad tag"; return 0; }
    snprintf(asset, sizeof(asset), "TurkishDPI-%s-" UPD_ARCH ".zip", tag);

    /* checksums, then the package, checked against them */
    snprintf(path, sizeof(path), TURKISHDPI_REPO_PATH_A "/releases/download/%s/SHA256SUMS.txt", tag);
    if (http_get(path, 64 * 1024, 30 * 1000, &sums, &sums_len, &detail) != HG_OK) {
        snprintf(why_buf, sizeof(why_buf), "download SHA256SUMS.txt: %s", detail);
        *why = why_buf;
        goto out;
    }
    if (!upd_sums_find((const char *)sums, sums_len, asset, want)) { *why = "zip not in SHA256SUMS.txt"; goto out; }
    snprintf(path, sizeof(path), TURKISHDPI_REPO_PATH_A "/releases/download/%s/%s", tag, asset);
    if (http_get(path, 64u * 1024 * 1024, 3 * 60 * 1000, &zip, &zip_len, &detail) != HG_OK) {
        snprintf(why_buf, sizeof(why_buf), "download zip: %s", detail);
        *why = why_buf;
        goto out;
    }
    if (!sha256_mem(zip, zip_len, got) || memcmp(want, got, 32) != 0) { *why = "zip SHA-256 mismatch"; goto out; }

    /* the files we take from it */
    for (size_t i = 0; i < UPD_NITEMS; i++) {
        int e = upd_zip_extract(zip, zip_len, UPD_ITEMS[i].name, &data[i], &dlen[i]);
        if (e < 0) { *why = "broken zip"; goto out; }
        if (e == 0 && UPD_ITEMS[i].kind == UPDPLAN_EXE) { *why = "no exe in zip"; goto out; }
    }
    ok = package_ok(tag, data, dlen, why);
out:
    free(zip);
    free(sums);
    return ok;
}

int sys_update_stage(const wchar_t *tag_w, const wchar_t *stage_dir, const char **why) {
    char tag[32];
    unsigned char *data[UPD_NITEMS];
    size_t dlen[UPD_NITEMS];
    int ok = 0;
    *why = "";
    memset(data, 0, sizeof(data));
    memset(dlen, 0, sizeof(dlen));
    if (!WideCharToMultiByte(CP_UTF8, 0, tag_w, -1, tag, sizeof(tag), NULL, NULL) || !upd_tag_ok(tag)) {
        *why = "bad tag";
        return 0;
    }
    if (upd_fetch(tag, data, dlen, why)) {
        STAGE_FILES_LOCK();
        ok = stage_write(stage_dir, tag, data, dlen, why);
        STAGE_FILES_UNLOCK();
    }
    for (size_t i = 0; i < UPD_NITEMS; i++) free(data[i]);
    return ok;
}

int sys_update_staged(const wchar_t *stage_dir, wchar_t *tag_out, size_t cap) {
    wchar_t real[MAX_PATH * 2];
    unsigned char *data[UPD_NITEMS];
    size_t dlen[UPD_NITEMS];
    updplan_manifest_t m;
    const char *why = "";
    HANDLE dirh;
    int ok = 0;
    if (cap) tag_out[0] = 0;
    {   /* nothing staged (no folder, or no manifest in it): nothing to secure
         * or read - the cheap path of every start. A folder without a
         * manifest may hold leftovers: the next stage write clears them. */
        wchar_t mp[MAX_PATH];
        if (GetFileAttributesW(stage_dir) == INVALID_FILE_ATTRIBUTES ||
            !path_join(mp, MAX_PATH, stage_dir, STAGE_MANIFEST) || GetFileAttributesW(mp) == INVALID_FILE_ATTRIBUTES) {
            stage_mem_set(NULL);
            return 0;
        }
    }
    STAGE_FILES_LOCK();
    if (!STAGE_SECURE(stage_dir) ||
        (dirh = open_dir_real(stage_dir, real, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) {
        STAGE_FILES_UNLOCK();
        return 0;
    }
    if (stage_read(real, &m, data, dlen, &why)) {
        ok = package_ok(m.tag, data, dlen, &why) && cap > 0 &&
             MultiByteToWideChar(CP_UTF8, 0, m.tag, -1, tag_out, (int)cap) > 0;
        for (int i = 0; i < UPD_NITEMS; i++) free(data[i]);
    }
    if (!ok) {
        /* anything there that does not verify (or is not newer any more) goes */
        stage_clear(real);
        stage_mem_set(NULL);
        if (cap) tag_out[0] = 0;
    }
    CloseHandle(dirh);
    STAGE_FILES_UNLOCK();
    return ok;
}

int sys_update_install_staged(const wchar_t *stage_dir, void **self_exe, const wchar_t *running_exe,
                              upd_txn_t **txn, int *busy, const char **why) {
    wchar_t real[MAX_PATH * 2];
    unsigned char *data[UPD_NITEMS];
    size_t dlen[UPD_NITEMS];
    updplan_manifest_t m;
    HANDLE dirh;
    int rc;
    *txn = NULL;
    *busy = 0;
    *why = "";
    STAGE_FILES_LOCK();
    if (!STAGE_SECURE(stage_dir)) { STAGE_FILES_UNLOCK(); *why = "stage folder not secure"; return 0; }
    if ((dirh = open_dir_real(stage_dir, real, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) {
        STAGE_FILES_UNLOCK();
        *why = "no staged update";
        return 0;
    }
    if (!stage_read(real, &m, data, dlen, why) || !package_ok(m.tag, data, dlen, why)) {
        for (int i = 0; i < UPD_NITEMS; i++) { free(data[i]); data[i] = NULL; }
        stage_clear(real);                    /* fetched again by the next check */
        stage_mem_set(NULL);
        CloseHandle(dirh);
        STAGE_FILES_UNLOCK();
        return 0;
    }
    CloseHandle(dirh);
    STAGE_FILES_UNLOCK();                     /* the files are in memory now */
    wcsncpy(g_journal_dir, stage_dir, MAX_PATH - 1);
    g_journal_dir[MAX_PATH - 1] = 0;
    snprintf(g_journal_tag, sizeof(g_journal_tag), "%s", m.tag);
    /* takes the buffers over */
    rc = upd_install_files((HANDLE *)self_exe, running_exe, data, dlen, txn, busy, why);
    return rc;
}

/*
 * The last resort after -2: the running exe was moved aside and could not
 * be put back (or locked again). The staged files are still in the
 * admin-only folder and verified: put them in place (whatever sits under
 * the exe's name is moved aside first, if it can be) and lock the new exe.
 * 1 with *lock_out (start it), 0 not possible.
 */
int sys_update_recover(const wchar_t *stage_dir, const wchar_t *running_exe, void **lock_out, const char **why) {
    wchar_t sreal[MAX_PATH * 2], real[MAX_PATH * 2], longp[MAX_PATH], tmp[MAX_PATH], cur[MAX_PATH], wname[64];
    wchar_t fp[MAX_PATH * 2];
    unsigned char *data[UPD_NITEMS];
    size_t dlen[UPD_NITEMS];
    updplan_manifest_t m;
    BY_HANDLE_FILE_INFORMATION nfi, fi;
    const wchar_t *base;
    HANDLE sdir, dirh, hn = INVALID_HANDLE_VALUE, lock;
    int ok = 0;
    memset(&nfi, 0, sizeof(nfi));
    *lock_out = INVALID_HANDLE_VALUE;
    *why = "";
    STAGE_FILES_LOCK();
    if ((sdir = open_dir_real(stage_dir, sreal, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) {
        STAGE_FILES_UNLOCK();
        *why = "no staged update";
        return 0;
    }
    ok = stage_read(sreal, &m, data, dlen, why);
    CloseHandle(sdir);
    STAGE_FILES_UNLOCK();
    if (!ok) return 0;
    ok = 0;
    if (!GetLongPathNameW(running_exe, longp, MAX_PATH) && !GetFullPathNameW(running_exe, MAX_PATH, longp, NULL)) {
        *why = "exe path";
        goto out_free;
    }
    if (!(base = wcsrchr(longp, L'\\')) || !*++base) { *why = "exe path"; goto out_free; }
    if ((dirh = open_update_dir(running_exe, real, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) { *why = "open folder"; goto out_free; }
    if (!path_join(cur, MAX_PATH, real, base) || !wfmt(tmp, MAX_PATH, L"%ls.upd-new", base) ||
        (hn = write_new(real, tmp, data[0], dlen[0], 1)) == INVALID_HANDLE_VALUE) {
        *why = "write exe";
        CloseHandle(dirh);
        goto out_free;
    }
    if (!GetFileInformationByHandle(hn, &nfi)) {
        discard(hn);
        *why = "write exe";
        CloseHandle(dirh);
        goto out_free;
    }
    for (int attempt = 0; attempt < 3 && !ok; attempt++) {
        HANDLE h;
        if (rename_in(hn, dirh, base, 1)) { ok = 1; break; }
        /* something held (with delete sharing) or a directory: aside */
        h = open_entry(cur, DELETE | FILE_READ_ATTRIBUTES);
        if (h == INVALID_HANDLE_VALUE) break;
        if (!final_path(h, fp, MAX_PATH * 2) || _wcsicmp(fp, cur) || rename_aside(h, dirh, base) < 0) {
            CloseHandle(h);
            break;
        }
        CloseHandle(h);
    }
    if (!ok) { discard(hn); *why = "the exe's name stays held"; CloseHandle(dirh); goto out_free; }
    CloseHandle(hn);
    ok = 0;
    lock = CreateFileW(cur, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (lock != INVALID_HANDLE_VALUE && GetFileInformationByHandle(lock, &fi) && same_file(&fi, &nfi) &&
        fi.nNumberOfLinks == 1 && !(fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
        final_path(lock, fp, MAX_PATH * 2) && !_wcsicmp(fp, cur) && handle_equals(lock, data[0], dlen[0])) {
        ok = 1;
        *lock_out = lock;
    } else {
        if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
        *why = "new exe changed after writing";
    }
    if (ok) {
        /* the failed transaction's journal names files that are not there
         * any more (the staged exe is a new file): of no use now */
        journal_end();
        /* WinDivert as the new exe pins it (best effort: the engine refuses
         * mismatching files by itself) */
        for (int i = 0; i < UPD_NITEMS; i++) {
            if (UPD_ITEMS[i].kind != UPDPLAN_WINDIVERT || !data[i]) continue;
            item_wname(i, wname, 64);
            replace_file(dirh, real, wname, data[i], dlen[i]);
        }
    }
    CloseHandle(dirh);
out_free:
    for (int i = 0; i < UPD_NITEMS; i++) free(data[i]);
    return ok;
}

/* ---------- leftovers ---------- */
/* 1 if w[0..n) is one of the UPD_ITEMS names of kind (-1: any), ASCII,
 * case-insensitive. */
static int upd_item_name(const wchar_t *w, size_t n, int kind) {
    for (size_t i = 0; i < UPD_NITEMS; i++) {
        const char *a = UPD_ITEMS[i].name;
        size_t k = 0;
        if (kind >= 0 && UPD_ITEMS[i].kind != kind) continue;
        for (; k < n && a[k]; k++) {
            wchar_t x = w[k], y = (wchar_t)(unsigned char)a[k];
            if (x >= L'A' && x <= L'Z') x = (wchar_t)(x - L'A' + L'a');
            if (y >= L'A' && y <= L'Z') y = (wchar_t)(y - L'A' + L'a');
            if (x != y) break;
        }
        if (k == n && !a[k]) return 1;
    }
    return 0;
}

/*
 * 1 if name is something an update of the exe called base leaves behind:
 * "<base>.<digits>.old" (the previous exe, or whatever squatted the exe's
 * name during a failed update), "<WinDivert file>.<digits>.old" (a previous
 * or rolled-back WinDivert file) or "<n>.upd-new" where n is base or one of
 * the package's file names. Nothing else: the folder may be Downloads.
 */
static int upd_leftover(const wchar_t *name, const wchar_t *base) {
    size_t n = wcslen(name), bl = wcslen(base), d, dot;
    if (n > 8 && !_wcsicmp(name + n - 8, L".upd-new"))
        return (n - 8 == bl && !_wcsnicmp(name, base, bl)) || upd_item_name(name, n - 8, -1);
    if (n < 7 || _wcsicmp(name + n - 4, L".old")) return 0;
    /* <stem>.<1-10 digits>.old */
    for (d = n - 4; d > 0 && name[d - 1] >= L'0' && name[d - 1] <= L'9'; d--) {}
    if (d == n - 4 || n - 4 - d > 10 || d < 2 || name[d - 1] != L'.') return 0;
    dot = d - 1;                               /* the stem is name[0..dot) */
    if (dot == bl && !_wcsnicmp(name, base, bl)) return 1;
    return upd_item_name(name, dot, UPDPLAN_WINDIVERT);
}

/*
 * Which "<name>.<digits>.old" files the cleanup must keep because a journal
 * still in the stage folder may need them (a repair kept for retry puts them
 * back later; deleting them would leave the old exe with the new WinDivert
 * files for good). Decided here, from the journal itself, so it does not
 * depend on when the repair ran:
 *   no stage folder or no journal, or a journal that names another folder
 *     (format 1 or 2, its dir is not this folder)             -> CLEAN_ALL
 *   a format 2 journal for this folder                       -> CLEAN_KEEP_LISTED:
 *     the "wd" aside names and the "exeaside" name it lists stay
 *   anything else (unreadable, unusable, a later format, a 2.1.0 journal for
 *     this folder, a stage folder that cannot be opened)      -> CLEAN_KEEP_OLD:
 *     no "*.old" is deleted this run - what such a journal needs cannot be
 *     known, and keeping a leftover until a later start costs only disk space
 * "*.upd-new" (unfinished writes) is never needed by a repair: always removed.
 */
enum { CLEAN_ALL = 0, CLEAN_KEEP_LISTED, CLEAN_KEEP_OLD };
static int cleanup_guard(const wchar_t *stage_dir, const wchar_t *real, wchar_t keep[4][MAX_PATH], int *nkeep) {
    wchar_t sreal[MAX_PATH * 2], jp[MAX_PATH], jdir[MAX_PATH * 2];
    unsigned char *txt = NULL;
    size_t tl = 0;
    updplan_journal_t j;
    DWORD a, e;
    HANDLE sdir;
    int fmt, rc = CLEAN_KEEP_OLD;
    *nkeep = 0;
    if (!stage_dir) return CLEAN_ALL;                      /* no stage folder at all (tests) */
    if (GetFileAttributesW(stage_dir) == INVALID_FILE_ATTRIBUTES) {
        e = GetLastError();
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? CLEAN_ALL : CLEAN_KEEP_OLD;
    }
    if ((sdir = open_dir_real(stage_dir, sreal, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) return CLEAN_KEEP_OLD;
    if (!path_join(jp, MAX_PATH, sreal, JOURNAL_NAME)) { CloseHandle(sdir); return CLEAN_KEEP_OLD; }
    a = GetFileAttributesW(jp);
    if (a == INVALID_FILE_ATTRIBUTES) {
        e = GetLastError();
        CloseHandle(sdir);
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? CLEAN_ALL : CLEAN_KEEP_OLD;
    }
    STAGE_FILES_LOCK();
    if (!read_plain(sreal, JOURNAL_NAME, 64 * 1024, &txt, &tl)) txt = NULL;
    STAGE_FILES_UNLOCK();
    CloseHandle(sdir);
    if (!txt) return CLEAN_KEEP_OLD;
    fmt = updplan_journal_parse((const char *)txt, tl, &j);
    free(txt);
    if ((fmt == UPDPLAN_JF_V1 || fmt == UPDPLAN_JF_V2) &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, j.dir, -1, jdir, MAX_PATH * 2) > 0) {
        if (_wcsicmp(jdir, real)) return CLEAN_ALL;        /* provably another folder's */
        if (fmt == UPDPLAN_JF_V2) {
            rc = CLEAN_KEEP_LISTED;
            for (int i = 0; i < j.nwd; i++)
                if (!j.wd[i].added && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, j.wd[i].aside, -1,
                                                          keep[*nkeep], MAX_PATH) > 0)
                    (*nkeep)++;
            if (j.exeaside[0] &&
                MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, j.exeaside, -1, keep[*nkeep], MAX_PATH) > 0)
                (*nkeep)++;
            else if (j.exeaside[0])
                rc = CLEAN_KEEP_OLD;                       /* cannot name it: keep them all */
        }
    }
    return rc;
}

/* Removes what an update left in the exe's folder: the previous exe and
 * WinDivert files (moved aside while in use) and unfinished writes. Only
 * our own exact names (upd_leftover), each deleted through a handle that
 * does not follow links; one that is still in use (a driver image the
 * kernel has not unloaded yet) stays for the next start. Directories are
 * skipped, so a squatter directory that a failed update moved aside to
 * "<name>.<n>.old" is left for the user. Aside files a journal in stage_dir
 * may still need are kept (cleanup_guard); stage_dir NULL: no stage folder. */
void sys_update_cleanup_in(const wchar_t *stage_dir, const wchar_t *running_exe) {
    wchar_t real[MAX_PATH * 2], pat[MAX_PATH], path[MAX_PATH], longp[MAX_PATH], keep[4][MAX_PATH];
    const wchar_t *slash;
    WIN32_FIND_DATAW fd;
    HANDLE dirh, f;
    int guard, nkeep = 0;
    /* the long file name: the start path may use 8.3 names */
    if (!GetLongPathNameW(running_exe, longp, MAX_PATH) || !(slash = wcsrchr(longp, L'\\'))) return;
    if ((dirh = open_update_dir(running_exe, real, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) return;
    guard = cleanup_guard(stage_dir, real, keep, &nkeep);
    if (path_join(pat, MAX_PATH, real, L"*") && (f = FindFirstFileW(pat, &fd)) != INVALID_HANDLE_VALUE) {
        do {
            size_t n = wcslen(fd.cFileName);
            int old = n > 4 && !_wcsicmp(fd.cFileName + n - 4, L".old"), skip = 0;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (!upd_leftover(fd.cFileName, slash + 1)) continue;
            if (old && guard == CLEAN_KEEP_OLD) continue;
            if (old && guard == CLEAN_KEEP_LISTED)
                for (int i = 0; i < nkeep; i++)
                    if (!_wcsicmp(fd.cFileName, keep[i])) skip = 1;
            if (skip) continue;
            if (!path_join(path, MAX_PATH, real, fd.cFileName)) continue;
            delete_object(path, real, 0);
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    CloseHandle(dirh);
}

void sys_update_cleanup(const wchar_t *running_exe) {
    sys_update_cleanup_in(NULL, running_exe);
}

/* ---------- an install transaction a killed process left open ---------- */
static int fid_same(const updplan_fid_t *a, const updplan_fid_t *b) {
    return a->vol == b->vol && a->id == b->id && !memcmp(a->sha, b->sha, 32);
}

/* How long one repair at start may wait, in all, for files that are held
 * open (a scanner, the engine that just ended). Shared by every file of the
 * journal: same-user code holding them cannot delay a start by more than
 * this (a variable only so the tests can shorten it). */
#define REPAIR_BUSY_BUDGET_MS 5000
static DWORD g_repair_busy_budget_ms = REPAIR_BUSY_BUDGET_MS;

/*
 * What sits at path (real\name) for the repair, as updplan.h's
 * UPDPLAN_JS_*: opened without following a link, read + DELETE, sharing only
 * reads (while it is held nobody can write, rename or delete it), a plain
 * single-link file at exactly that path; its volume, file ID and SHA-256
 * compared with newf and oldf (either may be NULL). *held: for NEW and OLD
 * the open handle, so the step acts on exactly the file that was checked;
 * otherwise INVALID_HANDLE_VALUE. A folder, a link, a file being deleted or
 * a larger file are OTHER (never touched); a file held open or that could
 * not be read is BUSY (tried again at the next start).
 */
static int jfile_state(const wchar_t *path, const updplan_fid_t *newf, const updplan_fid_t *oldf, HANDLE *held,
                       DWORD *budget_ms) {
    *held = INVALID_HANDLE_VALUE;
    for (;;) {
        BY_HANDLE_FILE_INFORMATION fi;
        LARGE_INTEGER size;
        wchar_t fp[MAX_PATH * 2];
        unsigned char sha[32];
        updplan_fid_t f;
        int st = UPDPLAN_JS_OTHER;
        HANDLE h = CreateFileW(path, GENERIC_READ | DELETE | SYNCHRONIZE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ, NULL,
                               OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD e = GetLastError();
            if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return UPDPLAN_JS_ABSENT;
            if (e == ERROR_ACCESS_DENIED) return UPDPLAN_JS_OTHER;     /* a folder, a file being deleted, ... */
            /* held open: wait only out of the repair's shared budget */
            if (e != ERROR_SHARING_VIOLATION || *budget_ms < 50) { *budget_ms = 0; return UPDPLAN_JS_BUSY; }
            Sleep(50);
            *budget_ms -= 50;
            continue;
        }
        if (GetFileInformationByHandle(h, &fi) && fi.nNumberOfLinks == 1 &&
            !(fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
            final_path(h, fp, MAX_PATH * 2) && !_wcsicmp(fp, path) && GetFileSizeEx(h, &size) &&
            size.QuadPart >= 0 && (unsigned long long)size.QuadPart <= UPD_MAX_ENTRY) {
            if (!handle_sha256(h, sha)) {
                st = UPDPLAN_JS_BUSY;
            } else {
                fid_of(&fi, sha, &f);
                if (newf && fid_same(&f, newf)) st = UPDPLAN_JS_NEW;
                else if (oldf && fid_same(&f, oldf)) st = UPDPLAN_JS_OLD;
            }
        }
        if (st == UPDPLAN_JS_NEW || st == UPDPLAN_JS_OLD) *held = h;
        else CloseHandle(h);
        return st;
    }
}

/* UPDPLAN_JW_RESTORE: hn (the checked new file at the name) is moved aside
 * to "<name>.<n>.old" (sys_update_cleanup removes it), then ha (the checked
 * old file) is renamed to the name - never over anything: if the name was
 * taken meanwhile, hn goes back if it can and it is tried again later. */
static int jrestore(HANDLE hn, HANDLE ha, HANDLE dirh, const wchar_t *name) {
    if (rename_aside(hn, dirh, name) < 0) return 0;
    if (rename_in(ha, dirh, name, 0)) return 1;
    rename_in(hn, dirh, name, 0);
    return 0;
}

static void jnote(char *list, size_t cap, const char *name) {
    size_t n = strlen(list);
    snprintf(list + n, cap - n, "%s%s", n ? ", " : "", name);
}

/*
 * The repair at start (updplan.h, "what the repair at start does with a
 * journal"). Only the exe the journal belongs to - the same folder and exe
 * name AND the very file journaled as "self" (the transaction stopped before
 * the exe step, or was undone up to it: roll back) or as "new" (the
 * transaction put it in place: complete) - changes files, and only files
 * whose identity (volume, file ID, SHA-256) is the one journaled: an old file
 * is put back only if it is still the file that was moved aside and the
 * name holds the file the transaction wrote (or nothing); a missing new file
 * is added from the verified stage only if its bytes are the journaled
 * ones; a file the transaction added is never deleted; nothing is renamed
 * over a name that is taken. Anything else is left alone and named in
 * *what. A journal that is not this exe's touches nothing and is kept for
 * UPDPLAN_JOURNAL_KEEP_S, then dropped.
 */
int sys_update_repair(const wchar_t *stage_dir, const wchar_t *running_exe, const char **what) {
    static char msg[384];
    wchar_t sreal[MAX_PATH * 2], real[MAX_PATH * 2], jdir[MAX_PATH * 2], jexe[MAX_PATH], longp[MAX_PATH], jp[MAX_PATH];
    wchar_t cur[MAX_PATH];
    unsigned char *txt = NULL, *data[UPD_NITEMS];
    size_t tl = 0, dlen[UPD_NITEMS];
    const wchar_t *base = NULL;
    updplan_journal_t j;
    updplan_jfacts_t f;
    updplan_fid_t run;
    WIN32_FILE_ATTRIBUTE_DATA fa;
    uint64_t v;
    char left[160] = "";
    const char *why_keep = "";
    int action, rc = 0, retry = 0, added_n = 0, moved_n = 0, aside_n = 0, stage_loaded = 0, stage_ok = 0;
    DWORD budget = g_repair_busy_budget_ms;
    HANDLE sdir, dirh = INVALID_HANDLE_VALUE;
    *what = "";
    memset(data, 0, sizeof(data));
    memset(&f, 0, sizeof(f));
    memset(&run, 0, sizeof(run));
    if (GetFileAttributesW(stage_dir) == INVALID_FILE_ATTRIBUTES) return 0;   /* the cheap case: nothing ever staged */
    if ((sdir = open_dir_real(stage_dir, sreal, MAX_PATH * 2)) == INVALID_HANDLE_VALUE) return 0;
    /* a file over UPDPLAN_JOURNAL_MAX is read (up to 64 KiB) only to be
     * refused by the parser and dropped */
    if (!path_join(jp, MAX_PATH, sreal, JOURNAL_NAME) || GetFileAttributesW(jp) == INVALID_FILE_ATTRIBUTES ||
        !read_plain(sreal, JOURNAL_NAME, 64 * 1024, &txt, &tl)) {
        CloseHandle(sdir);
        return 0;
    }
    f.format = updplan_journal_parse((const char *)txt, tl, &j);
    free(txt);
    if (GetFileAttributesExW(jp, GetFileExInfoStandard, &fa)) {
        ULARGE_INTEGER w, n;
        FILETIME nowft;
        GetSystemTimeAsFileTime(&nowft);
        w.LowPart = fa.ftLastWriteTime.dwLowDateTime;
        w.HighPart = fa.ftLastWriteTime.dwHighDateTime;
        n.LowPart = nowft.dwLowDateTime;
        n.HighPart = nowft.dwHighDateTime;
        f.age_s = n.QuadPart >= w.QuadPart ? (int64_t)((n.QuadPart - w.QuadPart) / 10000000ull)
                                           : -1 - (int64_t)((w.QuadPart - n.QuadPart) / 10000000ull);
        f.age_known = 1;
    }
    /* the journal's folder and exe name, converted exactly (else unusable) */
    if ((f.format == UPDPLAN_JF_V1 || f.format == UPDPLAN_JF_V2) &&
        (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, j.dir, -1, jdir, MAX_PATH * 2) <= 0 ||
         MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, j.exe, -1, jexe, MAX_PATH) <= 0))
        f.format = UPDPLAN_JF_BAD;
    /* where this exe runs: its folder (opened, real path) and long name */
    if ((f.format == UPDPLAN_JF_V1 || f.format == UPDPLAN_JF_V2) && GetLongPathNameW(running_exe, longp, MAX_PATH) &&
        (base = wcsrchr(longp, L'\\')) != NULL &&
        (dirh = open_update_dir(running_exe, real, MAX_PATH * 2)) != INVALID_HANDLE_VALUE) {
        base++;
        f.same_place = !_wcsicmp(real, jdir) && !_wcsicmp(base, jexe);
    }
    /* which file runs: read through the path while app.c's lock on it
     * (lock_self_exe: no write or delete sharing, checked to be the mapped
     * image) is held, so the path names the running file */
    if (f.format == UPDPLAN_JF_V2 && f.same_place) {
        HANDLE h;
        int known = 0;
        if (path_join(cur, MAX_PATH, real, base) &&
            (h = CreateFileW(cur, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT,
                             NULL)) != INVALID_HANDLE_VALUE) {
            known = fid_of_handle(h, &run);
            CloseHandle(h);
        }
        /* Accepted limit (F5): on FAT/exFAT a file ID follows the directory
         * entry and may change on a rename; there the identities may not
         * match and the repair then touches nothing (fail-safe, no repair). */
        f.exe_is = updplan_journal_exe_is(&j, known, &run);
        f.ver_from = upd_tag_parse(j.from, &v) && (v & ~0xFFFFull) == (THIS_VERSION() & ~0xFFFFull);
    }
    if (f.format == UPDPLAN_JF_V1 || f.format == UPDPLAN_JF_V2)
        f.ver_tag = upd_tag_parse(j.tag, &v) && (v & ~0xFFFFull) == (THIS_VERSION() & ~0xFFFFull);
    action = updplan_journal_action(&f);

    if (action == UPDPLAN_JA_ROLLBACK || action == UPDPLAN_JA_COMPLETE) {
        for (int i = j.nwd - 1; i >= 0; i--) {   /* the order of an undo */
            const updplan_jwd_t *w = &j.wd[i];
            wchar_t name[32], path[MAX_PATH], aside[64], ap[MAX_PATH];
            HANDLE hn = INVALID_HANDLE_VALUE, ha = INVALID_HANDLE_VALUE;
            int at, as = UPDPLAN_JS_ABSENT, step;
            item_wname(w->idx, name, 32);
            if (!name[0] || !path_join(path, MAX_PATH, real, name)) { retry = 1; continue; }
            at = jfile_state(path, &w->newf, w->added ? NULL : &w->oldf, &hn, &budget);
            /* the aside file matters only to a replaced file whose name does
             * not hold the old file and is not held (else: NOTHING / RETRY) */
            if (action == UPDPLAN_JA_ROLLBACK && !w->added && at != UPDPLAN_JS_OLD && at != UPDPLAN_JS_BUSY) {
                if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, w->aside, -1, aside, 64) <= 0 ||
                    !path_join(ap, MAX_PATH, real, aside))
                    as = UPDPLAN_JS_OTHER;
                else
                    as = jfile_state(ap, NULL, &w->oldf, &ha, &budget);
            }
            step = updplan_journal_wd_step(action, w->added, at, as);
            switch (step) {
            case UPDPLAN_JW_RESTORE:
                if (jrestore(hn, ha, dirh, name)) moved_n++;
                else retry = 1;
                break;
            case UPDPLAN_JW_PUT_BACK:
                if (rename_in(ha, dirh, name, 0)) moved_n++;
                else retry = 1;
                break;
            case UPDPLAN_JW_ASIDE:
                /* the added file, checked to be the one the update wrote and
                 * held: renamed to "<name>.<n>.old" through its handle, as the
                 * in-process undo does (removed by a later cleanup) */
                if (rename_aside(hn, dirh, name) >= 0) aside_n++;
                else retry = 1;
                break;
            case UPDPLAN_JW_CREATE: {
                unsigned char sha[32];
                wchar_t tmp[MAX_PATH];
                HANDLE h;
                if (!stage_loaded) {
                    updplan_manifest_t m;
                    const char *why = "";
                    STAGE_FILES_LOCK();
                    stage_ok = stage_read(sreal, &m, data, dlen, &why) && !strcmp(m.tag, j.tag);
                    STAGE_FILES_UNLOCK();
                    stage_loaded = 1;
                }
                /* only the journaled bytes, from the verified stage */
                if (!stage_ok || !data[w->idx] || !sha256_mem(data[w->idx], dlen[w->idx], sha) ||
                    memcmp(sha, w->newf.sha, 32)) {
                    jnote(left, sizeof(left), UPD_ITEMS[w->idx].name);
                    break;
                }
                if (!wfmt(tmp, MAX_PATH, L"%ls.upd-new", name) ||
                    (h = write_new(real, tmp, data[w->idx], dlen[w->idx], 1)) == INVALID_HANDLE_VALUE) {
                    retry = 1;
                    break;
                }
                if (!rename_in(h, dirh, name, 0)) { discard(h); retry = 1; break; }   /* never over anything */
                CloseHandle(h);
                added_n++;
                break;
            }
            case UPDPLAN_JW_LEAVE:
                jnote(left, sizeof(left), UPD_ITEMS[w->idx].name);
                break;
            case UPDPLAN_JW_RETRY:
                retry = 1;
                break;
            default:
                break;
            }
            if (hn != INVALID_HANDLE_VALUE) CloseHandle(hn);
            if (ha != INVALID_HANDLE_VALUE) CloseHandle(ha);
        }
        for (int i = 0; i < UPD_NITEMS; i++) free(data[i]);
        if (action == UPDPLAN_JA_ROLLBACK) {
            rc = 2;
            snprintf(msg, sizeof(msg), "the old version runs (the journaled exe): %d WinDivert file(s) put back, %d added one(s) moved aside",
                     moved_n, aside_n);
        } else {
            rc = 1;
            snprintf(msg, sizeof(msg), "the new version %s runs (the journaled exe): WinDivert files checked, %d added from the stage",
                     j.tag, added_n);
        }
        if (left[0]) {
            size_t n = strlen(msg);
            snprintf(msg + n, sizeof(msg) - n, "; left alone (not what the update wrote or moved there): %s", left);
        }
        if (retry) {
            size_t n = strlen(msg);
            if (updplan_journal_young(f.age_known, f.age_s)) {
                rc = -1;
                snprintf(msg + n, sizeof(msg) - n, "; some files in use: tried again at the next start");
            } else {
                rc = 3;
                snprintf(msg + n, sizeof(msg) - n, "; some files in use, journal too old: dropped");
            }
        }
    } else {
        if (f.format == UPDPLAN_JF_BAD) why_keep = "unusable (malformed, or a value that does not fit)";
        else if (f.format == UPDPLAN_JF_LATER) why_keep = "of a later version";
        else if (f.format == UPDPLAN_JF_V1 && f.same_place) why_keep = "of 2.1.0 for this folder (never acted on)";
        else if (f.format == UPDPLAN_JF_V1) why_keep = "of 2.1.0 for another folder or exe name";
        else if (!f.same_place) why_keep = "for another folder or exe name";
        else if (f.exe_is == UPDPLAN_JX_UNKNOWN) why_keep = "for this folder, but this exe could not be read";
        else if (f.exe_is == UPDPLAN_JX_OTHER) why_keep = "for this folder, but of another exe file (another copy)";
        else why_keep = "for this exe, but its version does not fit";
        if (action == UPDPLAN_JA_KEEP) {
            rc = 4;
            snprintf(msg, sizeof(msg), "a journal %s: left in place, no file touched", why_keep);
        } else {
            rc = 3;
            snprintf(msg, sizeof(msg), "a journal %s%s: dropped, no file touched", why_keep,
                     f.format == UPDPLAN_JF_BAD || (f.format == UPDPLAN_JF_V1 && f.same_place) ? "" : ", 2 days old or more");
        }
    }
    if (dirh != INVALID_HANDLE_VALUE) CloseHandle(dirh);
    /* a repair that could not finish is tried again at the next start; a
     * journal of another copy stays for it (for a while) */
    if (rc != -1 && rc != 4) delete_object(jp, sreal, 0);
    CloseHandle(sdir);
    *what = msg;
    return rc;
}

void sys_update_stage_stop(void) {
    STAGE_FILES_LOCK();
    InterlockedExchange(&g_stage_stopped, 1);
    STAGE_FILES_UNLOCK();
}
