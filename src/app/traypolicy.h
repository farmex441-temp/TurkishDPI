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
 *     having been hidden or minimized gets the keyboard focus on the page's
 *     safe control (ui.c page_safe: home's "Ayrıntılar", a pushed page's back
 *     button, the site field, the uninstall page's "Vazgeç"), whose
 *     activation does nothing harmful - never on the control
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

/*
 * What a TRAY_TOGGLE does (3.0.0 U3g, decision 16.27). A double click on the
 * icon arrives as WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_LBUTTONUP; taken as three
 * toggles it opened the window and closed it again (worse after the slower
 * first show of a quiet start). So:
 *   - WM_LBUTTONDBLCLK only SHOWS (the menu's default item "Aç" does the
 *     same): nothing when the window is already in front, never a hide;
 *   - WM_LBUTTONUP shows a window that is not in front (hidden, minimized,
 *     behind another window, never built) and hides one that is in front -
 *     except within dbl_ms (GetDoubleClickTime()) of a show the tray caused:
 *     that click is the end of the double click that showed it.
 * in_front: shown, not minimized and the foreground window. show_ms: when
 * the last tray-caused show ENDED (ui.c records it after ui_show returns, so
 * a slow first show counts from when the window was there). Times are
 * GetTickCount() values (32 bits; the subtraction is wrap-safe).
 */
enum { TRAY_ACT_NONE = 0, TRAY_ACT_SHOW, TRAY_ACT_HIDE };

static int tray_toggle_action(unsigned event, int in_front, unsigned now_ms, int show_valid, unsigned show_ms,
                              unsigned dbl_ms) {
    if (event == TRAY_EV_LBUTTONDBLCLK) return in_front ? TRAY_ACT_NONE : TRAY_ACT_SHOW;
    if (!in_front) return TRAY_ACT_SHOW;
    if (show_valid && (unsigned)(now_ms - show_ms) < dbl_ms) return TRAY_ACT_NONE;
    return TRAY_ACT_HIDE;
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

/*
 * The tray menu's items (3.0.0, V3-SPEC section 10 "tray.*", decision 16.25):
 *
 *   Aç (default, bold)
 *   ---
 *   [Saat ss:dd olunca devam eder]   (grayed; only in a timed pause)
 *   Duraklat | Devam et              (only when home's footer has the toggle)
 *   1 saat duraklat                  (only with "Duraklat")
 *   Bir siteyi kontrol et…
 *   ---
 *   Çıkış
 *
 * foot is home's footer-left (uihome.h UH_FOOT_*: none, pause, resume - ui.c
 * checks the numbers): the tray offers pause / resume exactly when home does
 * (decision 16.1, no "Duraklat" when nothing runs). resume_at: "ss:dd" when a
 * timed pause ends, NULL / "" otherwise. The safety properties of the menu
 * (no item preselected, letters inert, no re-entry) are ui.c's
 * (tray_menu_at); the model only decides what is listed.
 */
enum { TRAY_FOOT_NONE, TRAY_FOOT_PAUSE, TRAY_FOOT_RESUME };
enum { TRAY_IT_SEP, TRAY_IT_OPEN, TRAY_IT_INFO, TRAY_IT_PAUSE, TRAY_IT_RESUME, TRAY_IT_PAUSE_1H, TRAY_IT_SITE,
       TRAY_IT_EXIT };
#define TRAY_F_DEFAULT 1   /* the default item (bold; a double click on the icon does the same) */
#define TRAY_F_GRAYED  2   /* information only: cannot be chosen */
#define TRAY_MENU_MAX  8
#define TRAY_LABEL     48

typedef struct {
    int what;                  /* TRAY_IT_* */
    int flags;                 /* TRAY_F_* */
    wchar_t label[TRAY_LABEL];
} tray_item_t;

/* bounded copy of up to three parts (no C library: the header stays pure) */
static void tray_cat(wchar_t *out, int n, const wchar_t *a, const wchar_t *b, const wchar_t *c) {
    const wchar_t *part[3];
    int k = 0;
    part[0] = a;
    part[1] = b;
    part[2] = c;
    if (n <= 0) return;
    for (int p = 0; p < 3; p++)
        for (int i = 0; part[p] && part[p][i] && k < n - 1; i++) out[k++] = part[p][i];
    out[k] = 0;
}

static int tray_item_add(tray_item_t *it, int n, int max, int what, int flags, const wchar_t *a, const wchar_t *b,
                    const wchar_t *c) {
    if (n >= max) return n;
    it[n].what = what;
    it[n].flags = flags;
    tray_cat(it[n].label, TRAY_LABEL, a, b, c);
    return n + 1;
}

/* Fills it[0..] (max >= TRAY_MENU_MAX); returns the number of items. */
static int tray_menu_items(int foot, const wchar_t *resume_at, tray_item_t *it, int max) {
    int n = 0;
    n = tray_item_add(it, n, max, TRAY_IT_OPEN, TRAY_F_DEFAULT, L"Aç", 0, 0);
    n = tray_item_add(it, n, max, TRAY_IT_SEP, 0, 0, 0, 0);
    if (foot == TRAY_FOOT_RESUME && resume_at && resume_at[0])
        n = tray_item_add(it, n, max, TRAY_IT_INFO, TRAY_F_GRAYED, L"Saat ", resume_at, L" olunca devam eder");
    if (foot == TRAY_FOOT_PAUSE) {
        n = tray_item_add(it, n, max, TRAY_IT_PAUSE, 0, L"Duraklat", 0, 0);
        n = tray_item_add(it, n, max, TRAY_IT_PAUSE_1H, 0, L"1 saat duraklat", 0, 0);
    } else if (foot == TRAY_FOOT_RESUME) {
        n = tray_item_add(it, n, max, TRAY_IT_RESUME, 0, L"Devam et", 0, 0);
    }
    n = tray_item_add(it, n, max, TRAY_IT_SITE, 0, L"Bir siteyi kontrol et…", 0, 0);
    n = tray_item_add(it, n, max, TRAY_IT_SEP, 0, 0, 0, 0);
    n = tray_item_add(it, n, max, TRAY_IT_EXIT, 0, L"Çıkış", 0, 0);
    return n;
}

/*
 * The icon (ui.c's g_tray_icons; make_icons.py draws them): base is the
 * state kind's icon. 3.0.0 L2: the method runs but every built-in test site
 * is unreachable, so nothing verifies it - home says "Doğrulanamıyor" with
 * the warn glyph, and the tray must not show the ok shield for it: the ok
 * icon becomes the warn one ("!"). Any other icon stays.
 */
enum { TRAY_ICON_APP = 0, TRAY_ICON_OK, TRAY_ICON_BUSY, TRAY_ICON_IDLE, TRAY_ICON_ERROR, TRAY_ICON_WARN };

static int tray_icon_pick(int base, int unverified) {
    return base == TRAY_ICON_OK && unverified ? TRAY_ICON_WARN : base;
}

/*
 * The icon's tooltip (section 10 "tray.tooltip"): "TurkishDPI · {durum} ·
 * {ağ}" with home's headline as {durum}; without a network name (none known,
 * or offline) "TurkishDPI · {durum}"; in a timed pause "TurkishDPI ·
 * Duraklatıldı · Saat ss:dd olunca devam eder" (the deadline instead of the
 * network). n: characters of out with the terminator (the shell takes 128);
 * a longer network name is cut with "…".
 */
static void tray_tooltip(const wchar_t *head, const wchar_t *net, const wchar_t *resume_at, wchar_t *out, int n) {
    int k;
    if (n <= 0) return;
    if (resume_at && resume_at[0]) {
        wchar_t t[64];
        tray_cat(t, 64, L"Saat ", resume_at, L" olunca devam eder");
        tray_cat(out, n, L"TurkishDPI · ", head, L" · ");
        k = 0;
        while (out[k]) k++;
        tray_cat(out + k, n - k, t, 0, 0);
    } else if (net && net[0]) {
        tray_cat(out, n, L"TurkishDPI · ", head, L" · ");
        k = 0;
        while (out[k]) k++;
        tray_cat(out + k, n - k, net, 0, 0);
        /* cut: the last character says so */
        {
            int len = 0, full = k;
            while (out[len]) len++;
            while (net[full - k]) full++;
            if (full > len && len > 0) {
                /* never half a surrogate pair: "…" replaces the last whole
                 * character (a pair whose high half would be left over goes) */
                int at = len - 1;
                if (at > 0 && out[at - 1] >= 0xD800 && out[at - 1] <= 0xDBFF) at--;
                out[at] = L'…';
                out[at + 1] = 0;
            }
        }
    } else {
        tray_cat(out, n, L"TurkishDPI · ", head, 0);
    }
}

#endif
