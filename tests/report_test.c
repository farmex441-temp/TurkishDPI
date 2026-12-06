/* Tests the diagnostic report builder and its anonymity check (src/app/report.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "report.h"
#include "netkind.h"
#include "diag.h"
#include "learn.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- fixed-seed generator (no time(), no rand()) ---- */
static unsigned long long rs = 0x9E3779B97F4A7C15ULL;
static unsigned long long rnd(void) {
    rs ^= rs << 13;
    rs ^= rs >> 7;
    rs ^= rs << 17;
    return rs;
}

/* one realistic, fully filled input */
static void fill_realistic(report_in_t *in) {
    memset(in, 0, sizeof(*in));
    in->ver_major = 2; in->ver_minor = 2; in->ver_patch = 0;
    in->arch = REPORT_ARCH_X64;
    in->win_major = 10; in->win_minor = 0; in->win_build = 26100;
    in->elevated = 1;
    in->state = REPORT_STATE_ACTIVE;
    in->reason = 12;
    in->mode = REPORT_MODE_AUTO;
    in->paused = 0;
    in->netkind = NET_OPEN;
    in->hint_bits = NK_HINT_CERT_ODD | NK_HINT_PROXY_UNPARSED;
    in->captive = NK_CAPTIVE_OPEN;
    in->clock = NK_CLOCK_OK;
    in->proxy_autodetect = 1;
    in->net_up = 1;
    in->nsites = 3;
    in->site[0].https = DIAG_HTTPS_OK;      in->site[0].root = NK_ROOT_PUBLIC;  in->site[0].issuer_group = 1;
    in->site[1].https = DIAG_HTTPS_CERT;    in->site[1].root = NK_ROOT_FOREIGN; in->site[1].issuer_group = 2;
    in->site[1].cert_flags = DIAG_CERT_UNKNOWN_CA | DIAG_CERT_NAME;
    in->site[2].https = DIAG_HTTPS_RESET;   in->site[2].root = NK_ROOT_NONE;
    in->site[2].dns_poison = 1;
    in->av_vendor = 0;                      /* "kaspersky" */
    in->provider = REPORT_PROV_TURK_TELEKOM;
    in->dns_hybrid = 1;
    in->dns_resolver = 4;
    in->dns_block_count = 3;
    in->dns_forged = REPORT_TRI_YES;
    in->active_method = 0;
    in->fast_start = 1;
    in->nmethods = 3;
    in->method[0].index = 0; in->method[0].cls = LEARN_CLASS_WORKED; in->method[0].trials = 12; in->method[0].ok = 11; in->method[0].ms = 150;
    in->method[1].index = 1; in->method[1].cls = LEARN_CLASS_FAILED; in->method[1].trials = 3;  in->method[1].ok = 0;  in->method[1].ms = 0;
    in->method[2].index = 4; in->method[2].cls = LEARN_CLASS_NONE;   in->method[2].trials = 1;  in->method[2].ok = 1;  in->method[2].ms = 640;
    in->ntargets = 3;
    in->target[0].result = REPORT_RES_OK;   in->target[0].ms = 140;
    in->target[1].result = REPORT_RES_FAIL; in->target[1].ms = 0;
    in->target[2].result = REPORT_RES_NOT_TRIED;
    in->user_sites = 4; in->user_sites_open = 3;
    in->last_diag = DIAG_DNS_POISON; in->last_https = DIAG_HTTPS_NAME; in->last_outcome = REPORT_OUT_OPENED;
    in->driver_error = 0;
    in->reset_hops = 5;
    in->server_known = 1;
    in->lat_with_ms = 160; in->lat_without_ms = 95;
    in->payment_protection = 1; in->autostart = 1; in->auto_update = 1;
    in->watchdog_min = 10;
    in->age_last_scan_s = 7200;
    in->age_last_netchange_s = 120;
}

static const char GOLDEN[] =
    "TurkishDPI tan\xC4\xB1 raporu 2.2.0\r\n"
    "Bu raporda adres, site ad\xC4\xB1 ya da ki\xC5\x9Fisel bilgi yoktur.\r\n"
    "\r\n"
    "== Sistem ==\r\n"
    "program: 2.2.0 x64\r\n"
    "windows: 10.0.26100\r\n"
    "y\xC3\xB6netici olarak \xC3\xA7""al\xC4\xB1\xC5\x9F\xC4\xB1yor: evet\r\n"
    "\r\n"
    "== Durum ==\r\n"
    "durum: aktif\r\n"
    "neden kodu: 12\r\n"
    "mod: otomatik\r\n"
    "duraklat\xC4\xB1ld\xC4\xB1: hayir\r\n"
    "son tarama: bugun\r\n"
    "son a\xC4\x9F de\xC4\x9Fi\xC5\x9Fikli\xC4\x9Fi: son 1 saat\r\n"
    "\r\n"
    "== A\xC4\x9F t\xC3\xBCr\xC3\xBC ==\r\n"
    "karar: open\r\n"
    "ipu\xC3\xA7lar\xC4\xB1: cert_odd,proxy_unparsed\r\n"
    "giri\xC5\x9F sayfas\xC4\xB1 denetimi: open\r\n"
    "saat denetimi: ok\r\n"
    "proxy otomatik alg\xC4\xB1lama: evet\r\n"
    "proxy betik adresi (pac): hayir\r\n"
    "proxy elle ayarl\xC4\xB1: hayir\r\n"
    "proxy bu bilgisayarda: hayir\r\n"
    "proxy \xC3\xA7\xC3\xB6z\xC3\xBCmlenemedi: hayir\r\n"
    "a\xC4\x9F trafik ta\xC5\x9F\xC4\xB1yor: evet\r\n"
    "g\xC3\xBCvenlik yaz\xC4\xB1l\xC4\xB1m\xC4\xB1: kaspersky\r\n"
    "sa\xC4\x9Flay\xC4\xB1""c\xC4\xB1: Turk Telekom\r\n"
    "\r\n"
    "== Kontrol siteleri ==\r\n"
    "site say\xC4\xB1s\xC4\xB1: 3\r\n"
    "site 1: https=ok root=public dns=hayir grup=1\r\n"
    "site 2: https=cert root=foreign dns=hayir grup=2\r\n"
    "site 2: sertifika=unknown_ca,name\r\n"
    "site 3: https=reset root=none dns=evet grup=-\r\n"
    "\r\n"
    "== DNS ==\r\n"
    "hibrit DNS: evet\r\n"
    "temiz \xC3\xA7\xC3\xB6z\xC3\xBC""c\xC3\xBC: opendns\r\n"
    "\xC3\xB6\xC4\x9Frenilen engel adresi say\xC4\xB1s\xC4\xB1: 3\r\n"
    "sistem \xC3\xA7\xC3\xB6z\xC3\xBC""c\xC3\xBCs\xC3\xBC sahte yan\xC4\xB1t verdi: evet\r\n"
    "\r\n"
    "== Y\xC3\xB6ntemler ==\r\n"
    "\xC3\xA7""al\xC4\xB1\xC5\x9F""an y\xC3\xB6ntem: 0\r\n"
    "h\xC4\xB1zl\xC4\xB1 ba\xC5\x9Flang\xC4\xB1\xC3\xA7: evet\r\n"
    "y\xC3\xB6ntem 0: calisti deneme=6-20 basari=6-20 hiz=100-300\r\n"
    "y\xC3\xB6ntem 1: basarisiz deneme=2-5 basari=0 hiz=bilinmiyor\r\n"
    "y\xC3\xB6ntem 4: yok deneme=1 basari=1 hiz=300-1000\r\n"
    "\r\n"
    "== Yerle\xC5\x9Fik hedefler ==\r\n"
    "hedef 1: ok hiz=100-300\r\n"
    "hedef 2: basarisiz hiz=bilinmiyor\r\n"
    "hedef 3: denenmedi hiz=bilinmiyor\r\n"
    "kullan\xC4\xB1""c\xC4\xB1 siteleri: sayi=4 acik=3\r\n"
    "\r\n"
    "== Son site testi ==\r\n"
    "tan\xC4\xB1: dns_poison\r\n"
    "https: name\r\n"
    "sonu\xC3\xA7: acildi\r\n"
    "\r\n"
    "== Motor ==\r\n"
    "s\xC3\xBCr\xC3\xBC""c\xC3\xBC hata kodu: 0\r\n"
    "engelleyici uzakl\xC4\xB1\xC4\x9F\xC4\xB1: orta\r\n"
    "sunucu biliniyor: evet\r\n"
    "gecikme (motorlu): 100-300\r\n"
    "gecikme (motorsuz): <100\r\n"
    "\r\n"
    "== Ayarlar ==\r\n"
    "\xC3\xB6""deme korumas\xC4\xB1: evet\r\n"
    "Windows ile ba\xC5\x9Flat: evet\r\n"
    "otomatik g\xC3\xBCncelleme: evet\r\n"
    "izleme aral\xC4\xB1\xC4\x9F\xC4\xB1 (dk): 10\r\n";

static int is_ascii_input_byte_ok(const char *s) {
    /* every byte >= 0x80 must belong to a Turkish letter; selfcheck does that */
    return report_selfcheck(s) == 0;
}

static void test_selfcheck_cases(void) {
    CHECK(report_selfcheck("durum: aktif\r\n") == 0);
    CHECK(report_selfcheck("") == 0);
    CHECK(report_selfcheck(NULL) != 0);
    CHECK(report_selfcheck("tan\xC4\xB1 \xC3\xB6 \xC5\x9F \xC3\xBC \xC4\x9F \xC3\xA7 \xC4\xB0 \xC3\x96 \xC5\x9E \xC3\x9C \xC4\x9E \xC3\x87\r\n") == 0);
    /* bytes */
    CHECK(report_selfcheck("a\xC3\x28 b\r\n") != 0);       /* bad UTF-8 */
    CHECK(report_selfcheck("caf\xC3\xA9\r\n") != 0);       /* a letter that is not Turkish */
    CHECK(report_selfcheck("a[b]\r\n") != 0);
    CHECK(report_selfcheck("a\x01" "b\r\n") != 0);         /* control character */
    CHECK(report_selfcheck("a\tb\r\n") != 0);
    CHECK(report_selfcheck("a\nb\r\n") != 0);              /* bare LF */
    CHECK(report_selfcheck("a\rb\r\n") != 0);              /* bare CR */
    CHECK(report_selfcheck("a\x7F" "b\r\n") != 0);
    /* backslash, mail, URL */
    CHECK(report_selfcheck("C:\\Users\\x\r\n") != 0);
    CHECK(report_selfcheck("a\\b\r\n") != 0);
    CHECK(report_selfcheck("name@example.com\r\n") != 0);
    CHECK(report_selfcheck("see https://example.com/x\r\n") != 0);
    CHECK(report_selfcheck("ftp://host\r\n") != 0);
    CHECK(report_selfcheck("a/b/c (x) < > = , % ? _ + -\r\n") == 0);
    /* IPv4 */
    CHECK(report_selfcheck("ip: 192.168.1.20\r\n") != 0);
    CHECK(report_selfcheck("ip: 1.2.3.4\r\n") != 0);
    CHECK(report_selfcheck("x1.2.3.4y\r\n") != 0);
    CHECK(report_selfcheck("a 10.0.0.1.5 b\r\n") != 0);
    CHECK(report_selfcheck("version 2.2.0\r\n") == 0);
    CHECK(report_selfcheck("1.2.3 4\r\n") == 0);
    CHECK(report_selfcheck("1.2.3.x\r\n") == 0);
    /* MAC, IPv6 */
    CHECK(report_selfcheck("mac aa:bb:cc:dd:ee:ff\r\n") != 0);
    CHECK(report_selfcheck("mac AA-BB-CC-DD-EE-FF\r\n") != 0);
    CHECK(report_selfcheck("mac aa-bb-cc\r\n") != 0);
    CHECK(report_selfcheck("v6 fe80::1\r\n") != 0);
    CHECK(report_selfcheck("v6 2001:db8:0:1\r\n") != 0);
    CHECK(report_selfcheck("v6 ::1\r\n") != 0);
    CHECK(report_selfcheck("time 12:30:45\r\n") != 0);
    CHECK(report_selfcheck("durum: aktif\r\n") == 0);
    CHECK(report_selfcheck("a: b: c\r\n") == 0);
    CHECK(report_selfcheck("cafe:babe\r\n") == 0);         /* one colon is a label, not an address */
    CHECK(report_selfcheck("2-5 6-20 100-300 300-1000\r\n") == 0);
    /* digit runs */
    CHECK(report_selfcheck("n: 1234\r\n") == 0);
    CHECK(report_selfcheck("n: 12345\r\n") != 0);
    CHECK(report_selfcheck("n: 1234567890\r\n") != 0);
    CHECK(report_selfcheck("windows: 10.0.26100\r\n") == 0);
    CHECK(report_selfcheck("windows: 10.0.261000\r\n") != 0);
    CHECK(report_selfcheck("windows 10.0.26100\r\n") != 0);
    CHECK(report_selfcheck("x windows: 10.0.26100\r\n") != 0);
    /* length */
    {
        char l[128];
        memset(l, 'a', 78); l[78] = '\r'; l[79] = '\n'; l[80] = 0;
        CHECK(report_selfcheck(l) == 0);
        memset(l, 'a', 79); l[79] = '\r'; l[80] = '\n'; l[81] = 0;
        CHECK(report_selfcheck(l) != 0);
        memset(l, ' ', 100); l[100] = 0;                    /* last line without CR LF */
        CHECK(report_selfcheck(l) != 0);
    }
    /* one bad line anywhere fails the text */
    CHECK(report_selfcheck("ok\r\nok\r\nbad@x\r\nok\r\n") != 0);
    CHECK(is_ascii_input_byte_ok("a\r\n"));
}

static void test_basic(void) {
    report_in_t in;
    static char out[REPORT_MAX];
    int n;

    CHECK(report_build(NULL, out, sizeof(out)) == -1);
    memset(&in, 0, sizeof(in));
    CHECK(report_build(&in, NULL, 10) == -1);
    CHECK(report_build(&in, out, 0) == -1);

    /* zero input */
    n = report_build(&in, out, sizeof(out));
    CHECK(n > 0 && (size_t)n == strlen(out) && n < REPORT_MAX);
    CHECK(report_selfcheck(out) == 0);
    CHECK(strstr(out, "rapor \xC3\xBC" "retilemedi") == NULL);   /* not the fallback */
    CHECK(strncmp(out, "TurkishDPI tan\xC4\xB1 raporu 0.0.0\r\n", 28) == 0);
    CHECK(strstr(out, "adres, site ad\xC4\xB1 ya da ki\xC5\x9Fisel bilgi yoktur.\r\n") != NULL);

    /* maximum input: every table at its limit, every number at its top */
    memset(&in, 0, sizeof(in));
    in.ver_major = 99; in.ver_minor = 99; in.ver_patch = 99;
    in.arch = REPORT_ARCH_X86; in.win_major = 99; in.win_minor = 99; in.win_build = 99999;
    in.elevated = 1; in.state = REPORT_STATE_NOT_HERE; in.reason = 63; in.mode = REPORT_MODE_MANUAL;
    in.paused = 1; in.netkind = NET_MANAGED_PROXY;
    in.hint_bits = 0xFFFFFFFFu; in.captive = NK_CAPTIVE_PORTAL; in.clock = NK_CLOCK_OFF;
    in.proxy_autodetect = in.proxy_pac = in.proxy_manual = in.proxy_local = in.proxy_unknown = 1;
    in.net_up = 1; in.nsites = REPORT_MAX_CTL;
    for (int i = 0; i < REPORT_MAX_CTL; i++) {
        in.site[i].https = DIAG_HTTPS_OTHER; in.site[i].cert_flags = 0xFFFFFFFFu;
        in.site[i].root = NK_ROOT_UNKNOWN; in.site[i].dns_poison = 1; in.site[i].issuer_group = REPORT_MAX_CTL;
    }
    in.av_vendor = netkind_av_count() - 1; in.provider = REPORT_PROV_OTHER;
    in.dns_hybrid = 1; in.dns_resolver = 5; in.dns_block_count = 99; in.dns_forged = REPORT_TRI_YES;
    in.active_method = 9; in.fast_start = 1; in.nmethods = REPORT_MAX_METHODS;
    for (int i = 0; i < REPORT_MAX_METHODS; i++) {
        in.method[i].index = 9; in.method[i].cls = LEARN_CLASS_FAILED;
        in.method[i].trials = 1000000; in.method[i].ok = 1000000; in.method[i].ms = 2000000000;
    }
    in.ntargets = REPORT_MAX_TARGETS;
    for (int i = 0; i < REPORT_MAX_TARGETS; i++) { in.target[i].result = REPORT_RES_FAIL; in.target[i].ms = 99999; }
    in.user_sites = 8; in.user_sites_open = 8;
    in.last_diag = DIAG_CERT; in.last_https = DIAG_HTTPS_OTHER; in.last_outcome = REPORT_OUT_CANCELLED;
    in.driver_error = 2000000000; in.reset_hops = 99; in.server_known = 1;
    in.lat_with_ms = 99999; in.lat_without_ms = 99999;
    in.payment_protection = in.autostart = in.auto_update = 1; in.watchdog_min = 240;
    in.age_last_scan_s = 2000000000; in.age_last_netchange_s = 2000000000;
    n = report_build(&in, out, sizeof(out));
    CHECK(n > 0 && (size_t)n == strlen(out) && n <= REPORT_MAX - 1);
    CHECK(report_selfcheck(out) == 0);
    CHECK(strstr(out, "retilemedi") == NULL);
    printf("max report: %d bytes\n", n);

    /* out of range everything: "?" and still valid */
    memset(&in, 0x7F, sizeof(in));
    n = report_build(&in, out, sizeof(out));
    CHECK(n > 0 && report_selfcheck(out) == 0 && strchr(out, '?') != NULL);
    memset(&in, 0xFF, sizeof(in));
    n = report_build(&in, out, sizeof(out));
    CHECK(n > 0 && report_selfcheck(out) == 0);
}

static void test_golden(void) {
    report_in_t in;
    static char out[REPORT_MAX];
    int n;
    fill_realistic(&in);
    n = report_build(&in, out, sizeof(out));
    CHECK(n > 0);
    if (n > 0 && strcmp(out, GOLDEN) != 0) {
        checks++; fails++;
        printf("FAIL golden text differs. Got:\n%s\n", out);
    } else checks++;
    CHECK(report_selfcheck(out) == 0);
}

static void test_caps(void) {
    report_in_t in;
    static char full[REPORT_MAX], buf[REPORT_MAX + 64];
    int fn, n;
    size_t cap;
    fill_realistic(&in);
    fn = report_build(&in, full, sizeof(full));
    CHECK(fn > 0);
    for (cap = 1; cap <= REPORT_MAX + 1; cap++) {
        size_t k;
        memset(buf, 0xA5, sizeof(buf));
        n = report_build(&in, buf, cap);
        CHECK(n >= 0 && (size_t)n < cap);
        if (n < 0 || (size_t)n >= cap) continue;
        CHECK(buf[n] == 0);
        CHECK(strlen(buf) == (size_t)n);
        for (k = cap; k < sizeof(buf); k++) if ((unsigned char)buf[k] != 0xA5) { CHECK(!"wrote past cap"); break; }
        CHECK(report_selfcheck(buf) == 0);
        if (n > 0) {
            CHECK(n >= 2 && buf[n - 2] == '\r' && buf[n - 1] == '\n');      /* ends at a line boundary */
            if (cap < (size_t)fn + 1) {
                CHECK(strstr(buf, "kesildi") != NULL);
                CHECK(strncmp(buf, full, (size_t)n - 24) == 0);            /* a prefix of the report */
            } else {
                CHECK(strcmp(buf, full) == 0);
            }
        } else {
            CHECK(cap < (size_t)fn + 1);
        }
    }
    CHECK(report_build(&in, buf, 1) == 0);
    CHECK(report_build(&in, buf, REPORT_MAX) == fn);
}

static void test_random(void) {
    static char a[REPORT_MAX], b[REPORT_MAX], c[300];
    report_in_t in;
    long i;
    int bad = 0;
    for (i = 0; i < 200000 && bad < 5; i++) {
        size_t k;
        int n1, n2, n3;
        unsigned char *p = (unsigned char *)&in;
        /* mix: pure random bytes, small ranges (to reach the table rows), huge values */
        int mode = (int)(rnd() % 3);
        for (k = 0; k < sizeof(in); k++) p[k] = (unsigned char)rnd();
        if (mode == 1) {
            int *w = (int *)(void *)&in;
            for (k = 0; k < sizeof(in) / sizeof(int); k++) w[k] = (int)(rnd() % 70) - 3;
        } else if (mode == 2) {
            int *w = (int *)(void *)&in;
            for (k = 0; k < sizeof(in) / sizeof(int); k++) {
                unsigned long long r = rnd();
                w[k] = (r & 1) ? (int)(r >> 8) : (int)((r >> 8) % 1000);
            }
        }
        memset(a, 0xA5, sizeof(a)); memset(b, 0x5A, sizeof(b));
        n1 = report_build(&in, a, sizeof(a));
        n2 = report_build(&in, b, sizeof(b));
        n3 = report_build(&in, c, sizeof(c));
        if (n1 <= 0 || n1 >= REPORT_MAX || a[n1] != 0 || strlen(a) != (size_t)n1 ||
            report_selfcheck(a) != 0 || n1 != n2 || memcmp(a, b, (size_t)n1 + 1) != 0 ||
            n3 < 0 || (size_t)n3 >= sizeof(c) || c[n3] != 0 || strlen(c) != (size_t)n3 ||
            report_selfcheck(c) != 0 || strstr(a, "retilemedi") != NULL) {
            bad++;
            printf("FAIL random case %ld: n1=%d n2=%d n3=%d selfcheck=%d fallback=%d\n", i, n1, n2, n3,
                   n1 > 0 ? report_selfcheck(a) : -1, n1 > 0 && strstr(a, "retilemedi") != NULL);
        }
    }
    checks++;
    if (bad) fails++;
}

static void test_no_free_text(void) {
    /* the input struct holds no pointer and no char array: it is plain numbers */
    CHECK(sizeof(report_in_t) % sizeof(int) == 0);
}

int main(void) {
    test_selfcheck_cases();
    test_basic();
    test_golden();
    test_caps();
    test_random();
    test_no_free_text();
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
