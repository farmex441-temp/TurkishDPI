/*
 * TurkishDPI - what the home screen shows (docs/design/V3-SPEC.md sections
 * 2.2 and 10): controller state in, headline / sub-line / status glyph /
 * action slot / footer rule / notices out. Plus the balanced line break of
 * section 1 (decision 16.6) and the middle ellipsis of long network names.
 *
 * Pure C, no Win32 (tests/uihome_test.c: one case per row of the spec's
 * table). ui.c copies the fields of g_ui it needs into uh_in_t, calls
 * uh_map() and draws what comes out; it decides nothing about the texts.
 * Strings are wide literals; nothing here formats with the C library's
 * wide printf (msvcrt / ucrt / glibc differ), so it builds everywhere.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_UIHOME_H
#define TURKISHDPI_UIHOME_H
#include <wchar.h>

/* the controller's state, in the order (and with the numbers) of app.h's
 * state_kind_t; ui.c checks the two lists against each other at compile time */
enum { UH_ST_STARTING, UH_ST_SCANNING, UH_ST_ACTIVE, UH_ST_PARTIAL, UH_ST_STANDBY, UH_ST_PAUSED,
       UH_ST_OFFLINE, UH_ST_ERROR, UH_ST_MANAGED };
/* g_ui.net_note (NOTE_* in app.h) */
enum { UH_NOTE_NONE, UH_NOTE_CAPTIVE, UH_NOTE_CLOCK };
/* what a busy state is doing (app.h PH_*, same numbers; ui.c checks them) */
enum { UH_PH_NONE, UH_PH_CHECK, UH_PH_SCAN, UH_PH_RESTART, UH_PH_SITE, UH_PH_START };
/* the update notice's step (g_ui.update_tag / update_state) */
enum { UH_UPD_NONE, UH_UPD_OFFER, UH_UPD_BUSY, UH_UPD_CHECKING, UH_UPD_FAILED, UH_UPD_STAGED };

typedef struct {
    int state;                  /* UH_ST_* */
    int net_note;               /* UH_NOTE_* (with UH_ST_OFFLINE) */
    const wchar_t *network;     /* network name, NULL or "" unknown */
    int phase;                  /* UH_PH_* (busy states) */
    int scan_pos, scan_total;   /* the search's step i / n (0 = not known); shown only in UH_PH_SCAN */
    int first_run;              /* the scan in progress began with nothing learned (g_ui.first_run) */
    int still_trying;           /* the indeterminate wait has lasted motion.duration.still-trying */
    int new_method;             /* active: a rescan ended on another method (g_ui.new_method) */
    int learned_net;            /* active: the method came from this network's record (WHY_KNOWN_NET) */
    int unverified;             /* active: every built-in target is unreachable, nothing verifies the
                                 * method (g_ui.reach_empty, 3.0.0 L2) */
    const wchar_t *pause_at;    /* paused: "ss:dd" when a timed pause ends (local), NULL / "" untimed */
    long driver_err;            /* WinDivert error, 0 none */
    int app_err;                /* engine start error: 0 none, 1 a retry can help, 2 it cannot */
    int no_method;              /* the error is "no method opened anything" (g_ui.no_method) */
    int retry_due;              /* the error is retried by the controller itself (g_ui.retry_due) */
    const wchar_t *detail;      /* the controller's own explanation (errors without a row) */
    int conflict;               /* the start is held by a conflicting program (g_ui.conflict) */
    const wchar_t *conflict_name;   /* its name, NULL / "" not known */
    int conflict_box;           /* the question's box is open (the button can bring it forward) */
    /* notices */
    int payment_off;            /* bank sites are not left alone */
    int firstrun_offer;         /* "Windows ile başlasın mı?" (first run done, not dismissed) */
    const wchar_t *updated_ver; /* "Sürüm x yüklendi" (one-time; NULL / "" none) */
    int proxy_broken;           /* the system proxy points at nothing */
    const wchar_t *rival;       /* another bypass tool runs (NULL / "" none) */
    int upd;                    /* UH_UPD_* */
    const wchar_t *upd_tag, *upd_why;
} uh_in_t;

/* status glyph (V3-SPEC 6.1) */
enum { UH_GL_OK, UH_GL_WARN, UH_GL_ERROR, UH_GL_IDLE, UH_GL_MANAGED, UH_GL_PAUSED, UH_GL_OFFLINE,
       UH_GL_BUSY, UH_GL_BUSY_IND, UH_GL_QUESTION, UH_GL_CAPTIVE, UH_GL_CLOCK, UH_GL_COMPLETING };
/* tone: which status.* / tint.* colour */
enum { UH_TONE_OK, UH_TONE_WARN, UH_TONE_ERROR, UH_TONE_IDLE, UH_TONE_BUSY };
/* what an action button does */
enum { UH_A_NONE, UH_A_SITECHECK, UH_A_RETRY, UH_A_RESUME, UH_A_CAPTIVE, UH_A_CLOCK, UH_A_NETGATE,
       UH_A_DRIVER_HELP, UH_A_AV_HELP, UH_A_CONFLICT };
enum { UH_BTN_PRIMARY, UH_BTN_SECONDARY };
/* footer-left */
enum { UH_FOOT_NONE, UH_FOOT_PAUSE, UH_FOOT_RESUME };
/* notices, in the order home picks them (decision 16.18): an update first
 * (running, ready, failed, rolled back - a running update is always seen),
 * then the proxy repair, the rival tool, the one-time ones, and payment-off
 * LAST (a lasting choice never hides an actionable notice) */
enum { UH_N_UPD, UH_N_PROXY, UH_N_RIVAL, UH_N_FIRSTRUN, UH_N_UPDATED, UH_N_PAYOFF, UH_N_COUNT };
enum { UH_NT_INFO, UH_NT_WARN, UH_NT_ERROR };
enum { UH_NA_NONE, UH_NA_AUTOSTART, UH_NA_PAYMENT, UH_NA_PROXY, UH_NA_UPD_INSTALL, UH_NA_UPD_RETRY };

#define UH_TEXT 200
#define UH_MAX_NOTICES 6

typedef struct {
    int id;                     /* UH_N_* */
    int tone;                   /* UH_NT_* */
    int action;                 /* UH_NA_* */
    int closable;               /* has the close button ("Kapat") */
    wchar_t text[UH_TEXT];
    const wchar_t *action_label;   /* "" without an action */
} uh_notice_t;

typedef struct {
    int glyph, tone;            /* UH_GL_*, UH_TONE_* */
    int progress_num, progress_den;   /* UH_GL_BUSY: the arc is num / den */
    int head_id, sub_id;        /* identity of the texts (a swap animates only when these change) */
    const wchar_t *head;
    wchar_t sub[UH_TEXT];
    int nact;                   /* 0, 1 or 2 buttons in the action slot */
    int act[2], act_kind[2];    /* UH_A_*, UH_BTN_* */
    wchar_t act_label[2][48];
    int footer;                 /* UH_FOOT_* */
    int nnotice;                /* every notice, in UH_N_* order (home draws the first) */
    uh_notice_t notice[UH_MAX_NOTICES];
    wchar_t more[48];           /* "{n} bildirim daha ›" ("" with at most one notice) */
    wchar_t more_name[48];      /* the same without the chevron (accessible name) */
} uh_out_t;

/* The mapping (one row of V3-SPEC 2.2 per state). */
void uh_map(const uh_in_t *in, uh_out_t *out);

/* The first-run "Windows ile başlasın mı?" offer (uh_in_t.firstrun_offer):
 * after a first scan this session (scan_seen), never once it was answered or
 * closed (dismissed) or the ini says it was answered once (answered), only
 * while autostart is off (autostart 0: off, 1 on, -1 unknown) and only in the
 * active state with something verified - an active state in which nothing
 * verifies the method (unverified, 3.0.0 L2) waits for a check that does. */
int uh_firstrun_offer(int scan_seen, int dismissed, int answered, int state, int unverified, int autostart);

/* The driver-error row a WinDivert error gets (V3-SPEC 16.21). */
enum { UH_DRV_NONE, UH_DRV_DOWNLOAD /* 2, 126, 193, 1006: files missing / wrong */,
       UH_DRV_AV /* 1275, 1920 */, UH_DRV_TEXT /* any other: the controller's text, no button */ };
int uh_driver_row(long err);

/* {ağ} longer than max characters: the middle is replaced by "…" (head and
 * tail kept, never half of a UTF-16 surrogate pair); out has n characters
 * (with the terminator). */
void uh_middle_ellipsis(const wchar_t *in, int max, wchar_t *out, int n);

/*
 * Balanced line breaking (V3-SPEC section 1, decision 16.6): measure() gives
 * the width of s[0..len); a text that fits maxw stays on one line; otherwise
 * it is broken at the space nearest the middle (by measured width), never
 * leaving a single word alone on the last line when another break fits; up to
 * maxbrk breaks (lines = breaks + 1). brk[i] is the index of the space where
 * line i+2 begins after it: the last space of a run of spaces, so no line
 * begins with a space (U3g); the earlier spaces of the run stay at the end of
 * line i+1 and count in its measured width (callers draw and measure
 * s[start..brk) as one line). Returns the number of lines. A text that does
 * not fit in maxbrk + 1 lines gets the split whose widest line is narrowest; a
 * text without a space between two words stays one line.
 */
typedef int (*uh_measure_fn)(void *ctx, const wchar_t *s, int len);
int uh_wrap(const wchar_t *s, int maxw, uh_measure_fn measure, void *ctx, int *brk, int maxbrk);

/* s in at most maxbrk + 1 lines of maxw (uh_wrap): out = s when it fits,
 * else s ended at a word boundary with "…" (trailing spaces and , ; : cut),
 * the longest such text that fits. Only when not even the first word with
 * "…" fits is that word kept whole with "…" (it overflows) - and when out
 * cannot hold the whole first word, the word is cut to n - 2 characters
 * (never between the two halves of a surrogate pair). Returns 1 when it was
 * shortened. out has n characters (with the terminator). */
int uh_fit_words(const wchar_t *s, int maxw, uh_measure_fn measure, void *ctx, int maxbrk, wchar_t *out, int n);

/*
 * A notice's text (home's notice, Ayrıntılar' notice rows; decision 16.26).
 * uh_notice_maxw: the device px a text gets in the logical column x..x+w at
 * scale - the rectangle ui.c's rc() makes (each edge rounded on its own),
 * less 2 px so DrawText's own rounding never clips the line; at least 1.
 * uh_notice_fit: s on one line of maxw when it fits; otherwise on two lines
 * broken at the space nearest the middle (uh_wrap); a text that does not fit
 * two lines ends at a word with "…" (uh_fit_words) - never shortened
 * otherwise; cut inside a word only as uh_fit_words says (a first word longer
 * than out). Returns the number of lines (1 or 2);
 * *brk = the space where line 2 begins after it (0 with one line). out has n
 * characters (with the terminator).
 */
int uh_notice_maxw(int x, int w, float scale);
int uh_notice_fit(const wchar_t *s, int maxw, uh_measure_fn measure, void *ctx, wchar_t *out, int n, int *brk);

#endif
