/*
 * TurkishDPI - the window's controls as ONE list (ui.c builds its control
 * table and its click dispatcher from it; tests/uictl_test.c checks it
 * without a window): every control the window creates is dispatched, ids
 * are unique and contiguous, every control lies inside the 400x520 page and
 * no two controls of one page overlap. Pure: no Win32 here.
 *
 * Why: a switch added after the last id of a hand-written range
 * ("id >= ID_TAB0 && id <= ID_EXIT") was created and drawn but every click,
 * Space, Enter and UIA Invoke on it was ignored.
 *
 * Pages (docs/design/V3-SPEC.md sections 2-5): home is the root; Ayrıntılar,
 * Ayarlar and Site kontrolü are pushed on top of it and have the back button
 * (PG_PUSHED: on every pushed page, never on home).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_UICTL_H
#define TURKISHDPI_UICTL_H

#define UICTL_BASE_W 400
#define UICTL_BASE_H 520

enum { PG_HOME, PG_DETAILS, PG_SETTINGS, PG_SITE,
       /* U3d: "Sitelerim" and the uninstall confirmation, both pushed from Ayarlar */
       PG_MYSITES, PG_UNINSTALL,
       PG_COUNT, PG_ALL = -1, PG_PUSHED = -2 };
/* K_ICON: icon button (gear, back; hit 40, visual 32); K_TEXT: text button
 * (h32, optional 16 px icon); K_MORE: the "n bildirim daha ›" link (accent
 * text, 40 px band); K_NOTICE_ACT / K_CLOSE: the notice's action and close
 * buttons (drawn on the notice's tint) */
enum { K_ICON, K_PRIMARY, K_SECONDARY, K_SMALL, K_LINK, K_TOGGLE, K_DANGER, K_TEXT, K_MORE, K_NOTICE_ACT,
       K_CLOSE, K_ROW_ACT, K_NAV, K_MENU };
/* K_ROW_ACT: the action of a notice row on Ayrıntılar (drawn on the row's
 * tint); K_NAV: a list row that opens a page (label left, chevron right);
 * K_MENU: an accent text button with a chevron-down that opens a menu
 * (Ayrıntılar' "Otomatik" / "Elle" method control) */

/* The ids in creation (= Tab) order are the order of UICTL_LIST below; the
 * numbers only have to be unique. --press / --focus take an offset from
 * ID_BACK. ui.c moves the back button behind "İptal" on the site page
 * (section 7: field -> Kontrol et -> İptal -> back there). */
enum { ID_BACK = 200, ID_ACTION, ID_ACTION2, ID_N_ACT, ID_N_CLOSE, ID_MORE, ID_PAUSE, ID_DETAILS, ID_GEAR,
       ID_CHANGE, ID_RESCAN,
       /* U3d: four rows left Ayarlar; their numbers stay taken (retired, no
        * control, never dispatched) so every id after them keeps its number
        * (--focus / --press offsets, the smoke cases' CLICK<id>) */
       ID_RETIRED_211 /* was ID_T_AUTO */, ID_T_START, ID_T_PAY, ID_T_UPD,
       ID_RETIRED_215 /* was ID_L_LOG */, ID_RETIRED_216 /* was ID_L_INI */, ID_L_AV,
       ID_RETIRED_218 /* was ID_L_GH */,
       ID_REPORT, ID_UNINSTALL, ID_EXIT, ID_TEST,
       /* appended (3.0.0 U3b round 1) so the offsets of the ids above stay */
       ID_DN_ACT0, ID_DN_ACT1, ID_DN_ACT2, ID_DN_ACT3, ID_DN_ACT4, ID_DN_ACT5, ID_SITE_ROW,
       /* appended (3.0.0 U3c) */
       ID_DT_LOG,
       /* appended (3.0.0 U3e): "İptal" on the site check's searching card */
       ID_SITE_CANCEL, ID_CTL_END };

/* U3d: a second contiguous block (400..449) for the Ayarlar rows, Sitelerim and
 * the uninstall confirmation. ID_MS_DEL0 + k is the trash button of user site
 * row k (at most UICTL_MS_ROWS rows: the 8 hosts the probe list can hold). */
#define UICTL_MS_ROWS 8
enum { ID_U3D_FIRST = 400, ID_MYSITES = ID_U3D_FIRST, ID_VER_CHECK,
       ID_MS_DEL0, ID_MS_DEL1, ID_MS_DEL2, ID_MS_DEL3, ID_MS_DEL4, ID_MS_DEL5, ID_MS_DEL6, ID_MS_DEL7,
       ID_MS_ADD, ID_UN_CANCEL, ID_UN_OK, ID_U3D_END };

/* X(id, page, kind, x, y, w, h): logical px; hit areas >= 32 px tall.
 * Moved or sized by ui.c at run time (their entries are the nominal place):
 * ID_ACTION (352 wide with one button, 236 next to ID_ACTION2), the notice's
 * buttons (right-aligned in the notice), ID_MORE, ID_PAUSE and ID_DETAILS
 * (width from their text; ID_DETAILS keeps its right edge at 384), and on
 * Ayrıntılar the controls of the scrolling content (uidetails.c lays it out,
 * ui.c places them at 52 + content y - offset and clips them to the viewport
 * 52..421): ID_DN_ACTn in notice row n, ID_CHANGE in the "Yöntem" row and
 * ID_RESCAN beside the "Test siteleri" heading, both right-aligned to 384.
 * Their entries here are only places that do not overlap. ID_SITE_ROW and
 * ID_DT_LOG ("Günlüğü aç") are fixed at the bottom; ID_DT_LOG's width comes
 * from its text. ID_SITE_CANCEL ("İptal") sits at the right edge of the site
 * check's result card, top-aligned with its title: the card's height and
 * place come from its texts, so only its entry's size is fixed (64 x 32). */
#define UICTL_LIST(X) \
    X(ID_BACK,      PG_PUSHED,   K_ICON,         8,   4,  40, 40) \
    X(ID_ACTION,    PG_HOME,     K_SECONDARY,   24, 326, 236, 40) \
    X(ID_ACTION2,   PG_HOME,     K_SECONDARY,  268, 326, 108, 40) \
    X(ID_N_ACT,     PG_HOME,     K_NOTICE_ACT, 272, 383,  56, 32) \
    X(ID_N_CLOSE,   PG_HOME,     K_CLOSE,      336, 383,  32, 32) \
    X(ID_MORE,      PG_HOME,     K_MORE,        24, 423, 200, 40) \
    X(ID_PAUSE,     PG_HOME,     K_TEXT,        16, 476, 120, 32) \
    X(ID_DETAILS,   PG_HOME,     K_TEXT,       284, 476, 100, 32) \
    X(ID_GEAR,      PG_HOME,     K_ICON,       344,   4,  40, 40) \
    X(ID_DN_ACT0,   PG_DETAILS,  K_ROW_ACT,    296,  52,  80, 32) \
    X(ID_DN_ACT1,   PG_DETAILS,  K_ROW_ACT,    296,  88,  80, 32) \
    X(ID_DN_ACT2,   PG_DETAILS,  K_ROW_ACT,    296, 124,  80, 32) \
    X(ID_DN_ACT3,   PG_DETAILS,  K_ROW_ACT,    296, 160,  80, 32) \
    X(ID_DN_ACT4,   PG_DETAILS,  K_ROW_ACT,    296, 196,  80, 32) \
    X(ID_DN_ACT5,   PG_DETAILS,  K_ROW_ACT,    296, 232,  80, 32) \
    X(ID_CHANGE,    PG_DETAILS,  K_MENU,       292, 312,  92, 32) \
    X(ID_RESCAN,    PG_DETAILS,  K_TEXT,       264, 380, 120, 32) \
    X(ID_SITE_ROW,  PG_DETAILS,  K_NAV,         12, 423, 376, 36) \
    X(ID_DT_LOG,    PG_DETAILS,  K_TEXT,        16, 476, 120, 32) \
    /* U3d: Ayarlar as ListRows (V3-SPEC 4), top to bottom = Tab order; the version
     * row's label is painted, "Denetle" sits at its right; "Çıkış" is
     * right-aligned to 384 (its width from its text) */ \
    X(ID_MYSITES,   PG_SETTINGS, K_NAV,         12,  52, 376, 40) \
    X(ID_T_PAY,     PG_SETTINGS, K_TOGGLE,      12,  92, 376, 56) \
    X(ID_T_START,   PG_SETTINGS, K_TOGGLE,      12, 157, 376, 56) \
    X(ID_T_UPD,     PG_SETTINGS, K_TOGGLE,      12, 213, 376, 56) \
    X(ID_REPORT,    PG_SETTINGS, K_NAV,         12, 278, 376, 40) \
    X(ID_L_AV,      PG_SETTINGS, K_NAV,         12, 318, 376, 40) \
    X(ID_VER_CHECK, PG_SETTINGS, K_TEXT,       300, 371,  84, 32) \
    X(ID_UNINSTALL, PG_SETTINGS, K_NAV,         12, 407, 376, 40) \
    X(ID_EXIT,      PG_SETTINGS, K_TEXT,       300, 476,  84, 32) \
    /* U3d: Sitelerim (row k at 112 + 41 k; "Site ekle…" 16 below the last row,
     * moved by ui.c) and the uninstall confirmation */ \
    X(ID_MS_DEL0,   PG_MYSITES,  K_ICON,       340, 112,  40, 40) \
    X(ID_MS_DEL1,   PG_MYSITES,  K_ICON,       340, 153,  40, 40) \
    X(ID_MS_DEL2,   PG_MYSITES,  K_ICON,       340, 194,  40, 40) \
    X(ID_MS_DEL3,   PG_MYSITES,  K_ICON,       340, 235,  40, 40) \
    X(ID_MS_DEL4,   PG_MYSITES,  K_ICON,       340, 276,  40, 40) \
    X(ID_MS_DEL5,   PG_MYSITES,  K_ICON,       340, 317,  40, 40) \
    X(ID_MS_DEL6,   PG_MYSITES,  K_ICON,       340, 358,  40, 40) \
    X(ID_MS_DEL7,   PG_MYSITES,  K_ICON,       340, 399,  40, 40) \
    X(ID_MS_ADD,    PG_MYSITES,  K_SECONDARY,   24, 456, 352, 40) \
    X(ID_UN_CANCEL, PG_UNINSTALL, K_SECONDARY,  24, 456, 172, 40) \
    X(ID_UN_OK,     PG_UNINSTALL, K_DANGER,    204, 456, 172, 40) \
    X(ID_TEST,      PG_SITE,     K_PRIMARY,     24, 160, 352, 40) \
    X(ID_SITE_CANCEL, PG_SITE,   K_TEXT,       296, 232,  64, 32)

#define UICTL_CASE_(id, page, kind, x, y, w, h) case id:
/* 1 if id is one of the window's controls: the ONLY test the dispatcher
 * (WM_COMMAND, Enter) uses. */
static inline int uictl_known(int id) {
    switch (id) {
    UICTL_LIST(UICTL_CASE_)
        return 1;
    default:
        return 0;
    }
}

/* 1 for a retired id: a number that stays taken but has no control */
static inline int uictl_retired(int id) {
    return id == ID_RETIRED_211 || id == ID_RETIRED_215 || id == ID_RETIRED_216 || id == ID_RETIRED_218;
}

/* 1 if a control of page `cp` (a PG_* value or PG_ALL / PG_PUSHED) is on
 * page p */
static inline int uictl_on_page(int cp, int p) {
    return cp == p || cp == PG_ALL || (cp == PG_PUSHED && p != PG_HOME);
}

/* 1 if page p, arrived at again (back, Esc, Alt+Left, a shortcut down the
 * stack), may get the focus back on control id - the one that had it when p
 * was left. Never on the uninstall confirmation (every arrival starts on
 * "Vazgeç") and never on a destructive control: "Kaldır", or a Sitelerim
 * trash button (its row may show another site by then); those pages start
 * on their first control instead. */
static inline int uictl_focus_returns(int p, int id) {
    if (p == PG_UNINSTALL || id == ID_UN_OK) return 0;
    return !(id >= ID_MS_DEL0 && id <= ID_MS_DEL7);
}

/* B4: 1 if a mouse press on a control (at now) is a later press of a double
 * (or triple) click whose first click came before a page change, so it must
 * be ignored: the page changed at or after the previous press (last, 0:
 * none) or that press was itself ignored (last_ignored: a triple click), and
 * the press comes within the double-click time - at most
 * UICTL_DBL_CAP_MS, so a long system setting does not leave the new page
 * dead - and is a double click message (dblclk: the same control was under
 * both presses) or lies within the double-click rectangle cx x cy around the
 * previous press (dx, dy: its distance; Windows sends another control a
 * plain press then). */
#define UICTL_DBL_CAP_MS 500u
static inline int uictl_press_ignored(unsigned long long now, unsigned long long last, int last_ignored,
                                      unsigned long long page_at, unsigned dbl, int dblclk, int dx, int dy,
                                      int cx, int cy) {
    unsigned w = dbl < UICTL_DBL_CAP_MS ? dbl : UICTL_DBL_CAP_MS;
    if (!last || (page_at < last && !last_ignored)) return 0;   /* no page change since that press */
    if (now < last || now - last > w) return 0;
    if (dblclk) return 1;
    return 2 * (dx < 0 ? -dx : dx) <= cx && 2 * (dy < 0 ? -dy : dy) <= cy;
}

#endif
