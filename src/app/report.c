/*
 * TurkishDPI - the diagnostic report, pure part (see report.h).
 *
 * Everything printed here is a fixed word, a table name of ours, or a number
 * that was clamped first. No input byte ever reaches the output as text.
 * Standard C only: it is compiled by GCC, clang and MSVC on any platform.
 */
#include <string.h>
#include "report.h"
#include "netkind.h"
#include "diag.h"
#include "learn.h"
#include "presets.h"

/* ---- fixed tables ------------------------------------------------------- */

static const char *const T_ARCH[]   = { "x64", "x86" };
static const char *const T_STATE[]  = { "diger", "basliyor", "taraniyor", "aktif", "kismen aktif",
                                        "beklemede", "duraklatildi", "hata", "cevrimdisi",
                                        "bu agda calismiyor" };
static const char *const T_MODE[]   = { "otomatik", "elle" };
static const char *const T_CAPTIVE[] = { "unknown", "open", "portal" };
static const char *const T_CLOCK[]  = { "unknown", "ok", "off" };
static const char *const T_ROOT[]   = { "none", "public", "local_filter", "foreign", "unknown" };
static const char *const T_PROV[REPORT_PROV_COUNT] = {
    "bilinmiyor", "Turk Telekom", "Turkcell Superonline", "Vodafone", "TurkNet", "Kablonet", "diger"
};
static const char *const T_CLASS[]  = { "calisti", "yok", "basarisiz" };
static const char *const T_RESULT[] = { "denenmedi", "ok", "basarisiz" };
static const char *const T_OUTCOME[] = { "yok", "acildi", "asilamaz", "bulunamadi", "iptal" };
/* Same order as DNS_SERVERS in presets.h (checked below). */
static const char *const T_DNS[]    = { "yandex", "yandex2", "adguard", "adguard2", "opendns",
                                        "opendns_443" };

typedef char dns_table_matches_presets[
    (sizeof(T_DNS) / sizeof(T_DNS[0]) == (size_t)DNS_SERVER_COUNT) ? 1 : -1];

#define NELEM(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* the word at table[v], or "?" outside it */
static const char *pick(const char *const *tab, int n, long v) {
    return v >= 0 && v < n ? tab[v] : "?";
}

static long clampl(long v, long lo, long hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static const char *yn(long v) { return v ? "evet" : "hayir"; }

/* ---- buckets ------------------------------------------------------------ */

static const char *count_bucket(long n) {
    if (n < 0) return "?";
    if (n == 0) return "0";
    if (n == 1) return "1";
    if (n <= 5) return "2-5";
    if (n <= 20) return "6-20";
    return ">20";
}

static const char *speed_bucket(long ms) {
    if (ms <= 0) return "bilinmiyor";
    if (ms < 100) return "<100";
    if (ms < 300) return "100-300";
    if (ms < 1000) return "300-1000";
    return ">1000";
}

static const char *age_bucket(long s) {
    if (s < 0) return "bilinmiyor";
    if (s <= 3600) return "son 1 saat";
    if (s <= 86400) return "bugun";
    if (s <= 7L * 86400) return "1-7 gun";
    return "daha eski";
}

static const char *hops_bucket(long h) {
    if (h <= 0) return "bilinmiyor";
    if (h <= 3) return "yakin";
    if (h <= 8) return "orta";
    return "uzak";
}

/* ---- output buffer ------------------------------------------------------ */

typedef struct {
    char *p;
    size_t cap, n;
    int over;
} sb_t;

static void sb_put(sb_t *b, const char *s) {
    while (*s) {
        if (b->n + 1 >= b->cap) { b->over = 1; return; }
        b->p[b->n++] = *s++;
    }
    b->p[b->n] = 0;
}

/* v >= 0 */
static void sb_num(sb_t *b, long v) {
    char t[24];
    int k = 0;
    if (v < 0) v = 0;
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v && k < 20);
    while (k) {
        char c[2];
        c[0] = t[--k]; c[1] = 0;
        sb_put(b, c);
    }
}

static void line(sb_t *b, const char *key, const char *val) {
    sb_put(b, key);
    sb_put(b, ": ");
    sb_put(b, val);
    sb_put(b, "\r\n");
}

static void line_n(sb_t *b, const char *key, long v) {
    sb_put(b, key);
    sb_put(b, ": ");
    sb_num(b, v);
    sb_put(b, "\r\n");
}

static void heading(sb_t *b, const char *name) {
    sb_put(b, "\r\n== ");
    sb_put(b, name);
    sb_put(b, " ==\r\n");
}

/* "<word> <n>: " */
static void key_n(sb_t *b, const char *word, long n) {
    sb_put(b, word);
    sb_put(b, " ");
    sb_num(b, n);
    sb_put(b, ": ");
}

/* ---- the report --------------------------------------------------------- */

static void put_version(sb_t *b, const report_in_t *in) {
    sb_num(b, clampl(in->ver_major, 0, 99));
    sb_put(b, ".");
    sb_num(b, clampl(in->ver_minor, 0, 99));
    sb_put(b, ".");
    sb_num(b, clampl(in->ver_patch, 0, 99));
}

/* comma-joined words of the set bits, "-" when none */
static void put_flags(sb_t *b, unsigned bits, const unsigned *mask, const char *const *name, int n) {
    int first = 1;
    for (int i = 0; i < n; i++) {
        if (!(bits & mask[i])) continue;
        if (!first) sb_put(b, ",");
        sb_put(b, name[i]);
        first = 0;
    }
    if (first) sb_put(b, "-");
}

static const unsigned CERT_MASK[] = {
    DIAG_CERT_REV_FAILED, DIAG_CERT_INVALID, DIAG_CERT_REVOKED, DIAG_CERT_UNKNOWN_CA,
    DIAG_CERT_NAME, DIAG_CERT_DATE, DIAG_CERT_USAGE
};
static const char *const CERT_NAME[] = {
    "rev_failed", "invalid", "revoked", "unknown_ca", "name", "date", "usage"
};
static const unsigned HINT_MASK[] = { NK_HINT_CERT_ODD, NK_HINT_PROXY_UNPROVEN, NK_HINT_PROXY_UNPARSED };
static const char *const HINT_NAME[] = { "cert_odd", "proxy_unproven", "proxy_unparsed" };

static void build_body(sb_t *b, const report_in_t *in) {
    int i, n;

    sb_put(b, "TurkishDPI tanı raporu ");
    put_version(b, in);
    sb_put(b, "\r\n");
    sb_put(b, "Bu raporda adres, site adı ya da kişisel bilgi yoktur.\r\n");

    heading(b, "Sistem");
    sb_put(b, "program: ");
    put_version(b, in);
    sb_put(b, " ");
    sb_put(b, pick(T_ARCH, NELEM(T_ARCH), in->arch));
    sb_put(b, "\r\n");
    sb_put(b, "windows: ");
    sb_num(b, clampl(in->win_major, 0, 99));
    sb_put(b, ".");
    sb_num(b, clampl(in->win_minor, 0, 99));
    sb_put(b, ".");
    sb_num(b, clampl(in->win_build, 0, 99999));
    sb_put(b, "\r\n");
    line(b, "yönetici olarak çalışıyor", yn(in->elevated));

    heading(b, "Durum");
    line(b, "durum", pick(T_STATE, NELEM(T_STATE), in->state));
    sb_put(b, "neden kodu: ");
    if (in->reason >= 0 && in->reason <= 63) sb_num(b, in->reason);
    else sb_put(b, "?");
    sb_put(b, "\r\n");
    line(b, "mod", pick(T_MODE, NELEM(T_MODE), in->mode));
    line(b, "duraklatıldı", yn(in->paused));
    line(b, "son tarama", age_bucket(in->age_last_scan_s));
    line(b, "son ağ değişikliği", age_bucket(in->age_last_netchange_s));

    heading(b, "Ağ türü");
    line(b, "karar", in->netkind >= NET_UNKNOWN && in->netkind <= NET_MANAGED_PROXY
                         ? netkind_code((netkind_t)in->netkind) : "?");
    sb_put(b, "ipuçları: ");
    put_flags(b, in->hint_bits, HINT_MASK, HINT_NAME, NELEM(HINT_MASK));
    sb_put(b, "\r\n");
    line(b, "giriş sayfası denetimi", pick(T_CAPTIVE, NELEM(T_CAPTIVE), in->captive));
    line(b, "saat denetimi", pick(T_CLOCK, NELEM(T_CLOCK), in->clock));
    line(b, "proxy otomatik algılama", yn(in->proxy_autodetect));
    line(b, "proxy betik adresi (pac)", yn(in->proxy_pac));
    line(b, "proxy elle ayarlı", yn(in->proxy_manual));
    line(b, "proxy bu bilgisayarda", yn(in->proxy_local));
    line(b, "proxy çözümlenemedi", yn(in->proxy_unknown));
    line(b, "ağ trafik taşıyor", yn(in->net_up));
    if (in->av_vendor >= 0 && in->av_vendor < netkind_av_count()) {
        const char *v = netkind_av_name(in->av_vendor);
        line(b, "güvenlik yazılımı", v ? v : "?");
    } else {
        line(b, "güvenlik yazılımı", in->av_vendor == -1 ? "yok" : "?");
    }
    line(b, "sağlayıcı", pick(T_PROV, NELEM(T_PROV), in->provider));

    heading(b, "Kontrol siteleri");
    n = (int)clampl(in->nsites, 0, REPORT_MAX_CTL);
    line_n(b, "site sayısı", n);
    for (i = 0; i < n; i++) {
        const report_site_t *s = &in->site[i];
        key_n(b, "site", i + 1);
        sb_put(b, "https=");
        sb_put(b, s->https >= DIAG_HTTPS_OK && s->https <= DIAG_HTTPS_OTHER
                      ? diag_https_code((diag_https_t)s->https) : "?");
        sb_put(b, " root=");
        sb_put(b, pick(T_ROOT, NELEM(T_ROOT), s->root));
        sb_put(b, " dns=");
        sb_put(b, yn(s->dns_poison));
        sb_put(b, " grup=");
        if (s->issuer_group == 0) sb_put(b, "-");
        else if (s->issuer_group > 0 && s->issuer_group <= REPORT_MAX_CTL) sb_num(b, s->issuer_group);
        else sb_put(b, "?");
        sb_put(b, "\r\n");
        if (s->cert_flags & DIAG_CERT_ANY) {      /* its own line: all seven would not fit in 78 */
            key_n(b, "site", i + 1);
            sb_put(b, "sertifika=");
            put_flags(b, s->cert_flags, CERT_MASK, CERT_NAME, NELEM(CERT_MASK));
            sb_put(b, "\r\n");
        }
    }

    heading(b, "DNS");
    line(b, "hibrit DNS", yn(in->dns_hybrid));
    line(b, "temiz çözücü", in->dns_resolver == -1 ? "yok"
                                                  : pick(T_DNS, NELEM(T_DNS), in->dns_resolver));
    line_n(b, "öğrenilen engel adresi sayısı", clampl(in->dns_block_count, 0, 99));
    line(b, "sistem çözücüsü sahte yanıt verdi",
         in->dns_forged == REPORT_TRI_UNKNOWN ? "bilinmiyor"
         : in->dns_forged == REPORT_TRI_NO ? "hayir"
         : in->dns_forged == REPORT_TRI_YES ? "evet" : "?");

    heading(b, "Yöntemler");
    sb_put(b, "çalışan yöntem: ");
    if (in->active_method == -1) sb_put(b, "yok");
    else if (in->active_method >= 0 && in->active_method < PRESET_COUNT &&
             in->active_method < LEARN_MAX_PRESETS) sb_num(b, in->active_method);
    else sb_put(b, "?");
    sb_put(b, "\r\n");
    line(b, "hızlı başlangıç", yn(in->fast_start));
    n = (int)clampl(in->nmethods, 0, REPORT_MAX_METHODS);
    for (i = 0; i < n; i++) {
        const report_method_t *m = &in->method[i];
        if (m->index >= 0 && m->index < PRESET_COUNT && m->index < LEARN_MAX_PRESETS)
            key_n(b, "yöntem", m->index);
        else
            sb_put(b, "yöntem ?: ");
        sb_put(b, pick(T_CLASS, NELEM(T_CLASS), m->cls));
        sb_put(b, " deneme=");
        sb_put(b, count_bucket(m->trials));
        sb_put(b, " basari=");
        sb_put(b, count_bucket(m->ok));
        sb_put(b, " hiz=");
        sb_put(b, speed_bucket(m->ms));
        sb_put(b, "\r\n");
    }

    heading(b, "Yerleşik hedefler");
    n = (int)clampl(in->ntargets, 0, REPORT_MAX_TARGETS);
    for (i = 0; i < n; i++) {
        key_n(b, "hedef", i + 1);
        sb_put(b, pick(T_RESULT, NELEM(T_RESULT), in->target[i].result));
        sb_put(b, " hiz=");
        sb_put(b, speed_bucket(in->target[i].ms));
        sb_put(b, "\r\n");
    }
    {
        long us = clampl(in->user_sites, 0, REPORT_MAX_USER_SITES);
        long uo = clampl(in->user_sites_open, 0, us);
        sb_put(b, "kullanıcı siteleri: sayi=");
        sb_num(b, us);
        sb_put(b, " acik=");
        sb_num(b, uo);
        sb_put(b, "\r\n");
    }

    heading(b, "Son site testi");
    line(b, "tanı", in->last_diag == -1 ? "yok"
                   : in->last_diag >= DIAG_OK && in->last_diag <= DIAG_CERT
                         ? diag_code((diag_t)in->last_diag) : "?");
    line(b, "https", in->last_https >= DIAG_HTTPS_OK && in->last_https <= DIAG_HTTPS_OTHER
                         ? diag_https_code((diag_https_t)in->last_https) : "?");
    line(b, "sonuç", pick(T_OUTCOME, NELEM(T_OUTCOME), in->last_outcome));

    heading(b, "Motor");
    sb_put(b, "sürücü hata kodu: ");
    if (in->driver_error < 0) sb_put(b, "?");
    else if (in->driver_error > 9999) sb_put(b, "9999+");
    else sb_num(b, in->driver_error);
    sb_put(b, "\r\n");
    line(b, "engelleyici uzaklığı", hops_bucket(in->reset_hops));
    line(b, "sunucu biliniyor", yn(in->server_known));
    line(b, "gecikme (motorlu)", speed_bucket(in->lat_with_ms));
    line(b, "gecikme (motorsuz)", speed_bucket(in->lat_without_ms));

    heading(b, "Ayarlar");
    line(b, "ödeme koruması", yn(in->payment_protection));
    line(b, "Windows ile başlat", yn(in->autostart));
    line(b, "otomatik güncelleme", yn(in->auto_update));
    line_n(b, "izleme aralığı (dk)", clampl(in->watchdog_min, 1, 240));
}

/* ---- the anonymity check ------------------------------------------------ */

static int is_digit(int c) { return c >= '0' && c <= '9'; }
static int is_hex(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
static int is_alpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

/* the twelve Turkish letters (UTF-8): c c, g, i (dotless), o, s, u, both cases */
static int turkish_len(const unsigned char *s, size_t n) {
    static const unsigned char L[][2] = {
        {0xC3, 0xA7}, {0xC4, 0x9F}, {0xC4, 0xB1}, {0xC3, 0xB6}, {0xC5, 0x9F}, {0xC3, 0xBC},
        {0xC3, 0x87}, {0xC4, 0x9E}, {0xC4, 0xB0}, {0xC3, 0x96}, {0xC5, 0x9E}, {0xC3, 0x9C}
    };
    if (n < 2) return 0;
    for (size_t k = 0; k < sizeof(L) / sizeof(L[0]); k++)
        if (s[0] == L[k][0] && s[1] == L[k][1]) return 2;
    return 0;
}

static int byte_allowed(int c) {
    if (is_digit(c) || is_alpha(c)) return 1;
    switch (c) {
    case ' ': case '.': case '_': case '+': case '/': case '<': case '>': case '(': case ')':
    case '=': case ',': case ':': case '%': case '?': case '-':
        return 1;
    }
    return 0;
}

static int has_url_sep(const char *s, size_t n) {
    for (size_t i = 0; i + 2 < n; i++)
        if (s[i] == ':' && s[i + 1] == '/' && s[i + 2] == '/') return 1;
    return 0;
}

/* four numbers joined by dots */
static int has_ipv4(const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        size_t j = i;
        int groups = 0;
        if (!is_digit((unsigned char)s[i]) || (i > 0 && is_digit((unsigned char)s[i - 1]))) continue;
        for (;;) {
            if (j >= n || !is_digit((unsigned char)s[j])) break;
            while (j < n && is_digit((unsigned char)s[j])) j++;
            groups++;
            if (groups == 4) return 1;
            if (j + 1 < n && s[j] == '.') j++; else break;
        }
    }
    return 0;
}

/* MAC (xx:xx:xx.. / xx-xx-xx) or IPv6 fragment (2+ colons in a hex run) */
static int has_mac_or_v6(const char *s, size_t n) {
    size_t i;
    /* runs of hex digits and colons with two or more colons */
    for (i = 0; i < n;) {
        size_t j = i;
        int colons = 0, hexn = 0;
        if (!is_hex((unsigned char)s[i]) && s[i] != ':') { i++; continue; }
        while (j < n && (is_hex((unsigned char)s[j]) || s[j] == ':')) {
            if (s[j] == ':') colons++; else hexn++;
            j++;
        }
        if (colons >= 2 && hexn >= 1) {
            /* every group between colons at most 4 hex digits */
            size_t k = i;
            int ok = 1;
            while (k < j) {
                size_t g = 0;
                while (k < j && s[k] != ':') { g++; k++; }
                if (g > 4) ok = 0;
                if (k < j) k++;
            }
            if (ok) return 1;
        }
        i = j;
    }
    /* hex pair, '-', hex pair, '-', hex pair */
    for (i = 0; i + 8 <= n; i++) {
        const unsigned char *p = (const unsigned char *)s + i;
        if (i > 0 && is_hex((unsigned char)s[i - 1])) continue;
        if (is_hex(p[0]) && is_hex(p[1]) && p[2] == '-' && is_hex(p[3]) && is_hex(p[4]) &&
            p[5] == '-' && is_hex(p[6]) && is_hex(p[7]) &&
            !(i + 8 < n && is_hex((unsigned char)s[i + 8])))
            return 1;
    }
    return 0;
}

static int digit_run_max(const char *s, size_t n) {
    int best = 0, cur = 0;
    for (size_t i = 0; i < n; i++) {
        if (is_digit((unsigned char)s[i])) { if (++cur > best) best = cur; }
        else cur = 0;
    }
    return best;
}

int report_selfcheck(const char *text) {
    const unsigned char *t = (const unsigned char *)text;
    size_t pos = 0;
    if (!text) return 1;
    while (t[pos]) {
        size_t start = pos, end, i;
        int rc;
        /* find the end of the line, checking bytes on the way */
        for (i = pos; t[i]; i++) {
            if (t[i] == '\r') {
                if (t[i + 1] != '\n') return 8;
                break;
            }
            if (t[i] == '\n') return 8;
            if (t[i] < 0x20 || t[i] == 0x7F) return 8;
        }
        end = i;
        for (i = start; i < end;) {
            int c = t[i];
            if (c == '\\' || c == '@') return 3;
            if (c >= 0x80) {
                int k = turkish_len(t + i, end - i);
                if (!k) return 2;
                i += (size_t)k;
                continue;
            }
            if (!byte_allowed(c)) return 2;
            i++;
        }
        if (end - start > REPORT_LINE_MAX) return 9;
        rc = 0;
        if (has_url_sep(text + start, end - start)) rc = 4;
        else if (has_ipv4(text + start, end - start)) rc = 5;
        else if (has_mac_or_v6(text + start, end - start)) rc = 6;
        else {
            int lim = 4;
            if (end - start >= 9 && memcmp(text + start, "windows: ", 9) == 0) lim = 5;
            if (digit_run_max(text + start, end - start) > lim) rc = 7;
        }
        if (rc) return rc;
        pos = end;
        if (t[pos] == '\r') pos += 2;
    }
    return 0;
}

/* ---- report_build ------------------------------------------------------- */

static void build_fallback(sb_t *b, const report_in_t *in) {
    sb_put(b, "TurkishDPI tanı raporu ");
    put_version(b, in);
    sb_put(b, "\r\nrapor üretilemedi\r\n");
}

int report_build(const report_in_t *in, char *out, size_t cap) {
    static const char CUT[] = "(rapor burada kesildi)\r\n";
    char full[REPORT_MAX];
    sb_t b;
    size_t len, keep;

    if (!in || !out || cap == 0) return -1;
    b.p = full; b.cap = sizeof(full); b.n = 0; b.over = 0; full[0] = 0;
    build_body(&b, in);
    if (b.over || report_selfcheck(full) != 0) {
        b.n = 0; b.over = 0; full[0] = 0;
        build_fallback(&b, in);
    }
    len = b.n;
    if (len + 1 <= cap) {
        memcpy(out, full, len + 1);
        return (int)len;
    }
    /* too small: whole lines that leave room for the "cut" line */
    if (cap < sizeof(CUT)) {
        out[0] = 0;
        return 0;
    }
    keep = 0;
    {
        size_t room = cap - sizeof(CUT);   /* bytes left for whole lines */
        size_t p;
        for (p = 1; p < len; p++)
            if (full[p - 1] == 0x0D && full[p] == 0x0A && p + 1 <= room) keep = p + 1;
    }
    memcpy(out, full, keep);
    memcpy(out + keep, CUT, sizeof(CUT));
    return (int)(keep + sizeof(CUT) - 1);
}
