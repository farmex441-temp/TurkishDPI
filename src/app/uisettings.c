/*
 * TurkishDPI - Ayarlar, Sitelerim and the uninstall confirmation: texts and
 * geometry; see uisettings.h. Strings are the Turkish texts of
 * docs/design/V3-SPEC.md (sections 4, 10 and decision 16.24), pinned by
 * tests/uisettings_test.c.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include <string.h>
#include <wchar.h>
#include "uisettings.h"
#include "uidetails.h"

/* ---------- bounded wide string building (no C library printf) ---------- */
typedef struct { wchar_t *b; int n, len; } sb_t;

static void sb_init(sb_t *s, wchar_t *b, int n) {
    s->b = b;
    s->n = n;
    s->len = 0;
    if (n > 0) b[0] = 0;
}

static void sb_add(sb_t *s, const wchar_t *t) {
    if (!t || s->n <= 0) return;
    while (s->len < s->n - 1 && *t) s->b[s->len++] = *t++;
    s->b[s->len] = 0;
}

static void sb_int(sb_t *s, int v) {
    wchar_t d[16], c[2];
    int k = 0;
    unsigned u;
    if (v < 0) { sb_add(s, L"-"); u = 0u - (unsigned)v; } else { u = (unsigned)v; }
    do { d[k++] = (wchar_t)(L'0' + (int)(u % 10u)); u /= 10u; } while (u && k < 15);
    c[1] = 0;
    while (k > 0) {
        c[0] = d[--k];
        sb_add(s, c);
    }
}

int us_len(const wchar_t *s) {
    int n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

static int has(const wchar_t *s) {
    return s && s[0];
}

/* ---------- Ayarlar ---------- */
static const wchar_t *const SW_LABEL[US_SW_COUNT] = {
    L"Banka sitelerine dokunma", L"Windows açılışında başlat", L"Otomatik güncelle"
};
static const wchar_t *const SW_CAPTION[US_SW_COUNT] = {
    L"Banka ve ödeme siteleri değiştirilmeden geçer.", L"Oturum açınca tepside sessizce başlar.",
    L"Yeni sürümü kendisi indirir, uygun anda kurar."
};

const wchar_t *us_sw_label(int sw) {
    return sw >= 0 && sw < US_SW_COUNT ? SW_LABEL[sw] : L"";
}

const wchar_t *us_sw_caption(int sw) {
    return sw >= 0 && sw < US_SW_COUNT ? SW_CAPTION[sw] : L"";
}

static void map_version(const us_in_t *in, us_out_t *o) {
    sb_t s;
    const wchar_t *tag = has(in->tag) ? in->tag : L"";
    sb_init(&s, o->ver_label, (int)(sizeof(o->ver_label) / sizeof(o->ver_label[0])));
    o->ver_act = US_VA_CHECK;
    o->ver_btn = L"Denetle";
    switch (in->upd) {
    case UH_UPD_CHECKING:
        sb_add(&s, L"Güncellemeler denetleniyor…");   /* as home's notice says it */
        o->ver_busy = 1;
        break;
    case UH_UPD_BUSY:                  /* downloading, installing, re-checking {tag}: as home says it */
        sb_add(&s, L"Güncelleniyor: ");
        sb_add(&s, tag);
        sb_add(&s, L"…");
        o->ver_busy = 1;
        break;
    case UH_UPD_OFFER:
        sb_add(&s, L"Yeni sürüm hazır: ");
        sb_add(&s, tag);
        o->ver_act = US_VA_INSTALL;
        o->ver_btn = L"Güncelle";
        break;
    case UH_UPD_STAGED:
        sb_add(&s, tag);
        sb_add(&s, L" kurulmaya hazır");
        o->ver_act = US_VA_INSTALL;
        o->ver_btn = L"Şimdi kur";
        break;
    case UH_UPD_FAILED:
        /* what failed, as home's notice says it ("Güncellemeler denetlenemedi",
         * "v3.0.1 dosyası eksik"); a reason too long for the row stays in
         * the mirror only */
        sb_add(&s, has(in->why) && us_len(in->why) <= US_LABEL_MAX ? in->why : L"Güncelleme yapılamadı");
        o->ver_act = US_VA_RETRY;
        o->ver_btn = L"Yeniden dene";
        break;
    default:
        sb_add(&s, L"Sürüm ");
        sb_add(&s, in->version);
        if (in->current) sb_add(&s, L" · güncel");
        break;
    }
    sb_init(&s, o->ver_name, (int)(sizeof(o->ver_name) / sizeof(o->ver_name[0])));
    sb_add(&s, o->ver_label);
    if (o->ver_busy) {
        /* busy: the visible text and "bekleyin" - no verb the button does
         * not perform now */
        o->ver_act = US_VA_NONE;
        sb_add(&s, L", bekleyin");
    } else {
        sb_add(&s, L": ");
        sb_add(&s, o->ver_btn);
    }
    sb_init(&s, o->ver_mirror, (int)(sizeof(o->ver_mirror) / sizeof(o->ver_mirror[0])));
    sb_add(&s, o->ver_label);
    if (in->upd == UH_UPD_FAILED && has(in->why) && wcscmp(in->why, o->ver_label)) {
        sb_add(&s, L". ");
        sb_add(&s, in->why);
    }
}

void us_map(const us_in_t *in, us_out_t *o) {
    sb_t s;
    int n = in->nsites < 0 ? 0 : in->nsites;
    memset(o, 0, sizeof(*o));
    sb_init(&s, o->sites_value, (int)(sizeof(o->sites_value) / sizeof(o->sites_value[0])));
    sb_int(&s, n);
    sb_add(&s, L" site");
    sb_init(&s, o->sites_name, (int)(sizeof(o->sites_name) / sizeof(o->sites_name[0])));
    sb_add(&s, US_T_MYSITES L", ");
    sb_add(&s, o->sites_value);

    o->sw_state[US_SW_PAY] = in->payment_on ? US_ON : US_OFF;
    o->sw_state[US_SW_START] = in->autostart < 0 ? US_CHECKING : in->autostart ? US_ON : US_OFF;
    o->sw_state[US_SW_UPD] = in->autoupd ? US_ON : US_OFF;
    for (int k = 0; k < US_SW_COUNT; k++) {
        o->sw_enabled[k] = o->sw_state[k] != US_CHECKING;   /* not known yet: no click */
        sb_init(&s, o->sw_name[k], (int)(sizeof(o->sw_name[k]) / sizeof(o->sw_name[k][0])));
        sb_add(&s, SW_LABEL[k]);
        if (o->sw_state[k] == US_CHECKING) sb_add(&s, L", denetleniyor");
    }
    map_version(in, o);
}

/* ---------- Sitelerim ---------- */
int us_ms_row_y(int i) {
    return US_MS_ROW_Y0 + US_MS_PITCH * i;
}

int us_ms_add_y(int nrows) {
    if (nrows <= 0) return US_MS_INTRO_Y + US_MS_INTRO_H + US_MS_ADD_GAP;
    if (nrows > US_MS_MAX) nrows = US_MS_MAX;
    return us_ms_row_y(nrows - 1) + US_MS_ROW_H + US_MS_ADD_GAP;
}

void us_ms_remove_name(const wchar_t *host, wchar_t *out, int n) {
    sb_t s;
    sb_init(&s, out, n);
    sb_add(&s, L"Kaldır: ");
    sb_add(&s, host);
}

void us_ms_value(int ok, int ms, int removing, wchar_t *out, int n) {
    if (n <= 0) return;
    out[0] = 0;
    if (removing) {
        sb_t s;
        sb_init(&s, out, n);
        sb_add(&s, US_MS_REMOVING);
    } else if (ok >= 0) {
        ud_site_value(ok, ms, out, n);
    }
}

void us_ms_mirror(const wchar_t *host, int ok, int ms, int removing, wchar_t *out, int n) {
    if (removing) {
        sb_t s;
        sb_init(&s, out, n);
        sb_add(&s, host);
        sb_add(&s, L": kaldırılıyor");
        return;
    }
    ud_site_mirror(host, ok, ms, out, n);
}

int us_click_armed(unsigned long long now, unsigned long long laid_at, unsigned dbl) {
    return laid_at == 0 || now < laid_at || now - laid_at >= (unsigned long long)dbl;
}

/* ---------- the uninstall confirmation ---------- */
static const wchar_t *const UN_ITEM[US_UN_ITEMS] = {
    L"Ayarlar, öğrenilen bilgiler ve günlük", L"Windows açılışında başlatma görevi",
    L"Program Files'taki kopya (varsa)", L"WinDivert sürücü hizmeti"
};

const wchar_t *us_un_item(int i) {
    return i >= 0 && i < US_UN_ITEMS ? UN_ITEM[i] : L"";
}

const wchar_t *us_un_ok_name(int armed) {
    return armed ? US_UN_OK : US_UN_OK L", bekleyin";
}

void us_un_sentence(wchar_t *out, int n) {
    sb_t s;
    sb_init(&s, out, n);
    sb_add(&s, US_UN_LEAD);
    sb_add(&s, L" ");
    for (int i = 0; i < US_UN_ITEMS; i++) {
        sb_add(&s, UN_ITEM[i]);
        sb_add(&s, i + 1 < US_UN_ITEMS ? L"; " : L". ");
    }
    sb_add(&s, US_UN_NOTE);
}
