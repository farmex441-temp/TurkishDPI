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
#include "ctlrules.h"
#include "smart.h"
#include "handover.h"
#include "updplan.h"
#include "learn.h"
#include "netgate.h"
#include "evline.h"
#include "report.h"
#include "m1.h"
#include "reach.h"

/* network ids (learn.h) are copied into these without being cut */
_Static_assert(CTL_NET_LEN >= LEARN_ID_CAP, "ctl_watch_t.net must hold a network id");
_Static_assert(NETGATE_NET_LEN >= LEARN_ID_CAP, "netgate_t.net must hold a network id");
/* a row of g_ui.target holds any watched host whole (site removal names a
 * site by its row) */
_Static_assert(UI_HOST_CAP == CTL_HOST_CAP, "g_ui.target rows must hold a whole list entry");
_Static_assert(HANDOVER_PAUSE_MAX_MIN == CTL_PAUSE_MAX_MINUTES, "--start-paused-for takes any timed pause");
_Static_assert(STARTPLAN_PAUSE_MAX_MIN == HANDOVER_PAUSE_MAX_MIN, "startplan_args accepts what handover_parse reads");
/* reach.h tracks every built-in target and stores whole list names */
_Static_assert(REACH_MAX == PROBE_MAX_HOSTS, "one reach_t per watched row");
_Static_assert(REACH_HOST_CAP == CTL_HOST_CAP, "a built-in target's name fits a reach entry");

/* ---------- shared state ---------- */
CRITICAL_SECTION g_lock;
ui_state_t g_ui;
int g_auto = 1, g_preset = 0, g_paused = 0, g_payment_protect = 1;
int g_payment_shown = 1;
volatile int g_auto_update = 1;
/* Started by an update (handover.h): the ready event to set once the
 * controller runs (NULL: none). */
static HANDLE g_ready_event;
static handover_args_t g_hargs;
wchar_t g_log[MAX_PATH], g_ini[MAX_PATH];

wchar_t g_dir[MAX_PATH], g_exe[MAX_PATH];
/* The running exe's file, opened at start without delete sharing: it cannot
 * be renamed and swapped for another file while we run, and it is what gets
 * copied into Program Files for the logon task (sys_install_copy). */
HANDLE g_self_exe = INVALID_HANDLE_VALUE;
HANDLE g_mutex;                /* single-instance mutex (owned by the UI thread) */
HANDLE g_job, g_cmd_event, g_net_event, g_resume_event, g_quit_event;
/* 3.1.0 A4: set by app_attention (the window was shown; auto-reset), last in
 * the controller loop's wait list; never closed (lives as long as the app) */
static HANDLE g_attn_event;
/* when it was last set (GetTickCount64; written by the UI thread, read by
 * the controller, both atomic): a show older than the last probe round is
 * a leftover (ctl_attention STALE) */
static volatile LONGLONG g_attn_show;
/* Small command queue: clicks are never lost or merged (UI -> controller),
 * except back-to-back rescans. Each entry carries the ticket post_cmd
 * returned for it (see app.h, cmd_done), when it was posted and what the
 * controller was doing then (for the "served after" log line). */
#define CMD_QUEUE 16
static struct {
    LONG cmd, arg;
    unsigned ticket;
    DWORD posted;                 /* GetTickCount() at post_cmd          */
    const char *activity;         /* g_activity at post_cmd (NULL: idle) */
} g_cmdq[CMD_QUEUE];
static int g_cmdq_head, g_cmdq_count;
static unsigned g_next_ticket = 1;    /* under g_lock */
/* What the controller is doing (constant text, NULL while it waits for
 * work); under g_lock. Every command posted during an activity cancels the
 * probes of that activity (probe_cancel), which then gives way. */
static const char *g_activity;
volatile LONG g_quitting = 0;  /* uninstall/exit in progress: start nothing */
/* An interrupted start that a later command finishes (finish_interrupted_scan):
 * 0 none, SCAN_ABORT_FULL a scan (or a manual start), SCAN_ABORT_FAST a fast
 * start before it fell back to the scan (finished as a fast start again). */
#define SCAN_ABORT_FULL    STARTPLAN_ABORT_FULL
#define SCAN_ABORT_FAST    STARTPLAN_ABORT_FAST
#define SCAN_ABORT_RESTART STARTPLAN_ABORT_RESTART   /* the restart of one decided preset */
static volatile LONG g_scan_aborted = 0;
static int g_abort_why;               /* why_t trigger of an interrupted fast start */
static int g_abort_preset = -1;       /* preset of an interrupted restart (SCAN_ABORT_RESTART) */
/* Kind of the start the command being handled interrupted (g_scan_aborted is
 * cleared when the command is popped; finish_interrupted_scan needs it). */
static LONG g_abort_kind_saved;
static int g_last_score = -1;         /* score that put us in ST_PARTIAL */
/* The watchdog's state between checks (ctl_watch_step): partial mode's
 * streak of checks not better than g_last_score and its rescans for
 * staleness that ended partial again, the grace after a recovery and the
 * hold after a quiet re-entry. Its partial/last_score fields are filled
 * from g_ui.kind / g_last_score before each step. g_partial_since: when
 * partial mode was entered (or last rescanned). */
static ctl_watch_t g_watch;
static int g_partial_rescan_pending;   /* the scan running now is such a rescan */
static ULONGLONG g_partial_since;
/* The preset whose confirmed watchdog failure was just recorded (-1 none):
 * the rescan / manual start that follows does not record its failed trial
 * of that preset a second time (ctl_trial_record). */
static int g_wd_failed = -1;
static long g_last_fatal = 0;         /* last driver error that was announced */
static wchar_t g_site_req[256];
/* post_site_remove's requests (3.0.0): one slot per queued CMD_SITE_REMOVE
 * (its arg), so two quick removals never overwrite each other; under g_lock. */
static wchar_t g_rm_req[CMD_QUEUE][256];
static int g_rm_used[CMD_QUEUE];
/* The timed pause (CMD_PAUSE_FOR, ctlrules.h): controller thread only.
 * g_pause_timed mirrors "paused with a timer" for app_controller_idle on
 * other threads (an automatic update waits until the pause has ended, so a
 * restarted app does not stay paused without its timer). */
static ctl_pause_t g_pause;
static volatile LONG g_pause_timed;

/* A resume ends the timer at once (the loop's next pass would too; this
 * also drops the other threads' mirror before the start runs). */
static void pause_forget(void) {
    g_pause.timed = 0;
    g_pause.deadline = 0;
    InterlockedExchange(&g_pause_timed, 0);
}
int g_dns = 0, g_running_preset = -1, g_quiet_start = 0;
int g_watchdog_min = 10;
int g_dns_hybrid = 1;          /* DnsHybrid in the ini */
/* block-page answers learned on a network: read only through block_ips_get
 * (app_int.h), which reloads them when the network changed */
static char g_block_ips[8][16];
static int g_n_block_ips = 0;
static wchar_t g_block_ips_net[LEARN_ID_CAP];   /* the network id they belong to ("" = none loaded) */
static int g_block_ips_known;                   /* that network's learning has run (ini "bt") */
static wchar_t g_rival_notified[48];

/*
 * The watchdog's state is cleared (ctl_watch_reset): grace, hold, grace
 * score, streak - and rescans, unless the scan now running is a stale
 * partial rescan (its count is partial mode's back-off, partial_entered).
 * Called by scan_begin, manual_start and set_state for every state without
 * a decision in force (standby, error, offline, paused, starting); the
 * controller thread only.
 */
static void watch_reset(void) {
    int rescans = g_watch.rescans;
    ctl_watch_reset(&g_watch);
    if (g_partial_rescan_pending) g_watch.rescans = rescans;
}

/* ---------- state updates (worker thread -> UI) ---------- */
/* The note of the offline state (captive portal, wrong clock) shown with the
 * next set_state(ST_OFFLINE, ...); controller thread. */
static int g_offline_note = NOTE_NONE;

/* 3.0.0 home: the codes the NEXT set_state publishes with its state
 * (set_state_x; controller thread). A plain set_state publishes the
 * defaults: a busy state is a check (PH_CHECK), an error is retried. */
enum { SF_NO_METHOD = 1, SF_CONFLICT = 2, SF_NO_RETRY = 4 };
static int g_next_phase, g_next_flags;
/* 3.1.0 A4, the standby back-off (ctl_standby_backoff; controller thread):
 * g_sb_backoff - the next standby rounds use the full WatchdogMinutes;
 * g_sb_rescan  - the scan running now is the watchdog's rescan of a standby
 *                state (set around that auto_scan) */
static int g_sb_backoff, g_sb_rescan;
static void wd_standby_entered(void);

void set_state(state_kind_t k, const wchar_t *status, const wchar_t *detail) {
    int busy = k == ST_SCANNING || k == ST_STARTING, phase = g_next_phase ? g_next_phase : PH_CHECK;
    int flags = g_next_flags;
    g_next_phase = g_next_flags = 0;
    if (k == ST_STANDBY || k == ST_ERROR || k == ST_OFFLINE || k == ST_PAUSED || k == ST_STARTING ||
        k == ST_MANAGED)
        watch_reset();
    if (k == ST_STANDBY) wd_standby_entered();   /* a decision: the deadline restarts (3.1.0 A4) */
    EnterCriticalSection(&g_lock);
    g_ui.kind = k;
    g_ui.net_note = k == ST_OFFLINE ? g_offline_note : NOTE_NONE;
    if (k != ST_PAUSED) g_ui.pause_until = 0;   /* the timed pause's end: only while paused */
    g_ui.phase = busy ? phase : PH_NONE;
    if (!busy || phase != PH_SCAN) g_ui.scan_pos = g_ui.scan_total = 0;   /* "k / n" only during a trial */
    /* the first-run latch (scan_walk) lasts while that scan searches or checks */
    if (k != ST_SCANNING || (phase != PH_SCAN && phase != PH_CHECK)) g_ui.first_run = 0;
    g_ui.no_method = k == ST_ERROR && (flags & SF_NO_METHOD);
    g_ui.retry_due = k == ST_ERROR && !(flags & SF_NO_RETRY);
    g_ui.conflict = k == ST_STARTING && (flags & SF_CONFLICT);
    if (k != ST_ACTIVE && k != ST_PARTIAL) g_ui.new_method = 0;   /* announce sets it */
    if (status) { wcsncpy(g_ui.status, status, 127); g_ui.status[127] = 0; }
    if (detail) { wcsncpy(g_ui.detail, detail, 159); g_ui.detail[159] = 0; }
    g_ui.preset = g_running_preset;
    g_ui.dns = g_dns;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

/* set_state with home's codes (PH_*, SF_*) */
static void set_state_x(state_kind_t k, int phase, int flags, const wchar_t *status, const wchar_t *detail) {
    g_next_phase = phase;
    g_next_flags = flags;
    set_state(k, status, detail);
}

/* 3.0.0 home: the state the window shows with every code set_state and
 * announce publish with it (ui_snap_take / ui_snap_put), so a state put back
 * after a site test is the same row - not the generic one of its kind
 * ("Çalışan yöntem bulunamadı" stays that, a "Motor sürekli kapanıyor"
 * error keeps no automatic retry, a learned network stays learned). */
typedef struct {
    state_kind_t kind;
    int phase, flags, new_method, first_run, net_note, scan_pos, scan_total, why;
    /* an error's cause: engine_start clears both, so a state put back after a
     * test whose engine start was interrupted keeps its driver headline */
    long driver_err;
    int app_err;
    unsigned long long pause_until;
    wchar_t status[128], detail[160];
} ui_snap_t;

static void ui_snap_take(ui_snap_t *s) {
    EnterCriticalSection(&g_lock);
    s->kind = g_ui.kind;
    s->phase = g_ui.phase;
    s->flags = (g_ui.no_method ? SF_NO_METHOD : 0) | (g_ui.conflict ? SF_CONFLICT : 0) |
               (g_ui.kind == ST_ERROR && !g_ui.retry_due ? SF_NO_RETRY : 0);
    s->new_method = g_ui.new_method;
    s->first_run = g_ui.first_run;
    s->net_note = g_ui.net_note;
    s->scan_pos = g_ui.scan_pos;
    s->scan_total = g_ui.scan_total;
    s->why = g_ui.why;
    s->driver_err = g_ui.driver_err;
    s->app_err = g_ui.app_err;
    s->pause_until = g_ui.pause_until;
    memcpy(s->status, g_ui.status, sizeof(s->status));
    memcpy(s->detail, g_ui.detail, sizeof(s->detail));
    LeaveCriticalSection(&g_lock);
}

static void set_reason(why_t w);

/* Publishes s again through set_state_x (its derivations and watch_reset
 * run as for any state), then the values set_state cannot derive. The
 * reason in force (g_ui.why / reason, published by announce) is the one the
 * state was decided with; the pending one is set back to it. */
static void reach_told(int empty);
static void ui_snap_put(const ui_snap_t *s) {
    if (s->why >= 0 && s->why <= WHY_PAUSE_TIMEOUT) set_reason((why_t)s->why);
    set_state_x(s->kind, s->phase, s->flags, s->status, s->detail);
    EnterCriticalSection(&g_lock);
    g_ui.driver_err = s->driver_err;   /* as taken: set_state never derives them */
    g_ui.app_err = s->app_err;
    if (s->kind == ST_ACTIVE || s->kind == ST_PARTIAL) g_ui.new_method = s->new_method;
    if (s->kind == ST_PAUSED) g_ui.pause_until = s->pause_until;
    if (s->kind == ST_OFFLINE) g_ui.net_note = s->net_note;
    if (g_ui.phase == PH_SCAN) { g_ui.scan_pos = s->scan_pos; g_ui.scan_total = s->scan_total; }
    if (s->kind == ST_SCANNING && (g_ui.phase == PH_SCAN || g_ui.phase == PH_CHECK)) g_ui.first_run = s->first_run;
    LeaveCriticalSection(&g_lock);
    /* L2: the "nothing to verify" condition may have ended meanwhile (its
     * "active" forgotten, no announce since): the check an announce runs,
     * once - a balloon only if "active" was not told; none while unverified */
    if (s->kind == ST_ACTIVE) reach_told(g_ui.reach_empty);
    ui_refresh();
}

/* Every watched host: the built-in targets first, then the user's sites
 * (config.c keeps the total within PROBE_MAX_HOSTS). Returns the count. */
static int watch_list(const wchar_t **out) {
    int n = 0;
    for (int i = 0; i < g_ntargets && n < PROBE_MAX_HOSTS; i++) out[n++] = g_targets[i];
    for (int i = 0; i < g_nsites && n < PROBE_MAX_HOSTS; i++) out[n++] = g_sites[i];
    return n;
}

void set_targets_ui(const int *ok, const int *ms) {
    const wchar_t *names[PROBE_MAX_HOSTS];
    int sum = 0, cnt = 0, n = watch_list(names);
    EnterCriticalSection(&g_lock);
    g_ui.ntargets = n;
    g_ui.nreq = g_ntargets < n ? g_ntargets : n;
    for (int i = 0; i < n; i++) {
        wcsncpy(g_ui.target[i], names[i], UI_HOST_CAP - 1);   /* list names fit whole */
        g_ui.target[i][UI_HOST_CAP - 1] = 0;
        g_ui.target_ok[i] = ok ? ok[i] : -1;
        g_ui.target_ms[i] = ms ? ms[i] : -1;
        /* the speed line: the built-in targets, as the learning measures it */
        if (i < g_ntargets && ok && ok[i] > 0 && ms && ms[i] > 0) { sum += ms[i]; cnt++; }
    }
    g_ui.avg_ms = cnt ? sum / cnt : -1;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

void targets_ui_keep(const wchar_t *mark) {
    const wchar_t *names[PROBE_MAX_HOSTS];
    wchar_t old[PROBE_MAX_HOSTS][UI_HOST_CAP];
    int ook[PROBE_MAX_HOSTS], oms[PROBE_MAX_HOSTS], ok[PROBE_MAX_HOSTS], ms[PROBE_MAX_HOSTS], nold;
    int n = watch_list(names);
    EnterCriticalSection(&g_lock);
    nold = g_ui.ntargets < 0 ? 0 : g_ui.ntargets > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : g_ui.ntargets;
    memcpy(old, g_ui.target, sizeof(old));
    memcpy(ook, g_ui.target_ok, sizeof(ook));
    memcpy(oms, g_ui.target_ms, sizeof(oms));
    LeaveCriticalSection(&g_lock);
    ctl_keep_rows((const wchar_t (*)[CTL_HOST_CAP])old, ook, oms, nold, names, n, mark, ok, ms);
    set_targets_ui(ok, ms);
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
 * and shown next to the profile name, so a re-tune is never unexplained.
 * why_t is in app.h (3.0.0: g_ui.why carries the code to the window). */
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
    { "update",        L"güncelleme kurulamayınca seçildi" },   /* update not installed / rolled back */
    { "partial_recovered", L"bütün siteler yeniden açılınca etkinleşti" },   /* partial -> active */
    { "partial_again",     L"siteler yine tam açılmayınca kısmi kipe dönüldü" }, /* quiet re-entry */
    { "partial_recheck",   L"kısmi sonuç uzun sürünce yeniden seçildi" },   /* stale partial rescan */
    { "netgate_left",      L"ağ yeniden açık görününce seçildi" },          /* managed state left */
    { "netgate_user",      L"bu ağda isteğinizle çalıştırıldı" },          /* "Yine de çalıştır" */
    { "self_check",        L"denetimden sonra yeniden seçildi" },          /* g_start_due */
    { "pause_timeout",     L"duraklatma süresi dolunca devam ettirildi" }, /* CMD_PAUSE_FOR ran out */
};
_Static_assert(sizeof(WHY) / sizeof(WHY[0]) == WHY_PAUSE_TIMEOUT + 1, "one WHY entry per why_t");
static const char *g_reason_code = "startup";
static const wchar_t *g_reason_text = L"açılışta seçildi";

static why_t g_reason_why = WHY_STARTUP;

/* The reason of the NEXT decision: private until announce (or
 * partial_again_quietly) publishes it as g_ui.why with g_ui.reason, so the
 * window's code and text always describe the decision in force. */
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

/* The same line with fields appended after t= (2.2.0: H1's timings), so a
 * parser of "start: <phase> t=<n>ms" keeps working. extra: "key=value ...",
 * constant keys and numbers only. */
static void start_mark_x(const char *phase, const char *extra) {
    if (g_start_timing) log_line("start: %s t=%lums %s", phase, ms_since_start(), extra);
}

/* ---------- probing ---------- */
/*
 * Every probe below returns PROBE_CANCELLED when a command or exit came
 * (see probe.h): its callers give way without recording anything.
 */
#define CANCELLED PROBE_CANCELLED

static DWORD engine_pid(void);

/*
 * The control sites' last result, reused for a few seconds: a watchdog
 * failure, a network change and the offline poll each led to two or three
 * control rounds in a row (check, loop, start prelude) - up to 30 s before
 * "offline" showed. A result counts as fresh only for the same engine
 * process (or none) and no network event since (startplan_ctl_reuse).
 */
#define CTL_FRESH_MS 10000u
static struct { int valid, ok; DWORD tick; unsigned long pid; } g_ctl;

static void control_forget(void) {
    g_ctl.valid = 0;
}

/* ---------- the managed-network gate (netgate.h), controller thread ---------- */
static netgate_t g_gate;
/* What the gate allows now (NK_ALLOW_*), for app_repair_proxy on the UI thread. */
static volatile LONG g_gate_allowed = (LONG)NK_ALLOW_ALL;
static wchar_t g_gate_balloon_net[NETGATE_NET_LEN];   /* the network whose entry was told */
/* H1 (fast_start): the network where the last concurrent control check failed
 * while the link worked without the engine; cleared by a verified fast start
 * and by a change of the network id (gate_identify). */
static wchar_t g_h1_fail_net[NETGATE_NET_LEN];
/* The last network-kind run on this network, for the diagnostic report only
 * (facts as classified, i.e. after netgate_scrub_proxy). */
static struct { int valid; netkind_facts_t f; int kind; unsigned hint; } g_nk_last;

/* After every change of g_gate: the mirrors the UI and set_state read. */
static void gate_sync(void) {
    InterlockedExchange(&g_gate_allowed, (LONG)netgate_allowed(&g_gate));
    g_offline_note = g_gate.note == NET_CAPTIVE ? NOTE_CAPTIVE : g_gate.note == NET_CLOCK ? NOTE_CLOCK : NOTE_NONE;
}

/* 1 the link works, 0 it does not, CANCELLED. fresh: always probe. */
static int control_check(int fresh) {
    int r;
    unsigned long pid = engine_pid();
    if (!fresh && startplan_ctl_reuse(g_ctl.valid, g_ctl.tick, GetTickCount(), g_ctl.pid, pid, CTL_FRESH_MS))
        return g_ctl.ok;
    r = probe_https_many(g_control, g_ncontrol, 5000, NULL, NULL);
    if (r == CANCELLED) return CANCELLED;
    g_ctl.valid = 1;
    g_ctl.ok = r > 0;
    g_ctl.tick = GetTickCount();
    g_ctl.pid = engine_pid();
    if (g_ctl.ok && g_gate.note != NET_UNKNOWN) {   /* past the portal / the clock was fixed */
        netgate_link_ok(&g_gate);
        gate_sync();
    }
    return g_ctl.ok;
}

/* The last probe round's results for the built-in targets (EV lines). */
static int g_rnd_ok[PROBE_MAX_HOSTS], g_rnd_ms[PROBE_MAX_HOSTS], g_rnd_n;
/* when that round ended (GetTickCount64, 0 none yet): the attention check's
 * "last probe round" (3.1.0 A4); controller thread only */
static ULONGLONG g_round_tick;

static void round_keep(const int *ok, const int *ms, int n) {
    g_round_tick = GetTickCount64();
    g_rnd_n = n < 0 ? 0 : n > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : n;
    for (int i = 0; i < g_rnd_n; i++) {
        g_rnd_ok[i] = ok[i] != 0;
        g_rnd_ms[i] = ok[i] ? ms[i] : -1;
    }
}

static int control_ok(void) {
    return control_check(0);
}

/* ---------- unreachable built-in targets (reach.h; 3.0.0, plan 2.5 item 5) ---------- */
/*
 * Controller thread only. g_reach[i] is the state of the built-in target
 * g_reach_name[i] (= g_targets[i] since the last reach_sync) on network
 * g_reach_net; g_reach_tick[i]: the last time (GetTickCount64) one of our
 * probes connected to that name (the 60 s rule), 0 none - in memory only.
 * The state is stored as ur= in [net_<id>] (reach.h), written only when its
 * text changes; only built-in target names are ever stored.
 */
static unsigned long long now_seconds(void);
static int network_change_pending(void);
static reach_t g_reach[REACH_MAX];
static wchar_t g_reach_name[REACH_MAX][REACH_HOST_CAP];
static ULONGLONG g_reach_tick[REACH_MAX];
static int g_reach_n = -1;                       /* -1: not loaded yet */
static wchar_t g_reach_net[LEARN_ID_CAP];
static wchar_t g_reach_saved[REACH_TEXT_CAP];    /* the ur= text as stored */
static int g_reach_empty_told;                   /* "nothing to verify" was logged */

static long long reach_now(void) {
    return learn_unix_from_1601(now_seconds());
}

static int reach_req_count(void) {
    int n = 0;
    if (g_reach_n < 0) return g_ntargets;
    for (int i = 0; i < g_reach_n; i++) n += reach_counts(&g_reach[i]);
    return n;
}

/* g_ui.reach*: the window's copy (app.h) */
static void reach_publish(void) {
    int empty = g_reach_n > 0 && reach_req_count() == 0;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < PROBE_MAX_HOSTS; i++) {
        int out = i < g_reach_n && g_reach[i].state == REACH_OUT;
        g_ui.reach[i] = out ? REACH_UI_IP : REACH_UI_COUNTS;   /* only IP verdicts make OUT (S2) */
        g_ui.reach_since[i] = out ? g_reach[i].since : 0;
    }
    g_ui.reach_empty = empty;
    /* the old text field follows the condition (announce sets it at a
     * decision; the condition can begin or end between decisions). Only
     * ui_snap_take / ui_snap_put read it back - home, the tray tooltip, the
     * screen-reader text and the report go by codes (kind, reach_empty) -
     * but a state put back must not carry a stale text. */
    if (g_ui.kind == ST_ACTIVE) {
        const wchar_t *want = empty ? L"Doğrulanamıyor" : L"Koruma aktif";
        if ((empty || !wcscmp(g_ui.status, L"Doğrulanamıyor")) && wcscmp(g_ui.status, want)) {
            wcsncpy(g_ui.status, want, 127);
            g_ui.status[127] = 0;
        }
    }
    LeaveCriticalSection(&g_lock);
}

/* Loads the state again when the network or the built-in list changed
 * (stamps follow the names: they are about the site, not the network). */
static void reach_sync(void) {
    const wchar_t *net = smart_network_id(), *names[REACH_MAX];
    ULONGLONG tick[REACH_MAX];
    wchar_t sec[80];
    int n = g_ntargets < REACH_MAX ? g_ntargets : REACH_MAX;
    int same = g_reach_n == n && !wcscmp(g_reach_net, net);
    for (int i = 0; same && i < n; i++)
        if (wcscmp(g_reach_name[i], g_targets[i])) same = 0;
    if (same) return;
    for (int i = 0; i < n; i++) {
        tick[i] = 0;
        for (int j = 0; j < g_reach_n; j++)
            if (!wcscmp(g_reach_name[j], g_targets[i])) tick[i] = g_reach_tick[j];
    }
    for (int i = 0; i < n; i++) {
        wcsncpy(g_reach_name[i], g_targets[i], REACH_HOST_CAP - 1);
        g_reach_name[i][REACH_HOST_CAP - 1] = 0;
        g_reach_tick[i] = tick[i];
        names[i] = g_reach_name[i];
    }
    g_reach_n = n;
    wcsncpy(g_reach_net, net, LEARN_ID_CAP - 1);
    g_reach_net[LEARN_ID_CAP - 1] = 0;
    swprintf(sec, 80, L"net_%ls", g_reach_net);
    GetPrivateProfileStringW(sec, L"ur", L"", g_reach_saved, REACH_TEXT_CAP, g_ini);
    reach_parse_list(g_reach_saved, names, n, g_reach);
    g_reach_empty_told = reach_req_count() == 0;
    reach_publish();
}

/* Built-in targets that count now ("nothing to verify" at 0). */
static int reach_required(void) {
    reach_sync();
    return reach_req_count();
}

static void reach_save(void) {
    static wchar_t text[REACH_TEXT_CAP];
    const wchar_t *names[REACH_MAX];
    wchar_t sec[80];
    if (g_reach_n <= 0) return;
    for (int i = 0; i < g_reach_n; i++) names[i] = g_reach_name[i];
    reach_format_list(names, g_reach, g_reach_n, text, REACH_TEXT_CAP);
    if (!wcscmp(text, g_reach_saved)) return;
    swprintf(sec, 80, L"net_%ls", g_reach_net);
    WritePrivateProfileStringW(sec, L"ur", text[0] ? text : NULL, g_ini);
    memcpy(g_reach_saved, text, sizeof(g_reach_saved));
}

/* EV type=reach (format: app.h): one line per change of one target */
static void reach_ev(int i, int ev, int v, const char *src) {
    ev_line_t e;
    if (ev == REACH_EV_NONE) return;
    ev_begin(&e, "reach");
    ev_str(&e, "act", reach_ev_code(ev));
    ev_int(&e, "t", i);
    ev_str(&e, "v", reach_v_code(v));
    ev_str(&e, "k", reach_kind_code(g_reach[i].kind));
    ev_str(&e, "src", src);
    log_line("%s", ev_end(&e));
}

/* The balloons (notify_state) and "nothing to verify": it is never told as
 * "active" (no balloon at all - the method keeps running, so it is not an
 * alarm; home and the tray say "Doğrulanamıyor" with the warn icon). An
 * "active" told before it began is forgotten, so the next verified active
 * state is news again; when it ends while the method runs, that is told now. */
static void notify_state(state_kind_t kind, const wchar_t *title, const wchar_t *text);

/* ---------- a network change while a start runs (ctlrules.h, K4-A) ---------- */
static int network_change_pending(void);
/* Network yields of the current start sequence (ctl_net_bounded) and the
 * bound's mark: the walk that went on past it records nothing. Both reset by
 * the controller loop when it idles with no interrupted start. */
static int g_net_yields, g_walk_norec;
static int g_yield_net;   /* net_must_yield just said "give way": scan_interrupted counts it */

/* ctl_net_class of a pending change: the id the network would get now
 * compared with the identified one (no side effect). */
static int net_class(void) {
    wchar_t id[LEARN_ID_CAP + 8];
    int known;
    if (!network_change_pending()) return CTL_NET_NONE;
    known = smart_network_peek(id, sizeof(id) / sizeof(id[0]));
    return ctl_net_class(1, known, known && !wcscmp(id, smart_network_id()));
}

/* What a start does about the network class net at a decision point: 1 it
 * gives way now (another network: ctl_scan_go YIELD_NET), 0 it goes on -
 * nothing pending, the same id, or the bound reached (marked: this walk
 * records nothing from here on, the change is handled after it). */
static int net_must_yield(int net) {
    if (ctl_scan_go(0, net, g_net_yields) == CTL_YIELD_NET) {
        g_yield_net = 1;
        return 1;
    }
    if (ctl_net_bounded(net, g_net_yields) && !g_walk_norec) {
        g_walk_norec = 1;
        log_line("network: another change after %d yield(s) in this start: it finishes without recording, "
                 "the change is handled after it (code net_bound)", g_net_yields);
    }
    return 0;
}

/* A store about this network that is not a method's result (the DNS choice,
 * block pages, reachability): 1 store, 0 go on without storing (the bound),
 * CANCELLED give way (another network; scan_interrupted follows). */
static int net_store_step(const char *what) {
    int net = net_class();
    if (net_must_yield(net)) {
        log_line("%s: another network is pending, nothing changed or stored", what);
        return CANCELLED;
    }
    if (!ctl_may_record(1, 1, net, g_walk_norec)) {
        log_line("%s: not stored (the network keeps changing)", what);
        return 0;
    }
    return 1;
}

static void reach_told(int empty) {
    if (empty) {
        if (g_notified_kind == ST_ACTIVE) g_notified_kind = ST_STARTING;
    } else if (g_ui.kind == ST_ACTIVE && g_running_preset >= 0 && g_running_preset < PRESET_COUNT) {
        notify_state(ST_ACTIVE, L"TurkishDPI aktif", PRESETS[g_running_preset].name);
    }
}

/* After any change: store, publish, and tell "nothing to verify" (or its
 * end) once per change. */
static void reach_after(const char *src) {
    int empty = g_reach_n > 0 && reach_req_count() == 0;
    reach_save();
    reach_publish();
    if (empty != g_reach_empty_told) {
        ev_line_t e;
        g_reach_empty_told = empty;
        ev_begin(&e, "reach");
        ev_str(&e, "act", empty ? "empty" : "verify");
        ev_str(&e, "src", src);
        log_line("%s", ev_end(&e));
        log_line(empty ? "reach: every built-in target is unreachable: nothing to verify, no method's result is recorded"
                       : "reach: a built-in target counts again: results are recorded again");
        reach_told(empty);
        ui_refresh();   /* home, the tray icon and its tooltip follow at once */
    }
}

/* A round of the first n built-in targets (also a cancelled one: no result,
 * but its connections went out): stamps for the 60 s rule. */
static void reach_stamp(int n) {
    ULONGLONG tick = GetTickCount64();
    reach_sync();
    for (int i = 0; i < n && i < g_reach_n; i++) g_reach_tick[i] = tick;
}

/* A probe round's results for the first n built-in targets (any method or
 * none): stamps for the 60 s rule; an opened target counts again at once.
 * Nothing changes while a network change is pending (plan 2.5 item 3: the
 * round may belong to the next network) or the network's kind allows no
 * learning; only the in-memory stamps (about the site, not the network). */
static void reach_round(const int *opened, int n) {
    long long now = reach_now();
    reach_stamp(n);                           /* the connections went out whatever follows */
    if (!ctl_may_record(1, 1, net_class(), g_walk_norec)) return;   /* another network's round (K4-A) */
    if (n > g_reach_n) n = g_reach_n;
    if (!((unsigned)g_gate_allowed & NK_ALLOW_LEARN)) return;   /* this network's kind: nothing stored */
    for (int i = 0; i < n; i++) reach_ev(i, reach_seen(&g_reach[i], opened[i], now), REACH_V_NONE, "round");
    reach_after("round");
}

/* One of our probes connected to host (a site test, a diagnosis). */
static void reach_touch(const wchar_t *host) {
    reach_sync();
    for (int i = 0; i < g_reach_n; i++)
        if (!_wcsicmp(g_reach_name[i], host)) g_reach_tick[i] = GetTickCount64();
}

/* What a round of the first n built-in targets is worth (reach_score): the
 * opened ones; an unreachable target that did not open is neutral. Without
 * an unreachable target exactly the opened count, as before 3.0.0. */
static int reach_round_score(const int *opened, int n) {
    reach_sync();
    if (n > g_reach_n) n = g_reach_n;
    return reach_score(opened, g_reach, n, NULL);
}

/*
 * The reachability test (reach.h, probe_reach_many): only beside the block-
 * page learning, the one moment the engine is stopped anyway (about once a
 * day per network: two agreeing verdicts take a day or more, and the 1 h /
 * 6 h re-checks are lower bounds), and only for targets whose test is due and
 * that no probe of ours touched in the last 60 s (the user's browser is not
 * seen). It never stops the engine itself and runs only when a target's test
 * is due (a healthy network waits for nothing). It is bounded from its own
 * start by REACH_BUDGET_MS (probe_reach_many sets plan.stop then and joins
 * its jobs): targets whose test finished are applied, unfinished ones stay as
 * they were. So a scan whose start learns block pages can take up to about
 * REACH_BUDGET_MS longer when a target is due. Split in three: reach_plan
 * (controller), reach_probe (helper thread, touches only the plan),
 * reach_apply (controller).
 */
#define REACH_BUDGET_MS 3500u
typedef struct {
    int n, idx[REACH_MAX], r;
    const wchar_t *hosts[REACH_MAX];   /* g_reach_name rows: unchanged until reach_apply */
    wchar_t control[REACH_HOST_CAP];
    char clean[16];
    unsigned short port;
    char block[8][16];
    int nblock;
    HANDLE stop;                       /* manual-reset: ends the test at once */
    reach_facts_t f[REACH_MAX];
} reach_plan_t;
static reach_plan_t g_rplan;

/* 1 when something is to be tested (the plan filled), else 0 */
static int reach_plan(reach_plan_t *p) {
    long long now;
    ULONGLONG tick = GetTickCount64();
    p->n = 0;
    p->r = CANCELLED;
    if (!((unsigned)g_gate_allowed & NK_ALLOW_LEARN) || engine_alive() || g_ncontrol < 1) return 0;
    reach_sync();
    now = reach_now();
    for (int i = 0; i < g_reach_n; i++) {
        if (!reach_due(&g_reach[i], now) || !reach_quiet(g_reach_tick[i], tick)) continue;
        p->idx[p->n] = i;
        p->hosts[p->n] = g_reach_name[i];
        p->n++;
    }
    if (!p->n) return 0;
    wcsncpy(p->control, g_control[0], REACH_HOST_CAP - 1);
    p->control[REACH_HOST_CAP - 1] = 0;
    snprintf(p->clean, sizeof(p->clean), "%s", DNS_SERVERS[g_dns].v4);
    p->port = DNS_SERVERS[g_dns].port;
    {
        int known;
        p->nblock = block_ips_get(p->block, &known);
        /* hybrid on and not known for this network: no answer of the system
         * resolver can be told from a block page, so none is used
         * (probe_reach_many, -1). Hybrid off: learning never runs, the list
         * counts as known (empty if nothing was learned here), bogus
         * addresses alone are filtered - as before the list was per network */
        if (!known && g_dns_hybrid) p->nblock = -1;
    }
    return 1;
}

static DWORD WINAPI reach_probe(LPVOID arg) {
    reach_plan_t *p = (reach_plan_t *)arg;
    p->r = probe_reach_many(p->hosts, p->n, p->clean, p->port, (const char (*)[16])p->block, p->nblock,
                            p->control, p->stop, REACH_BUDGET_MS, p->f);
    return 0;
}

/* 0, or CANCELLED (nothing changed) */
static int reach_apply(const reach_plan_t *p, const char *src) {
    long long now = reach_now();
    ULONGLONG tick = GetTickCount64();
    if (p->r == CANCELLED || !ctl_may_record(1, 1, net_class(), g_walk_norec)) {
        log_line("reach: test interrupted%s, nothing changed",
                 p->r == CANCELLED ? "" : " (another network is pending)");
        return CANCELLED;
    }
    if (p->r == PROBE_REACH_NOT_RUN) {   /* nothing was sent: no stamps, targets unchanged */
        log_line("reach: test not run (no clean DNS / control name), nothing changed");
        return 0;
    }
    for (int k = 0; k < p->n; k++) {
        int i = p->idx[k], v;
        if (i < 0 || i >= g_reach_n) continue;
        g_reach_tick[i] = tick;          /* it connected (or tried to) just now */
        if (!p->f[k].finished) {
            log_line("reach: target %d test not finished within %u ms, unchanged", i, REACH_BUDGET_MS);
            continue;
        }
        v = reach_classify(&p->f[k]);
        log_line("reach: target %d test %s (system dns %d/%d real, clean dns %d, tcp %d/%d, control %d/%d)", i,
                 reach_v_code(v), p->f[k].sys_real, p->f[k].sys_n, p->f[k].clean_n, p->f[k].tcp_ok, p->f[k].naddr,
                 p->f[k].ctl_clean, p->f[k].ctl_tcp);
        reach_ev(i, reach_verdict(&g_reach[i], v, now), v, src);
    }
    reach_after(src);
    return 0;
}

/* Probes the built-in targets and the user's sites together, updates the UI
 * (every row), returns how many BUILT-IN targets opened (avg_ms: theirs),
 * or CANCELLED (the window keeps the previous results then). The user's
 * sites never count: a dead one cannot make a preset fail. 3.0.0: an
 * unreachable built-in target (reach.h) that did not open is neutral
 * (reach_round_score); g_ntargets when none counts ("nothing to verify"). */
/* The DNS cache before a round: every start, scan, restart and site check
 * (targets_score) empties the WHOLE cache - the engine was just (re)started
 * or changed, and answers cached while no engine (or another one) ran, e.g.
 * the ISP's forged ones, must not survive into the measurement nor into the
 * user's browser. The watchdog's rounds and the network-change check
 * (targets_score_watch, 3.1.0) run with the engine of the last start, whose
 * flush already happened: only the names this round resolves are dropped
 * (the built-in targets, the user's sites, the control sites), so each is
 * still looked up afresh through the running engine, and the rest of the
 * user's cache stays (before 3.1.0: ~144 whole-cache flushes a day). */
static int targets_score_x(int *avg_ms, int whole_cache) {
    const wchar_t *hosts[PROBE_MAX_HOSTS];
    int ok[PROBE_MAX_HOSTS], ms[PROBE_MAX_HOSTS], opened[PROBE_MAX_HOSTS], sum = 0, cnt = 0, n = watch_list(hosts);
    if (avg_ms) *avg_ms = -1;
    if (whole_cache) {
        probe_flush_dns_cache();
    } else {
        /* a fallback to the whole cache covers the control names too */
        if (!probe_flush_dns_names(hosts, n)) probe_flush_dns_names(g_control, g_ncontrol);
    }
    if (probe_https_many(hosts, n, 5000, ok, ms) == CANCELLED) {
        reach_stamp(g_ntargets);
        return CANCELLED;
    }
    for (int i = 0; i < g_ntargets; i++) {
        opened[i] = ok[i] != 0;
        if (ok[i] && ms[i] > 0) { sum += ms[i]; cnt++; }
    }
    if (avg_ms) *avg_ms = cnt ? sum / cnt : -1;
    round_keep(ok, ms, g_ntargets);
    reach_round(opened, g_ntargets);
    set_targets_ui(ok, ms);
    if (g_reach_n > 0 && reach_req_count() == 0) {
        /* nothing to verify: the link still has to work (the control sites,
         * fresh), so a dead line is a failure here as everywhere */
        int c = control_check(1);
        if (c == CANCELLED) return CANCELLED;
        return c ? g_ntargets : 0;
    }
    return reach_round_score(opened, g_ntargets);
}

int targets_score(int *avg_ms) {
    return targets_score_x(avg_ms, 1);
}

/* The watchdog's round and the network-change check: the engine of the last
 * start runs unchanged, only the probed names leave the DNS cache. */
static int targets_score_watch(void) {
    return targets_score_x(NULL, 0);
}

/* The last probe round of the built-in targets as measured (never adjusted):
 * how many of the counting ones opened, how many count (reach.h), and
 * (all, may be NULL) how many opened in all, an unreachable one included.
 * For logs and the selftest. */
void targets_last_raw(int *opened, int *counting, int *all) {
    int o = 0, a = 0;
    *counting = reach_required();       /* syncs the state */
    for (int i = 0; i < g_rnd_n; i++) {
        if (!g_rnd_ok[i]) continue;
        a++;
        if (i >= g_reach_n || reach_counts(&g_reach[i])) o++;
    }
    *opened = o;
    if (all) *all = a;
}

typedef struct { int idx, ms; } dns_job_t;

static DWORD WINAPI dns_job(LPVOID p) {
    dns_job_t *j = (dns_job_t *)p;
    int best = -1;
    /* best of two: one lost packet or a cold cache must not decide */
    for (int k = 0; k < 2; k++) {
        int m = probe_dns_ms(DNS_SERVERS[j->idx].v4, DNS_SERVERS[j->idx].port, "discord.com",
                             1200, NULL, NULL);
        if (m == CANCELLED) { best = CANCELLED; break; }
        if (m >= 0 && (best < 0 || m < best)) best = m;
    }
    j->ms = best;
    return 0;
}

/* Measures every clean resolver in parallel and keeps the fastest one that
 * answers truthfully. The one used before stays unless another is clearly
 * (>20%) faster, so the choice does not flap between near-equal servers.
 * Returns 0, or CANCELLED (nothing changed, nothing stored). */
static void m1_note(int best);
static int pick_dns(void) {
    dns_job_t jobs[DNS_SERVER_COUNT];
    HANDLE th[DNS_SERVER_COUNT];
    int saved = smart_get_dns(g_dns), best = -1, cancelled = 0;

    for (int i = 0; i < DNS_SERVER_COUNT; i++) {
        jobs[i].idx = i;
        jobs[i].ms = -1;
        th[i] = CreateThread(NULL, 64 * 1024, dns_job, &jobs[i], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!th[i]) dns_job(&jobs[i]);
    }
    /* each job ends at once on the cancel signal */
    for (int i = 0; i < DNS_SERVER_COUNT; i++)
        if (th[i]) { WaitForSingleObject(th[i], INFINITE); CloseHandle(th[i]); }
    for (int i = 0; i < DNS_SERVER_COUNT; i++)
        if (jobs[i].ms == CANCELLED) cancelled = 1;
    if (cancelled || probe_cancelled()) return CANCELLED;
    /* the choice is stored for the network smart_network_id() names: not
     * while another network waits to be identified (ctl_may_record; the
     * same id goes on, the bound keeps the choice made before) */
    switch (net_store_step("DNS measurement")) {
    case CANCELLED: return CANCELLED;
    case 0:         return 0;
    default:        break;
    }
    for (int i = 0; i < DNS_SERVER_COUNT; i++)
        if (jobs[i].ms >= 0 && (best < 0 || jobs[i].ms < jobs[best].ms)) best = i;

    if (best < 0) {
        log_line("no clean DNS answered, keeping %s", DNS_SERVERS[g_dns].v4);
        m1_note(best);
        return 0;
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
    m1_note(best);
    return 0;
}

/* M1 (m1.h): after every completed pick_dns round, udp_clean_ok only (no
 * traffic of its own); the DoH contact is left pending for this network and
 * made by dohm_deferred once the scan has ended. The self-test does neither
 * the contact nor any M1 write to the ini. */
static int g_dohm_due;                 /* controller thread: a DoH contact is pending */
static wchar_t g_dohm_net[64];         /* ... for this network                        */

static void m1_note(int best) {
    int learn = ((unsigned)g_gate_allowed & NK_ALLOW_LEARN) != 0;
    m1_note_udp(smart_network_id(), best, learn && !g_selftest);
    if (g_selftest) return;
    wcsncpy(g_dohm_net, smart_network_id(), 63);
    g_dohm_net[63] = 0;
    g_dohm_due = 1;
}

/* Learns which addresses this network's resolver answers blocked names with
 * (needs the engine stopped, so the real answers are seen). Kept per network.
 * Returns the count, or CANCELLED (nothing written). */
static void load_block_ips(void);

static int learn_block_ips(void) {
    char found[8][16];
    wchar_t sec[80], key[8], val[32];
    int n = probe_learn_block_ips(DNS_SERVERS[g_dns].v4, DNS_SERVERS[g_dns].port, found, 8);
    if (n == CANCELLED) return CANCELLED;
    switch (net_store_step("block-page learning")) {   /* else the previous network's section */
    case CANCELLED: return CANCELLED;
    case 0:         load_block_ips(); return 0;
    default:        break;
    }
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

/* 0, or CANCELLED: nothing learned or written ("bt" untouched, so the
 * next start learns again); the engine is stopped either way. */
static int learn_block_ips_if_stale(void) {
    wchar_t sec[80], val[32];
    int n;
    HANDLE th = NULL;
    int test;
    if (!block_ips_stale()) { load_block_ips(); return 0; }
    engine_stop();   /* the network's real answers must be seen */
    /* 3.0.0: the reachability test (reach.h) needs the engine off too: it
     * runs beside the learning, never alone, only when a target is due, and
     * ends by its own budget (REACH_BUDGET_MS from its start) */
    test = reach_plan(&g_rplan);
    if (test) {
        g_rplan.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (g_rplan.stop)
            th = CreateThread(NULL, 64 * 1024, reach_probe, &g_rplan, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    }
    n = learn_block_ips();
    if (th) {
        ULONGLONG w0 = GetTickCount64();
        /* the helper ends by its budget; past it plus a margin (a wait that
         * failed inside it) the stop event is set here too: a short join */
        if (WaitForSingleObject(th, REACH_BUDGET_MS + 1000u) != WAIT_OBJECT_0) {
            SetEvent(g_rplan.stop);
            WaitForSingleObject(th, INFINITE);
        }
        log_line("reach: waited %lu ms for the test after the learning", (unsigned long)(GetTickCount64() - w0));
        reach_apply(&g_rplan, "learn");          /* a cancelled one changes nothing */
        CloseHandle(th);
    }
    if (g_rplan.stop) { CloseHandle(g_rplan.stop); g_rplan.stop = NULL; }
    if (n == CANCELLED) {
        log_line("block-page learning interrupted, nothing stored");
        return CANCELLED;
    }
    switch (net_store_step("block-page learning time")) {   /* "bt" untouched: learned again next start */
    case CANCELLED: return CANCELLED;
    case 0:         return 0;
    default:        break;
    }
    swprintf(sec, 80, L"net_%ls", smart_network_id());
    /* Nothing found (no DNS blocking here, or a bad moment): try again in an
     * hour instead of a day, so a passing DNS problem is not remembered. */
    _ui64tow(now_seconds() - (n > 0 ? 0 : BLOCK_IP_RELEARN_S - 3600ull), val, 10);
    WritePrivateProfileStringW(sec, L"bt", val, g_ini);
    load_block_ips();   /* known now ("bt" written), for this network */
    return 0;
}

/* Block-page addresses stored for the current network. Every value is
 * validated: it ends up on the elevated engine's command line. */
static void load_block_ips(void) {
    wchar_t sec[80], key[8], val[32];
    swprintf(sec, 80, L"net_%ls", smart_network_id());
    g_n_block_ips = 0;
    wcsncpy(g_block_ips_net, smart_network_id(), LEARN_ID_CAP - 1);
    g_block_ips_net[LEARN_ID_CAP - 1] = 0;
    GetPrivateProfileStringW(sec, L"bt", L"", val, 32, g_ini);
    g_block_ips_known = val[0] != 0;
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
    g_ui.n_block_ips = g_block_ips_known ? g_n_block_ips : 0;   /* as block_ips_get counts */
    g_ui.hybrid = g_dns_hybrid;
    LeaveCriticalSection(&g_lock);
}

int block_ips_get(char out[8][16], int *known) {
    int n;
    if (wcscmp(g_block_ips_net, smart_network_id())) load_block_ips();   /* another network: its own list */
    n = g_block_ips_known ? (g_n_block_ips < 0 ? 0 : g_n_block_ips > 8 ? 8 : g_n_block_ips) : 0;
    if (known) *known = g_block_ips_known;
    if (out) {
        memset(out, 0, 8 * 16);
        memcpy(out, g_block_ips, (size_t)n * 16);
    }
    return n;
}

/*
 * 1 when the last engine start failed in a way no other preset can fix: any
 * driver error the engine reported, except 87 (filter syntax, i.e. a bug in
 * that one preset's arguments, worth trying the others). No reported code
 * (timeout, crash) is not fatal either. The caller stops at once and records
 * nothing in the learned stats: the presets are not at fault.
 */
#define ENGINE_ERR_FILTER_SYNTAX 87

/*
 * The window text for driver error e, always with the number in it, so a
 * user can report it whatever the text says (the headline the window shows
 * for a driver error is the UI's own, without the number). The texts of
 * windivert_error_text that do not carry it get " (hata N)" appended; the
 * longest of them leaves room for it within g_ui.detail.
 */
static void driver_error_detail(long e, wchar_t *out, size_t cap) {
    const wchar_t *msg = windivert_error_text(e);
    wchar_t code[24];
    _snwprintf(code, 23, L"hata %ld", e);
    code[23] = 0;
    if (wcsstr(msg, code))
        _snwprintf(out, cap - 1, L"%ls", msg);
    else
        _snwprintf(out, cap - 1, L"%ls (%ls)", msg, code);
    out[cap - 1] = 0;
}

/* The app's own engine start errors (app_int.h, bit 29): not the driver's.
 * Shown as "Motor başlatılamadı (<name>)"; g_ui.driver_err stays 0 for them,
 * so the window does not call them a driver problem (its headline is then
 * the general error one, the text below it status + detail, the action
 * "Yeniden dene"). */
static const struct { long code; const char *name; const wchar_t *wname; } APP_ENGINE_ERR[] = {
    { ENGINE_ERR_JOB,   "JOB",   L"JOB" },
    { ENGINE_ERR_IMAGE, "IMAGE", L"IMAGE" },
    { ENGINE_ERR_SPAWN, "SPAWN", L"SPAWN" },
};

static int app_engine_err(long e) {   /* index into APP_ENGINE_ERR, or -1 */
    for (int i = 0; i < (int)(sizeof(APP_ENGINE_ERR) / sizeof(APP_ENGINE_ERR[0])); i++)
        if (APP_ENGINE_ERR[i].code == e) return i;
    return -1;
}

static int engine_fatal(void) {
    long e = g_engine_err;
    wchar_t st[64], msgbuf[160];
    const wchar_t *msg = msgbuf;
    int app;
    if (e == 0 || e == ENGINE_ERR_FILTER_SYNTAX) return 0;
    {   /* "confirmed" after an update means the controller runs, not that the
         * engine works: say so plainly the first time it does not */
        static int said;
        if (g_hargs.updated && !said) {
            said = 1;
            log_line("update: this version (updated from %s) cannot start its engine (error 0x%08lX)", g_hargs.from,
                     (unsigned long)e);
        }
    }
    app = app_engine_err(e);
    if (app >= 0) {
        /* the text names the cause itself; a " (hata 536871169)" would only
         * confuse: the log line carries the name */
        wcsncpy(msgbuf, windivert_error_text(e), 159);
        msgbuf[159] = 0;
        log_line("engine start error %s (0x%08lX): stopping, no preset is tried or recorded",
                 APP_ENGINE_ERR[app].name, (unsigned long)e);
        /* a short headline; the explanation is the detail (the name stays
         * in the log line only) */
        wcscpy(st, L"Motor başlatılamadı");
    } else {
        driver_error_detail(e, msgbuf, 160);
        log_line("driver error %ld: stopping, no preset is tried or recorded", e);
        swprintf(st, 64, L"Sürücü başlatılamadı (%ld)", e);
    }
    EnterCriticalSection(&g_lock);
    g_ui.driver_err = app >= 0 ? 0 : e;
    /* a retry can help a failed CreateProcess (an antivirus let go), not a
     * missing job object or a failed image check (those need a restart) */
    g_ui.app_err = app < 0 ? 0 : e == ENGINE_ERR_SPAWN ? 1 : 2;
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

/* An error only a click retries ("Başlatılamadı" after three refusals,
 * "Motor sürekli kapanıyor"): told once per entry even when the last state
 * told was already an error (a driver error, "Hiçbir yöntem…" first) -
 * notify_state's per-kind rule would swallow it. Cleared by the next
 * announce. */
static int g_hold_told;
static void notify_hold(const wchar_t *title, const wchar_t *text) {
    if (g_hold_told) return;
    g_hold_told = 1;
    g_notified_kind = ST_ERROR;
    notify(title, text);
}

/* Partial mode entered (or entered again by a rescan): the streak and the
 * clock start over; a rescan for staleness that ends partial again makes
 * the next one wait longer (ctl_health). */
static void partial_entered(void) {
    ctl_watch_net(&g_watch, smart_network_id());   /* the state is this network's */
    g_watch.streak = 0;
    g_partial_since = GetTickCount64();
    g_watch.rescans = g_partial_rescan_pending ? g_watch.rescans + 1 : 0;
    g_watch.grace = g_watch.hold = 0;
    g_partial_rescan_pending = 0;
}

/* a full decision: no partial bookkeeping, no grace (a recovery from
 * partial mode sets its grace after announcing) */
static void partial_left(void) {
    ctl_watch_net(&g_watch, smart_network_id());
    g_watch.streak = g_watch.rescans = g_watch.grace = g_watch.hold = 0;
    g_partial_rescan_pending = 0;
}

/*
 * A decision is in force. A full success in automatic mode also makes p the
 * learning's incumbent (smart_set_winner): the preset the controller really
 * runs, not whichever preset last worked during exploration. That covers the
 * scan's winner, a verified fast start, a site test's new preset, the
 * restores and restarts of what ran (site test without a find, payment
 * toggle, the deferred DNS switch, an engine restart after a crash). Not in
 * manual mode: there p is the user's choice, not something learned, and it
 * would bias the automatic order after a switch back.
 * "Every target" means every built-in target (g_ntargets): the user's sites
 * never decide. Partial mode's bookkeeping starts here (partial_entered).
 */
/* A start the controller loop must run (g_start_due, set by announce's guard
 * and by the managed-state invariant): 0 none, else the code to log. */
static const char *g_start_due;
static int g_announce_refused;   /* refusals in a row (a loop guard) */
/* 3.0.0 home (g_ui.new_method, g_ui.first_run; ctlrules.h): one scan
 * sequence = a full scan plus what finishes it after an interruption.
 * scan_begin of a NEW sequence records the preset whose engine ran (-1 none)
 * and that network's id, whether the sequence was started because the
 * running method stopped working (g_scan_broke, why_broke) and leaves the
 * first-run latch undecided (-1); a continued sequence (g_scan_cont, set by
 * finish_interrupted_scan from g_abort_seq) keeps all of it. The sequence's
 * own announce (scan_walk, or restart_redo of its winner) sets
 * g_scan_announce just before announcing. g_in_scan: a scan of a sequence
 * runs now (auto_scan, fast_start's scan), so an interruption belongs to it. */
/* g_scan_hint: one-shot "previous preset" for the scan the watchdog starts
 * after stopping the engine for its re-check without it (the engine is gone
 * when scan_begin looks). Set right before that auto_scan, consumed by
 * scan_begin (ctl_scan_prev), cleared again when auto_scan returns. */
static int g_scan_hint = -1;
static int g_scan_prev = -1, g_scan_announce, g_scan_broke, g_scan_fr = -1, g_scan_cont, g_in_scan, g_abort_seq;
static wchar_t g_scan_prev_net[64], g_scan_fr_net[64];

/* The reasons that mean "the running method stopped working": the
 * watchdog's confirmed failure and the rescan of a partial state that did
 * not get better. Not a crash (the process, not the blocking), the user's
 * rescan, a network change / wake / reconnect, a settings change. */
static int why_broke(why_t w) {
    return w == WHY_WATCHDOG || w == WHY_PARTIAL_STALE;
}

/* Every start (scan_begin, manual_start, fast_start) answers a start that was
 * due: whatever ran first replaces it, no second start follows. A start that
 * is not the self-check's own begins a new count of refusals. */
static void wd_restart(void);

static void start_due_clear(void) {
    g_start_due = NULL;
    if (g_reason_why != WHY_SELF_CHECK) g_announce_refused = 0;
}

static void announce(int p, int score) {
    wchar_t d[160];
    /* The rule: an engine state ("active" / "partial") is never shown
     * without that preset's engine running. A caller that gets here anyway
     * is a bug: logged, and the controller loop starts again (the no-winner
     * path of a full scan, or the user's preset in manual mode). */
    if (p < 0 || p >= PRESET_COUNT || g_running_preset != p || !engine_alive()) {
        g_announce_refused++;
        log_line("decision: preset %d not announced, its engine is not running (code announce_no_engine, %d in a row)",
                 p, g_announce_refused);
        engine_stop();
        if (g_announce_refused >= 3) {   /* never a loop of starts */
            set_state_x(ST_ERROR, 0, SF_NO_RETRY, L"Başlatılamadı", L"TurkishDPI'ı kapatıp yeniden açın.");
            /* nothing retries this one (only a click): told once, also when
             * the window was never shown (--tray) */
            notify_hold(L"TurkishDPI başlatılamadı", L"TurkishDPI'ı kapatıp yeniden açın.");
            return;
        }
        set_state_x(ST_SCANNING, PH_RESTART, 0, L"Yeniden başlatılıyor…", L"");
        g_start_due = "announce_no_engine";
        g_scan_announce = g_scan_cont = 0;   /* the start that follows is a decision of its own */
        return;
    }
    g_announce_refused = 0;
    g_hold_told = 0;                     /* a decision: the next click-only error is told again */
    /* Every start that is watched ends here (scan, manual, fast start, crash
     * restart, network-change start, the watchdog's own recovery): the
     * watchdog's next run is one interval after this decision, not a
     * deadline that ran out during the scan that made it (ctl_wd_arm). */
    wd_restart();
    /* 3.0.0: not while nothing is verifiable (reach.h): a "full" score then
     * proves nothing; not while a network change waits to be identified (it
     * would become the previous network's incumbent: ctl_may_record) */
    if (score >= g_ntargets && g_auto) {
        int net = net_class();
        if (ctl_may_record(((unsigned)g_gate_allowed & NK_ALLOW_LEARN) != 0, reach_required(), net, g_walk_norec))
            smart_set_winner(p);
        else if (net == CTL_NET_OTHER || g_walk_norec)
            log_line("decision: preset %d not made the incumbent (another network is pending)", p);
    }
    g_preset = p;
    g_last_fatal = 0;
    g_last_score = score;
    if (score >= g_ntargets) partial_left();
    else partial_entered();
    EnterCriticalSection(&g_lock);
    g_ui.driver_err = 0;
    g_ui.app_err = 0;
    LeaveCriticalSection(&g_lock);
    config_save();
    _snwprintf(d, 159, L"%ls · %ls", PRESETS[p].name, g_reason_text);
    d[159] = 0;
    {
        /* home's "Sağlayıcı engelleme yöntemini değiştirdi": the rescan of a
         * method that stopped working ended on another preset than the one
         * that ran before it, on the same network (ctl_new_method) */
        int changed = ctl_new_method(g_scan_announce, g_scan_broke, g_scan_prev, p,
                                     !wcscmp(g_scan_prev_net, smart_network_id()));
        g_scan_announce = g_scan_cont = 0;   /* a decision: the sequence is over */
        EnterCriticalSection(&g_lock);
        wcsncpy(g_ui.reason, g_reason_text, 63);
        g_ui.reason[63] = 0;
        g_ui.why = (int)g_reason_why;
        g_ui.new_method = changed;
        LeaveCriticalSection(&g_lock);
    }
    {
        int ro, rc;
        targets_last_raw(&ro, &rc, NULL);   /* as measured: opened / counting targets of the last round */
        log_line("decision: preset %d (%d/%d) reason=%s%s", p, ro, rc, g_reason_code,
                 score >= g_ntargets ? "" : g_watch.rescans ? ", partial again after a rescan" : "");
    }
    if (score >= g_ntargets && reach_required() == 0) {
        /* 3.0.0: every built-in target is unreachable - the method runs, but
         * nothing can verify it. Its own condition (g_ui.reach_empty is the one
         * source; home: "Doğrulanamıyor"), never told as "active" by a balloon. */
        log_line("decision: preset %d runs unverified (nothing to verify)", p);
        set_state(ST_ACTIVE, L"Doğrulanamıyor", d);
        reach_told(1);   /* no balloon; a later verified "active" is told again */
    } else if (score >= g_ntargets) {
        set_state(ST_ACTIVE, L"Koruma aktif", d);
        notify_state(ST_ACTIVE, L"TurkishDPI aktif", PRESETS[p].name);
    } else {
        set_state(ST_PARTIAL, L"Kısmen aktif", d);
        notify_state(ST_PARTIAL, L"TurkishDPI kısmen çalışıyor",
                     L"Bazı test siteleri açılamadı; en iyi sonuç veren yöntem kullanılıyor.");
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

/* a broken system proxy was switched off this session (UI thread writes, the
 * report reads) */
static volatile LONG g_proxy_repaired;

void app_repair_proxy(void) {
    /* never on a managed network (netkind_allowed): its proxy is the network's */
    if (!((unsigned)g_gate_allowed & NK_ALLOW_PROXY_REPAIR)) {
        log_line("proxy repair: not on this network (managed network state)");
        return;
    }
    if (sys_proxy_repair()) {
        InterlockedExchange(&g_proxy_repaired, 1);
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
    /* Invariant: once g_quitting is set, the cancel signal can never be
     * cleared again. Two independent guards: both are set under g_lock, the
     * lock cancel_reset_if_idle holds while it checks g_quitting and resets
     * (so a reset sees g_quitting, or runs entirely before the signal is
     * set); and the signal is latched (probe_cancel_latch), so no reset from
     * anywhere can clear it afterwards (stress-tested in probe_loop_test). */
    EnterCriticalSection(&g_lock);
    InterlockedExchange(&g_quitting, 1);
    probe_cancel_latch();
    LeaveCriticalSection(&g_lock);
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
    ui_hide_report();                 /* an owned popup: not hidden with its owner */
    if (w && IsWindowVisible(w)) {
        /* app_exit also runs on the controller thread (--selftest): never
         * wait on the UI thread from there */
        if (GetWindowThreadProcessId(w, NULL) == GetCurrentThreadId()) ShowWindow(w, SW_HIDE);
        else ShowWindowAsync(w, SW_HIDE);
    }
}

void app_uninstall(void) {
    /* once: a second "Kaldır" (a message pumped while stopping, a queued
     * click) must not start a second uninstall over the first */
    static LONG once;
    if (InterlockedExchange(&once, 1)) return;
    ui_hide_for_exit();
    log_line("uninstall: window hidden, stopping");
    apply_pending_payment(stop_controller(30000));   /* moot: the ini is removed below */
    /* no stage write may run while the data folder (and its update\
     * subfolder) is deleted below with the handle-based helpers */
    update_shutdown(10000);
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

/* 3.0.0: the site test just popped was cancelled before it began - a
 * CMD_SITE_CANCEL waits in the queue with no other CMD_TESTSITE before it
 * (a cancel after a newer test belongs to that one). Reads the queue only. */
static int site_cancel_queued(void) {
    int r = 0;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < g_cmdq_count && i < CMD_QUEUE; i++) {
        LONG c = g_cmdq[(g_cmdq_head + i) % CMD_QUEUE].cmd;
        if (c == CMD_TESTSITE) break;
        if (c == CMD_SITE_CANCEL) { r = 1; break; }
    }
    LeaveCriticalSection(&g_lock);
    return r;
}

/* ---------- activities, cancellation, tickets (controller side) ---------- */

/* What the controller is doing now; NULL while it waits for work. */
static void set_activity(const char *a) {
    EnterCriticalSection(&g_lock);
    g_activity = a;
    LeaveCriticalSection(&g_lock);
}

/*
 * Clears the cancel signal before the controller starts something - unless
 * a command is still queued (the new activity then gives way at once, as a
 * scan always did when a command was waiting) or we are quitting. Under
 * g_lock together with the queue check, and post_cmd sets the signal under
 * g_lock after queueing: a command can never be queued with the signal
 * cleared after it. stop_controller sets g_quitting and the (latched) signal
 * under g_lock too: once quitting, the signal stays set.
 */
static void cancel_reset_if_idle(void) {
    EnterCriticalSection(&g_lock);
    if (!g_cmdq_count && !g_quitting) probe_cancel_reset();
    LeaveCriticalSection(&g_lock);
}

/* ---------- engine starts (controller side) ---------- */
/*
 * engine_start with its three outcomes (app_int.h), always with g_dns:
 *  ENGINE_START_OK         the filter is active;
 *  ENGINE_START_FAILED     g_engine_err may say why (engine_fatal);
 *  ENGINE_START_CANCELLED  a command or exit came first. No engine runs then
 *                          (engine_start stopped the one that ran). The caller
 *                          ends exactly as when a probe returns CANCELLED at
 *                          that point: nothing recorded, announced or shown as
 *                          an error, no balloon.
 * A failure while quitting is reported as cancelled too: engine_start answers
 * exit before its spawn with a failure, which must not be recorded against
 * the preset on the way out.
 * The cancel event is the probe signal (given to engine_proc.c once at
 * start-up, app_main): set by post_cmd and stop_controller, cleared only by
 * cancel_reset_if_idle - the same rule as for every probe.
 * restore = 1: only exit cancels this start, not a queued command. For the
 * one start that puts back what ran before while a command is known to be
 * waiting (a site test that gave way): the command must find the previous
 * state, not an engine that the cancelled start stopped.
 * While it runs the activity is "engine start" ("engine restore"), so a
 * command that interrupts it logs "served after N ms (interrupted engine
 * start)"; the previous activity is put back afterwards.
 */
static HANDLE g_engine_cancel;   /* probe_cancel_event(), set in app_main */

static int engine_try(int p, int restore) {
    const char *prev;
    int r;
    EnterCriticalSection(&g_lock);
    prev = g_activity;
    g_activity = restore ? "engine restore" : "engine start";
    LeaveCriticalSection(&g_lock);
    if (restore) engine_set_cancel_event(g_quit_event);
    r = engine_start(p, g_dns);
    if (restore) engine_set_cancel_event(g_engine_cancel);
    set_activity(prev);
    if (r != ENGINE_START_OK && (r == ENGINE_START_CANCELLED || g_quitting)) {
        log_line("engine start: preset %d %s, nothing recorded", p,
                 g_quitting ? "abandoned (exit)" : "cancelled by a command");
        return ENGINE_START_CANCELLED;
    }
    return r == ENGINE_START_OK ? ENGINE_START_OK : ENGINE_START_FAILED;
}
#define ENGINE_TRY(p)     engine_try((p), 0)
#define ENGINE_RESTORE(p) engine_try((p), 1)

static const char *cmd_name(LONG c) {
    static const char *const names[] = { "none", "rescan", "select", "auto", "pause", "resume", "testsite",
                                         "autostart", "update", "payment", "conflict_done", "update_check",
                                         "autoupdate", "netgate_run", "report", "pause_for", "site_remove",
                                         "autostart_offered", "site_cancel" };
    return c >= 0 && c < (LONG)(sizeof(names) / sizeof(names[0])) ? names[c] : "unknown";
}

/* Ticket of the entry being handled; 0 once it has been reported done. */
static unsigned g_cur_ticket;
static LONG g_cur_cmd;

/*
 * The popped entry is finished, its visible effects written: tell the UI
 * (g_ui.cmd_done, see app.h). Called at the end of every command's handling,
 * and earlier - before the controller goes on with work of its own, such as
 * finishing a scan the command interrupted - so a toggle does not stay
 * "pending" through a scan it did not ask for. Reports each ticket once.
 */
/*
 * A site test interrupted by a command is repeated after that command
 * (site_retry_*). Until it really ends its ticket is held, and so are the
 * tickets finished meanwhile: cmd_done only ever moves forward and covers
 * every ticket up to its value (app.h), so it cannot pass the held one.
 * When the test ends, cmd_done jumps to the highest of them.
 */
static wchar_t g_site_retry[256];       /* the typed text of the test to repeat */
static wchar_t g_site_retry_show[128];  /* how the result line names it */
static int g_site_retry_on;             /* a test waits to be repeated */
static unsigned g_site_held;            /* its ticket (0: none held) */
static unsigned g_report_after;         /* highest ticket finished meanwhile */
static int g_site_again;                /* the running test is a repetition */

static void ticket_write(unsigned t, const char *name) {
    EnterCriticalSection(&g_lock);
    g_ui.cmd_done = t;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
    log_line("cmd: %s ticket %u done", name, t);
}

static void cmd_report_done(void) {
    unsigned t = g_cur_ticket;
    if (!t) return;
    g_cur_ticket = 0;
    if (g_site_held) {
        g_report_after = t;
        log_line("cmd: %s ticket %u finished, reported with the site test's ticket %u", cmd_name(g_cur_cmd), t,
                 g_site_held);
        return;
    }
    ticket_write(t, cmd_name(g_cur_cmd));
}

/* The held site test has ended (done, or not repeated): report it and every
 * ticket finished meanwhile. */
static void site_release(void) {
    unsigned t = g_report_after ? g_report_after : g_site_held;
    if (!g_site_held) return;
    log_line("cmd: testsite ticket %u ended", g_site_held);
    g_site_held = g_report_after = 0;
    ticket_write(t, "testsite (with the tickets after it)");
}

static LONG cmd_pop(LONG *arg) {
    LONG c = CMD_NONE;
    unsigned t = 0;
    DWORD posted = 0, now = GetTickCount();
    const char *act = NULL;
    EnterCriticalSection(&g_lock);
    if (g_cmdq_count) {
        c = g_cmdq[g_cmdq_head].cmd;
        *arg = g_cmdq[g_cmdq_head].arg;
        t = g_cmdq[g_cmdq_head].ticket;
        posted = g_cmdq[g_cmdq_head].posted;
        act = g_cmdq[g_cmdq_head].activity;
        g_cmdq_head = (g_cmdq_head + 1) % CMD_QUEUE;
        g_cmdq_count--;
    }
    LeaveCriticalSection(&g_lock);
    g_cur_ticket = t;
    g_cur_cmd = c;
    /* logged outside g_lock (file I/O) */
    if (c != CMD_NONE && act)
        log_line("cmd: %s served after %lu ms (interrupted %s)", cmd_name(c), now - posted, act);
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
    int link;                     /* a control site opened in that round */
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
 * check without it. keep: the preset about to be started (-1: none given):
 * when exactly that preset already runs, a failed check is repeated once
 * with the engine kept, so a control-site hiccup does not stop a healthy
 * engine the user just re-selected.
 * Returns 1, 0 (offline) or CANCELLED (a command or exit came: nothing was
 * concluded; the caller gives way, see scan_interrupted).
 */
/* A network change seen by the controller loop and not yet handled (the
 * address-change event is consumed when it is seen). Controller only. */
static int g_net_pending, g_net_wake;

/* The pending network change has been handled (identified, and the link
 * looked at or the managed state re-checked): both flags go together, so a
 * later ordinary change is never explained as a wake (WHY_WAKE). */
static void net_handled(void) {
    g_net_pending = 0;
    g_net_wake = 0;
}

static void gate_identify(void);

/* smart_network_changed with its log lines: how the network was identified
 * when that changed, and how many old network sections the learning pruned. */
static void network_identify(void) {
    static char last_src[16];
    static wchar_t last_id[80];
    static int first = 1;
    const char *src;
    const wchar_t *id;
    int changed;
    smart_network_changed();
    src = smart_network_source();
    id = smart_network_id();
    changed = first || strcmp(src, last_src) != 0 || wcscmp(id, last_id) != 0;
    if (changed) {
        log_line("network: id source=%s", src);
        if (smart_pruned() > 0)   /* pruning runs on the first call and on a new network */
            log_line("learning: removed %d old network section(s)", smart_pruned());
        strncpy(last_src, src, sizeof(last_src) - 1);
        last_src[sizeof(last_src) - 1] = 0;
        wcsncpy(last_id, id, 79);
        last_id[79] = 0;
    }
    first = 0;
    gate_identify();
}

/* ---------- network kind: runs, confirmation, the managed state ---------- */

/* GetBestRoute2 toward a public IPv6 address; its error code (no traffic). */
static DWORD route_v6(void) {
    static const unsigned char google6[16] = { 0x20, 0x01, 0x48, 0x60, 0x48, 0x60, 0, 0,
                                               0, 0, 0, 0, 0, 0, 0x88, 0x88 };
    MIB_IPFORWARD_ROW2 route;
    SOCKADDR_INET dst, src;
    ZeroMemory(&route, sizeof(route));
    ZeroMemory(&dst, sizeof(dst));
    ZeroMemory(&src, sizeof(src));
    dst.Ipv6.sin6_family = AF_INET6;
    memcpy(&dst.Ipv6.sin6_addr, google6, 16);
    return GetBestRoute2(NULL, 0, NULL, &dst, 0, &route, &src);
}

/*
 * Is there a route out at all? GetBestRoute2 to a public address (IPv4, else
 * IPv6), the same look-up the network id uses (smart.c): no traffic, no new
 * import. 0 = Windows has no usable connection (no adapter up / no default
 * route): offline at once, nothing a probe could tell.
 */
static int route_up(void) {
    MIB_IPFORWARD_ROW2 route;
    SOCKADDR_INET dst, src;
    ZeroMemory(&route, sizeof(route));
    ZeroMemory(&dst, sizeof(dst));
    ZeroMemory(&src, sizeof(src));
    dst.Ipv4.sin_family = AF_INET;
    dst.Ipv4.sin_addr.s_addr = htonl(0x08080808);
    if (GetBestRoute2(NULL, 0, NULL, &dst, 0, &route, &src) == NO_ERROR) return 1;
    return route_v6() == NO_ERROR;
}

/* For the diagnostic report: does Windows have a route to a public IPv6
 * address? The same local route look-up (nothing is sent, nothing waits).
 * REPORT_TRI_*: yes, no (no route / unreachable), unknown (any other error,
 * e.g. the IPv6 stack is off or the call is unavailable). */
static int ipv6_route_tri(void) {
    DWORD r = route_v6();
    if (r == NO_ERROR) return REPORT_TRI_YES;
    if (r == ERROR_NETWORK_UNREACHABLE || r == ERROR_HOST_UNREACHABLE || r == ERROR_NOT_FOUND)
        return REPORT_TRI_NO;
    return REPORT_TRI_UNKNOWN;
}

/* The user SID of a process token, copied into buf (TOKEN_USER). */
static PSID token_user(HANDLE tok, BYTE *buf, DWORD cap) {
    DWORD len = 0;
    if (!GetTokenInformation(tok, TokenUser, buf, cap, &len)) return NULL;
    return ((TOKEN_USER *)(void *)buf)->User.Sid;
}

/*
 * Is this (elevated) process's user the interactive shell's user? Under
 * over-the-shoulder elevation the elevated process runs as the ADMIN
 * account and its HKCU (where the probe reads the proxy settings) is not
 * the logged-in user's. Method: the token user of the process that owns the
 * shell window (GetShellWindow) compared with ours (EqualSid). 1 the same,
 * 0 different, -1 not provable (no shell window - e.g. at logon before
 * Explorer is up -, the shell process or its token cannot be opened, which
 * is the normal case for another user's Explorer). Anything but 1 makes the
 * proxy facts absent (netgate_scrub_proxy): MANAGED_PROXY cannot fire.
 */
static int shell_user_same(void) {
    BYTE a[256], b[256];
    HWND sh = GetShellWindow();
    DWORD pid = 0;
    HANDLE p, t;
    PSID sa, sb;
    int r = -1;
    if (!sh || !GetWindowThreadProcessId(sh, &pid) || !pid) return -1;
    p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return -1;
    if (!OpenProcessToken(p, TOKEN_QUERY, &t)) { CloseHandle(p); return -1; }
    CloseHandle(p);
    sa = token_user(t, a, sizeof(a));
    CloseHandle(t);
    if (!sa || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return -1;
    sb = token_user(t, b, sizeof(b));
    CloseHandle(t);
    if (sb) r = EqualSid(sa, sb) ? 1 : 0;
    return r;
}

/* [net_<id>] mo=1: the user chose "Yine de çalıştır" on this network. The
 * section's other keys belong to smart.c (it keeps keys it does not know,
 * learn_section_merge) and to this file (bt, b0..b7). */
#define NETGATE_OVERRIDE_KEY L"mo"

static int gate_override_stored(void) {
    wchar_t sec[80];
    swprintf(sec, 80, L"net_%ls", smart_network_id());
    return GetPrivateProfileIntW(sec, NETGATE_OVERRIDE_KEY, 0, g_ini) == 1;
}

/* After every identification: the gate belongs to this network (a new id
 * resets it), with this network's stored override. */
/* Is the network id this network's own (gateway MAC / interface), not one
 * that many networks share ("unknown", a gateway address)? */
static int gate_id_own(void) {
    const char *s = smart_network_source();
    return !strcmp(s, "mac") || !strcmp(s, "iface");
}

/* The user's override on this network ("Yine de çalıştır", or a method
 * chosen by hand while managed): always in memory (netgate_override); in the
 * ini only when persist and the id is the network's own - a shared id would
 * carry it to other networks. Logs the code. */
static void gate_user_override(int persist, const char *code) {
    netgate_override(&g_gate);
    gate_sync();
    if (persist && gate_id_own()) {
        wchar_t sec[80];
        swprintf(sec, 80, L"net_%ls", smart_network_id());
        if (WritePrivateProfileStringW(sec, NETGATE_OVERRIDE_KEY, L"1", g_ini)) {
            log_line("netkind: user override on this network, saved (code %s)", code);
            return;
        }
        log_line("netkind: user override on this network, in memory only: save failed, error %lu (code %s)",
                 (unsigned long)GetLastError(), code);
        return;
    }
    log_line("netkind: user override on this network, in memory only (code %s%s)", code,
             persist ? ", shared_net_id" : "");
}

static void gate_identify(void) {
    int was = g_gate.phase != NG_IDLE || g_gate.note != NET_UNKNOWN;
    if (!netgate_net(&g_gate, smart_network_id(), gate_override_stored())) {
        if (was) log_line("netkind: another network, the previous network's verdict is dropped");
        g_h1_fail_net[0] = 0;          /* another network id: H1 is tried again */
        g_nk_last.valid = 0;           /* the report's facts were the other network's */
    }
    gate_sync();
}

/* The control sites of a network-kind run: exactly the app's two built-in
 * ones plus PROBE_NETKIND_EXTRA_CTL - three operators with different issuing
 * CAs (Google Trust Services, Microsoft, Apple; checked 2026-12-06), as the
 * interception rule needs NETKIND_MIN_CTL_INTERCEPT (3). Never the user's
 * sites, never the ini's Control= list (it may name fewer or related sites;
 * with fewer than 3 only the captive / clock / proxy rules could work). */
static const wchar_t *const NETKIND_CTL[] = { L"www.google.com", L"www.microsoft.com", PROBE_NETKIND_EXTRA_CTL };
#define NETKIND_NCTL ((int)(sizeof(NETKIND_CTL) / sizeof(NETKIND_CTL[0])))

/* One run: facts, verdict, gate. Returns the netgate_act_t, or CANCELLED (no
 * verdict, nothing recorded or changed). Logs codes only. */
static int netkind_run(const char *src, int confirming) {
    netkind_facts_t f;
    netkind_t k;
    unsigned hint;
    int same, nok;
    netgate_act_t a;
    ev_line_t e;
    char blk[8][16];
    /* this network's block pages only; none known: bogus addresses alone mark
     * a control site poisoned, as on a first run */
    int nblk = block_ips_get(blk, NULL);
    if (probe_collect_netkind(NETKIND_CTL, NETKIND_NCTL, (const char (*)[16])blk, nblk, 5000, &f) == CANCELLED) {
        log_line("netkind: run interrupted (%s), no verdict", src);
        return CANCELLED;
    }
    same = shell_user_same();
    netgate_scrub_proxy(&f, same);
    k = netkind_classify(&f);
    hint = netkind_hint(&f);
    nok = netgate_ok_count(&f);
    a = netgate_result(&g_gate, k, nok, confirming);
    /* S5: at most one confirmation stop of a running engine per network per
     * NETGATE_CONFIRM_GAP_MS after a completed one (netgate.h) */
    if (!confirming) a = netgate_gap(&g_gate, a, engine_pid() != 0, GetTickCount64());
    if (confirming) netgate_confirmed(&g_gate, a, (int)k, GetTickCount64());
    gate_sync();
    g_nk_last.f = f;                 /* the report's copy (no names in it, only facts) */
    g_nk_last.kind = (int)k;
    g_nk_last.hint = hint;
    g_nk_last.valid = 1;
    log_line("netkind: run %d (%s%s) verdict %s, hints 0x%x, control %d/%d, action %s", g_gate.run, src,
             confirming ? ", confirmation" : "", netkind_code(k), hint, nok, f.nctl, netgate_act_code(a));
    ev_begin(&e, "netkind");
    ev_str(&e, "src", src);
    ev_int(&e, "run", g_gate.run);
    ev_str(&e, "v", netkind_code(k));
    {
        char h[16];
        snprintf(h, sizeof(h), "%x", hint);
        ev_str(&e, "hint", h);
    }
    ev_frac(&e, "ok", nok, f.nctl);
    ev_str(&e, "act", netgate_act_code(a));
    ev_int(&e, "same_user", same);
    log_line("%s", ev_end(&e));
    if (a == NG_ACT_DEFERRED)
        log_line("netkind: first %s verdict within %u min of the last confirmation: noted, the engine keeps running",
                 netkind_code(k), (unsigned)(NETGATE_CONFIRM_GAP_MS / 60000u));
    return (int)a;
}

/* NG_ACT_CONFIRM: the engine is stopped (so it cannot be the cause), the
 * watchdog's re-check wait passes (a command, exit or network change ends
 * it: the pending verdict is dropped), then the confirmation run. Returns its
 * action, or CANCELLED. */
static int netkind_confirm(const char *src) {
    HANDLE w[4];
    DWORD r;
    int a;
    /* the window must not say "active" while the engine is stopped for the
     * confirmation (a site test restores its previous state on every exit) */
    if (g_running_preset >= 0) set_state(ST_SCANNING, L"Ağ denetleniyor…", L"");
    engine_stop();
    log_line("netkind: first %s verdict, confirming in %u s with the engine stopped", netkind_code((netkind_t)g_gate.kind),
             NETGATE_CONFIRM_WAIT_MS / 1000u);
    w[0] = g_quit_event;
    w[1] = g_cmd_event;
    w[2] = g_net_event;      /* manual-reset: left set for the controller loop */
    w[3] = g_resume_event;   /* auto-reset: given back below (as network_change_pending) */
    r = cmd_pending() ? WAIT_OBJECT_0 + 1 : WaitForMultipleObjects(4, w, FALSE, NETGATE_CONFIRM_WAIT_MS);
    if (r == WAIT_OBJECT_0 + 1) SetEvent(g_cmd_event);      /* auto-reset: give it back */
    if (r == WAIT_OBJECT_0 + 3) SetEvent(g_resume_event);   /* the same */
    if (r != WAIT_TIMEOUT || g_quitting) {
        netgate_cancel(&g_gate);
        gate_sync();
        log_line("netkind: confirmation cancelled (%s), nothing changed",
                 r == WAIT_OBJECT_0 + 2 ? "network change" : r == WAIT_OBJECT_0 + 3 ? "resume from sleep"
                 : g_quitting ? "exit" : "command");
        return CANCELLED;
    }
    a = netkind_run(src, 1);
    if (a == CANCELLED) {
        netgate_cancel(&g_gate);
        gate_sync();
    }
    return a;
}

#define MANAGED_STATUS L"Bu ağda kapalı"
#define MANAGED_DETAIL L"Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir."

/* The managed state is (still) in force: nothing runs, nothing is started
 * or recorded until it is left (netgate.h) or the user overrides it. */
static void managed_show(void) {
    engine_stop();
    g_fast_preset = -1;              /* no deferred DNS switch on this network */
    g_deferred &= ~DEF_DNS;
    set_state(ST_MANAGED, MANAGED_STATUS, MANAGED_DETAIL);
    if (wcscmp(g_gate_balloon_net, g_gate.net) != 0) {   /* once per network */
        notify_state(ST_MANAGED, L"TurkishDPI bu ağda kapalı",
                     L"Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir. Bu karar yanlışsa: Yine de çalıştır.");
        wcsncpy(g_gate_balloon_net, g_gate.net, NETGATE_NET_LEN - 1);
        g_gate_balloon_net[NETGATE_NET_LEN - 1] = 0;
    }
}

#define OFFLINE_STATUS L"İnternet bağlantısı yok"
#define OFFLINE_DETAIL L"Bağlantı gelince otomatik başlayacak"

static void offline_show(void) {
    if (g_offline_note == NOTE_CAPTIVE)
        set_state(ST_OFFLINE, L"Ağa giriş gerekiyor", L"Ağın giriş sayfasını açın; ardından otomatik başlayacak");
    else if (g_offline_note == NOTE_CLOCK)
        set_state(ST_OFFLINE, L"Bilgisayarın saati yanlış olabilir",
                  L"Saati düzeltin; bağlantı gelince otomatik başlayacak");
    else
        set_state(ST_OFFLINE, OFFLINE_STATUS, OFFLINE_DETAIL);
}

/* Acts on a gate action in a context where nothing runs (offline shown, or
 * the managed state's re-check). 1 = a normal start may follow (LEAVE), 0 =
 * the state shown stands. */
static int gate_apply(int a) {
    switch (a) {
    case NG_ACT_ENTER:
    case NG_ACT_STAY:
        if (a == NG_ACT_ENTER) log_line("netkind: managed state entered (%s, two agreeing runs)",
                                        netkind_code((netkind_t)g_gate.kind));
        managed_show();
        return 0;
    case NG_ACT_LEAVE:
        log_line("netkind: managed state left, a normal start follows");
        return 1;
    case NG_ACT_LEAVE_OFFLINE:
        log_line("netkind: managed state left, waiting for the connection");
        engine_stop();
        offline_show();
        return 0;
    case NG_ACT_NOTE:
        engine_stop();       /* allowed, but nothing works behind a portal or with a wrong clock */
        offline_show();
        return 0;
    default:                 /* nothing visible changes; an offline state's note may have */
        if (g_ui.kind == ST_OFFLINE) offline_show();
        return 0;
    }
}

/* After a confirmed control-site failure, offline already shown (the
 * "offline" verdict comes as fast as in 2.1.0; the diagnosis follows): what
 * kind of network is this? Not without a route (nothing to learn). */
static void gate_after_failure(const char *src) {
    int a;
    if (g_quitting || !route_up()) return;
    a = netkind_run(src, 0);
    if (a == NG_ACT_CONFIRM) a = netkind_confirm(src);
    if (a != CANCELLED) gate_apply(a);
}

/* The managed state's re-check (timer, network event, a start, a command):
 * the engine stays stopped. 1 the state was left (a normal start follows),
 * 0 held (the state shown), CANCELLED (the state stays as it was). */
static int managed_recheck(const char *src) {
    int a;
    engine_stop();
    a = netkind_run(src, 0);
    if (a == CANCELLED) return CANCELLED;
    return gate_apply(a);
}

/* The link is down: offline (polled every 30 s), nothing recorded, then the
 * network-kind diagnosis. */
static void link_down_offline(const char *src) {
    offline_show();
    log_line("control sites unreachable, waiting for network");
    gate_after_failure(src);
}

/*
 * The part of every start that needs no traffic: the network (identity,
 * block pages, the gate), the rest of the system. Returns 1 go on, 0 held
 * (the managed state is in force and was confirmed by a re-check: shown),
 * CANCELLED.
 */
static int prelude_head(void) {
    probe_flush_dns_cache();
    network_identify();
    if (g_dns_hybrid) load_block_ips();   /* this network's, not the last one's */
    EnterCriticalSection(&g_lock);
    g_ui.scan_pos = g_ui.scan_total = 0;  /* no stale "k/N" of an earlier scan */
    LeaveCriticalSection(&g_lock);
    system_checks();
    if (netgate_managed(&g_gate)) {
        int r = managed_recheck("recheck");
        if (r == CANCELLED) return CANCELLED;
        net_handled();                    /* looked at */
        if (!r) return 0;
        set_reason(WHY_NETGATE_LEFT);
    }
    return 1;
}

/* The link part of the prelude (see start_prelude_keep). */
static int prelude_link(int keep) {
    int c;
    c = control_ok();
    if (c == 0 && keep >= 0 && keep == g_running_preset && engine_alive()) {
        log_line("control sites failed with preset %d running: checked again before stopping it", keep);
        c = control_check(1);
    }
    if (c == CANCELLED) return CANCELLED;
    if (!c) {
        int had_engine = g_running_preset >= 0;
        engine_stop();   /* never blame the link for what the engine broke */
        if (had_engine) {
            c = control_ok();               /* a new probe: the engine is gone */
            if (c == CANCELLED) return CANCELLED;
        }
        if (!c) {
            net_handled();                  /* this network was just looked at */
            link_down_offline("prelude");   /* offline, then the network-kind diagnosis */
            return 0;
        }
    }
    net_handled();                          /* identified and the link checked: handled */
    return 1;
}

static int start_prelude_keep(int keep) {
    int r = prelude_head();
    return r == 1 ? prelude_link(keep) : r;
}

static int start_prelude(void) {
    return start_prelude_keep(-1);
}

/*
 * A command or exit came while a start was running (its probes were
 * cancelled): end exactly as a scan that gives way between two trials, so
 * the command replaces it or finish_interrupted_scan finishes it. Nothing of
 * the cancelled round was recorded. fast_trigger >= 0: it was a fast start
 * (finished as one), else a scan or manual start.
 */
static void scan_interrupted(const char *where, int fast_trigger) {
    if (g_yield_net && !cmd_pending()) {   /* ctl_scan_go: YIELD_NET (net_must_yield) */
        g_net_yields++;                    /* toward the bound (ctl_net_bounded) */
        log_line("scan: ended for a change to another network (%s, yield %d); the change starts again", where,
                 g_net_yields);
    } else {
        log_line("scan: interrupted by a command (%s)", where);
    }
    g_yield_net = 0;
    g_abort_seq = g_in_scan || g_scan_cont;   /* home: finishing it continues the sequence */
    g_abort_why = fast_trigger;
    InterlockedExchange(&g_scan_aborted, fast_trigger >= 0 ? SCAN_ABORT_FAST : SCAN_ABORT_FULL);
}

/* The same for the restart of one decided preset p (a setting changed, the
 * deferred DNS switch, a scan's winner, the restore after a site test): the
 * engine is stopped or unverified, and finishing it means starting p again
 * and checking it (restart_redo), not a whole new scan. pb: the partial
 * score the restart started from (startplan_settle's partial_before, 0
 * none), kept with the preset - by the time restart_redo runs the window
 * says "restarting", so it could not be read again. */
static int g_abort_pb;
static void scan_interrupted_restart_pb(const char *where, int p, int pb) {
    log_line("scan: interrupted by a command (%s, preset %d)", where, p);
    g_abort_seq = g_in_scan || g_scan_cont;   /* a scan's winner: its restart is the scan's decision */
    g_abort_preset = p;
    g_abort_pb = pb;
    InterlockedExchange(&g_scan_aborted, SCAN_ABORT_RESTART);
}

static void scan_interrupted_restart(const char *where, int p) {
    scan_interrupted_restart_pb(where, p, 0);
}

/* Before the restart of a preset that runs and was announced: the window
 * must not keep saying "active" while engine_start has stopped the engine
 * (a cancelled start leaves none running until the queued command finishes
 * it). */
static void show_restarting(int p) {
    set_state_x(ST_SCANNING, PH_RESTART, 0, L"Yeniden başlatılıyor…", PRESETS[p].name);
}

static void scan_walk(int carry_valid);

/* A method's result may go into this network's statistics (ctl_may_record):
 * its kind allows learning, something is to verify, no change to another
 * network is pending (the same id is the same data) and the walk did not go
 * on past the bound. */
static int may_record(void) {
    return ctl_may_record(((unsigned)g_gate_allowed & NK_ALLOW_LEARN) != 0, reach_required(), net_class(),
                          g_walk_norec);
}

/* ctl_scan_go: 1 the start goes on; 0 it was ended as an interrupted scan
 * (a queued command or a change to another network comes first; a change
 * that keeps the id goes on, and so does one past the bound). */
static int scan_go(const char *where, int fast_trigger) {
    if (cmd_pending()) {
        scan_interrupted(where, fast_trigger);
        return 0;
    }
    if (!net_must_yield(net_class())) return 1;
    scan_interrupted(where, fast_trigger);
    return 0;
}

/* The same for a decision about to be announced: only a change to another
 * network ends it (a command waits until the decision is in force, as
 * before). 1 go on. */
static int net_go(const char *where, int fast_trigger) {
    if (!net_must_yield(net_class())) return 1;
    scan_interrupted(where, fast_trigger);
    return 0;
}

/*
 * A trial (or the check of a started preset) opened no built-in target: is
 * that the preset or the link? The control sites with the engine, and when
 * they fail too, again without it (ctl_zero_trial). Returns 1 the link works
 * (the failure is the preset's; the engine may have been stopped to find
 * out), 0 the link is down - the state is "offline" (polled every 30 s), the
 * engine stopped and nothing is to be recorded - or CANCELLED.
 */
static int trial_link_ok(void) {
    int on, off = -1;
    ctl_trial_t v;
    on = control_check(1);
    if (on == CANCELLED) return CANCELLED;
    v = ctl_zero_trial(on, off);
    if (v == CTL_TRIAL_CHECK_OFF) {
        engine_stop();
        off = control_check(1);
        if (off == CANCELLED) return CANCELLED;
        v = ctl_zero_trial(on, off);
    }
    if (v == CTL_TRIAL_LINK_DOWN) {
        log_line("trial: no target and no control site opened, with or without the engine: link down, "
                 "nothing recorded");
        engine_stop();
        link_down_offline("trial");
        return 0;
    }
    if (off > 0) log_line("trial: control sites open only without the engine: the preset broke every connection");
    return 1;
}

/*
 * What the check of one started preset p found (score s) may announce, by
 * the one rule startplan_settle: a zero score asks about the link first
 * (trial_link_ok) and is never announced as partial; no link: offline (shown
 * by the check, nothing recorded); a partial score is kept by the scan's own
 * best partial decision (scan = 1), in manual mode, and when a restart puts
 * back what ran in partial mode on this network at the same or a better
 * score (pb = partial_before: partial mode only rescans if it gets worse).
 * Otherwise a restart runs the full scan here (in manual mode: the user's
 * preset is re-checked), as restart_checked always did. Returns 0 only for
 * scan = 1 when its no-winner path must follow; 1 when settled (announced,
 * offline, a full scan run, or interrupted - scan_interrupted_restart,
 * where).
 *
 * Manual mode at score 0 with the link working (K4-G): FALLBACK re-checks the
 * user's preset through manual_start, which runs it and announces it at its
 * score - "Kısmen çalışıyor" even at 0. Kept on purpose as the least
 * surprising choice: the user picked that preset and it stays running (it
 * may help sites outside the test list); the window has no state of its own
 * for "the method you chose opens none of the test sites" (the error states
 * would stop the engine or offer a retry that changes nothing), and adding
 * one is UI work. Automatic mode never announces 0 (startplan_settle).
 */
static void auto_scan(void);

/* startplan_settle's partial_before: the score of the partial state shown
 * (kind, score) when it belongs to the network identified now, else 0. */
static int partial_before(int kind, int score) {
    if (kind != ST_PARTIAL || score <= 0) return 0;
    if (wcsncmp(g_watch.net, smart_network_id(), CTL_NET_LEN - 1) != 0) return 0;   /* another network's */
    return score;
}

static int settle_check(int p, int s, int scan, int pb, const char *where) {
    int link = -1;
    for (;;) {
        switch (startplan_settle(s, g_ntargets, scan || !g_auto, pb, link)) {
        case SETTLE_ANNOUNCE:
            if (scan) g_scan_announce = 1;   /* the scan's own decision (home's codes) */
            else if (g_auto && s < g_ntargets)
                log_line("restart: preset %d opened %d/%d, partial mode was %d/%d: not worse, kept (no full scan)", p,
                         s, g_ntargets, pb, g_ntargets);
            if (!scan && g_auto && pb > 0 && s == pb) {
                /* the same partial state again: its age, streak and rescan
                 * count go on (a site check or a toggle must not postpone
                 * the stale rescan); a better score starts them anew */
                ctl_watch_t keep = g_watch;
                ULONGLONG since = g_partial_since;
                announce(p, s);
                if (g_ui.kind == ST_PARTIAL) {
                    g_watch = keep;
                    g_partial_since = since;
                }
                return 1;
            }
            announce(p, s);
            return 1;
        case SETTLE_CHECK_LINK:
            link = trial_link_ok();
            if (link == CANCELLED) {
                scan_interrupted_restart_pb(where, p, scan ? 0 : pb);
                return 1;
            }
            continue;
        case SETTLE_OFFLINE:
            return 1;
        default:
            log_line("%s: preset %d opened %d/%d at its check (code settle_fallback), %s", scan ? "scan" : "restart", p,
                     s, g_ntargets, scan ? "no-winner path" : "full scan");
            if (scan) return 0;
            auto_scan();
            return 1;
        }
    }
}

/* Records a trial's result unless it is the failure the watchdog has just
 * recorded for that preset (ctl_trial_record). */
static int may_record(void);
static int trial_record(int p, int ok, int ms) {
    int rec = 0;
    if (!((unsigned)g_gate_allowed & NK_ALLOW_LEARN))
        log_line("preset %d: not recorded (this network's kind allows no learning)", p);
    else if (reach_required() == 0)   /* 3.0.0: every built-in target unreachable */
        log_line("preset %d: not recorded (nothing to verify)", p);
    else if (!may_record())           /* the previous network's section */
        log_line("preset %d: not recorded (a network change is pending)", p);
    else if (ctl_trial_record(ok, p, g_wd_failed)) { smart_record(p, ok, ms); rec = 1; }
    else log_line("preset %d: failure already recorded by the watchdog, not counted twice", p);
    if (p == g_wd_failed) g_wd_failed = -1;   /* once */
    return rec;
}

/* The per-target part of an EV line from the last probe round (round_keep). */
static void ev_round(ev_line_t *e) {
    int r[PROBE_MAX_HOSTS];
    for (int i = 0; i < g_rnd_n; i++) r[i] = g_rnd_ok[i];
    ev_ints(e, "r", r, g_rnd_n);
    ev_ints(e, "ms", g_rnd_ms, g_rnd_n);
}

/* EV type=trial (format: app.h). */
static void ev_trial(int p, int score, int ms, int link, int rec) {
    ev_line_t e;
    int ro, rc;
    targets_last_raw(&ro, &rc, NULL);   /* sc: as measured, opened / counting - never the adjusted score */
    (void)score;
    ev_begin(&e, "trial");
    ev_str(&e, "why", g_reason_code);
    ev_int(&e, "m", p);
    ev_frac(&e, "sc", ro, rc);
    ev_round(&e);
    ev_int(&e, "avg", ms);
    ev_int(&e, "ctl", link);
    ev_int(&e, "rec", rec);
    log_line("%s", ev_end(&e));
}

/* ---------- "the provider changed its method" (3.0.0, plan 2.5 item 4) ---------- */
/*
 * One scan's evidence (ctl_method_changed): the built-in targets that count
 * and did not open in the trial of the method that stopped working (failed),
 * their diagnosis while that method's engine ran (diag: ctl_diag_name_based,
 * -1 not known), and another method that opened every counting target
 * (other, its opened targets in open). done: decided in this scan.
 */
typedef struct {
    unsigned failed, open;
    int other, diag, done, nd, d[REACH_MAX], fi[REACH_MAX];
    ctl_diag_t dd[REACH_MAX];
} method_ev_t;

/*
 * The diagnosis of the failed targets (ctl_diag_t): ONE deadline for all of
 * it (CTL_DIAG_DEADLINE_MS). Per target, at once: the facts (probe_collect_facts
 * with MDIAG_TRY_MS, its HTTPS attempt starting at once) and a second HTTPS
 * attempt that starts CTL_DIAG_GAP_MS later; plus one HTTPS request to the
 * control site. The jobs are on the heap and reference counted (like
 * sysdns_job_t): a job still running at the deadline is abandoned and frees
 * itself; its result is never read (unknown = no reduction). The two HTTPS
 * attempts' real starts are taken with QueryPerformanceCounter (gap_ms).
 */
#define MDIAG_TRY_MS 1800u

static LONGLONG mdiag_qpc(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

/* ms from a to b (QueryPerformanceCounter values), 0 when b is not later */
static int mdiag_ms(LONGLONG a, LONGLONG b) {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return b > a && f.QuadPart > 0 ? (int)((b - a) * 1000 / f.QuadPart) : 0;
}
enum { MDIAG_FACTS, MDIAG_RETRY, MDIAG_CONTROL };

typedef struct {
    volatile LONG refs;
    int kind;                            /* MDIAG_* */
    wchar_t host[REACH_HOST_CAP];
    char clean[16];
    unsigned short port;
    char block[8][16];
    int nblock;
    LONGLONG t0, start;                  /* the diagnosis' start, this HTTPS attempt's real start (QPC) */
    diag_facts_t f;                      /* MDIAG_FACTS */
    int r, fail;                         /* result; diag_https_t of an HTTPS-only job */
} mdiag_job_t;

static void mdiag_release(mdiag_job_t *j) {
    if (InterlockedDecrement(&j->refs) == 0) HeapFree(GetProcessHeap(), 0, j);
}

static DWORD WINAPI mdiag_thread(LPVOID arg) {
    mdiag_job_t *j = (mdiag_job_t *)arg;
    switch (j->kind) {
    case MDIAG_FACTS:
        j->start = mdiag_qpc();              /* probe_collect_facts starts its HTTPS request first */
        j->r = probe_collect_facts(j->host, j->clean, j->port, (const char (*)[16])j->block, j->nblock,
                                   MDIAG_TRY_MS, &j->f);
        break;
    case MDIAG_RETRY: {
        HANDLE c = probe_cancel_event();
        int left, rounds = 0;
        /* not before CTL_DIAG_GAP_MS after the diagnosis' start (QPC, so no
         * timer tick makes it early); the wait may end a little late. At most
         * 4 rounds: a counter that does not move (frequency 0) cannot make
         * the wait repeat for ever */
        while ((left = CTL_DIAG_GAP_MS - mdiag_ms(j->t0, mdiag_qpc())) > 0 && rounds++ < 4) {
            if (c) {
                if (WaitForSingleObject(c, (DWORD)left) == WAIT_OBJECT_0) { j->r = CANCELLED; break; }
            } else {
                Sleep((DWORD)left);
            }
        }
        if (j->r == CANCELLED) break;
        j->start = mdiag_qpc();
        j->r = probe_https_class(j->host, MDIAG_TRY_MS, &j->fail);
        break;
    }
    default:
        j->start = mdiag_qpc();
        j->r = probe_https_class(j->host, CTL_DIAG_DEADLINE_MS - 1000, &j->fail);
        break;
    }
    mdiag_release(j);
    return 0;
}

static mdiag_job_t *mdiag_new(int kind, const wchar_t *host, LONGLONG t0, const char (*blk)[16], int nblk) {
    mdiag_job_t *j = (mdiag_job_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(mdiag_job_t));
    if (!j) return NULL;
    j->refs = 2;                         /* the thread's and the controller's */
    j->kind = kind;
    j->r = -1;
    wcsncpy(j->host, host, REACH_HOST_CAP - 1);
    snprintf(j->clean, sizeof(j->clean), "%s", DNS_SERVERS[g_dns].v4);
    j->port = DNS_SERVERS[g_dns].port;
    j->nblock = nblk < 0 ? 0 : nblk > 8 ? 8 : nblk;
    memcpy(j->block, blk, sizeof(j->block));
    j->t0 = t0;
    return j;
}

/* Diagnoses the failed targets. ctl_diag_name_based's value (-1 also for the
 * deadline and a pending network change), or CANCELLED (a command or exit). */
static int method_diag(method_ev_t *m) {
    mdiag_job_t *job[2 * REACH_MAX + 1];
    HANDLE th[2 * REACH_MAX + 1];
    int nj = 0, nt = 0, n = 0, done = 0, cancelled = 0, netchg = 0, netsame = 0, failed = 0;
    ULONGLONG deadline = GetTickCount64() + CTL_DIAG_DEADLINE_MS;
    LONGLONG t0 = mdiag_qpc();
    char blk[8][16];
    int known, nblk = block_ips_get(blk, &known);
    if (!g_dns_hybrid) known = 1;   /* see below: "known, empty" with hybrid off */
    if (!known) {
        /* hybrid DNS on and this network's block pages are not known: a
         * forged answer cannot be told from a real one, so no verdict can say
         * "name-based" or "not": unknown, nothing reduced. With hybrid off
         * learning never runs, and the engine sends every query to the clean
         * resolver, so the list counts as known (empty if nothing was ever
         * learned here): the non-DNS verdicts stay valid and an empty list
         * can only make the poisoning branch miss. */
        for (int i = 0; i < g_ntargets && i < REACH_MAX; i++) {
            if (!(m->failed & (1u << i))) continue;
            memset(&m->dd[n], 0, sizeof(m->dd[n]));
            m->dd[n].verdict = -1;
            m->d[n] = -1;
            m->fi[n++] = i;
        }
        m->nd = n;
        log_line("scan: diagnosis skipped, this network's block pages are not known (nothing reduced)");
        return -1;
    }
    for (int i = 0; i < g_ntargets && i < REACH_MAX; i++) {
        if (!(m->failed & (1u << i))) continue;
        m->fi[n++] = i;
        job[nj++] = mdiag_new(MDIAG_FACTS, g_targets[i], t0, (const char (*)[16])blk, nblk);
        job[nj++] = mdiag_new(MDIAG_RETRY, g_targets[i], t0, (const char (*)[16])blk, nblk);
    }
    job[nj++] = g_ncontrol > 0 ? mdiag_new(MDIAG_CONTROL, g_control[0], t0, (const char (*)[16])blk, nblk) : NULL;
    for (int k = 0; k < nj; k++) {
        HANDLE h = NULL;
        if (job[k]) {
            h = CreateThread(NULL, 64 * 1024, mdiag_thread, job[k], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
            if (!h) mdiag_release(job[k]);  /* the thread's reference: its result stays unknown (r = -1) */
        }
        if (h) th[nt++] = h;
    }
    /* every thread, under the one deadline; a command, exit or network change
     * ends the wait at once */
    for (;;) {
        ULONGLONG now = GetTickCount64();
        DWORD left = now >= deadline ? 0 : (DWORD)(deadline - now) < 100 ? (DWORD)(deadline - now) : 100;
        DWORD w = nt == 0 ? WAIT_OBJECT_0 : WaitForMultipleObjects((DWORD)nt, th, TRUE, left);
        if (nt == 0 || w < WAIT_OBJECT_0 + (DWORD)nt) {
            done = 1;
            break;
        }
        if (w == WAIT_FAILED) { failed = 1; break; }   /* unknown; never a spin */
        if (probe_cancelled()) { cancelled = 1; break; }
        if (!netsame && network_change_pending()) {   /* peeked once: the same id waits on (K4-A) */
            if (net_class() == CTL_NET_OTHER) { netchg = 1; break; }
            netsame = 1;
        }
        if (GetTickCount64() >= deadline) break;
    }
    for (int k = 0; k < nt; k++) CloseHandle(th[k]);
    m->nd = n;
    for (int k = 0; k < n; k++) {
        mdiag_job_t *f = job[2 * k], *r = job[2 * k + 1], *c = job[nj - 1];
        ctl_diag_t *d = &m->dd[k];
        memset(d, 0, sizeof(*d));
        d->verdict = -1;
        reach_touch(g_targets[m->fi[k]]);
        if (done && f && f->r == 0) {
            d->verdict = (int)diag_classify(&f->f);
            d->forged = f->f.sys_bogus > 0;
            d->https_fail = f->f.https_ok ? DIAG_HTTPS_OK : f->f.https_fail;
            d->timeouts = !f->f.https_ok && f->f.https_fail == DIAG_HTTPS_TIMEOUT;
            if (r && r->r == 0 && r->fail == DIAG_HTTPS_TIMEOUT) {
                d->timeouts++;
                d->gap_ms = mdiag_ms(f->start, r->start);   /* the two HTTPS attempts' real starts */
            }
            d->ctl_tls = c && c->r == 1;
        }
        m->d[k] = d->verdict;
    }
    for (int k = 0; k < nj; k++)
        if (job[k]) mdiag_release(job[k]);
    if (cancelled || probe_cancelled()) return CANCELLED;
    if (netchg) log_line("scan: diagnosis given up, a network change is pending (nothing reduced)");
    else if (failed) log_line("scan: diagnosis wait failed (%lu), nothing reduced", GetLastError());
    else if (!done) log_line("scan: diagnosis not finished in %d ms (nothing reduced)", CTL_DIAG_DEADLINE_MS);
    if (!done) return -1;
    return ctl_diag_name_based(m->dd, n);
}

/* After trial p of a scan (its round in g_rnd_*): gathers the evidence and,
 * once every condition holds, reduces the record of the method that stopped
 * working. 0, or CANCELLED (the diagnosis gave way to a command). */
static int method_check(method_ev_t *m, int p, int score) {
    int opened[REACH_MAX], counted[REACH_MAX], n = g_rnd_n < REACH_MAX ? g_rnd_n : REACH_MAX;
    if (m->done || !g_scan_broke || g_scan_prev < 0 || wcscmp(g_scan_prev_net, smart_network_id())) return 0;
    if (!may_record()) return 0;   /* also while a network change is pending */
    for (int i = 0; i < n; i++) {
        opened[i] = g_rnd_ok[i];
        counted[i] = i < g_reach_n ? reach_counts(&g_reach[i]) : 1;
    }
    if (p == g_scan_prev && m->diag < 0 && score < g_ntargets && g_running_preset == p && engine_alive()) {
        m->failed = ctl_fail_mask(opened, counted, n);
        if (m->failed) {
            m->diag = method_diag(m);
            if (m->diag == CANCELLED) { m->diag = -1; return CANCELLED; }
            log_line("scan: preset %d failed again, diagnosis of its failed targets: %s", p,
                     m->diag == 1 ? "name-based block" : m->diag == 0 ? "not name-based" : "unknown");
        }
    } else if (p != g_scan_prev && m->other < 0 && score >= g_ntargets) {
        m->other = p;
        m->open = ctl_open_mask(opened, n);
    }
    if (ctl_method_changed(g_scan_broke, 1, g_scan_prev, m->other, m->failed, m->open, m->diag)) {
        ev_line_t e;
        int tb = 0, ta = 0, red, f[REACH_MAX];
        m->done = 1;
        red = smart_reduce(g_scan_prev, &tb, &ta);
        if (!red) ta = tb;
        for (int k = 0; k < m->nd; k++) f[k] = m->fi[k];
        ev_begin(&e, "method");
        ev_str(&e, "act", "reduce");
        ev_int(&e, "m", g_scan_prev);
        ev_int(&e, "new", m->other);
        ev_ints(&e, "f", f, m->nd);
        ev_ints(&e, "d", m->d, m->nd);
        ev_frac(&e, "w", tb, ta);
        log_line("%s", ev_end(&e));
        log_line("scan: the provider changed its method: preset %d failed again on a name-based block that preset %d "
                 "opens; its record on this network %s (weight %d -> %d hundredths)", g_scan_prev, m->other,
                 red ? "was cut to a few results" : "was already that light", tb, ta);
    }
    return 0;
}

/* The diagnostic report's ages and counts (controller thread; 0 = never). */
static ULONGLONG g_scan_ticks[8];    /* the last 8 full scans, newest first */
static ULONGLONG g_rescan_ticks[8];  /* the last 8 that count as rescans (report_rescan_counts) */
static ULONGLONG g_netchange_tick;

/* report.h: what started a scan, for rescans_1h */
static int scan_origin(why_t w) {
    switch (w) {
    case WHY_WATCHDOG: case WHY_PARTIAL_STALE: return REPORT_SCAN_WATCHDOG;
    case WHY_NETWORK: case WHY_WAKE:           return REPORT_SCAN_NETWORK;
    case WHY_USER_RESCAN:                      return REPORT_SCAN_USER;
    default:                                   return REPORT_SCAN_OTHER;
    }
}

/* Start of a full scan (before its prelude): resets and the reason line. */
static void scan_begin(void) {
    start_due_clear();
    memmove(g_scan_ticks + 1, g_scan_ticks, sizeof(g_scan_ticks) - sizeof(g_scan_ticks[0]));
    g_scan_ticks[0] = GetTickCount64();
    if (report_rescan_counts(scan_origin(g_reason_why), g_scan_cont)) {
        memmove(g_rescan_ticks + 1, g_rescan_ticks, sizeof(g_rescan_ticks) - sizeof(g_rescan_ticks[0]));
        g_rescan_ticks[0] = g_scan_ticks[0];
    }
    g_fast_preset = -1;              /* a scan decides from here on ...       */
    g_deferred &= ~DEF_DNS;          /* ... and measures the DNS itself       */
    InterlockedExchange(&g_scan_aborted, 0);
    watch_reset();                   /* the scan's decision starts its own */
    if (!g_scan_cont) {              /* a new sequence (home: "new method", first run) */
        g_scan_prev = ctl_scan_prev(engine_alive(), g_running_preset, g_scan_hint);
        wcsncpy(g_scan_prev_net, smart_network_id(), 63);
        g_scan_prev_net[63] = 0;
        g_scan_broke = why_broke(g_reason_why);
        g_scan_fr = -1;
    }
    g_scan_hint = -1;                /* one-shot: consumed whether or not a new sequence began */
    g_scan_cont = 0;
    g_scan_announce = 0;
    g_in_scan = 1;                   /* until auto_scan / fast_start returns */
    log_line("scan: reason=%s", g_reason_code);
    /* A confirmed watchdog failure or the user's "rescan" must not end with
     * the same, possibly wedged engine process kept alive: restart it even
     * if the same preset wins again. */
    if (g_reason_why == WHY_WATCHDOG || g_reason_why == WHY_USER_RESCAN)
        g_running_args[0] = 0;
}

static void auto_scan_run(void);

/* g_in_scan holds while the scan runs (an interruption then belongs to its
 * sequence) and is put back when it returns */
static void auto_scan(void) {
    int was = g_in_scan;
    auto_scan_run();
    g_in_scan = was;
}

static void auto_scan_run(void) {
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
    switch (start_prelude()) {
    case CANCELLED: scan_interrupted("connection check", -1); return;
    case 0:         return;
    default:        break;
    }
    scan_walk(0);
}

/* The scan after its prelude. carry_valid: the fast start's round (g_carry)
 * may stand for the first trial. */
static void scan_walk(int carry_valid) {
    int order[PRESET_COUNT], best = -1, best_score = -1, best_ms = 0;
    int winner = -1, winner_ms = 0, extra = 0;
    int known_before[PRESET_COUNT], learned_before;
    method_ev_t mc;

    memset(&mc, 0, sizeof(mc));
    mc.other = mc.diag = -1;
    g_carry.valid = 0;               /* only for this scan's first trial */
    /* the prelude holds managed / captive / clock networks already; this is
     * the rule itself (netkind_allowed), should a path reach here anyway */
    if (!((unsigned)g_gate_allowed & NK_ALLOW_SEARCH)) {
        log_line("scan: no search on this network (its kind allows none)");
        if (netgate_managed(&g_gate)) managed_show();
        else { engine_stop(); offline_show(); }
        return;
    }
    {   /* home's first run: decided once per scan sequence, now that this
         * network is identified (ctl_first_run), kept while the sequence's
         * scans search or check, whatever their trials record - also by the
         * scan that finishes an interrupted one */
        int fr = ctl_first_run(g_scan_fr, !wcscmp(g_scan_fr_net, smart_network_id()), smart_learned_count());
        g_scan_fr = fr;
        wcsncpy(g_scan_fr_net, smart_network_id(), 63);
        g_scan_fr_net[63] = 0;
        EnterCriticalSection(&g_lock);
        g_ui.first_run = fr;
        LeaveCriticalSection(&g_lock);
    }
    set_state(ST_SCANNING, L"En hızlı DNS ölçülüyor…", L"");
    /* Without hybrid DNS the engine drops every DNS answer it did not ask for,
     * including the probes to the clean server it uses: measured with the
     * engine running, that server would look dead and the choice would flap
     * (and restart the engine) on every scan. */
    if (!g_dns_hybrid) engine_stop();
    if (pick_dns() == CANCELLED) { scan_interrupted("DNS measurement", -1); return; }
    if (g_dns_hybrid && ((unsigned)g_gate_allowed & NK_ALLOW_LEARN) && learn_block_ips_if_stale() == CANCELLED) {
        scan_interrupted("block-page learning", -1);
        return;
    }
    smart_order(order, PRESET_COUNT);
    for (int i = 0; i < PRESET_COUNT; i++) known_before[i] = smart_known(i);
    learned_before = smart_learned_count();

    for (int k = 0; k < PRESET_COUNT; k++) {
        int p = order[k], score, ms, es, link;
        wchar_t st[64];
        if (!scan_go("between trials", -1)) return;   /* a command, or a network change */
        if (winner >= 0 && (known_before[p] || extra >= 2)) break;
        EnterCriticalSection(&g_lock);
        g_ui.scan_pos = k + 1;
        g_ui.scan_total = PRESET_COUNT;
        LeaveCriticalSection(&g_lock);
        swprintf(st, 64, winner >= 0 ? L"Optimize ediliyor (%d/%d)" : L"Taranıyor (%d/%d)",
                 k + 1, PRESET_COUNT);
        set_state_x(ST_SCANNING, PH_SCAN, 0, st, PRESETS[p].name);
        es = ENGINE_TRY(p);
        if (es == ENGINE_START_CANCELLED) {   /* this trial has no result: not recorded */
            scan_interrupted("engine start of a trial", -1);
            return;
        }
        if (es != ENGINE_START_OK) {
            if (engine_fatal()) return;
            if (may_record()) smart_record(p, 0, 0);
            continue;
        }
        link = -1;
        if (carry_valid && p == g_carry.preset && engine_pid() == g_carry.pid &&
            !strcmp(g_running_args, g_carry.args)) {
            score = g_carry.score;   /* same preset, same engine process, same arguments */
            ms = g_carry.ms;
            if (g_carry.link) link = 1;   /* that round's control sites opened */
            log_line("preset %d: result of the fast start's check used", p);
        } else {
            score = targets_score(&ms);
        }
        carry_valid = 0;
        if (score == CANCELLED) {          /* this trial has no result: not recorded */
            scan_interrupted("trial", -1);
            return;
        }
        if (score == 0 && link < 0) {      /* nothing opened: the preset, or the link? */
            link = trial_link_ok();
            if (link == CANCELLED) { scan_interrupted("link check after a failed trial", -1); return; }
            if (!link) return;             /* offline: nothing recorded for this or any later preset */
        }
        {
            int rec = trial_record(p, score >= g_ntargets, ms);
            int ro, rc, ra;
            targets_last_raw(&ro, &rc, &ra);   /* as measured: opened / counting targets */
            log_line("preset %d score %d/%d (%d opened in all) avg %d ms", p, ro, rc, ra, ms);
            ev_trial(p, score, ms, link, rec);
        }
        if (method_check(&mc, p, score) == CANCELLED) {   /* 3.0.0 item 4 */
            scan_interrupted("diagnosis of the method that stopped working", -1);
            return;
        }
        if (winner >= 0) extra++;
        if (score >= g_ntargets) {
            if (winner < 0 || (ms > 0 && ms < winner_ms * 8 / 10)) {
                winner = p;
                winner_ms = ms;
            }
            if (reach_required() == 0) {   /* nothing to verify: no trial can tell presets apart */
                log_line("scan: nothing to verify, preset %d kept without exploring", p);
                break;
            }
            /* Known network and a proven preset works: no need to explore -
             * unless its learned score is below the middle (ctlrules.h):
             * then up to two more presets are tried. */
            if (ctl_scan_stop_known(known_before[p], learned_before, extra, smart_score(p), LEARN_SCORE_ONE)) break;
            if (known_before[p] && learned_before > 1 && extra == 0)
                log_line("scan: preset %d works but its learned score is low, trying more", p);
            continue;
        }
        if (score > best_score) { best = p; best_score = score; best_ms = ms; }
    }

    if (winner >= 0) {
        /* The winner's own check, after its (re)start: what is announced is
         * what this check found (A11), not the trial's score - a winner that
         * no longer opens everything is announced as partial. A check that
         * opens nothing asks about the link; if the link works only without
         * the engine (trial_link_ok stopped it), the winner is started and
         * checked once more. A winner that does not hold goes the no-winner
         * way below - never announced without its engine running. */
        int s = -1;
        for (int attempt = 0; attempt < 2; attempt++) {
            int es = g_running_preset == winner ? ENGINE_START_OK : ENGINE_TRY(winner);
            if (es == ENGINE_START_CANCELLED) {   /* not announced: the command replaces or finishes it */
                scan_interrupted_restart("engine start of the winner", winner);
                return;
            }
            if (es != ENGINE_START_OK) {
                if (engine_fatal()) return;
                log_line("scan: winner %d did not start again", winner);
                s = -1;
                break;
            }
            s = targets_score(NULL);
            if (s == CANCELLED) {
                scan_interrupted_restart("check of the winner", winner);
                return;
            }
            if (s < g_ntargets)
                log_line("scan: preset %d opened %d/%d at its own check after the scan", winner, s, g_ntargets);
            if (s > 0) break;
            {                                  /* nothing at all: the link? */
                int l = trial_link_ok();
                if (l == CANCELLED) { scan_interrupted_restart("link check of the winner", winner); return; }
                if (!l) return;                /* offline shown, nothing recorded */
            }
            if (g_running_preset == winner) break;   /* the link works with it: it opens nothing */
            log_line("scan: winner %d broke every connection at its own check (code winner_recheck), "
                     "started and checked once more", winner);
            s = -1;
        }
        if (s > 0 && g_running_preset == winner) {
            if (!net_go("before announcing the winner", -1)) return;
            g_scan_announce = 1;
            announce(winner, s >= g_ntargets ? g_ntargets : s);
            return;
        }
        log_line("scan: winner %d did not hold at its own check (code winner_lost), no-winner path", winner);
    }
    (void)best_ms;
    if (best >= 0 && best_score > 0) {
        int es = ENGINE_TRY(best);
        if (es == ENGINE_START_CANCELLED) {
            scan_interrupted("engine start of the best partial preset", -1);
            return;
        }
        if (es == ENGINE_START_OK) {
            int s = targets_score(NULL);   /* announced with what it opens now */
            if (s == CANCELLED) {
                scan_interrupted_restart("check of the best partial preset", best);
                return;
            }
            if (!net_go("before announcing the best partial preset", -1)) return;
            /* startplan_settle: never announced at 0 (the link is asked;
             * working, the no-winner way below decides) */
            if (settle_check(best, s, 1, 0, "link check of the best partial preset")) return;
        }
    }
    engine_stop();
    {
        int s = targets_score(NULL);
        if (s == CANCELLED) { scan_interrupted("check without the engine", -1); return; }
        if (s >= g_ntargets) {
            set_state(ST_STANDBY, L"Engel algılanmadı", L"Bekleme modunda – engel çıkarsa devreye girer");
            log_line("targets reachable without engine; standing by");
            return;
        }
    }
    {
        int was = g_ui.kind == ST_PARTIAL || g_ui.kind == ST_ERROR;
        int es = ENGINE_TRY(g_preset);
        if (es == ENGINE_START_CANCELLED) {   /* before any state or balloon */
            scan_interrupted("engine start of the fallback", -1);
            return;
        }
        if (es == ENGINE_START_OK) {
            int s = targets_score(NULL);
            if (s == CANCELLED) { scan_interrupted("fallback check", -1); return; }
            g_last_score = s;                      /* the watchdog compares against this */
            partial_entered();
            log_line("scan: no preset opened every target, preset %d kept at %d/%d", g_preset, s, g_ntargets);
            set_state(ST_PARTIAL, L"Çalışan yöntem bulunamadı", PRESETS[g_preset].name);
        } else if (engine_fatal()) {
            return;                                /* it already explained itself */
        } else {
            g_last_score = 0;
            set_state_x(ST_ERROR, 0, SF_NO_METHOD, L"Çalışan yöntem bulunamadı",
                      L"Engel bu ağda aşılamadı; biraz sonra Yeniden dene'ye basın.");
        }
        if (!was) notify_state(g_ui.kind, L"TurkishDPI", L"Hiçbir yöntem tüm test sitelerini açamadı.");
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

/* 1 when it was recorded */
static int health_record(int s) {
    if (!((unsigned)g_gate_allowed & NK_ALLOW_LEARN)) return 0;   /* this network's kind: no records */
    if (reach_required() == 0) return 0;                          /* nothing to verify (3.0.0) */
    /* a change to another network came during the check: not this network's
     * result (ctl_may_record; a network change's own check runs after it
     * identified the network, so its pending flag alone is the same id) */
    if (!ctl_may_record(1, 1, net_class(), 0)) {
        log_line("health: another network is pending, not recorded");
        return 0;
    }
    if (g_running_preset >= 0 && g_ui.kind != ST_PARTIAL && (!s || ++g_health_passes % 6 == 0)) {
        smart_record(g_running_preset, s, 0);
        return 1;
    }
    return 0;
}

static int network_change_pending(void);

/* Seconds since partial mode was entered (or last rescanned). */
static unsigned long partial_age_s(void) {
    ULONGLONG age = (GetTickCount64() - g_partial_since) / 1000u;
    return age > 0xFFFFFFFFull ? 0xFFFFFFFFul : (unsigned long)age;
}

/*
 * A network change's check (no second strike): the built-in targets through
 * the running engine. 1 healthy, 0 not, CANCELLED (nothing recorded). In
 * partial mode a full round counts as healthy but does not leave partial
 * mode (only the watchdog does that, with its re-check); a stale partial
 * state counts as not healthy (a start follows).
 */
static int health_ok(int record) {
    int score, st, s;
    ctl_health_t h;
    if (g_running_preset >= 0 && !engine_alive()) return 0;
    score = targets_score_watch();
    if (score == CANCELLED) return CANCELLED;
    h = ctl_health(g_ui.kind == ST_PARTIAL && g_last_score >= 0, g_last_score, score, g_ntargets, g_watch.streak,
                   g_watch.rescans, partial_age_s(), &st);
    s = h == CTL_HEALTH_OK || h == CTL_HEALTH_FULL;
    if (record) health_record(s);
    return s;
}

/* Back in partial mode after a recovery (ctl_watch_step REPARTIAL): the
 * window says "partial" again, without a balloon, nothing recorded, no
 * rescan; leaving it again waits for the hold. */
static void partial_again_quietly(const ctl_watch_t *w, int score) {
    wchar_t d[160];
    int p = g_running_preset;
    set_reason(WHY_PARTIAL_AGAIN);
    g_last_score = w->last_score;
    partial_entered();
    g_watch.hold = w->hold;
    _snwprintf(d, 159, L"%ls · %ls", PRESETS[p].name, g_reason_text);
    d[159] = 0;
    EnterCriticalSection(&g_lock);
    wcsncpy(g_ui.reason, g_reason_text, 63);
    g_ui.reason[63] = 0;
    g_ui.why = (int)g_reason_why;      /* published with its text (set_reason) */
    g_ui.new_method = 0;               /* a decision of its own: not a new method */
    LeaveCriticalSection(&g_lock);
    log_line("decision: preset %d (%d/%d) reason=%s, quietly (no balloon, nothing recorded, no rescan; "
             "partial mode is left again after %d checks at the earliest)", p, score, g_ntargets, g_reason_code,
             w->hold);
    /* g_notified_kind stays as it is: the user was last told "active", so the
     * next recovery is silent too, and a real partial result later (a stale
     * rescan's announce) still gets its balloon */
    set_state(ST_PARTIAL, L"Kısmen aktif", d);
}

/*
 * Watchdog check with a second strike: one failed probe round (a target site
 * having a bad minute, a lost packet) is not worth a rescan that interrupts
 * every connection. A failure is re-checked after a short pause; only a
 * repeated failure counts. Leaving partial mode takes a second full round
 * too, and right after it a drop back to the old partial score is quiet
 * (ctl_watch_step). Returns 1 healthy (or partial mode left / re-entered),
 * 0 failed twice, WATCHDOG_STALE partial mode was not better for too long
 * (a rescan without a recorded failure), -1 interrupted by a command, exit
 * or a network change (the caller goes back to its loop, which handles the
 * change: no result of this check is used then).
 */
#define WATCHDOG_RECHECK_MS 20000
#define WATCHDOG_STALE 2
#define WD_FAIL    (-2)   /* the caller re-checks (a failure)             */
#define WD_RECHECK (-3)   /* the caller re-checks (a full round in partial) */

#define WATCHDOG_NEWNET 3    /* partial mode of another network: a start follows */
#define WD_NEWNET  (-4)

/* One probe round and its ctl_watch_step on a copy of the state (w). A
 * state stored for another network is reset first (ctl_watch_net); partial
 * mode decided there is not judged here: WD_NEWNET. */
static int watch_round(int phase, ctl_watch_t *w, int *score) {
    int same;
    *score = targets_score_watch();
    if (*score == CANCELLED) return CANCELLED;
    *w = g_watch;
    same = ctl_watch_net(w, smart_network_id());
    w->partial = g_ui.kind == ST_PARTIAL && g_last_score >= 0;
    w->last_score = g_last_score;
    if (!same && w->partial) return WD_NEWNET;
    return (int)ctl_watch_running(w, ctl_watch_step(w, *score, g_ntargets, partial_age_s(), phase),
                                  g_running_preset >= 0);
}

/* EV type=watch (format: app.h). */
static void ev_watch(int phase, int act, int score, int partial) {
    ev_line_t e;
    const char *a = act == WD_NEWNET ? "newnet" : act == CTL_W_OK ? "ok" : act == CTL_W_RECHECK ? "recheck"
                  : act == CTL_W_STALE ? "stale" : act == CTL_W_RECOVER ? "recover"
                  : act == CTL_W_REPARTIAL ? "repartial" : "fail";
    int ro = score, rc = g_ntargets;
    if (score >= 0) targets_last_raw(&ro, &rc, NULL);   /* sc: as measured, as in type=trial */
    ev_begin(&e, "watch");
    ev_int(&e, "phase", phase);
    ev_str(&e, "act", a);
    ev_frac(&e, "sc", ro, rc);
    ev_int(&e, "m", g_running_preset);
    ev_int(&e, "partial", partial);
    log_line("%s", ev_end(&e));
}

/* Acts on a step's result; the state is taken over only here. */
static int watchdog_act(int act, const ctl_watch_t *w, int score, int phase) {
    /* every path: a result seen while a change to another network waits to
     * be identified would land in the previous network's data (a record, the
     * incumbent, a rescan's trials) - the loop handles the change instead. A
     * change that keeps the id (a flapping virtual adapter) is the same
     * network: the result is used (K4) */
    if (net_class() == CTL_NET_OTHER) {
        log_line("watchdog: another network is pending, this check's result is not used");
        return -1;
    }
    ev_watch(phase, act, score, w->partial);
    if (act == WD_NEWNET) {
        g_watch = *w;   /* reset, now this network's */
        log_line("watchdog: partial mode was decided on another network: start, nothing recorded");
        return WATCHDOG_NEWNET;
    }
    if (act == CTL_W_STALE)
        log_line("watchdog: partial result %d/%d not better for %d check(s) in a row or for %lu min "
                 "(after %d such rescan(s)): rescan", score, g_ntargets, g_watch.streak + 1,
                 partial_age_s() / 60u, g_watch.rescans);
    g_watch = *w;   /* the stepped state, whatever the action (RECOVER / REPARTIAL adjust it below) */
    switch (act) {
    case CTL_W_OK:
        if (phase == CTL_PHASE_FAIL_RECHECK) log_line("watchdog: transient failure, second check passed");
        if (w->partial && w->streak)
            log_line("watchdog: partial result %d/%d not better, %d check(s) in a row", score, g_ntargets, w->streak);
        health_record(1);
        return 1;
    case CTL_W_RECHECK:
        return WD_RECHECK;
    case CTL_W_STALE:
        return WATCHDOG_STALE;
    case CTL_W_RECOVER:   /* a preset runs (ctl_watch_running) */
        set_reason(WHY_PARTIAL_RECOVERED);
        log_line("partial mode: every built-in target opened in two rounds %d s apart with preset %d (%d/%d): "
                 "active; for %d checks a drop to %d/%d re-enters partial mode quietly", WATCHDOG_RECHECK_MS / 1000,
                 g_running_preset, score, g_ntargets, w->grace, w->grace_score, g_ntargets);
        announce(g_running_preset, score);   /* resets the bookkeeping ... */
        g_watch.grace = w->grace;            /* ... the grace comes after it */
        g_watch.grace_score = w->grace_score;
        return 1;
    case CTL_W_REPARTIAL:   /* a preset runs (ctl_watch_running) */
        partial_again_quietly(w, score);
        return 1;
    default:
        return WD_FAIL;
    }
}

/* ---------- the watchdog's deadline (ctl_wd_arm; one place) ----------
 * g_wd_due: the absolute GetTickCount64 time of the next watchdog run, 0 =
 * unarmed. Armed by the loop's wait while a decision is watched; restarted
 * by every announced decision and after a command (the wait restarted after
 * every wake-up before 3.0.0 K4: events arriving more often than the
 * interval kept the watchdog from ever running); restarted, or kept in
 * phase, when the watchdog runs (wd_ran); dropped while paused, offline or
 * in the managed state. A network event (same id or not) does not move it.
 * g_wd_next: the seam for a round run outside the schedule (3.1.0 A4, the
 * attention check): set to the due whose phase the next round keeps; wd_ran
 * then makes the next due ctl_wd_next(g_wd_next, now, interval) instead of
 * now + interval, and marks that due kept (g_wd_kept + the interval it was
 * set with, g_wd_kept_iv): only a kept due may lie more than one interval
 * away (ctl_wd_arm); the first wait after that round moves it by the
 * round's length (g_wd_ran_at, ctl_wd_kept_shift), as a scheduled round's
 * next due counts from its end. Cleared after use, by a restart and by
 * wd_drop. */
static ULONGLONG g_wd_due, g_wd_next, g_wd_kept;
static unsigned long g_wd_kept_iv;
/* when the pulled-forward round began (wd_ran with g_wd_next) and ended
 * (the loop top after it, before the deferred work and M1's DoH contact:
 * neither is part of the round, 3.1.0 G4a); consumed by the first wait
 * after it, which moves the kept due by the round's length only if the due
 * is still kept (ctl_wd_arm_step); 0 none */
static ULONGLONG g_wd_ran_at, g_wd_ran_end;

/* WatchdogMinutes; in standby at most 3 min (ctl_watch_interval_ms). The
 * controller thread's own state (it is the only writer of g_ui.kind). */
static unsigned long wd_interval(void) {
    return ctl_watch_interval_ms(g_ui.kind == ST_STANDBY, g_sb_backoff, g_watchdog_min);
}

/* The loop's wait while a decision is watched: ms until the deadline. */
static DWORD wd_arm(void) {
    ULONGLONG now = GetTickCount64();
    unsigned long iv = wd_interval();
    /* shift a kept due by the pulled round's length, arm, consume g_wd_ran_at / g_wd_ran_end */
    return (DWORD)ctl_wd_arm_step(&g_wd_due, &g_wd_kept, g_wd_kept_iv, &g_wd_ran_at, &g_wd_ran_end, now, iv);
}

/* a decision was announced / a command came: the next run one interval later */
static void wd_restart(void) {
    g_wd_due = 0;
    g_wd_next = 0;
    g_wd_kept = 0;
    g_wd_ran_at = g_wd_ran_end = 0;
    g_sb_backoff = ctl_standby_backoff(g_sb_backoff, CTL_SB_RESTART, 0);   /* the short standby interval again */
}

/* set_state's entry into ST_STANDBY (the one way in: the scan's "targets
 * open without the engine", and ui_snap_put after a command): the decision
 * restarts the deadline like an announce, and the back-off flag is set when
 * the scan was the watchdog's rescan of a standby state (g_sb_rescan) */
static void wd_standby_entered(void) {
    wd_restart();
    g_sb_backoff = ctl_standby_backoff(g_sb_backoff, CTL_SB_STANDBY, g_sb_rescan);
}

/* the watchdog runs now: the next run one interval later, or in the phase
 * g_wd_next asks for (that due is marked kept) */
static void wd_ran(void) {
    unsigned long iv = wd_interval();
    ULONGLONG now = GetTickCount64();
    g_wd_due = g_wd_next ? ctl_wd_next(g_wd_next, now, iv) : 0;
    g_wd_ran_at = g_wd_next ? now : 0;
    g_wd_ran_end = 0;                  /* stamped at the loop top after the round */
    g_wd_kept = g_wd_due;
    g_wd_kept_iv = iv;
    g_wd_next = 0;
}

/* nothing is watched (paused, offline, managed): armed afresh afterwards */
static void wd_drop(void) {
    g_wd_due = 0;
    g_wd_next = 0;
    g_wd_kept = 0;
    g_wd_ran_at = g_wd_ran_end = 0;
}

static int watchdog_check(void) {
    HANDLE w[3];
    DWORD r;
    int a, b, c, score, phase;
    ctl_watch_t ws;
    if (g_running_preset >= 0 && !engine_alive()) return 0;   /* no point probing */
    a = watch_round(CTL_PHASE_FIRST, &ws, &score);
    if (a == CANCELLED) return -1;
    if ((a = watchdog_act(a, &ws, score, CTL_PHASE_FIRST)) > WD_FAIL) return a;
    if (g_running_preset >= 0 && !engine_alive()) return 0;   /* no point waiting */
    if (a == WD_RECHECK)
        log_line("watchdog: every built-in target opened (%d/%d) in partial mode, confirming in %d s", score,
                 g_ntargets, WATCHDOG_RECHECK_MS / 1000);
    else
        log_line("watchdog: first check failed, re-checking in %d s", WATCHDOG_RECHECK_MS / 1000);
    w[0] = g_quit_event;
    w[1] = g_cmd_event;
    w[2] = g_net_event;   /* manual-reset: left set for the controller loop */
    {
        ULONGLONG start = GetTickCount64();
        DWORD nw = 3;
        for (;;) {
            r = WaitForMultipleObjects(nw, w, FALSE,
                                       (DWORD)ctl_wait_left(start, WATCHDOG_RECHECK_MS, GetTickCount64()));
            if (r != WAIT_OBJECT_0 + 2 || g_quitting) break;
            if (net_class() == CTL_NET_OTHER) {
                log_line("watchdog: change to another network during the re-check, handled as one; nothing recorded");
                return -1;
            }
            /* the same network (a flapping virtual adapter): the re-check waits
             * out the rest of its time; the event stays set for the loop, so it
             * is no longer waited on (it would wake at once) - a later change
             * is caught by watchdog_act's own check after the round */
            log_line("watchdog: network event during the re-check, same network: waiting on");
            nw = 2;
        }
    }
    if (r == WAIT_OBJECT_0 + 1) SetEvent(g_cmd_event);   /* auto-reset: give it back */
    if (r != WAIT_TIMEOUT || g_quitting) return -1;
    phase = a == WD_RECHECK ? CTL_PHASE_FULL_RECHECK : CTL_PHASE_FAIL_RECHECK;
    b = watch_round(phase, &ws, &score);
    if (b == CANCELLED) return -1;
    if (a == WD_RECHECK && b == CTL_W_FAIL) {
        /* one worse round after a full one: neither is confirmed */
        if (net_class() == CTL_NET_OTHER) return -1;
        log_line("watchdog: the full round was not repeated (%d/%d), staying in partial mode", score, g_ntargets);
        return 1;
    }
    if ((b = watchdog_act(b, &ws, score, phase)) > WD_FAIL) return b;
    /* a confirmed failure counts against the preset only when the link
     * itself works (the caller then waits offline; it reuses this result,
     * control_check) and only on the network it was seen on */
    c = control_ok();
    if (c == CANCELLED) return -1;
    if (ctl_record_confirmed_fail(c, net_class() == CTL_NET_OTHER)) {
        if (health_record(0)) g_wd_failed = g_running_preset;
    } else if (!c) {
        log_line("watchdog: control sites unreachable too, not recorded against the preset");
    } else {
        log_line("watchdog: another network is pending, failure not recorded");
        return -1;
    }
    return 0;
}

static void manual_start(int p) {
    int ms, score, es;
    start_due_clear();
    g_fast_preset = -1;              /* the user's choice: no deferred DNS switch */
    g_deferred &= ~DEF_DNS;
    InterlockedExchange(&g_scan_aborted, 0);
    watch_reset();
    set_state_x(ST_SCANNING, PH_START, 0, L"Başlatılıyor…", PRESETS[p].name);
    /* network identity and the link first: a dead link is "offline" (polled
     * every 30 s), never a failure of the preset nor a partial state */
    switch (start_prelude_keep(p)) {
    case CANCELLED: scan_interrupted("connection check", -1); return;
    case 0:         return;
    default:        break;
    }
    es = ENGINE_TRY(p);
    if (es == ENGINE_START_CANCELLED) { scan_interrupted("engine start of the chosen preset", -1); return; }
    if (es != ENGINE_START_OK) {
        if (!engine_fatal()) set_state(ST_ERROR, L"Başlatılamadı", PRESETS[p].name);
        return;
    }
    score = targets_score(&ms);
    if (score == CANCELLED) { scan_interrupted("check of the started preset", -1); return; }
    if (score == 0) {                  /* nothing opened: the preset, or the link? */
        int link = trial_link_ok();
        if (link == CANCELLED) { scan_interrupted("link check of the started preset", -1); return; }
        if (!link) return;             /* offline: nothing recorded */
        if (g_running_preset != p) {   /* stopped for the check: the user's preset runs again */
            es = ENGINE_TRY(p);
            if (es == ENGINE_START_CANCELLED) { scan_interrupted("engine start of the chosen preset", -1); return; }
            if (es != ENGINE_START_OK) {
                if (!engine_fatal()) set_state(ST_ERROR, L"Başlatılamadı", PRESETS[p].name);
                return;
            }
        }
    }
    trial_record(p, score >= g_ntargets, ms);
    /* the user's choice runs at whatever it scores, 0 included with a working
     * link ("Kısmen çalışıyor": see settle_check, K4-G) */
    announce(p, score);
}

/* What to show for a typed site name: the name as typed when it is an
 * international name (its xn-- form reads badly), else the clean host. */
static const wchar_t *site_display(const wchar_t *raw, const wchar_t *host) {
    if (wcsstr(host, L"xn--")) {
        while (*raw == L' ') raw++;
        return raw;
    }
    return host;
}

/* code: the outcome for the Site kontrolü page (uisite.h SR_*); the text is
 * the log's line */
static void site_result(int code, const wchar_t *fmt, const wchar_t *host) {
    wchar_t h[81], buf[160];
    wcsncpy(h, host, 80);
    h[80] = 0;
    _snwprintf(buf, 159, fmt, h);
    buf[159] = 0;
    EnterCriticalSection(&g_lock);
    wcscpy(g_ui.site_result, buf);
    g_ui.site_code = code;
    wcsncpy(g_ui.site_host, host, UI_HOST_CAP - 1);
    g_ui.site_host[UI_HOST_CAP - 1] = 0;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

/* A site test begins (3.0.0): a new card; no verdict, no progress yet. */
static void site_begin(const wchar_t *raw) {
    EnterCriticalSection(&g_lock);
    g_ui.site_seq++;
    g_ui.site_code = SR_CHECKING;
    g_ui.site_verdict = g_ui.site_pos = g_ui.site_total = 0;
    wcsncpy(g_ui.site_host, raw, UI_HOST_CAP - 1);
    g_ui.site_host[UI_HOST_CAP - 1] = 0;
    LeaveCriticalSection(&g_lock);
}

/* The diagnosis (diag_t + 1) and the search's step (pos of total). */
static void site_facts(int verdict, int pos, int total) {
    EnterCriticalSection(&g_lock);
    g_ui.site_verdict = verdict;
    g_ui.site_pos = pos;
    g_ui.site_total = total;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

/* A site test cancelled before it began: the outcome is published WITHOUT
 * moving site_seq - the window matches a newer "Kontrol et" it is waiting for
 * by that number, and this test never began. */
static void site_skipped(const wchar_t *raw) {
    EnterCriticalSection(&g_lock);
    g_ui.site_code = SR_CANCELLED;
    g_ui.site_verdict = g_ui.site_pos = g_ui.site_total = 0;
    wcsncpy(g_ui.site_host, raw, UI_HOST_CAP - 1);
    g_ui.site_host[UI_HOST_CAP - 1] = 0;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

/* How site_test_run ended; site_test() turns each into a consistent state. */
typedef enum {
    SITE_UNTOUCHED,    /* the engine was not changed (opens, bad name, IP block) */
    SITE_NO_NET,       /* control sites unreachable                              */
    SITE_INTERRUPTED,  /* a command (or exit) came during the preset search      */
    SITE_NOT_FOUND,    /* every preset tried, none opened it                     */
    SITE_SETTLED,      /* a preset was announced, or a driver error was shown    */
    SITE_OFFLINE,      /* the link went down during the preset search: shown as
                          offline, engine stopped, nothing recorded           */
    SITE_GATED,        /* the network-kind check entered the managed state (shown,
                          engine stopped)                                         */
    SITE_RESTORE       /* the network-kind confirmation stopped the engine and
                          changed nothing: back to what ran before               */
} site_end_t;

/* What the site test's EV line reports (site_test_run fills it). */
static struct {
    const char *diag, *https;   /* codes for the EV line                          */
    unsigned cert;
    int tried;
    int diag_v, https_v;        /* diag_t / diag_https_t, -1 none (the report)    */
    int opened;                 /* a preset opened it (SITE_SETTLED by a find)    */
} g_site_ev;

/* The last site test, for the diagnostic report (codes only, never the name). */
static struct { int valid, diag, https, out; } g_last_site;

/* EV type=site (format: app.h). plain: 0 the full test, 1 the plain check
 * while paused, 2 the plain check on a managed network. */
static void ev_site_log(const char *out, int plain) {
    ev_line_t e;
    char c[16];
    ev_begin(&e, "site");
    if (plain) ev_str(&e, "plain", plain == 1 ? "paused" : "managed");
    ev_str(&e, "diag", g_site_ev.diag ? g_site_ev.diag : "-");
    ev_str(&e, "https", g_site_ev.https ? g_site_ev.https : "-");
    snprintf(c, sizeof(c), "%x", g_site_ev.cert);
    ev_str(&e, "cert", c);
    ev_int(&e, "tried", g_site_ev.tried);
    ev_str(&e, "out", out);
    log_line("%s", ev_end(&e));
}

static void ev_site(site_end_t end, int plain) {
    static const char *const SITE_OUTS[] = { "untouched", "nonet", "interrupted", "notfound", "settled", "offline",
                                       "gated", "restored" };
    g_last_site.valid = 1;
    g_last_site.diag = g_site_ev.diag ? g_site_ev.diag_v : -1;
    g_last_site.https = g_site_ev.https ? g_site_ev.https_v : -1;
    g_last_site.out = end == SITE_INTERRUPTED ? REPORT_OUT_CANCELLED
                    : g_site_ev.opened ? REPORT_OUT_OPENED
                    : end == SITE_NOT_FOUND ? REPORT_OUT_NOT_FOUND
                    : g_site_ev.diag && g_site_ev.diag_v != DIAG_OK && !diag_bypassable((diag_t)g_site_ev.diag_v)
                    ? REPORT_OUT_NOT_BYPASSABLE : REPORT_OUT_NONE;
    ev_site_log((unsigned)end < sizeof(SITE_OUTS) / sizeof(SITE_OUTS[0]) ? SITE_OUTS[end] : "?", plain);
}

enum { SGATE_NONE = 0, SGATE_STOPPED, SGATE_MANAGED, SGATE_OFFLINE };

/*
 * A site test's network-kind check (its control check failed, or the site's
 * certificate was refused). SGATE_NONE nothing changed (the engine as it
 * was), SGATE_STOPPED the confirmation stopped the engine and nothing was
 * entered (the caller restores), SGATE_MANAGED the managed state is shown,
 * SGATE_OFFLINE captive / clock: offline shown with its note, or CANCELLED.
 */
static int site_gate(void) {
    int a, stopped = 0;
    if (!route_up()) return SGATE_NONE;
    a = netkind_run("site", 0);
    if (a == NG_ACT_CONFIRM) {
        stopped = g_running_preset >= 0;
        a = netkind_confirm("site");
    }
    if (a == CANCELLED) return CANCELLED;
    switch (a) {
    case NG_ACT_ENTER:
    case NG_ACT_STAY:
        gate_apply(a);
        return SGATE_MANAGED;
    case NG_ACT_NOTE:
    case NG_ACT_LEAVE_OFFLINE:
        gate_apply(a);
        return SGATE_OFFLINE;
    default:
        return stopped ? SGATE_STOPPED : SGATE_NONE;
    }
}

#define SITE_CERT_TEXT L"✗ %ls: Bu site güvenli bağlantıyı kuramıyor; ağ ya da sağlayıcı araya giriyor olabilir."

/* A network change seen but not identified yet: identify it before anything
 * is recorded or announced, or it would go into the previous network's
 * section (the loop still handles the change afterwards). */
static void identify_if_changed(const char *who) {
    if (!network_change_pending()) return;
    log_line("%s: a network change is pending, network identified first", who);
    network_identify();
    if (g_dns_hybrid) load_block_ips();   /* this network's, not the last one's */
}

/* "Site testi": check one site; if blocked, look for a preset that opens it
 * together with every built-in target, then remember it as a user site. */
static site_end_t site_test_run(const wchar_t *raw, int prev) {
    wchar_t host[128];
    const wchar_t *h[1], *show;
    int order[PRESET_COUNT], r, stopped = 0, total;

    memset(&g_site_ev, 0, sizeof(g_site_ev));
    site_begin(raw);
    if (!probe_normalize_host(raw, host, 128)) {
        site_result(SR_INVALID, L"Geçersiz adres: %ls", raw);
        return SITE_UNTOUCHED;
    }
    identify_if_changed("site test");
    show = site_display(raw, host);
    h[0] = host;
    site_result(SR_CHECKING, g_site_again ? L"%ls yeniden test ediliyor…" : L"%ls test ediliyor…", show);
    probe_flush_dns_cache();
    r = probe_https_many(h, 1, 6000, NULL, NULL);
    reach_touch(host);   /* a built-in name: the 60 s rule (reach.h) */
    if (r == CANCELLED) goto interrupted;
    if (r == 1) {
        site_result(SR_OK, L"✓ %ls açılıyor", show);
        return SITE_UNTOUCHED;
    }
    r = control_ok();
    if (r == CANCELLED) goto interrupted;
    if (!r) {
        /* the link, or a network that inspects connections? (netgate.h) */
        site_result(SR_NO_NET, L"İnternet yok, %ls test edilemedi", show);
        switch (site_gate()) {
        case CANCELLED:     goto interrupted;
        case SGATE_MANAGED:
            site_result(SR_GATED, L"✗ %ls test edilemedi; bağlantılar denetleniyor olabilir", show);
            return SITE_GATED;
        case SGATE_OFFLINE: return SITE_OFFLINE;
        case SGATE_STOPPED: return SITE_RESTORE;
        default:            return SITE_NO_NET;
        }
    }

    /* Why does it not open? Only DNS and TLS/SNI blocks can be fixed by a
     * different preset; trying all of them for an IP block or a name that
     * does not exist would just cut the connection for nothing. */
    {
        diag_facts_t f;
        diag_t d;
        site_result(SR_CHECKING, L"%ls inceleniyor…", show);
        char blk[8][16];
        int nblk = block_ips_get(blk, NULL);   /* this network's (none known: bogus addresses only) */
        if (probe_collect_facts(host, DNS_SERVERS[g_dns].v4, DNS_SERVERS[g_dns].port,
                                (const char (*)[16])blk, nblk, 4000, &f) == CANCELLED) {
            reach_touch(host);
            goto interrupted;      /* incomplete facts are never classified */
        }
        reach_touch(host);
        d = diag_classify(&f);
        g_site_ev.diag = diag_code(d);
        g_site_ev.https = diag_https_code((diag_https_t)f.https_fail);
        g_site_ev.cert = f.cert_flags;
        g_site_ev.diag_v = (int)d;
        g_site_ev.https_v = f.https_fail;
        site_facts((int)d + 1, 0, 0);
        log_line("site test: diagnosis %s (system dns %d/%d forged, clean dns %d, tcp %d/%d, https=%s cert=0x%x)",
                 diag_code(d), f.sys_bogus, f.sys_n, f.clean_n, f.tcp_ok, f.tcp_tried,
                 f.https_ok ? "ok" : diag_https_code((diag_https_t)f.https_fail), f.cert_flags);
        if (!diag_bypassable(d)) {
            /* short: the result line is one line wide */
            site_result(d == DIAG_OK ? SR_OK : d == DIAG_NO_DNS ? SR_NO_ADDRESS : SR_BLOCKED,
                        d == DIAG_OK ? L"✓ %ls açılıyor"
                      : d == DIAG_NO_DNS ? L"✗ %ls: alan adı bulunamadı (yazım hatası?)"
                      : L"✗ %ls: IP engeli ya da sunucu kapalı – DPI ile aşılamaz", show);
            return SITE_UNTOUCHED;
        }
        if (d == DIAG_CERT) {
            /* a refused certificate: a block page served over TLS, or the
             * whole network inspects connections - the latter is netkind's
             * question, asked before any preset is tried */
            switch (site_gate()) {
            case CANCELLED:     goto interrupted;
            case SGATE_MANAGED: site_result(SR_CERT, SITE_CERT_TEXT, show); return SITE_GATED;
            case SGATE_OFFLINE: site_result(SR_CERT, SITE_CERT_TEXT, show); return SITE_OFFLINE;
            case SGATE_STOPPED: stopped = 1; break;
            default:            break;
            }
        }
        /* this network's kind allows no search (netkind_allowed) */
        if (!((unsigned)g_gate_allowed & NK_ALLOW_SEARCH)) {
            log_line("site test: no preset search on this network (its kind allows none)");
            site_result(d == DIAG_CERT ? SR_CERT : SR_NO_SEARCH,
                        d == DIAG_CERT ? SITE_CERT_TEXT : L"✗ %ls açılmıyor; bu ağda çözüm aranmıyor", show);
            return stopped ? SITE_RESTORE : SITE_UNTOUCHED;
        }
        /* Manual mode: the user's fixed preset is not replaced by a search
         * (that would also save another preset as theirs). Say what blocks
         * the site and where a solution would be searched. */
        if (!g_auto) {
            log_line("site test: manual mode, no preset search (preset %d kept)", g_preset);
            site_result(SR_MANUAL, d == DIAG_DNS_POISON
                        ? L"✗ %ls: DNS engeli – seçili yöntem açamıyor; çözümü otomatik mod arar"
                        : d == DIAG_CERT
                        ? L"✗ %ls: güvenli bağlantı kurulamıyor – seçili yöntem açamıyor; çözümü otomatik mod arar"
                        : L"✗ %ls: SNI/TLS engeli – seçili yöntem açamıyor; çözümü otomatik mod arar", show);
            return stopped ? SITE_RESTORE : SITE_UNTOUCHED;
        }
        switch (d) {
        case DIAG_DNS_POISON:
            site_result(SR_SEARCHING, L"%ls: DNS engeli – çözüm aranıyor…", show);
            break;
        case DIAG_CERT:
            site_result(SR_SEARCHING, L"%ls: güvenli bağlantı kurulamıyor – çözüm aranıyor…", show);
            break;
        default:
            site_result(SR_SEARCHING, L"%ls: SNI/TLS engeli – çözüm aranıyor…", show);
            break;
        }
    }
    set_state_x(ST_SCANNING, PH_SITE, 0, L"Site için çözüm aranıyor…", show);
    smart_order(order, PRESET_COUNT);
    total = PRESET_COUNT - (prev >= 0 && prev < PRESET_COUNT);   /* the running one is not tried again */
    for (int k = 0; k < PRESET_COUNT; k++) {
        int p = order[k], s, es;
        if (cmd_pending()) {
            /* not "no preset opened it": the search simply did not finish */
            log_line("site test: interrupted by a command after %d of %d presets", k, PRESET_COUNT);
            site_result(SR_INTERRUPTED, L"%ls testi yarıda kesildi", show);
            return SITE_INTERRUPTED;
        }
        if (p == prev) continue;
        g_site_ev.tried++;
        site_facts(g_site_ev.diag_v + 1, g_site_ev.tried, total);
        es = ENGINE_TRY(p);
        if (es == ENGINE_START_CANCELLED) goto interrupted;
        if (es != ENGINE_START_OK) {
            if (engine_fatal()) {
                site_result(SR_DRIVER, L"✗ %ls test edilemedi: sürücü başlatılamadı", show);
                return SITE_SETTLED;
            }
            continue;
        }
        probe_flush_dns_cache();
        r = probe_https_many(h, 1, 6000, NULL, NULL);
        reach_touch(host);
        if (r == CANCELLED) goto interrupted;
        if (r != 1) {
            /* the preset, or did the link go down meanwhile? (the presets
             * after this one would all "fail" for nothing) */
            int link = trial_link_ok();
            if (link == CANCELLED) goto interrupted;
            if (!link) {
                log_line("site test: link lost after %d of %d presets", k + 1, PRESET_COUNT);
                site_result(SR_OFFLINE, L"İnternet bağlantısı kesildi, %ls testi yarıda kaldı", show);
                return SITE_OFFLINE;
            }
            continue;
        }
        /* a hit counts only if every built-in target still opens with it
         * (the user's sites are shown, never deciding) */
        s = targets_score(NULL);
        if (s == CANCELLED) goto interrupted;
        if (s >= g_ntargets) {
            int before = g_nsites, full = g_ntargets + g_nsites >= PROBE_MAX_HOSTS, added;
            g_site_ev.opened = 1;
            if (may_record()) smart_record(p, 1, 0);
            added = targets_add(host);   /* 1: added, or watched already */
            site_result(!added ? (full ? SR_FIXED_FULL : SR_FIXED_UNSAVED)
                               : g_nsites > before ? SR_FIXED : SR_FIXED_KNOWN,
                        added ? L"✓ %ls açıldı – yöntem değişti ve site hatırlandı"
                              : L"✓ %ls açıldı – yöntem değişti (izleme listesi dolu)", show);
            announce(p, g_ntargets);
            return SITE_SETTLED;
        }
    }
    site_result(g_site_ev.diag && !strcmp(g_site_ev.diag, diag_code(DIAG_CERT)) ? SR_CERT : SR_NOT_FOUND,
                g_site_ev.diag && !strcmp(g_site_ev.diag, diag_code(DIAG_CERT)) ? SITE_CERT_TEXT
                : L"✗ %ls: hiçbir yöntem açamadı (DPI'ın aşamadığı bir engel)", show);
    return SITE_NOT_FOUND;

interrupted:
    /* a probe gave way to a command or exit: the same ending as an
     * interruption between two presets (nothing recorded) */
    log_line("site test: interrupted by a command during a check");
    site_result(SR_INTERRUPTED, L"%ls testi yarıda kesildi", show);
    return SITE_INTERRUPTED;
}

/* Site check while paused: protection stays off (pause means nothing is
 * started until "Devam et"), so only a plain check without the engine runs,
 * and the result line says so. No diagnosis, no preset search. */
/* managed = 1: the same in the managed state (netgate.h) - the engine stays
 * stopped, nothing is searched or recorded. */
static int site_test_plain(const wchar_t *raw, int managed) {   /* 1: interrupted */
    wchar_t host[128];
    const wchar_t *h[1], *show;
    const char *who = managed ? "site test on a managed network" : "site test while paused";
    int r;
    memset(&g_site_ev, 0, sizeof(g_site_ev));
    site_begin(raw);
    if (!probe_normalize_host(raw, host, 128)) { site_result(SR_INVALID, L"Geçersiz adres: %ls", raw); return 0; }
    show = site_display(raw, host);
    h[0] = host;
    log_line("%s: checked without the engine", who);
    if (managed)
        site_result(SR_CHECKING, g_site_again ? L"%ls yeniden test ediliyor (TurkishDPI bu ağda kapalı)…"
                                 : L"%ls test ediliyor (TurkishDPI bu ağda kapalı)…", show);
    else
        site_result(SR_CHECKING, g_site_again ? L"%ls yeniden test ediliyor (koruma duraklatıldı)…"
                                 : L"%ls test ediliyor (koruma duraklatıldı)…", show);
    probe_flush_dns_cache();
    r = probe_https_many(h, 1, 6000, NULL, NULL);
    reach_touch(host);
    if (r == CANCELLED) {
        log_line("%s: interrupted by a command", who);
        site_result(SR_INTERRUPTED, L"%ls testi yarıda kesildi", show);
        ev_site(SITE_INTERRUPTED, managed ? 2 : 1);
        return 1;
    }
    ev_site(SITE_UNTOUCHED, managed ? 2 : 1);
    if (managed) {
        site_result(r == 1 ? SR_MANAGED_OK : SR_MANAGED_FAIL,
                    r == 1 ? L"✓ %ls açılıyor (TurkishDPI bu ağda kapalı, onsuz denendi)"
                           : L"✗ %ls açılmadı – TurkishDPI bu ağda kapalı", show);
    } else if (r == 1) {
        site_result(SR_PAUSED_OK, L"✓ %ls açılıyor (koruma duraklatıldı, TurkishDPI olmadan denendi)", show);
    } else {
        site_result(SR_PAUSED_FAIL, L"✗ %ls açılmadı – koruma duraklatıldı; Devam et'e basıp yeniden deneyin", show);
    }
    return 0;
}

static void fast_start(why_t trigger);

/*
 * Finishes a scan that a command interrupted (every start gives way to every
 * queued command); called by every command or site-test ending that does
 * not replace the scan itself. One rule everywhere; in manual mode
 * (g_auto == 0) auto_scan re-checks the user's fixed preset instead of
 * choosing another one; an interrupted fast start is finished as a fast
 * start (it was on a known network: a full scan would explore for nothing).
 * If yet another command is queued, nothing is started (a scan begun now
 * would give way at once and only cost a DNS measurement): the
 * "interrupted" flag stays set and that command replaces or finishes it.
 * The command that called this is reported done first (cmd_report_done):
 * the scan is the controller's own work.
 */
static void finish_interrupted_scan_ex(int report_first);
static void restart_redo(int p);

static void finish_interrupted_scan(void) {
    finish_interrupted_scan_ex(1);
}

/* report_first 0: the command's own work follows (CMD_UPDATE finishes the
 * interrupted start BEFORE its download) and reports it itself. */
static void finish_interrupted_scan_ex(int report_first) {
    LONG kind = g_scan_aborted ? g_scan_aborted : g_abort_kind_saved;
    if (g_paused || g_quitting) return;
    if (kind == 0) kind = SCAN_ABORT_FULL;
    if (cmd_pending()) {
        InterlockedExchange(&g_scan_aborted, kind);
        log_line("scan: interrupted scan left to the next queued command");
        return;
    }
    if (report_first) cmd_report_done();
    set_activity("scan");
    switch (startplan_finish((int)kind, g_auto, g_abort_preset, PRESET_COUNT)) {
    case FINISH_FAST:
        log_line("scan: finishing the interrupted fast start");
        g_scan_cont = 0;
        fast_start((why_t)g_abort_why);
        return;
    case FINISH_RESTART:
        g_scan_cont = g_abort_seq;   /* a scan's winner: still that scan's decision */
        restart_redo(g_abort_preset);
        return;
    default:
        log_line("scan: finishing the interrupted scan");
        g_scan_cont = g_abort_seq;   /* the same sequence goes on (home's codes) */
        auto_scan();
        return;
    }
}

/*
 * Finishes an interrupted restart of preset p: start it again and check it
 * once. Nothing goes into the learning statistics (a restart is not a
 * trial; announce only marks the incumbent, as the restart would have). A
 * preset that does not start again, or no longer opens every target in
 * automatic mode, falls back to the full scan. The same rule restarts the
 * preset that ran after an engine crash in automatic mode (ctl_crash_action).
 */
static void restart_checked(int p, int crash, int pb_kept) {
    /* the partial score it restarts from: kept with an interrupted restart
     * (the window says "restarting" by now), else read from the window (e.g.
     * a crash in partial mode); either only while it is this network's */
    int es, s, pb = pb_kept >= 0 ? (partial_before(ST_PARTIAL, pb_kept)) : partial_before(g_ui.kind, g_last_score);
    InterlockedExchange(&g_scan_aborted, 0);
    show_restarting(p);
    es = ENGINE_TRY(p);
    if (es == ENGINE_START_CANCELLED) {
        scan_interrupted_restart_pb(crash ? "engine restart after a crash" : "engine restart (finishing)", p, pb);
        return;
    }
    if (es != ENGINE_START_OK) {
        if (engine_fatal()) return;
        log_line("scan: preset %d did not start again, full scan", p);
        auto_scan();
        return;
    }
    s = targets_score(NULL);
    if (s == CANCELLED) {
        scan_interrupted_restart_pb(crash ? "check after a crash restart" : "check after the restart (finishing)", p,
                                    pb);
        return;
    }
    /* startplan_settle (startplan_restart_kept, and a zero score asks about the link) */
    settle_check(p, s, 0, pb, crash ? "link check after a crash restart" : "link check after the restart (finishing)");
}

static void restart_redo(int p) {
    log_line("scan: finishing the interrupted restart of preset %d", p);
    /* the winner of a scan sequence: announced as that scan's decision; a
     * full scan it falls back to continues the sequence (g_scan_cont) */
    g_scan_announce = g_scan_cont;
    restart_checked(p, 0, g_abort_pb);   /* with the partial score it was interrupted from */
    g_abort_pb = 0;
    g_scan_announce = 0;
    g_scan_cont = 0;
}

/* Runs a site test and leaves one consistent state for every way it ends:
 * never "scanning" with the engine on a candidate preset. Returns how it
 * ended (SITE_INTERRUPTED: a command or exit came). */
static site_end_t site_test(const wchar_t *raw) {
    site_end_t end;
    int prev = g_running_preset, es = ENGINE_START_FAILED;
    wchar_t before_net[LEARN_ID_CAP];
    ui_snap_t before;
    int before_pb;

    ui_snap_take(&before);   /* what the window showed before the test, with its codes */
    before_pb = partial_before(before.kind, g_last_score);   /* partial mode on this network, its score */
    wcsncpy(before_net, smart_network_id(), LEARN_ID_CAP - 1);
    before_net[LEARN_ID_CAP - 1] = 0;

    switch ((end = site_test_run(raw, prev))) {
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
         * comes first). engine_start keeps an identical running engine.
         * A command is waiting here by definition, so only exit may cancel
         * this start (ENGINE_RESTORE): the command finds the old state. */
    restore:
        if (prev >= 0) {
            es = ENGINE_RESTORE(prev);
            if (es == ENGINE_START_CANCELLED) break;   /* exit */
            if (es != ENGINE_START_OK) {
                if (!engine_fatal()) set_state(ST_ERROR, L"Başlatılamadı", PRESETS[prev].name);
                break;
            }
        } else {
            engine_stop();
        }
        ui_snap_put(&before);
        log_line("site test: previous state restored (preset %d)", prev);
        break;
    case SITE_RESTORE:
        /* the network-kind confirmation stopped the engine and entered
         * nothing: what ran before runs again (a scan we interrupted is
         * finished instead) */
        if (g_quitting) break;
        if (g_scan_aborted) { finish_interrupted_scan(); break; }
        goto restore;
    case SITE_GATED:
        /* the managed state is shown, the engine stopped: it replaces any
         * scan we interrupted */
        InterlockedExchange(&g_scan_aborted, 0);
        break;
    case SITE_NOT_FOUND:
        if (g_scan_aborted)
            finish_interrupted_scan();             /* the scan we interrupted, in either mode */
        else if (!g_auto)
            manual_start(g_preset);                /* a manual choice stays the user's */
        else if (prev >= 0 && (es = ENGINE_TRY(prev)) == ENGINE_START_OK) {
            int s = targets_score(NULL);           /* the real score, not an assumed one */
            /* partial mode before the test, on this network: kept unless worse */
            int pb = wcscmp(before_net, smart_network_id()) ? 0 : before_pb;
            if (s == CANCELLED) scan_interrupted_restart_pb("check of the restored preset", prev, pb);
            else settle_check(prev, s, 0, pb, "link check of the restored preset");   /* startplan_settle */
        } else if (es == ENGINE_START_CANCELLED)
            scan_interrupted_restart_pb("engine start of the restored preset", prev,
                                        wcscmp(before_net, smart_network_id()) ? 0 : before_pb);
        else
            auto_scan();
        break;
    case SITE_SETTLED:
        /* a new preset was announced, or the driver cannot open: either way
         * the interrupted scan (if any) is over */
        InterlockedExchange(&g_scan_aborted, 0);
        break;
    case SITE_OFFLINE:
        /* offline is shown and the engine stopped (trial_link_ok); the
         * controller polls the link and starts again when it is back - also
         * in place of a scan we interrupted */
        InterlockedExchange(&g_scan_aborted, 0);
        break;
    }
    ev_site(end, 0);
    return end;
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
        int p = g_running_preset, es, pb;
        identify_if_changed("restart for the setting");   /* announce marks the incumbent */
        pb = partial_before(g_ui.kind, g_last_score);      /* partial mode on this network: kept unless worse */
        show_restarting(p);
        es = ENGINE_TRY(p);
        if (es == ENGINE_START_OK) {
            int s = targets_score(NULL);
            /* unverified: finished by restarting it again */
            if (s == CANCELLED) scan_interrupted_restart_pb("check after the restart", p, pb);
            else settle_check(p, s, 0, pb, "link check after the restart");   /* startplan_settle */
        } else if (es == ENGINE_START_CANCELLED) {
            /* the engine is stopped: the queued command finishes the restart */
            scan_interrupted_restart_pb("engine restart for the setting", p, pb);
        } else if (!engine_fatal()) {
            if (g_auto) auto_scan(); else manual_start(g_preset);
        }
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
 * targets in the window like targets_score. Returns the built-in targets
 * that opened, or CANCELLED. The slots (ctl_fast_slots): always room for
 * two control sites; the user's sites only fill what is left (a site that
 * did not fit is shown as not checked).
 */
static int fast_round(int *avg_ms, int *ctl_ok, int *ctl_n) {
    const wchar_t *hosts[PROBE_MAX_HOSTS];
    int ok[PROBE_MAX_HOSTS], ms[PROBE_MAX_HOSTS], rok[PROBE_MAX_HOSTS], rms[PROBE_MAX_HOSTS];
    int opened[PROBE_MAX_HOSTS], n = 0, sum = 0, cnt = 0, nr, nu, nc;
    ctl_fast_slots(g_ntargets, g_nsites, g_ncontrol, PROBE_MAX_HOSTS, &nr, &nu, &nc);
    for (int i = 0; i < nr; i++) hosts[n++] = g_targets[i];
    for (int i = 0; i < nu; i++) hosts[n++] = g_sites[i];
    for (int i = 0; i < nc; i++) hosts[n++] = g_control[i];
    *ctl_ok = 0;
    *ctl_n = nc;
    *avg_ms = -1;
    probe_flush_dns_cache();
    if (probe_https_many(hosts, n, 5000, ok, ms) == CANCELLED) {
        reach_stamp(nr);
        return CANCELLED;
    }
    for (int i = 0; i < nr; i++) {
        opened[i] = ok[i] != 0;
        if (ok[i] && ms[i] > 0) { sum += ms[i]; cnt++; }
    }
    for (int i = 0; i < nc; i++) *ctl_ok += ok[nr + nu + i] != 0;
    *avg_ms = cnt ? sum / cnt : -1;
    round_keep(ok, ms, nr);
    reach_round(opened, nr);   /* 3.0.0 (reach.h), as targets_score */
    /* the window's rows: built-in targets, then the user's sites */
    for (int i = 0; i < g_ntargets + g_nsites && i < PROBE_MAX_HOSTS; i++) {
        int j = i < g_ntargets ? (i < nr ? i : -1) : (i - g_ntargets < nu ? nr + (i - g_ntargets) : -1);
        rok[i] = j >= 0 ? ok[j] : -1;
        rms[i] = j >= 0 ? ms[j] : -1;
    }
    set_targets_ui(rok, rms);
    if (g_reach_n > 0 && reach_req_count() == 0)
        return *ctl_ok > 0 ? nr : 0;   /* nothing to verify: the control sites (same round) decide */
    return reach_round_score(opened, nr);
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

/*
 * H1 (2.2.0): on a known network with a fast-start plan, the control check
 * runs WHILE the engine starts instead of before it (about one control
 * round, ~150-400 ms, earlier protection). Not when: the plan is not fast,
 * the block-page addresses are due (they need the engine off and a working
 * link first), an engine already runs (its arguments may be kept), a fresh
 * control result exists, or the last concurrent check failed on this very
 * network (g_h1_fail_net: the next start there checks the link first, as
 * before - an engine that broke the control sites cannot make "offline"
 * stick). Without a route out (route_up) it is offline at once, no probe.
 */

typedef struct { int r; DWORD ms; } h1_ctl_t;

static DWORD WINAPI h1_ctl_thread(LPVOID arg) {
    h1_ctl_t *c = (h1_ctl_t *)arg;
    DWORD t = GetTickCount();
    c->r = probe_https_many(g_control, g_ncontrol, 5000, NULL, NULL);   /* cancellable */
    c->ms = GetTickCount() - t;
    return 0;
}

/* EV type=fast (format: app.h). */
static void ev_fast(why_t trigger, int p, int h1, verify_t v, int score, int ms, int cok, int cn, DWORD t0, int rec) {
    ev_line_t e;
    int ro, rc;
    targets_last_raw(&ro, &rc, NULL);   /* as measured, as in type=trial */
    (void)score;
    ev_begin(&e, "fast");
    ev_str(&e, "why", WHY[trigger].code);
    ev_int(&e, "m", p);
    ev_int(&e, "h1", h1);
    ev_str(&e, "v", v == VERIFY_OK ? "ok" : v == VERIFY_LINK_SUSPECT ? "link" : "preset");
    ev_frac(&e, "sc", ro, rc);
    ev_round(&e);
    ev_int(&e, "avg", ms);
    ev_frac(&e, "ctl", cok, cn);
    ev_int(&e, "t", (long)(GetTickCount() - t0));
    ev_int(&e, "rec", rec);
    log_line("%s", ev_end(&e));
}

static void fast_start_run(why_t trigger);

/* g_in_scan as auto_scan: its full scan (scan_begin) is a sequence's */
static void fast_start(why_t trigger) {
    int was = g_in_scan;
    fast_start_run(trigger);
    g_in_scan = was;
}

static void fast_start_run(why_t trigger) {
    startplan_in_t in;
    startplan_t plan;
    int score, ms, cok, cn, es, h1 = 0, rec = 0;
    DWORD t0 = GetTickCount();
    verify_t v;

    start_due_clear();
    g_carry.valid = 0;
    InterlockedExchange(&g_scan_aborted, 0);
    set_state(ST_SCANNING, L"Bağlantı kontrol ediliyor…", L"");
    switch (prelude_head()) {
    case CANCELLED:
        scan_interrupted("fast start: connection check", (int)trigger);
        return;
    case 0:
        start_mark("managed network");
        return;
    default:
        break;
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
    if (plan.fast && !plan.relearn && g_running_preset < 0 && wcscmp(g_h1_fail_net, smart_network_id()) != 0 &&
        !startplan_ctl_reuse(g_ctl.valid, g_ctl.tick, GetTickCount(), g_ctl.pid, 0, CTL_FRESH_MS))
        h1 = 1;
    if (!h1) {
        switch (prelude_link(-1)) {     /* the link first, as before */
        case CANCELLED:
            scan_interrupted("fast start: connection check", (int)trigger);
            return;
        case 0:
            start_mark("offline");
            return;
        default:
            break;
        }
    } else if (!route_up()) {
        net_handled();                  /* this network was just looked at */
        engine_stop();
        offline_show();
        log_line("fast start: no route out, offline at once (no probe)");
        start_mark_x("offline", "h1=1 route=0");
        return;
    }
    if (!plan.fast) {
        log_line("fast start: not used (%s), full scan", plan.why);
        start_mark("full scan");
        scan_begin();          /* the prelude above was the scan's own */
        scan_walk(0);
        return;
    }
    log_line("fast start: trigger=%s preset %d dns %d%s%s", WHY[trigger].code, plan.preset, plan.dns,
             plan.relearn ? ", block-page addresses due" : "", h1 ? ", control check with the engine start" : "");
    start_mark("fast path");
    g_dns = plan.dns;
    set_state_x(ST_SCANNING, PH_START, 0, L"Başlatılıyor…", PRESETS[plan.preset].name);
    if (plan.relearn) {
        /* needs the engine off: at a start it is off anyway, after a failed
         * check on a new network it protects nothing; the link works */
        if (((unsigned)g_gate_allowed & NK_ALLOW_LEARN) && learn_block_ips_if_stale() == CANCELLED) {
            scan_interrupted("fast start: block-page learning", (int)trigger);
            return;
        }
        start_mark("block-page addresses learned");
    }
    if (g_quitting) return;
    if (h1) {
        h1_ctl_t c;
        HANDLE th;
        DWORD te;
        char x[96];
        c.r = CANCELLED;
        c.ms = 0;
        th = CreateThread(NULL, 64 * 1024, h1_ctl_thread, &c, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!th) {                      /* no thread: the old order */
            log_line("fast start: no thread for the concurrent control check, checking the link first");
            h1_ctl_thread(&c);
        }
        te = GetTickCount();
        es = ENGINE_TRY(plan.preset);
        te = GetTickCount() - te;
        if (th) {
            /* the probes end by their 5 s deadline or the cancel signal
             * (a command or exit cancels both this wait's thread and the start) */
            WaitForSingleObject(th, INFINITE);
            CloseHandle(th);
        }
        snprintf(x, sizeof(x), "h1=1 ctl=%s ctl_ms=%lu engine_ms=%lu",
                 c.r == CANCELLED ? "cancel" : c.r > 0 ? "ok" : "fail", (unsigned long)c.ms, (unsigned long)te);
        start_mark_x("control and engine", x);
        if (es == ENGINE_START_CANCELLED || c.r == CANCELLED) {   /* nothing verified, nothing recorded */
            scan_interrupted(es == ENGINE_START_CANCELLED ? "fast start: engine start" : "fast start: control check",
                             (int)trigger);
            return;
        }
        /* a driver error is fatal after this one attempt, whatever the control sites said */
        if (es != ENGINE_START_OK && engine_fatal()) return;
        if (c.r <= 0) {
            /* As 2.1.0 did: the link checked WITHOUT the engine (never blame
             * the link for what the engine broke, nor the preset for a dead
             * link). Only if that fails too: offline and the network-kind
             * diagnosis (prelude_link). If it works, the old order goes on
             * below: the planned preset is started and verified. */
            int ran = es == ENGINE_START_OK, l;
            engine_stop();
            log_line("fast start: control sites failed during the engine start (engine %s): "
                     "link checked again without it", ran ? "ran" : "did not start");
            l = prelude_link(-1);
            if (l == CANCELLED) {
                scan_interrupted("fast start: connection check", (int)trigger);
                return;
            }
            if (!l) {
                start_mark_x("offline", "h1=1 recheck=fail");
                return;
            }
            if (ran) {   /* the link works without it: the engine was the suspect */
                wcsncpy(g_h1_fail_net, smart_network_id(), NETGATE_NET_LEN - 1);
                g_h1_fail_net[NETGATE_NET_LEN - 1] = 0;
                log_line("fast start: the link works without the engine; the next start on this network "
                         "checks the link first (code h1_fail_net)");
            }
            start_mark_x("link ok without the engine", "h1=1 recheck=ok");
            es = ENGINE_TRY(plan.preset);
            if (es == ENGINE_START_CANCELLED) {
                scan_interrupted("fast start: engine start", (int)trigger);
                return;
            }
        } else {
            net_handled();              /* identified and the link answered: handled */
            if (g_gate.note != NET_UNKNOWN) {   /* as control_check: past the portal / clock fixed */
                netgate_link_ok(&g_gate);
                gate_sync();
            }
        }
    } else {
        es = ENGINE_TRY(plan.preset);
        if (es == ENGINE_START_CANCELLED) {     /* nothing started, nothing recorded */
            scan_interrupted("fast start: engine start", (int)trigger);
            return;
        }
    }
    if (es != ENGINE_START_OK) {
        if (engine_fatal()) return;      /* driver error: no preset is tried or recorded */
        log_line("fast start: engine did not start, full scan");
        scan_begin();
        scan_walk(0);
        return;
    }
    start_mark("engine up");
    score = fast_round(&ms, &cok, &cn);
    if (score == CANCELLED) {           /* unverified: nothing recorded */
        scan_interrupted("fast start: check", (int)trigger);
        return;
    }
    /* a network change came during the round: it may be the next network's;
     * nothing recorded or announced, the change starts again */
    if (!net_go("fast start: check", (int)trigger)) return;
    v = startplan_verdict(score, g_ntargets, cok, cn);
    {
        int ro, rc;
        targets_last_raw(&ro, &rc, NULL);   /* as measured: opened / counting targets */
        log_line("fast start: preset %d %d/%d avg %d ms, control %d/%d, %lu ms", plan.preset, ro, rc, ms, cok, cn,
                 GetTickCount() - t0);
    }
    if (v == VERIFY_OK) {
        start_mark("verified");
        g_h1_fail_net[0] = 0;
        /* one success with its latency - at most once a day (smart.c), so
         * daily restarts cannot make the fast start's preset win the
         * learning by repetition */
        if (may_record()) {   /* 3.0.0: something to verify; no network change pending */
            rec = smart_record_fast(plan.preset, ms);
            log_line("fast start: success %s", rec ? "recorded" : "not recorded (already today)");
        }
        ev_fast(trigger, plan.preset, h1, v, score, ms, cok, cn, t0, rec);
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
    ev_fast(trigger, plan.preset, h1, v, score, ms, cok, cn, t0, 0);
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
    g_carry.link = cok > 0;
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

/* A network change is waiting to be handled: seen by the loop and not yet
 * handled (g_net_pending), or its event not consumed yet. */
static int network_change_pending(void) {
    if (g_net_pending) return 1;
    if (WaitForSingleObject(g_net_event, 0) == WAIT_OBJECT_0) return 1;   /* manual-reset */
    if (WaitForSingleObject(g_resume_event, 0) == WAIT_OBJECT_0) {        /* auto-reset: give it back */
        SetEvent(g_resume_event);
        return 1;
    }
    return 0;
}

/* M1's DoH contact (m1_doh_contact), pending since a pick_dns round. Runs
 * from the controller loop only: never inside a scan, so it cannot delay the
 * first preset trial, and only while the chosen preset's engine runs (the
 * requests go out the way the user's own traffic does). Without an engine
 * (standby, error, paused) it stays pending; a later scan on another network
 * replaces it. It never touches the watchdog's deadline (g_wd_due): the loop
 * re-arms its wait from the absolute deadline afterwards (wd_arm).
 *
 * Its result may be stored when the identified id is still the contact's and
 * ctl_may_record allows it: no change to another network pending (a pending
 * change that peeks as the same id does not discard it) and the walk not
 * bounded. */
static int dohm_same_net(const wchar_t *net) {
    return wcscmp(smart_network_id(), net) == 0 && ctl_may_record(1, 1, net_class(), g_walk_norec);
}

static void dohm_deferred(void) {
    m1_in_t m;
    if (!g_dohm_due) return;
    if (wcscmp(smart_network_id(), g_dohm_net) != 0) {
        g_dohm_due = 0;
        log_line("dohm: not measured (network changed since the scan)");
        return;
    }
    if (g_paused || g_running_preset < 0 || !engine_alive()) return;   /* stays pending */
    /* a start or a network change waits and comes first: it is handled in
     * this wake-up, the contact runs on the next pass (no wake-up of its own
     * is needed: both keep the loop's wait at 0) */
    if (g_start_due || network_change_pending()) return;               /* stays pending */
    g_dohm_due = 0;
    memset(&m, 0, sizeof(m));
    m.net = g_dohm_net;
    m.gate_ok = m1_allowed(&g_gate);
    m.parental = m1_parental(g_nk_last.valid, g_nk_last.kind, &g_nk_last.f);
    m.route = route_up();
    m.learn = ((unsigned)g_gate_allowed & NK_ALLOW_LEARN) != 0;
    m.engine = 1;
    m.same_net = dohm_same_net;
    /* cancelled or discarded: not re-armed - dm= says "an hour from now", the
     * next scan on this network marks it pending again */
    (void)m1_doh_contact(&m);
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
        /* A network change waits: it comes first, the measurement stays due
         * and runs after it if we are still on the network the fast start
         * chose for (checked below on that later pass). */
        if (network_change_pending()) return;
        g_deferred &= ~DEF_DNS;
        /* only while the fast start's own choice runs on the network it was
         * chosen for (a scan, a manual start, a pause or a network change
         * since then cleared the step, stopped it or moved us elsewhere: the
         * measurement would go into the wrong network's section) */
        if (wcscmp(smart_network_id(), g_fast_net) != 0) {
            log_line("fast start: DNS not re-measured (network changed)");
        } else if (!g_paused && g_fast_preset >= 0 && g_running_preset == g_fast_preset) {
            int old = g_dns, p = g_running_preset, ms, s = 0, es;
            /* engine on: hybrid DNS lets the probes through; >20% rule inside */
            if (pick_dns() == CANCELLED) {
                g_deferred |= DEF_DNS;      /* a command came: measured on a later pass */
                log_line("fast start: DNS measurement interrupted, done later");
                return;
            }
            if (startplan_dns_restart(old, g_dns, g_running_preset, g_fast_preset) && !g_quitting) {
                log_line("fast start: DNS %d clearly faster than %d, restarting preset %d", g_dns, old, p);
                show_restarting(p);
                es = ENGINE_TRY(p);
                if (es == ENGINE_START_OK) s = targets_score(&ms);
                if (es == ENGINE_START_OK && s >= g_ntargets) {
                    set_reason(WHY_KNOWN_NET);
                    announce(p, g_ntargets);
                } else if (es == ENGINE_START_CANCELLED || s == CANCELLED) {
                    /* the engine is stopped (cancelled start) or unverified:
                     * not re-armed - the step needs the fast start's preset
                     * running; the queued command finishes the restart */
                    set_reason(WHY_DNS_SWITCH);
                    scan_interrupted_restart("restart after the DNS switch", p);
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
 * Rescan, automatic mode and a profile choice end a pause, as they do
 * normally (there they start protection at once; here the start after the
 * answer does).
 * Returns 1 when the command was handled here.
 */
static void held_unpause(void) {
    if (!g_paused) return;
    g_paused = 0;
    log_line("resumed by the command (start still held: conflicting service)");
    set_state_x(ST_STARTING, 0, SF_CONFLICT, CONFLICT_STATUS, CONFLICT_DETAIL);
}

static int held_while_conflict(LONG cmd, LONG arg) {
    switch (cmd) {
    case CMD_RESCAN:
        log_line("start held (conflicting service): rescan ignored, the start follows the answer");
        held_unpause();
        return 1;
    case CMD_AUTO:
        g_auto = 1;
        config_save();
        log_line("start held (conflicting service): automatic mode saved");
        held_unpause();
        return 1;
    case CMD_SELECT:
        if (arg >= 0 && arg < PRESET_COUNT) {
            g_auto = 0;
            g_preset = (int)arg;
            config_save();
            log_line("start held (conflicting service): preset %ld saved", arg);
            held_unpause();
        }
        return 1;
    case CMD_RESUME:
        if (g_paused) {
            g_paused = 0;
            pause_forget();
            log_line("resumed (start still held: conflicting service)");
            set_state_x(ST_STARTING, 0, SF_CONFLICT, CONFLICT_STATUS, CONFLICT_DETAIL);
        }
        return 1;
    case CMD_TESTSITE: {
        wchar_t raw[256], host[128];
        EnterCriticalSection(&g_lock);
        wcscpy(raw, g_site_req);
        LeaveCriticalSection(&g_lock);
        site_begin(raw);
        site_result(SR_CONFLICT, L"%ls test edilmedi: önce çakışan hizmet sorusunu yanıtlayın",
                    probe_normalize_host(raw, host, 128) ? site_display(raw, host) : L"Site");
        return 1;
    }
    default:
        return 0;
    }
}

/* ---------- timed pause (3.0.0, ctlrules.h) ---------- */
static unsigned long long utc_now(void) {
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return u.QuadPart;
}

/* g_ui.pause_until (and the other threads' mirror) from the timer, on every
 * pass of the loop and after each pause command: a changed wall clock is
 * followed within CTL_PAUSE_POLL_MS. */
static void pause_ui_sync(void) {
    unsigned long long w = ctl_pause_wall(&g_pause, g_paused, GetTickCount64(), utc_now());
    int changed;
    InterlockedExchange(&g_pause_timed, w != 0);
    EnterCriticalSection(&g_lock);
    if (g_ui.kind != ST_PAUSED) w = 0;
    w = ctl_pause_wall_keep(g_ui.pause_until, w);
    changed = g_ui.pause_until != w;
    g_ui.pause_until = w;
    LeaveCriticalSection(&g_lock);
    if (changed) ui_refresh();
}

/* EV type=pause (format: app.h). */
static void ev_pause(const char *act, long minutes, unsigned long long late_ms, int held) {
    ev_line_t e;
    ev_begin(&e, "pause");
    ev_str(&e, "act", act);
    if (!strcmp(act, "start")) {
        ev_int(&e, "min", minutes);
    } else {
        ev_int(&e, "late", (long)(late_ms / 1000u > 0x7FFFFFFFull ? 0x7FFFFFFF : late_ms / 1000u));
        ev_int(&e, "held", held);
    }
    log_line("%s", ev_end(&e));
}

/* CMD_PAUSE (timed 0) and CMD_PAUSE_FOR (timed 1, minutes = arg). */
static void pause_command(int timed, LONG minutes, int interrupted) {
    switch (ctl_pause_cmd(&g_pause, g_paused, timed, (long)minutes, GetTickCount64())) {
    case CTL_PCMD_REFUSE:
        /* refused like any other refused command */
        log_line("pause: %ld minute(s) out of range (%d-%d), ignored", (long)minutes, CTL_PAUSE_MIN_MINUTES,
                 CTL_PAUSE_MAX_MINUTES);
        if (interrupted) finish_interrupted_scan();
        return;
    case CTL_PCMD_IGNORE:
        log_line("pause: already paused, ignored");
        return;
    case CTL_PCMD_UNTIME:
        log_line("pause: timer cleared, paused until resumed");
        pause_ui_sync();
        return;
    case CTL_PCMD_RETIME:
        log_line("pause: timer set again, %ld minute(s) from now", (long)minutes);
        ev_pause("start", minutes, 0, 0);
        pause_ui_sync();
        return;
    case CTL_PCMD_PAUSE:
        break;
    }
    g_paused = 1;
    engine_stop();
    probe_flush_dns_cache();
    if (timed) log_line("paused for %ld minute(s)", (long)minutes);
    else log_line("paused");
    set_state(ST_PAUSED, L"Duraklatıldı", L"Açmak için düğmeye basın");
    if (timed) ev_pause("start", minutes, 0, 0);
    pause_ui_sync();
}

/*
 * The controller loop's look at the timer when no command waits. The end of
 * a timed pause is exactly a user's "Devam et" in the same state (CMD_RESUME,
 * or held_while_conflict's CMD_RESUME while the conflict question is open).
 * Returns 1 when the pause ended here; *wait_ms: the loop's longest wait
 * while the timer runs (CTL_PAUSE_NO_WAIT otherwise).
 */
static int pause_timer_check(DWORD *wait_ms) {
    unsigned long w;
    unsigned long long late;
    ctl_pdue_t d = ctl_pause_due(&g_pause, g_paused, g_conflict_wait != 0, g_quitting != 0, GetTickCount64(), &w,
                                 &late);
    *wait_ms = (DWORD)w;
    if (d != CTL_PDUE_RESUME && d != CTL_PDUE_RESUME_HELD) {
        pause_ui_sync();
        return 0;
    }
    ev_pause("timeout", 0, late, d == CTL_PDUE_RESUME_HELD);
    g_paused = 0;
    if (d == CTL_PDUE_RESUME_HELD) {
        log_line("pause timer ran out (start still held: conflicting service)");
        set_state_x(ST_STARTING, 0, SF_CONFLICT, CONFLICT_STATUS, CONFLICT_DETAIL);
        pause_ui_sync();
        return 1;
    }
    pause_ui_sync();
    cancel_reset_if_idle();
    control_forget();        /* as a click: a fresh look at the link */
    set_activity("start");
    log_line("pause timer ran out: resumed");
    set_reason(WHY_PAUSE_TIMEOUT);
    if (g_auto) auto_start(WHY_PAUSE_TIMEOUT); else manual_start(g_preset);
    return 1;
}

/* ---------- removing a user site (3.0.0) ---------- */
static void site_retry_drop(LONG cmd);

/* CMD_SITE_REMOVE. site_waiting: a site test waits to be repeated after this
 * command; returns it, 0 when that test was of the removed site (dropped: a
 * repeat would add the site again when a preset opens it). */
static int site_remove_command(LONG slot, int site_waiting) {
    wchar_t raw[256], host[CTL_HOST_CAP], removed[CTL_HOST_CAP];
    const wchar_t *name;
    int r;
    raw[0] = 0;
    EnterCriticalSection(&g_lock);
    if (slot >= 0 && slot < CMD_QUEUE && g_rm_used[slot]) {
        wcscpy(raw, g_rm_req[slot]);
        g_rm_used[slot] = 0;
    }
    LeaveCriticalSection(&g_lock);
    /* the add path's form (the row holds it whole already); a text that
     * does not normalise is compared as sent - it matches no watched name */
    name = probe_normalize_host(raw, host, CTL_HOST_CAP) ? host : raw;
    r = targets_remove(name, removed, CTL_HOST_CAP);
    log_line("site remove: %s", r == TARGETS_RM_DONE ? "removed" : r == TARGETS_RM_BUILTIN ? "refused (built-in)"
                                : r == TARGETS_RM_ABSENT ? "not watched, nothing changed" : "not saved");
    if (r == TARGETS_RM_DONE && site_waiting) {
        wchar_t th[CTL_HOST_CAP];
        if (probe_normalize_host(g_site_retry, th, CTL_HOST_CAP) && ctl_host_eq(th, removed)) {
            site_retry_drop(CMD_SITE_REMOVE);
            return 0;
        }
    }
    return site_waiting;
}

/* ---------- repeating an interrupted site test ---------- */
/* Runs one site test (paused: the check without the engine). 1 when a
 * command interrupted it (not on exit). */
static int site_run(const wchar_t *h) {
    int interrupted;
    if (g_paused) {
        interrupted = site_test_plain(h, 0);   /* nothing is started while paused */
    } else if (netgate_managed(&g_gate)) {
        interrupted = site_test_plain(h, 1);   /* ... nor on a managed network */
        if (!interrupted && g_scan_aborted && !g_quitting) {
            /* the test cancelled a start (e.g. a rescan's re-check of the
             * managed state): it is finished as any other (otherwise
             * "Bağlantı kontrol ediliyor…" stayed with no engine and the
             * controller never idle). Its prelude re-checks the managed state
             * - one network-kind round - and shows it, or starts normally if
             * the network was left. An interrupted RESTART is finished as a
             * scan: restart_redo would start its preset without that check.
             * Nothing here runs a site test again. */
            if (g_scan_aborted == SCAN_ABORT_RESTART) InterlockedExchange(&g_scan_aborted, SCAN_ABORT_FULL);
            log_line("site test on a managed network: the interrupted start is finished (its prelude re-checks)");
            finish_interrupted_scan();
        }
    } else {
        set_reason(WHY_SITE_TEST);
        interrupted = site_test(h) == SITE_INTERRUPTED;
    }
    return interrupted && !g_quitting;
}

/* The test of the entry being handled (or a repetition) gave way to a
 * command: keep it for after that command, its ticket held. */
static void site_retry_hold(const wchar_t *h) {
    wchar_t host[128];
    if (!probe_normalize_host(h, host, 128)) return;
    wcsncpy(g_site_retry, h, 255);
    g_site_retry[255] = 0;
    wcsncpy(g_site_retry_show, site_display(h, host), 127);
    g_site_retry_show[127] = 0;
    g_site_retry_on = 1;
    if (g_cur_ticket && !g_site_held) {    /* the entry's own ticket waits for the real end */
        g_site_held = g_cur_ticket;
        g_cur_ticket = 0;
    }
    log_line("site test: interrupted, repeated after the command");
    site_result(SR_HELD, L"%ls testi başka bir işlem için durduruldu; ardından yeniden denenecek", g_site_retry_show);
}

/*
 * Commands after which an interrupted site test is NOT repeated: pause (the
 * user stopped everything), another site test (it replaces this one), and
 * rescan / automatic mode / profile choice (they change what the test would
 * run against and start their own search). Exit never repeats it. Repeated
 * after: payment and autostart toggles, update (when it fails), resume.
 */
/* A valid timed pause is a pause (a refused one changes nothing); a site
 * removal drops the test only when it is of the removed site
 * (site_remove_command). */
static int site_retry_dropped_by(LONG cmd, LONG arg) {
    return cmd == CMD_PAUSE || cmd == CMD_TESTSITE || cmd == CMD_RESCAN || cmd == CMD_AUTO ||
           cmd == CMD_SELECT || cmd == CMD_SITE_CANCEL || (cmd == CMD_PAUSE_FOR && ctl_pause_minutes_ok((long)arg));
}

static void site_retry_drop(LONG cmd) {
    g_site_retry_on = 0;
    log_line("site test: not repeated (%s)", cmd_name(cmd));
    site_result(cmd == CMD_SITE_CANCEL ? SR_CANCELLED : SR_INTERRUPTED, L"%ls testi yarıda kesildi", g_site_retry_show);
    site_release();
}

/* After the interrupting command (and anything it finished): run the test
 * again from its start, unless yet another command is waiting - then the
 * next one decides. */
static void site_retry_after_command(void) {
    wchar_t h[256];
    int again;
    if (cmd_pending()) return;
    wcscpy(h, g_site_retry);
    g_site_retry_on = 0;
    cancel_reset_if_idle();
    set_activity("site test");
    log_line("site test: repeated after the command");
    g_site_again = 1;
    again = site_run(h);
    g_site_again = 0;
    if (again) site_retry_hold(h);
    else site_release();
}

/* ---------- controller thread ---------- */
/* The window's state for ctl_idle_check (controller thread: it writes g_ui.kind). */
static int shown_class(void) {
    switch (g_ui.kind) {
    case ST_ACTIVE: case ST_PARTIAL: case ST_STANDBY: return CTL_SHOWN_DECIDED;
    case ST_OFFLINE:                                  return CTL_SHOWN_OFFLINE;
    case ST_ERROR:                                    return CTL_SHOWN_ERROR;
    default:                                          return CTL_SHOWN_BUSY;
    }
}

/* What a command's handling is called in the "served after" line of the
 * command that interrupts it. */
static const char *cmd_activity(LONG c) {
    switch (c) {
    case CMD_RESCAN: case CMD_AUTO:           return "scan";
    case CMD_SELECT:                          return "profile start";
    case CMD_RESUME: case CMD_CONFLICT_DONE:  return "start";
    case CMD_TESTSITE:                        return "site test";
    case CMD_PAYMENT:                         return "restart";
    case CMD_AUTOSTART:                       return "autostart";
    case CMD_UPDATE:                          return "update";
    case CMD_UPDATE_CHECK:                    return "update check";
    case CMD_AUTOUPDATE:                      return "setting";
    case CMD_PAUSE: case CMD_PAUSE_FOR:       return "pause";
    case CMD_NETGATE_RUN:                     return "start";
    case CMD_REPORT:                          return "report";
    case CMD_SITE_REMOVE:                     return "site removal";
    case CMD_AUTOSTART_OFFERED:               return "setting";
    case CMD_SITE_CANCEL:                     return "site test";
    default:                                  return "command";
    }
}

/*
 * Handles a network change seen by the loop (g_net_pending). Gives way to a
 * command at any point - while the change settles or during its probes -
 * and then leaves the change pending: the loop comes back to it after the
 * command. Returns 0 to stop the controller (exit).
 */
static int network_change(OVERLAPPED *ov, HANDLE *notify_h) {
    /* Let DHCP/DNS settle, and fold a burst of address changes (VPN,
     * Hyper-V/WSL/Docker adapters, IPv4 + IPv6 arriving one by one) into
     * one check: wait until 4 s pass without another change, 20 s at most. */
    DWORD settle_start = GetTickCount();
    int changes = 1, wake = g_net_wake, c, h;
    for (;;) {
        HANDLE sw[3];
        DWORD left = 20000 - (GetTickCount() - settle_start), sr;
        sw[0] = g_quit_event;
        sw[1] = g_net_event;
        sw[2] = g_cmd_event;
        if ((int)left <= 0) break;
        sr = WaitForMultipleObjects(3, sw, FALSE, left < 4000 ? left : 4000);
        if (sr == WAIT_OBJECT_0 || g_quitting) return 0;
        if (sr == WAIT_OBJECT_0 + 2) {
            SetEvent(g_cmd_event);        /* auto-reset: give it back to the loop */
            log_line("network change: a command first, the change stays pending");
            return 1;
        }
        if (sr != WAIT_OBJECT_0 + 1) break;
        ResetEvent(g_net_event);
        smart_network_peek_drop();   /* a new change: the peek looks again */
        NotifyAddrChange(notify_h, ov);
        control_forget();
        changes++;
    }
    log_line("network change detected (%d event(s))%s", changes, wake ? ", after sleep" : "");
    g_netchange_tick = GetTickCount64();
    set_reason(wake ? WHY_WAKE : WHY_NETWORK);
    network_identify();
    if (g_dns_hybrid) load_block_ips();   /* this network's, not the last one's */
    if (netgate_managed(&g_gate)) {
        /* still the managed network (another id resets the gate): every
         * network event re-checks the managed state (netgate.h) */
        int m = managed_recheck("network");
        if (m == CANCELLED) { log_line("network change: check interrupted by a command, still pending"); return 1; }
        net_handled();
        if (m != 1) InterlockedExchange(&g_scan_aborted, 0);   /* the managed state replaces it */
        if (m == 1) {
            set_reason(WHY_NETGATE_LEFT);
            if (g_auto) auto_start(WHY_NETGATE_LEFT); else manual_start(g_preset);
        }
        return 1;
    }
    c = control_ok();
    if (c == CANCELLED) { log_line("network change: check interrupted by a command, still pending"); return 1; }
    if (!c) {
        net_handled();
        InterlockedExchange(&g_scan_aborted, 0);   /* offline replaces an interrupted start */
        engine_stop();
        link_down_offline("network");   /* offline, then the network-kind diagnosis */
        return 1;
    }
    /* still fine: stay quiet (no balloon for every address change); a known
     * network gets its learned preset before a full scan. The watchdog's
     * state is compared with the network it was stored for (not with
     * network_identify's change flag: identify_if_changed may have seen the
     * change earlier): another network's grace, hold and streak are dropped,
     * and its partial mode (score, window text) is not judged here - a start
     * follows and announces this network's state. */
    if (!ctl_watch_net(&g_watch, smart_network_id()) && g_ui.kind == ST_PARTIAL) {
        log_line("network change: partial mode was decided on another network, starting");
        h = 0;
    } else {
        /* ctl_idle_check: only a decision in force is checked for health. A
         * state without one starts once: offline, a retried error, a leftover
         * busy state, an interrupted start (e.g. one that ended for this very
         * change, ctl_scan_go) or the managed state of another network (this
         * id reset the gate: nothing runs here yet). An error only a click
         * retries stays. */
        switch (ctl_idle_check(shown_class(), g_ui.retry_due, g_scan_aborted != 0)) {
        case CTL_CHK_HOLD:
            log_line("network change: an error only a click retries is shown, nothing started");
            net_handled();
            return 1;
        case CTL_CHK_START:
            log_line("network change: no decision in force (state %d%s), starting", (int)g_ui.kind,
                     g_scan_aborted ? ", an interrupted start" : "");
            h = 0;
            break;
        default:
            h = health_ok(1);
            break;
        }
    }
    if (h == CANCELLED) { log_line("network change: check interrupted by a command, still pending"); return 1; }
    net_handled();
    /* 3.1.0 A4: a standby that stays standby after the check (another
     * network included) is the one exit without a decision: its success
     * brings the short standby interval back, as a good watchdog round does */
    if (h) g_sb_backoff = ctl_standby_backoff(g_sb_backoff, CTL_SB_ROUND_OK, 0);
    if (!h) { if (g_auto) auto_start(wake ? WHY_WAKE : WHY_NETWORK); else manual_start(g_preset); }
    return 1;
}

/* ---------- the diagnostic report (report.h), controller thread ---------- */

static int report_age(ULONGLONG tick) {      /* seconds + 1, 0 = never */
    ULONGLONG s;
    if (!tick) return 0;
    s = (GetTickCount64() - tick) / 1000u;
    return s > 0x7FFFFFF0ull ? 0x7FFFFFF0 : (int)s + 1;
}

static int report_tri(int known, int yes) {
    return !known ? REPORT_TRI_UNKNOWN : yes ? REPORT_TRI_YES : REPORT_TRI_NO;
}

/*
 * The ONE mapping from the app's state to report_in_t. Only numbers, flags
 * and indexes - never a name, an address or a network id. dns_forged is
 * only ever YES (learned block pages), never NO. ipv6 is a local route
 * look-up (ipv6_route_tri: nothing sent). The provider and the latency with
 * / without the engine are not in the report: only the self-test measures
 * the latency, and nothing names the provider. udp_clean_ok / doh_ok: M1
 * (3.1.0), this network's last DoH measurement.
 */
static void report_fill(report_in_t *in) {
    ui_state_t ui;
    EnterCriticalSection(&g_lock);   /* a snapshot; nothing slow under the lock */
    memcpy(&ui, &g_ui, sizeof(ui));
    LeaveCriticalSection(&g_lock);
    memset(in, 0, sizeof(*in));

    in->ver_major = TURKISHDPI_VER_MAJOR;
    in->ver_minor = TURKISHDPI_VER_MINOR;
    in->ver_patch = TURKISHDPI_VER_PATCH;
#ifdef _WIN64
    in->arch = REPORT_ARCH_X64;
#else
    in->arch = REPORT_ARCH_X86;
#endif
    {
        typedef LONG (WINAPI *rtl_version_fn)(OSVERSIONINFOW *);
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        rtl_version_fn ver = nt ? (rtl_version_fn)(void *)GetProcAddress(nt, "RtlGetVersion") : NULL;
        OSVERSIONINFOW v;
        ZeroMemory(&v, sizeof(v));
        v.dwOSVersionInfoSize = sizeof(v);
        if (ver && ver(&v) == 0) {
            in->win_major = (int)v.dwMajorVersion;
            in->win_minor = (int)v.dwMinorVersion;
            in->win_build = (int)v.dwBuildNumber;
        }
    }
    in->elevated = shell_user_same() == 1;

    switch (ui.kind) {
    case ST_STARTING: in->state = REPORT_STATE_STARTING; break;
    case ST_SCANNING: in->state = REPORT_STATE_SCANNING; break;
    case ST_ACTIVE:   in->state = REPORT_STATE_ACTIVE; break;
    case ST_PARTIAL:  in->state = REPORT_STATE_PARTIAL; break;
    case ST_STANDBY:  in->state = REPORT_STATE_STANDBY; break;
    case ST_PAUSED:   in->state = REPORT_STATE_PAUSED; break;
    case ST_ERROR:    in->state = REPORT_STATE_ERROR; break;
    case ST_OFFLINE:  in->state = REPORT_STATE_OFFLINE; break;
    case ST_MANAGED:  in->state = REPORT_STATE_NOT_HERE; break;
    default:          in->state = REPORT_STATE_OTHER; break;
    }
    in->reason = (int)g_reason_why;
    in->mode = g_auto ? REPORT_MODE_AUTO : REPORT_MODE_MANUAL;
    in->paused = g_paused != 0;
    /* L2: nothing verifies the method; unknown until this network's reach
     * state is loaded */
    in->unverified = g_reach_n <= 0 ? REPORT_TRI_UNKNOWN : ui.reach_empty ? REPORT_TRI_YES : REPORT_TRI_NO;

    if (g_nk_last.valid) {
        const netkind_facts_t *f = &g_nk_last.f;
        unsigned long long ids[NETKIND_MAX_CTL];
        int grp[NETKIND_MAX_CTL], n = f->nctl < 0 ? 0 : f->nctl > NETKIND_MAX_CTL ? NETKIND_MAX_CTL : f->nctl;
        if (n > REPORT_MAX_CTL) n = REPORT_MAX_CTL;
        in->netkind = g_nk_last.kind;
        in->hint_bits = g_nk_last.hint;
        in->captive = f->captive;
        in->clock = f->clock;
        in->proxy_autodetect = f->proxy_autodetect;
        in->proxy_pac = f->proxy_pac;
        in->proxy_manual = f->proxy_manual;
        in->proxy_local = f->proxy_local;
        in->proxy_unknown = f->proxy_unknown;
        in->net_up = f->net_up;
        in->nsites = n;
        for (int i = 0; i < n; i++) ids[i] = f->ctl[i].issuer_id;
        netgate_issuer_groups(ids, n, grp);   /* numbers only; the hashes stay here */
        for (int i = 0; i < n; i++) {
            in->site[i].seen = 1;
            in->site[i].https = f->ctl[i].https;
            in->site[i].cert_flags = f->ctl[i].cert_flags;
            in->site[i].root = f->ctl[i].root;
            in->site[i].dns_poison = f->ctl[i].dns_poison;
            in->site[i].issuer_group = grp[i];
            if (!in->av_vendor && f->ctl[i].av >= 0) in->av_vendor = f->ctl[i].av + 1;
        }
        in->netkind_runs = g_gate.phase == NG_MANAGED ? 2 : 1;
    }
    in->managed_override = report_tri(1, g_gate.override_on);

    in->dns_hybrid = g_dns_hybrid != 0;
    in->dns_resolver = g_dns >= 0 && g_dns < DNS_SERVER_COUNT ? g_dns + 1 : 0;
    /* this network's block pages (block_ips_get reloads them after a
     * network change; 0 while that network's learning has not run). The
     * system resolver's forgery is known from them (M1: discord.com, M1's
     * name, is one of the learning's canaries); no block page learned does
     * not prove the opposite */
    in->dns_block_count = block_ips_get(NULL, NULL);
    if (in->dns_block_count > 0) in->dns_forged = REPORT_TRI_YES;
    m1_report(smart_network_id(), &in->udp_clean_ok, &in->doh_ok);

    {
        int alive = g_running_preset >= 0 && engine_alive();
        in->engine_running = report_tri(1, alive);
        /* engine_start returns OK only after "Filter activated" */
        in->filter_open = report_tri(1, alive);
        in->active_method = alive ? g_running_preset + 1 : 0;
        /* the engine's counters (STATS) since it started: buckets only */
        in->counters_known = alive && ui.st_known;   /* "bilinmiyor" until the first STATS line */
        in->cnt_packets = ui.st_packets;
        in->cnt_https = ui.st_https;
        in->cnt_http = ui.st_http;
        in->cnt_dns = ui.st_dns;
    }
    in->fast_start = g_fast_preset >= 0;
    for (int p = 0; p < PRESET_COUNT && in->nmethods < REPORT_MAX_METHODS; p++) {
        int cls, trials, ok, ms;
        if (!smart_rec(p, &cls, &trials, &ok, &ms) || trials <= 0) continue;   /* tried on this network only */
        in->method[in->nmethods].index = p;
        in->method[in->nmethods].cls = cls;
        in->method[in->nmethods].trials = trials;
        in->method[in->nmethods].ok = ok;
        in->method[in->nmethods].ms = ms;
        in->nmethods++;
    }
    {
        int nreq = ui.nreq > 0 && ui.nreq <= ui.ntargets ? ui.nreq : ui.ntargets;
        if (nreq > PROBE_MAX_HOSTS) nreq = PROBE_MAX_HOSTS;
        in->ntargets = nreq < REPORT_MAX_TARGETS ? nreq : REPORT_MAX_TARGETS;
        for (int i = 0; i < in->ntargets; i++) {
            in->target[i].result = ui.target_ok[i] == 1 ? REPORT_RES_OK
                                 : ui.target_ok[i] == 0 ? REPORT_RES_FAIL : REPORT_RES_NOT_TRIED;
            in->target[i].ms = ui.target_ok[i] == 1 ? ui.target_ms[i] : 0;
        }
        for (int i = nreq; i < ui.ntargets && i < PROBE_MAX_HOSTS; i++) {
            in->user_sites++;
            in->user_sites_open += ui.target_ok[i] == 1;
        }
    }
    if (g_last_site.valid) {
        in->has_last_test = 1;
        in->last_diag = g_last_site.diag;
        in->last_https = g_last_site.https;
        in->last_outcome = g_last_site.out;
    }
    in->driver_error = (int)ui.driver_err;
    {
        int b, s;
        engine_reset_distance(&b, &s);
        in->reset_known = b >= 0;          /* 0 hops is a distance, not "unknown" */
        in->reset_hops = b >= 0 ? b : 0;
        in->server_known = s >= 0;
    }
    in->payment_protection = g_payment_protect != 0;
    in->autostart = autostart_enabled() == 1;
    in->auto_update = g_auto_update != 0;
    in->watchdog_min = g_watchdog_min;
    in->age_last_scan_s = report_age(g_scan_ticks[0]);
    in->age_last_netchange_s = report_age(g_netchange_tick);
    in->rivals = ui.rival[0] ? 1 : 0;
    in->proxy_repaired = report_tri(1, g_proxy_repaired != 0);
    in->ipv6 = ipv6_route_tri();
    {
        ULONGLONG now = GetTickCount64();
        for (int i = 0; i < 8; i++)   /* watchdog, network-change and user rescans only */
            if (g_rescan_ticks[i] && now - g_rescan_ticks[i] < 3600000ull) in->rescans_1h++;
    }
}

/* The text the UI takes (app_report_take); g_lock guards the pointer only. */
static wchar_t *g_report_text;

wchar_t *app_report_take(void) {
    wchar_t *t;
    EnterCriticalSection(&g_lock);
    t = g_report_text;
    g_report_text = NULL;
    LeaveCriticalSection(&g_lock);
    return t;
}

/* CMD_REPORT: build the report from the controller's own state (never from
 * the log), convert it to UTF-16 and hand it to the UI thread. Nothing is
 * written to disk or sent anywhere. */
static void report_make(void) {
    report_in_t in;
    char *u8 = (char *)HeapAlloc(GetProcessHeap(), 0, REPORT_MAX);
    wchar_t *w = NULL, *old;
    int n, wn;
    HWND h;
    if (!u8) { log_line("report: out of memory"); return; }
    report_fill(&in);
    n = report_build(&in, u8, REPORT_MAX);
    wn = n > 0 ? MultiByteToWideChar(CP_UTF8, 0, u8, n, NULL, 0) : 0;
    if (wn > 0) w = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, ((size_t)wn + 1) * sizeof(wchar_t));
    if (w) {
        MultiByteToWideChar(CP_UTF8, 0, u8, n, w, wn);
        w[wn] = 0;
    }
    HeapFree(GetProcessHeap(), 0, u8);
    if (!w) { log_line("report: not built"); return; }
    EnterCriticalSection(&g_lock);
    old = g_report_text;
    g_report_text = w;
    LeaveCriticalSection(&g_lock);
    if (old) HeapFree(GetProcessHeap(), 0, old);   /* an earlier one the UI never took */
    log_line("report: built (%d bytes), handed to the window", n);
    h = ui_hwnd();
    if (h) PostMessageW(h, WM_REPORT, 0, 0);
}

/* ---------- the attention check (3.1.0 A4) ----------
 * The loop woke for g_attn_event (the window was shown). Gathers
 * ctl_attention's inputs; on acceptance the round the deadline would run
 * runs now: g_wd_next = the old due, so wd_ran makes the next one old due +
 * interval (ctl_wd_next, marked kept) - the same rounds per hour. Returns 1
 * when the caller goes on into the watchdog as at the deadline, 0 refused
 * (nothing changed, nothing logged). Controller thread only. */
static ULONGLONG g_attn_last;   /* the end of the last pulled-forward round, 0 never */
static int g_attn_pulled;       /* that round is running: g_attn_last is stamped at the loop top */

static int attention_take(void) {
    ctl_attn_t in;
    int kind;
    memset(&in, 0, sizeof(in));
    EnterCriticalSection(&g_lock);   /* a copy only: nothing waits under it */
    kind = (int)g_ui.kind;
    LeaveCriticalSection(&g_lock);
    in.now = GetTickCount64();
    in.wd_due = g_wd_due;
    in.interval_ms = wd_interval();
    in.round_tick = g_round_tick;
    in.attn_last = g_attn_last;
    in.show_tick = (unsigned long long)InterlockedCompareExchange64(&g_attn_show, 0, 0);   /* atomic read */
    in.decided = kind == ST_ACTIVE || kind == ST_PARTIAL || kind == ST_STANDBY;
    in.paused = g_paused != 0;
    in.conflict = g_conflict_wait != 0;
    in.net_pending = network_change_pending();
    in.start_due = g_start_due != NULL;
    in.aborted = g_scan_aborted != 0;
    in.managed = netgate_managed(&g_gate) != 0;
    /* reach_required reads the ini on a network switch: only when the
     * cheaper gates passed (it never changes a decision taken above) */
    in.required = in.decided && !in.paused && !in.conflict && !in.net_pending && !in.start_due && !in.aborted &&
                  !in.managed ? reach_required() : 0;
    if (ctl_attention(&in) != CTL_ATTN_ACCEPT) return 0;
    g_attn_last = in.now;   /* moved to the round's end at the loop top (g_attn_pulled) */
    g_attn_pulled = 1;
    g_wd_next = g_wd_due;   /* the round of this due runs now; the next keeps its phase */
    return 1;
}

static DWORD WINAPI controller(LPVOID unused) {
    OVERLAPPED ov;
    HANDLE notify_h = NULL;
    int fails = 0;
    DWORD last_crash = 0;
    (void)unused;

    ZeroMemory(&ov, sizeof(ov));
    ov.hEvent = g_net_event;
    NotifyAddrChange(&notify_h, &ov);

    network_identify();
    start_mark("controller up");
    /* Started by an update: the previous version waits for this - the
     * window exists (ui_init ran before this thread) and the controller
     * runs. Not "the internet works": the network may be down. */
    if (g_ready_event) {
        handover_signal(g_ready_event);
        g_ready_event = NULL;
        log_line("update: start confirmed to the previous version");
    }
    /* The logon task: its state is asked at once on a side thread (the
     * settings page), the migration (Program Files copy, schtasks) runs once
     * protection is on (deferred_run). */
    if (!g_selftest) {
        autostart_query_early();
        g_deferred |= DEF_AUTOSTART;
    }
    cancel_reset_if_idle();
    /* the previous version was in a timed pause (--start-paused-for N): the
     * same timer as CMD_PAUSE_FOR, N minutes from now (pause_until, the EV
     * line, the resume at the end). A start after an update never asks the
     * conflicting-service question (app_main skips the check), so this start
     * is always the paused branch below. */
    if (g_paused && g_hargs.start_paused_for > 0) {
        ctl_pause_cmd(&g_pause, 0, 1, (long)g_hargs.start_paused_for, GetTickCount64());
        log_line("start: timed pause handed over, %d minute(s) left", g_hargs.start_paused_for);
        ev_pause("start", g_hargs.start_paused_for, 0, 0);
    }
    if (g_conflict_wait) {
        /* quiet start, conflicting service: nothing starts (and nothing is
         * recorded) next to it until the question is answered */
        log_line("start: held until the conflicting-service question is answered");
        set_state_x(ST_STARTING, 0, SF_CONFLICT, CONFLICT_STATUS, CONFLICT_DETAIL);
    } else if (g_paused) {
        /* the previous version was paused when it updated itself
         * (--start-paused): paused it stays, as if nothing happened */
        log_line("start: paused (as before the update)");
        set_state(ST_PAUSED, L"Duraklatıldı", L"Açmak için düğmeye basın");
        pause_ui_sync();
    } else {
        set_activity("startup");
        startup_start();
    }
    if (g_selftest) selftest_finish();

    for (;;) {
        HANDLE w[5], eng;
        DWORD nw = 0, r, timeout, pause_wait, attn_i = MAXDWORD;
        LONG cmd, arg = 0;
        int have_eng;

        if (g_quitting) return 0;
        /* 3.1.0 A4: "one per interval" counts from the END of the pulled
         * round, as a scheduled round's next due does (ctl_attention). The
         * same tick ends the round for the kept due's shift (wd_arm): taken
         * here, before the deferred work and M1's DoH contact below (G4a) */
        if (g_attn_pulled) {
            g_attn_pulled = 0;
            g_attn_last = GetTickCount64();
            if (g_wd_ran_at) g_wd_ran_end = g_attn_last;
        }
        /* no start was interrupted: the start sequence is over - its network
         * yields and the bound's mark start from nothing (ctl_net_bounded) */
        if (ctl_net_yields_reset(g_scan_aborted != 0)) g_net_yields = g_walk_norec = g_yield_net = 0;
        /* deferred work only when nothing else waits: no command, no
         * network change (a change comes first; the work stays due) */
        if (g_deferred && !g_conflict_wait && !cmd_pending() && !network_change_pending()) {
            cancel_reset_if_idle();
            set_activity("deferred work");
            deferred_run();
            if (g_quitting) return 0;
        }
        /* M1's DoH contact: after the other deferred work, on the same terms
         * (no command, no network change of any class, no start due), once:
         * dohm_deferred clears g_dohm_due before the requests. It waits for
         * nothing of its own - whatever blocks it wakes the loop (a command,
         * a change, a start due keep the wait at 0; an engine start comes
         * through one of them) - so the watchdog's wd_arm() alone sets the
         * wait below, untouched by the up to 3 s spent here. */
        if (g_dohm_due && !g_deferred && !g_conflict_wait && !g_start_due && !cmd_pending() &&
            !network_change_pending() && !g_paused && g_running_preset >= 0 && engine_alive()) {
            cancel_reset_if_idle();
            set_activity("dns check");
            dohm_deferred();
            if (g_quitting) return 0;
        } else if (g_dohm_due && wcscmp(smart_network_id(), g_dohm_net) != 0) {
            dohm_deferred();                   /* drops it: no traffic */
        }
        set_activity(NULL);
        /* The invariant: "Bu ağda kapalı" is shown only while the gate holds
         * the managed state, and a managed gate never sits behind a state
         * that claims protection (active / partial / standby). A gate reset
         * under the shown state (a new network id) or the reverse would leave
         * the window wrong: a start puts it right (its prelude re-checks).
         * Offline / error with a managed gate are legitimate (no link, a
         * driver error). At most once a minute, so no state the start cannot
         * change makes a loop. */
        {
            static DWORD last_fix;
            int gm = netgate_managed(&g_gate) != 0, k = (int)g_ui.kind;
            int view = k == ST_MANAGED ? CTL_VIEW_MANAGED
                     : k == ST_ACTIVE || k == ST_PARTIAL || k == ST_STANDBY ? CTL_VIEW_PROTECTED
                     : k == ST_SCANNING || k == ST_STARTING ? CTL_VIEW_BUSY : CTL_VIEW_OTHER;
            /* ctl_managed_mismatch; a busy state counts only while nothing is
             * queued (a command or a change is handled next) */
            int bad = ctl_managed_mismatch(view, gm, !cmd_pending() && !network_change_pending());
            if (bad && !g_paused && !g_conflict_wait && !g_start_due &&
                (!last_fix || GetTickCount() - last_fix >= 60000u)) {
                last_fix = GetTickCount();
                if (!last_fix) last_fix = 1;
                log_line("controller: state %d shown, managed gate %d (code managed_mismatch): start", k, gm);
                g_start_due = "managed_mismatch";
            }
        }
        /* a timed pause that ran out ends here, as "Devam et" would; a queued
         * command comes first (it may pause again, resume or end the pause) */
        pause_wait = (DWORD)CTL_PAUSE_NO_WAIT;
        if (!cmd_pending() && pause_timer_check(&pause_wait)) continue;
        w[nw++] = g_cmd_event;
        w[nw++] = g_net_event;
        w[nw++] = g_resume_event;
        /* our own duplicate (SYNCHRONIZE): engine_stop on the UI thread at
         * exit may close g_engine.hProcess while we wait. Closed right after
         * the wait, so no path out of this iteration keeps it. */
        eng = engine_wait_handle();
        have_eng = eng != NULL;
        if (eng) w[nw++] = eng;
        if (g_paused || g_conflict_wait) {
            timeout = INFINITE;
            wd_drop();
        } else if (g_ui.kind == ST_OFFLINE) {
            timeout = 30000;                                 /* the offline poll */
            wd_drop();
        } else if (netgate_managed(&g_gate)) {
            timeout = (DWORD)netgate_recheck_ms(&g_gate);   /* the managed state's re-check */
            wd_drop();
        } else {
            timeout = wd_arm();                              /* the watchdog's absolute deadline */
            /* 3.1.0 A4: the window was shown - last, commands, network,
             * resume and the engine win. Only here: the timeouts above are
             * relative (the offline poll, the managed re-check), so a wake
             * there would push them back; a show meanwhile stays set and is
             * judged (STALE once a round ran since) when this branch waits */
            if (g_attn_event) { attn_i = nw; w[nw++] = g_attn_event; }
        }
        if (!g_paused && !g_conflict_wait && g_net_pending) timeout = 0;   /* a change is still due */
        if (!g_paused && !g_conflict_wait && g_start_due) timeout = 0;     /* a start is due */
        if (pause_wait != (DWORD)CTL_PAUSE_NO_WAIT) timeout = pause_wait;  /* paused, timer running */

        r = WaitForMultipleObjects(nw, w, FALSE, timeout);
        if (eng) CloseHandle(eng);
        if (g_quitting) return 0;

        /* The address-change notification is consumed and re-armed exactly
         * once per completion, also while paused (it would spin otherwise).
         * The change itself stays pending (g_net_pending) until it has been
         * handled, also when a command comes in the same wake-up. */
        if (r == WAIT_OBJECT_0 + 1) {
            ResetEvent(g_net_event);
            smart_network_peek_drop();   /* a new change: the peek looks again */
            NotifyAddrChange(&notify_h, &ov);
            g_net_pending = 1;
            control_forget();
        }
        if (r == WAIT_OBJECT_0 + 2) {     /* resumed from sleep */
            smart_network_peek_drop();    /* the router may have changed while asleep */
            g_net_pending = 1;
            g_net_wake = 1;
            control_forget();
        }

        if ((cmd = cmd_pop(&arg)) != CMD_NONE) {
            /* Every start gives way to any queued command; a command that
             * does not replace the interrupted start must finish it
             * afterwards (finish_interrupted_scan), otherwise the engine
             * stays on whatever preset was being tried. CMD_TESTSITE keeps
             * the flag: site_test finishes the scan itself. */
            int interrupted = g_scan_aborted != 0;
            int site_waiting = g_site_retry_on;
            wd_restart();           /* as before: a command restarts the watchdog's interval */
            cancel_reset_if_idle();
            control_forget();       /* a click starts from a fresh look at the link */
            set_activity(cmd_activity(cmd));
            if (site_waiting && site_retry_dropped_by(cmd, arg)) {
                site_retry_drop(cmd);
                site_waiting = 0;
            }
            if (cmd != CMD_TESTSITE) {
                g_abort_kind_saved = g_scan_aborted;
                InterlockedExchange(&g_scan_aborted, 0);
            }
            if (g_conflict_wait && held_while_conflict(cmd, arg)) {
                cmd_report_done();
                if (cmd_pending()) SetEvent(g_cmd_event);
                continue;
            }
            switch (cmd) {
            case CMD_CONFLICT_DONE:
                              /* the user answered the question (either way) */
                              log_line("conflicting-service question answered");
                              if (!g_conflict_wait) break;
                              InterlockedExchange(&g_conflict_wait, 0);
                              /* paused during the question: pause_command has
                               * already shown ST_PAUSED (a start after an update
                               * never asks the question) */
                              if (g_paused) log_line("paused meanwhile: protection starts on resume");
                              else startup_start();
                              break;
            case CMD_RESCAN:  g_paused = 0; set_reason(WHY_USER_RESCAN); auto_scan(); break;
            case CMD_AUTO:    g_auto = 1; g_paused = 0; config_save();
                              set_reason(WHY_USER_AUTO); auto_scan(); break;
            case CMD_SELECT:  if (arg >= 0 && arg < PRESET_COUNT) {
                                  /* a method chosen by hand on a managed network is the
                                   * same override, in memory for this network only */
                                  if (netgate_managed(&g_gate)) gate_user_override(0, "user_select_override");
                                  g_auto = 0; g_paused = 0; g_preset = (int)arg;
                                  set_reason(WHY_USER_PROFILE);
                                  config_save(); manual_start((int)arg);
                              } else {
                                  /* refused like any other refused command */
                                  log_line("select: preset %ld out of range, ignored", arg);
                                  if (interrupted) finish_interrupted_scan();
                              }
                              break;
            case CMD_PAUSE:   pause_command(0, 0, interrupted); break;
            case CMD_PAUSE_FOR: pause_command(1, arg, interrupted); break;   /* timed (3.0.0) */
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
                              pause_forget();
                              log_line("resumed");
                              set_reason(WHY_RESUME_PAUSE);
                              if (g_auto) auto_start(WHY_RESUME_PAUSE); else manual_start(g_preset);
                              break;
            /* commands that do not replace a scan finish it (see
             * finish_interrupted_scan for the rule, also in manual mode) */
            case CMD_AUTOSTART: /* never act on an unknown state: the early query first */
                              if (!autostart_known()) return 0;
                              {   /* -1: still unknown (the early query could not run) */
                                  int as = autostart_enabled();
                                  log_line("autostart: %s requested (task %s)", arg ? "on" : "off",
                                           as == 1 ? "present" : as == 0 ? "absent" : "unknown");
                              }
                              autostart_set((int)arg);
                              if (interrupted) finish_interrupted_scan();
                              break;
            case CMD_UPDATE:  /* Never next to the conflict question. The
                               * update thread posts UPD_CMD_AUTO only when the
                               * controller was idle; if work came in between
                               * (an interrupted start, deferred work, a
                               * network change) it waits for the next quiet
                               * moment. A click finishes an interrupted start
                               * first (the download runs on the update thread,
                               * the install takes seconds). */
                              if (g_conflict_wait) {
                                  log_line("update: not while the conflicting-service question is open");
                                  break;
                              }
                              if (arg == UPD_CMD_AUTO && (interrupted || app_update_blocked())) {
                                  log_line("update: not now (work came in), later");
                                  if (interrupted) finish_interrupted_scan();
                                  break;
                              }
                              if (interrupted) finish_interrupted_scan_ex(0);
                              set_activity("update");
                              set_reason(WHY_UPDATE);
                              if (!update_command(arg) || g_quitting) return 0;
                              break;
            case CMD_UPDATE_CHECK:
                              update_check_request((int)arg);
                              if (interrupted) finish_interrupted_scan();
                              break;
            case CMD_AUTOUPDATE:
                              if ((arg != 0) != (g_auto_update != 0)) {
                                  g_auto_update = arg != 0;
                                  config_save();
                                  update_setting_changed();
                              }
                              if (interrupted) finish_interrupted_scan();
                              break;
            case CMD_TESTSITE: {
                wchar_t h[256];
                EnterCriticalSection(&g_lock);
                wcscpy(h, g_site_req);
                LeaveCriticalSection(&g_lock);
                if (site_cancel_queued()) {
                    /* 3.0.0: "İptal" came before the test began - it never runs.
                     * The EV line has codes only (no name); g_last_site is NOT
                     * updated: a test that never ran is not the diagnostic
                     * report's "last site test" (coordinator's decision). */
                    log_line("site test: cancelled before it began");
                    memset(&g_site_ev, 0, sizeof(g_site_ev));
                    ev_site_log("cancelled", 0);
                    site_skipped(h);
                    if (interrupted) finish_interrupted_scan();
                    break;
                }
                if (site_run(h)) site_retry_hold(h);
                break;
            }
            case CMD_NETGATE_RUN:   /* "Yine de çalıştır": this network, from now on */
                              if (!netgate_managed(&g_gate)) {
                                  log_line("netkind: user override ignored (not in the managed state)");
                                  if (interrupted) finish_interrupted_scan();
                                  break;
                              }
                              gate_user_override(1, "user_override");
                              g_paused = 0;
                              set_reason(WHY_NETGATE_USER);
                              if (g_auto) auto_start(WHY_NETGATE_USER); else manual_start(g_preset);
                              break;
            case CMD_REPORT:  report_make();
                              if (interrupted) finish_interrupted_scan();
                              break;
            case CMD_SITE_REMOVE:   /* 3.0.0: Sitelerim "sil"; never a rescan (user
                                     * sites do not decide which method runs) */
                              site_waiting = site_remove_command(arg, site_waiting);
                              if (interrupted) finish_interrupted_scan();
                              break;
            case CMD_AUTOSTART_OFFERED:   /* 3.0.0 home: asked once per installation */
                              config_autostart_offered();
                              if (interrupted) finish_interrupted_scan();
                              break;
            case CMD_SITE_CANCEL: /* 3.0.0 Site kontrolü "İptal": posting it interrupted the
                                   * test (site_test restored what ran before and the test
                                   * was held); site_retry_dropped_by dropped it above.
                                   * Nothing else to do; a scan it interrupted finishes. */
                              log_line("site test: cancel requested");
                              if (interrupted) finish_interrupted_scan();
                              break;
            default: break;
            }
            cmd_report_done();             /* whatever the outcome, effects written */
            if (site_waiting && g_site_retry_on && !g_quitting) site_retry_after_command();
            if (cmd_pending()) SetEvent(g_cmd_event);   /* more queued: come back at once */
            continue;
        }
        /* paused, or waiting for the conflict answer: no network, crash or
         * watchdog handling (nothing runs; a resume or the answer starts
         * with a start prelude, which identifies the network anyway) */
        if (g_paused || g_conflict_wait) {
            net_handled();
            g_start_due = NULL;            /* a resume or the answer starts anyway */
            continue;
        }
        if (g_net_pending) {
            cancel_reset_if_idle();
            set_activity("network check");
            /* the standby back-off is not touched here: what network_change
             * ends in clears it (a start's announce / standby decision, a
             * successful health check; see ctl_standby_backoff) */
            if (!network_change(&ov, &notify_h)) return 0;
            continue;
        }
        if (g_start_due) {                 /* announce's guard or the managed invariant */
            const char *why = g_start_due;
            g_start_due = NULL;
            cancel_reset_if_idle();
            set_activity("start");
            log_line("controller: a start is due (code %s)", why);
            set_reason(WHY_SELF_CHECK);
            if (g_auto) auto_scan(); else manual_start(g_preset);
            continue;
        }
        if (r == WAIT_OBJECT_0) continue;   /* the command event without a command */
        if (have_eng && r == WAIT_OBJECT_0 + 3) {
            /* ctl_crash_action: automatic mode restarts what ran under the
             * restart rule (kept only if every built-in target opens, else
             * the full scan); manual mode starts the user's preset again */
            int running = g_running_preset, p;
            DWORD now = GetTickCount();
            cancel_reset_if_idle();
            set_activity("engine restart");
            log_line("engine exited unexpectedly");
            set_reason(WHY_CRASH);
            engine_stop();
            /* crashes count only when they come close together */
            fails = (last_crash && now - last_crash < 10u * 60000u) ? fails + 1 : 1;
            last_crash = now;
            switch (ctl_crash_action(g_auto, fails, running, g_preset, PRESET_COUNT, &p)) {
            case CTL_CRASH_RESTART:
                log_line("engine restart: preset %d (crash %d), kept only if every target opens", p, fails);
                identify_if_changed("engine restart");
                restart_checked(p, 1, -1);
                break;
            case CTL_CRASH_MANUAL:
                manual_start(p);
                break;
            case CTL_CRASH_SCAN:
                fails = 0;
                auto_scan();
                break;
            default:
                set_state_x(ST_ERROR, 0, SF_NO_RETRY, L"Motor sürekli kapanıyor",
                          L"Otomatik moda geçin ya da TurkishDPI'ı yeniden başlatın");
                /* only a click retries: told once per entry (notify_hold),
                 * also with the window never shown (--tray) */
                notify_hold(L"TurkishDPI motoru sürekli kapanıyor",
                            L"Otomatik moda geçin ya da TurkishDPI'ı yeniden başlatın.");
                break;
            }
            continue;
        }
        /* the window was shown (3.1.0 A4): the next scheduled watchdog round
         * may run now instead (ctl_attention). A refusal changes nothing;
         * on acceptance the loop goes on into the watchdog below exactly
         * as at the deadline, and wd_ran keeps the old phase (g_wd_next). */
        if (attn_i != MAXDWORD && r == WAIT_OBJECT_0 + attn_i && !attention_take()) continue;
        /* the managed state: no watchdog, no rescan - only its re-check
         * (every NETGATE_RECHECK_*_MS, netgate.h) */
        if (netgate_managed(&g_gate)) {
            int m;
            cancel_reset_if_idle();
            set_activity("managed network check");
            m = managed_recheck("recheck");
            if (m == 1) {
                set_reason(WHY_NETGATE_LEFT);
                if (g_auto) auto_start(WHY_NETGATE_LEFT); else manual_start(g_preset);
            }
            continue;
        }
        /* watchdog */
        wd_ran();                          /* the next run one interval after this one (or g_wd_next's phase) */
        cancel_reset_if_idle();
        system_checks();
        if (g_ui.kind == ST_OFFLINE) {
            /* offline: only the cheap control check every 30 s */
            int c;
            set_activity("offline check");
            c = control_ok();
            if (c == 1) {
                set_reason(WHY_ONLINE);
                if (g_auto) auto_start(WHY_ONLINE); else manual_start(g_preset);
            }
            continue;
        }
        /* only a decision in force is watched (ctl_idle_check): a retried
         * error or a leftover busy state starts; an error only a click
         * retries ("Motor sürekli kapanıyor", "Başlatılamadı") stays */
        switch (ctl_idle_check(shown_class(), g_ui.retry_due, g_scan_aborted != 0)) {
        case CTL_CHK_HOLD:
            continue;
        case CTL_CHK_START:
            set_activity("start");
            log_line("watchdog: no decision in force (state %d), starting", (int)g_ui.kind);
            set_reason(WHY_WATCHDOG);
            if (g_auto) auto_start(WHY_WATCHDOG); else manual_start(g_preset);
            continue;
        default:
            break;
        }
        {
            int h, c;
            ctl_wdl_t wl;
            int was;                  /* the preset the watchdog stopped for its re-check, or -1 */
            set_activity("watchdog");
            g_wd_failed = -1;
            h = watchdog_check();
            if (h < 0) continue;              /* a command, exit or network change came first */
            if (h == 1) g_sb_backoff = ctl_standby_backoff(g_sb_backoff, CTL_SB_ROUND_OK, 0);
            if (h == WATCHDOG_NEWNET) {       /* partial mode of another network: start here */
                set_reason(WHY_NETWORK);
                if (g_auto) auto_start(WHY_NETWORK); else manual_start(g_preset);
                continue;
            }
            if (h != 1) {
                if (h == WATCHDOG_STALE) log_line("watchdog: partial mode not better, rescanning");
                else log_line("watchdog: health check failed twice");
                /* a stale partial state is not a wedged engine: its rescan
                 * keeps an identical engine (scan_begin clears the running
                 * arguments only for WHY_WATCHDOG and WHY_USER_RESCAN) */
                set_reason(h == WATCHDOG_STALE ? WHY_PARTIAL_STALE : WHY_WATCHDOG);
                c = control_ok();             /* the watchdog's own result, if fresh */
                if (c == CANCELLED) { g_wd_failed = -1; continue; }
                /* control sites down with the engine running: never blame the
                 * link for what the engine broke - stopped, probed again
                 * (ctl_wd_link, as prelude_link; 3.1.0) */
                was = -1;
                wl = ctl_wd_link(c, g_running_preset >= 0, -1);
                if (wl == CTL_WDL_CHECK_OFF) {
                    int off;
                    was = g_running_preset;
                    /* no engine state without that preset's engine: every
                     * exit below sets its own state (the rescan's scanning
                     * text, offline, or the due start after a command) */
                    if (was >= 0 && was < PRESET_COUNT) show_restarting(was);
                    engine_stop();
                    off = control_check(1);   /* a new probe: the engine is gone */
                    if (off == CANCELLED) {
                        /* the command runs first; the stopped engine is
                         * started again by the loop unless it starts one */
                        g_start_due = "watchdog_check_interrupted";
                        g_wd_failed = -1;
                        continue;
                    }
                    wl = ctl_wd_link(c, 1, off);
                    if (wl == CTL_WDL_RESCAN)
                        log_line("watchdog: control sites open without the engine: the engine broke the link, "
                                 "rescanning");
                }
                if (wl == CTL_WDL_RESCAN) {
                    /* a stale partial state's rescan counts for its backoff
                     * (announce / partial_entered); the watchdog's recorded
                     * failure is not counted again by the trial (trial_record) */
                    g_partial_rescan_pending = h == WATCHDOG_STALE;
                    g_sb_rescan = g_ui.kind == ST_STANDBY;   /* standby again: back off (3.1.0 A4) */
                    if (g_auto) {
                        g_scan_hint = was;   /* the stopped engine's preset: the scan's "previous" */
                        auto_scan();
                        g_scan_hint = -1;
                    } else {
                        manual_start(g_preset);
                    }
                    g_partial_rescan_pending = 0;
                    g_sb_rescan = 0;
                } else {
                    /* offline, then the network-kind diagnosis, as on the
                     * prelude, trial and network-change paths: a network
                     * that started intercepting gets its explanation */
                    engine_stop();
                    link_down_offline("watchdog");
                }
                g_wd_failed = -1;
            }
            continue;
        }
    }
    return 0;
}

/*
 * UI thread (and the conflict question's thread): queue a command. Returns
 * its ticket, or 0 when dropped (queue full, exiting). See app.h (cmd_done).
 * Whatever the controller is doing gives way: the cancel signal is set in
 * the same critical section as the queueing (see cancel_reset_if_idle).
 */
unsigned post_cmd(LONG cmd, LONG arg) {
    unsigned t = 0;
    int merged = 0;
    if (g_quitting) return 0;
    EnterCriticalSection(&g_lock);
    if (cmd == CMD_RESCAN && g_cmdq_count &&
        g_cmdq[(g_cmdq_head + g_cmdq_count - 1) % CMD_QUEUE].cmd == CMD_RESCAN) {
        /* back-to-back rescans are one rescan: the waiting entry's ticket */
        t = g_cmdq[(g_cmdq_head + g_cmdq_count - 1) % CMD_QUEUE].ticket;
        merged = 1;
    } else if (g_cmdq_count < CMD_QUEUE) {
        int tail = (g_cmdq_head + g_cmdq_count) % CMD_QUEUE;
        t = g_next_ticket;
        g_next_ticket = startplan_next_ticket(t);
        g_cmdq[tail].cmd = cmd;
        g_cmdq[tail].arg = arg;
        g_cmdq[tail].ticket = t;
        g_cmdq[tail].posted = GetTickCount();
        g_cmdq[tail].activity = g_activity;
        g_cmdq_count++;
    }
    if (t) probe_cancel();
    LeaveCriticalSection(&g_lock);
    /* logged outside g_lock (file I/O) */
    if (merged) log_line("command %ld merged with the queued one (ticket %u)", cmd, t);
    if (!t) log_line("command %ld dropped: queue full (%d)", cmd, CMD_QUEUE);
    if (t) SetEvent(g_cmd_event);
    return t;
}

/* ---------- what the updater asks of the controller ---------- */
int app_conflict_hold(void) {
    return g_conflict_wait != 0;
}

int app_controller_idle(void) {
    int idle;
    EnterCriticalSection(&g_lock);
    idle = g_activity == NULL && g_cmdq_count == 0;
    LeaveCriticalSection(&g_lock);
    /* controller-thread state read without its lock: advisory only, the
     * controller checks again (app_update_blocked) when it pops the command */
    return idle && !g_quitting && !g_conflict_wait && !g_deferred && !g_net_pending && !g_scan_aborted &&
           !g_site_retry_on && !g_pause_timed;
}

/* A timed pause holds an automatic install back until it has run out: the
 * new process would start paused WITHOUT the timer (it is not persisted). */
int app_update_blocked(void) {   /* controller thread */
    return g_deferred || network_change_pending() || g_site_retry_on || g_pause_timed;
}

long app_pause_minutes_left(void) {   /* controller thread */
    return ctl_pause_left_minutes(&g_pause, g_paused, GetTickCount64());
}

unsigned post_cmd_if_idle(LONG cmd, LONG arg) {
    unsigned t = 0;
    /* checked and queued under the same lock: no command, no activity in
     * between (the critical section is recursive; post_cmd logs only when
     * it merged or dropped, which an empty queue never does) */
    EnterCriticalSection(&g_lock);
    if (app_controller_idle()) t = post_cmd(cmd, arg);
    LeaveCriticalSection(&g_lock);
    return t;
}

void app_protection_restart(void) {
    if (g_paused || g_quitting || g_conflict_wait) return;
    set_reason(WHY_UPDATE);
    if (g_auto) auto_start(WHY_UPDATE); else manual_start(g_preset);
}

/*
 * g_site_req holds ONE name: a newer test replaces a queued older one (one
 * entry, one name - two queued entries would both run the newer name). The
 * older entry is taken out of the queue and the new one is queued at the
 * end, in the order of the clicks; cmd_done covers the older ticket once a
 * later one is done (app.h). A CMD_SITE_CANCEL queued after the older entry
 * stays where it is and still belongs to it (site_cancel_queued looks only
 * after the entry it pops, up to the next CMD_TESTSITE). UI thread only (the
 * one poster of CMD_TESTSITE), so nothing queues another test between the
 * removal and post_cmd; post_cmd runs outside g_lock (it may log).
 */
unsigned post_site_test(const wchar_t *host) {
    int kept = 0, removed = 0;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < g_cmdq_count; i++) {
        int src = (g_cmdq_head + i) % CMD_QUEUE;
        if (g_cmdq[src].cmd == CMD_TESTSITE) { removed++; continue; }
        if (kept != i) g_cmdq[(g_cmdq_head + kept) % CMD_QUEUE] = g_cmdq[src];
        kept++;
    }
    g_cmdq_count = kept;
    wcsncpy(g_site_req, host, 255);
    g_site_req[255] = 0;
    LeaveCriticalSection(&g_lock);
    if (removed) log_line("site test: a newer test replaces the one still queued");
    return post_cmd(CMD_TESTSITE, 0);
}

/* app.h. The slot is filled before the command is queued (the controller
 * reads it only for a popped entry); post_cmd runs outside g_lock because it
 * may log. A dropped command gives its slot back. */
unsigned post_site_remove(const wchar_t *host) {
    unsigned t;
    int slot = -1;
    if (!host || g_quitting) return 0;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < CMD_QUEUE; i++)
        if (!g_rm_used[i]) { slot = i; break; }
    if (slot >= 0) {
        wcsncpy(g_rm_req[slot], host, 255);
        g_rm_req[slot][255] = 0;
        g_rm_used[slot] = 1;
    }
    LeaveCriticalSection(&g_lock);
    if (slot < 0) {
        log_line("site remove: dropped, %d removals already waiting", CMD_QUEUE);
        return 0;
    }
    t = post_cmd(CMD_SITE_REMOVE, slot);
    if (!t) {
        EnterCriticalSection(&g_lock);
        g_rm_used[slot] = 0;
        LeaveCriticalSection(&g_lock);
    }
    return t;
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

/* 3.0.0 home: the question's message box, recorded by a CBT hook on the
 * asking thread when the box is created (never looked up by its title, which
 * any process could copy), and the service it asks about (g_ui.conflict_name).
 * Both under g_lock; the hook exists only while MessageBoxW runs.
 * g_conflict_tid: the asking thread (the main thread, or conflict_thread at
 * a logon start), the only thread whose box counts. The main thread asks
 * before it creates the window; it owns the window afterwards, but the
 * question is over by then, so the hook never sees the window's own boxes. */
static HWND g_conflict_box;
static DWORD g_conflict_tid;

static LRESULT CALLBACK conflict_cbt(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_CREATEWND) {
        const CBT_CREATEWNDW *c = (const CBT_CREATEWNDW *)lp;
        wchar_t cls[16];
        if (c && c->lpcs && !(c->lpcs->style & WS_CHILD) && GetClassNameW((HWND)wp, cls, 16) &&
            !wcscmp(cls, L"#32770")) {
            int was;
            EnterCriticalSection(&g_lock);
            was = g_conflict_box != NULL;
            if (!was) g_conflict_box = (HWND)wp;
            LeaveCriticalSection(&g_lock);
            if (!was) ui_refresh();
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

HWND app_conflict_box(void) {
    HWND w;
    DWORD tid, pid = 0;
    EnterCriticalSection(&g_lock);
    w = g_conflict_box;
    tid = g_conflict_tid;
    LeaveCriticalSection(&g_lock);
    /* a recycled handle is never brought forward: still a window, of this
     * process, created by the thread that asks */
    if (!w || !IsWindow(w) || GetWindowThreadProcessId(w, &pid) != tid || pid != GetCurrentProcessId())
        return NULL;
    return w;
}

/* around one question: the name shown, the hook that records the box */
static HHOOK conflict_ask_begin(const wchar_t *name) {
    EnterCriticalSection(&g_lock);
    wcsncpy(g_ui.conflict_name, name, 47);
    g_ui.conflict_name[47] = 0;
    g_conflict_box = NULL;
    g_conflict_tid = GetCurrentThreadId();
    LeaveCriticalSection(&g_lock);
    ui_refresh();
    return SetWindowsHookExW(WH_CBT, conflict_cbt, NULL, GetCurrentThreadId());
}

static void conflict_ask_end(HHOOK hook) {
    if (hook) UnhookWindowsHookEx(hook);
    EnterCriticalSection(&g_lock);
    g_ui.conflict_name[0] = 0;
    g_conflict_box = NULL;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

/* Asks about every running conflicting service; returns how many were removed.
 * quiet (logon start, asked from its own thread): the question comes to the
 * front and stays on top, so it is not left behind other windows at logon. */
static int check_conflicts(int quiet) {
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
            HHOOK hook;
            int answer;
            swprintf(msg, 512,
                     L"Bilgisayarınızda \"%ls\" hizmeti çalışıyor. TurkishDPI ile aynı anda çalışırsa "
                     L"bağlantı sorunlarına yol açar.\n\nBu hizmet durdurulup kaldırılsın mı?",
                     names[i]);
            hook = conflict_ask_begin(names[i]);
            answer = MessageBoxW(NULL, msg, L"TurkishDPI – çakışma",
                                 MB_YESNO | MB_ICONQUESTION | (quiet ? MB_SETFOREGROUND | MB_TOPMOST : 0));
            conflict_ask_end(hook);
            if (answer == IDYES) {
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
    check_conflicts(1);                  /* "Yes": stopped and removed before we return */
    while (!post_cmd(CMD_CONFLICT_DONE, 0) && !g_quitting)
        Sleep(500);                      /* queue full (16 clicks): never lose the answer */
    return 0;
}

/* Before the controller thread exists (it reads g_conflict_wait at start). */
static void check_conflicts_at_start(int quiet) {
    HANDLE t;
    if (!quiet) { check_conflicts(0); return; }  /* the user is there: ask first, as before */
    if (!conflict_running()) return;
    log_line("conflicting service running: asking without holding up the quiet start");
    InterlockedExchange(&g_conflict_wait, 1);
    t = CreateThread(NULL, 64 * 1024, conflict_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (t) {
        CloseHandle(t);
    } else {
        InterlockedExchange(&g_conflict_wait, 0);
        check_conflicts(1);                      /* no thread: ask here, as before */
    }
}

void app_exit(void) {
    ui_hide_for_exit();
    log_line("exit: window hidden, stopping");
    apply_pending_payment(stop_controller(5000));
    update_shutdown(3000);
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
    HANDLE mtx;
    MSG m;
    WSADATA wsa;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jl;
    wchar_t *pd = NULL;

    /* Started by an update: the previous version hands its single-instance
     * mutex over (inherited, validated: an inherited Mutant handle) - the name
     * never disappears, so no other start can slip in between. Otherwise
     * (or when the handle is not valid) as always. */
    mtx = NULL;
    if (g_hargs.updated && g_hargs.has_mutex && !g_selftest) mtx = handover_adopt_mutex(g_hargs.mutex);
    if (mtx) {
        g_mutex = mtx;
        SetLastError(0);
    } else {
        mtx = g_mutex = instance_mutex();
    }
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
    /* started by an update: the ready event (validated, never passed on),
     * and paused if the previous version was */
    if (g_hargs.updated && !g_selftest) {
        if (g_hargs.has_ready) g_ready_event = handover_adopt(g_hargs.ready);
        update_started_by_handover(g_hargs.from, g_ready_event != NULL);
        if (g_hargs.start_paused) g_paused = 1;
    }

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
    g_attn_event = CreateEventW(NULL, FALSE, FALSE, NULL);   /* 3.1.0 A4: the window was shown */
    g_quit_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_engine_active = CreateEventW(NULL, TRUE, FALSE, NULL);
    /* every engine start gives way to a command or exit like every probe
     * (engine_try); before the controller thread exists */
    g_engine_cancel = probe_cancel_event();
    engine_set_cancel_event(g_engine_cancel);

    /* A staged update is installed now, before anything runs (the cheapest
     * moment: no engine, no window). Never in --selftest, never right
     * after an update (that one was just installed). The repair of an
     * interrupted install neither: the previous version that started us
     * still holds its transaction and journal (updplan_repair_at_start);
     * the next normal start repairs what is left. */
    update_init();
    if (updplan_repair_at_start(g_hargs.updated, g_selftest)) update_repair_at_start();
    if (!g_selftest && !g_hargs.updated) update_at_start(quiet);

    /* After an update the previous instance ran with whatever the user
     * answered about a conflicting service: not asked again by the new one
     * (at a random moment, on top) - it starts as the previous one ran. */
    if (g_hargs.updated) log_line("start: conflicting-service check skipped (started by an update)");
    else if (!g_selftest) check_conflicts_at_start(quiet);
    /* an automated run must never wait on a message box */
    if (g_selftest) ui_set_unattended(1);
    ui_set_lazy(quiet);                  /* H5: --tray / --selftest: no page, fonts or GDI+ until shown */
    if (!ui_init(GetModuleHandleW(NULL))) {
        log_line("ui init failed");
        return 1;
    }
    if (!quiet) ui_show();

    g_controller = CreateThread(NULL, 256 * 1024, controller, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION,
                                &g_controller_id);
    if (!g_selftest) {   /* clean-up after an update, then the update check */
        update_start_thread();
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

/* UI thread (ui_show_as): the window was shown. Only the event - no lock,
 * no wait, no command (a command would restart the watchdog's deadline);
 * the controller decides (attention_take, ctl_attention). Nothing in
 * --ui-preview (no controller, the event does not exist). */
void app_attention(void) {
    HANDLE e = g_attn_event;
    if (g_ui_preview || !e) return;
    InterlockedExchange64(&g_attn_show, (LONGLONG)GetTickCount64());   /* before the event */
    SetEvent(e);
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
    startargs_t plan = startplan_args(argc, argv);
    /* an option no caller of ours writes, or one in the wrong place
     * (startplan.h; words are ignored): no window, no engine, no data
     * folder, no message box - a mistyped developer command such as
     * "--lazy --ui-preview active" must never become a real, elevated start */
    if (plan == STARTARGS_REFUSE) {
        attach_console_if_any();
        fprintf(stderr, "TurkishDPI: unknown arguments, nothing started (TurkishDPI.exe --help)\n");
        return 2;
    }
    start_clock_init();   /* "start: ... t=" lines measure from here (cheap) */
    /* First of all: System32-only DLL search for this elevated process, and
     * WinHTTP / IP Helper loaded from there (see sysdll.h). */
    if (!sysdll_init()) {
        MessageBoxW(NULL, L"Windows sistem kitaplıkları (winhttp.dll, iphlpapi.dll) yüklenemedi.",
                    L"TurkishDPI", MB_ICONERROR);
        return 1;
    }
    if (plan == STARTARGS_ENGINE) {
        engine_report_stats = 1;   /* "STATS" lines are for the app only */
        attach_console_if_any();
        argv[1] = argv[0];
        return engine_main(argc - 1, argv + 1);
    }
    if (plan == STARTARGS_HELP) {
        MessageBoxW(NULL,
            L"TurkishDPI " TURKISHDPI_VERSION_W L"\n\n"
            L"TurkishDPI.exe                 Uygulama (otomatik mod)\n"
            L"TurkishDPI.exe --tray          Sessiz başlat (Windows açılışında)\n"
            L"TurkishDPI.exe --engine [ARG]  Yalnızca motoru çalıştır (--engine --help)\n\n"
            L"Ayarlar: %ProgramData%\\TurkishDPI\\TurkishDPI.ini",
            L"TurkishDPI", MB_ICONINFORMATION);
        return 0;
    }
    if (plan == STARTARGS_PREVIEW)
        return ui_preview_main(argc, argv);   /* UI only: no data folder, engine or network */
    if (plan == STARTARGS_SELFTEST) {
        g_selftest = 1;
        return app_main(1);
    }
    /* --tray, and what an update passes on (handover.h); an update by 2.0.1
     * or 2.0.2 starts us with "--tray" or nothing, as before */
    handover_parse(argc, argv, &g_hargs);
    return app_main(g_hargs.tray);
}
