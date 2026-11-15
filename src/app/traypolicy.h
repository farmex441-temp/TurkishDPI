/*
 * TurkishDPI - what to do with a notification-icon callback (WM_TRAY).
 *
 * Pure decision, no Win32 calls: ui.c gathers the facts, tests/tray_test.c
 * checks the rules. Header only (static functions), so nothing else changes
 * in the build.
 *
 * THREAT MODEL. The window belongs to an elevated process and WM_TRAY is one
 * of the two messages it lets through UIPI (ChangeWindowMessageFilterEx), so
 * any program of the user can post it with any wParam / lParam. Nothing in a
 * callback can be authenticated, and the checks below can all be satisfied
 * by such a program: it can read our icon's rectangle
 * (Shell_NotifyIconGetRect with our window and id), move the pointer there,
 * post WM_TRAY and move it back; it can inject Win+B into Explorer (same
 * integrity level) and post a keyboard event whose anchor lies on our icon;
 * when it is in the foreground itself it can hand us the foreground right.
 * So a forged message CAN show our window or open our tray menu in front of
 * the user. The checks here are hygiene against stray or careless messages
 * and a rate limit, nothing more.
 *
 * What must hold, and what ui.c does for it: showing the window or the menu
 * never leads to an action without a deliberate, unambiguous input of the
 * user in our own UI.
 *   - The menu: letter keys are swallowed while it is open (a popup menu
 *     without mnemonics otherwise runs the first item starting with the
 *     typed letter - "ç" would be Çıkış), and no item is selected when it
 *     opens, so a stray Enter does nothing; only arrows + Enter or a click
 *     choose an item. The sender itself cannot choose one: input into our
 *     elevated menu (SendInput, posted WM_COMMAND) is blocked by UIPI.
 *   - The window: a window shown from the tray, by a second start or after
 *     having been hidden or minimized gets the keyboard focus on the selected
 *     tab button, whose activation only shows that page - never on the control
 *     that had it before ("Çıkış", "Duraklat", a switch). Auto-repeated Enter
 *     / Space (a key held down in another program when the window appeared)
 *     never activate a control.
 * Within that bound the rules are:
 *   - mouse events: the pointer must be on our icon when the shell can tell
 *     where the icon is; when it cannot (hidden overflow, flyout already
 *     closed) the event is taken as 2.0.2 did, so a real click never looks
 *     dead. A menu needs the pointer position (no menu at 0,0);
 *   - keyboard events (NIN_KEYSELECT, keyboard WM_CONTEXTMENU): only with an
 *     anchor (NOTIFYICON_VERSION_4), lying on our icon, while the shell's
 *     notification area holds the keyboard (foreground window of the shell's
 *     process with a taskbar / overflow class);
 *   - never while our menu is open (no stacking, no re-entry);
 *   - at most one keyboard menu per TRAY_KEY_GAP_MS.
 * Keyboard activation (Enter / Space) only SHOWS the window - it never
 * hides it: Windows sends NIN_KEYSELECT twice for one Enter on some versions.
 */
#ifndef TURKISHDPI_TRAYPOLICY_H
#define TURKISHDPI_TRAYPOLICY_H
#include <wchar.h>

/* callback events (LOWORD(lParam) with NOTIFYICON_VERSION_4, lParam itself before) */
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
    unsigned event;          /* tray_decode */
    unsigned icon_id;
    int have_anchor;         /* version 4: the anchor point is in wParam */
    long anchor_x, anchor_y;
    int have_rect;           /* Shell_NotifyIconGetRect succeeded */
    long rl, rt, rr, rb;     /* our icon's rectangle (screen) */
    int have_cursor;         /* GetCursorPos succeeded */
    long cx, cy;             /* pointer position */
    int shell_has_keyboard;  /* foreground: the shell's taskbar / notification-area window */
    int menu_open;           /* our tray menu is showing */
    unsigned now_ms;         /* GetTickCount() (32 bits, wraps) */
    unsigned last_key_ms;    /* when the last keyboard menu ended ... */
    int last_key_valid;      /* ... if any */
} tray_input_t;

/* Splits the callback's parameters. Version 4: event in LOWORD(lParam), icon
 * id in HIWORD(lParam), anchor x / y (signed 16 bit) in wParam. Version 3
 * (the shell refused NIM_SETVERSION 4): lParam is the event, wParam the icon
 * id, no anchor. */
static void tray_decode(int v4, unsigned long long wp, unsigned long long lp, tray_input_t *in) {
    if (v4) {
        in->event = (unsigned)(lp & 0xFFFFu);
        in->icon_id = (unsigned)((lp >> 16) & 0xFFFFu);
        in->have_anchor = 1;
        in->anchor_x = (long)(short)(unsigned short)(wp & 0xFFFFu);
        in->anchor_y = (long)(short)(unsigned short)((wp >> 16) & 0xFFFFu);
    } else {
        in->event = (unsigned)(lp & 0xFFFFFFFFu);
        in->icon_id = (unsigned)(wp & 0xFFFFFFFFu);
        in->have_anchor = 0;
        in->anchor_x = in->anchor_y = 0;
    }
}

/* Only these events can lead to an action: ui.c gathers the (costly) facts
 * - a call into Explorer for the rectangle - only for them, not for the
 * frequent mouse-move callbacks. */
static int tray_event_relevant(unsigned ev) {
    return ev == TRAY_EV_LBUTTONUP || ev == TRAY_EV_LBUTTONDBLCLK || ev == TRAY_EV_RBUTTONUP ||
           ev == TRAY_EV_CONTEXTMENU || ev == TRAY_EV_KEYSELECT;
}

static int tray_in_rect(const tray_input_t *in, long x, long y) {
    return in->have_rect && x >= in->rl - TRAY_RECT_SLACK && x < in->rr + TRAY_RECT_SLACK &&
           y >= in->rt - TRAY_RECT_SLACK && y < in->rb + TRAY_RECT_SLACK;
}

/* the pointer is on our icon; or the shell cannot tell where the icon is */
static int tray_mouse_ok(const tray_input_t *in) {
    if (in->have_rect) return in->have_cursor && tray_in_rect(in, in->cx, in->cy);
    return 1;
}

static int tray_keyboard_ok(const tray_input_t *in) {
    return in->have_anchor && in->shell_has_keyboard && tray_in_rect(in, in->anchor_x, in->anchor_y);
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
        if (in->have_cursor && tray_mouse_ok(in)) return TRAY_MENU_AT_CURSOR;
        if (in->event == TRAY_EV_CONTEXTMENU && tray_keyboard_ok(in)) {
            if (in->last_key_valid && (unsigned)(in->now_ms - in->last_key_ms) < TRAY_KEY_GAP_MS) return TRAY_IGNORE;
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
