/*
 * TurkishDPI - decisions of the automatic updater, kept pure so they can be
 * unit tested (tests/updplan_test.c). No Win32 here: update.c and system.c
 * gather the facts (clock, Windows' notification state, idle time, files)
 * and act on the answers.
 *
 *   schedule      when to ask GitHub for the latest release next
 *   moment        whether a staged update may be installed now
 *   manifest      the small text file that describes a staged update
 *   failed tag    a release that was rolled back is not tried again
 *                 automatically; a newer release clears it
 *   swap plan     which WinDivert files an update replaces, adds or keeps
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_UPDPLAN_H
#define TURKISHDPI_UPDPLAN_H
#include <stddef.h>
#include <stdint.h>

/* ---------- the files of a release package ---------- */
enum { UPDPLAN_EXE = 0, UPDPLAN_WINDIVERT = 1, UPDPLAN_TEXT = 2 };
typedef struct { const char *name; int kind; } updplan_item_t;
#define UPDPLAN_NITEMS 9
/* Index 0 is the exe; 1 WinDivert.dll, 2 WinDivert64.sys, 3 WinDivert32.sys;
 * 4.. the licence and read-me texts. */
extern const updplan_item_t UPDPLAN_ITEMS[UPDPLAN_NITEMS];
#define UPDPLAN_IDX_DLL   1
#define UPDPLAN_IDX_SYS64 2
#define UPDPLAN_IDX_SYS32 3
/* Index of an item by its exact name (ASCII, case-insensitive), -1 if none. */
int updplan_item_index(const char *name);

/* ---------- schedule ----------
 * Times are wall-clock seconds (any epoch, the caller's). A check that
 * succeeded (whatever it found) is followed by the next one after
 * UPDPLAN_INTERVAL_S; consecutive failures back off to 1 h, 6 h, 24 h. Every
 * wait gets +-1/12 of it as jitter from rnd (so many installations do not ask
 * at the same moment): 6 h +- 30 min. The first check of a run waits for the
 * protection to be up (update.c) and then UPDPLAN_FIRST_DELAY_S. GitHub
 * allows 60 unauthenticated API requests per hour and address; the worst
 * case here is one per hour (after a failure). */
#define UPDPLAN_FIRST_DELAY_S (2u * 60u)
#define UPDPLAN_INTERVAL_S    (6u * 3600u)
#define UPDPLAN_BACKOFF1_S    (1u * 3600u)
#define UPDPLAN_BACKOFF2_S    (6u * 3600u)
#define UPDPLAN_BACKOFF3_S    (24u * 3600u)
/* The wait after the last attempt: fails = consecutive failures (0 after a
 * success), jitter from rnd. */
uint64_t updplan_wait_s(int fails, uint32_t rnd);
/* When the next check is due (absolute seconds). last = time of the last
 * attempt, 0 = never (due now). A last attempt in the future (the clock was
 * set back) or a due time already passed gives now. */
uint64_t updplan_next_check(uint64_t now, uint64_t last, int fails, uint32_t rnd);

/* ---------- when to install a staged update ----------
 * Windows' own answer to "may I bother the user now?"
 * (SHQueryUserNotificationState, values as QUNS_*); UPDPLAN_QUNS_UNKNOWN when
 * the call is missing or failed. */
enum {
    UPDPLAN_QUNS_UNKNOWN = 0,
    UPDPLAN_QUNS_NOT_PRESENT = 1,            /* screen saver, locked, another user */
    UPDPLAN_QUNS_BUSY = 2,                   /* full-screen application */
    UPDPLAN_QUNS_RUNNING_D3D_FULL_SCREEN = 3,/* full-screen Direct3D game */
    UPDPLAN_QUNS_PRESENTATION_MODE = 4,
    UPDPLAN_QUNS_ACCEPTS_NOTIFICATIONS = 5,
    UPDPLAN_QUNS_QUIET_TIME = 6,             /* first hour after a new user's logon */
    UPDPLAN_QUNS_APP = 7                     /* a full-screen Store app (Windows 8) */
};
typedef struct {
    int auto_mode;         /* "Otomatik güncelle" on                                    */
    int user_asked;        /* the user pressed "Şimdi kur" / "Güncelle"                 */
    int controller_busy;   /* a scan, site test, deferred work, network change or a
                            * queued command (pause included)                          */
    int conflict_hold;     /* the conflicting-service question is open                  */
    int quns;              /* UPDPLAN_QUNS_*                                             */
    int window_in_use;     /* our window is open, not minimized and in the foreground   */
    uint32_t idle_ms;      /* since the last keyboard/mouse input (whole session)       */
    uint32_t staged_ms;    /* how long this staged update has been waiting              */
} updplan_facts_t;
enum {
    UPDPLAN_INSTALL = 0,
    UPDPLAN_WAIT_OFF,          /* automatic updates are off and nobody asked              */
    UPDPLAN_WAIT_BUSY,         /* the controller is working, or the conflict question     */
    UPDPLAN_WAIT_FULLSCREEN,   /* a game, presentation or full-screen app                 */
    UPDPLAN_WAIT_WINDOW,       /* the user is in our window: offer "Şimdi kur" there      */
    UPDPLAN_WAIT_ACTIVE        /* the user is active: wait for an idle moment             */
};
#define UPDPLAN_IDLE_MS      (10u * 60u * 1000u)        /* idle long enough: install      */
#define UPDPLAN_OVERDUE_MS   (24u * 3600u * 1000u)      /* waited this long: ...          */
#define UPDPLAN_SHORT_IDLE_MS (60u * 1000u)             /* ... a minute without input does */
int updplan_moment(const updplan_facts_t *f);
const char *updplan_moment_name(int m);   /* short English word for the log */

/* ---------- failures shown to the user ----------
 * Automatic mode retries silently; the banner names the reason only after
 * UPDPLAN_SHOW_FAILS consecutive failures. A click (one-click mode or "Yeniden
 * dene") is answered at once. */
#define UPDPLAN_SHOW_FAILS 3
int updplan_show_failure(int user_asked, int fails);

/* ---------- a release that did not start ----------
 * failed: the tag remembered after a rollback ("" = none). 1 if tag may be
 * installed automatically: not the failed one (strict tags compared by
 * value). */
int updplan_tag_allowed(const char *tag, const char *failed);
/* 1 if the remembered failed tag is to be forgotten because latest is a
 * strictly newer release (or failed is not a valid tag at all). */
int updplan_failed_cleared(const char *latest, const char *failed);

/* ---------- manifest of a staged update ----------
 *   TurkishDPI staged update 1\n
 *   tag v2.1.1\n
 *   file <name> <size> <64 lowercase hex sha256>\n     (one per staged file)
 *   end\n
 * Names are UPDPLAN_ITEMS names, each at most once; the exe must be there;
 * sizes 1..UPD_MAX_ENTRY; nothing after "end". Lines end with "\n" ("\r\n"
 * is not written and not accepted). */
#define UPDPLAN_MANIFEST_MAX 2048
typedef struct {
    char tag[32];
    int have[UPDPLAN_NITEMS];
    uint32_t size[UPDPLAN_NITEMS];
    unsigned char sha[UPDPLAN_NITEMS][32];
} updplan_manifest_t;
/* 1 valid (m filled), 0 not. */
int updplan_manifest_parse(const char *txt, size_t n, updplan_manifest_t *m);
/* Writes m (which must be valid) into out[cap]; returns the length without
 * a terminator, 0 when m is invalid or out is too small. */
size_t updplan_manifest_write(const updplan_manifest_t *m, char *out, size_t cap);
/* 1 if both describe the same tag and exactly the same files. */
int updplan_manifest_equal(const updplan_manifest_t *a, const updplan_manifest_t *b);

/* ---------- which WinDivert files an update touches ----------
 * For each UPDPLAN_ITEMS index of kind WINDIVERT: in_zip (the package has
 * it) and folder (what the exe's folder has): */
enum { UPDPLAN_F_ABSENT = 0, UPDPLAN_F_SAME, UPDPLAN_F_DIFFERS };   /* unreadable counts as DIFFERS */
enum { UPDPLAN_A_NONE = 0, UPDPLAN_A_KEEP, UPDPLAN_A_REPLACE, UPDPLAN_A_ADD };
/* needed_sys: the driver index this system loads (UPDPLAN_IDX_SYS64 or
 * UPDPLAN_IDX_SYS32). Fills action[] for the three WinDivert indices (others
 * set to NONE). Returns 1, or 0 (refused: the package lacks WinDivert.dll or
 * the driver this system needs - the new exe would pin files it does not
 * bring). A file the package does not ship is kept as it is. */
int updplan_swap_plan(const int in_zip[UPDPLAN_NITEMS], const int folder[UPDPLAN_NITEMS], int needed_sys,
                      int action[UPDPLAN_NITEMS]);

#endif
