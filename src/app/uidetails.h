/*
 * TurkishDPI - what the "Ayrıntılar" page shows and how it scrolls
 * (docs/design/V3-SPEC.md section 3): the geometry of its one scrolling
 * content area (notice rows, info rows, divider, "Test siteleri" heading,
 * site rows), the scroll arithmetic (clamp, bring into view, the position
 * indicator, wheel and page keys), the row texts and the fitting of long
 * names (two lines, then an ellipsis).
 *
 * Pure C, no Win32 (tests/uidetails_test.c). ui.c measures text with GDI and
 * passes the measure function in; it moves the controls and paints what comes
 * out. Like uihome.c, nothing here formats with the C library's wide printf
 * (msvcrt / ucrt / glibc differ), so it builds everywhere.
 *
 * Coordinates: logical px at 96 DPI. "Content" y is measured from the top of
 * the viewport (content y 0 = window y UD_VIEW_TOP when nothing is scrolled);
 * the window y of a content y is UD_VIEW_TOP + y - offset.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_UIDETAILS_H
#define TURKISHDPI_UIDETAILS_H
#include <wchar.h>
#include "uihome.h"

/* the viewport: below the app bar, above the fixed "Site kontrolü" row (423) */
#define UD_VIEW_TOP 52
#define UD_VIEW_BOTTOM 421
#define UD_VIEW_H (UD_VIEW_BOTTOM - UD_VIEW_TOP)

/* the content's geometry */
#define UD_NOTICE_H 32          /* a notice row (decision 16.18) */
#define UD_NOTICE_H_TWO 48      /* a notice whose text takes two lines (decision 16.26; size.notice.height) */
#define UD_NOTICE_GAP 4         /* between notice rows (one-line rows: 36 apart) */
#define UD_NOTICE_PITCH (UD_NOTICE_H + UD_NOTICE_GAP)   /* the page scrolls, six rows squeeze nothing */
#define UD_ROW_H 40             /* size.row.height: an info row with a one-line value */
#define UD_ROW_H_TWO 56         /* size.row.height-two: a value on two lines */
#define UD_ROW_TEXT_DY 10       /* label and value start 10 below the row's top */
#define UD_LINE_H 20            /* type.body.line */
#define UD_DIVIDER_GAP 8        /* last info row -> divider */
#define UD_HEAD_DY 13           /* divider -> "Yeniden tara" (32 high; the heading is centred in it) */
#define UD_SITES_DY 49          /* divider -> first site row */
#define UD_SITE_H 32            /* size.row.site */
#define UD_PAD_BOTTOM 0         /* under the last site row (its 32 px already leave 6 below the text) */

enum { UD_ROW_NET, UD_ROW_METHOD, UD_ROW_SPEED, UD_ROW_DNS, UD_ROW_LEARNED, UD_ROWS };

typedef struct {
    int nnotice;                /* notice rows at the top (0..UH_MAX_NOTICES) */
    int notice_two[UH_MAX_NOTICES];   /* notice i's text takes two lines (uh_notice_fit) */
    int net_two;               /* the "Ağ" value takes two lines */
    int method_two;             /* the "Yöntem" value takes two lines */
    int nsites;                 /* site rows; 0 = one "Test sitesi yok" row */
} ud_in_t;

typedef struct {
    int nnotice;
    int notice_y[UH_MAX_NOTICES];          /* content y of notice row i */
    int notice_h[UH_MAX_NOTICES];          /* its height: UD_NOTICE_H, UD_NOTICE_H_TWO with two lines */
    int row_y[UD_ROWS], row_h[UD_ROWS];    /* the info rows */
    int divider_y;                         /* 1 px, x 24..376 */
    int rescan_y;                          /* "Yeniden tara" (32 high) and the heading beside it */
    int sites_y;                           /* site row i at sites_y + UD_SITE_H * i */
    int nsite_rows;                        /* >= 1 */
    int height;                            /* the whole content */
} ud_layout_t;

void ud_layout(const ud_in_t *in, ud_layout_t *l);

/* ---------- scrolling (offset = content y shown at the viewport's top) ---------- */
/* the largest offset (0 when the content fits) */
int ud_max_offset(int content_h, int view_h);
/* off within 0..ud_max_offset */
int ud_clamp(int off, int content_h, int view_h);
/* The offset that shows content top..bottom whole, moving as little as
 * possible (an item taller than the view: its top at the view's top). */
int ud_reveal(int off, int top, int bottom, int content_h, int view_h);
/* The position indicator: a thumb in a track of track_h px. Returns 0 (and
 * nothing to draw) when the content fits; otherwise 1 with *thumb_y (from the
 * track's top) and *thumb_h (at least min_h, at most track_h). */
int ud_thumb(int off, int content_h, int view_h, int track_h, int min_h, int *thumb_y, int *thumb_h);
/* Mouse wheel: delta as WM_MOUSEWHEEL gives it (120 per notch, less on
 * high-resolution wheels; > 0 = away from the user), lines per notch (the
 * system setting; < 0 = a page per notch, 0 = no scrolling), line_px and
 * page_px in px. *acc keeps what was not moved yet (start at 0; a change of
 * direction drops it). Returns the px to scroll back (> 0: towards the top,
 * i.e. offset -= result). */
int ud_wheel(int *acc, int delta, int lines, int line_px, int page_px);
/* Page Up / Page Down (page_px) and Home / End: the new offset, clamped. */
enum { UD_KEY_PAGE_UP, UD_KEY_PAGE_DOWN, UD_KEY_HOME, UD_KEY_END };
int ud_key(int key, int off, int content_h, int view_h, int page_px);

/* ---------- texts ---------- */
#define UD_UNKNOWN L"\x2014"    /* "—": a value that is not known, never guessed */
/* "Hız": under 250 ms iyi, 250-600 ms orta, over 600 ms yavaş; <= 0 none */
#define UD_SPEED_GOOD_BELOW 250
#define UD_SPEED_FAIR_MAX 600
enum { UD_SPEED_NONE, UD_SPEED_GOOD, UD_SPEED_FAIR, UD_SPEED_SLOW };
int ud_speed(int ms);
const wchar_t *ud_speed_word(int speed);                 /* "iyi", "orta", "yavaş"; "" none */
void ud_speed_text(int ms, wchar_t *out, int n);         /* "149 ms · iyi" or "—" */
void ud_dns_text(const wchar_t *name, int ms, wchar_t *out, int n);   /* "OpenDNS · 42 ms", "OpenDNS", "—" */
void ud_learned_text(int learned, int total, wchar_t *out, int n);    /* "3 / 10 yöntem bu ağda denendi" */
/* a site row's value: ok > 0 "148 ms" (no time: "açık"), ok == 0 "engelli", ok < 0 "—" */
void ud_site_value(int ok, int ms, wchar_t *out, int n);
/* its screen-reader text: "discord.com: 148 ms", "...: engelli", "...: denenmedi" */
void ud_site_mirror(const wchar_t *host, int ok, int ms, wchar_t *out, int n);
/* the method control: "Otomatik" / "Elle"; its accessible name "Yöntem: Otomatik, değiştir" */
const wchar_t *ud_mode_label(int automatic);
void ud_mode_name(int automatic, wchar_t *out, int n);
/* the network name is known: not empty and not smart.c's placeholder "Ağ" */
int ud_network_known(const wchar_t *name);

/* ---------- fitting (measure as in uihome.h) ---------- */
/* s on one line of maxw: s itself, or its head and tail around "…" (the
 * longest such text that fits; uh_middle_ellipsis). Returns 1 if shortened. */
int ud_fit_middle(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx, wchar_t *out, int n);
/* s on at most two lines of maxw, broken at the space nearest the middle
 * (uh_wrap). When it does not fit: middle = 1 shortens it in the middle
 * (network names), middle = 0 ends it at a word with "…" (uh_fit_words).
 * Returns the number of lines (1 or 2); *brk = the space where line 2
 * begins after it (with 2 lines). */
int ud_fit_two(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx, int middle, wchar_t *out, int n, int *brk);

#endif
