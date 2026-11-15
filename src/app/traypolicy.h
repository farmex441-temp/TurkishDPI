/*
 * TurkishDPI - what to do with a notification-icon callback (WM_TRAY).
 *
 * Pure decision, no Win32 calls: ui.c gathers the facts, tests/tray_test.c
 * checks the rules. Header only (static functions), so nothing else changes
 * in the build.
 *
 * WHY THIS IS SECURITY-RELEVANT: the window belongs to an elevated process
 * and WM_TRAY is one of the two messages it lets through UIPI
 * (ChangeWindowMessageFilterEx), so ANY program of the user can post it with
 * any wParam / lParam. The shell's real callbacks carry nothing that could be
 * authenticated. The rules below bound what a forged message can cause to
 *   - show (or, for a mouse click on the icon, hide) our own window, or
 *   - open our own tray menu, at the icon or at the mouse pointer;
 * it can never choose a menu item (that needs input in our elevated menu,
 * which UIPI blocks for lower-integrity senders: no SendInput, no posted
 * WM_COMMAND) and never acts for the sender. And it can do even that only
 *   - for mouse events: when the pointer really is on our icon (a forged
 *     click needs the user's pointer there), or - when the shell cannot give
 *     the icon's rectangle (e.g. hidden overflow) - when the shell's own
 *     notification-area window is in the foreground;
 *   - for keyboard events (NIN_KEYSELECT, keyboard WM_CONTEXTMENU): only when
 *     the shell's notification area has the keyboard (foreground window of
 *     the shell's process with a taskbar / overflow class) AND the anchor
 *     point the message carries lies on our icon's rectangle - i.e. only
 *     while the user is navigating the notification area with the keyboard;
 *   - never while our menu is open (no stacking, no re-entry);
 *   - at most one keyboard menu per TRAY_KEY_GAP_MS (a flood cannot make the
 *     menu flicker or keep taking the foreground).
 * Keyboard activation (Enter / Space) only SHOWS the window - it never
 * hides it: Windows sends NIN_KEYSELECT twice for one Enter on some versions,
 * and a hide would let a forged message close the window under the user.
 */
#ifndef TURKISHDPI_TRAYPOLICY_H
#define TURKISHDPI_TRAYPOLICY_H
#include <wchar.h>

/* callback events (LOWORD(lParam) with NOTIFYICON_VERSION_4) */
#define TRAY_EV_LBUTTONUP     0x0202u   /* WM_LBUTTONUP */
#define TRAY_EV_LBUTTONDBLCLK 0x0203u   /* WM_LBUTTONDBLCLK */
#define TRAY_EV_RBUTTONUP     0x0205u   /* WM_RBUTTONUP */
#define TRAY_EV_CONTEXTMENU   0x007Bu   /* WM_CONTEXTMENU: right click, Shift+F10, Menu key */
#define TRAY_EV_SELECT        0x0400u   /* NIN_SELECT: left click (mouse; handled as WM_LBUTTONUP) */
#define TRAY_EV_KEYSELECT     0x0401u   /* NIN_KEYSELECT: Enter / Space on the focused icon */

#define TRAY_KEY_GAP_MS 500u
#define TRAY_RECT_SLACK 4               /* px around the icon rectangle */

enum {
    TRAY_IGNORE = 0,
    TRAY_TOGGLE,          /* mouse click on the icon: show, or hide when in front */
    TRAY_SHOW,            /* keyboard activation: show only */
    TRAY_MENU_AT_CURSOR,  /* mouse right click: menu at the pointer */
    TRAY_MENU_AT_ANCHOR   /* keyboard: menu at the anchor point (on our icon) */
};

typedef struct {
    unsigned event;          /* LOWORD(lParam) */
    unsigned icon_id;        /* HIWORD(lParam); ours is 1 */
    long anchor_x, anchor_y; /* GET_X/Y_LPARAM(wParam) */
    int have_rect;           /* Shell_NotifyIconGetRect succeeded */
    long rl, rt, rr, rb;     /* our icon's rectangle (screen) */
    int have_cursor;         /* GetCursorPos succeeded */
    long cx, cy;             /* pointer position */
    int shell_has_keyboard;  /* foreground: the shell's taskbar / notification-area window */
    int menu_open;           /* our tray menu is showing */
    unsigned now_ms;         /* GetTickCount() (32 bits, wraps) */
    unsigned last_key_ms;       /* when the last keyboard menu was opened ... */
    int last_key_valid;         /* ... if any */
} tray_input_t;

static int tray_in_rect(const tray_input_t *in, long x, long y) {
    return in->have_rect && x >= in->rl - TRAY_RECT_SLACK && x < in->rr + TRAY_RECT_SLACK &&
           y >= in->rt - TRAY_RECT_SLACK && y < in->rb + TRAY_RECT_SLACK;
}

/* the pointer is on our icon; or the icon's place is unknown and the shell's
 * notification area is in front (a click in the overflow flyout) */
static int tray_mouse_ok(const tray_input_t *in) {
    if (in->have_rect) return in->have_cursor && tray_in_rect(in, in->cx, in->cy);
    return in->shell_has_keyboard;
}

static int tray_keyboard_ok(const tray_input_t *in) {
    return in->shell_has_keyboard && tray_in_rect(in, in->anchor_x, in->anchor_y);
}

static int tray_decide(const tray_input_t *in) {
    if (in->icon_id != 1u || in->menu_open) return TRAY_IGNORE;
    switch (in->event) {
    case TRAY_EV_LBUTTONUP:
    case TRAY_EV_LBUTTONDBLCLK:
        return tray_mouse_ok(in) ? TRAY_TOGGLE : TRAY_IGNORE;
    case TRAY_EV_KEYSELECT:
        return tray_keyboard_ok(in) ? TRAY_SHOW : TRAY_IGNORE;
    case TRAY_EV_RBUTTONUP:
    case TRAY_EV_CONTEXTMENU:
        if (tray_mouse_ok(in)) return TRAY_MENU_AT_CURSOR;
        if (in->event == TRAY_EV_CONTEXTMENU && tray_keyboard_ok(in)) {
            if (in->last_key_valid && in->now_ms - in->last_key_ms < TRAY_KEY_GAP_MS) return TRAY_IGNORE;
            return TRAY_MENU_AT_ANCHOR;
        }
        return TRAY_IGNORE;
    default:   /* NIN_SELECT (the click comes as WM_LBUTTONUP too), mouse moves, balloons */
        return TRAY_IGNORE;
    }
}

/* Window classes of the shell's notification area that hold the keyboard
 * while the user navigates the icons (Win+B, arrows): the taskbar on the
 * main / other monitors, the overflow flyout (Windows 7-10 / 11). */
static int tray_shell_class(const wchar_t *cls) {
    static const wchar_t *const ok[] = { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
                                         L"NotifyIconOverflowWindow", L"TopLevelWindowForOverflowXamlIsland" };
    for (unsigned i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) {
        const wchar_t *a = ok[i], *b = cls;
        while (*a && *a == *b) { a++; b++; }
        if (!*a && !*b) return 1;
    }
    return 0;
}

#endif
