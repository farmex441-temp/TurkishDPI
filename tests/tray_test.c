/*
 * Unit test of the tray-callback policy (src/app/traypolicy.h): what a
 * WM_TRAY message - real or forged by another program, since WM_TRAY passes
 * UIPI - may make the elevated app do. No Windows headers needed.
 */
#include <stdio.h>
#include <string.h>
#include "traypolicy.h"

static int g_fail, g_n;

#define CHECK(cond, what) do { g_n++; if (!(cond)) { g_fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

/* our icon at 1800,1040-1824,1064; pointer on it; shell not focused */
static tray_input_t base(unsigned ev) {
    tray_input_t in;
    memset(&in, 0, sizeof(in));
    in.event = ev;
    in.icon_id = 1;
    in.have_rect = 1;
    in.rl = 1800; in.rt = 1040; in.rr = 1824; in.rb = 1064;
    in.have_cursor = 1;
    in.cx = 1810; in.cy = 1050;
    in.anchor_x = 1810; in.anchor_y = 1050;
    in.now_ms = 100000;
    return in;
}

/* keyboard navigation: pointer elsewhere, shell has the keyboard, anchor on the icon */
static tray_input_t kbd(unsigned ev) {
    tray_input_t in = base(ev);
    in.cx = 400; in.cy = 300;
    in.shell_has_keyboard = 1;
    return in;
}

int main(void) {
    tray_input_t in;

    /* mouse, genuine */
    in = base(TRAY_EV_LBUTTONUP);
    CHECK(tray_decide(&in) == TRAY_TOGGLE, "left click on the icon toggles");
    in = base(TRAY_EV_LBUTTONDBLCLK);
    CHECK(tray_decide(&in) == TRAY_TOGGLE, "double click on the icon toggles");
    in = base(TRAY_EV_RBUTTONUP);
    CHECK(tray_decide(&in) == TRAY_MENU_AT_CURSOR, "right button up on the icon: menu at the pointer");
    in = base(TRAY_EV_CONTEXTMENU);
    CHECK(tray_decide(&in) == TRAY_MENU_AT_CURSOR, "right click (WM_CONTEXTMENU) on the icon: menu at the pointer");
    in = base(TRAY_EV_LBUTTONUP);
    in.cx = 1797; in.cy = 1037;                 /* inside the 4 px slack */
    CHECK(tray_decide(&in) == TRAY_TOGGLE, "slack around the icon");

    /* mouse, forged: pointer not on the icon */
    in = base(TRAY_EV_LBUTTONUP);
    in.cx = 400; in.cy = 300;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "forged click, pointer elsewhere");
    in = base(TRAY_EV_RBUTTONUP);
    in.cx = 400; in.cy = 300;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "forged right click, pointer elsewhere");
    in = base(TRAY_EV_LBUTTONUP);
    in.cx = 1795; in.cy = 1050;                 /* just outside the slack */
    CHECK(tray_decide(&in) == TRAY_IGNORE, "pointer just outside the slack");
    in = base(TRAY_EV_LBUTTONUP);
    in.have_cursor = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "no pointer position: ignored");
    in = base(TRAY_EV_LBUTTONUP);
    in.cx = 400; in.cy = 300; in.shell_has_keyboard = 1;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "rect known, shell in front, pointer elsewhere: still ignored");

    /* icon rectangle unknown (hidden overflow): only with the shell in front */
    in = base(TRAY_EV_LBUTTONUP);
    in.have_rect = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "rect unknown, shell not in front");
    in.shell_has_keyboard = 1;
    CHECK(tray_decide(&in) == TRAY_TOGGLE, "rect unknown, overflow flyout in front");
    in = base(TRAY_EV_CONTEXTMENU);
    in.have_rect = 0; in.shell_has_keyboard = 1;
    CHECK(tray_decide(&in) == TRAY_MENU_AT_CURSOR, "rect unknown, flyout in front: right click menu");

    /* keyboard, genuine */
    in = kbd(TRAY_EV_KEYSELECT);
    CHECK(tray_decide(&in) == TRAY_SHOW, "Enter/Space on the focused icon shows the window");
    in = kbd(TRAY_EV_CONTEXTMENU);
    CHECK(tray_decide(&in) == TRAY_MENU_AT_ANCHOR, "Shift+F10 / Menu key: menu at the icon");
    in = kbd(TRAY_EV_KEYSELECT);
    in.anchor_x = 1824 + 3; in.anchor_y = 1064 + 3;   /* in the slack */
    CHECK(tray_decide(&in) == TRAY_SHOW, "anchor at the icon's edge");

    /* keyboard, forged */
    in = kbd(TRAY_EV_KEYSELECT);
    in.shell_has_keyboard = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "NIN_KEYSELECT while another window has the keyboard");
    in = kbd(TRAY_EV_KEYSELECT);
    in.anchor_x = 10; in.anchor_y = 10;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "NIN_KEYSELECT with an anchor away from our icon");
    in = kbd(TRAY_EV_KEYSELECT);
    in.have_rect = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "NIN_KEYSELECT when the icon's place is unknown");
    in = kbd(TRAY_EV_CONTEXTMENU);
    in.shell_has_keyboard = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "keyboard menu while the shell does not have the keyboard");
    in = kbd(TRAY_EV_CONTEXTMENU);
    in.anchor_x = 10;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "keyboard menu, anchor away from our icon");
    in = kbd(TRAY_EV_RBUTTONUP);
    CHECK(tray_decide(&in) == TRAY_IGNORE, "RBUTTONUP never counts as keyboard");
    in = kbd(TRAY_EV_LBUTTONUP);
    CHECK(tray_decide(&in) == TRAY_IGNORE, "LBUTTONUP never counts as keyboard (no toggle without the pointer)");

    /* rate limit for keyboard menus */
    in = kbd(TRAY_EV_CONTEXTMENU);
    in.last_key_valid = 1; in.last_key_ms = in.now_ms - 100;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "second keyboard menu within the gap");
    in.last_key_ms = in.now_ms - TRAY_KEY_GAP_MS;
    CHECK(tray_decide(&in) == TRAY_MENU_AT_ANCHOR, "keyboard menu after the gap");
    in.now_ms = 50; in.last_key_ms = 0xFFFFFF00u;   /* tick wrap: elapsed 0x150 = 336 ms */
    CHECK(tray_decide(&in) == TRAY_IGNORE, "gap across the tick wrap");
    in = kbd(TRAY_EV_KEYSELECT);
    in.last_key_valid = 1; in.last_key_ms = in.now_ms - 10;
    CHECK(tray_decide(&in) == TRAY_SHOW, "show is idempotent: not rate limited");

    /* never during a menu, never for another icon id, unknown events */
    in = base(TRAY_EV_LBUTTONUP); in.menu_open = 1;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "click while our menu is open");
    in = kbd(TRAY_EV_CONTEXTMENU); in.menu_open = 1;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "keyboard menu while our menu is open");
    in = base(TRAY_EV_LBUTTONUP); in.icon_id = 2;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "other icon id");
    in = base(TRAY_EV_LBUTTONUP); in.icon_id = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "icon id 0 (version-3 style lParam)");
    in = base(TRAY_EV_SELECT);
    CHECK(tray_decide(&in) == TRAY_IGNORE, "NIN_SELECT ignored (the click comes as WM_LBUTTONUP)");
    in = base(0x0200u);   /* WM_MOUSEMOVE */
    CHECK(tray_decide(&in) == TRAY_IGNORE, "mouse move");
    in = base(0x0402u);   /* NIN_BALLOONSHOW */
    CHECK(tray_decide(&in) == TRAY_IGNORE, "balloon event");
    in = base(0x0111u);   /* WM_COMMAND as an event code */
    CHECK(tray_decide(&in) == TRAY_IGNORE, "WM_COMMAND code");

    /* every event code x every flag combination: the result is never more
     * than show / toggle / a menu, and keyboard results need the shell */
    {
        static const unsigned evs[] = { 0, TRAY_EV_LBUTTONUP, TRAY_EV_LBUTTONDBLCLK, TRAY_EV_RBUTTONUP,
                                        TRAY_EV_CONTEXTMENU, TRAY_EV_SELECT, TRAY_EV_KEYSELECT, 0x0402u, 0xFFFFu };
        int bad = 0;
        for (unsigned e = 0; e < sizeof(evs) / sizeof(evs[0]); e++)
            for (unsigned m = 0; m < 128; m++) {
                in = base(evs[e]);
                in.have_rect = m & 1; in.have_cursor = (m >> 1) & 1; in.shell_has_keyboard = (m >> 2) & 1;
                in.menu_open = (m >> 3) & 1;
                if ((m >> 4) & 1) { in.cx = 0; in.cy = 0; }
                if ((m >> 5) & 1) { in.anchor_x = 0; in.anchor_y = 0; }
                if ((m >> 6) & 1) in.icon_id = 7;
                {
                    int r = tray_decide(&in);
                    if (r < TRAY_IGNORE || r > TRAY_MENU_AT_ANCHOR) bad++;
                    if (r != TRAY_IGNORE && (in.menu_open || in.icon_id != 1)) bad++;
                    if ((r == TRAY_SHOW || r == TRAY_MENU_AT_ANCHOR) && !in.shell_has_keyboard) bad++;
                    if ((r == TRAY_SHOW || r == TRAY_MENU_AT_ANCHOR) && !tray_in_rect(&in, in.anchor_x, in.anchor_y)) bad++;
                    if ((r == TRAY_TOGGLE || r == TRAY_MENU_AT_CURSOR) && in.have_rect &&
                        !(in.have_cursor && tray_in_rect(&in, in.cx, in.cy))) bad++;
                    if ((r == TRAY_TOGGLE || r == TRAY_MENU_AT_CURSOR) && !in.have_rect && !in.shell_has_keyboard) bad++;
                }
            }
        CHECK(bad == 0, "exhaustive: no action outside the rules");
    }

    /* shell classes */
    CHECK(tray_shell_class(L"Shell_TrayWnd"), "taskbar class");
    CHECK(tray_shell_class(L"Shell_SecondaryTrayWnd"), "secondary taskbar class");
    CHECK(tray_shell_class(L"NotifyIconOverflowWindow"), "Windows 7-10 overflow class");
    CHECK(tray_shell_class(L"TopLevelWindowForOverflowXamlIsland"), "Windows 11 overflow class");
    CHECK(!tray_shell_class(L"CabinetWClass"), "File Explorer window is not the notification area");
    CHECK(!tray_shell_class(L"Progman"), "desktop is not the notification area");
    CHECK(!tray_shell_class(L"Shell_TrayWndX"), "no prefix match");
    CHECK(!tray_shell_class(L"Shell_Tray"), "no partial match");
    CHECK(!tray_shell_class(L""), "empty class");

    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
