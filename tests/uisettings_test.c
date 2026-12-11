/*
 * Unit test for src/app/uisettings.c: Ayarlar' row model (every state of
 * autostart, update and payment protection), Sitelerim's geometry and texts,
 * the second-click rule and the uninstall confirmation's texts
 * (docs/design/V3-SPEC.md sections 4, 10 and decision 16.24). Every string is
 * checked against the section 10 limits. Pure C, no Win32.
 *
 *   gcc -Isrc/app tests/uisettings_test.c src/app/uisettings.c src/app/uidetails.c src/app/uihome.c -o uisettings_test
 *   cl /std:c17 /utf-8 /Isrc\app tests\uisettings_test.c src\app\uisettings.c src\app\uidetails.c src\app\uihome.c
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "uisettings.h"
#include "uictl.h"
#include "version.h"

static int fails, checks;

static const char *esc(const wchar_t *w) {
    static char buf[4][600];
    static int k;
    char *b = buf[k++ & 3];
    int n = 0;
    if (!w) return "(null)";
    for (; *w && n < 590; w++) {
        unsigned c = (unsigned)*w;
        if (c >= 32 && c < 127) b[n++] = (char)c;
        else n += snprintf(b + n, 600 - (size_t)n, "\\u%04X", c & 0xFFFFu);
    }
    b[n] = 0;
    return b;
}

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
                           printf(__VA_ARGS__); printf("\n"); } } while (0)
#define SAME(got, want) CHECK(!wcscmp((got), (want)), "got \"%s\", want \"%s\"", esc(got), esc(want))
#define MAXLEN(s, n) CHECK(us_len(s) <= (n), "\"%s\" has %d characters, at most %d", esc(s), us_len(s), (n))

/* section 10 limits */
#define LIM_LABEL 28
#define LIM_CAPTION 50
#define LIM_INTRO 90
#define LIM_BUTTON 16

static us_in_t base(void) {
    us_in_t in;
    memset(&in, 0, sizeof(in));
    in.nsites = 3;
    in.payment_on = 1;
    in.autostart = 1;
    in.autoupd = 1;
    in.upd = UH_UPD_NONE;
    in.current = 1;
    in.version = TURKISHDPI_VERSION_W;
    in.tag = L"";
    in.why = L"";
    return in;
}

static void limits(const us_out_t *o) {
    MAXLEN(o->ver_label, LIM_LABEL);
    MAXLEN(o->ver_btn, LIM_BUTTON);
    MAXLEN(o->sites_value, 8);
    for (int k = 0; k < US_SW_COUNT; k++) MAXLEN(o->sw_name[k], 63);
}

static void test_rows(void) {
    us_in_t in = base();
    us_out_t o;
    static const wchar_t *versions[] = { TURKISHDPI_VERSION_W, L"12.10.11" };
    static const wchar_t *tags[] = { L"v2.0.2", L"v12.10.11" };

    us_map(&in, &o);
    SAME(o.sites_value, L"3 site");
    SAME(o.sites_name, L"Sitelerim, 3 site");
    CHECK(o.sw_state[US_SW_PAY] == US_ON && o.sw_state[US_SW_START] == US_ON && o.sw_state[US_SW_UPD] == US_ON,
          "all on");
    SAME(o.sw_name[US_SW_PAY], L"Banka sitelerine dokunma");
    SAME(o.sw_name[US_SW_START], L"Windows açılışında başlat");
    SAME(o.sw_name[US_SW_UPD], L"Otomatik güncelle");
    for (int k = 0; k < US_SW_COUNT; k++) {
        CHECK(o.sw_enabled[k], "switch %d enabled", k);
        MAXLEN(us_sw_label(k), LIM_LABEL);
        MAXLEN(us_sw_caption(k), LIM_CAPTION);
    }
    SAME(us_sw_caption(US_SW_PAY), L"Banka ve ödeme siteleri değiştirilmeden geçer.");
    SAME(us_sw_caption(US_SW_START), L"Oturum açınca tepside sessizce başlar.");
    SAME(us_sw_caption(US_SW_UPD), L"Yeni sürümü kendisi indirir, uygun anda kurar.");
    SAME(us_sw_label(-1), L"");
    SAME(us_sw_label(US_SW_COUNT), L"");

    /* autostart: unknown / off / on */
    in.autostart = -1;
    us_map(&in, &o);
    CHECK(o.sw_state[US_SW_START] == US_CHECKING && !o.sw_enabled[US_SW_START], "unknown = checking, no click");
    SAME(o.sw_name[US_SW_START], L"Windows açılışında başlat, denetleniyor");
    in.autostart = 0;
    us_map(&in, &o);
    CHECK(o.sw_state[US_SW_START] == US_OFF && o.sw_enabled[US_SW_START], "off");
    /* payment and update off */
    in.payment_on = 0;
    in.autoupd = 0;
    us_map(&in, &o);
    CHECK(o.sw_state[US_SW_PAY] == US_OFF && o.sw_state[US_SW_UPD] == US_OFF, "pay / update off");

    /* site count */
    in.nsites = 0;
    us_map(&in, &o);
    SAME(o.sites_name, L"Sitelerim, 0 site");
    in.nsites = -4;
    us_map(&in, &o);
    SAME(o.sites_value, L"0 site");
    in.nsites = 8;
    us_map(&in, &o);
    SAME(o.sites_value, L"8 site");

    /* the version row in every update state, with the real version and the
     * longest tag the updater accepts in practice */
    for (int v = 0; v < 2; v++)
        for (int t = 0; t < 2; t++) {
            in = base();
            in.version = versions[v];
            in.tag = tags[t];
            for (int upd = UH_UPD_NONE; upd <= UH_UPD_STAGED; upd++)
                for (int cur = 0; cur <= 1; cur++) {
                    in.upd = upd;
                    in.current = cur;
                    us_map(&in, &o);
                    limits(&o);
                }
        }

    in = base();
    in.version = L"3.0.0";
    us_map(&in, &o);
    SAME(o.ver_label, L"Sürüm 3.0.0 · güncel");
    SAME(o.ver_name, L"Sürüm 3.0.0 · güncel: Denetle");
    CHECK(o.ver_act == US_VA_CHECK && !o.ver_busy, "idle: Denetle");
    /* "· güncel" only when the last completed check said so (g_ui.update_current):
     * not after a check that found a newer release whose tag went away since */
    in.current = 0;
    us_map(&in, &o);
    SAME(o.ver_label, L"Sürüm 3.0.0");
    in.upd = UH_UPD_CHECKING;
    in.current = 1;                    /* never shown while busy */
    us_map(&in, &o);
    SAME(o.ver_label, L"Güncellemeler denetleniyor…");
    SAME(o.ver_name, L"Güncellemeler denetleniyor…, bekleyin");   /* no verb it does not perform */
    CHECK(!wcsstr(o.ver_name, L"Denetle"), "busy name names no action");
    CHECK(o.ver_busy && o.ver_act == US_VA_NONE, "checking: inert, still a button");
    in.upd = UH_UPD_BUSY;              /* downloading, installing or re-checking: as home says it */
    in.tag = L"v3.0.1";
    us_map(&in, &o);
    SAME(o.ver_label, L"Güncelleniyor: v3.0.1…");
    SAME(o.ver_name, L"Güncelleniyor: v3.0.1…, bekleyin");
    CHECK(!wcsstr(o.ver_name, L"Denetle"), "busy name names no action");
    CHECK(o.ver_busy && o.ver_act == US_VA_NONE, "busy: inert");
    in.tag = L"v12.10.11";
    us_map(&in, &o);
    SAME(o.ver_label, L"Güncelleniyor: v12.10.11…");
    MAXLEN(o.ver_label, LIM_LABEL);
    in.tag = L"v3.0.1";
    in.upd = UH_UPD_OFFER;
    us_map(&in, &o);
    SAME(o.ver_label, L"Yeni sürüm hazır: v3.0.1");
    SAME(o.ver_name, L"Yeni sürüm hazır: v3.0.1: Güncelle");
    CHECK(o.ver_act == US_VA_INSTALL && !o.ver_busy, "offer: Güncelle");
    in.upd = UH_UPD_STAGED;
    us_map(&in, &o);
    SAME(o.ver_label, L"v3.0.1 kurulmaya hazır");
    SAME(o.ver_btn, L"Şimdi kur");
    CHECK(o.ver_act == US_VA_INSTALL, "staged: install");
    in.upd = UH_UPD_FAILED;
    in.why = L"Güncellemeler denetlenemedi";   /* a failed check says what failed */
    us_map(&in, &o);
    SAME(o.ver_label, L"Güncellemeler denetlenemedi");
    SAME(o.ver_btn, L"Yeniden dene");
    SAME(o.ver_mirror, L"Güncellemeler denetlenemedi");
    CHECK(o.ver_act == US_VA_RETRY && !o.ver_busy, "failed: retry");
    {
        /* every reason update.c publishes, with the longest tag: the label
         * is the reason when it fits, else the general text (the reason in
         * the mirror) */
        static const wchar_t *why[] = { L"Güncellemeler denetlenemedi", L"Güncelleme indirilemedi",
                                        L"Güncelleme kaydedilemedi", L"Güncelleme doğrulanamadı",
                                        L"Güncelleme kurulamadı", L"v12.10.11 dosyası eksik",
                                        L"v12.10.11 kurulamadı",
                                        L"v12.10.11 açılamadı; sonraki açılışta denenecek", L"" };
        for (size_t k = 0; k < sizeof(why) / sizeof(why[0]); k++) {
            in.why = why[k];
            us_map(&in, &o);
            limits(&o);
            if (us_len(why[k]) > 0 && us_len(why[k]) <= LIM_LABEL) SAME(o.ver_label, why[k]);
            else SAME(o.ver_label, L"Güncelleme yapılamadı");
            if (us_len(why[k]) > LIM_LABEL) CHECK(wcsstr(o.ver_mirror, why[k]) != NULL, "long reason in the mirror");
        }
    }

    MAXLEN(US_T_MYSITES, LIM_LABEL);
    MAXLEN(US_T_REPORT, LIM_LABEL);
    MAXLEN(US_T_AV, LIM_LABEL);
    MAXLEN(US_T_UNINSTALL, LIM_LABEL);
    MAXLEN(US_T_EXIT, LIM_BUTTON);
    MAXLEN(US_T_REPORT_VALUE, LIM_BUTTON);
}

static void test_geometry(void) {
    /* Ayarlar: rows follow each other with the dividers between the groups,
     * and they match the control list */
    CHECK(US_Y_MYSITES + US_NAV_H == US_Y_PAY, "Sitelerim -> bank switch");
    CHECK(US_Y_PAY + US_SW_H < US_DIV1 && US_DIV1 < US_Y_START, "divider 1");
    CHECK(US_Y_START + US_SW_H == US_Y_UPD, "start -> update");
    CHECK(US_Y_UPD + US_SW_H < US_DIV2 && US_DIV2 < US_Y_REPORT, "divider 2");
    CHECK(US_Y_REPORT + US_NAV_H == US_Y_AV, "report -> av");
    CHECK(US_Y_AV + US_NAV_H < US_DIV3 && US_DIV3 < US_Y_VER, "divider 3");
    CHECK(US_Y_VER + US_NAV_H == US_Y_UNINSTALL, "version -> uninstall");
    CHECK(US_Y_UNINSTALL + US_NAV_H < US_FOOT_DIV && US_FOOT_DIV < US_Y_EXIT, "footer divider");
    CHECK(US_ROW_X + US_SW_X == 336 && US_SW_X + 40 + 12 == US_ROW_W, "the switch at window x 336");
    CHECK(US_SW_TEXT_X + US_SW_CAP_W <= US_SW_X - 8, "caption clear of the switch");

    /* Sitelerim: eight rows and "Site ekle…" fit the page: no scrolling */
    CHECK(US_MS_MAX == UICTL_MS_ROWS, "one trash button per row");
    CHECK(us_ms_add_y(US_MS_MAX) + US_MS_ADD_H <= US_MS_BOTTOM, "8 rows + Site ekle… end at %d > %d",
          us_ms_add_y(US_MS_MAX) + US_MS_ADD_H, US_MS_BOTTOM);
    CHECK(us_ms_add_y(US_MS_MAX + 5) == us_ms_add_y(US_MS_MAX), "more rows than fit: clamped");
    CHECK(us_ms_add_y(0) == US_MS_INTRO_Y + US_MS_INTRO_H + US_MS_ADD_GAP, "empty: under the text");
    CHECK(us_ms_add_y(1) == 112 + 40 + 16, "one row");
    for (int i = 0; i < US_MS_MAX; i++) {
        CHECK(us_ms_row_y(i) == 112 + 41 * i, "row %d", i);
        CHECK(i == 0 || us_ms_row_y(i) >= us_ms_row_y(i - 1) + US_MS_ROW_H, "rows %d/%d overlap", i - 1, i);
    }
    CHECK(US_MS_ROW_Y0 >= US_MS_INTRO_Y + US_MS_INTRO_H, "intro above the rows");

    /* the confirmation: items and note above the buttons */
    CHECK(US_UN_ITEM_Y0 >= US_UN_LEAD_Y + 40, "lead above the items");
    CHECK(US_UN_ITEM_Y0 + US_UN_ITEM_PITCH * US_UN_ITEMS <= US_UN_NOTE_Y, "items above the note");
    CHECK(US_UN_NOTE_Y + US_UN_NOTE_H <= US_UN_BTN_Y, "note above the buttons");
    CHECK(US_UN_BTN_Y + 40 <= US_MS_BOTTOM, "buttons inside the page");
}

static void test_mysites(void) {
    wchar_t b[300];
    MAXLEN(US_MS_INTRO, LIM_INTRO);
    MAXLEN(US_MS_EMPTY, LIM_INTRO);
    MAXLEN(US_MS_ADD, LIM_BUTTON);
    us_ms_remove_name(L"discord.com", b, 300);
    SAME(b, L"Kaldır: discord.com");
    us_ms_remove_name(L"discord.com", b, 9);   /* bounded */
    SAME(b, L"Kaldır: ");
    us_ms_value(1, 148, 0, b, 300);
    SAME(b, L"148 ms");
    us_ms_value(1, 0, 0, b, 300);
    SAME(b, L"açık");
    us_ms_value(0, 0, 0, b, 300);
    SAME(b, L"engelli");
    us_ms_value(-1, 0, 0, b, 300);
    SAME(b, L"");                      /* never tried: the name alone */
    us_ms_value(1, 148, 1, b, 300);
    SAME(b, L"kaldırılıyor…");
    us_ms_mirror(L"discord.com", 1, 148, 0, b, 300);
    SAME(b, L"discord.com: 148 ms");
    us_ms_mirror(L"discord.com", -1, 0, 0, b, 300);
    SAME(b, L"discord.com: denenmedi");
    us_ms_mirror(L"discord.com", 1, 148, 1, b, 300);
    SAME(b, L"discord.com: kaldırılıyor");

    /* the second click of a fast double click lands on the row that moved up */
    CHECK(us_click_armed(1000, 0, 500), "never changed: armed");
    CHECK(!us_click_armed(1100, 1000, 500), "100 ms after the change: ignored");
    CHECK(!us_click_armed(1499, 1000, 500), "just before: ignored");
    CHECK(us_click_armed(1500, 1000, 500), "one double-click time later: armed");
    CHECK(us_click_armed(900, 1000, 500), "clock behind: armed (never stuck)");
    /* the focus fix-up moved the focus to another trash button (the pressed
     * one is being removed): that button is stamped like a moved row, so a
     * second Enter / Space pressed at once removes nothing */
    {
        unsigned long long moved = 5000;   /* when the focus was handed on */
        CHECK(!us_click_armed(moved, moved, 500), "focus handed on: the same moment ignored");
        CHECK(!us_click_armed(moved + 120, moved, 500), "second press 120 ms later: ignored");
        CHECK(us_click_armed(moved + 500, moved, 500), "a deliberate press later: armed");
    }
}

static void test_uninstall(void) {
    wchar_t b[600];
    MAXLEN(US_UN_TITLE, LIM_LABEL);
    MAXLEN(US_UN_LEAD, 60);
    MAXLEN(US_UN_NOTE, 240);
    CHECK(wcsstr(US_UN_NOTE, L"başka programlar da") != NULL, "the note says the driver service is shared");
    MAXLEN(US_UN_CANCEL, LIM_BUTTON);
    MAXLEN(US_UN_OK, LIM_BUTTON);
    SAME(us_un_ok_name(1), US_UN_OK);
    SAME(us_un_ok_name(0), L"Kaldır, bekleyin");   /* U3g: not armed yet - the name says to wait */
    for (int i = 0; i < US_UN_ITEMS; i++) {
        CHECK(us_len(us_un_item(i)) > 0, "item %d", i);
        MAXLEN(us_un_item(i), 40);
    }
    SAME(us_un_item(US_UN_ITEMS), L"");
    us_un_sentence(b, 600);
    CHECK(wcsstr(b, US_UN_LEAD) == b, "starts with the lead");
    CHECK(wcsstr(b, L"WinDivert sürücü hizmeti. ") != NULL, "lists the driver: %s", esc(b));
    CHECK(wcsstr(b, US_UN_NOTE) != NULL, "ends with the note");
    us_un_sentence(b, 10);
    CHECK(us_len(b) == 9, "bounded");
}

int main(void) {
    test_rows();
    test_geometry();
    test_mysites();
    test_uninstall();
    printf("uisettings_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
