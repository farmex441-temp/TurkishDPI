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
/* why the running method was chosen, as far as home tells it */
enum { UH_WHY_PLAIN, UH_WHY_LEARNED, UH_WHY_NEWMETHOD };
/* the update notice's step (g_ui.update_tag / update_state) */
enum { UH_UPD_NONE, UH_UPD_OFFER, UH_UPD_BUSY, UH_UPD_CHECKING, UH_UPD_FAILED, UH_UPD_STAGED };

typedef struct {
    int state;                  /* UH_ST_* */
    int net_note;               /* UH_NOTE_* (with UH_ST_OFFLINE) */
    const wchar_t *network;     /* network name, NULL or "" unknown */
    int scan_pos, scan_total;   /* the search's step i / n (0 = not known) */
    int learned;                /* methods with history on this network (0 while scanning: first run) */
    int still_trying;           /* the indeterminate wait has lasted motion.duration.still-trying */
    int why;                    /* UH_WHY_* (active) */
    long driver_err;            /* WinDivert error, 0 none */
    int app_err;                /* engine start error: 0 none, 1 a retry can help, 2 it cannot */
    int no_method;              /* the error is "no method opened anything" */
    const wchar_t *detail;      /* the controller's own explanation (errors without a row) */
    int conflict;               /* the start is held by a conflicting program */
    const wchar_t *conflict_name;   /* its name, NULL / "" not known */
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
       UH_A_DRIVER_HELP, UH_A_AV_HELP, UH_A_CONFLICT, UH_A_EXIT };
enum { UH_BTN_PRIMARY, UH_BTN_SECONDARY };
/* footer-left */
enum { UH_FOOT_NONE, UH_FOOT_PAUSE, UH_FOOT_RESUME };
/* notices */
enum { UH_N_PAYOFF, UH_N_PROXY, UH_N_RIVAL, UH_N_UPD, UH_N_FIRSTRUN, UH_N_UPDATED, UH_N_COUNT };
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
    int nnotice;                /* every notice, highest severity first */
    uh_notice_t notice[UH_MAX_NOTICES];
    wchar_t more[48];           /* "{n} bildirim daha ›" ("" with at most one notice) */
    wchar_t more_name[48];      /* the same without the chevron (accessible name) */
} uh_out_t;

/* The mapping (one row of V3-SPEC 2.2 per state). */
void uh_map(const uh_in_t *in, uh_out_t *out);

/* {ağ} longer than max characters: the middle is replaced by "…" (head and
 * tail kept); out has n characters (with the terminator). */
void uh_middle_ellipsis(const wchar_t *in, int max, wchar_t *out, int n);

/*
 * Balanced line breaking (V3-SPEC section 1, decision 16.6): measure() gives
 * the width of s[0..len); a text that fits maxw stays on one line; otherwise
 * it is broken at the space nearest the middle (by measured width), never
 * leaving a single word alone on the last line when another break fits; up to
 * maxbrk breaks (lines = breaks + 1). brk[i] is the index of the space where
 * line i+2 begins after it. Returns the number of lines. A text that does not
 * fit in maxbrk + 1 lines gets the split whose widest line is narrowest; a
 * text without a space stays one line.
 */
typedef int (*uh_measure_fn)(void *ctx, const wchar_t *s, int len);
int uh_wrap(const wchar_t *s, int maxw, uh_measure_fn measure, void *ctx, int *brk, int maxbrk);

#endif
