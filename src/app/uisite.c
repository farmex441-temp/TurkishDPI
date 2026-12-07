/*
 * TurkishDPI - what the "Site kontrolü" page shows; see uisite.h. The texts
 * of V3-SPEC section 5 character for character; the outcomes the spec has no
 * row for (decision 16.25) take the look of the nearest kind and their own
 * plain sentence. tests/uisite_test.c pins all of them.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include <stddef.h>
#include <stdint.h>
#include "uisite.h"
#include "uihome.h"
#include "dnswire.h"

/* ---------- bounded wide string building (no C library printf) ---------- */
typedef struct { wchar_t *b; int n, len; } sb_t;

static void sb_init(sb_t *s, wchar_t *b, int n) {
    s->b = b;
    s->n = n;
    s->len = 0;
    if (n > 0) b[0] = 0;
}

static void sb_add(sb_t *s, const wchar_t *t) {
    if (!t) return;
    for (int i = 0; t[i] && s->len < s->n - 1; i++) s->b[s->len++] = t[i];
    if (s->n > 0) s->b[s->len] = 0;
}

static void sb_int(sb_t *s, int v) {
    wchar_t d[16];
    int k = 0;
    unsigned u = v < 0 ? 0u : (unsigned)v;
    do { d[k++] = (wchar_t)(L'0' + (int)(u % 10u)); u /= 10u; } while (u && k < 15);
    while (k > 0) {
        wchar_t c[2];
        c[0] = d[--k];
        c[1] = 0;
        sb_add(s, c);
    }
}

static void set(wchar_t *out, const wchar_t *t) {
    sb_t s;
    sb_init(&s, out, US_TEXT);
    sb_add(&s, t);
}

/* "{site}<rest>": the name shortened in the middle to max characters; no
 * suffix is glued to it (rest starts with a space) */
static void site_title(wchar_t *out, const wchar_t *site, int max, const wchar_t *rest) {
    wchar_t name[US_TEXT];
    sb_t s;
    uh_middle_ellipsis(site && site[0] ? site : L"Site", max, name, US_TEXT);
    sb_init(&s, out, US_TEXT);
    sb_add(&s, name);
    sb_add(&s, rest);
}

/* the verdict as the log names it (diag.c diag_code) */
static const wchar_t *verdict_code(int v) {
    switch (v - 1) {
    case US_V_OK:         return L"ok";
    case US_V_NO_DNS:     return L"no_dns";
    case US_V_DNS_POISON: return L"dns_poison";
    case US_V_TLS_BLOCK:  return L"tls_block";
    case US_V_IP_BLOCK:   return L"ip_block";
    case US_V_CERT:       return L"cert";
    default:              return NULL;
    }
}

/* the look of a kind (section 5) */
static void look(usite_out_t *o, int kind) {
    o->kind = kind;
    switch (kind) {
    case US_K_OK:
    case US_K_FIXED:     o->glyph = US_GL_CHECK; o->tone = US_TONE_OK; break;
    case US_K_SEARCHING: o->glyph = US_GL_REFRESH; o->tone = US_TONE_BUSY; break;
    case US_K_BLOCKED:   o->glyph = US_GL_CROSS; o->tone = US_TONE_ERROR; break;
    default:             o->glyph = US_GL_BANG; o->tone = US_TONE_WARN; break;
    }
}

void usite_map(const usite_in_t *in, usite_out_t *o) {
    int max = in->site_max > 0 ? in->site_max : US_SITE_MAX;
    const wchar_t *site = in->site;
    const wchar_t *vc = verdict_code(in->verdict);
    o->kind = US_K_NONE;
    o->glyph = US_GL_BANG;
    o->tone = US_TONE_WARN;
    o->id = in->code;
    o->title[0] = o->text[0] = o->desc[0] = 0;
    o->progress = o->pos = o->total = 0;
    o->cancel = o->busy = o->next = o->field_error = 0;
    switch (in->code) {
    case SR_CHECKING:
        look(o, US_K_SEARCHING);
        site_title(o->title, site, max, L" deneniyor");
        set(o->text, L"Site açılıyor mu, bakılıyor…");
        o->cancel = o->busy = 1;
        break;
    case SR_SEARCHING: {
        sb_t s;
        look(o, US_K_SEARCHING);
        set(o->title, L"Engel bulundu");
        sb_init(&s, o->text, US_TEXT);
        sb_add(&s, L"Uygun yöntem aranıyor…");
        if (in->total > 0 && in->pos > 0) {
            int pos = in->pos > in->total ? in->total : in->pos;
            sb_add(&s, L" ");
            sb_int(&s, pos);
            sb_add(&s, L" / ");
            sb_int(&s, in->total);
            o->progress = 1;
            o->pos = pos;
            o->total = in->total;
        }
        o->cancel = o->busy = 1;
        break;
    }
    case SR_HELD:
        look(o, US_K_SEARCHING);
        set(o->title, L"Kontrol bekliyor");
        set(o->text, L"Başka bir işlem bitince yeniden denenecek.");
        o->cancel = o->busy = 1;
        break;
    case SR_OK:
        look(o, US_K_OK);
        site_title(o->title, site, max, L" açılıyor");
        set(o->text, L"Bu site şu an engelli değil.");
        break;
    case SR_FIXED:
    case SR_FIXED_KNOWN:
    case SR_FIXED_FULL:
    case SR_FIXED_UNSAVED:
        look(o, US_K_FIXED);
        site_title(o->title, site, max, L" artık açılıyor");
        set(o->text, in->code == SR_FIXED       ? L"Yöntem değişti; site Sitelerim listesine eklendi."
                   : in->code == SR_FIXED_KNOWN ? L"Yöntem değişti; site zaten listede."
                   : in->code == SR_FIXED_FULL  ? L"Yöntem değişti. Sitelerim listesi dolu olduğu için site eklenmedi."
                                                : L"Yöntem değişti; site listeye kaydedilemedi.");
        break;
    case SR_BLOCKED:
        look(o, US_K_BLOCKED);
        set(o->title, L"Bu engel aşılamıyor");
        set(o->text, L"Sağlayıcı bu sitenin sunucusuna giden yolu kapatmış. TurkishDPI bu tür engeli aşamaz.");
        o->next = 1;
        break;
    case SR_CERT:
        look(o, US_K_BLOCKED);
        set(o->title, L"Güvenli bağlantı kurulamıyor");
        set(o->text, L"Ağ ya da sağlayıcı bu siteyle bağlantının arasına giriyor olabilir.");
        o->next = 1;
        break;
    case SR_DRIVER:
        look(o, US_K_BLOCKED);
        set(o->title, L"Koruma başlatılamadı");
        set(o->text, L"Site denenemedi. Ne yapılacağı ana ekranda yazıyor.");
        break;
    case SR_NO_ADDRESS:
        look(o, US_K_NO_ADDRESS);
        set(o->title, L"Adres bulunamadı");
        set(o->text, L"Böyle bir site yok ya da adres yanlış yazılmış.");
        break;
    case SR_NOT_FOUND:
        look(o, US_K_NOT_FOUND);
        set(o->title, L"Çözüm bulunamadı");
        set(o->text, L"Denenen yöntemlerin hiçbiri bu siteyi açamadı.");
        break;
    case SR_NO_SEARCH:
        look(o, US_K_NOT_FOUND);
        set(o->title, L"Bu ağda yöntem aranmıyor");
        set(o->text, L"Site açılmıyor; bu ağın türü yöntem denemeye uygun değil.");
        break;
    case SR_MANUAL:
        look(o, US_K_NOT_FOUND);
        set(o->title, L"Seçili yöntem açamıyor");
        set(o->text, L"Uygun yöntemi otomatik seçim arar; Ayrıntılar sayfasından açabilirsiniz.");
        break;
    case SR_NO_NET:
        look(o, US_K_NOT_FOUND);
        set(o->title, L"İnternet bağlantısı yok");
        set(o->text, L"Site denenemedi; bağlantı gelince yeniden deneyin.");
        break;
    case SR_OFFLINE:
        look(o, US_K_NOT_FOUND);
        set(o->title, L"Bağlantı kesildi");
        set(o->text, L"Arama yarıda kaldı; bağlantı gelince yeniden deneyin.");
        break;
    case SR_GATED:
        look(o, US_K_NOT_FOUND);
        set(o->title, L"Bu ağda kapalı");
        set(o->text, L"Bu ağ ya da bilgisayardaki bir program bağlantıları denetliyor olabilir; site denenemedi.");
        break;
    case SR_PAUSED_OK:
        look(o, US_K_OK);
        site_title(o->title, site, max, L" açılıyor");
        set(o->text, L"Koruma duraklatılmışken TurkishDPI olmadan denendi.");
        break;
    case SR_PAUSED_FAIL:
        look(o, US_K_NOT_FOUND);
        site_title(o->title, site, max, L" açılmadı");
        set(o->text, L"Koruma duraklatıldı. Devam ettirip yeniden deneyin.");
        break;
    case SR_MANAGED_OK:
        look(o, US_K_OK);
        site_title(o->title, site, max, L" açılıyor");
        set(o->text, L"TurkishDPI bu ağda kapalı; site onsuz denendi.");
        break;
    case SR_MANAGED_FAIL:
        look(o, US_K_NOT_FOUND);
        site_title(o->title, site, max, L" açılmadı");
        set(o->text, L"TurkishDPI bu ağda kapalı; site onsuz açılmıyor.");
        break;
    case SR_CONFLICT:
        look(o, US_K_NOT_FOUND);
        set(o->title, L"Kontrol yapılamadı");
        set(o->text, L"Önce çakışan program sorusunu yanıtlayın.");
        break;
    case SR_INVALID:
        o->field_error = 1;
        break;
    default:   /* SR_NONE, SR_INTERRUPTED, SR_CANCELLED: the card is removed */
        break;
    }
    if (o->kind != US_K_NONE && vc) {
        sb_t s;
        sb_init(&s, o->desc, US_TEXT);
        sb_add(&s, L"Teknik ayrıntı: ");
        sb_add(&s, vc);
    }
}

/* ---------- what the user typed ---------- */
int us_check_input(const wchar_t *typed, wchar_t *host, int cap) {
    unsigned short in[US_INPUT_MAX + 2], out[US_INPUT_MAX + 2];
    char a[DNSW_MAX_NAME + 2];
    int n = 0, len, blank = 1, wide = 0;
    if (cap > 0) host[0] = 0;
    if (!typed) return US_IN_EMPTY;
    while (n < US_INPUT_MAX + 1 && typed[n]) {
        in[n] = (unsigned short)typed[n];
        if (typed[n] != L' ' && typed[n] != L'\t' && typed[n] != 0x3000 && typed[n] != 0xA0) blank = 0;
        n++;
    }
    if (blank) return US_IN_EMPTY;
    if (n > US_INPUT_MAX) return US_IN_LONG;
    len = dnsw_host_extract(in, n, out, US_INPUT_MAX + 2);
    if (len <= 0) return US_IN_BAD;
    if (len > DNSW_MAX_NAME) return US_IN_LONG;
    if (len >= cap) return US_IN_LONG;   /* longer than the controller takes (punycode is never shorter) */
    for (int i = 0; i < len; i++)
        if (out[i] >= 0x80) wide = 1;
    if (wide) {
        for (int i = 0; i < len; i++) host[i] = (wchar_t)out[i];
        host[len] = 0;
        return US_IN_IDN;
    }
    for (int i = 0; i < len; i++) a[i] = (char)out[i];
    a[len] = 0;
    if (!dnsw_host_check_ascii(a)) return US_IN_BAD;
    for (int i = 0; i <= len; i++) host[i] = (wchar_t)(unsigned char)a[i];
    return US_IN_OK;
}

int us_check_normalized(int r, int ok, int ascii_len, int cap) {
    if (r != US_IN_OK && r != US_IN_IDN) return r;
    if (!ok) return US_IN_BAD;
    if (ascii_len < 0 || ascii_len >= cap) return US_IN_LONG;
    return r;
}

const wchar_t *us_input_error(int r) {
    switch (r) {
    case US_IN_EMPTY: return L"Bir site adresi yazın, örnek: discord.com";
    case US_IN_BAD:   return L"Bu bir site adresi değil, örnek: discord.com";
    case US_IN_LONG:  return L"Adres çok uzun.";
    default:          return L"";
    }
}

const wchar_t *us_check_name(int busy) {
    return busy ? US_CHECK L", bekleyin" : US_CHECK;
}
