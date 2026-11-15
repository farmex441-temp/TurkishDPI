/*
 * TurkishDPI - runtime loader for WinDivert.dll.
 *
 * Linking WinDivert.dll at load time would make a missing DLL (typically
 * quarantined by an antivirus, or an exe copied without its folder) make
 * Windows refuse to start the program with a cryptic system dialog.
 * TurkishDPI loads it on first use instead, so the app always starts and can
 * explain the problem in plain words.
 *
 * The DLL is only ever loaded from the program's own folder (never the
 * current directory or PATH). TurkishDPI does not carry or unpack any driver
 * itself: WinDivert's signed files ship next to the exe in the release zip.
 *
 * Compile the engine with -DWINDIVERTEXPORT=extern so windivert.h declares
 * plain functions, which are defined here as thin forwarding stubs.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "syslib.h"
#include "windivert.h"

#ifndef LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR
#define LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR 0x00000100
#endif
#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#endif

typedef HANDLE (*pOpen)(const char *, WINDIVERT_LAYER, INT16, UINT64);
typedef BOOL   (*pRecv)(HANDLE, VOID *, UINT, UINT *, WINDIVERT_ADDRESS *);
typedef BOOL   (*pSend)(HANDLE, const VOID *, UINT, UINT *, const WINDIVERT_ADDRESS *);
typedef BOOL   (*pShutdown)(HANDLE, WINDIVERT_SHUTDOWN);
typedef BOOL   (*pClose)(HANDLE);
typedef BOOL   (*pParse)(const VOID *, UINT, PWINDIVERT_IPHDR *, PWINDIVERT_IPV6HDR *,
                         UINT8 *, PWINDIVERT_ICMPHDR *, PWINDIVERT_ICMPV6HDR *,
                         PWINDIVERT_TCPHDR *, PWINDIVERT_UDPHDR *, PVOID *, UINT *,
                         PVOID *, UINT *);
typedef BOOL   (*pCalc)(VOID *, UINT, WINDIVERT_ADDRESS *, UINT64);
/* filter helpers for --engine --check-args: they need no driver */
typedef BOOL   (*pCompile)(const char *, WINDIVERT_LAYER, char *, UINT, const char **, UINT *);
typedef BOOL   (*pEval)(const char *, const VOID *, UINT, const WINDIVERT_ADDRESS *);

static struct {
    INIT_ONCE once;
    BOOL ok;
    DWORD err;   /* why loading failed, reported by WinDivertOpen */
    pOpen open; pRecv recv; pSend send; pShutdown shutdown; pClose close;
    pParse parse; pCalc calc;
    pCompile compile; pEval eval;
} wd = { INIT_ONCE_STATIC_INIT, FALSE, ERROR_MOD_NOT_FOUND, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

/* SHA-256 through bcrypt.dll (System32 only). Used for the WinDivert pins
 * below and for update packages (src/app/system.c). */
typedef LONG (WINAPI *bc_open_t)(void **, LPCWSTR, LPCWSTR, ULONG);
typedef LONG (WINAPI *bc_create_t)(void *, void **, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
typedef LONG (WINAPI *bc_data_t)(void *, PUCHAR, ULONG, ULONG);
typedef LONG (WINAPI *bc_finish_t)(void *, PUCHAR, ULONG, ULONG);
typedef LONG (WINAPI *bc_destroy_t)(void *);
typedef LONG (WINAPI *bc_close_t)(void *, ULONG);

/* next() hands out the data piece by piece: 1 and a piece, 0 at the end, -1 on error. */
typedef int (*sha_next_t)(void *ctx, const unsigned char **p, ULONG *n);

static BOOL sha256_run(sha_next_t next, void *ctx, unsigned char out[32]) {
    HMODULE bc = load_system_dll(L"bcrypt.dll");
    bc_open_t bopen; bc_create_t bcreate; bc_data_t bdata; bc_finish_t bfinish;
    bc_destroy_t bdestroy; bc_close_t bclose;
    void *alg = NULL, *hash = NULL;
    BOOL ok = FALSE;
    if (!bc) return FALSE;
    bopen = (bc_open_t)(void *)GetProcAddress(bc, "BCryptOpenAlgorithmProvider");
    bcreate = (bc_create_t)(void *)GetProcAddress(bc, "BCryptCreateHash");
    bdata = (bc_data_t)(void *)GetProcAddress(bc, "BCryptHashData");
    bfinish = (bc_finish_t)(void *)GetProcAddress(bc, "BCryptFinishHash");
    bdestroy = (bc_destroy_t)(void *)GetProcAddress(bc, "BCryptDestroyHash");
    bclose = (bc_close_t)(void *)GetProcAddress(bc, "BCryptCloseAlgorithmProvider");
    if (bopen && bcreate && bdata && bfinish && bdestroy && bclose &&
        bopen(&alg, L"SHA256", NULL, 0) == 0) {
        if (bcreate(alg, &hash, NULL, 0, NULL, 0, 0) == 0) {
            const unsigned char *p;
            ULONG n;
            int r;
            ok = TRUE;
            while (ok && (r = next(ctx, &p, &n)) != 0)
                ok = r > 0 && bdata(hash, (PUCHAR)p, n, 0) == 0;
            ok = ok && bfinish(hash, out, 32, 0) == 0;
            bdestroy(hash);
        }
        bclose(alg, 0);
    }
    FreeLibrary(bc);
    return ok;
}

typedef struct { const unsigned char *p; size_t left; } mem_src_t;

static int mem_next(void *ctx, const unsigned char **p, ULONG *n) {
    mem_src_t *m = (mem_src_t *)ctx;
    size_t take = m->left > (1u << 20) ? (1u << 20) : m->left;
    if (!take) return 0;
    *p = m->p;
    *n = (ULONG)take;
    m->p += take;
    m->left -= take;
    return 1;
}

int sha256_mem(const void *data, size_t len, unsigned char out[32]) {
    mem_src_t m;
    m.p = (const unsigned char *)data;
    m.left = len;
    if (!len) {   /* bcrypt needs no data call for an empty input */
        static const unsigned char z = 0;
        m.p = &z;
    }
    return sha256_run(mem_next, &m, out) ? 1 : 0;
}

#if defined(WINDIVERT_DLL_SHA256) || defined(WINDIVERT_SYS64_SHA256) || defined(WINDIVERT_SYS32_SHA256)
#define WD_PINNED 1
/*
 * The DLL next to the exe is loaded into an elevated process, and that folder
 * may be writable by ordinary users (a zip extracted to Downloads). Its
 * SHA-256 is fixed at build time (Makefile: taken from the checksum-pinned
 * WinDivert archive) and checked here on an open handle that denies writes
 * and deletes, so the file cannot be swapped between the check and the load.
 */
typedef struct { HANDLE f; unsigned char buf[16384]; } file_src_t;

static int file_next(void *ctx, const unsigned char **p, ULONG *n) {
    file_src_t *s = (file_src_t *)ctx;
    DWORD got;
    if (!ReadFile(s->f, s->buf, sizeof(s->buf), &got, NULL)) return -1;
    if (!got) return 0;
    *p = s->buf;
    *n = got;
    return 1;
}

static BOOL sha256_of_handle(HANDLE f, unsigned char out[32]) {
    file_src_t s;          /* 16 KB on the caller's stack, as before */
    s.f = f;
    return sha256_run(file_next, &s, out);
}

static BOOL hash_matches(const unsigned char h[32], const char *hex) {
    static const char digits[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        char hi = hex[2 * i], lo;
        if (!hi) return FALSE;                 /* never read past a short string */
        lo = hex[2 * i + 1];
        if (!lo) return FALSE;
        if (hi >= 'A' && hi <= 'F') hi += 32;
        if (lo >= 'A' && lo <= 'F') lo += 32;
        if (hi != digits[h[i] >> 4] || lo != digits[h[i] & 15]) return FALSE;
    }
    return hex[64] == 0;
}

/*
 * Pins of the files WinDivert loads from the exe's folder. The drivers matter
 * as much as the DLL: WinDivert.dll installs whatever WinDivert64.sys /
 * WinDivert32.sys sits next to it as a kernel driver. Any signed driver
 * would load - so a user-writable folder must not be able to swap in a
 * different (e.g. a vulnerable) one.
 */
static const char *pin_for(const wchar_t *name) {
#ifdef WINDIVERT_DLL_SHA256
    if (!lstrcmpiW(name, L"WinDivert.dll")) return WINDIVERT_DLL_SHA256;
#endif
#ifdef WINDIVERT_SYS64_SHA256
    if (!lstrcmpiW(name, L"WinDivert64.sys")) return WINDIVERT_SYS64_SHA256;
#endif
#ifdef WINDIVERT_SYS32_SHA256
    if (!lstrcmpiW(name, L"WinDivert32.sys")) return WINDIVERT_SYS32_SHA256;
#endif
    (void)name;
    return NULL;
}

static const wchar_t *base_name(const wchar_t *path) {
    const wchar_t *b = path;
    for (const wchar_t *p = path; *p; p++)
        if (*p == L'\\' || *p == L'/') b = p + 1;
    return b;
}

/* Opens path denying writes and deletes and checks its pin. Returns the open
 * handle (keep it open as long as the file must not change) or
 * INVALID_HANDLE_VALUE with *err set: ERROR_FILE_NOT_FOUND, ERROR_FILE_INVALID
 * (another file) or the open error. A file without a pin is accepted. */
static HANDLE open_pinned(const wchar_t *path, DWORD *err) {
    const char *pin = pin_for(base_name(path));
    unsigned char digest[32];
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        *err = GetLastError();
        return INVALID_HANDLE_VALUE;
    }
    if (pin && (!sha256_of_handle(f, digest) || !hash_matches(digest, pin))) {
        CloseHandle(f);
        *err = ERROR_FILE_INVALID;
        return INVALID_HANDLE_VALUE;
    }
    return f;
}
#endif

/* 1 if a pin for this WinDivert file name is compiled in. */
int windivert_file_pinned(const wchar_t *name) {
#ifdef WD_PINNED
    return pin_for(name) != NULL;
#else
    (void)name;
    return 0;
#endif
}

/* 1 if the open file f (read access) holds the pinned contents for name; a
 * file without a pin is accepted. Checked on the handle the caller then
 * copies from, so a check-then-reopen race is impossible. The file pointer
 * is left at the start. */
int windivert_handle_ok(HANDLE f, const wchar_t *name) {
#ifdef WD_PINNED
    const char *pin = pin_for(name);
    unsigned char digest[32];
    LARGE_INTEGER zero;
    int ok;
    zero.QuadPart = 0;
    if (!pin) return 1;
    if (!SetFilePointerEx(f, zero, NULL, FILE_BEGIN)) return 0;
    ok = sha256_of_handle(f, digest) && hash_matches(digest, pin);
    SetFilePointerEx(f, zero, NULL, FILE_BEGIN);
    return ok;
#else
    (void)f; (void)name;
    return 1;
#endif
}

/* 1 on Windows on ARM: x64/x86 programs run there emulated, but WinDivert
 * has no ARM64 driver, so the filter can never open. */
int windivert_arm64_host(void) {
    typedef BOOL (WINAPI *wow2_fn)(HANDLE, USHORT *, USHORT *);
    USHORT proc = 0, native = 0;
    wow2_fn f = (wow2_fn)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2");
    return f && f(GetCurrentProcess(), &proc, &native) && native == 0xAA64;   /* IMAGE_FILE_MACHINE_ARM64 */
}

/* The driver WinDivert itself will load on this system. */
static const wchar_t *driver_in_use(void) {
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

static BOOL CALLBACK wd_load(PINIT_ONCE o, PVOID p, PVOID *c) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    HMODULE h;
    HANDLE pin = INVALID_HANDLE_VALUE;
    (void)o; (void)p; (void)c;
    if (windivert_arm64_host()) { wd.err = ERROR_NOT_SUPPORTED; return TRUE; }
    /* a truncated path could name a different (plantable) file */
    if (n == 0 || n >= MAX_PATH) return TRUE;
    while (n > 0 && path[n - 1] != L'\\') n--;
    if (n == 0 || n + 16 >= MAX_PATH) return TRUE;
#ifdef WD_PINNED
    {
        /* The driver WinDivert will install on this system: checked, then
         * held open (no writes, no deletes) for the rest of this process, so
         * the file loaded into the kernel is the one that was checked. When
         * its pin is compiled in it must exist: otherwise it could be planted
         * between this check and the moment WinDivert installs it. */
        static HANDLE sys_hold = INVALID_HANDLE_VALUE;
        const wchar_t *drv = driver_in_use();
        if (sys_hold == INVALID_HANDLE_VALUE && pin_for(drv)) {
            DWORD err = 0;
            lstrcpyW(path + n, drv);
            sys_hold = open_pinned(path, &err);
            if (sys_hold == INVALID_HANDLE_VALUE) {
                /* missing: WinDivert's own "driver not found" (2); locked or
                 * quarantined by an antivirus: one clear code (1920) */
                wd.err = err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND ? ERROR_FILE_NOT_FOUND
                       : err == ERROR_FILE_INVALID ? ERROR_FILE_INVALID : ERROR_CANT_ACCESS_FILE;
                return TRUE;
            }
        }
    }
    lstrcpyW(path + n, L"WinDivert.dll");
    {
        DWORD err = 0;
        pin = open_pinned(path, &err);
        if (pin == INVALID_HANDLE_VALUE) {
            /* 1006: "WinDivert files are not the expected ones" in the app */
            wd.err = err == ERROR_FILE_NOT_FOUND ? ERROR_MOD_NOT_FOUND
                   : err == ERROR_FILE_INVALID ? ERROR_FILE_INVALID : ERROR_CANT_ACCESS_FILE;
            return TRUE;
        }
    }
#else
    lstrcpyW(path + n, L"WinDivert.dll");
#endif
    /* Absolute path; its own imports (kernel32, advapi32) from System32 only. */
    h = load_dll_path(path);
    if (!h) wd.err = GetLastError();   /* e.g. 193: DLL of the wrong architecture */
    if (pin != INVALID_HANDLE_VALUE) CloseHandle(pin);   /* mapped now: cannot change */
    if (!h) return TRUE;
#define WD_SYM(field, type, name) wd.field = (type)(void *)GetProcAddress(h, name)
    WD_SYM(open, pOpen, "WinDivertOpen");
    WD_SYM(recv, pRecv, "WinDivertRecv");
    WD_SYM(send, pSend, "WinDivertSend");
    WD_SYM(shutdown, pShutdown, "WinDivertShutdown");
    WD_SYM(close, pClose, "WinDivertClose");
    WD_SYM(parse, pParse, "WinDivertHelperParsePacket");
    WD_SYM(calc, pCalc, "WinDivertHelperCalcChecksums");
    WD_SYM(compile, pCompile, "WinDivertHelperCompileFilter");
    WD_SYM(eval, pEval, "WinDivertHelperEvalFilter");
#undef WD_SYM
    wd.ok = wd.open && wd.recv && wd.send && wd.shutdown && wd.close && wd.parse && wd.calc;
    return TRUE;
}

static BOOL wd_ready(void) {
    InitOnceExecuteOnce(&wd.once, wd_load, NULL, NULL);
    return wd.ok;
}

HANDLE WinDivertOpen(const char *filter, WINDIVERT_LAYER layer, INT16 priority, UINT64 flags) {
    if (!wd_ready()) {
        SetLastError(wd.err);
        return INVALID_HANDLE_VALUE;
    }
    return wd.open(filter, layer, priority, flags);
}

BOOL WinDivertRecv(HANDLE h, VOID *pkt, UINT len, UINT *recvLen, WINDIVERT_ADDRESS *addr) {
    return wd_ready() && wd.recv(h, pkt, len, recvLen, addr);
}

BOOL WinDivertSend(HANDLE h, const VOID *pkt, UINT len, UINT *sendLen, const WINDIVERT_ADDRESS *addr) {
    return wd_ready() && wd.send(h, pkt, len, sendLen, addr);
}

BOOL WinDivertShutdown(HANDLE h, WINDIVERT_SHUTDOWN how) {
    return wd_ready() && wd.shutdown(h, how);
}

BOOL WinDivertClose(HANDLE h) {
    return wd_ready() && wd.close(h);
}

BOOL WinDivertHelperParsePacket(const VOID *pPacket, UINT packetLen,
    PWINDIVERT_IPHDR *ppIpHdr, PWINDIVERT_IPV6HDR *ppIpv6Hdr, UINT8 *pProtocol,
    PWINDIVERT_ICMPHDR *ppIcmpHdr, PWINDIVERT_ICMPV6HDR *ppIcmpv6Hdr,
    PWINDIVERT_TCPHDR *ppTcpHdr, PWINDIVERT_UDPHDR *ppUdpHdr, PVOID *ppData,
    UINT *pDataLen, PVOID *ppNext, UINT *pNextLen) {
    return wd_ready() && wd.parse(pPacket, packetLen, ppIpHdr, ppIpv6Hdr, pProtocol,
                                  ppIcmpHdr, ppIcmpv6Hdr, ppTcpHdr, ppUdpHdr, ppData,
                                  pDataLen, ppNext, pNextLen);
}

BOOL WinDivertHelperCalcChecksums(VOID *pPacket, UINT packetLen, WINDIVERT_ADDRESS *pAddr, UINT64 flags) {
    return wd_ready() && wd.calc(pPacket, packetLen, pAddr, flags);
}

/* Filter helpers (no driver involved). FALSE with the load error when the
 * DLL could not be loaded or lacks them. */
BOOL WinDivertHelperCompileFilter(const char *filter, WINDIVERT_LAYER layer, char *object, UINT objLen,
                                  const char **errorStr, UINT *errorPos) {
    if (!wd_ready() || !wd.compile) {
        SetLastError(wd.ok ? ERROR_PROC_NOT_FOUND : wd.err);
        return FALSE;
    }
    return wd.compile(filter, layer, object, objLen, errorStr, errorPos);
}

BOOL WinDivertHelperEvalFilter(const char *filter, const VOID *pPacket, UINT packetLen,
                               const WINDIVERT_ADDRESS *pAddr) {
    if (!wd_ready() || !wd.eval) {
        SetLastError(wd.ok ? ERROR_PROC_NOT_FOUND : wd.err);
        return FALSE;
    }
    return wd.eval(filter, pPacket, packetLen, pAddr);
}
