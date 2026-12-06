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
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_UICTL_H
#define TURKISHDPI_UICTL_H

#define UICTL_BASE_W 400
#define UICTL_BASE_H 520

enum { PG_STATUS, PG_DETAILS, PG_SETTINGS, PG_ALL = -1 };
enum { K_TAB, K_RING, K_PRIMARY, K_SECONDARY, K_SMALL, K_LINK, K_TOGGLE, K_BANNER, K_DANGER,
       K_PAYLINE };

/* The ids in creation (= Tab) order are the order of UICTL_LIST below; the
 * numbers only have to be unique. --press / --focus take an offset from
 * ID_TAB0. */
enum { ID_TAB0 = 200, ID_TAB1, ID_TAB2, ID_POWER, ID_ACTION, ID_BANNER, ID_PAYLINE,
       ID_CHANGE, ID_RESCAN, ID_TEST,
       ID_T_AUTO, ID_T_START, ID_T_PAY, ID_T_UPD, ID_L_LOG, ID_L_INI, ID_L_AV, ID_L_GH,
       ID_REPORT, ID_UNINSTALL, ID_EXIT, ID_CTL_END };

/* X(id, page, kind, x, y, w, h): logical px; hit areas >= 32 px tall;
 * tabs/small buttons draw a smaller shape; the site-test row (ID_TEST) is
 * moved by layout() below the target rows. */
#define UICTL_LIST(X) \
    X(ID_TAB0,      PG_ALL,      K_TAB,       150,  12,  66, 32) \
    X(ID_TAB1,      PG_ALL,      K_TAB,       216,  12,  88, 32) \
    X(ID_TAB2,      PG_ALL,      K_TAB,       304,  12,  70, 32) \
    X(ID_BANNER,    PG_STATUS,   K_BANNER,     24,  60, 352, 36) \
    X(ID_POWER,     PG_STATUS,   K_RING,      128, 104, 144, 144) \
    X(ID_ACTION,    PG_STATUS,   K_SECONDARY,  80, 440, 240, 36) \
    X(ID_PAYLINE,   PG_STATUS,   K_PAYLINE,    24, 484, 352, 32) \
    X(ID_CHANGE,    PG_DETAILS,  K_SMALL,     288,  58,  88, 32) \
    X(ID_RESCAN,    PG_DETAILS,  K_SMALL,     256, 188, 120, 32) \
    X(ID_TEST,      PG_DETAILS,  K_PRIMARY,   288, 300,  88, 32) \
    X(ID_T_AUTO,    PG_SETTINGS, K_TOGGLE,     24,  60, 352, 56) \
    X(ID_T_START,   PG_SETTINGS, K_TOGGLE,     24, 116, 352, 56) \
    X(ID_T_PAY,     PG_SETTINGS, K_TOGGLE,     24, 172, 352, 56) \
    X(ID_T_UPD,     PG_SETTINGS, K_TOGGLE,     24, 228, 352, 56) \
    X(ID_L_LOG,     PG_SETTINGS, K_LINK,       24, 294, 172, 32) \
    X(ID_L_INI,     PG_SETTINGS, K_LINK,      204, 294, 172, 32) \
    X(ID_L_AV,      PG_SETTINGS, K_LINK,       24, 326, 172, 32) \
    X(ID_L_GH,      PG_SETTINGS, K_LINK,      204, 326, 172, 32) \
    X(ID_REPORT,    PG_SETTINGS, K_SMALL,     288, 362,  88, 32) \
    X(ID_UNINSTALL, PG_SETTINGS, K_DANGER,     24, 474, 180, 36) \
    X(ID_EXIT,      PG_SETTINGS, K_SECONDARY, 276, 474, 100, 36)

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

#endif
