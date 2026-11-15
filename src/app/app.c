/*
 * TurkishDPI - automatic DPI circumvention for Turkey.
 *
 * One small native executable with two roles:
 *
 *   TurkishDPI.exe                 the app: finds a working strategy by itself
 *                                  (learning per network), runs it, watches it
 *                                  and re-tunes when something changes.
 *   TurkishDPI.exe --engine ARGS   the packet engine (src/engine/engine.c,
 *                                  options in engine_main).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 * The engine's IPv4 packet path and its helpers come from Shroudly
 * (umutxyp/Shroudly, MIT; see THIRD_PARTY_LICENSES.txt).
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <iphlpapi.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "sysdll.h"
#include "app.h"
#include "app_int.h"
#include "presets.h"
#include "version.h"
#include "system.h"
#include "engine.h"
#include "startplan.h"

/* ---------- shared state ---------- */
CRITICAL_SECTION g_lock;
ui_state_t g_ui;
int g_auto = 1, g_preset = 0, g_paused = 0, g_payment_protect = 1;
int g_payment_shown = 1;
wchar_t g_log[MAX_PATH], g_ini[MAX_PATH];

wchar_t g_dir[MAX_PATH], g_exe[MAX_PATH];
/* The running exe's file, opened at start without delete sharing: it cannot
 * be renamed and swapped for another file while we run, and it is what gets
 * copied into Program Files for the logon task (sys_install_copy). */
HANDLE g_self_exe = INVALID_HANDLE_VALUE;
HANDLE g_mutex;                /* single-instance mutex (owned by the UI thread) */
HANDLE g_job, g_cmd_event, g_net_event, g_resume_event, g_quit_event;
/* Small command queue: clicks are never lost or merged (UI -> controller). */
#define CMD_QUEUE 16
static struct { LONG cmd, arg; } g_cmdq[CMD_QUEUE];
static int g_cmdq_head, g_cmdq_count;
volatile LONG g_quitting = 0;  /* uninstall/exit in progress: start nothing */
static volatile LONG g_scan_aborted = 0;
static int g_last_score = -1;         /* score that put us in ST_PARTIAL */
static long g_last_fatal = 0;         /* last driver error that was announced */
static wchar_t g_site_req[256];
int g_dns = 0, g_running_preset = -1, g_quiet_start = 0;
int g_watchdog_min = 10;
int g_dns_hybrid = 1;          /* DnsHybrid in the ini */
char g_block_ips[8][16];       /* block-page answers learned on this network */
int g_n_block_ips = 0;
static wchar_t g_rival_notified[48];

/* ---------- state updates (worker thread -> UI) ---------- */
void set_state(state_kind_t k, const wchar_t *status, const wchar_t *detail) {
    EnterCriticalSection(&g_lock);
    g_ui.kind = k;
    if (status) { wcsncpy(g_ui.status, status, 127); g_ui.status[127] = 0; }
    if (detail) { wcsncpy(g_ui.detail, detail, 159); g_ui.detail[159] = 0; }
    g_ui.preset = g_running_preset;
    g_ui.dns = g_dns;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

void set_targets_ui(const int *ok, const int *ms) {
    int sum = 0, cnt = 0;
    EnterCriticalSection(&g_lock);
    g_ui.ntargets = g_ntargets;
    for (int i = 0; i < g_ntargets; i++) {
        wcsncpy(g_ui.target[i], g_targets[i], 63);
        g_ui.target[i][63] = 0;
        g_ui.target_ok[i] = ok ? ok[i] : -1;
        g_ui.target_ms[i] = ms ? ms[i] : -1;
        if (ok && ok[i] && ms && ms[i] > 0) { sum += ms[i]; cnt++; }
    }
    g_ui.avg_ms = cnt ? sum / cnt : -1;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

int notify(const wchar_t *title, const wchar_t *text) {
    NOTIFYICONDATAW n;
    if (g_quiet_start) return 0;
    ZeroMemory(&n, sizeof(n));
    n.cbSize = sizeof(n);
    n.hWnd = ui_hwnd();
    n.uID = 1;
    n.uFlags = NIF_INFO;
    wcsncpy(n.szInfoTitle, title, 63);
    wcsncpy(n.szInfo, text, 255);
    n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON | NIIF_NOSOUND;
    n.hBalloonIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
    return Shell_NotifyIconW(NIM_MODIFY, &n) ? 1 : 0;
}

/* Kind of state the user was last told about with a balloon (see notify_state). */
static state_kind_t g_notified_kind = ST_STARTING;

/* ---------- why the controller is doing what it does ---------- */
/* Set before each scan/start; written to the log ("decision: ... reason=")
 * and shown next to the profile name, so a re-tune is never unexplained. */
typedef enum {
    WHY_STARTUP, WHY_USER_RESCAN, WHY_USER_AUTO, WHY_USER_PROFILE, WHY_RESUME_PAUSE,
    WHY_SETTINGS, WHY_NETWORK, WHY_WAKE, WHY_WATCHDOG, WHY_CRASH, WHY_ONLINE, WHY_SITE_TEST,
    WHY_KNOWN_NET, WHY_DNS_SWITCH
} why_t;

static const struct { const char *code; const wchar_t *text; } WHY[] = {
    { "startup",       L"açılışta seçildi" },
    { "user_rescan",   L"yeniden taramada seçildi" },
    { "user_auto",     L"otomatik moda geçince seçildi" },
    { "user_profile",  L"elle seçildi" },
    { "resume",        L"devam ettirildi" },
    { "settings",      L"ayar değişince yeniden başlatıldı" },
    { "network",       L"ağ değişince seçildi" },
    { "wake",          L"uykudan dönünce seçildi" },
    { "watchdog",      L"bekçi sorun bulunca seçildi" },
    { "engine_crash",  L"motor kapanınca yeniden başlatıldı" },
    { "online",        L"internet gelince seçildi" },
    { "site_test",     L"site testi için seçildi" },
    { "known_network", L"bilinen ağda hızlı seçildi" },   /* fast_start */
    { "dns_switch",    L"DNS değişince seçildi" },        /* deferred DNS switch failed */
};
static const char *g_reason_code = "startup";
static const wchar_t *g_reason_text = L"açılışta seçildi";

static why_t g_reason_why = WHY_STARTUP;

static void set_reason(why_t w) {
    g_reason_why = w;
    g_reason_code = WHY[w].code;
    g_reason_text = WHY[w].text;
}

/* ---------- start timing ("start: <phase> t=<ms>") ---------- */
/* Milliseconds since this process was created, for the few "start:" lines
 * that let a real start be measured from the log. Monotonic: the
 * performance counter from start_clock_init() (first thing in main), plus
 * the wall-clock distance between process creation and that moment, which
 * is taken once (an NTP correction later at logon does not skew it). */
static LARGE_INTEGER g_qpc0, g_qpf;
static unsigned long g_clock_offset_ms;

static void start_clock_init(void) {
    FILETIME c, e, k, u, now;
    ULARGE_INTEGER a, b;
    if (!QueryPerformanceFrequency(&g_qpf) || !QueryPerformanceCounter(&g_qpc0)) g_qpf.QuadPart = 0;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return;
    GetSystemTimeAsFileTime(&now);
    a.LowPart = c.dwLowDateTime;
    a.HighPart = c.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    if (b.QuadPart > a.QuadPart && b.QuadPart - a.QuadPart < 600000000ull)   /* < 60 s: plausible */
        g_clock_offset_ms = (unsigned long)((b.QuadPart - a.QuadPart) / 10000u);
}

static unsigned long ms_since_start(void) {
    LARGE_INTEGER now;
    if (g_qpf.QuadPart <= 0 || !QueryPerformanceCounter(&now)) return 0;
    return g_clock_offset_ms + (unsigned long)((now.QuadPart - g_qpc0.QuadPart) * 1000 / g_qpf.QuadPart);
}

/* Only during the process start (until the deferred work is done). */
static int g_start_timing = 1;

static void start_mark(const char *phase) {
    if (g_start_timing) log_line("start: %s t=%lums", phase, ms_since_start());
}

/* ---------- probing ---------- */
static int control_ok(void) {
    return probe_https_many(g_control, g_ncontrol, 5000, NULL, NULL) > 0;
}

/* Probes all target sites, updates the UI, returns how many opened. */
int targets_score(int *avg_ms) {
    int ok[PROBE_MAX_HOSTS], ms[PROBE_MAX_HOSTS], score, sum = 0, cnt = 0;
    probe_flush_dns_cache();
    score = probe_https_many(g_targets, g_ntargets, 5000, ok, ms);
    for (int i = 0; i < g_ntargets; i++)
        if (ok[i] && ms[i] > 0) { sum += ms[i]; cnt++; }
    if (avg_ms) *avg_ms = cnt ? sum / cnt : -1;
    set_targets_ui(ok, ms);
    return score;
}

typedef struct { int idx, ms; } dns_job_t;

static DWORD WINAPI dns_job(LPVOID p) {
    dns_job_t *j = (dns_job_t *)p;
    int best = -1;
    /* best of two: one lost packet or a cold cache must not decide */
    for (int k = 0; k < 2; k++) {
        int m = probe_dns_ms(DNS_SERVERS[j->idx].v4, DNS_SERVERS[j->idx].port, "discord.com",
                             1200, NULL, NULL);
        if (m >= 0 && (best < 0 || m < best)) best = m;
    }
    j->ms = best;
    return 0;
}

/* Measures every clean resolver in parallel and keeps the fastest one that
 * answers truthfully. The one used before stays unless another is clearly
 * (>20%) faster, so the choice does not flap between near-equal servers. */
static void pick_dns(void) {
    dns_job_t jobs[DNS_SERVER_COUNT];
    HANDLE th[DNS_SERVER_COUNT];
    int saved = smart_get_dns(g_dns), best = -1;

    for (int i = 0; i < DNS_SERVER_COUNT; i++) {
        jobs[i].idx = i;
        jobs[i].ms = -1;
        th[i] = CreateThread(NULL, 64 * 1024, dns_job, &jobs[i], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!th[i]) dns_job(&jobs[i]);
    }
    for (int i = 0; i < DNS_SERVER_COUNT; i++)
        if (th[i]) { WaitForSingleObject(th[i], INFINITE); CloseHandle(th[i]); }
    for (int i = 0; i < DNS_SERVER_COUNT; i++)
        if (jobs[i].ms >= 0 && (best < 0 || jobs[i].ms < jobs[best].ms)) best = i;

    if (best < 0) {
        log_line("no clean DNS answered, keeping %s", DNS_SERVERS[g_dns].v4);
        return;
    }
    if (saved >= 0 && saved < DNS_SERVER_COUNT && jobs[saved].ms >= 0 &&
        jobs[saved].ms * 8 <= jobs[best].ms * 10)
        best = saved;
    if (best != g_dns)
        log_line("DNS -> %s:%u (%d ms)", DNS_SERVERS[best].v4, DNS_SERVERS[best].port, jobs[best].ms);
    g_dns = best;
    smart_set_dns(best);
    EnterCriticalSection(&g_lock);
    g_ui.dns_ms = jobs[best].ms;
    LeaveCriticalSection(&g_lock);
}

/* Learns which addresses this network's resolver answers blocked names with
 * (needs the engine stopped, so the real answers are seen). Kept per network. */
static void load_block_ips(void);

static int learn_block_ips(void) {
    char found[8][16];
    wchar_t sec[80], key[8], val[32];
    int n = probe_learn_block_ips(DNS_SERVERS[g_dns].v4, DNS_SERVERS[g_dns].port, found, 8);
    swprintf(sec, 80, L"net_%ls", smart_network_id());
    if (n > 0) {
        for (int i = 0; i < n; i++) {
            swprintf(key, 8, L"b%d", i);
            MultiByteToWideChar(CP_ACP, 0, found[i], -1, val, 32);
            WritePrivateProfileStringW(sec, key, val, g_ini);
        }
        swprintf(key, 8, L"b%d", n);
        WritePrivateProfileStringW(sec, key, NULL, g_ini);
        log_line("learned %d block-page address(es), first %s", n, found[0]);
    }
    load_block_ips();
    return n;
}

static unsigned long long now_seconds(void) {
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return u.QuadPart / 10000000ull;
}

/* Learning needs the engine stopped (a moment without protection), so it is
 * done at most once a day per network; block pages rarely change. */
#define BLOCK_IP_RELEARN_S (24ull * 3600ull)

static int block_ips_stale(void) {
    wchar_t sec[80], val[32];
    unsigned long long t;
    swprintf(sec, 80, L"net_%ls", smart_network_id());
    GetPrivateProfileStringW(sec, L"bt", L"", val, 32, g_ini);
    if (!val[0]) return 1;
    t = _wcstoui64(val, NULL, 10);
    return now_seconds() < t || now_seconds() - t > BLOCK_IP_RELEARN_S;
}

static void learn_block_ips_if_stale(void) {
    wchar_t sec[80], val[32];
    if (!block_ips_stale()) { load_block_ips(); return; }
    engine_stop();   /* the network's real answers must be seen */
    swprintf(sec, 80, L"net_%ls", smart_network_id());
    /* Nothing found (no DNS blocking here, or a bad moment): try again in an
     * hour instead of a day, so a passing DNS problem is not remembered. */
    _ui64tow(now_seconds() - (learn_block_ips() > 0 ? 0 : BLOCK_IP_RELEARN_S - 3600ull), val, 10);
    WritePrivateProfileStringW(sec, L"bt", val, g_ini);
}

/* Block-page addresses stored for the current network. Every value is
 * validated: it ends up on the elevated engine's command line. */
static void load_block_ips(void) {
    wchar_t sec[80], key[8], val[32];
    swprintf(sec, 80, L"net_%ls", smart_network_id());
    g_n_block_ips = 0;
    for (int i = 0; i < 8; i++) {
        char a[16];
        struct in_addr tmp;
        swprintf(key, 8, L"b%d", i);
        GetPrivateProfileStringW(sec, key, L"", val, 32, g_ini);
        if (!val[0]) break;
        if (WideCharToMultiByte(CP_ACP, 0, val, -1, a, sizeof(a), NULL, NULL) <= 0) continue;
        if (inet_pton(AF_INET, a, &tmp) != 1) continue;
        memcpy(g_block_ips[g_n_block_ips++], a, sizeof(a));
    }
    EnterCriticalSection(&g_lock);
    g_ui.n_block_ips = g_n_block_ips;
    g_ui.hybrid = g_dns_hybrid;
    LeaveCriticalSection(&g_lock);
}

/*
 * 1 when the last engine start failed in a way no other preset can fix: any
 * driver error the engine reported, except 87 (filter syntax, i.e. a bug in
 * that one preset's arguments, worth trying the others). No reported code
 * (timeout, crash) is not fatal either. The caller stops at once and records
 * nothing in the learned stats: the presets are not at fault.
 */
#define ENGINE_ERR_FILTER_SYNTAX 87

static int engine_fatal(void) {
    long e = g_engine_err;
    const wchar_t *msg;
    wchar_t st[64];
    if (e == 0 || e == ENGINE_ERR_FILTER_SYNTAX) return 0;
    msg = windivert_error_text(e);
    log_line("driver error %ld: stopping, no preset is tried or recorded", e);
    swprintf(st, 64, L"Sürücü başlatılamadı (%ld)", e);
    EnterCriticalSection(&g_lock);
    g_ui.driver_err = e;
    LeaveCriticalSection(&g_lock);
    set_state(ST_ERROR, st, msg);
    g_quiet_start = 0;
    if (e != g_last_fatal) {   /* no repeated balloons from the watchdog */
        notify(L"TurkishDPI çalışamıyor", msg);
        g_notified_kind = ST_ERROR;   /* the next success is news again */
        g_last_fatal = e;
    }
    return 1;
}

/*
 * Balloon policy: a balloon only when the kind of state the user was last
 * told about changes (e.g. error -> active, active -> partial). Restarts after
 * an engine crash, watchdog re-checks, setting changes and rescans that end
 * where they started stay silent; the log and the window still show them.
 * A quiet start (--tray) records the state without showing it.
 */

static void notify_state(state_kind_t kind, const wchar_t *title, const wchar_t *text) {
    if (kind == g_notified_kind) return;
    g_notified_kind = kind;
    notify(title, text);
}

static void announce(int p, int score) {
    wchar_t d[160];
    g_preset = p;
    g_last_fatal = 0;
    g_last_score = score;
    EnterCriticalSection(&g_lock);
    g_ui.driver_err = 0;
    LeaveCriticalSection(&g_lock);
    config_save();
    _snwprintf(d, 159, L"%ls · %ls", PRESETS[p].name, g_reason_text);
    d[159] = 0;
    EnterCriticalSection(&g_lock);
    wcsncpy(g_ui.reason, g_reason_text, 63);
    g_ui.reason[63] = 0;
    LeaveCriticalSection(&g_lock);
    log_line("decision: preset %d (%d/%d) reason=%s", p, score, g_ntargets, g_reason_code);
    if (score >= g_ntargets) {
        set_state(ST_ACTIVE, L"Koruma aktif", d);
        notify_state(ST_ACTIVE, L"TurkishDPI aktif", PRESETS[p].name);
    } else {
        set_state(ST_PARTIAL, L"Kısmen aktif", d);
        notify_state(ST_PARTIAL, L"TurkishDPI kısmen çalışıyor",
                     L"Bazı test siteleri açılamadı; en iyi sonuç veren profil kullanılıyor.");
    }
    g_quiet_start = 0;
}

/* Autopilot-style checks of the rest of the system (cheap, run per scan). */
static void system_checks(void) {
    wchar_t rival[48] = L"";
    int broken;
    sys_find_rival(rival, 48);
    broken = sys_proxy_broken();
    EnterCriticalSection(&g_lock);
    wcscpy(g_ui.rival, rival);
    g_ui.proxy_broken = broken;
    LeaveCriticalSection(&g_lock);
    if (rival[0] && wcscmp(rival, g_rival_notified) != 0) {
        wchar_t msg[200];
        swprintf(msg, 200, L"%ls çalışıyor. İki araç aynı bağlantıları değiştirirse siteler açılmaz; "
                           L"%ls'ı kapatın.", rival, rival);
        if (notify(L"Çakışan program", msg))
            wcscpy(g_rival_notified, rival);
        log_line("rival tool running");
    }
    if (broken) log_line("system proxy points at a dead local port");
    ui_refresh();
}

void app_repair_proxy(void) {
    if (sys_proxy_repair()) {
        log_line("system proxy switched off (was pointing at nothing)");
        EnterCriticalSection(&g_lock);
        g_ui.proxy_broken = 0;
        LeaveCriticalSection(&g_lock);
        ui_refresh();
    }
}

static HANDLE g_controller;
static DWORD g_controller_id;

/* Stops the controller thread (it checks g_quitting between steps) so that
 * nothing restarts the engine or writes files while we tear down. */
/* Returns 1 when the controller thread is known to have ended (or never ran). */
int stop_controller(DWORD wait_ms) {
    InterlockedExchange(&g_quitting, 1);
    if (g_quit_event) SetEvent(g_quit_event);
    SetEvent(g_cmd_event);
    if (!g_controller) return 1;
    if (GetCurrentThreadId() == g_controller_id) return 0;   /* still running: it is us */
    return WaitForSingleObject(g_controller, wait_ms) == WAIT_OBJECT_0;
}

/*
 * The payment toggle shows its new state at once, but the controller applies
 * it (CMD_PAYMENT). If we quit before it popped that command, the ini would
 * keep the old value: apply and save it here. UI thread only (it owns
 * g_payment_shown; in --selftest app_exit runs on the controller thread and
 * there is no toggle), and only once the controller has ended, so nothing
 * else touches g_payment_protect or the ini.
 */
void apply_pending_payment(int controller_stopped) {
    HWND w = ui_hwnd();
    if (!controller_stopped || !w || GetWindowThreadProcessId(w, NULL) != GetCurrentThreadId()) return;
    if ((g_payment_shown != 0) == (g_payment_protect != 0)) return;
    g_payment_protect = g_payment_shown != 0;
    config_save();
    log_line("payment protection %s (applied at exit)", g_payment_protect ? "on" : "off");
}

/* Exit / uninstall: the window and the tray icon go away first, so the
 * slow part (joining the controller, stopping the engine, schtasks, file
 * deletion - seconds on the UI thread) does not look like a hung window. */
void ui_hide_for_exit(void) {
    NOTIFYICONDATAW n;
    HWND w = ui_hwnd();
    ZeroMemory(&n, sizeof(n));
    n.cbSize = sizeof(n);
    n.hWnd = w;
    n.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &n);
    if (w && IsWindowVisible(w)) {
        /* app_exit also runs on the controller thread (--selftest): never
         * wait on the UI thread from there */
        if (GetWindowThreadProcessId(w, NULL) == GetCurrentThreadId()) ShowWindow(w, SW_HIDE);
        else ShowWindowAsync(w, SW_HIDE);
    }
}

void app_uninstall(void) {
    ui_hide_for_exit();
    log_line("uninstall: window hidden, stopping");
    apply_pending_payment(stop_controller(30000));   /* moot: the ini is removed below */
    engine_stop();
    run_hidden(L"schtasks.exe", L"/Delete /F /TN \"TurkishDPI\"");
    sys_uninstall(g_dir);
    sys_uninstall_install_dir(g_exe);
    probe_flush_dns_cache();
    MessageBoxW(NULL, L"TurkishDPI kaldırıldı: başlangıç görevi, Program Files kopyası, ayarlar, günlük ve "
                      L"WinDivert sürücü hizmeti silindi.\n"
                      L"Son olarak TurkishDPI.exe dosyasını silebilirsiniz.", L"TurkishDPI",
                MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);
    ExitProcess(0);
}

static int cmd_pending(void) {
    int n;
    EnterCriticalSection(&g_lock);
    n = g_cmdq_count;
    LeaveCriticalSection(&g_lock);
    return n > 0 || g_quitting;
}

static LONG cmd_pop(LONG *arg) {
    LONG c = CMD_NONE;
    EnterCriticalSection(&g_lock);
    if (g_cmdq_count) {
        c = g_cmdq[g_cmdq_head].cmd;
        *arg = g_cmdq[g_cmdq_head].arg;
        g_cmdq_head = (g_cmdq_head + 1) % CMD_QUEUE;
        g_cmdq_count--;
    }
    LeaveCriticalSection(&g_lock);
    return c;
}

/* ---------- fast start state (see fast_start) ---------- */
/* Work a fast start puts off until protection is on; done by the controller
 * loop between commands (deferred_run). */
#define DEF_AUTOSTART 1   /* logon task query + migration (schtasks, file copy) */
#define DEF_DNS       2   /* re-measure the clean DNS servers                  */
static int g_deferred = 0;
static int g_fast_preset = -1;          /* preset the fast path started, until a scan/manual start */
static void manual_start(int p);

/* The fast path's verification round, handed to the full scan it falls back
 * to: the scan's first trial is the same preset on the same engine process,
 * so it is not probed twice (and recorded once, by the scan, as always). */
static struct {
    int valid, preset, score, ms;
    DWORD pid;
    char args[sizeof(g_running_args)];
} g_carry;

static DWORD engine_pid(void) {
    DWORD pid;
    EnterCriticalSection(&g_lock);
    pid = g_engine.hProcess ? g_engine.dwProcessId : 0;
    LeaveCriticalSection(&g_lock);
    return pid;
}

/*
 * Smart scan:
 *  1. no internet -> wait (never blame the presets for a dead link)
 *  2. pick a reachable DNS (remembered per network)
 *  3. try presets best-first using what was learned on this network
 *  4. on a new network, after the first full success also measure up to two
 *     untried presets and keep the fastest (one-time learning cost)
 */
/*
 * What every start does first (the full scan always did; the fast start and
 * the manual start do it too): which network is this (it may have changed
 * while paused, when network events are not acted on), its block-page
 * addresses, the rest of the system, and whether there is internet at all.
 * Returns 0 when the control sites are unreachable: the state is "offline"
 * (the controller polls every 30 s) and nothing is recorded or learned.
 * The running engine (if any) stays on; it is only blamed after a second
 * check without it.
 */
static int start_prelude(void) {
    probe_flush_dns_cache();
    smart_network_changed();
    if (g_dns_hybrid) load_block_ips();   /* this network's, not the last one's */
    EnterCriticalSection(&g_lock);
    g_ui.scan_pos = g_ui.scan_total = 0;  /* no stale "k/N" of an earlier scan */
    LeaveCriticalSection(&g_lock);
    system_checks();
    if (!control_ok()) {
        int had_engine = g_running_preset >= 0;
        engine_stop();   /* never blame the link for what the engine broke */
        if (!had_engine || !control_ok()) {
            set_state(ST_OFFLINE, L"İnternet bağlantısı yok", L"Bağlantı gelince otomatik başlayacak");
            log_line("control sites unreachable, waiting for network");
            return 0;
        }
    }
    return 1;
}

static void scan_walk(int carry_valid);

/* Start of a full scan (before its prelude): resets and the reason line. */
static void scan_begin(void) {
    g_fast_preset = -1;              /* a scan decides from here on ...       */
    g_deferred &= ~DEF_DNS;          /* ... and measures the DNS itself       */
    InterlockedExchange(&g_scan_aborted, 0);
    log_line("scan: reason=%s", g_reason_code);
    /* A confirmed watchdog failure or the user's "rescan" must not end with
     * the same, possibly wedged engine process kept alive: restart it even
     * if the same preset wins again. */
    if (g_reason_why == WHY_WATCHDOG || g_reason_why == WHY_USER_RESCAN)
        g_running_args[0] = 0;
}

static void auto_scan(void) {
    g_carry.valid = 0;
    scan_begin();
    /* Manual mode: the user's fixed preset holds until they change it. A
     * rescan, a watchdog failure or a finished interrupted scan re-check that
     * preset (restarted, see above) instead of choosing another one;
     * manual_start runs the same prelude (network, link) first. */
    if (!g_auto) {
        log_line("scan: manual mode, preset %d is re-checked, not replaced", g_preset);
        manual_start(g_preset);
        return;
    }
    set_state(ST_SCANNING, L"Bağlantı kontrol ediliyor…", L"");
    /* The running engine (if any) stays on while the connection and the DNS
     * servers are measured: protection is only interrupted when a different
     * preset actually has to be tried (engine_start keeps an identical one). */
    if (!start_prelude()) return;
    scan_walk(0);
}

/* The scan after its prelude. carry_valid: the fast start's round (g_carry)
 * may stand for the first trial. */
static void scan_walk(int carry_valid) {
    int order[PRESET_COUNT], best = -1, best_score = -1, best_ms = 0;
    int winner = -1, winner_ms = 0, extra = 0;
    int known_before[PRESET_COUNT], learned_before;

    g_carry.valid = 0;               /* only for this scan's first trial */
    set_state(ST_SCANNING, L"En hızlı DNS ölçülüyor…", L"");
    /* Without hybrid DNS the engine drops every DNS answer it did not ask for,
     * including the probes to the clean server it uses: measured with the
     * engine running, that server would look dead and the choice would flap
     * (and restart the engine) on every scan. */
    if (!g_dns_hybrid) engine_stop();
    pick_dns();
    if (g_dns_hybrid) learn_block_ips_if_stale();
    smart_order(order, PRESET_COUNT);
    for (int i = 0; i < PRESET_COUNT; i++) known_before[i] = smart_known(i);
    learned_before = smart_learned_count();

    for (int k = 0; k < PRESET_COUNT; k++) {
        int p = order[k], score, ms;
        wchar_t st[64];
        if (cmd_pending()) {
            log_line("scan: interrupted by a command");
            InterlockedExchange(&g_scan_aborted, 1);
            return;
        }
        if (winner >= 0 && (known_before[p] || extra >= 2)) break;
        EnterCriticalSection(&g_lock);
        g_ui.scan_pos = k + 1;
        g_ui.scan_total = PRESET_COUNT;
        LeaveCriticalSection(&g_lock);
        swprintf(st, 64, winner >= 0 ? L"Optimize ediliyor (%d/%d)" : L"Taranıyor (%d/%d)",
                 k + 1, PRESET_COUNT);
        set_state(ST_SCANNING, st, PRESETS[p].name);
        if (!engine_start(p, g_dns)) {
            if (engine_fatal()) return;
            smart_record(p, 0, 0);
            continue;
        }
        if (carry_valid && p == g_carry.preset && engine_pid() == g_carry.pid &&
            !strcmp(g_running_args, g_carry.args)) {
            score = g_carry.score;   /* same preset, same engine process, same arguments */
            ms = g_carry.ms;
            log_line("preset %d: result of the fast start's check used", p);
        } else {
            score = targets_score(&ms);
        }
        carry_valid = 0;
        smart_record(p, score >= g_ntargets, ms);
        log_line("preset %d score %d/%d avg %d ms", p, score, g_ntargets, ms);
        if (winner >= 0) extra++;
        if (score >= g_ntargets) {
            if (winner < 0 || (ms > 0 && ms < winner_ms * 8 / 10)) {
                winner = p;
                winner_ms = ms;
            }
            /* Known network and a proven preset works: no need to explore. */
            if (known_before[p] && learned_before > 1 && extra == 0) break;
            continue;
        }
        if (score > best_score) { best = p; best_score = score; best_ms = ms; }
    }

    if (winner >= 0) {
        if (g_running_preset != winner && !engine_start(winner, g_dns)) {
            if (!engine_fatal()) set_state(ST_ERROR, L"Başlatılamadı", PRESETS[winner].name);
            return;
        }
        targets_score(NULL);
        announce(winner, g_ntargets);
        return;
    }
    (void)best_ms;
    if (best >= 0 && best_score > 0 && engine_start(best, g_dns)) {
        targets_score(NULL);
        announce(best, best_score);
        return;
    }
    engine_stop();
    if (targets_score(NULL) >= g_ntargets) {
        set_state(ST_STANDBY, L"Engel algılanmadı", L"Bekleme modunda – engel çıkarsa devreye girer");
        log_line("targets reachable without engine; standing by");
        return;
    }
    {
        int was = g_ui.kind == ST_PARTIAL || g_ui.kind == ST_ERROR;
        if (engine_start(g_preset, g_dns)) {
            g_last_score = targets_score(NULL);   /* the watchdog compares against this */
            set_state(ST_PARTIAL, L"Çalışan profil bulunamadı", PRESETS[g_preset].name);
        } else if (engine_fatal()) {
            return;                                /* it already explained itself */
        } else {
            g_last_score = 0;
            set_state(ST_ERROR, L"Çalışan profil bulunamadı", L"Günlük dosyasına bakın");
        }
        if (!was) notify_state(g_ui.kind, L"TurkishDPI", L"Hiçbir profil tüm test sitelerini açamadı.");
    }
}

/*
 * record = 1: the result goes into this network's statistics. A failure only
 * counts once it was confirmed (see watchdog_check). Successes count once an
 * hour (every 6th check at the default interval): otherwise the watchdog's
 * own runs would make up nearly all of the history and push the running
 * preset's success rate towards 100% just for being the one that runs.
 */
static int g_health_passes = 0;

static void health_record(int s) {
    if (g_running_preset >= 0 && g_ui.kind != ST_PARTIAL && (!s || ++g_health_passes % 6 == 0))
        smart_record(g_running_preset, s, 0);
}

static int health_ok(int record) {
    int score, need, s;
    if (g_running_preset >= 0 && !engine_alive()) return 0;
    score = targets_score(NULL);
    /* In partial mode some target is out of reach for every preset (often an
     * IP block). Only getting worse than that is a reason to rescan. */
    need = (g_ui.kind == ST_PARTIAL && g_last_score >= 0) ? g_last_score : g_ntargets;
    s = score >= need;
    if (record) health_record(s);
    return s;
}

/*
 * Watchdog check with a second strike: one failed probe round (a target site
 * having a bad minute, a lost packet) is not worth a rescan that interrupts
 * every connection. A failure is re-checked after a short pause; only a
 * repeated failure counts. Returns 1 healthy, 0 failed twice, -1 interrupted
 * by a command or exit (the caller simply goes back to its loop).
 */
#define WATCHDOG_RECHECK_MS 20000

static int watchdog_check(void) {
    HANDLE w[2];
    DWORD r;
    if (health_ok(0)) { health_record(1); return 1; }
    if (g_running_preset >= 0 && !engine_alive()) return 0;   /* no point waiting */
    log_line("watchdog: first check failed, re-checking in %d s", WATCHDOG_RECHECK_MS / 1000);
    w[0] = g_quit_event;
    w[1] = g_cmd_event;
    r = WaitForMultipleObjects(2, w, FALSE, WATCHDOG_RECHECK_MS);
    if (r == WAIT_OBJECT_0 + 1) SetEvent(g_cmd_event);   /* auto-reset: give it back */
    if (r != WAIT_TIMEOUT || g_quitting) return -1;
    if (health_ok(0)) {
        log_line("watchdog: transient failure, second check passed");
        health_record(1);
        return 1;
    }
    /* only a confirmed failure counts against the preset, and only when the
     * link itself works (the caller then waits offline) */
    if (control_ok()) health_record(0);
    else log_line("watchdog: control sites unreachable too, not recorded against the preset");
    return 0;
}

static void manual_start(int p) {
    int ms, score;
    g_fast_preset = -1;              /* the user's choice: no deferred DNS switch */
    g_deferred &= ~DEF_DNS;
    InterlockedExchange(&g_scan_aborted, 0);
    set_state(ST_SCANNING, L"Başlatılıyor…", PRESETS[p].name);
    /* network identity and the link first: a dead link is "offline" (polled
     * every 30 s), never a failure of the preset nor a partial state */
    if (!start_prelude()) return;
    if (!engine_start(p, g_dns)) {
        if (!engine_fatal()) set_state(ST_ERROR, L"Başlatılamadı", PRESETS[p].name);
        return;
    }
    score = targets_score(&ms);
    smart_record(p, score >= g_ntargets, ms);
    announce(p, score);
}

/* Extract "host" from what the user typed (URL, host, host/path). */
static void normalize_host(const wchar_t *in, wchar_t *out, size_t cap) {
    const wchar_t *s = in, *e;
    size_t n;
    while (*s == L' ') s++;
    if (!_wcsnicmp(s, L"https://", 8)) s += 8;
    else if (!_wcsnicmp(s, L"http://", 7)) s += 7;
    e = s;
    while (*e && *e != L'/' && *e != L':' && *e != L' ' && *e != L'?') e++;
    n = (size_t)(e - s);
    if (n >= cap) n = cap - 1;
    wcsncpy(out, s, n);
    out[n] = 0;
    _wcslwr(out);
}

static void site_result(const wchar_t *fmt, const wchar_t *host) {
    wchar_t h[81], buf[160];
    wcsncpy(h, host, 80);
    h[80] = 0;
    _snwprintf(buf, 159, fmt, h);
    buf[159] = 0;
    EnterCriticalSection(&g_lock);
    wcscpy(g_ui.site_result, buf);
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

/* How site_test_run ended; site_test() turns each into a consistent state. */
typedef enum {
    SITE_UNTOUCHED,    /* the engine was not changed (opens, bad name, IP block) */
    SITE_NO_NET,       /* control sites unreachable                              */
    SITE_INTERRUPTED,  /* a command (or exit) came during the preset search      */
    SITE_NOT_FOUND,    /* every preset tried, none opened it                     */
    SITE_SETTLED       /* a preset was announced, or a driver error was shown    */
} site_end_t;

/* "Site testi": check one site; if blocked, look for a preset that opens it
 * together with the existing targets, then remember the site. */
static site_end_t site_test_run(const wchar_t *raw, int prev) {
    wchar_t host[128];
    const wchar_t *h[1];
    int order[PRESET_COUNT];

    normalize_host(raw, host, 128);
    if (!host[0] || !wcschr(host, L'.')) { site_result(L"Geçersiz adres: %ls", raw); return SITE_UNTOUCHED; }
    h[0] = host;
    site_result(L"%ls test ediliyor…", host);
    probe_flush_dns_cache();
    if (probe_https_many(h, 1, 6000, NULL, NULL) == 1) {
        site_result(L"✓ %ls açılıyor", host);
        return SITE_UNTOUCHED;
    }
    if (!control_ok()) { site_result(L"İnternet yok, %ls test edilemedi", host); return SITE_NO_NET; }

    /* Why does it not open? Only DNS and TLS/SNI blocks can be fixed by a
     * different preset; trying all of them for an IP block or a name that
     * does not exist would just cut the connection for nothing. */
    {
        diag_facts_t f;
        diag_t d;
        site_result(L"%ls inceleniyor (DNS, bağlantı, TLS)…", host);
        probe_collect_facts(host, DNS_SERVERS[g_dns].v4, DNS_SERVERS[g_dns].port,
                            (const char (*)[16])g_block_ips, g_n_block_ips, 4000, &f);
        d = diag_classify(&f);
        log_line("site test: diagnosis %s (system dns %d/%d forged, clean dns %d, tcp %d/%d)",
                 diag_code(d), f.sys_bogus, f.sys_n, f.clean_n, f.tcp_ok, f.tcp_tried);
        if (!diag_bypassable(d)) {
            /* short: the result line is one line wide */
            site_result(d == DIAG_OK ? L"✓ %ls açılıyor"
                      : d == DIAG_NO_DNS ? L"✗ %ls: alan adı bulunamadı (yazım hatası?)"
                      : L"✗ %ls: IP engeli ya da sunucu kapalı – DPI ile aşılamaz", host);
            return SITE_UNTOUCHED;
        }
        /* Manual mode: the user's fixed preset is not replaced by a search
         * (that would also save another preset as theirs). Say what blocks
         * the site and where a solution would be searched. */
        if (!g_auto) {
            log_line("site test: manual mode, no preset search (preset %d kept)", g_preset);
            site_result(d == DIAG_DNS_POISON
                        ? L"✗ %ls: DNS engeli – seçili profil açamıyor; çözümü otomatik mod arar"
                        : L"✗ %ls: SNI/TLS engeli – seçili profil açamıyor; çözümü otomatik mod arar", host);
            return SITE_UNTOUCHED;
        }
        switch (d) {
        case DIAG_DNS_POISON:
            site_result(L"%ls: DNS engeli – çözüm aranıyor…", host);
            break;
        default:
            site_result(L"%ls: SNI/TLS engeli – çözüm aranıyor…", host);
            break;
        }
    }
    set_state(ST_SCANNING, L"Site için çözüm aranıyor…", host);
    smart_order(order, PRESET_COUNT);
    for (int k = 0; k < PRESET_COUNT; k++) {
        int p = order[k];
        if (cmd_pending()) {
            /* not "no preset opened it": the search simply did not finish */
            log_line("site test: interrupted by a command after %d of %d presets", k, PRESET_COUNT);
            site_result(L"%ls testi yarıda kesildi", host);
            return SITE_INTERRUPTED;
        }
        if (p == prev) continue;
        if (!engine_start(p, g_dns)) {
            if (engine_fatal()) {
                site_result(L"✗ %ls test edilemedi: sürücü başlatılamadı", host);
                return SITE_SETTLED;
            }
            continue;
        }
        probe_flush_dns_cache();
        if (probe_https_many(h, 1, 6000, NULL, NULL) == 1 && targets_score(NULL) >= g_ntargets) {
            smart_record(p, 1, 0);
            site_result(targets_add(host)
                        ? L"✓ %ls açıldı – profil değişti ve site hatırlandı"
                        : L"✓ %ls açıldı – profil değişti (izleme listesi dolu)", host);
            announce(p, g_ntargets);
            return SITE_SETTLED;
        }
    }
    site_result(L"✗ %ls: hiçbir profil açamadı (DPI'ın aşamadığı bir engel)", host);
    return SITE_NOT_FOUND;
}

/* Site check while paused: protection stays off (pause means nothing is
 * started until "Devam et"), so only a plain check without the engine runs,
 * and the result line says so. No diagnosis, no preset search. */
static void site_test_paused(const wchar_t *raw) {
    wchar_t host[128];
    const wchar_t *h[1];
    normalize_host(raw, host, 128);
    if (!host[0] || !wcschr(host, L'.')) { site_result(L"Geçersiz adres: %ls", raw); return; }
    h[0] = host;
    log_line("site test while paused: checked without the engine");
    site_result(L"%ls test ediliyor (koruma duraklatıldı)…", host);
    probe_flush_dns_cache();
    if (probe_https_many(h, 1, 6000, NULL, NULL) == 1)
        site_result(L"✓ %ls açılıyor (koruma duraklatıldı, TurkishDPI olmadan denendi)", host);
    else
        site_result(L"✗ %ls açılmadı – koruma duraklatıldı; Devam et'e basıp yeniden deneyin", host);
}

/*
 * Finishes a scan that a command interrupted (auto_scan gives way to every
 * queued command); called by every command or site-test ending that does
 * not replace the scan itself. One rule everywhere; in manual mode
 * (g_auto == 0) auto_scan re-checks the user's fixed preset instead of
 * choosing another one. If yet another command is queued, nothing is started
 * (a scan begun now would give way at once and only cost a DNS measurement):
 * the "interrupted" flag stays set and that command replaces or finishes it.
 */
static void finish_interrupted_scan(void) {
    if (g_paused || g_quitting) return;
    if (cmd_pending()) {
        InterlockedExchange(&g_scan_aborted, 1);
        log_line("scan: interrupted scan left to the next queued command");
        return;
    }
    log_line("scan: finishing the interrupted scan");
    auto_scan();
}

/* Runs a site test and leaves one consistent state for every way it ends:
 * never "scanning" with the engine on a candidate preset. */
static void site_test(const wchar_t *raw) {
    int prev = g_running_preset;
    state_kind_t kind;
    wchar_t status[128], detail[160];

    EnterCriticalSection(&g_lock);   /* what the window showed before the test */
    kind = g_ui.kind;
    memcpy(status, g_ui.status, sizeof(status));
    memcpy(detail, g_ui.detail, sizeof(detail));
    LeaveCriticalSection(&g_lock);

    switch (site_test_run(raw, prev)) {
    case SITE_UNTOUCHED:
        if (g_scan_aborted) finish_interrupted_scan();
        break;
    case SITE_NO_NET:
        /* The engine was not touched. One failed probe round may be a short
         * glitch: the result line says so and the watchdog handles a link
         * that is really down. Only a scan we interrupted must still finish
         * (auto_scan finds the link down and goes offline itself). */
        log_line("site test: control sites unreachable");
        if (g_scan_aborted) finish_interrupted_scan();
        break;
    case SITE_INTERRUPTED:
        if (g_quitting) break;
        if (g_scan_aborted) {
            /* the engine is on a candidate of the interrupted scan: the
             * queued command either replaces that scan or finishes it
             * (controller: "interrupted") */
            log_line("site test: interrupted scan left to the queued command");
            break;
        }
        /* Back to what ran before, without probing (the queued command
         * comes first). engine_start keeps an identical running engine. */
        if (prev >= 0 && !engine_start(prev, g_dns)) {
            if (!engine_fatal()) set_state(ST_ERROR, L"Başlatılamadı", PRESETS[prev].name);
            break;
        }
        if (prev < 0) engine_stop();
        set_state(kind, status, detail);
        log_line("site test: previous state restored (preset %d)", prev);
        break;
    case SITE_NOT_FOUND:
        if (g_scan_aborted)
            finish_interrupted_scan();             /* the scan we interrupted, in either mode */
        else if (!g_auto)
            manual_start(g_preset);                /* a manual choice stays the user's */
        else if (prev >= 0 && engine_start(prev, g_dns))
            announce(prev, targets_score(NULL));   /* the real score, not an assumed one */
        else
            auto_scan();
        break;
    case SITE_SETTLED:
        /* a new preset was announced, or the driver cannot open: either way
         * the interrupted scan (if any) is over */
        InterlockedExchange(&g_scan_aborted, 0);
        break;
    }
}

/* A setting the engine's command line depends on changed (CMD_PAYMENT):
 * restart what runs, no full rescan. While paused nothing
 * runs and nothing is started: the new setting applies at resume. */
static void restart_running(int interrupted) {
    set_reason(WHY_SETTINGS);
    if (g_paused) {
        log_line("settings changed while paused: applied on resume");
        return;
    }
    /* mid-scan the running preset is only a candidate */
    if (g_running_preset >= 0 && !interrupted) {
        int p = g_running_preset;
        if (engine_start(p, g_dns)) announce(p, targets_score(NULL));
        else if (!engine_fatal()) { if (g_auto) auto_scan(); else manual_start(g_preset); }
        return;
    }
    /* nothing runs (stand-by, offline, error): the next start uses the new
     * setting; an interrupted scan must still finish (with the new setting) */
    if (interrupted) finish_interrupted_scan();
}

/* ---------- fast start on a known network ---------- */
/*
 * One probe round for the fast start: the targets and the control sites
 * together (no extra round), through the engine just started. Shows the
 * targets in the window like targets_score. Returns the targets that opened.
 */
static int fast_round(int *avg_ms, int *ctl_ok, int *ctl_n) {
    const wchar_t *hosts[PROBE_MAX_HOSTS];
    int ok[PROBE_MAX_HOSTS], ms[PROBE_MAX_HOSTS], n = 0, score = 0, sum = 0, cnt = 0;
    for (int i = 0; i < g_ntargets && n < PROBE_MAX_HOSTS; i++) hosts[n++] = g_targets[i];
    *ctl_ok = *ctl_n = 0;
    for (int i = 0; i < g_ncontrol && n < PROBE_MAX_HOSTS; i++) { hosts[n++] = g_control[i]; (*ctl_n)++; }
    probe_flush_dns_cache();
    probe_https_many(hosts, n, 5000, ok, ms);
    for (int i = 0; i < g_ntargets; i++) {
        score += ok[i] != 0;
        if (ok[i] && ms[i] > 0) { sum += ms[i]; cnt++; }
    }
    for (int i = 0; i < *ctl_n; i++) *ctl_ok += ok[g_ntargets + i] != 0;
    *avg_ms = cnt ? sum / cnt : -1;
    set_targets_ui(ok, ms);
    return score;
}

/*
 * Fast start (startup, internet back, resume, network change after a failed
 * check): on a network whose learning has settled, start the learned preset
 * with this network's DNS at once and verify it with ONE probe round. The
 * slow parts (DNS measurement, logon task migration) come afterwards
 * (deferred_run). Like the full scan, it first identifies the network and
 * checks the link (start_prelude): no internet -> offline wait, nothing
 * learned or recorded, and the block-page addresses are only re-learned on a
 * working link.
 * Learning: a verified fast start records one success with its latency, as
 * the start-up scan recorded its winner; a failed round is not recorded here
 * - the full scan it falls back to takes the round over as its first trial
 * and records it once; a round where the control sites failed too records
 * nothing (the scan checks the link again without the engine).
 * The caller has set the reason (trigger); a full scan keeps it.
 */
static wchar_t g_fast_net[40];          /* network id the fast start decided on */

static void fast_start(why_t trigger) {
    startplan_in_t in;
    startplan_t plan;
    int score, ms, cok, cn;
    DWORD t0 = GetTickCount();
    verify_t v;

    g_carry.valid = 0;
    InterlockedExchange(&g_scan_aborted, 0);
    set_state(ST_SCANNING, L"Bağlantı kontrol ediliyor…", L"");
    if (!start_prelude()) {
        start_mark("offline");
        return;
    }
    in.auto_mode = g_auto;
    in.selftest = g_selftest;
    in.best = smart_best();
    in.learned = smart_learned_count();
    in.preset_count = PRESET_COUNT;
    in.stored_dns = smart_get_dns(-1);
    in.dns_count = DNS_SERVER_COUNT;
    in.hybrid = g_dns_hybrid;
    in.block_stale = g_dns_hybrid ? block_ips_stale() : 0;
    in.network_change = trigger == WHY_NETWORK || trigger == WHY_WAKE;
    in.running_preset = g_running_preset;
    in.running_dns = g_dns;
    startplan_decide(&in, &plan);
    if (!plan.fast) {
        log_line("fast start: not used (%s), full scan", plan.why);
        start_mark("full scan");
        scan_begin();          /* the prelude above was the scan's own */
        scan_walk(0);
        return;
    }
    log_line("fast start: trigger=%s preset %d dns %d%s", WHY[trigger].code, plan.preset, plan.dns,
             plan.relearn ? ", block-page addresses due" : "");
    start_mark("fast path");
    g_dns = plan.dns;
    set_state(ST_SCANNING, L"Başlatılıyor…", PRESETS[plan.preset].name);
    if (plan.relearn) {
        /* needs the engine off: at a start it is off anyway, after a failed
         * check on a new network it protects nothing; the link works */
        learn_block_ips_if_stale();
        start_mark("block-page addresses learned");
    }
    if (g_quitting) return;
    if (!engine_start(plan.preset, g_dns)) {
        if (engine_fatal()) return;      /* driver error: no preset is tried or recorded */
        log_line("fast start: engine did not start, full scan");
        scan_begin();
        scan_walk(0);
        return;
    }
    start_mark("engine up");
    score = fast_round(&ms, &cok, &cn);
    v = startplan_verdict(score, g_ntargets, cok, cn);
    log_line("fast start: preset %d %d/%d avg %d ms, control %d/%d, %lu ms", plan.preset, score,
             g_ntargets, ms, cok, cn, GetTickCount() - t0);
    if (v == VERIFY_OK) {
        start_mark("verified");
        /* one success with its latency, as the start-up scan recorded its winner */
        smart_record(plan.preset, 1, ms);
        set_reason(WHY_KNOWN_NET);
        announce(plan.preset, score);
        g_fast_preset = plan.preset;
        wcsncpy(g_fast_net, smart_network_id(), 39);
        g_fast_net[39] = 0;
        if (g_dns_hybrid) g_deferred |= DEF_DNS;
        else log_line("fast start: DNS not re-measured (hybrid DNS off: needs the engine stopped)");
        return;
    }
    start_mark("not verified");
    if (v == VERIFY_LINK_SUSPECT) {
        /* the link worked a moment ago (prelude): either it just went down or
         * this engine broke every connection. The scan checks the link again
         * without the engine and decides; nothing recorded here. */
        log_line("fast start: control sites failed too, full scan checks the link");
        engine_stop();
        auto_scan();
        return;
    }
    g_carry.valid = 1;
    g_carry.preset = plan.preset;
    g_carry.score = score;
    g_carry.ms = ms;
    g_carry.pid = engine_pid();
    memcpy(g_carry.args, g_running_args, sizeof(g_carry.args));
    log_line("fast start: preset %d did not open every target, full scan", plan.preset);
    scan_begin();              /* the link was checked by the prelude just now */
    scan_walk(1);
}

/* Starts protection the automatic way: fast if possible, else the full scan.
 * The caller has set the reason. */
static void auto_start(why_t trigger) {
    fast_start(trigger);
}

/*
 * The work a start puts off until protection is on, one step at a time
 * between commands: a queued command or exit comes first (the step is done
 * on a later pass of the controller loop).
 */
/* ---------- logon task state, known early ---------- */
/* autostart_query (schtasks /Query) runs on its own short-lived thread from
 * the controller's start, so the settings page shows the real state at once
 * without delaying the engine. autostart.c writes only a single LONG
 * (InterlockedExchange) and g_ui.autostart under g_lock, never holding it
 * across the schtasks wait. Everything else that touches the task (a click,
 * the migration) first waits for that query: nothing acts on an unknown
 * state, and a stale query result can never overwrite a newer one. */
static HANDLE g_as_query;

static DWORD WINAPI autostart_query_thread(LPVOID unused) {
    (void)unused;
    autostart_query();
    return 0;
}

static void autostart_query_early(void) {
    g_as_query = CreateThread(NULL, 64 * 1024, autostart_query_thread, NULL,
                              STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!g_as_query) autostart_query();   /* no thread: ask here (as before) */
}

/* Controller thread: 1 once the early query has finished, 0 on exit. */
static int autostart_known(void) {
    if (g_as_query) {
        HANDLE w[2];
        DWORD r;
        w[0] = g_as_query;
        w[1] = g_quit_event;
        r = WaitForMultipleObjects(2, w, FALSE, INFINITE);
        if (r == WAIT_OBJECT_0 + 1) return 0;   /* exit / uninstall */
        if (r != WAIT_OBJECT_0) autostart_query();   /* wait failed: ask here */
        CloseHandle(g_as_query);
        g_as_query = NULL;
    }
    return !g_quitting;
}

/* A network change is waiting to be handled (events not consumed). */
static int network_change_pending(void) {
    if (WaitForSingleObject(g_net_event, 0) == WAIT_OBJECT_0) return 1;   /* manual-reset */
    if (WaitForSingleObject(g_resume_event, 0) == WAIT_OBJECT_0) {        /* auto-reset: give it back */
        SetEvent(g_resume_event);
        return 1;
    }
    return 0;
}

static void deferred_run(void) {
    if (g_deferred & DEF_AUTOSTART) {
        /* sys_install_copy + schtasks can take seconds: never started once
         * exit/uninstall is under way (g_quitting) or any command, update
         * included, is queued (cmd_pending covers both) */
        if (cmd_pending()) return;
        if (!autostart_known() || cmd_pending()) return;   /* the wait may have let one in */
        g_deferred &= ~DEF_AUTOSTART;
        autostart_migrate();
        start_mark("autostart checked");
    }
    if (g_deferred & DEF_DNS) {
        if (cmd_pending()) return;
        g_deferred &= ~DEF_DNS;
        /* only while the fast start's own choice runs on the network it was
         * chosen for (a scan, a manual start, a pause or a network change
         * since then cleared the step, stopped it or moved us elsewhere: the
         * measurement would go into the wrong network's section) */
        if (network_change_pending() || wcscmp(smart_network_id(), g_fast_net) != 0) {
            log_line("fast start: DNS not re-measured (network changed)");
        } else if (!g_paused && g_fast_preset >= 0 && g_running_preset == g_fast_preset) {
            int old = g_dns, p = g_running_preset, ms;
            pick_dns();   /* engine on: hybrid DNS lets the probes through; >20% rule inside */
            if (startplan_dns_restart(old, g_dns, g_running_preset, g_fast_preset) && !g_quitting) {
                log_line("fast start: DNS %d clearly faster than %d, restarting preset %d", g_dns, old, p);
                if (engine_start(p, g_dns) && targets_score(&ms) >= g_ntargets) {
                    set_reason(WHY_KNOWN_NET);
                    announce(p, g_ntargets);
                } else if (!engine_fatal() && !g_quitting) {
                    set_reason(WHY_DNS_SWITCH);
                    auto_scan();
                }
            }
        }
        start_mark("dns re-measured");
    }
    if (!g_deferred && g_start_timing) {
        start_mark("deferred work done");
        g_start_timing = 0;
    }
}

/* The first start of the process (reason "startup"). */
static void startup_start(void) {
    set_reason(WHY_STARTUP);
    if (g_selftest) auto_scan();           /* the self-test keeps testing the full scan */
    else if (g_auto) auto_start(WHY_STARTUP);
    else manual_start(g_preset);
    start_mark("decided");
}

/* ---------- quiet start with a conflicting service ---------- */
/* Set by app_main before the controller starts, cleared by the controller
 * on CMD_CONFLICT_DONE (posted by the question's thread, whatever the
 * answer). While set, nothing is started and nothing is recorded. */
static volatile LONG g_conflict_wait = 0;
#define CONFLICT_STATUS L"Çakışan hizmet bulundu"
#define CONFLICT_DETAIL L"Açılan soruyu yanıtlayın; koruma ondan sonra başlar"

/*
 * Commands while the question is open: settings are taken (and saved) but
 * nothing that would start the engine next to the other tool runs; the
 * start after the answer uses them. Pause, payment, autostart and update
 * go through normally (none of them starts the engine here: nothing runs).
 * Returns 1 when the command was handled here.
 */
static int held_while_conflict(LONG cmd, LONG arg) {
    switch (cmd) {
    case CMD_RESCAN:
        log_line("start held (conflicting service): rescan ignored, the start follows the answer");
        return 1;
    case CMD_AUTO:
        g_auto = 1;
        config_save();
        log_line("start held (conflicting service): automatic mode saved");
        return 1;
    case CMD_SELECT:
        if (arg >= 0 && arg < PRESET_COUNT) {
            g_auto = 0;
            g_preset = (int)arg;
            config_save();
            log_line("start held (conflicting service): preset %ld saved", arg);
        }
        return 1;
    case CMD_RESUME:
        if (g_paused) {
            g_paused = 0;
            log_line("resumed (start still held: conflicting service)");
            set_state(ST_STARTING, CONFLICT_STATUS, CONFLICT_DETAIL);
        }
        return 1;
    case CMD_TESTSITE: {
        wchar_t raw[256], host[128];
        EnterCriticalSection(&g_lock);
        wcscpy(raw, g_site_req);
        LeaveCriticalSection(&g_lock);
        normalize_host(raw, host, 128);
        site_result(L"%ls test edilmedi: önce çakışan hizmet sorusunu yanıtlayın", host[0] ? host : L"Site");
        return 1;
    }
    default:
        return 0;
    }
}

/* ---------- controller thread ---------- */
static DWORD WINAPI controller(LPVOID unused) {
    OVERLAPPED ov;
    HANDLE notify_h = NULL;
    int fails = 0;
    DWORD last_crash = 0;
    (void)unused;

    ZeroMemory(&ov, sizeof(ov));
    ov.hEvent = g_net_event;
    NotifyAddrChange(&notify_h, &ov);

    smart_network_changed();
    start_mark("controller up");
    /* The logon task: its state is asked at once on a side thread (the
     * settings page), the migration (Program Files copy, schtasks) runs once
     * protection is on (deferred_run). */
    if (!g_selftest) {
        autostart_query_early();
        g_deferred |= DEF_AUTOSTART;
    }
    if (g_conflict_wait) {
        /* quiet start, conflicting service: nothing starts (and nothing is
         * recorded) next to it until the question is answered */
        log_line("start: held until the conflicting-service question is answered");
        set_state(ST_STARTING, CONFLICT_STATUS, CONFLICT_DETAIL);
    } else {
        startup_start();
    }
    if (g_selftest) selftest_finish();

    for (;;) {
        HANDLE w[4], eng;
        DWORD nw = 0, r, timeout;
        LONG cmd, arg = 0;
        int netchg = 0;

        if (g_quitting) return 0;
        if (g_deferred && !g_conflict_wait && !cmd_pending()) {
            deferred_run();
            if (g_quitting) return 0;
        }
        w[nw++] = g_cmd_event;
        w[nw++] = g_net_event;
        w[nw++] = g_resume_event;
        EnterCriticalSection(&g_lock);
        eng = g_engine.hProcess;
        LeaveCriticalSection(&g_lock);
        if (eng) w[nw++] = eng;
        timeout = g_paused || g_conflict_wait ? INFINITE : (DWORD)g_watchdog_min * 60000u;
        if (!g_paused && !g_conflict_wait && g_ui.kind == ST_OFFLINE) timeout = 30000;

        r = WaitForMultipleObjects(nw, w, FALSE, timeout);
        if (g_quitting) return 0;

        /* The address-change notification is consumed and re-armed exactly
         * once per completion, also while paused (it would spin otherwise). */
        if (r == WAIT_OBJECT_0 + 1) {
            ResetEvent(g_net_event);
            NotifyAddrChange(&notify_h, &ov);
            netchg = 1;
        }
        if (r == WAIT_OBJECT_0 + 2) netchg = 1;   /* resumed from sleep */

        if ((cmd = cmd_pop(&arg)) != CMD_NONE) {
            /* auto_scan gives way to any queued command; a command that does
             * not replace the scan must finish it afterwards
             * (finish_interrupted_scan), otherwise the engine stays on
             * whatever preset was being tried. CMD_TESTSITE keeps the flag:
             * site_test finishes the scan itself. */
            int interrupted = g_scan_aborted != 0;
            if (cmd != CMD_TESTSITE) InterlockedExchange(&g_scan_aborted, 0);
            if (g_conflict_wait && held_while_conflict(cmd, arg)) {
                if (cmd_pending()) SetEvent(g_cmd_event);
                continue;
            }
            switch (cmd) {
            case CMD_CONFLICT_DONE:
                              /* the user answered the question (either way) */
                              log_line("conflicting-service question answered");
                              if (!g_conflict_wait) break;
                              InterlockedExchange(&g_conflict_wait, 0);
                              if (g_paused) log_line("paused meanwhile: protection starts on resume");
                              else startup_start();
                              break;
            case CMD_RESCAN:  g_paused = 0; set_reason(WHY_USER_RESCAN); auto_scan(); break;
            case CMD_AUTO:    g_auto = 1; g_paused = 0; config_save();
                              set_reason(WHY_USER_AUTO); auto_scan(); break;
            case CMD_SELECT:  if (arg >= 0 && arg < PRESET_COUNT) {
                                  g_auto = 0; g_paused = 0; g_preset = (int)arg;
                                  set_reason(WHY_USER_PROFILE);
                                  config_save(); manual_start((int)arg);
                              }
                              break;
            case CMD_PAUSE:   if (g_paused) { log_line("pause: already paused, ignored"); break; }
                              g_paused = 1; engine_stop(); probe_flush_dns_cache();
                              log_line("paused");
                              set_state(ST_PAUSED, L"Duraklatıldı", L"Açmak için düğmeye basın"); break;
            case CMD_PAYMENT: /* the UI's toggle: the flag, the ini and the engine change here */
                              if ((arg != 0) != (g_payment_protect != 0)) {
                                  g_payment_protect = arg != 0;
                                  config_save();
                                  log_line("payment protection %s", g_payment_protect ? "on" : "off");
                                  restart_running(interrupted);
                              } else if (interrupted) {
                                  /* no change (e.g. off and on again): only finish the scan */
                                  finish_interrupted_scan();
                              }
                              break;
            case CMD_RESUME:  if (!g_paused) {
                                  log_line("resume: not paused, ignored");
                                  if (interrupted) finish_interrupted_scan();
                                  break;
                              }
                              g_paused = 0;
                              log_line("resumed");
                              set_reason(WHY_RESUME_PAUSE);
                              if (g_auto) auto_start(WHY_RESUME_PAUSE); else manual_start(g_preset);
                              break;
            /* commands that do not replace a scan finish it (see
             * finish_interrupted_scan for the rule, also in manual mode) */
            case CMD_AUTOSTART: /* never act on an unknown state: the early query first */
                              if (!autostart_known()) return 0;
                              log_line("autostart: %s requested (task %s)", arg ? "on" : "off",
                                       autostart_enabled() ? "present" : "absent");
                              autostart_set((int)arg);
                              if (interrupted) finish_interrupted_scan();
                              break;
            case CMD_UPDATE:  update_install();
                              if (g_quitting) return 0;
                              if (interrupted) finish_interrupted_scan();
                              break;
            case CMD_TESTSITE: {
                wchar_t h[256];
                EnterCriticalSection(&g_lock);
                wcscpy(h, g_site_req);
                LeaveCriticalSection(&g_lock);
                if (g_paused) {
                    site_test_paused(h);   /* nothing is started while paused */
                } else {
                    set_reason(WHY_SITE_TEST);
                    site_test(h);
                }
                break;
            }
            default: break;
            }
            if (cmd_pending()) SetEvent(g_cmd_event);   /* more queued: come back at once */
            continue;
        }
        /* paused, or waiting for the conflict answer: no network, crash or
         * watchdog handling (nothing runs) */
        if (g_paused || g_conflict_wait || r == WAIT_OBJECT_0) continue;

        if (netchg) {
            /* Let DHCP/DNS settle, and fold a burst of address changes (VPN,
             * Hyper-V/WSL/Docker adapters, IPv4 + IPv6 arriving one by one)
             * into one check: wait until 4 s pass without another change,
             * 20 s at most. Commands queued meanwhile run right after. */
            DWORD settle_start = GetTickCount();
            int changes = 1, wake = r == WAIT_OBJECT_0 + 2;
            for (;;) {
                HANDLE sw[2] = { g_quit_event, g_net_event };
                DWORD left = 20000 - (GetTickCount() - settle_start), sr;
                if ((int)left <= 0) break;
                sr = WaitForMultipleObjects(2, sw, FALSE, left < 4000 ? left : 4000);
                if (sr == WAIT_OBJECT_0 || g_quitting) return 0;
                if (sr != WAIT_OBJECT_0 + 1) break;
                ResetEvent(g_net_event);
                NotifyAddrChange(&notify_h, &ov);
                changes++;
            }
            log_line("network change detected (%d event(s))%s", changes, wake ? ", after sleep" : "");
            set_reason(wake ? WHY_WAKE : WHY_NETWORK);
            smart_network_changed();
            if (g_dns_hybrid) load_block_ips();   /* this network's, not the last one's */
            if (!control_ok()) {
                engine_stop();
                set_state(ST_OFFLINE, L"İnternet bağlantısı yok", L"Bağlantı gelince otomatik başlayacak");
                continue;
            }
            /* still fine: stay quiet (no balloon for every address change);
             * a known network gets its learned preset before a full scan */
            if (!health_ok(1)) { if (g_auto) auto_start(wake ? WHY_WAKE : WHY_NETWORK); else manual_start(g_preset); }
            continue;
        }
        if (eng && r == WAIT_OBJECT_0 + 3) {
            /* manual mode: always the user's preset (the crashed one may have
             * been a candidate of a scan or site test) */
            int p = g_auto && g_running_preset >= 0 ? g_running_preset : g_preset;
            DWORD now = GetTickCount();
            log_line("engine exited unexpectedly");
            set_reason(WHY_CRASH);
            engine_stop();
            /* crashes count only when they come close together */
            fails = (last_crash && now - last_crash < 10u * 60000u) ? fails + 1 : 1;
            last_crash = now;
            if (fails <= 3) manual_start(p);
            else if (g_auto) { fails = 0; auto_scan(); }
            else set_state(ST_ERROR, L"Motor sürekli kapanıyor",
                           L"Günlüğe bakın veya Otomatik moda geçin");
            continue;
        }
        /* watchdog */
        system_checks();
        if (g_ui.kind == ST_OFFLINE) {
            /* offline: only the cheap control check every 30 s */
            if (control_ok()) {
                set_reason(WHY_ONLINE);
                if (g_auto) auto_start(WHY_ONLINE); else manual_start(g_preset);
            }
            continue;
        }
        {
            int h = watchdog_check();
            if (h < 0) continue;              /* a command or exit came first */
            if (!h) {
                log_line("watchdog: health check failed twice");
                set_reason(WHY_WATCHDOG);
                if (control_ok()) { if (g_auto) auto_scan(); else manual_start(g_preset); }
                else { engine_stop(); set_state(ST_OFFLINE, L"İnternet bağlantısı yok", L""); }
            }
            continue;
        }
    }
    return 0;
}

int post_cmd(LONG cmd, LONG arg) {
    int queued = 1, merged = 0;
    EnterCriticalSection(&g_lock);
    if (cmd == CMD_RESCAN && g_cmdq_count &&
        g_cmdq[(g_cmdq_head + g_cmdq_count - 1) % CMD_QUEUE].cmd == CMD_RESCAN) {
        merged = 1;   /* back-to-back rescans are one rescan */
    } else if (g_cmdq_count < CMD_QUEUE) {
        int tail = (g_cmdq_head + g_cmdq_count) % CMD_QUEUE;
        g_cmdq[tail].cmd = cmd;
        g_cmdq[tail].arg = arg;
        g_cmdq_count++;
    } else {
        queued = 0;
    }
    LeaveCriticalSection(&g_lock);
    /* logged outside g_lock (file I/O) */
    if (merged) log_line("command %ld merged with the queued one", cmd);
    if (!queued) log_line("command %ld dropped: queue full (%d)", cmd, CMD_QUEUE);
    SetEvent(g_cmd_event);
    return queued;
}

void post_site_test(const wchar_t *host) {
    EnterCriticalSection(&g_lock);
    wcsncpy(g_site_req, host, 255);
    g_site_req[255] = 0;
    LeaveCriticalSection(&g_lock);
    post_cmd(CMD_TESTSITE, 0);
}

/* UI thread: shown at once, applied by the controller (CMD_PAYMENT saves
 * the ini and restarts what runs; a paused app stays paused). */
void set_payment_protect(int on) {
    if (post_cmd(CMD_PAYMENT, on != 0)) g_payment_shown = on != 0;   /* dropped: unchanged */
    ui_refresh();
}

/* ---------- conflicting tools ---------- */
static const wchar_t *CONFLICT_SERVICES[] = { L"GoodbyeDPI", L"zapret", L"winws1", L"winws2" };
#define CONFLICT_COUNT (sizeof(CONFLICT_SERVICES) / sizeof(CONFLICT_SERVICES[0]))

/* 1 if one of the conflicting services is running (no questions asked). */
static int conflict_running(void) {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    int found = 0;
    if (!scm) return 0;
    for (size_t i = 0; i < CONFLICT_COUNT && !found; i++) {
        SC_HANDLE s = OpenServiceW(scm, CONFLICT_SERVICES[i], SERVICE_QUERY_STATUS);
        SERVICE_STATUS st;
        if (!s) continue;
        found = QueryServiceStatus(s, &st) && st.dwCurrentState != SERVICE_STOPPED;
        CloseServiceHandle(s);
    }
    CloseServiceHandle(scm);
    return found;
}

/* Asks about every running conflicting service; returns how many were removed. */
static int check_conflicts(void) {
    const wchar_t **names = CONFLICT_SERVICES;
    int removed = 0;
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return 0;
    for (size_t i = 0; i < CONFLICT_COUNT; i++) {
        SC_HANDLE s = OpenServiceW(scm, names[i], SERVICE_QUERY_STATUS | SERVICE_STOP | DELETE);
        SERVICE_STATUS st;
        wchar_t msg[512];
        if (!s) continue;
        if (QueryServiceStatus(s, &st) && st.dwCurrentState != SERVICE_STOPPED) {
            swprintf(msg, 512,
                     L"Bilgisayarınızda \"%ls\" hizmeti çalışıyor. TurkishDPI ile aynı anda çalışırsa "
                     L"bağlantı sorunlarına yol açar.\n\nBu hizmet durdurulup kaldırılsın mı?",
                     names[i]);
            if (MessageBoxW(NULL, msg, L"TurkishDPI – çakışma", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                ControlService(s, SERVICE_CONTROL_STOP, &st);
                for (int t = 0; t < 30 && QueryServiceStatus(s, &st) &&
                                st.dwCurrentState != SERVICE_STOPPED; t++)
                    Sleep(200);
                DeleteService(s);
                log_line("removed conflicting service #%d", (int)i);
                removed++;
            }
        }
        CloseServiceHandle(s);
    }
    CloseServiceHandle(scm);
    return removed;
}

/*
 * Quiet start (--tray, at logon): the question must not hold up the tray
 * icon and the window, so it is asked from its own thread; the controller
 * starts nothing until it is answered (g_conflict_wait, CMD_CONFLICT_DONE).
 * The thread reads no controller state: it only posts the answer.
 */
static DWORD WINAPI conflict_thread(LPVOID unused) {
    (void)unused;
    check_conflicts();                   /* "Yes": stopped and removed before we return */
    while (!post_cmd(CMD_CONFLICT_DONE, 0) && !g_quitting)
        Sleep(500);                      /* queue full (16 clicks): never lose the answer */
    return 0;
}

/* Before the controller thread exists (it reads g_conflict_wait at start). */
static void check_conflicts_at_start(int quiet) {
    HANDLE t;
    if (!quiet) { check_conflicts(); return; }   /* the user is there: ask first, as before */
    if (!conflict_running()) return;
    log_line("conflicting service running: asking without holding up the quiet start");
    InterlockedExchange(&g_conflict_wait, 1);
    t = CreateThread(NULL, 64 * 1024, conflict_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (t) {
        CloseHandle(t);
    } else {
        InterlockedExchange(&g_conflict_wait, 0);
        check_conflicts();                       /* no thread: ask here, as before */
    }
}

void app_exit(void) {
    ui_hide_for_exit();
    log_line("exit: window hidden, stopping");
    apply_pending_payment(stop_controller(5000));
    engine_stop();
    probe_flush_dns_cache();
    log_line("exit");
    ExitProcess(0);
}

/*
 * The single-instance mutex lives in a private namespace whose boundary is
 * the Administrators group: only an elevated process can create or open it,
 * so an ordinary program cannot squat the name to keep TurkishDPI from
 * starting (a plain "Global\\..." name can be created by anyone first).
 */
static HANDLE instance_mutex(void) {
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID admins = NULL;
    HANDLE boundary, ns = NULL, m = NULL;
    SECURITY_ATTRIBUTES sa;
    PSECURITY_DESCRIPTOR sd = NULL;
    boundary = CreateBoundaryDescriptorW(L"TurkishDPI", 0);
    if (!boundary) return NULL;
    if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, &admins) ||
        !AddSIDToBoundaryDescriptor(&boundary, admins)) {
        if (admins) FreeSid(admins);
        DeleteBoundaryDescriptor(boundary);
        return NULL;
    }
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = FALSE;
    sa.lpSecurityDescriptor = NULL;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;BA)(A;;GA;;;SY)",
                                                             SDDL_REVISION_1, &sd, NULL))
        sa.lpSecurityDescriptor = sd;
    ns = CreatePrivateNamespaceW(&sa, boundary, L"TurkishDPI");
    if (!ns && GetLastError() == ERROR_ALREADY_EXISTS)
        ns = OpenPrivateNamespaceW(boundary, L"TurkishDPI");
    if (ns) m = CreateMutexW(&sa, TRUE, L"TurkishDPI\\app");
    /* the namespace stays open for the process lifetime (it holds the name) */
    if (sd) LocalFree(sd);
    FreeSid(admins);
    DeleteBoundaryDescriptor(boundary);
    return m;
}

/* The running exe, opened without delete sharing (it cannot be renamed away
 * and replaced while we run). Refused when the path was truncated or the
 * opened file is not the image this process runs from. */
static int lock_self_exe(void) {
    typedef DWORD (WINAPI *mapped_fn)(HANDLE, LPVOID, LPWSTR, DWORD);
    wchar_t mapped[MAX_PATH * 2], opened[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(NULL, g_exe, MAX_PATH);
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    mapped_fn gm = k32 ? (mapped_fn)(void *)GetProcAddress(k32, "K32GetMappedFileNameW") : NULL;
    if (n == 0 || n >= MAX_PATH) return 0;
    g_self_exe = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (g_self_exe == INVALID_HANDLE_VALUE) return 0;
    /* same file? compare the NT device paths of the mapped image and the handle */
    if (gm && gm(GetCurrentProcess(), (LPVOID)GetModuleHandleW(NULL), mapped, MAX_PATH * 2) &&
        GetFinalPathNameByHandleW(g_self_exe, opened, MAX_PATH * 2, VOLUME_NAME_NT) &&
        _wcsicmp(mapped, opened) != 0)
        return 0;
    return 1;
}

/* 1 if the process is elevated (its token says so); 0 if not or unknown. */
static int process_elevated(DWORD pid) {
    HANDLE p, tok = NULL;
    TOKEN_ELEVATION el;
    DWORD len = 0;
    int r = 0;
    p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return 0;
    if (OpenProcessToken(p, TOKEN_QUERY, &tok)) {
        if (GetTokenInformation(tok, TokenElevation, &el, sizeof(el), &len) && el.TokenIsElevated)
            r = 1;
        CloseHandle(tok);
    }
    CloseHandle(p);
    return r;
}

/*
 * The running instance's main window. Any program of the same user can
 * register a window class with our name, so only a window whose process is
 * elevated is accepted (the real instance always is: requireAdministrator).
 * Image paths are not compared: the Program Files copy and a downloaded
 * copy are different files.
 */
static HWND find_running_window(DWORD *pid_out) {
    HWND w = NULL;
    while ((w = FindWindowExW(NULL, w, L"TurkishDPI_main", NULL)) != NULL) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid && pid != GetCurrentProcessId() && process_elevated(pid)) {
            *pid_out = pid;
            return w;
        }
    }
    return NULL;
}

static int app_main(int quiet) {
    HANDLE mtx, t;
    MSG m;
    WSADATA wsa;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jl;
    wchar_t *pd = NULL;

    mtx = g_mutex = instance_mutex();
    if (!mtx) {
        if (!quiet)
            MessageBoxW(NULL, L"TurkishDPI başlatılamadı: tek örnek kilidi oluşturulamadı.",
                        L"TurkishDPI", MB_ICONERROR);
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        /* Bring the running instance's window to front. Not through WM_TRAY:
         * that one is open to every program (UIPI allow-list) and therefore
         * only acted on when the pointer is on our tray icon. */
        UINT show = RegisterWindowMessageW(TURKISHDPI_SHOW_MSG);
        DWORD pid = 0;
        HWND w;
        if (g_selftest) return 3;   /* another instance is running: cannot self-test */
        if (quiet || !show) return 0;
        w = find_running_window(&pid);
        if (w) {
            /* We were just started by the user, so we may take the
             * foreground; hand that right to the running instance, or its
             * SetForegroundWindow only flashes the taskbar button. */
            AllowSetForegroundWindow(pid);
            PostMessageW(w, show, 0, 0);
        }
        return 0;
    }

    InitializeCriticalSection(&g_lock);
    InitializeCriticalSection(&g_log_lock);
    WSAStartup(MAKEWORD(2, 2), &wsa);
    /* The engine is started from this path again and again: if the file
     * cannot be locked, another program could swap it for its own exe. */
    if (!lock_self_exe()) {
        if (!quiet)
            MessageBoxW(NULL, L"TurkishDPI.exe dosyası kilitlenemedi (başka bir program kullanıyor olabilir). "
                              L"Güvenlik nedeniyle başlatılmadı.", L"TurkishDPI", MB_ICONERROR);
        return 1;
    }
    /* everything we create below is owned by Administrators */
    sys_set_default_owner();

    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_ProgramData, 0, NULL, &pd))) {
        swprintf(g_dir, MAX_PATH, L"%ls\\TurkishDPI", pd);
        CoTaskMemFree(pd);
    } else {
        wcscpy(g_dir, L"C:\\ProgramData\\TurkishDPI");
    }
    /* Admin-only folder: we run elevated, so a folder ordinary programs can
     * write to would let them plant links or files we act on. It also holds
     * network history, so other users cannot read it either. */
    if (!sys_secure_dir(g_dir, 0)) {
        MessageBoxW(NULL, L"Veri klasörü güvenli hale getirilemedi:\n%ProgramData%\\TurkishDPI\n\n"
                          L"Klasör bir bağlantı (junction) olabilir veya başka bir kullanıcıya ait olabilir. "
                          L"Klasörü silip TurkishDPI'ı yeniden başlatın.", L"TurkishDPI", MB_ICONERROR);
        return 1;
    }
    swprintf(g_ini, MAX_PATH, L"%ls\\TurkishDPI.ini", g_dir);
    swprintf(g_log, MAX_PATH, L"%ls\\TurkishDPI.log", g_dir);
    log_rotate();
    log_line("TurkishDPI " TURKISHDPI_VERSION_A " starting");

    g_ui.kind = ST_STARTING;
    g_ui.preset = -1;
    wcscpy(g_ui.status, L"Başlatılıyor…");
    config_load();
    config_save();
    g_quiet_start = quiet;

    g_job = CreateJobObjectW(NULL, NULL);
    ZeroMemory(&jl, sizeof(jl));
    jl.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &jl, sizeof(jl));

    g_cmd_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_net_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_resume_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_quit_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_engine_active = CreateEventW(NULL, TRUE, FALSE, NULL);

    if (!g_selftest) check_conflicts_at_start(quiet);
    if (!ui_init(GetModuleHandleW(NULL))) return 1;
    if (!quiet) ui_show();

    g_controller = CreateThread(NULL, 256 * 1024, controller, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION,
                                &g_controller_id);
    if (!g_selftest) {   /* clean-up after an update, then the update check */
        t = CreateThread(NULL, 64 * 1024, update_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (t) CloseHandle(t);
    }

    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(ui_hwnd(), &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    app_exit();
    return 0;
}

/*
 * Starts exe (absolute path) with one quoted argument via CreateProcessW.
 * Never ShellExecute from this elevated process: the shell resolves file
 * types through the user's own HKCU\\Software\\Classes, which ordinary
 * programs can rewrite (the classic UAC-bypass channel).
 */
static void launch(const wchar_t *exe, const wchar_t *arg) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t cmd[MAX_PATH * 3];
    if (wcschr(arg, L'"')) return;   /* constant URLs and our own paths only */
    if (_snwprintf(cmd, MAX_PATH * 3 - 1, L"\"%ls\" \"%ls\"", exe, arg) < 0) return;
    cmd[MAX_PATH * 3 - 1] = 0;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

void app_open_url(const wchar_t *url) {
    /* explorer.exe hands the URL to the already running, non-elevated shell,
     * so the browser does not start with administrator rights */
    wchar_t ex[MAX_PATH];
    UINT n = GetWindowsDirectoryW(ex, MAX_PATH);
    if (n == 0 || n + 14 >= MAX_PATH) return;
    wcscat(ex, L"\\explorer.exe");
    launch(ex, url);
}

void app_open_file(const wchar_t *path) {
    wchar_t np[MAX_PATH];
    UINT n = GetSystemDirectoryW(np, MAX_PATH);
    if (n == 0 || n + 14 >= MAX_PATH) return;
    wcscat(np, L"\\notepad.exe");
    launch(np, path);
}

/* Fires network re-check from the UI thread (sleep resume). */
void app_network_event(void) {
    /* separate event: never touch the pending NotifyAddrChange request */
    SetEvent(g_resume_event);
}

/* ---------- entry ---------- */
static void attach_console_if_any(void) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((out == NULL || out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
    setvbuf(stdout, NULL, _IONBF, 0);
}

int main(int argc, char *argv[]) {
    start_clock_init();   /* "start: ... t=" lines measure from here (cheap) */
    /* First of all: System32-only DLL search for this elevated process, and
     * WinHTTP / IP Helper loaded from there (see sysdll.h). */
    if (!sysdll_init()) {
        MessageBoxW(NULL, L"Windows sistem kitaplıkları (winhttp.dll, iphlpapi.dll) yüklenemedi.",
                    L"TurkishDPI", MB_ICONERROR);
        return 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "--engine")) {
        engine_report_stats = 1;   /* "STATS" lines are for the app only */
        attach_console_if_any();
        argv[1] = argv[0];
        return engine_main(argc - 1, argv + 1);
    }
    if (argc >= 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h") || !strcmp(argv[1], "/?"))) {
        MessageBoxW(NULL,
            L"TurkishDPI " TURKISHDPI_VERSION_W L"\n\n"
            L"TurkishDPI.exe                 Uygulama (otomatik mod)\n"
            L"TurkishDPI.exe --tray          Sessiz başlat (Windows açılışında)\n"
            L"TurkishDPI.exe --engine [ARG]  Yalnızca motoru çalıştır (--engine --help)\n\n"
            L"Ayarlar: %ProgramData%\\TurkishDPI\\TurkishDPI.ini",
            L"TurkishDPI", MB_ICONINFORMATION);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "--ui-preview"))
        return ui_preview_main(argc, argv);   /* UI only: no data folder, engine or network */
    if (argc >= 2 && !strcmp(argv[1], "--selftest")) {
        g_selftest = 1;
        return app_main(1);
    }
    return app_main(argc >= 2 && !strcmp(argv[1], "--tray"));
}
