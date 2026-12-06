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
 *   journal       the install journal's format, and what the repair at start
 *                 may do with it (only for the exe it belongs to)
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
/*
 * An AUTOMATIC install must never interrupt a game or anything else the user
 * does: gamepad input does not reach GetLastInputInfo and a windowed game
 * reports QUNS_ACCEPTS_NOTIFICATIONS, so "no input for a while" alone proves
 * nothing. Automatic installs happen only
 *   - at app start, before the engine starts (update_at_start; not here);
 *   - while the session has been "not present" (locked, screen saver, user
 *     switched) for at least UPDPLAN_LOCKED_MS without a break;
 *   - as a fallback for an always-on, never-locked machine: staged for at
 *     least UPDPLAN_OVERDUE_MS AND no keyboard/mouse input for at least
 *     UPDPLAN_IDLE_MS AND Windows accepts notifications AND the foreground
 *     window is the desktop/taskbar (or there is none).
 * A click installs at once. Everything else waits.
 */
typedef struct {
    int auto_mode;         /* "Otomatik güncelle" on                                    */
    int user_asked;        /* the user pressed "Şimdi kur" / "Güncelle"                 */
    int next_start_only;   /* this run gave up (a file was in use, or the new version
                            * was too slow once): only the next start or a click       */
    int controller_busy;   /* a scan, site test, deferred work, network change or a
                            * queued command (pause included)                          */
    int conflict_hold;     /* the conflicting-service question is open                  */
    int quns;              /* UPDPLAN_QUNS_*                                             */
    uint32_t not_present_ms; /* how long QUNS_NOT_PRESENT has held without a break (0: not now) */
    int window_in_use;     /* our window is open, not minimized and in the foreground   */
    int shell_foreground;  /* the foreground window is the desktop or the taskbar, or none */
    uint32_t idle_ms;      /* since the last keyboard/mouse input (whole session)       */
    uint32_t staged_ms;    /* how long this staged update has been waiting              */
} updplan_facts_t;
enum {
    UPDPLAN_INSTALL = 0,
    UPDPLAN_WAIT_OFF,          /* automatic updates are off and nobody asked              */
    UPDPLAN_WAIT_BUSY,         /* the controller is working, or the conflict question     */
    UPDPLAN_WAIT_NEXT_START,   /* this run gave up: the next start (or a click) installs  */
    UPDPLAN_WAIT_FULLSCREEN,   /* a game, presentation or full-screen app                 */
    UPDPLAN_WAIT_WINDOW,       /* the user is in our window: offer "Şimdi kur" there      */
    UPDPLAN_WAIT_LOCKING,      /* locked, but for less than UPDPLAN_LOCKED_MS             */
    UPDPLAN_WAIT_PRESENT       /* the user is there: locked screen or the next start      */
};
#define UPDPLAN_LOCKED_MS    (60u * 1000u)                 /* locked this long: install          */
#define UPDPLAN_OVERDUE_MS   (7u * 24u * 3600u * 1000u)    /* fallback: staged a week ...        */
#define UPDPLAN_IDLE_MS      (60u * 60u * 1000u)           /* ... and an hour without input      */
int updplan_moment(const updplan_facts_t *f);
const char *updplan_moment_name(int m);   /* short English words for the log ("waiting: ...") */

/* ---------- failures shown to the user ----------
 * Automatic mode retries silently; the banner names the reason only after
 * UPDPLAN_SHOW_FAILS consecutive failures. A click (one-click mode or "Yeniden
 * dene") is answered at once. */
#define UPDPLAN_SHOW_FAILS 3
int updplan_show_failure(int user_asked, int fails);
/* The count of consecutive failures (update.c's g_fails: the schedule's
 * back-off above and the banner) after one result. A check that found
 * something to download counts as done only once that download is verified
 * and staged: a download, SHA-256 or package failure after a successful
 * check is a failure like a failed check, so a release that cannot be
 * fetched is retried after 1 h, 6 h, then every 24 h and named in the banner
 * after UPDPLAN_SHOW_FAILS - not downloaded again every hour for ever.
 *   UPDPLAN_R_FAILED  the check, the download/verify/stage, or the install
 *                     from a broken stage failed: fails + 1 (capped)
 *   UPDPLAN_R_DONE    nothing to do (up to date, offered, blocked), or the
 *                     release is staged: 0 */
enum { UPDPLAN_R_FAILED = 1, UPDPLAN_R_DONE = 2 };
#define UPDPLAN_FAILS_CAP 1000
int updplan_fails_after(int fails, int result);

/* ---------- repair at start ----------
 * The repair of an install transaction a killed process left open
 * (sys_update_repair) runs at a normal start only: never in --selftest and
 * never in the process an update just started (--updated-from) - its parent
 * still holds the transaction and its journal (it rolls back if this start
 * is not confirmed); a repair there would complete or drop that journal under
 * it. The next normal start repairs whatever is left. 1 = repair now. */
int updplan_repair_at_start(int started_by_update, int selftest);

/* ---------- the install journal ----------
 * While an install transaction is open, system.c keeps "journal.txt" in the
 * admin-only stage folder, rewritten as a whole (atomically) BEFORE each
 * step. Format 2 (2.2.0 on), every line ending in "\n", in exactly this
 * order:
 *   TurkishDPI update journal 2
 *   tag <the release being installed, vX.Y.Z>
 *   from <the version that started the transaction, vX.Y.Z>
 *   dir <the exe's folder, real path, UTF-8>
 *   exe <the exe's file name, UTF-8>
 *   self <vol> <id> <sha>      the running exe at the start of the transaction
 *   new <vol> <id> <sha>       the new exe the transaction writes (and renames
 *                              into place: the rename keeps its file ID)
 *   wd <name> - <vol> <id> <sha>                        a WinDivert file added
 *   wd <name> <aside> <vol> <id> <sha> <vol> <id> <sha> one replaced: the new
 *                              file, then the old one, moved to <aside>
 *   exeaside <the name the running exe is moved aside to>
 * <vol> = 8 lowercase hex digits (volume serial number), <id> = 16 (file
 * index), <sha> = 64 (SHA-256 of the content). "wd" lines: 0-3, each
 * WinDivert name at most once, <aside> = "<name>.<1-10 digits>.old";
 * "exeaside" at most once, last. Anything else - an unknown or repeated
 * line, a line out of order, bad hex, a field or line that is too long, a
 * missing final newline, a NUL byte - makes the journal unusable.
 * Format 1 (2.1.0) had only tag/dir/exe/wd/exeaside: parsed for tag, dir and
 * exe only (it is never acted on, see updplan_journal_action). A header
 * "TurkishDPI update journal N" with N > 2 is a later version's journal. */
#define UPDPLAN_JOURNAL_MAX  4096       /* the whole file                         */
#define UPDPLAN_JOURNAL_STR  800        /* dir, exe and exeaside (UTF-8 bytes + NUL) */
enum { UPDPLAN_JF_BAD = 0, UPDPLAN_JF_V1 = 1, UPDPLAN_JF_V2 = 2, UPDPLAN_JF_LATER = 3 };
typedef struct {
    uint32_t vol;               /* volume serial number                      */
    uint64_t id;                /* file index (nFileIndexHigh:Low)           */
    unsigned char sha[32];      /* SHA-256 of the content                    */
} updplan_fid_t;
typedef struct {
    int idx;                    /* UPDPLAN_ITEMS index, a WinDivert file      */
    int added;                  /* "-": the folder did not have it            */
    char aside[48];             /* replaced: "<name>.<digits>.old"            */
    updplan_fid_t newf;         /* the file the transaction wrote             */
    updplan_fid_t oldf;         /* replaced: the file it moved to aside       */
} updplan_jwd_t;
typedef struct {
    int format;                 /* UPDPLAN_JF_*                               */
    char tag[32], from[32];     /* from: format 2 only                        */
    char dir[UPDPLAN_JOURNAL_STR], exe[UPDPLAN_JOURNAL_STR];
    updplan_fid_t self, newexe; /* format 2 only                              */
    int nwd;
    updplan_jwd_t wd[3];        /* format 2 only                              */
    char exeaside[UPDPLAN_JOURNAL_STR];   /* "" none                           */
} updplan_journal_t;
/* Fills j; returns j->format (UPDPLAN_JF_BAD: j is zeroed and unusable). */
int updplan_journal_parse(const char *txt, size_t n, updplan_journal_t *j);
/* Lines of format 2: each writes one line (with "\n") to out[cap] and
 * returns its length, 0 when it does not fit or a value is not valid. */
size_t updplan_journal_head(char *out, size_t cap, const char *tag, const char *from, const char *dir,
                            const char *exe, const updplan_fid_t *self, const updplan_fid_t *newexe);
size_t updplan_journal_wd(char *out, size_t cap, int idx, const char *aside, const updplan_fid_t *newf,
                          const updplan_fid_t *oldf);       /* aside NULL: added (oldf unused) */
size_t updplan_journal_exeaside(char *out, size_t cap, const char *aside);

/* ---------- what the repair at start does with a journal ----------
 * The repair acts only for the very exe the transaction belongs to: same
 * folder and exe name as journaled AND the running exe is the journaled
 * "self" file (same volume, file ID and SHA-256: the transaction was
 * interrupted before the exe step or undone up to it) or the journaled "new"
 * file (same volume, file ID and SHA-256: the transaction put it in place).
 * A copy extracted later - even byte-identical - is a new file with a new
 * file ID; a file overwritten in place keeps its ID but not, unless it is
 * byte-identical, its hash. */
enum { UPDPLAN_JX_UNKNOWN = 0, UPDPLAN_JX_SELF, UPDPLAN_JX_NEW, UPDPLAN_JX_OTHER };
/* The running exe (known 0: it could not be read) against j's self/new. A
 * running file that matches both, or matches an ID but not its hash, is
 * OTHER. */
int updplan_journal_exe_is(const updplan_journal_t *j, int known, const updplan_fid_t *running);
typedef struct {
    int format;          /* UPDPLAN_JF_*                                                  */
    int same_place;      /* the journal's dir + exe are this exe's folder + name (0 also:
                          * could not be determined)                                     */
    int exe_is;          /* UPDPLAN_JX_* (format 2)                                       */
    int ver_from;        /* this build's version is the journal's "from" (format 2)       */
    int ver_tag;         /* this build's version is the journal's "tag"                   */
    int age_known;       /* the journal's time could be read                              */
    int64_t age_s;       /* now - the journal's last write (negative: in the future)      */
} updplan_jfacts_t;
enum {
    UPDPLAN_JA_DROP = 0,   /* delete the journal, touch no other file                     */
    UPDPLAN_JA_KEEP,       /* leave the journal for the copy it belongs to, touch nothing */
    UPDPLAN_JA_ROLLBACK,   /* the old exe runs: put its WinDivert files back (checked)    */
    UPDPLAN_JA_COMPLETE    /* the new exe runs: check its WinDivert set, add missing ones */
};
/*
 *   unusable journal                                  -> DROP
 *   format 2, same place, exe SELF, version == from   -> ROLLBACK
 *   format 2, same place, exe NEW,  version == tag    -> COMPLETE
 *   format 1 (2.1.0), same place                      -> DROP: never acted on
 *     (our version runs where 2.1.0 wrote it: either the new exe that 2.1.0
 *     installed - its WinDivert files went in before the exe, nothing to do
 *     - or a copy that replaced 2.1.0's; the journal has no file identities
 *     to tell them apart, and keeping it would let a 2.1.0 copy extracted
 *     there later act on it by its old rules)
 *   everything else (another folder or exe name, another exe in this
 *   folder, an exe that could not be read, versions that do not fit, a
 *   later format): KEEP while younger than UPDPLAN_JOURNAL_KEEP_S, else DROP
 */
#define UPDPLAN_JOURNAL_KEEP_S (2u * 24u * 3600u)
int updplan_journal_action(const updplan_jfacts_t *f);
/* 1 while a journal kept for retry or for another copy is young enough:
 * age known, not in the future (a clock that went back), < UPDPLAN_JOURNAL_KEEP_S. */
int updplan_journal_young(int age_known, int64_t age_s);

/* ---------- one WinDivert file of a journal ----------
 * What sits under the file's name (at_name) and under its aside name
 * (aside), compared with the journal (volume + file ID + SHA-256):  */
enum { UPDPLAN_JS_ABSENT = 0, UPDPLAN_JS_NEW, UPDPLAN_JS_OLD, UPDPLAN_JS_OTHER, UPDPLAN_JS_BUSY };
enum {
    UPDPLAN_JW_NOTHING = 0,  /* already right                                            */
    UPDPLAN_JW_RESTORE,      /* the new file at the name moved aside, the old one back   */
    UPDPLAN_JW_PUT_BACK,     /* the name is free: the old one back                       */
    UPDPLAN_JW_CREATE,       /* the name is free: the new file from the verified stage   */
    UPDPLAN_JW_LEAVE,        /* something else sits there: left alone (logged)           */
    UPDPLAN_JW_RETRY,        /* in use: tried again at the next start                    */
    UPDPLAN_JW_ASIDE         /* the added file moved aside (never deleted directly)      */
};
/*
 * action UPDPLAN_JA_ROLLBACK:
 *   added, at_name NEW     -> ASIDE: exactly the file the update wrote (volume,
 *                             file ID and SHA-256; a fresh extraction has other
 *                             IDs, an overwrite in place other bytes) is renamed
 *                             to "<name>.<n>.old" through its checked handle, as
 *                             the in-process undo does - a new version's driver
 *                             left next to the old exe could fail its pins
 *                             (sys_install_copy) and cost the logon task
 *   added, at_name BUSY    -> RETRY
 *   added, at_name ABSENT  -> NOTHING
 *   added, anything else   -> LEAVE
 *   replaced, at_name OLD                  -> NOTHING (never moved, or back)
 *   replaced, at_name or aside BUSY        -> RETRY
 *   replaced, at_name NEW,    aside OLD    -> RESTORE
 *   replaced, at_name ABSENT, aside OLD    -> PUT_BACK
 *   replaced, anything else                -> LEAVE
 * action UPDPLAN_JA_COMPLETE (aside ignored: "<name>.<n>.old" is removed by
 * sys_update_cleanup):
 *   at_name NEW -> NOTHING, BUSY -> RETRY, ABSENT -> CREATE, else LEAVE
 * any other action -> NOTHING.
 */
int updplan_journal_wd_step(int action, int added, int at_name, int aside);

/* ---------- a release that did not start ----------
 * After a hand-over that failed, the tag is remembered (UpdateFailedTag) with
 * a strike count (UpdateFailedCount). A new version that was only too slow to
 * confirm (logon, an antivirus scanning a new unsigned exe) gets a second
 * chance - at the next app start, not in the same run; one that exited before
 * confirming, did not start, or a package that was refused counts as
 * UPDPLAN_STRIKES at once. A tag with UPDPLAN_STRIKES strikes is not
 * installed automatically any more; a newer release clears the memory; a
 * click tries it again. */
#define UPDPLAN_STRIKES 2
enum { UPDPLAN_HO_TIMEOUT = 1, UPDPLAN_HO_HARD = 2 };   /* too slow / exited, not started, refused */
/* The strike count after a failure of kind outcome; prev = the count stored
 * for the SAME tag (0 when another or none was stored). */
int updplan_strike(int prev, int outcome);
/* 1 if tag may be installed automatically: not a valid tag -> 0; the
 * remembered failed tag with at least UPDPLAN_STRIKES strikes -> 0. */
int updplan_tag_allowed(const char *tag, const char *failed, int strikes);
/* 1 if the remembered failed tag is to be forgotten because latest is a
 * strictly newer release (or failed is not a valid tag at all). */
int updplan_failed_cleared(const char *latest, const char *failed);

/* ---------- a staged or offered release after a check ----------
 * check: sys_check_update's answer (1 latest is newer than this build, 0 it
 * is not, -1 the check failed); latest: its tag (check 1); staged: the tag
 * staged or offered ("" none). 1 keep it, 0 drop it: the latest release is
 * not newer than this build any more (withdrawn), or another release is the
 * latest now (withdrawn, or a newer one: that one is fetched instead). A
 * failed check changes nothing. */
int updplan_keep_staged(int check, const char *latest, const char *staged);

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
