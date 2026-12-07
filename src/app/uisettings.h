/*
 * TurkishDPI - what the "Ayarlar" page, "Sitelerim" and the uninstall
 * confirmation show (docs/design/V3-SPEC.md sections 4, 4.1, 4.2 and 10;
 * decision 16.24): the row model of Ayarlar (labels, captions, the texts on
 * the right, switch states and accessible names for every state of
 * autostart, update and payment protection), the geometry of the three
 * pages, the Sitelerim rows' texts and the rule that keeps a fast second
 * click from removing a site that moved under the pointer.
 *
 * Pure C, no Win32 (tests/uisettings_test.c). ui.c copies what it needs of
 * g_ui into us_in_t, calls us_map() and draws what comes out. Like uihome.c,
 * nothing here formats with the C library's wide printf.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_UISETTINGS_H
#define TURKISHDPI_UISETTINGS_H
#include <wchar.h>
#include "uihome.h"

/* ---------- Ayarlar: the rows (logical px; every row x 12, w 376) ---------- */
#define US_ROW_X 12
#define US_ROW_W 376
#define US_NAV_H 40             /* a nav / external / action row */
#define US_SW_H 56              /* a switch row */
#define US_Y_MYSITES 52
#define US_Y_PAY 92
#define US_DIV1 152             /* dividers: 1 px, x 24..376 */
#define US_Y_START 157
#define US_Y_UPD 213
#define US_DIV2 273
#define US_Y_REPORT 278
#define US_Y_AV 318
#define US_DIV3 362
#define US_Y_VER 367
#define US_Y_UNINSTALL 407
#define US_FOOT_DIV 463         /* the footer's divider (x 0..400) */
#define US_Y_EXIT 476           /* "Çıkış": a text button right-aligned to 384 */
#define US_EDGE 384             /* right edge of the right-aligned buttons */
/* inside a switch row (control coordinates): label at (12, 8), caption at
 * (12, 30) 304 x 16 on one line, the switch (40 x 20) at x 324 (= window 336),
 * y 18 */
#define US_SW_TEXT_X 12
#define US_SW_LABEL_Y 8
#define US_SW_CAP_Y 30
#define US_SW_CAP_W 304
#define US_SW_X 324
#define US_SW_Y 18
/* a nav row: label at 12, the value right-aligned to w - 36, the chevron
 * centred at w - 20 */
#define US_NAV_TEXT_X 12
#define US_NAV_VALUE_R 36

/* the switches, top to bottom */
enum { US_SW_PAY, US_SW_START, US_SW_UPD, US_SW_COUNT };
enum { US_OFF, US_ON, US_CHECKING };
/* what the version row's text button does */
enum { US_VA_CHECK /* "Denetle": ask GitHub now */, US_VA_INSTALL /* "Güncelle" / "Şimdi kur" */,
       US_VA_RETRY /* "Yeniden dene" */, US_VA_NONE /* busy: the button stays focusable, does nothing */ };
/* a failed update's own reason is the row's label when it fits (section 10) */
#define US_LABEL_MAX 28

/* Ayarlar' fixed texts (section 10) */
#define US_T_MYSITES L"Sitelerim"
#define US_T_REPORT L"Tanı raporu"
#define US_T_REPORT_VALUE L"Göster"
#define US_T_REPORT_NAME L"Tanı raporu, göster"
#define US_T_AV L"Antivirüs yardımı"
#define US_T_UNINSTALL L"Kaldır…"
#define US_T_EXIT L"Çıkış"

typedef struct {
    int nsites;                 /* the user's own sites (Sitelerim) */
    int payment_on;             /* bank sites are left alone */
    int autostart;              /* -1 not known yet, 0 off, 1 on */
    int autoupd;                /* automatic update on */
    int upd;                    /* UH_UPD_* (as home maps g_ui.update_*) */
    int current;                /* the last completed check said "up to date" (g_ui.update_current) */
    const wchar_t *version;     /* the running version, "3.0.0" */
    const wchar_t *tag;         /* the update's tag ("" none) */
    const wchar_t *why;         /* why an update failed ("" not known) */
} us_in_t;

typedef struct {
    wchar_t sites_value[16];    /* "3 site" */
    wchar_t sites_name[48];     /* "Sitelerim, 3 site" */
    int sw_state[US_SW_COUNT];  /* US_OFF / US_ON / US_CHECKING */
    int sw_enabled[US_SW_COUNT];
    wchar_t sw_name[US_SW_COUNT][64];   /* accessible name ("..., denetleniyor") */
    wchar_t ver_label[48];      /* "Sürüm 3.0.0 · güncel" */
    int ver_act;                /* US_VA_* */
    const wchar_t *ver_btn;     /* "Denetle", "Güncelle", "Şimdi kur", "Yeniden dene" */
    int ver_busy;               /* a check, download or install runs: the button is inert (ver_act
                                 * US_VA_NONE) but keeps its focus, drawn as disabled */
    wchar_t ver_name[96];       /* "Sürüm 3.0.0 · güncel: Denetle"; busy: "Güncelleniyor: v3.0.1…, bekleyin" */
    wchar_t ver_mirror[200];    /* the label, and why an update failed */
} us_out_t;

void us_map(const us_in_t *in, us_out_t *out);
const wchar_t *us_sw_label(int sw);
const wchar_t *us_sw_caption(int sw);

/* ---------- Sitelerim (section 4.1) ---------- */
#define US_MS_MAX 8             /* rows: the probe list holds 8 hosts (PROBE_MAX_HOSTS) */
#define US_MS_INTRO_Y 60
#define US_MS_INTRO_H 40
#define US_MS_ROW_Y0 112
#define US_MS_PITCH 41          /* a 40 px row and its 1 px divider */
#define US_MS_ROW_H 40
#define US_MS_TRASH_X 340       /* the trash button: 340, y, 40, 40 */
#define US_MS_ADD_GAP 16
#define US_MS_ADD_H 40
#define US_MS_BOTTOM 496        /* the page ends here (520 - 24): never scrolls */
#define US_MS_INTRO L"Site kontrolünde açılan siteler buraya eklenir ve düzenli olarak denenir."
#define US_MS_EMPTY L"Henüz site yok. Site kontrolünde açılan siteler buraya eklenir."
#define US_MS_ADD L"Site ekle…"
#define US_MS_REMOVING L"kaldırılıyor…"
/* window y of row i's top; of "Site ekle…" with n rows (n == 0: under the
 * empty text, which takes the intro's place) */
int us_ms_row_y(int i);
int us_ms_add_y(int nrows);
/* "Kaldır: {site}" */
void us_ms_remove_name(const wchar_t *host, wchar_t *out, int n);
/* the row's value: "148 ms" / "açık" / "engelli" as on Ayrıntılar, "" when
 * never tried (the name alone), "kaldırılıyor…" while it is being removed */
void us_ms_value(int ok, int ms, int removing, wchar_t *out, int n);
/* its screen-reader text: "{site}: 148 ms", "{site}: denenmedi",
 * "{site}: kaldırılıyor" */
void us_ms_mirror(const wchar_t *host, int ok, int ms, int removing, wchar_t *out, int n);
/* A trash button whose row now shows another site (one above it was
 * removed) ignores clicks for one double-click time after the change:
 * laid_at = when the button's site last changed while the page was shown
 * (0: not since it appeared), dbl = GetDoubleClickTime(). 1 = act on it. */
int us_click_armed(unsigned long long now, unsigned long long laid_at, unsigned dbl);

/* ---------- the uninstall confirmation (section 4.2, decision 16.24) ---------- */
#define US_UN_TITLE L"TurkishDPI'ı kaldır"
#define US_UN_LEAD L"TurkishDPI kapanır ve bu bilgisayardan şunlar silinir:"
#define US_UN_ITEMS 4
#define US_UN_LEAD_Y 64
#define US_UN_ITEM_Y0 112       /* item i at 112 + 28 i: bullet at 24, text at 40 */
#define US_UN_ITEM_PITCH 28
#define US_UN_NOTE_Y 236
#define US_UN_NOTE_H 120        /* up to six caption lines: ends at 356, buttons at 456 */
#define US_UN_BTN_Y 456
/* the WinDivert service is shared: other tools (DPI tools, some VPN and
 * monitoring tools) may load the same driver, and uninstall deletes it */
#define US_UN_NOTE L"İndirdiğiniz TurkishDPI klasörü silinmez; onu sonra kendiniz silebilirsiniz. WinDivert " \
                   L"sürücü hizmetini başka programlar da (başka DPI araçları, bazı VPN'ler) kullanıyor " \
                   L"olabilir; öyleyse onları yeniden başlatmanız gerekebilir."
#define US_UN_CANCEL L"Vazgeç"
#define US_UN_OK L"Kaldır"
const wchar_t *us_un_item(int i);
/* "Kaldır"'s accessible name (U3g, decision 16.27): armed, its label; not yet
 * armed (every Invoke is refused) ", bekleyin" is added, as the busy "Kontrol et" */
const wchar_t *us_un_ok_name(int armed);
/* everything the page says, as one text (its screen-reader mirror) */
void us_un_sentence(wchar_t *out, int n);

/* the number of characters (no terminator); NULL counts 0 */
int us_len(const wchar_t *s);

#endif
