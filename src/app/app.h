/*
 * TurkishDPI - shared state between the controller thread and the UI: the
 * UI <-> controller contract (g_ui, commands, tickets). What the app's own
 * modules share with each other (engine process, log, config, autostart,
 * update, selftest) is in app_int.h. Where the declarations below are
 * defined: app.c (controller, state, exit, post_cmd), autostart.c, update.c,
 * ui.c, smart.c.
 */
#ifndef TURKISHDPI_APP_H
#define TURKISHDPI_APP_H
#include <windows.h>
#include "probe.h"
#include "uisite.h"

#define WM_TRAY    (WM_APP + 1)
#define WM_STATUS  (WM_APP + 2)
/* controller -> UI after an update: wParam UPD_DONE_*, lParam 1 = show the
 * window again (UPD_DONE_RESTORE after a click) */
#define WM_UPDATE_DONE (WM_APP + 3)
enum { UPD_DONE_EXIT = 1,      /* the new version confirmed its start: exit      */
       UPD_DONE_BROKEN = 2,    /* the old files could not be put back: tell, exit */
       UPD_DONE_RESTORE = 3 }; /* rolled back: tray icon (and window) back        */
/* Registered message a second (elevated) start posts to bring the running
 * window forward. Never added to the UIPI allow-list: only processes at our
 * integrity level or above can post it, unlike WM_TRAY. */
#define TURKISHDPI_SHOW_MSG L"TurkishDPI.Show"

/* ST_MANAGED (2.2.0, appended so the logged numbers of the others stay):
 * a school / company network that inspects connections (netgate.h) - the
 * engine is stopped, nothing is searched or recorded; "Yine de çalıştır". */
typedef enum {
    ST_STARTING, ST_SCANNING, ST_ACTIVE, ST_PARTIAL, ST_STANDBY,
    ST_PAUSED, ST_OFFLINE, ST_ERROR, ST_MANAGED
} state_kind_t;

/* g_ui.net_note with ST_OFFLINE: why the internet does not work */
enum { NOTE_NONE = 0, NOTE_CAPTIVE = 1, NOTE_CLOCK = 2 };

/*
 * "EV" log lines (2.2.0): one structured line per trial / check, for tuning
 * from real traces later. Written with log_line, built by evline.c (always
 * printable ASCII, at most EV_MAX = 200 characters, " cut=1" at the end if
 * pairs had to be dropped). Never names, addresses, network ids or
 * certificate data: targets are the built-in targets by index, in order.
 *
 *   EV type=<t> key=value ...
 *
 * type=trial    a scan trial: why=<reason code> m=<preset> sc=<open>/<built-in>
 *               r=<per target 1/0> ms=<per target ms, -1 none> avg=<ms>
 *               ctl=<1 link ok, 0 down, -1 not checked> rec=<1 recorded, 0 not>
 * type=fast     a fast start: why=<trigger> m=<preset> h1=<1 control check
 *               ran with the engine start> v=<ok|preset|link> sc= r= ms= avg=
 *               ctl=<open>/<probed> t=<ms since the fast start began>
 *               rec=<1 a success was counted (once a day), 0 not>
 * type=watch    a watchdog round: phase=<0 first, 1 fail re-check, 2 full
 *               re-check> act=<ok|fail|stale|recheck|recover|repartial|newnet>
 *               sc= m=<running preset> partial=<0|1>
 * type=site     a site test: [plain=<paused|managed> for the check without
 *               the engine, no diagnosis] diag=<diag_code> https=<diag_https_code>
 *               cert=<DIAG_CERT_* bits, hex> tried=<presets tried>
 *               out=<opens|untouched|nonet|interrupted|notfound|settled|offline|gated|restored|cancelled>
 *               (cancelled: "İptal" before the test began; diag=- https=- tried=0)
 * type=netkind  a network-kind run: src=<prelude|h1|network|trial|site|recheck>
 *               run=<n on this network> v=<netkind_code> hint=<bits, hex>
 *               ok=<control sites answered>/<asked> act=<netgate_act_code>
 *               same_user=<1 proxy facts used, 0/-1 scrubbed>
 * type=pause    a timed pause (3.0.0): act=start min=<minutes> (set, or set
 *               again while paused), or act=timeout late=<s after the
 *               deadline> held=<1 the conflict question still holds the start>
 * type=dohm     M1's encrypted-DNS measurement (m1.h; at most once a day per
 *               network, after a scan, only when its DoH contacts were made
 *               and their result stored):
 *               udp=<0|1|2 a clean UDP resolver answered truthfully>
 *               eng=<0|1 the engine ran during the contact>
 *               cf=<0|1|2> gg=<0|1|2> (Cloudflare / Google: 2 a valid
 *               answer, 0 could not be measured locally)
 *               doh=<0|1|2 what was stored as doh_ok (dohm_outcome)>
 *               cfms=<n> ggms=<n> (ms each request took, success or not)
 *               cfwhy= ggwhy=<ok|connect|timeout|trust|name|date|http|size|
 *               malformed|forged|cancel|local> (dohm_why_code). No address,
 *               no name.
 * type=reach    (3.0.0, reach.h) a built-in target's reachability changed:
 *               act=<pending|out|recheck|back|cleared|clock> t=<target index>
 *               v=<ip|name|open|none: the verdict, or "none" when a probe
 *               round decided> k=<ip|name|none: the kind it has now>
 *               src=<learn|scan|round> (learn: with block-page learning, scan:
 *               before a scan's first trial, round: a probe round);
 *               act=empty when every built-in target became unreachable
 *               ("nothing to verify": no result is recorded), act=verify
 *               when one counts again
 * type=method   (3.0.0) "the provider changed its method" (ctl_method_changed):
 *               act=reduce m=<the method that stopped working> new=<the one
 *               that opened its failed targets> f=<failed target indexes>
 *               d=<their diag_t values> w=<t100 before>/<after>
 */

/* CMD_PAUSE / CMD_RESUME are explicit, chosen by the UI from its state
 * snapshot, and ignored by the controller when already in that state: two
 * quick clicks can no longer pause and then start a full rescan. */
enum { CMD_NONE, CMD_RESCAN, CMD_SELECT, CMD_AUTO, CMD_PAUSE, CMD_RESUME,
       CMD_TESTSITE, CMD_AUTOSTART, CMD_UPDATE,
       CMD_PAYMENT /* arg: 1 on, 0 off */,
       CMD_CONFLICT_DONE /* internal: quiet start's conflicting-service question answered */,
       CMD_UPDATE_CHECK  /* ask GitHub now; arg UPD_CHECK_* */,
       CMD_AUTOUPDATE    /* arg: 1 on, 0 off ("Otomatik güncelle") */,
       CMD_NETGATE_RUN   /* "Yine de çalıştır" in the managed state (per network) */,
       CMD_REPORT        /* "Tanı raporu: göster": build the report, then WM_REPORT */,
       /* 3.0.0 work in progress, not wired to the UI yet: */
       CMD_PAUSE_FOR     /* "1 saat duraklat": arg minutes, 1..1440 (CTL_PAUSE_*_MINUTES);
                          * another value is refused (nothing changes). Paused: the
                          * deadline is replaced. A plain CMD_PAUSE while timed makes
                          * the pause untimed; CMD_RESUME ends it at once. */,
       CMD_SITE_REMOVE   /* internal: post_site_remove (arg: its request slot) */,
       CMD_AUTOSTART_OFFERED /* 3.0.0 home: the first-run "Windows ile başlasın mı?" was
                              * answered (Evet or closed): ini AutostartOffered=1, never
                              * offered again on this installation */,
       CMD_SITE_CANCEL   /* 3.0.0 Site kontrolü: "İptal" / Esc / Geri while a site test
                          * runs or waits for its repeat: the test ends, the state it
                          * found is restored (site_test), the result is SR_CANCELLED */ };
/* controller -> UI: the diagnostic report is ready (app_report_take); no
 * pointer travels in the message, any other sender finds nothing to take */
#define WM_REPORT (WM_APP + 4)
/* UI thread: the text built for CMD_REPORT (UTF-16, HeapAlloc - the caller
 * frees it with HeapFree), or NULL; each text is taken once. */
wchar_t *app_report_take(void);
/* CMD_UPDATE_CHECK's arg: the schedule / the tray's "Güncellemeleri denetle"
 * (only checks) / the banner's "Yeniden dene" after a failure (in one-click
 * mode downloads and installs again) */
enum { UPD_CHECK_AUTO = 0, UPD_CHECK_USER = 1, UPD_CHECK_RETRY = 2 };
/* CMD_UPDATE's arg */
enum { UPD_CMD_AUTO = 0,       /* the update thread found a quiet moment           */
       UPD_CMD_USER = 1,       /* "Güncelle" / "Şimdi kur" clicked                  */
       UPD_CMD_STAGED = 2 };   /* internal: staged after a click: install it now   */
/* g_ui.update_state */
enum { UPD_UI_OFFER = 0,       /* one-click mode: "Yeni sürüm hazır" + "Güncelle"   */
       UPD_UI_BUSY = 1,        /* downloading after a click, checking, installing  */
       UPD_UI_FAILED = 2,      /* update_why says why; "Yeniden dene"              */
       UPD_UI_STAGED = 3 };    /* automatic: waits for a quiet moment; "Şimdi kur" */

/* Characters of one row's host name with its terminator: every watched name
 * fits whole (ctlrules.h CTL_HOST_CAP; app.c checks they are equal). */
#define UI_HOST_CAP 128

typedef struct {
    state_kind_t kind;
    wchar_t status[128];        /* one line headline              */
    wchar_t detail[160];        /* second line (profile, hint)    */
    wchar_t network[64];        /* adapter name                   */
    int preset;                 /* running preset or -1           */
    int dns;
    int scan_pos, scan_total;
    int ntargets;
    int nreq;                   /* the first nreq rows are the built-in targets
                                 * (they decide); the rest are the user's sites */
    int net_note;               /* NOTE_* with ST_OFFLINE */
    wchar_t target[PROBE_MAX_HOSTS][UI_HOST_CAP];   /* whole normalised names, never cut */
    int target_ok[PROBE_MAX_HOSTS];    /* -1 unknown, 0 fail, 1 ok */
    int target_ms[PROBE_MAX_HOSTS];
    int avg_ms;                 /* average TCP+TLS set-up time        */
    int dns_ms;                 /* round trip of the chosen clean DNS */
    int hybrid;                 /* hybrid DNS on                      */
    int n_block_ips;            /* learned block-page addresses       */
    long driver_err;            /* last WinDivert error code, 0 = none */
    int app_err;                /* the app's own engine start error: 0 none,
                                 * 1 a retry can help, 2 it cannot          */
    wchar_t reason[64];         /* why the running preset was chosen   */
    int autostart;              /* Windows logon task present (-1 unknown) */
    int learned;                /* presets with history on this net */
    wchar_t site_result[160];   /* result of the last site test   */
    DWORD started_tick;         /* when the current preset started */
    /* live engine counters */
    unsigned long st_packets, st_https, st_http, st_excluded, st_dns;
    /* notices shown as a banner */
    wchar_t rival[48];          /* another bypass/VPN tool running     */
    int proxy_broken;           /* system proxy points at nothing      */
    wchar_t update_tag[32];     /* newer release available ("" none)   */
    int update_state;           /* UPD_UI_* (with update_tag)          */
    wchar_t update_why[64];     /* UPD_UI_FAILED: one short line       */
    wchar_t updated_from[16];   /* this run was started by an update from that version */
    long long update_checked;   /* last answer from GitHub (Unix seconds), 0 never */
    /* Ticket of the last command the controller has finished handling
     * (post_cmd / post_site_test return the tickets). Written under g_lock
     * after the command's visible effects (state first, ticket second) and
     * followed by ui_refresh(), whatever the outcome: done, failed, ignored,
     * refused while paused or held. Never for work the controller starts by
     * itself (a scan it finishes after the command is the controller's own).
     * Commands are handled in queue order, so a ticket t is finished once
     * cmd_done has reached t (compare as (int)(cmd_done - t) >= 0). 0 until
     * the first command is done. A site test that a later command
     * interrupted is repeated after that command (unless it was pause,
     * another site test, rescan, auto or select); until the test really
     * ends, cmd_done stays below its ticket, so the commands finished
     * meanwhile are reported together with it. */
    unsigned cmd_done;
    /* 3.0.0 work in progress (not wired to the UI yet). With kind ==
     * ST_PAUSED: when a timed pause (CMD_PAUSE_FOR) ends, as a FILETIME
     * value (100 ns units since 1601-01-01, UTC) - the UI turns it into local
     * "ss:dd" itself (FileTimeToSystemTime + SystemTimeToTzSpecificLocalTime),
     * so a time-zone or DST change needs nothing from the controller.
     * 0 = not a timed pause. For display only: the pause itself runs on the
     * monotonic clock; after a change of the wall clock this value follows
     * within a minute (approximate by up to that much meanwhile). */
    unsigned long long pause_until;
    /* 3.0.0 home (U3b): what the window decides from, as codes - never parsed
     * from status / detail / reason. Set by the controller under g_lock with
     * the state they belong to (set_state, announce, set_reason). */
    int why;                    /* why_t of the last set_reason (reason[] is its text once announced) */
    int new_method;             /* active / partial: a rescan ended on another preset than the one that
                                 * ran before it, on the same network; 0 after any other decision */
    int phase;                  /* PH_* with ST_SCANNING / ST_STARTING, else PH_NONE */
    int no_method;              /* ST_ERROR: no preset opened anything */
    int conflict;               /* ST_STARTING held by the conflicting-service question */
    wchar_t conflict_name[48];  /* the service that question asks about now ("" none / not known) */
    int retry_due;              /* ST_ERROR: the controller tries again by itself; 0 = only a click can
                                 * ("Motor sürekli kapanıyor", "Başlatılamadı" after three refusals) */
    int first_run;              /* the scan in progress began with nothing learned on this network:
                                 * latched when its search begins, kept until that scan ends */
    int autostart_offered;      /* ini AutostartOffered: the first-run offer was answered once */
    /* 3.0.0 Site kontrolü (uisite.h): set with every site_result line */
    int site_code;              /* SR_* of the last site test */
    int site_verdict;           /* diag_t + 1 of its diagnosis, 0 none */
    int site_pos, site_total;   /* SR_SEARCHING: method pos of total */
    unsigned site_seq;          /* +1 when a site test begins (the UI's pending card ends) */
    wchar_t site_host[UI_HOST_CAP];   /* the name being / last tested */
    int st_known;               /* 3.0.0: the running engine's first STATS line has arrived (st_* are real) */
    int update_current;         /* 3.0.0: the last completed update check said "up to date"; cleared when a
                                 * check starts or a newer release is known (update.c) */
    /* 3.0.0 L2 (reach.h; not painted yet): per built-in row (i < nreq)
     * REACH_UI_*: 0 counts, 1 unreachable - no TCP connection to any address
     * (IP-level block or server down), 2 (never set since S2: a "no such
     * name" answer can be forged, it never takes a target out); reach_since[i]: Unix seconds when it was marked (0 none).
     * Rows i >= nreq (the user's sites) are always 0. reach_empty: every
     * built-in target is unreachable - "nothing to verify", no method's
     * result is recorded. Written by the controller under g_lock. */
    int reach[PROBE_MAX_HOSTS];
    long long reach_since[PROBE_MAX_HOSTS];
    int reach_empty;
} ui_state_t;

/* g_ui.reach[]: REACH_UI_NAME is never set since a "no such name" verdict no
 * longer takes a target out (S2: a forged NXDOMAIN); kept so the value stays
 * reserved */
enum { REACH_UI_COUNTS = 0, REACH_UI_IP = 1, REACH_UI_NAME = 2 };

/* g_ui.phase: what a busy state is doing (home shows "k / n" only in PH_SCAN) */
enum { PH_NONE = 0,
       PH_CHECK = 1,    /* connection / DNS / network check (a scan's prelude too) */
       PH_SCAN = 2,     /* a scan trial: scan_pos / scan_total are set */
       PH_RESTART = 3,  /* the decided preset restarts */
       PH_SITE = 4,     /* a site test searches */
       PH_START = 5 };  /* one chosen preset starts (manual mode, fast start) */

/* Why the controller is doing what it does (g_ui.why; app.c's WHY table holds
 * the log code and the text of each, in this order). */
typedef enum {
    WHY_STARTUP, WHY_USER_RESCAN, WHY_USER_AUTO, WHY_USER_PROFILE, WHY_RESUME_PAUSE,
    WHY_SETTINGS, WHY_NETWORK, WHY_WAKE, WHY_WATCHDOG, WHY_CRASH, WHY_ONLINE, WHY_SITE_TEST,
    WHY_KNOWN_NET, WHY_DNS_SWITCH, WHY_UPDATE, WHY_PARTIAL_RECOVERED, WHY_PARTIAL_AGAIN, WHY_PARTIAL_STALE,
    WHY_NETGATE_LEFT, WHY_NETGATE_USER, WHY_SELF_CHECK, WHY_PAUSE_TIMEOUT
} why_t;

/* app.c, 3.0.0: the conflicting-service question's message box while it is
 * open (recorded when it is created, not found by its title), else NULL.
 * Any thread; the UI only brings it to the front. */
HWND app_conflict_box(void);

/* app.c (autostart_enabled/autostart_set: autostart.c, app_update_done: update.c;
 * autostart_enabled() is 1 (task exists), 0 (not) or -1 (not known yet): test == 1) */
extern CRITICAL_SECTION g_lock;
extern ui_state_t g_ui;
extern int g_auto, g_preset, g_paused, g_payment_protect;
/* "Otomatik güncelle" (ini AutoUpdate, default 1); written by the controller
 * (CMD_AUTOUPDATE), read by the UI and the update thread. */
extern volatile int g_auto_update;
/* Payment protection as the UI shows it (UI thread only): changed at once by
 * a click, while g_payment_protect belongs to the controller (CMD_PAYMENT). */
extern int g_payment_shown;
extern wchar_t g_log[MAX_PATH], g_ini[MAX_PATH];
/* Queue a command for the controller. Returns 0 when it was dropped (queue
 * full, exiting), otherwise the TICKET of the queue entry that will carry it
 * out: tickets start at 1 and increase by 1 for every entry put in the queue
 * (assigned under g_lock; after 0xFFFFFFFF comes 1, never 0). A CMD_RESCAN
 * merged into a rescan still waiting in the queue returns that entry's
 * ticket. The command also interrupts whatever the controller is doing
 * (its probes are cancelled), so it is served within about a second. */
unsigned post_cmd(LONG cmd, LONG arg);
unsigned post_site_test(const wchar_t *host);   /* the same, for CMD_TESTSITE */
int  autostart_enabled(void);
void autostart_set(int on);
void app_exit(void);
void set_payment_protect(int on);        /* UI thread: shows it, posts CMD_PAYMENT */
void app_network_event(void);
void app_attention(void);                 /* UI thread: the window was shown (3.1.0 A4) */
void app_open_url(const wchar_t *url);   /* in the user's (non-elevated) shell */
void app_open_file(const wchar_t *path); /* Notepad from System32 */
void app_repair_proxy(void);
void app_uninstall(void);
void app_update_done(int how, int show); /* UI thread: WM_UPDATE_DONE (update.c) */

/* ui.c */
int  ui_init(HINSTANCE inst);
void ui_show(void);
void ui_toggle(void);
void ui_refresh(void);
void ui_set_unattended(int on);   /* no message box if the window cannot be created (--selftest) */
void ui_set_lazy(int on);         /* quiet start: the window's content is built on its first show */
HWND ui_hwnd(void);
/* Hides the "Tanı raporu" window if it is open (exit, uninstall, update
 * hand-over: an owned popup is not hidden with its owner). Any thread. */
void ui_hide_report(void);
void ui_tray_menu(HWND owner);
/* Any thread: our window is open, not minimized and in the foreground (the
 * user is in it). */
int  ui_window_in_use(void);
/* UI thread: after a rolled-back update the tray icon comes back (and the
 * window, show = 1, when the user had it open for the click). */
void ui_restore_after_update(int show);
extern int g_payment_domains;
extern int g_ui_preview;                     /* --ui-preview: mock state, no actions */
int  ui_preview_main(int argc, char **argv); /* developer UI preview / screenshots */

/* smart.c */
void smart_network_changed(void);           /* re-read network identity      */
const wchar_t *smart_network_name(void);
const wchar_t *smart_network_id(void);
/* The id the network would get now (smart_network_changed's look-up), with
 * no side effect: nothing stored, the identified id and its memo unchanged.
 * 1 and out set (cap >= 1) when known, 0 when not ("unknown": no route). */
int smart_network_peek(wchar_t *out, size_t cap);
/* Forgets the peek's cached answer (learn_peek_cache_t): when the controller
 * consumes the address-change event and on resume; identification drops it
 * itself. Only MAC-based answers are cached, for 30 s at most (learn.h). */
void smart_network_peek_drop(void);
void smart_order(int *order, int n);         /* best-first preset order       */
void smart_record(int preset, int ok, int avg_ms);
int  smart_record_fast(int preset, int avg_ms);  /* fast-start success, once a day */
int  smart_known(int preset);                /* has history on this network   */
int  smart_learned_count(void);
int  smart_get_dns(int def);
void smart_set_dns(int dns);
int  smart_best(void);                        /* -1 if nothing learned          */
long smart_score(int preset);                 /* learn_score_q today, millionths */
/* this network's record of a preset for the diagnostic report: learn_class
 * today (learn.h LEARN_CLASS_*), trials, ok, ms; returns 0 out of range */
int  smart_rec(int preset, int *cls, int *trials, int *ok, int *ms);

/* app.c: remove one of the user's sites (the trash buttons on Sitelerim,
 * ui.c ms_remove). Any thread. host: the row's name as
 * g_ui.target[i] holds it (a user row: i >= g_ui.nreq). Returns the ticket
 * like post_cmd (0: dropped - queue full, exiting, or more than CMD_QUEUE
 * removals waiting). The controller removes it from Sites= (and Targets=)
 * and refreshes g_ui's rows; a built-in target or a name not watched
 * changes nothing, and the ticket is answered either way. No rescan follows.
 * A test of that very site waiting to be repeated is dropped. */
unsigned post_site_remove(const wchar_t *host);

#endif
