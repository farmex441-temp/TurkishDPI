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

#define WM_TRAY    (WM_APP + 1)
#define WM_STATUS  (WM_APP + 2)
#define WM_UPDATE_DONE (WM_APP + 3)   /* controller -> UI: wParam 1 restart, 2 broken */
/* Registered message a second (elevated) start posts to bring the running
 * window forward. Never added to the UIPI allow-list: only processes at our
 * integrity level or above can post it, unlike WM_TRAY. */
#define TURKISHDPI_SHOW_MSG L"TurkishDPI.Show"

typedef enum {
    ST_STARTING, ST_SCANNING, ST_ACTIVE, ST_PARTIAL, ST_STANDBY,
    ST_PAUSED, ST_OFFLINE, ST_ERROR
} state_kind_t;

/* CMD_PAUSE / CMD_RESUME are explicit, chosen by the UI from its state
 * snapshot, and ignored by the controller when already in that state: two
 * quick clicks can no longer pause and then start a full rescan. */
enum { CMD_NONE, CMD_RESCAN, CMD_SELECT, CMD_AUTO, CMD_PAUSE, CMD_RESUME,
       CMD_TESTSITE, CMD_AUTOSTART, CMD_UPDATE,
       CMD_PAYMENT /* arg: 1 on, 0 off */,
       CMD_CONFLICT_DONE /* internal: quiet start's conflicting-service question answered */ };

typedef struct {
    state_kind_t kind;
    wchar_t status[128];        /* one line headline              */
    wchar_t detail[160];        /* second line (profile, hint)    */
    wchar_t network[64];        /* adapter name                   */
    int preset;                 /* running preset or -1           */
    int dns;
    int scan_pos, scan_total;
    int ntargets;
    wchar_t target[PROBE_MAX_HOSTS][64];
    int target_ok[PROBE_MAX_HOSTS];    /* -1 unknown, 0 fail, 1 ok */
    int target_ms[PROBE_MAX_HOSTS];
    int avg_ms;                 /* average TCP+TLS set-up time        */
    int dns_ms;                 /* round trip of the chosen clean DNS */
    int hybrid;                 /* hybrid DNS on                      */
    int n_block_ips;            /* learned block-page addresses       */
    long driver_err;            /* last WinDivert error code, 0 = none */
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
    wchar_t update_tag[32];     /* newer release available             */
    int update_state;           /* 0 offered, 1 installing, 2 failed   */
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
} ui_state_t;

/* app.c (autostart_enabled/autostart_set: autostart.c, app_update_done: update.c;
 * autostart_enabled() is 1 (task exists), 0 (not) or -1 (not known yet): test == 1) */
extern CRITICAL_SECTION g_lock;
extern ui_state_t g_ui;
extern int g_auto, g_preset, g_paused, g_payment_protect;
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
void app_open_url(const wchar_t *url);   /* in the user's (non-elevated) shell */
void app_open_file(const wchar_t *path); /* Notepad from System32 */
void app_repair_proxy(void);
void app_uninstall(void);
void app_update_done(int how);           /* UI thread: WM_UPDATE_DONE */

/* ui.c */
int  ui_init(HINSTANCE inst);
void ui_show(void);
void ui_toggle(void);
void ui_refresh(void);
void ui_set_unattended(int on);   /* no message box if the window cannot be created (--selftest) */
HWND ui_hwnd(void);
void ui_tray_menu(HWND owner);
extern int g_payment_domains;
extern int g_ui_preview;                     /* --ui-preview: mock state, no actions */
int  ui_preview_main(int argc, char **argv); /* developer UI preview / screenshots */

/* smart.c */
void smart_network_changed(void);           /* re-read network identity      */
const wchar_t *smart_network_name(void);
const wchar_t *smart_network_id(void);
void smart_order(int *order, int n);         /* best-first preset order       */
void smart_record(int preset, int ok, int avg_ms);
int  smart_known(int preset);                /* has history on this network   */
int  smart_learned_count(void);
int  smart_get_dns(int def);
void smart_set_dns(int dns);
int  smart_best(void);                        /* -1 if nothing learned          */

#endif
