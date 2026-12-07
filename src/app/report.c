/*
 * TurkishDPI - the diagnostic report, pure part (see report.h).
 *
 * Everything printed here is a fixed word, a table name of ours, or a number
 * that was clamped first. No input byte ever reaches the output as text: the
 * anonymity guarantee comes from report_in_t having no free text at all, NOT
 * from report_selfcheck, which is only defence in depth (a heuristic filter,
 * not a parser: it cannot recognise every possible identifier).
 * RULE for every change here: never add a char array or a pointer to
 * report_in_t, and never print a value that did not go through a fixed table,
 * a bucket or a clamp.
 * Standard C only: it is compiled by GCC, clang and MSVC on any platform.
 */
#include <string.h>
#include "report.h"
#include "netkind.h"
#include "diag.h"
#include "learn.h"
#include "presets.h"

/* ---- fixed tables ------------------------------------------------------- */

/* index 0 of every table is "unknown / none": a zeroed field prints that */
static const char *const T_ARCH[]   = { "bilinmiyor", "x64", "x86" };
static const char *const T_STATE[]  = { "diger", "basliyor", "taraniyor", "aktif", "kismen aktif",
                                        "beklemede", "duraklatildi", "hata", "cevrimdisi",
                                        "bu agda kapali" };
static const char *const T_MODE[]   = { "bilinmiyor", "otomatik", "elle" };
static const char *const T_CAPTIVE[] = { "unknown", "open", "portal" };
static const char *const T_CLOCK[]  = { "unknown", "ok", "off" };
static const char *const T_ROOT[]   = { "none", "public", "local_filter", "foreign", "unknown" };
static const char *const T_PROV[REPORT_PROV_COUNT] = {
    "bilinmiyor", "Turk Telekom", "Turkcell Superonline", "Vodafone", "TurkNet", "Kablonet", "diger"
};
static const char *const T_CLASS[]  = { "calisti", "yok", "basarisiz" };
static const char *const T_RESULT[] = { "denenmedi", "ok", "basarisiz" };
static const char *const T_OUTCOME[] = { "yok", "acildi", "asilamaz", "bulunamadi", "iptal" };
static const char *const T_TRI[]    = { "bilinmiyor", "hayir", "evet" };
/* driver error codes that are printed as the number (windivert_error_text
 * in engine_proc.c names these; 0 = none); everything else prints "diger" */
static const long DRIVER_CODES[] = { 0, 2, 5, 50, 87, 126, 193, 577, 654, 1006, 1058, 1060,
                                     1275, 1753, 1920 };

#define NELEM(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* the word at table[v], or "?" outside it */
static const char *pick(const char *const *tab, int n, long v) {
    return v >= 0 && v < n ? tab[v] : "?";
}

static long clampl(long v, long lo, long hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static const char *yes_no(long v) { return v ? "evet" : "hayir"; }

/* REPORT_TRI_*: 0 unknown, 1 no, 2 yes */
static const char *tri(long v) { return v >= 0 && v <= 2 ? T_TRI[v] : "?"; }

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

/* v = seconds + 1; 0 (a zeroed field) = unknown */
static const char *age_bucket(long v) {
    long s = v - 1;
    if (v <= 0) return "bilinmiyor";
    if (s <= 3600) return "son 1 saat";
    if (s <= 86400) return "bugun";
    if (s <= 7L * 86400) return "1-7 gun";
    return "daha eski";
}

static const char *few_bucket(long n) {        /* 0, 1, 2+ */
    if (n <= 0) return "0";
    return n == 1 ? "1" : "2+";
}

int report_rescan_counts(int origin, int continued) {
    if (continued) return 0;
    return origin == REPORT_SCAN_WATCHDOG || origin == REPORT_SCAN_NETWORK || origin == REPORT_SCAN_USER;
}

static const char *rescan_bucket(long n) {
    if (n <= 0) return "0";
    if (n == 1) return "1";
    return n <= 5 ? "2-5" : ">5";
}

static const char *watch_bucket(long m) {
    if (m <= 10) return "<=10";
    return m <= 60 ? "11-60" : ">60";
}

/* engine counters: orders of magnitude in words (rule 7: never 5 digits) */
static const char *traffic_bucket(unsigned long n) {
    if (n == 0) return "0";
    if (n < 100) return "1-99";
    if (n < 1000) return "100-999";
    if (n < 10000) return "1 bin-10 bin";
    if (n < 100000) return "10 bin-100 bin";
    if (n < 1000000) return "100 bin-1 milyon";
    return ">1 milyon";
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

    /* The version and "windows:" lines are the only places with three dotted
     * number groups (selfcheck allows that by their prefixes). A fourth group
     * (a UBR, a 4-part version) makes report_selfcheck fail, and every report
     * would then become the fallback text: do not add one. */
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
    /* report.h: elevated as the shell user itself (not over-the-shoulder) */
    line(b, "oturum kullanıcısıyla aynı hesap", yes_no(in->elevated));

    heading(b, "Durum");
    line(b, "durum", pick(T_STATE, NELEM(T_STATE), in->state));
    line(b, "doğrulanamıyor", tri(in->unverified));
    sb_put(b, "neden kodu: ");
    if (in->reason >= 0 && in->reason <= 63) sb_num(b, in->reason);
    else sb_put(b, "?");
    sb_put(b, "\r\n");
    line(b, "mod", pick(T_MODE, NELEM(T_MODE), in->mode));
    line(b, "duraklatıldı", yes_no(in->paused));
    line(b, "motor çalışıyor", tri(in->engine_running));
    line(b, "filtre açıldı", tri(in->filter_open));
    line(b, "son tarama", age_bucket(in->age_last_scan_s));
    line(b, "son ağ değişikliği", age_bucket(in->age_last_netchange_s));
    line(b, "son 1 saatte yeniden tarama", rescan_bucket(in->rescans_1h));
    line(b, "yine de çalıştır seçildi", tri(in->managed_override));

    heading(b, "Ağ türü");
    line(b, "karar", in->netkind >= NET_UNKNOWN && in->netkind <= NET_MANAGED_PROXY
                         ? netkind_code((netkind_t)in->netkind) : "?");
    sb_put(b, "ipuçları: ");
    put_flags(b, in->hint_bits, HINT_MASK, HINT_NAME, NELEM(HINT_MASK));
    sb_put(b, "\r\n");
    line(b, "giriş sayfası denetimi", pick(T_CAPTIVE, NELEM(T_CAPTIVE), in->captive));
    line(b, "saat denetimi", pick(T_CLOCK, NELEM(T_CLOCK), in->clock));
    line(b, "proxy otomatik algılama", yes_no(in->proxy_autodetect));
    line(b, "proxy betik adresi (pac)", yes_no(in->proxy_pac));
    line(b, "proxy elle ayarlı", yes_no(in->proxy_manual));
    line(b, "proxy bu bilgisayarda", yes_no(in->proxy_local));
    line(b, "proxy çözümlenemedi", yes_no(in->proxy_unknown));
    line(b, "ağ trafik taşıyor", yes_no(in->net_up));
    line(b, "ağ tanı denemesi (aynı sonuç)", few_bucket(in->netkind_runs));
    line(b, "IPv6 bağlantısı", tri(in->ipv6));
    line(b, "bozuk proxy onarıldı", tri(in->proxy_repaired));
    line(b, "başka DPI aracı", few_bucket(clampl(in->rivals, 0, 9)));
    if (in->av_vendor > 0 && in->av_vendor <= netkind_av_count()) {
        const char *v = netkind_av_name(in->av_vendor - 1);
        line(b, "güvenlik yazılımı", v ? v : "?");
    } else {
        line(b, "güvenlik yazılımı", in->av_vendor == 0 ? "yok" : "?");
    }
    line(b, "sağlayıcı", pick(T_PROV, NELEM(T_PROV), in->provider));

    heading(b, "Kontrol siteleri");
    n = (int)clampl(in->nsites, 0, REPORT_MAX_CTL);
    line_n(b, "site sayısı", n);
    for (i = 0; i < n; i++) {
        const report_site_t *s = &in->site[i];
        key_n(b, "site", i + 1);
        if (!s->seen) {
            sb_put(b, "bilinmiyor\r\n");
            continue;
        }
        sb_put(b, "https=");
        sb_put(b, s->https >= DIAG_HTTPS_OK && s->https <= DIAG_HTTPS_OTHER
                      ? diag_https_code((diag_https_t)s->https) : "?");
        sb_put(b, " root=");
        sb_put(b, pick(T_ROOT, NELEM(T_ROOT), s->root));
        sb_put(b, " dns=");
        sb_put(b, yes_no(s->dns_poison));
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
    line(b, "hibrit DNS", yes_no(in->dns_hybrid));
    sb_put(b, "temiz çözücü: ");
    if (in->dns_resolver == 0) sb_put(b, "yok");
    else if (in->dns_resolver >= 1 && in->dns_resolver <= DNS_SERVER_COUNT) sb_num(b, in->dns_resolver - 1);
    else sb_put(b, "?");
    sb_put(b, "\r\n");
    line(b, "öğrenilen engel adresi sayısı", count_bucket(in->dns_block_count));
    line(b, "sistem çözücüsü sahte yanıt verdi", tri(in->dns_forged));
    line(b, "temiz UDP çözücü doğru yanıt verdi", tri(in->udp_clean_ok));
    line(b, "şifreli DNS (DoH) çalıştı", tri(in->doh_ok));

    heading(b, "Yöntemler");
    sb_put(b, "çalışan yöntem: ");
    if (in->active_method == 0) sb_put(b, "yok");
    else if (in->active_method >= 1 && in->active_method <= PRESET_COUNT &&
             in->active_method <= LEARN_MAX_PRESETS) sb_num(b, in->active_method - 1);
    else sb_put(b, "?");
    sb_put(b, "\r\n");
    line(b, "hızlı başlangıç", yes_no(in->fast_start));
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
    if (!in->has_last_test || in->last_diag == -1) {
        line(b, "tanı", "yok");
        line(b, "https", "yok");
        line(b, "sonuç", "yok");
    } else {
        line(b, "tanı", in->last_diag >= DIAG_OK && in->last_diag <= DIAG_CERT
                             ? diag_code((diag_t)in->last_diag) : "?");
        line(b, "https", in->last_https >= DIAG_HTTPS_OK && in->last_https <= DIAG_HTTPS_OTHER
                             ? diag_https_code((diag_https_t)in->last_https) : "?");
        line(b, "sonuç", pick(T_OUTCOME, NELEM(T_OUTCOME), in->last_outcome));
    }

    heading(b, "Motor");
    sb_put(b, "sürücü hata kodu: ");
    {
        int k, known = 0;
        for (k = 0; k < NELEM(DRIVER_CODES); k++)
            if (in->driver_error == DRIVER_CODES[k]) known = 1;
        if (known) sb_num(b, in->driver_error);
        else sb_put(b, "diger");
    }
    sb_put(b, "\r\n");
    line(b, "engelleyici uzaklığı", hops_bucket(in->reset_hops));
    line(b, "sunucu biliniyor", yes_no(in->server_known));
    line(b, "gecikme (motorlu)", speed_bucket(in->lat_with_ms));
    line(b, "gecikme (motorsuz)", speed_bucket(in->lat_without_ms));

    heading(b, "Sayaçlar");
    line(b, "paket", in->counters_known ? traffic_bucket(in->cnt_packets) : "bilinmiyor");
    line(b, "https", in->counters_known ? traffic_bucket(in->cnt_https) : "bilinmiyor");
    line(b, "http", in->counters_known ? traffic_bucket(in->cnt_http) : "bilinmiyor");
    line(b, "dns", in->counters_known ? traffic_bucket(in->cnt_dns) : "bilinmiyor");

    heading(b, "Ayarlar");
    line(b, "ödeme koruması", yes_no(in->payment_protection));
    line(b, "Windows ile başlat", yes_no(in->autostart));
    line(b, "otomatik güncelleme", yes_no(in->auto_update));
    line(b, "izleme aralığı (dk)", in->watchdog_min <= 0 ? "bilinmiyor"
                                   : watch_bucket(clampl(in->watchdog_min, 1, 240)));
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
    case ' ': case '.': case '_': case '+': case '<': case '>': case '(': case ')':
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

/* groups of digits joined by single dots, no spaces: 1 when there are at least k */
static int has_dotted(const char *s, size_t n, int k) {
    for (size_t i = 0; i < n; i++) {
        size_t j = i;
        int groups = 0;
        if (!is_digit((unsigned char)s[i]) || (i > 0 && is_digit((unsigned char)s[i - 1]))) continue;
        for (;;) {
            if (j >= n || !is_digit((unsigned char)s[j])) break;
            while (j < n && is_digit((unsigned char)s[j])) j++;
            groups++;
            if (groups >= k) return 1;
            if (j + 1 < n && s[j] == '.') j++; else break;
        }
    }
    return 0;
}

/* four or more numbers joined by '.', ',' or '-', spaces allowed around the
 * separator ("1 . 2 . 3 . 4", "1,2,3,4", "1-2-3-4"); two groups ("100-300") are fine */
static int has_number_chain(const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        size_t j = i;
        int groups = 0;
        if (!is_digit((unsigned char)s[i]) || (i > 0 && is_digit((unsigned char)s[i - 1]))) continue;
        for (;;) {
            size_t q;
            while (j < n && is_digit((unsigned char)s[j])) j++;
            groups++;
            if (groups >= 4) return 1;
            q = j;
            while (q < n && s[q] == ' ') q++;
            if (q >= n || (s[q] != '.' && s[q] != ',' && s[q] != '-')) break;
            q++;
            while (q < n && s[q] == ' ') q++;
            if (q >= n || !is_digit((unsigned char)s[q])) break;
            j = q;
        }
    }
    return 0;
}

/* letter-or-digit, '.', letter: a host name (example.com). A final dot
 * ("yoktur.") and digit '.' digit (versions) pass. */
static int has_domain(const char *s, size_t n) {
    for (size_t i = 1; i + 1 < n; i++) {
        unsigned char a = (unsigned char)s[i - 1], c = (unsigned char)s[i + 1];
        if (s[i] != '.') continue;
        if ((is_digit(a) || is_alpha(a) || a >= 0x80) && (is_alpha(c) || c >= 0x80)) return 1;
    }
    return 0;
}

/* MAC address or IPv6 fragment: a run of hex digits, ':' and '-' with two or
 * more separators whose groups have at most 4 characters (aa:bb:cc, aa-bb-cc,
 * aa:bb-cc:dd, fe80::1, ::1, 12:30:45) */
static int has_mac_or_v6(const char *s, size_t n) {
    size_t i = 0;
    while (i < n) {
        size_t j = i, k;
        int seps = 0, hexn = 0, ok = 1;
        size_t g = 0;
        if (!is_hex((unsigned char)s[i]) && s[i] != ':' && s[i] != '-') { i++; continue; }
        while (j < n && (is_hex((unsigned char)s[j]) || s[j] == ':' || s[j] == '-')) j++;
        for (k = i; k < j; k++) {
            if (s[k] == ':' || s[k] == '-') {
                seps++;
                g = 0;
            } else {
                hexn++;
                if (++g > 4) ok = 0;
            }
        }
        if (seps >= 2 && hexn >= 1 && ok) return 1;
        i = j;
    }
    return 0;
}

static int is_upper(int c) { return c >= 'A' && c <= 'Z'; }

/* long hex tokens (hardware ids, hashes) and computer-name-like tokens */
static int has_odd_token(const char *s, size_t n) {
    size_t i = 0;
    while (i < n) {
        size_t j = i, len;
        int allhex = 1, letter = 0, digit = 0, hyphen = -1;
        if (!is_digit((unsigned char)s[i]) && !is_alpha((unsigned char)s[i])) { i++; continue; }
        /* token: letters, digits and hyphens */
        while (j < n && (is_digit((unsigned char)s[j]) || is_alpha((unsigned char)s[j]) || s[j] == '-')) j++;
        len = j - i;
        {
            /* the alnum run alone decides the hex rules */
            size_t a = i, e;
            for (e = i; e < j && s[e] != '-'; e++) ;
            for (; a < j;) {
                size_t r = a;
                allhex = 1; letter = 0; digit = 0;
                while (r < j && s[r] != '-') {
                    unsigned char c = (unsigned char)s[r];
                    if (!is_hex(c)) allhex = 0;
                    if (is_alpha(c)) letter = 1;
                    if (is_digit(c)) digit = 1;
                    r++;
                }
                if (allhex && r - a >= 8 && letter) return 1;
                if (allhex && r - a >= 12) return 1;
                (void)digit;
                a = r + 1;
            }
            (void)e;
        }
        /* UPPERCASE-LETTERS - alnum with a digit, 10+ characters (DESKTOP-AB12CD3) */
        if (len >= 10) {
            size_t k = i;
            int dg = 0;
            while (k < j && is_upper((unsigned char)s[k])) k++;
            if (k - i >= 2 && k < j && s[k] == '-') {
                hyphen = (int)(k - i);
                for (k++; k < j; k++) if (is_digit((unsigned char)s[k])) dg = 1;
                if (dg && hyphen > 0) return 1;
            }
        }
        i = j;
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
        {
            const char *ls = text + start;
            size_t ln = end - start;
            int numbers_ok = (ln >= 9 && memcmp(ls, "program: ", 9) == 0) ||
                             (ln >= 9 && memcmp(ls, "windows: ", 9) == 0) ||
                             (ln >= 11 && memcmp(ls, "TurkishDPI ", 11) == 0);
            int lim = (ln >= 9 && memcmp(ls, "windows: ", 9) == 0) ? 5 : 4;
            if (has_url_sep(ls, ln)) rc = 4;
            else if (has_dotted(ls, ln, 4) || has_number_chain(ls, ln) ||
                     (!numbers_ok && has_dotted(ls, ln, 3))) rc = 5;
            else if (has_mac_or_v6(ls, ln)) rc = 6;
            else if (digit_run_max(ls, ln) > lim) rc = 7;
            else if (has_domain(ls, ln)) rc = 10;
            else if (has_odd_token(ls, ln)) rc = 11;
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
