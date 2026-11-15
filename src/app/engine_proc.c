/*
 * TurkishDPI - the engine child process (TurkishDPI.exe --engine ...):
 * command line from a preset, start (job object, stdout pipe), stop, the
 * stdout reader (log lines, STATS, "Filter activated", driver errors) and
 * the window text for a driver error.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "app_int.h"
#include "presets.h"

static HANDLE g_reader;               /* engine stdout reader thread */

PROCESS_INFORMATION g_engine;
char g_running_args[1024];     /* arguments of the running engine */
HANDLE g_engine_active;
volatile LONG g_engine_err = 0;

/* ---------- engine process control ---------- */
/* tests/presets_test.c carries a copy of this expansion: change both. */
static void build_args(int preset, int dns, char *out, size_t cap) {
    const char *src = PRESETS[preset].args;
    const char *tag = strstr(src, "{DNS}");
    char dnsargs[512];
    const dns_server_t *d = &DNS_SERVERS[dns];
    size_t n;

    snprintf(dnsargs, sizeof(dnsargs),
             "--dns-addr %s --dns-port %u --dnsv6-addr %s --dnsv6-port %u%s",
             d->v4, d->port, d->v6, d->port, g_dns_hybrid ? " --dns-hybrid" : "");
    for (int i = 0; g_dns_hybrid && i < g_n_block_ips; i++) {
        size_t l = strlen(dnsargs);
        snprintf(dnsargs + l, sizeof(dnsargs) - l, " --dns-block-ip %s", g_block_ips[i]);
    }
    if (tag)
        snprintf(out, cap, "%.*s%s%s", (int)(tag - src), src, dnsargs, tag + 5);
    else
        snprintf(out, cap, "%s", src);
    n = strlen(out);
    if (!g_payment_protect && n + 24 < cap)
        strcat(out, " --no-payment-exclude");
}

static DWORD WINAPI engine_reader(LPVOID p) {
    HANDLE pipe = (HANDLE)p;
    char buf[2048], line[514];
    size_t ll = 0;
    DWORD n;
    while (ReadFile(pipe, buf, sizeof(buf), &n, NULL) && n) {
        for (DWORD i = 0; i < n; i++) {
            int eol = buf[i] == '\n';
            if (!eol && buf[i] != '\r' && ll < sizeof(line) - 1) {
                line[ll++] = buf[i];
                if (ll < sizeof(line) - 1) continue;
                eol = 1;   /* over-long line: flush it, nothing is dropped */
            }
            if (eol) {
                line[ll] = 0;
                if (strncmp(line, "STATS ", 6) != 0) {   /* counters stay out of the log */
                    line[ll] = '\r';
                    line[ll + 1 < sizeof(line) ? ll + 1 : ll] = '\n';
                    log_write(line, (DWORD)(ll + 2 <= sizeof(line) ? ll + 2 : ll + 1));
                    line[ll] = 0;
                }
                if (!strncmp(line, "STATS ", 6)) {
                    unsigned long a = 0, b = 0, c = 0, d = 0, e = 0;
                    if (sscanf(line + 6, "packets=%lu https=%lu http=%lu excluded=%lu dns=%lu",
                               &a, &b, &c, &d, &e) == 5) {
                        EnterCriticalSection(&g_lock);
                        g_ui.st_packets = a; g_ui.st_https = b; g_ui.st_http = c;
                        g_ui.st_excluded = d; g_ui.st_dns = e;
                        LeaveCriticalSection(&g_lock);
                        ui_refresh();
                    }
                    ll = 0;
                    continue;
                }
                if (strstr(line, "Filter activated"))
                    SetEvent(g_engine_active);
                else if (!strncmp(line, "Error opening filter: ", 22))
                    InterlockedExchange(&g_engine_err, atol(line + 22));
                ll = 0;
            }
        }
    }
    CloseHandle(pipe);
    return 0;
}

void engine_stop(void) {
    PROCESS_INFORMATION pi;
    HANDLE reader;
    EnterCriticalSection(&g_lock);
    pi = g_engine;
    ZeroMemory(&g_engine, sizeof(g_engine));
    reader = g_reader;
    g_reader = NULL;
    g_running_preset = -1;
    g_running_args[0] = 0;
    LeaveCriticalSection(&g_lock);
    /* slow part outside the lock, so painting never waits on it */
    if (pi.hProcess) {
        TerminateProcess(pi.hProcess, 0);
        WaitForSingleObject(pi.hProcess, 3000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    if (reader) {
        WaitForSingleObject(reader, 2000);   /* pipe closes with the process */
        CloseHandle(reader);
    }
}

int engine_alive(void) {
    return g_engine.hProcess && WaitForSingleObject(g_engine.hProcess, 0) == WAIT_TIMEOUT;
}

/* Returns 1 when the filter is active, 0 on failure (g_engine_err may be set). */
int engine_start(int preset, int dns) {
    char args[1024];
    wchar_t cmd[2048], wargs[1024];
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd = NULL, wr = NULL, waits[2], t;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD r;

    EnterCriticalSection(&g_lock);
    g_ui.driver_err = 0;   /* an old driver error must not label a new failure */
    LeaveCriticalSection(&g_lock);
    /* nor make engine_fatal() stop on a failure before the engine ran */
    InterlockedExchange(&g_engine_err, 0);
    build_args(preset, dns, args, sizeof(args));
    /* Already running with exactly these arguments: keep it. Restarting
     * would only drop the user's connections for nothing (a watchdog or
     * rescan that ends on the same preset). */
    if (g_running_preset >= 0 && engine_alive() && !strcmp(args, g_running_args)) {
        g_running_preset = preset;
        return 1;
    }
    engine_stop();
    if (g_quitting) return 0;
    MultiByteToWideChar(CP_ACP, 0, args, -1, wargs, 1024);
    swprintf(cmd, 2048, L"\"%ls\" --engine %ls", g_exe, wargs);
    log_line("starting engine: preset %d: %s", preset, args);

    if (!CreatePipe(&rd, &wr, &sa, 0)) return 0;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wr;
    si.hStdError = wr;

    ResetEvent(g_engine_active);
    InterlockedExchange(&g_engine_err, 0);
    EnterCriticalSection(&g_lock);
    g_ui.st_packets = g_ui.st_https = g_ui.st_http = g_ui.st_excluded = g_ui.st_dns = 0;
    LeaveCriticalSection(&g_lock);
    if (!CreateProcessW(g_exe, cmd, NULL, NULL, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED | ABOVE_NORMAL_PRIORITY_CLASS,
                        NULL, g_dir, &si, &pi)) {
        log_line("CreateProcess failed: %lu", GetLastError());
        CloseHandle(rd); CloseHandle(wr);
        return 0;
    }
    CloseHandle(wr);
    AssignProcessToJobObject(g_job, pi.hProcess);   /* dies with us */
    t = CreateThread(NULL, 64 * 1024, engine_reader, rd, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) CloseHandle(rd);
    /* publish before it runs, so a concurrent engine_stop() always sees it */
    EnterCriticalSection(&g_lock);
    g_engine = pi;
    g_reader = t;
    LeaveCriticalSection(&g_lock);
    if (g_quitting) { engine_stop(); return 0; }
    ResumeThread(pi.hThread);

    waits[0] = g_engine_active;
    waits[1] = pi.hProcess;
    r = WaitForMultipleObjects(2, waits, FALSE, 10000);
    if (r == WAIT_OBJECT_0) {
        g_running_preset = preset;
        memcpy(g_running_args, args, sizeof(g_running_args));
        EnterCriticalSection(&g_lock);
        g_ui.started_tick = GetTickCount();
        LeaveCriticalSection(&g_lock);
        Sleep(300);  /* let the DNS cache flush and filters settle */
        return 1;
    }
    /* The engine printed its error and exited: let the reader finish the
     * pipe before g_engine_err is read, otherwise the reason is lost. */
    if (r == WAIT_OBJECT_0 + 1 && t)
        WaitForSingleObject(t, 2000);
    log_line("engine did not start (wait=%lu, err=%ld)", r, g_engine_err);
    engine_stop();
    return 0;
}

/* The driver WinDivert loads on this system (as in sys_install_copy and
 * windivert_dyn.c): a 32-bit build on 64-bit Windows needs the 64-bit one. */
static const wchar_t *needed_driver(void) {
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

/* Text for a driver error; never NULL. Controller thread only (static buffer). */
const wchar_t *windivert_error_text(long e) {
    static wchar_t buf[160];
    switch (e) {
    /* each text fits g_ui.detail (159 chars) and four lines of the window */
    case 2:
        _snwprintf(buf, 159, L"%ls bulunamadı. Zip'teki tüm dosyaları exe ile aynı klasöre "
                             L"çıkarın; dosya varsa antivirüs karantinasına bakın.", needed_driver());
        buf[159] = 0;
        return buf;
    case 126:  return L"WinDivert.dll bulunamadı. Zip'teki tüm dosyaları exe ile aynı klasöre "
                      L"çıkarın; dosya varsa antivirüs karantinasına bakın.";
    case 1920: return L"WinDivert dosyalarına erişilemiyor: antivirüs engellemiş ya da başka bir "
                      L"program kullanıyor olabilir.";
    case 5:    return L"Yönetici izni gerekiyor. Programı yönetici olarak çalıştırın.";
    case 577:  return L"Sürücü imzası doğrulanamadı. Windows güncellemelerini yükleyin.";
    case 654:  return L"Başka sürümde bir WinDivert sürücüsü yüklü (eski GoodbyeDPI/zapret?). "
                      L"Onları kapatıp bilgisayarı yeniden başlatın.";
    case 1275: return L"Sürücü bir güvenlik yazılımı tarafından engellendi (ör. Kaspersky).";
    case 1753: return L"Base Filtering Engine (BFE) hizmeti kapalı. Hizmetler'den açın.";
    case 193:  return L"WinDivert.dll bu Windows'a uymuyor (x64/x86 zip'i karışmış olabilir). "
                      L"Doğru zip'i indirin.";
    case 1006: return L"WinDivert dosyaları beklenenler değil (değiştirilmiş ya da başka sürüm), "
                      L"güvenlik için yüklenmedi. Resmi zip'i yeniden indirin.";
    case 50:   return L"ARM işlemcili Windows desteklenmiyor: WinDivert sürücüsünün ARM64 sürümü yok. "
                      L"x64 veya x86 işlemcili bir bilgisayar gerekir.";
    default:
        /* the log has nothing more than the code: say what to try */
        _snwprintf(buf, 159, L"WinDivert sürücüsü açılamadı (hata %ld). Başka bir WinDivert aracı "
                             L"(GoodbyeDPI, zapret) çalışıyorsa kapatıp yeniden deneyin.", e);
        buf[159] = 0;
        return buf;
    }
}
