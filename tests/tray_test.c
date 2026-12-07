/*
 * Unit test of the tray-callback policy (src/app/traypolicy.h): what a
 * WM_TRAY message - real or forged by another program, since WM_TRAY passes
 * UIPI - may make the elevated app do. No Windows headers needed.
 *
 * Every expectation is a literal: the icon is 1800,1040-1824,1064 with a 4 px
 * slack, so the accepted area is x 1796..1827, y 1036..1067 (right / bottom
 * exclusive: 1828 and 1068 are outside).
 */
#include <stdio.h>
#include <string.h>
#include "traypolicy.h"

static int g_fail, g_n;

#define CHECK(cond, what) do { g_n++; if (!(cond)) { g_fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

/* version 4 callback, our icon known, pointer on it, shell not focused */
static tray_input_t base(unsigned ev) {
    tray_input_t in;
    memset(&in, 0, sizeof(in));
    in.event = ev;
    in.icon_id = 1;
    in.have_anchor = 1;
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

static int click_at(long x, long y) {
    tray_input_t in = base(TRAY_EV_LBUTTONUP);
    in.cx = x; in.cy = y;
    return tray_decide(&in);
}

static int key_at(long x, long y) {
    tray_input_t in = kbd(TRAY_EV_KEYSELECT);
    in.anchor_x = x; in.anchor_y = y;
    return tray_decide(&in);
}

/* U3g (decision 16.27): a double click on the icon arrives as UP, DBLCLK, UP
 * (120 / 200 ms after the first UP here). The window is modelled as ui.c
 * runs it: a show makes it the front window and takes show_cost ms (the
 * first show of a quiet start builds the page); the messages that arrived
 * meanwhile are handled after it; ui.c records the end of a tray-caused show. */
enum { W_HIDDEN, W_FRONT, W_BEHIND, W_MINIMIZED, W_NEVER };

static const char *const w_name[] = { "hidden", "visible in front", "visible behind", "minimized", "never shown (lazy)" };

static int dbl_run(int start, unsigned show_cost, unsigned t0, int *acts) {
    static const unsigned ev[3] = { TRAY_EV_LBUTTONUP, TRAY_EV_LBUTTONDBLCLK, TRAY_EV_LBUTTONUP };
    static const unsigned at[3] = { 0, 120, 200 };
    int state = start, show_valid = 0;
    unsigned show_ms = 0, busy_until = t0;
    for (int i = 0; i < 3; i++) {
        unsigned now = t0 + at[i];
        int a;
        if ((int)(busy_until - now) > 0) now = busy_until;   /* queued behind the show */
        a = tray_toggle_action(ev[i], state == W_FRONT, now, show_valid, show_ms, 500);
        acts[i] = a;
        if (a == TRAY_ACT_SHOW) {
            unsigned cost = state == W_NEVER ? show_cost : 30;
            state = W_FRONT;
            busy_until = now + cost;
            show_ms = busy_until;
            show_valid = 1;
        } else if (a == TRAY_ACT_HIDE) {
            state = W_HIDDEN;
        }
    }
    return state;
}

static void test_double_click(void) {
    char what[160];
    for (int s = W_HIDDEN; s <= W_NEVER; s++) {
        /* t0 near the 32-bit wrap too: GetTickCount() wraps after 49.7 days */
        static const unsigned t0s[2] = { 100000u, 0xFFFFFF80u };
        for (int t = 0; t < 2; t++) {
            int acts[3], end = dbl_run(s, 1500, t0s[t], acts), hides_after_show = 0;
            for (int i = 1; i < 3; i++)
                if (acts[i] == TRAY_ACT_HIDE) hides_after_show = 1;
            snprintf(what, sizeof(what), "double click, %s (t0 %u): the window ends in front", w_name[s], t0s[t]);
            CHECK(end == W_FRONT, what);
            snprintf(what, sizeof(what), "double click, %s (t0 %u): the double click never hides", w_name[s], t0s[t]);
            CHECK(acts[1] != TRAY_ACT_HIDE && !hides_after_show, what);
            snprintf(what, sizeof(what), "double click, %s (t0 %u): first up %s", w_name[s], t0s[t],
                     s == W_FRONT ? "hides (a single click so far)" : "shows");
            CHECK(acts[0] == (s == W_FRONT ? TRAY_ACT_HIDE : TRAY_ACT_SHOW), what);
        }
    }
    /* single clicks keep toggling */
    CHECK(tray_toggle_action(TRAY_EV_LBUTTONUP, 1, 100000, 0, 0, 500) == TRAY_ACT_HIDE, "click, in front, no tray show: hides");
    CHECK(tray_toggle_action(TRAY_EV_LBUTTONUP, 1, 100600, 1, 100000, 500) == TRAY_ACT_HIDE,
          "click 600 ms after a tray show (double-click time 500): hides");
    CHECK(tray_toggle_action(TRAY_EV_LBUTTONUP, 1, 100499, 1, 100000, 500) == TRAY_ACT_NONE,
          "click 499 ms after a tray show: the end of the double click, nothing");
    CHECK(tray_toggle_action(TRAY_EV_LBUTTONUP, 1, 0x50u, 1, 0xFFFFFF00u, 500) == TRAY_ACT_NONE,
          "the same across the tick wrap");
    CHECK(tray_toggle_action(TRAY_EV_LBUTTONUP, 0, 100100, 1, 100000, 500) == TRAY_ACT_SHOW,
          "click on a window not in front: shows, however recent the last show");
    CHECK(tray_toggle_action(TRAY_EV_LBUTTONDBLCLK, 1, 900000, 0, 0, 500) == TRAY_ACT_NONE,
          "double click with the window in front: nothing (never a hide)");
    CHECK(tray_toggle_action(TRAY_EV_LBUTTONDBLCLK, 0, 900000, 0, 0, 500) == TRAY_ACT_SHOW,
          "double click with the window not in front: shows");
}

int main(void) {
    tray_input_t in;

    /* ---- mouse, pointer on the icon ---- */
    CHECK(click_at(1810, 1050) == TRAY_TOGGLE, "left click on the icon toggles");
    in = base(TRAY_EV_LBUTTONDBLCLK);
    CHECK(tray_decide(&in) == TRAY_TOGGLE, "double click on the icon toggles");
    in = base(TRAY_EV_RBUTTONUP);
    CHECK(tray_decide(&in) == TRAY_MENU_AT_CURSOR, "right button up on the icon: menu at the pointer");
    in = base(TRAY_EV_CONTEXTMENU);
    CHECK(tray_decide(&in) == TRAY_MENU_AT_CURSOR, "right click (WM_CONTEXTMENU) on the icon: menu at the pointer");

    /* ---- the four edges, literal points just inside and just outside ---- */
    CHECK(click_at(1796, 1050) == TRAY_TOGGLE, "left edge inside (1796)");
    CHECK(click_at(1795, 1050) == TRAY_IGNORE, "left edge outside (1795)");
    CHECK(click_at(1827, 1050) == TRAY_TOGGLE, "right edge inside (1827)");
    CHECK(click_at(1828, 1050) == TRAY_IGNORE, "right edge outside (1828)");
    CHECK(click_at(1810, 1036) == TRAY_TOGGLE, "top edge inside (1036)");
    CHECK(click_at(1810, 1035) == TRAY_IGNORE, "top edge outside (1035)");
    CHECK(click_at(1810, 1067) == TRAY_TOGGLE, "bottom edge inside (1067)");
    CHECK(click_at(1810, 1068) == TRAY_IGNORE, "bottom edge outside (1068)");
    CHECK(click_at(1878, 1050) == TRAY_IGNORE, "far right (50 px)");
    CHECK(click_at(1810, 1200) == TRAY_IGNORE, "far below");
    CHECK(key_at(1795, 1050) == TRAY_IGNORE, "keyboard anchor: left outside");
    CHECK(key_at(1828, 1050) == TRAY_IGNORE, "keyboard anchor: right outside");
    CHECK(key_at(1810, 1035) == TRAY_IGNORE, "keyboard anchor: top outside");
    CHECK(key_at(1810, 1068) == TRAY_IGNORE, "keyboard anchor: bottom outside");
    CHECK(key_at(1827, 1067) == TRAY_SHOW, "keyboard anchor: bottom-right corner inside");
    CHECK(key_at(1796, 1036) == TRAY_SHOW, "keyboard anchor: top-left corner inside");

    /* ---- mouse, pointer elsewhere while the icon's place is known ---- */
    CHECK(click_at(400, 300) == TRAY_IGNORE, "click with the pointer elsewhere");
    in = base(TRAY_EV_RBUTTONUP);
    in.cx = 400; in.cy = 300;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "right click with the pointer elsewhere");
    in = base(TRAY_EV_LBUTTONUP);
    in.have_cursor = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "rect known, no pointer position: ignored");
    in = base(TRAY_EV_LBUTTONUP);
    in.cx = 400; in.cy = 300; in.shell_has_keyboard = 1;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "rect known, shell in front, pointer elsewhere: ignored");

    /* ---- icon rectangle unknown (hidden overflow, flyout closed): as 2.0.2 ---- */
    in = base(TRAY_EV_LBUTTONUP);
    in.have_rect = 0; in.cx = 400; in.cy = 300;
    CHECK(tray_decide(&in) == TRAY_TOGGLE, "rect unknown: click taken (shell not in front)");
    in.have_cursor = 0;
    CHECK(tray_decide(&in) == TRAY_TOGGLE, "rect unknown, no pointer: click still taken (show/hide only)");
    in = base(TRAY_EV_CONTEXTMENU);
    in.have_rect = 0; in.cx = 400; in.cy = 300;
    CHECK(tray_decide(&in) == TRAY_MENU_AT_CURSOR, "rect unknown: right click menu at the pointer");
    in = base(TRAY_EV_RBUTTONUP);
    in.have_rect = 0;
    CHECK(tray_decide(&in) == TRAY_MENU_AT_CURSOR, "rect unknown: right button up menu");
    in = base(TRAY_EV_CONTEXTMENU);
    in.have_rect = 0; in.have_cursor = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "rect unknown, no pointer: no menu (never at 0,0)");
    in = base(TRAY_EV_RBUTTONUP);
    in.have_rect = 0; in.have_cursor = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "rect unknown, no pointer: no menu on button up either");
    in = kbd(TRAY_EV_KEYSELECT);
    in.have_rect = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "rect unknown: no keyboard activation");

    /* ---- keyboard, genuine ---- */
    in = kbd(TRAY_EV_KEYSELECT);
    CHECK(tray_decide(&in) == TRAY_SHOW, "Enter/Space on the focused icon shows the window");
    in = kbd(TRAY_EV_CONTEXTMENU);
    CHECK(tray_decide(&in) == TRAY_MENU_AT_ANCHOR, "Shift+F10 / Menu key: menu at the icon");

    /* ---- keyboard, not taken ---- */
    in = kbd(TRAY_EV_KEYSELECT); in.shell_has_keyboard = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "NIN_KEYSELECT while another window has the keyboard");
    in = kbd(TRAY_EV_KEYSELECT); in.have_anchor = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "NIN_KEYSELECT without an anchor (version 3)");
    in = kbd(TRAY_EV_CONTEXTMENU); in.have_anchor = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "keyboard menu without an anchor (version 3)");
    in = kbd(TRAY_EV_CONTEXTMENU); in.shell_has_keyboard = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "keyboard menu while the shell does not have the keyboard");
    in = kbd(TRAY_EV_CONTEXTMENU); in.anchor_x = 10;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "keyboard menu, anchor away from our icon");
    in = kbd(TRAY_EV_RBUTTONUP);
    CHECK(tray_decide(&in) == TRAY_IGNORE, "RBUTTONUP never counts as keyboard");
    in = kbd(TRAY_EV_LBUTTONUP);
    CHECK(tray_decide(&in) == TRAY_IGNORE, "LBUTTONUP never counts as keyboard");

    /* ---- rate limit for keyboard menus ---- */
    in = kbd(TRAY_EV_CONTEXTMENU);
    in.last_key_valid = 1; in.last_key_ms = 100000 - 100;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "second keyboard menu 100 ms later");
    in.last_key_ms = 100000 - 499;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "499 ms later: still within the gap");
    in.last_key_ms = 100000 - 500;
    CHECK(tray_decide(&in) == TRAY_MENU_AT_ANCHOR, "500 ms later: allowed");
    in = kbd(TRAY_EV_CONTEXTMENU);
    in.now_ms = 120; in.last_key_valid = 0; in.last_key_ms = 0;
    CHECK(tray_decide(&in) == TRAY_MENU_AT_ANCHOR, "first keyboard menu 120 ms after boot (no earlier menu)");
    in = kbd(TRAY_EV_CONTEXTMENU);
    in.now_ms = 50; in.last_key_valid = 1; in.last_key_ms = 0xFFFFFF00u;   /* elapsed 306 ms across the wrap */
    CHECK(tray_decide(&in) == TRAY_IGNORE, "gap across the tick wrap (306 ms)");
    in.now_ms = 400; in.last_key_ms = 0xFFFFFF00u;                         /* elapsed 656 ms across the wrap */
    CHECK(tray_decide(&in) == TRAY_MENU_AT_ANCHOR, "656 ms across the tick wrap: allowed");
    in.now_ms = 0x10u; in.last_key_ms = 0xFFFFFE00u;                       /* 528 ms across the wrap */
    CHECK(tray_decide(&in) == TRAY_MENU_AT_ANCHOR, "528 ms across the wrap, menu ended just before it: allowed");
    in.now_ms = 0xFFFFFFF0u; in.last_key_ms = 0xFFFFFE00u;                 /* 496 ms, no wrap, large values */
    CHECK(tray_decide(&in) == TRAY_IGNORE, "496 ms near the top of the range");
    in = kbd(TRAY_EV_KEYSELECT);
    in.last_key_valid = 1; in.last_key_ms = 100000 - 10;
    CHECK(tray_decide(&in) == TRAY_SHOW, "show is idempotent: not rate limited");
    in = base(TRAY_EV_CONTEXTMENU);
    in.last_key_valid = 1; in.last_key_ms = 100000 - 10;
    CHECK(tray_decide(&in) == TRAY_MENU_AT_CURSOR, "mouse menu is not rate limited");

    /* ---- never during a menu, never for another icon id, other events ---- */
    in = base(TRAY_EV_LBUTTONUP); in.menu_open = 1;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "click while our menu is open");
    in = base(TRAY_EV_CONTEXTMENU); in.menu_open = 1; in.have_rect = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "rect unknown, menu open: ignored");
    in = kbd(TRAY_EV_CONTEXTMENU); in.menu_open = 1;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "keyboard menu while our menu is open");
    in = base(TRAY_EV_LBUTTONUP); in.icon_id = 2;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "other icon id");
    in = base(TRAY_EV_LBUTTONUP); in.icon_id = 0; in.have_rect = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "icon id 0, rect unknown");
    in = base(TRAY_EV_SELECT);
    CHECK(tray_decide(&in) == TRAY_IGNORE, "NIN_SELECT ignored (the click comes as WM_LBUTTONUP)");
    in = base(0x0200u);
    CHECK(tray_decide(&in) == TRAY_IGNORE, "mouse move");
    in = base(0x0402u);
    CHECK(tray_decide(&in) == TRAY_IGNORE, "balloon event");
    in = base(0x0111u); in.have_rect = 0;
    CHECK(tray_decide(&in) == TRAY_IGNORE, "WM_COMMAND code, rect unknown");

    /* ---- which events gather facts ---- */
    CHECK(tray_event_relevant(TRAY_EV_LBUTTONUP) && tray_event_relevant(TRAY_EV_LBUTTONDBLCLK) &&
          tray_event_relevant(TRAY_EV_RBUTTONUP) && tray_event_relevant(TRAY_EV_CONTEXTMENU) &&
          tray_event_relevant(TRAY_EV_KEYSELECT), "action events are relevant");
    CHECK(!tray_event_relevant(0x0200u) && !tray_event_relevant(TRAY_EV_SELECT) && !tray_event_relevant(0x0402u) &&
          !tray_event_relevant(0x0201u) && !tray_event_relevant(0), "mouse move, NIN_SELECT, balloons are not");

    /* ---- decoding ---- */
    memset(&in, 0, sizeof(in));
    tray_decode(1, 0x0412071CULL /* y 1042, x 1820 */, 0x0001007BULL, &in);
    CHECK(in.event == 0x7Bu && in.icon_id == 1u && in.have_anchor && in.anchor_x == 1820 && in.anchor_y == 1042,
          "version 4: event, id, anchor");
    tray_decode(1, 0xFFF6FFECULL /* y -10, x -20 (monitor left of the primary) */, 0x00010401ULL, &in);
    CHECK(in.event == TRAY_EV_KEYSELECT && in.anchor_x == -20 && in.anchor_y == -10, "version 4: negative anchor");
    tray_decode(0, 1ULL, 0x0205ULL, &in);
    CHECK(in.event == TRAY_EV_RBUTTONUP && in.icon_id == 1u && !in.have_anchor, "version 3: lParam event, wParam id");
    tray_decode(0, 1ULL, 0x00010401ULL, &in);
    CHECK(in.event != TRAY_EV_KEYSELECT, "version 3: a version-4 lParam is not a valid event");

    /* ---- exhaustive: no action outside the rules (expectations stated independently) ---- */
    {
        static const unsigned evs[] = { 0, TRAY_EV_LBUTTONUP, TRAY_EV_LBUTTONDBLCLK, TRAY_EV_RBUTTONUP,
                                        TRAY_EV_CONTEXTMENU, TRAY_EV_SELECT, TRAY_EV_KEYSELECT, 0x0402u, 0xFFFFu };
        int bad = 0;
        for (unsigned e = 0; e < sizeof(evs) / sizeof(evs[0]); e++)
            for (unsigned m = 0; m < 256; m++) {
                int r, ptr_on, anc_on;
                in = base(evs[e]);
                in.have_rect = m & 1; in.have_cursor = (m >> 1) & 1; in.shell_has_keyboard = (m >> 2) & 1;
                in.menu_open = (m >> 3) & 1; in.have_anchor = !((m >> 7) & 1);
                if ((m >> 4) & 1) { in.cx = 1828; in.cy = 1050; }        /* just right of the icon */
                if ((m >> 5) & 1) { in.anchor_x = 1810; in.anchor_y = 1068; }   /* just below */
                if ((m >> 6) & 1) in.icon_id = 7;
                ptr_on = !((m >> 4) & 1);
                anc_on = !((m >> 5) & 1);
                r = tray_decide(&in);
                if (r < TRAY_IGNORE || r > TRAY_MENU_AT_ANCHOR) bad++;
                if (r != TRAY_IGNORE && (in.menu_open || in.icon_id != 1)) bad++;
                if ((r == TRAY_SHOW || r == TRAY_MENU_AT_ANCHOR) &&
                    !(in.shell_has_keyboard && in.have_rect && in.have_anchor && anc_on)) bad++;
                if ((r == TRAY_TOGGLE || r == TRAY_MENU_AT_CURSOR) && in.have_rect && !(in.have_cursor && ptr_on)) bad++;
                if (r == TRAY_MENU_AT_CURSOR && !in.have_cursor) bad++;
                if (r == TRAY_SHOW && evs[e] != TRAY_EV_KEYSELECT) bad++;
                if (r == TRAY_TOGGLE && evs[e] != TRAY_EV_LBUTTONUP && evs[e] != TRAY_EV_LBUTTONDBLCLK) bad++;
            }
        CHECK(bad == 0, "exhaustive: no action outside the rules");
    }

    /* ---- shell classes ---- */
    CHECK(tray_shell_class(L"Shell_TrayWnd"), "taskbar class");
    CHECK(tray_shell_class(L"Shell_SecondaryTrayWnd"), "secondary taskbar class");
    CHECK(tray_shell_class(L"NotifyIconOverflowWindow"), "Windows 7-10 overflow class");
    CHECK(tray_shell_class(L"TopLevelWindowForOverflowXamlIsland"), "Windows 11 overflow class");
    CHECK(!tray_shell_class(L"CabinetWClass"), "File Explorer window is not the notification area");
    CHECK(!tray_shell_class(L"Progman"), "desktop is not the notification area");
    CHECK(!tray_shell_class(L"Shell_TrayWndX"), "no prefix match");
    CHECK(!tray_shell_class(L"Shell_Tray"), "no partial match");
    CHECK(!tray_shell_class(L""), "empty class");

    /* ---- the menu's items (3.0.0) ---- */
    {
        tray_item_t it[TRAY_MENU_MAX];
        static const int run[] = { TRAY_IT_OPEN, TRAY_IT_SEP, TRAY_IT_PAUSE, TRAY_IT_PAUSE_1H, TRAY_IT_SITE,
                                   TRAY_IT_SEP, TRAY_IT_EXIT };
        static const int paused[] = { TRAY_IT_OPEN, TRAY_IT_SEP, TRAY_IT_RESUME, TRAY_IT_SITE, TRAY_IT_SEP,
                                      TRAY_IT_EXIT };
        static const int timed[] = { TRAY_IT_OPEN, TRAY_IT_SEP, TRAY_IT_INFO, TRAY_IT_RESUME, TRAY_IT_SITE,
                                     TRAY_IT_SEP, TRAY_IT_EXIT };
        static const int none[] = { TRAY_IT_OPEN, TRAY_IT_SEP, TRAY_IT_SITE, TRAY_IT_SEP, TRAY_IT_EXIT };
        int n, ok;

        n = tray_menu_items(TRAY_FOOT_PAUSE, NULL, it, TRAY_MENU_MAX);
        ok = n == 7;
        for (int i = 0; ok && i < n; i++) ok = it[i].what == run[i];
        CHECK(ok, "running: Aç / - / Duraklat / 1 saat duraklat / site / - / Çıkış");
        CHECK(!wcscmp(it[0].label, L"Aç") && it[0].flags == TRAY_F_DEFAULT, "Aç is the default item");
        CHECK(!wcscmp(it[2].label, L"Duraklat") && !wcscmp(it[3].label, L"1 saat duraklat"), "pause labels");
        CHECK(!wcscmp(it[4].label, L"Bir siteyi kontrol et…") && !wcscmp(it[6].label, L"Çıkış"), "site, exit labels");
        ok = 1;
        for (int i = 1; i < n; i++) ok &= it[i].flags == 0;
        CHECK(ok, "only Aç is default, nothing else grayed while running");
        n = tray_menu_items(TRAY_FOOT_PAUSE, L"14:30", it, TRAY_MENU_MAX);
        CHECK(n == 7 && it[2].what == TRAY_IT_PAUSE, "a deadline without a pause shows no info line");

        n = tray_menu_items(TRAY_FOOT_RESUME, L"", it, TRAY_MENU_MAX);
        ok = n == 6;
        for (int i = 0; ok && i < n; i++) ok = it[i].what == paused[i];
        CHECK(ok && !wcscmp(it[2].label, L"Devam et"), "paused: Devam et, no 1 saat duraklat, no info line");

        n = tray_menu_items(TRAY_FOOT_RESUME, L"14:30", it, TRAY_MENU_MAX);
        ok = n == 7;
        for (int i = 0; ok && i < n; i++) ok = it[i].what == timed[i];
        CHECK(ok, "timed pause: the info line before Devam et");
        CHECK(!wcscmp(it[2].label, L"Saat 14:30 olunca devam eder") && it[2].flags == TRAY_F_GRAYED,
              "timed pause: grayed deadline line, no suffix glued to the time");

        n = tray_menu_items(TRAY_FOOT_NONE, L"14:30", it, TRAY_MENU_MAX);
        ok = n == 5;
        for (int i = 0; ok && i < n; i++) ok = it[i].what == none[i];
        CHECK(ok, "nothing runs (managed, driver error, conflict): no pause items");

        n = tray_menu_items(TRAY_FOOT_PAUSE, NULL, it, 3);
        CHECK(n == 3 && it[2].what == TRAY_IT_PAUSE, "never more than max items");
        /* every menu: exactly one default item, first; Çıkış last after a separator; no two separators adjacent */
        for (int f = TRAY_FOOT_NONE; f <= TRAY_FOOT_RESUME; f++)
            for (int t = 0; t < 2; t++) {
                int defaults = 0, adj = 0;
                n = tray_menu_items(f, t ? L"09:05" : NULL, it, TRAY_MENU_MAX);
                for (int i = 0; i < n; i++) {
                    defaults += (it[i].flags & TRAY_F_DEFAULT) != 0;
                    if (i > 0 && it[i].what == TRAY_IT_SEP && it[i - 1].what == TRAY_IT_SEP) adj++;
                }
                CHECK(defaults == 1 && it[0].what == TRAY_IT_OPEN && n >= 3 && it[n - 1].what == TRAY_IT_EXIT &&
                      it[n - 2].what == TRAY_IT_SEP && !adj, "menu shape");
            }
    }

    /* ---- L2: "Doğrulanamıyor" (the method runs, nothing verifies it) ---- */
    {
        wchar_t t[128];
        tray_item_t it[TRAY_MENU_MAX];
        int n;
        CHECK(tray_icon_pick(TRAY_ICON_OK, 1) == TRAY_ICON_WARN, "unverified: the warn icon, not ok");
        CHECK(tray_icon_pick(TRAY_ICON_OK, 0) == TRAY_ICON_OK, "verified: ok");
        for (int b = TRAY_ICON_APP; b <= TRAY_ICON_WARN; b++)
            if (b != TRAY_ICON_OK) CHECK(tray_icon_pick(b, 1) == b && tray_icon_pick(b, 0) == b, "other icons stay");
        /* the tooltip carries home's headline for it, never "Koruma açık" */
        tray_tooltip(L"Doğrulanamıyor", L"Ev Wi-Fi", NULL, t, 128);
        CHECK(!wcscmp(t, L"TurkishDPI · Doğrulanamıyor · Ev Wi-Fi"), "unverified tooltip");
        CHECK(!wcsstr(t, L"Koruma açık") && !wcsstr(t, L"aktif"), "unverified tooltip: no success words");
        /* the menu: the method runs, so home's footer offers pause - the same
         * items as active, none of them claims success */
        n = tray_menu_items(TRAY_FOOT_PAUSE, NULL, it, TRAY_MENU_MAX);
        CHECK(n == 7 && it[0].what == TRAY_IT_OPEN && it[2].what == TRAY_IT_PAUSE && it[3].what == TRAY_IT_PAUSE_1H &&
              it[4].what == TRAY_IT_SITE && it[6].what == TRAY_IT_EXIT, "unverified menu: Aç, Duraklat, 1 saat, site, Çıkış");
        for (int i = 0; i < n; i++)
            CHECK(!wcsstr(it[i].label, L"Koruma") && !wcsstr(it[i].label, L"aktif"), "unverified menu: no success words");
    }

    /* ---- the tooltip ---- */
    {
        wchar_t t[128];
        tray_tooltip(L"Koruma açık", L"Ev Wi-Fi", NULL, t, 128);
        CHECK(!wcscmp(t, L"TurkishDPI · Koruma açık · Ev Wi-Fi"), "tooltip with the network");
        tray_tooltip(L"İnternet yok", NULL, NULL, t, 128);
        CHECK(!wcscmp(t, L"TurkishDPI · İnternet yok"), "tooltip without a network");
        tray_tooltip(L"İnternet yok", L"", L"", t, 128);
        CHECK(!wcscmp(t, L"TurkishDPI · İnternet yok"), "tooltip with empty parts");
        tray_tooltip(L"Duraklatıldı", L"Ev Wi-Fi", L"14:30", t, 128);
        CHECK(!wcscmp(t, L"TurkishDPI · Duraklatıldı · Saat 14:30 olunca devam eder"), "tooltip in a timed pause");
        {
            wchar_t net[300];
            for (int i = 0; i < 299; i++) net[i] = L'a';
            net[299] = 0;
            tray_tooltip(L"Koruma açık", net, NULL, t, 128);
            CHECK(wcslen(t) == 127 && t[126] == L'…' && !wcsncmp(t, L"TurkishDPI · Koruma açık · aaa", 30),
                  "a long network name is cut with an ellipsis inside 127 characters");
            tray_tooltip(L"Koruma açık", net, NULL, t, 20);
            CHECK(wcslen(t) == 19, "a small buffer is never overrun");
            /* a surrogate pair (an emoji in the network's name) at the cut:
             * the prefix is 27 characters, so net[99] lands on t[126] */
            for (int at = 96; at <= 101; at++) {
                int lone = 0, n;
                for (int i = 0; i < 299; i++) net[i] = L'a';
                net[at] = (wchar_t)0xD83D;
                net[at + 1] = (wchar_t)0xDE00;
                tray_tooltip(L"Koruma açık", net, NULL, t, 128);
                n = (int)wcslen(t);
                for (int i = 0; i < n; i++) {
                    int hi = t[i] >= 0xD800 && t[i] <= 0xDBFF, lo = t[i] >= 0xDC00 && t[i] <= 0xDFFF;
                    if (hi && !(i + 1 < n && t[i + 1] >= 0xDC00 && t[i + 1] <= 0xDFFF)) lone = 1;
                    if (lo && !(i > 0 && t[i - 1] >= 0xD800 && t[i - 1] <= 0xDBFF)) lone = 1;
                }
                if (lone || n < 126 || n > 127 || t[n - 1] != L'…') printf("  pair at net[%d]: %d characters\n", at, n);
                CHECK(!lone && n >= 126 && n <= 127 && t[n - 1] == L'…',
                      "a surrogate pair at the cut: never half of it, ends in an ellipsis");
            }
        }
        tray_tooltip(L"Koruma açık", L"x", NULL, t, 1);
        CHECK(t[0] == 0, "one character: empty");
    }

    test_double_click();
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
