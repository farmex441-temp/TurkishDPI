/*
 * TurkishDPI - what the home screen shows; see uihome.h. Strings are the
 * Turkish texts of docs/design/V3-SPEC.md section 10, character for
 * character (plain spaces; the line break is computed by uh_wrap). Texts
 * marked "not in the spec" fill a gap the spec leaves (no network name yet,
 * the 2.x notices); tests/uihome_test.c pins all of them.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include <string.h>
#include "uihome.h"

/* text ids (head_id / sub_id): a text swap animates only when one changes */
enum { H_NONE, H_ACTIVE, H_PARTIAL, H_SCAN, H_WAIT, H_WAIT_LONG, H_FIRSTRUN, H_STANDBY, H_PAUSED, H_OFFLINE,
       H_CAPTIVE, H_CLOCK, H_MANAGED, H_DRIVER, H_AV, H_ENGINE, H_NOMETHOD, H_CONFLICT };
enum { S_NONE, S_ACTIVE, S_ACTIVE_LEARNED, S_ACTIVE_NEW, S_PARTIAL, S_SCAN, S_WAIT, S_WAIT_LONG, S_FIRSTRUN,
       S_STANDBY, S_PAUSED, S_OFFLINE, S_CAPTIVE, S_CLOCK, S_MANAGED, S_DRIVER, S_AV, S_ENGINE, S_NOMETHOD,
       S_CONFLICT, S_DETAIL };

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
    while (*t && s->len < s->n - 1) s->b[s->len++] = *t++;
    if (s->n > 0) s->b[s->len] = 0;
}

static void sb_int(sb_t *s, int v) {
    wchar_t d[16];
    int k = 0;
    unsigned u;
    if (v < 0) { sb_add(s, L"-"); u = 0u - (unsigned)v; } else { u = (unsigned)v; }
    do { d[k++] = (wchar_t)(L'0' + (int)(u % 10u)); u /= 10u; } while (u && k < 15);
    while (k > 0) {
        wchar_t c[2];
        c[0] = d[--k];
        c[1] = 0;
        sb_add(s, c);
    }
}

static int wlen(const wchar_t *s) {
    int n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

static int has(const wchar_t *s) {
    return s && s[0];
}

void uh_middle_ellipsis(const wchar_t *in, int max, wchar_t *out, int n) {
    int len = wlen(in), head, tail, k = 0;
    if (n <= 0) return;
    out[0] = 0;
    if (!in) return;
    if (len <= max || max < 3) {
        for (int i = 0; i < len && k < n - 1; i++) out[k++] = in[i];
        out[k] = 0;
        return;
    }
    head = max / 2;             /* max - 1 characters kept, the head gets the odd one */
    tail = max - 1 - head;
    for (int i = 0; i < head && k < n - 1; i++) out[k++] = in[i];
    if (k < n - 1) out[k++] = L'\x2026';
    for (int i = len - tail; i < len && k < n - 1; i++) out[k++] = in[i];
    out[k] = 0;
}

/* {ağ}: at most 24 characters (middle ellipsis) */
#define UH_NET_MAX 24
/* {ad}: longer than this, the stop button says "Diğer programı durdur" */
#define UH_NAME_MAX 9

static void set_act(uh_out_t *o, int a, int kind, const wchar_t *label) {
    sb_t s;
    if (o->nact >= 2) return;
    o->act[o->nact] = a;
    o->act_kind[o->nact] = kind;
    sb_init(&s, o->act_label[o->nact], 48);
    sb_add(&s, label);
    o->nact++;
}

static const wchar_t *const T_SITECHECK = L"Bir site açılmıyor mu?";
static const wchar_t *const T_RETRY = L"Yeniden dene";
static const wchar_t *const T_RESUME = L"Devam et";

/* the error rows (state UH_ST_ERROR) */
static void map_error(const uh_in_t *in, uh_out_t *o, sb_t *sub) {
    o->glyph = UH_GL_ERROR;
    o->tone = UH_TONE_ERROR;
    o->footer = UH_FOOT_NONE;
    if (in->driver_err == 1275 || in->driver_err == 1920) {
        /* blocked by a security program / the driver file locked or quarantined */
        o->head = L"Antivirüs engelledi";
        o->head_id = H_AV;
        o->sub_id = S_AV;
        sb_add(sub, L"Antivirüs programı TurkishDPI'ın sürücüsünü durdurdu.");
        set_act(o, UH_A_AV_HELP, UH_BTN_PRIMARY, L"Nasıl izin verilir?");
    } else if (in->driver_err == 654 || in->driver_err == 50) {
        /* another WinDivert driver loaded (restart Windows) / ARM64: a new
         * download does not help, so the spec's sentence would be wrong here:
         * the controller's own explanation, no button (not in the spec) */
        o->head = L"Sürücü yüklenemedi";
        o->head_id = H_DRIVER;
        o->sub_id = S_DETAIL;
        sb_add(sub, has(in->detail) ? in->detail : L"TurkishDPI'ın ağ sürücüsü başlatılamadı.");
    } else if (in->driver_err != 0) {
        o->head = L"Sürücü yüklenemedi";
        o->head_id = H_DRIVER;
        o->sub_id = S_DRIVER;
        sb_add(sub, L"TurkishDPI'ın ağ sürücüsü eksik ya da bozuk. Programı yeniden indirmek sorunu çözer.");
        set_act(o, UH_A_DRIVER_HELP, UH_BTN_PRIMARY, L"Nasıl düzeltilir?");
    } else if (in->app_err == 2) {
        /* the engine cannot start until TurkishDPI (or Windows) restarts: a
         * retry cannot help, nothing runs (not in the spec: no button) */
        o->head = L"Koruma durdu";
        o->head_id = H_ENGINE;
        o->sub_id = S_DETAIL;
        sb_add(sub, has(in->detail) ? in->detail : L"Koruma beklenmedik biçimde kapandı.");
    } else if (in->no_method) {
        o->head = L"Yöntem bulunamadı";
        o->head_id = H_NOMETHOD;
        o->sub_id = S_NOMETHOD;
        if (has(in->network)) {
            wchar_t net[UH_NET_MAX + 2];
            uh_middle_ellipsis(in->network, UH_NET_MAX, net, UH_NET_MAX + 2);
            sb_add(sub, net);
            sb_add(sub, L" ağında hiçbir yöntem engelli siteleri açamadı.");
        } else {
            sb_add(sub, L"Hiçbir yöntem engelli siteleri açamadı.");   /* no name yet: not in the spec */
        }
        set_act(o, UH_A_RETRY, UH_BTN_PRIMARY, T_RETRY);
    } else {
        o->head = L"Koruma durdu";
        o->head_id = H_ENGINE;
        o->sub_id = S_ENGINE;
        sb_add(sub, L"Koruma beklenmedik biçimde kapandı.");
        set_act(o, UH_A_RETRY, UH_BTN_PRIMARY, T_RETRY);
        o->footer = UH_FOOT_PAUSE;   /* a retry is pending: there is something to pause */
    }
}

/* "{ağ} <rest>" or the fallback without a name */
static void net_sentence(sb_t *sub, const uh_in_t *in, const wchar_t *rest, const wchar_t *fallback) {
    if (has(in->network)) {
        wchar_t net[UH_NET_MAX + 2];
        uh_middle_ellipsis(in->network, UH_NET_MAX, net, UH_NET_MAX + 2);
        sb_add(sub, net);
        sb_add(sub, rest);
    } else {
        sb_add(sub, fallback);
    }
}

static void add_notice(uh_out_t *o, int id, int tone, int action, int closable, const wchar_t *a, const wchar_t *b,
                       const wchar_t *c, const wchar_t *label) {
    uh_notice_t *n;
    sb_t s;
    if (o->nnotice >= UH_MAX_NOTICES) return;
    n = &o->notice[o->nnotice++];
    n->id = id;
    n->tone = tone;
    n->action = action;
    n->closable = closable;
    sb_init(&s, n->text, UH_TEXT);
    sb_add(&s, a);
    sb_add(&s, b);
    sb_add(&s, c);
    n->action_label = label ? label : L"";
}

/* every notice in order: errors, then warnings, then information (V3-SPEC
 * 2.2: "error > warn (payment-off) > info (first-run question, updated)");
 * the 2.x notices (proxy, rival tool, update) keep their place in it */
static void map_notices(const uh_in_t *in, uh_out_t *o) {
    if (in->payment_off)
        add_notice(o, UH_N_PAYOFF, UH_NT_WARN, UH_NA_PAYMENT, 0, L"Banka siteleri korunmuyor.", NULL, NULL, L"Aç");
    if (in->proxy_broken) {
        /* not in the spec: the 2.x proxy notice; never repaired on a managed network */
        if (in->state == UH_ST_MANAGED)
            add_notice(o, UH_N_PROXY, UH_NT_WARN, UH_NA_NONE, 0, L"Bu ağda proxy ayarına dokunulmuyor.", NULL, NULL,
                       NULL);
        else
            add_notice(o, UH_N_PROXY, UH_NT_WARN, UH_NA_PROXY, 0, L"Proxy ayarı bozuk.", NULL, NULL, L"Onar");
    }
    if (has(in->rival))   /* not in the spec: the 2.x rival-tool notice */
        add_notice(o, UH_N_RIVAL, UH_NT_WARN, UH_NA_NONE, 0, in->rival, L" çalışıyor; birini kapatın.", NULL, NULL);
    switch (in->upd) {   /* not in the spec: the 2.x update notice */
    case UH_UPD_FAILED:
        add_notice(o, UH_N_UPD, UH_NT_WARN, UH_NA_UPD_RETRY, 0, has(in->upd_why) ? in->upd_why
                                                                  : L"Güncelleme yapılamadı.", NULL, NULL, T_RETRY);
        break;
    case UH_UPD_BUSY:
        add_notice(o, UH_N_UPD, UH_NT_INFO, UH_NA_NONE, 0, L"Güncelleniyor: ", in->upd_tag, L"…", NULL);
        break;
    case UH_UPD_CHECKING:
        add_notice(o, UH_N_UPD, UH_NT_INFO, UH_NA_NONE, 0, L"Güncellemeler denetleniyor…", NULL, NULL, NULL);
        break;
    case UH_UPD_STAGED:
        add_notice(o, UH_N_UPD, UH_NT_INFO, UH_NA_UPD_INSTALL, 0, in->upd_tag, L" kurulmaya hazır.", NULL,
                   L"Şimdi kur");
        break;
    case UH_UPD_OFFER:
        add_notice(o, UH_N_UPD, UH_NT_INFO, UH_NA_UPD_INSTALL, 0, L"Yeni sürüm hazır: ", in->upd_tag, NULL,
                   L"Güncelle");
        break;
    default:
        break;
    }
    if (in->firstrun_offer)
        add_notice(o, UH_N_FIRSTRUN, UH_NT_INFO, UH_NA_AUTOSTART, 1, L"Windows ile başlasın mı?", NULL, NULL, L"Evet");
    if (has(in->updated_ver))
        add_notice(o, UH_N_UPDATED, UH_NT_INFO, UH_NA_NONE, 1, L"Sürüm ", in->updated_ver, L" yüklendi", NULL);
    if (o->nnotice > 1) {
        sb_t s;
        sb_init(&s, o->more, 48);
        sb_int(&s, o->nnotice - 1);
        sb_add(&s, L" bildirim daha ›");
        sb_init(&s, o->more_name, 48);
        sb_int(&s, o->nnotice - 1);
        sb_add(&s, L" bildirim daha");
    }
}

void uh_map(const uh_in_t *in, uh_out_t *o) {
    sb_t sub;
    memset(o, 0, sizeof(*o));
    sb_init(&sub, o->sub, UH_TEXT);
    o->head = L"";
    o->footer = UH_FOOT_PAUSE;
    switch (in->state) {
    case UH_ST_ACTIVE:
        o->glyph = UH_GL_OK;
        o->tone = UH_TONE_OK;
        o->head = L"Koruma açık";
        o->head_id = H_ACTIVE;
        if (in->why == UH_WHY_NEWMETHOD) {
            o->sub_id = S_ACTIVE_NEW;
            sb_add(&sub, L"Sağlayıcı engelleme yöntemini değiştirdi; yeni yöntem bulundu.");
        } else if (in->why == UH_WHY_LEARNED) {
            o->sub_id = S_ACTIVE_LEARNED;
            sb_add(&sub, L"Bu ağ için öğrenilen yöntem kullanıldı.");
        } else {
            o->sub_id = S_ACTIVE;
            net_sentence(&sub, in, L" ağında engelli siteler açılıyor.", L"Engelli siteler açılıyor.");
        }
        set_act(o, UH_A_SITECHECK, UH_BTN_SECONDARY, T_SITECHECK);
        break;
    case UH_ST_PARTIAL:
        o->glyph = UH_GL_WARN;
        o->tone = UH_TONE_WARN;
        o->head = L"Kısmen çalışıyor";
        o->head_id = H_PARTIAL;
        o->sub_id = S_PARTIAL;
        net_sentence(&sub, in, L" ağında bazı engelli siteler hâlâ açılmıyor.",
                     L"Bazı engelli siteler hâlâ açılmıyor.");
        set_act(o, UH_A_RETRY, UH_BTN_PRIMARY, T_RETRY);
        break;
    case UH_ST_SCANNING:
    case UH_ST_STARTING:
        if (in->state == UH_ST_STARTING && in->conflict) {
            /* waits for the user: no spinner (V3-SPEC 2.2 rules) */
            int named = has(in->conflict_name);
            o->glyph = UH_GL_QUESTION;
            o->tone = UH_TONE_WARN;
            o->head = L"Çakışan program var";
            o->head_id = H_CONFLICT;
            o->sub_id = S_CONFLICT;
            if (named) {
                sb_add(&sub, in->conflict_name);
                sb_add(&sub, L" de aynı işi yapıyor; ikisi birlikte çalışamaz.");
            } else {
                /* the controller does not name the program (not in the spec) */
                sb_add(&sub, L"Başka bir program da aynı işi yapıyor; ikisi birlikte çalışamaz.");
            }
            if (named && wlen(in->conflict_name) <= UH_NAME_MAX) {
                wchar_t b[48];
                sb_t s;
                sb_init(&s, b, 48);
                sb_add(&s, in->conflict_name);
                sb_add(&s, L" programını durdur");
                set_act(o, UH_A_CONFLICT, UH_BTN_PRIMARY, b);
            } else {
                set_act(o, UH_A_CONFLICT, UH_BTN_PRIMARY, L"Diğer programı durdur");
            }
            set_act(o, UH_A_EXIT, UH_BTN_SECONDARY, L"Çıkış");
            o->footer = UH_FOOT_NONE;
            break;
        }
        o->tone = UH_TONE_BUSY;
        if (in->state == UH_ST_SCANNING && in->learned == 0) {
            o->glyph = in->scan_total > 0 && in->scan_pos > 0 ? UH_GL_BUSY : UH_GL_BUSY_IND;
            o->head = L"İlk kurulum";
            o->head_id = H_FIRSTRUN;
            o->sub_id = S_FIRSTRUN;
            sb_add(&sub, L"Bu ağ için en iyi yöntem aranıyor. Bir dakika sürebilir.");
        } else if (in->state == UH_ST_SCANNING && in->scan_total > 0 && in->scan_pos > 0) {
            int pos = in->scan_pos > in->scan_total ? in->scan_total : in->scan_pos;
            o->glyph = UH_GL_BUSY;
            o->head = L"Yöntem aranıyor";
            o->head_id = H_SCAN;
            o->sub_id = S_SCAN;
            if (has(in->network)) {
                wchar_t net[UH_NET_MAX + 2];
                uh_middle_ellipsis(in->network, UH_NET_MAX, net, UH_NET_MAX + 2);
                sb_add(&sub, net);
                sb_add(&sub, L" ağı için uygun yöntem deneniyor: ");
            } else {
                sb_add(&sub, L"Uygun yöntem deneniyor: ");   /* no name yet: not in the spec */
            }
            sb_int(&sub, pos);
            sb_add(&sub, L" / ");
            sb_int(&sub, in->scan_total);
            sb_add(&sub, L".");
        } else if (in->still_trying) {
            o->glyph = UH_GL_BUSY_IND;
            o->head = L"Hâlâ deneniyor…";
            o->head_id = H_WAIT_LONG;
            o->sub_id = S_WAIT_LONG;
            sb_add(&sub, L"Bu ağ yavaş yanıt veriyor; biraz daha sürebilir.");
        } else {
            o->glyph = UH_GL_BUSY_IND;
            o->head = L"Bağlantı denetleniyor";
            o->head_id = H_WAIT;
            o->sub_id = S_WAIT;
            sb_add(&sub, L"Birkaç saniye sürer.");
        }
        if (o->glyph == UH_GL_BUSY) {
            o->progress_num = in->scan_pos > in->scan_total ? in->scan_total : in->scan_pos;
            o->progress_den = in->scan_total;
        }
        break;
    case UH_ST_STANDBY:
        o->glyph = UH_GL_IDLE;
        o->tone = UH_TONE_IDLE;
        o->head = L"Engel görünmüyor";
        o->head_id = H_STANDBY;
        o->sub_id = S_STANDBY;
        net_sentence(&sub, in, L" ağında siteler TurkishDPI olmadan da açılıyor.",
                     L"Siteler TurkishDPI olmadan da açılıyor.");
        set_act(o, UH_A_SITECHECK, UH_BTN_SECONDARY, T_SITECHECK);
        break;
    case UH_ST_PAUSED:
        o->glyph = UH_GL_PAUSED;
        o->tone = UH_TONE_IDLE;
        o->head = L"Duraklatıldı";
        o->head_id = H_PAUSED;
        o->sub_id = S_PAUSED;
        sb_add(&sub, L"Engelli siteler şu an açılmıyor.");
        set_act(o, UH_A_RESUME, UH_BTN_PRIMARY, T_RESUME);
        o->footer = UH_FOOT_RESUME;
        break;
    case UH_ST_OFFLINE:
        if (in->net_note == UH_NOTE_CAPTIVE) {
            o->glyph = UH_GL_CAPTIVE;
            o->tone = UH_TONE_WARN;
            o->head = L"Giriş gerekiyor";
            o->head_id = H_CAPTIVE;
            o->sub_id = S_CAPTIVE;
            sb_add(&sub, L"Bu ağa önce giriş yapmanız gerekiyor.");
            set_act(o, UH_A_CAPTIVE, UH_BTN_PRIMARY, L"Giriş sayfasını aç");
        } else if (in->net_note == UH_NOTE_CLOCK) {
            o->glyph = UH_GL_CLOCK;
            o->tone = UH_TONE_WARN;
            o->head = L"Saat yanlış";
            o->head_id = H_CLOCK;
            o->sub_id = S_CLOCK;
            sb_add(&sub, L"Bilgisayarın saati yanlış; bu yüzden güvenli siteler açılmıyor.");
            set_act(o, UH_A_CLOCK, UH_BTN_PRIMARY, L"Saat ayarlarını aç");
        } else {
            o->glyph = UH_GL_OFFLINE;
            o->tone = UH_TONE_IDLE;
            o->head = L"İnternet yok";
            o->head_id = H_OFFLINE;
            o->sub_id = S_OFFLINE;
            sb_add(&sub, L"Bağlantı gelince TurkishDPI kendiliğinden başlar.");
        }
        break;
    case UH_ST_MANAGED:
        o->glyph = UH_GL_MANAGED;
        o->tone = UH_TONE_WARN;
        o->head = L"Bu ağda kapalı";
        o->head_id = H_MANAGED;
        o->sub_id = S_MANAGED;
        sb_add(&sub, L"Okul ya da kurum ağı bağlantıları denetliyor olabilir. TurkishDPI bu ağda kapalı kalır.");
        set_act(o, UH_A_NETGATE, UH_BTN_SECONDARY, L"Yine de çalıştır");
        o->footer = UH_FOOT_NONE;
        break;
    default:   /* UH_ST_ERROR and anything unknown */
        map_error(in, o, &sub);
        break;
    }
    map_notices(in, o);
}

/* ---------- balanced line breaking ---------- */
static int word_count(const wchar_t *s, int from, int to) {
    int n = 0, in = 0;
    for (int i = from; i < to; i++) {
        if (s[i] == L' ') in = 0;
        else if (!in) { in = 1; n++; }
    }
    return n;
}

static int seg_w(const wchar_t *s, int from, int to, uh_measure_fn m, void *ctx) {
    return to > from ? m(ctx, s + from, to - from) : 0;
}

int uh_wrap(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx, int *brk, int maxbrk) {
    int len = wlen(s), sp[64], ns = 0;
    int best_ok = -1, best_ok_cost = 0, best_multi = -1, best_multi_cost = 0;
    if (len == 0 || m(ctx, s, len) <= maxw || maxbrk < 1) return 1;
    for (int i = 0; i < len && ns < 64; i++)
        if (s[i] == L' ' && i > 0 && i < len - 1 && s[i - 1] != L' ') sp[ns++] = i;
    if (ns == 0) return 1;                          /* one long word: it overflows */
    /* two lines: the fitting split whose halves are closest in width; the
     * last line keeps at least two words when such a split fits */
    for (int k = 0; k < ns; k++) {
        int w1 = seg_w(s, 0, sp[k], m, ctx), w2 = seg_w(s, sp[k] + 1, len, m, ctx);
        int cost = w1 > w2 ? w1 - w2 : w2 - w1;
        if (w1 > maxw || w2 > maxw) continue;
        if (best_ok < 0 || cost < best_ok_cost) { best_ok = k; best_ok_cost = cost; }
        if (word_count(s, sp[k] + 1, len) >= 2 && (best_multi < 0 || cost < best_multi_cost)) {
            best_multi = k;
            best_multi_cost = cost;
        }
    }
    if (best_multi >= 0 || best_ok >= 0) {
        brk[0] = sp[best_multi >= 0 ? best_multi : best_ok];
        return 2;
    }
    if (maxbrk >= 2 && ns >= 2) {
        /* three lines: the fitting pair of breaks with the most even widths
         * (single word last only when nothing else fits) */
        int bp = -1, bq = -1, bcost = 0, bmulti = 0;
        for (int a = 0; a < ns; a++)
            for (int b = a + 1; b < ns; b++) {
                int w1 = seg_w(s, 0, sp[a], m, ctx), w2 = seg_w(s, sp[a] + 1, sp[b], m, ctx);
                int w3 = seg_w(s, sp[b] + 1, len, m, ctx);
                int hi = w1, lo = w1, multi, cost;
                if (w1 > maxw || w2 > maxw || w3 > maxw) continue;
                if (w2 > hi) hi = w2;
                if (w3 > hi) hi = w3;
                if (w2 < lo) lo = w2;
                if (w3 < lo) lo = w3;
                cost = hi - lo;
                multi = word_count(s, sp[b] + 1, len) >= 2;
                if (bp < 0 || (multi && !bmulti) || (multi == bmulti && cost < bcost)) {
                    bp = a; bq = b; bcost = cost; bmulti = multi;
                }
            }
        if (bp >= 0) {
            brk[0] = sp[bp];
            brk[1] = sp[bq];
            return 3;
        }
    }
    {
        /* nothing fits: the two-line split whose wider line is narrowest */
        int bk = 0, bw = 0;
        for (int k = 0; k < ns; k++) {
            int w1 = seg_w(s, 0, sp[k], m, ctx), w2 = seg_w(s, sp[k] + 1, len, m, ctx);
            int w = w1 > w2 ? w1 : w2;
            if (k == 0 || w < bw) { bk = k; bw = w; }
        }
        brk[0] = sp[bk];
        return 2;
    }
}
