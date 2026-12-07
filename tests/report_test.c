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
    in->site[0].seen = in->site[1].seen = in->site[2].seen = 1;
    in->site[0].https = DIAG_HTTPS_OK;      in->site[0].root = NK_ROOT_PUBLIC;  in->site[0].issuer_group = 1;
    in->site[1].https = DIAG_HTTPS_CERT;    in->site[1].root = NK_ROOT_FOREIGN; in->site[1].issuer_group = 2;
    in->site[1].cert_flags = DIAG_CERT_UNKNOWN_CA | DIAG_CERT_NAME;
    in->site[2].https = DIAG_HTTPS_RESET;   in->site[2].root = NK_ROOT_NONE;
    in->site[2].dns_poison = 1;
    in->av_vendor = 1;                      /* index 0 + 1: "kaspersky" */
    in->dns_hybrid = 1;
    in->dns_resolver = 5;                  /* index 4 + 1 */
    in->dns_block_count = 3;
    in->dns_forged = REPORT_TRI_YES;
    in->udp_clean_ok = REPORT_TRI_NO;      /* M1: the combination that un-defers the DoH leg */
    in->doh_ok = REPORT_TRI_YES;
    in->active_method = 1;                 /* method 0 + 1 */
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
    in->has_last_test = 1;
    in->last_diag = DIAG_DNS_POISON; in->last_https = DIAG_HTTPS_NAME; in->last_outcome = REPORT_OUT_OPENED;
    in->driver_error = 0;
    in->reset_known = 1; in->reset_hops = 5;
    in->server_known = 1;
    in->payment_protection = 1; in->autostart = 1; in->auto_update = 1;
    in->watchdog_min = 10;
    in->age_last_scan_s = 7200 + 1;
    in->age_last_netchange_s = 120 + 1;
    in->engine_running = REPORT_TRI_YES; in->filter_open = REPORT_TRI_YES;
    in->rivals = 1; in->ipv6 = REPORT_TRI_NO; in->proxy_repaired = REPORT_TRI_NO;
    in->rescans_1h = 1; in->managed_override = REPORT_TRI_NO; in->netkind_runs = 2;
    in->counters_known = 1;
    in->cnt_packets = 18432; in->cnt_https = 812; in->cnt_http = 37; in->cnt_dns = 655;
    in->unverified = REPORT_TRI_NO;
}

static const char GOLDEN[] =
    "TurkishDPI tan\xC4\xB1 raporu 2.2.0\r\n"
    "Bu raporda adres, site ad\xC4\xB1 ya da ki\xC5\x9Fisel bilgi yoktur.\r\n"
    "\r\n"
    "== Sistem ==\r\n"
    "program: 2.2.0 x64\r\n"
    "windows: 10.0.26100\r\n"
    "oturum kullan\xC4\xB1""c\xC4\xB1s\xC4\xB1yla ayn\xC4\xB1 hesap: evet\r\n"
    "\r\n"
    "== Durum ==\r\n"
    "durum: aktif\r\n"
    "do\xC4\x9Frulanam\xC4\xB1yor: hayir\r\n"
    "neden kodu: 12\r\n"
    "mod: otomatik\r\n"
    "duraklat\xC4\xB1ld\xC4\xB1: hayir\r\n"
    "motor \xC3\xA7""al\xC4\xB1\xC5\x9F\xC4\xB1yor: evet\r\n"
    "filtre a\xC3\xA7\xC4\xB1ld\xC4\xB1: evet\r\n"
    "son tarama: bugun\r\n"
    "son a\xC4\x9F de\xC4\x9Fi\xC5\x9Fikli\xC4\x9Fi: son 1 saat\r\n"
    "son 1 saatte yeniden tarama: 1\r\n"
    "yine de \xC3\xA7""al\xC4\xB1\xC5\x9Ft\xC4\xB1r se\xC3\xA7ildi: hayir\r\n"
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
    "a\xC4\x9F tan\xC4\xB1 denemesi (ayn\xC4\xB1 sonu\xC3\xA7): 2+\r\n"
    "IPv6 yolu: hayir\r\n"
    "bozuk proxy onar\xC4\xB1ld\xC4\xB1: hayir\r\n"
    "ba\xC5\x9Fka DPI arac\xC4\xB1: 1\r\n"
    "g\xC3\xBCvenlik yaz\xC4\xB1l\xC4\xB1m\xC4\xB1: kaspersky\r\n"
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
    "temiz \xC3\xA7\xC3\xB6z\xC3\xBC""c\xC3\xBC: 4\r\n"
    "\xC3\xB6\xC4\x9Frenilen engel adresi say\xC4\xB1s\xC4\xB1: 2-5\r\n"
    "sistem \xC3\xA7\xC3\xB6z\xC3\xBC""c\xC3\xBCs\xC3\xBC sahte yan\xC4\xB1t verdi: evet\r\n"
    "temiz UDP \xC3\xA7\xC3\xB6z\xC3\xBC""c\xC3\xBC do\xC4\x9Fru yan\xC4\xB1t verdi: hayir\r\n"
    "\xC5\x9Fifreli DNS (DoH) \xC3\xA7""al\xC4\xB1\xC5\x9Ft\xC4\xB1: evet\r\n"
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
    "\r\n"
    "== Saya\xC3\xA7lar ==\r\n"
    "paket: 10 bin-100 bin\r\n"
    "https: 100-999\r\n"
    "http: 1-99\r\n"
    "dns: 100-999\r\n"
    "\r\n"
    "== Ayarlar ==\r\n"
    "\xC3\xB6""deme korumas\xC4\xB1: evet\r\n"
    "Windows ile ba\xC5\x9Flat: evet\r\n"
    "otomatik g\xC3\xBCncelleme: evet\r\n"
    "izleme aral\xC4\xB1\xC4\x9F\xC4\xB1 (dk): <=10\r\n";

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
    CHECK(report_selfcheck("a (x) < > = , % ? _ + -\r\n") == 0);
    CHECK(report_selfcheck("a/b\r\n") != 0);
    /* IPv4 */
    CHECK(report_selfcheck("ip: 192.168.1.20\r\n") != 0);
    CHECK(report_selfcheck("ip: 1.2.3.4\r\n") != 0);
    CHECK(report_selfcheck("x1.2.3.4y\r\n") != 0);
    CHECK(report_selfcheck("a 10.0.0.1.5 b\r\n") != 0);
    CHECK(report_selfcheck("program: 2.2.0 x64\r\n") == 0);
    CHECK(report_selfcheck("TurkishDPI tan\xC4\xB1 raporu 2.2.0\r\n") == 0);
    CHECK(report_selfcheck("version 2.2.0\r\n") != 0);
    CHECK(report_selfcheck("192.168.1\r\n") != 0);
    CHECK(report_selfcheck("2.2\r\n") == 0);
    CHECK(report_selfcheck("1.2 3 4\r\n") == 0);
    CHECK(report_selfcheck("1.2.3.x\r\n") != 0);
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
        memset(l, 'z', 78); l[78] = '\r'; l[79] = '\n'; l[80] = 0;
        CHECK(report_selfcheck(l) == 0);
        memset(l, 'z', 79); l[79] = '\r'; l[80] = '\n'; l[81] = 0;
        CHECK(report_selfcheck(l) != 0);
        memset(l, ' ', 100); l[100] = 0;                    /* last line without CR LF */
        CHECK(report_selfcheck(l) != 0);
    }
    /* the reviewer's strings: all must fail */
    {
        static const char *const BAD[] = {
            "example.com", "www.example.com", "C:/Users/ali", "/home/ali", "//server/share",
            "aabb.ccdd.eeff", "aabbccddeeff", "aa:bb-cc:dd-ee:ff", "1 . 2 . 3 . 4", "1,2,3,4",
            "1-2-3-4", "192.168.1", "deadbeef", "DESKTOP-AB12CD3", "a1b2c3d4e5", "X.Y",
            "id 1 , 2 , 3 , 4", "AB-CD-EF-01", "LAPTOP-9F3A2B1C"
        };
        char l[96];
        size_t k;
        for (k = 0; k < sizeof(BAD) / sizeof(BAD[0]); k++) {
            sprintf(l, "x: %s\r\n", BAD[k]);
            CHECK(report_selfcheck(l) != 0);
            sprintf(l, "%s\r\n", BAD[k]);
            CHECK(report_selfcheck(l) != 0);
        }
    }
    /* words and buckets the report really uses must pass */
    CHECK(report_selfcheck("durum: bu agda kapali\r\n") == 0);
    CHECK(report_selfcheck("hiz=<100 hiz=100-300 hiz=300-1000 hiz=>1000 deneme=2-5 basari=6-20\r\n") == 0);
    CHECK(report_selfcheck("kisisel bilgi yoktur.\r\n") == 0);
    CHECK(report_selfcheck("sertifika=rev_failed,invalid,revoked,unknown_ca,name,date,usage\r\n") == 0);
    CHECK(report_selfcheck("windows: 10.0.26100\r\n") == 0);
    CHECK(report_selfcheck("n: 1234 abcdef decade\r\n") == 0);     /* 6-char hex word is fine */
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
    CHECK(strstr(out, "evet") == NULL);                 /* a zeroed struct claims nothing */
    CHECK(strstr(out, "x64") == NULL && strstr(out, "mod: otomatik") == NULL);
    CHECK(strstr(out, "tan\xC4\xB1: yok\r\nhttps: yok\r\nsonu\xC3\xA7: yok\r\n") != NULL);

    /* unseen control-site slots print bilinmiyor, slots past nsites nothing */
    memset(&in, 0, sizeof(in));
    in.nsites = 2;
    in.site[0].https = DIAG_HTTPS_RESET;                 /* seen = 0: ignored */
    in.site[3].https = DIAG_HTTPS_RESET; in.site[3].seen = 1;
    n = report_build(&in, out, sizeof(out));
    CHECK(n > 0 && strstr(out, "site 1: bilinmiyor\r\nsite 2: bilinmiyor\r\n") != NULL);
    CHECK(strstr(out, "site 3") == NULL && strstr(out, "site 4") == NULL && strstr(out, "reset") == NULL);
    /* engine counters: "bilinmiyor" until the engine reported, then word
     * buckets only (never five digits) */
    CHECK(strstr(out, "paket: bilinmiyor\r\n") != NULL && strstr(out, "dns: bilinmiyor\r\n") != NULL);
    {
        static const struct { unsigned long n; const char *want; } B[] = {
            { 0, "paket: 0\r\n" }, { 1, "paket: 1-99\r\n" }, { 99, "paket: 1-99\r\n" },
            { 100, "paket: 100-999\r\n" }, { 999, "paket: 100-999\r\n" }, { 1000, "paket: 1 bin-10 bin\r\n" },
            { 9999, "paket: 1 bin-10 bin\r\n" }, { 10000, "paket: 10 bin-100 bin\r\n" },
            { 99999, "paket: 10 bin-100 bin\r\n" }, { 100000, "paket: 100 bin-1 milyon\r\n" },
            { 999999, "paket: 100 bin-1 milyon\r\n" }, { 1000000, "paket: >1 milyon\r\n" },
            { 4294967295ul, "paket: >1 milyon\r\n" } };
        in.counters_known = 1;
        for (size_t k = 0; k < sizeof(B) / sizeof(B[0]); k++) {
            in.cnt_packets = B[k].n;
            n = report_build(&in, out, sizeof(out));
            CHECK(n > 0 && strstr(out, B[k].want) != NULL && report_selfcheck(out) == 0);
        }
        in.counters_known = 0;
        in.cnt_packets = 0;
    }
    /* reset distance: "bilinmiyor" until a forged reset was seen; 0 hops (the
     * home modem itself) is a distance, "yakin" */
    {
        static const struct { int known, hops; const char *want; } R[] = {
            { 0, 0, "bilinmiyor" }, { 0, 5, "bilinmiyor" }, { 1, -1, "bilinmiyor" },
            { 1, 0, "yakin" }, { 1, 3, "yakin" }, { 1, 4, "orta" }, { 1, 8, "orta" }, { 1, 9, "uzak" } };
        char want[64];
        for (size_t k = 0; k < sizeof(R) / sizeof(R[0]); k++) {
            in.reset_known = R[k].known;
            in.reset_hops = R[k].hops;
            n = report_build(&in, out, sizeof(out));
            snprintf(want, sizeof(want), "engelleyici uzakl\xC4\xB1\xC4\x9F\xC4\xB1: %s\r\n", R[k].want);
            CHECK(n > 0 && strstr(out, want) != NULL && report_selfcheck(out) == 0);
        }
        in.reset_known = in.reset_hops = 0;
    }
    {
        /* no payment pass-through counter in any form: even a bucket would
         * tell the reader that bank / payment sites were used */
        report_in_t r;
        memset(&r, 0, sizeof(r));
        fill_realistic(&r);
        n = report_build(&r, out, sizeof(out));
        CHECK(n > 0 && strstr(out, "dokunulmad") == NULL && strstr(out, "Saya\xC3\xA7lar") != NULL);
        CHECK(strstr(out, "dns: 100-999\r\n\r\n== Ayarlar ==") != NULL);   /* dns is the section's last line */
    }
    /* L2: the unverified flag - unknown until set, then yes / no, and an
     * out-of-range value prints "?" */
    {
        static const struct { int v; const char *want; } U[] = {
            { REPORT_TRI_UNKNOWN, "do\xC4\x9Frulanam\xC4\xB1yor: bilinmiyor\r\n" },
            { REPORT_TRI_NO, "do\xC4\x9Frulanam\xC4\xB1yor: hayir\r\n" },
            { REPORT_TRI_YES, "do\xC4\x9Frulanam\xC4\xB1yor: evet\r\n" },
            { 7, "do\xC4\x9Frulanam\xC4\xB1yor: ?\r\n" } };
        report_in_t r;
        fill_realistic(&r);
        for (size_t k = 0; k < sizeof(U) / sizeof(U[0]); k++) {
            r.unverified = U[k].v;
            n = report_build(&r, out, sizeof(out));
            CHECK(n > 0 && strstr(out, U[k].want) != NULL && report_selfcheck(out) == 0);
            CHECK(strstr(out, "durum: aktif\r\ndo\xC4\x9Frulanam") != NULL);   /* right under the state */
        }
    }
    /* driver codes: listed ones print, others diger */
    in.driver_error = 1920; n = report_build(&in, out, sizeof(out));
    CHECK(strstr(out, "hata kodu: 1920\r\n") != NULL);
    in.driver_error = 4242; n = report_build(&in, out, sizeof(out));
    CHECK(strstr(out, "hata kodu: diger\r\n") != NULL && strstr(out, "4242") == NULL);
    /* pin: a 4-part version breaks selfcheck (and so every report would be the fallback) */
    CHECK(report_selfcheck("program: 2.2.0.1 x64\r\n") != 0);
    CHECK(report_selfcheck("windows: 10.0.26100.1\r\n") != 0);
    CHECK(report_selfcheck("TurkishDPI tan\xC4\xB1 raporu 2.2.0\r\nrapor \xC3\xBCretilemedi\r\n") == 0);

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
        in.site[i].seen = 1; in.site[i].https = DIAG_HTTPS_OTHER; in.site[i].cert_flags = 0xFFFFFFFFu;
        in.site[i].root = NK_ROOT_UNKNOWN; in.site[i].dns_poison = 1; in.site[i].issuer_group = REPORT_MAX_CTL;
    }
    in.av_vendor = netkind_av_count();
    in.dns_hybrid = 1; in.dns_resolver = 6; in.dns_block_count = 99; in.dns_forged = REPORT_TRI_YES;
    in.udp_clean_ok = in.doh_ok = REPORT_TRI_YES;
    in.active_method = 10; in.fast_start = 1; in.nmethods = REPORT_MAX_METHODS;
    for (int i = 0; i < REPORT_MAX_METHODS; i++) {
        in.method[i].index = 9; in.method[i].cls = LEARN_CLASS_FAILED;
        in.method[i].trials = 1000000; in.method[i].ok = 1000000; in.method[i].ms = 2000000000;
    }
    in.ntargets = REPORT_MAX_TARGETS;
    for (int i = 0; i < REPORT_MAX_TARGETS; i++) { in.target[i].result = REPORT_RES_FAIL; in.target[i].ms = 99999; }
    in.user_sites = 8; in.user_sites_open = 8;
    in.has_last_test = 1; in.last_diag = DIAG_CERT; in.last_https = DIAG_HTTPS_OTHER; in.last_outcome = REPORT_OUT_CANCELLED;
    in.driver_error = 1920; in.reset_known = 1; in.reset_hops = 99; in.server_known = 1;
    in.payment_protection = in.autostart = in.auto_update = 1; in.watchdog_min = 240;
    in.age_last_scan_s = 2000000000; in.age_last_netchange_s = 2000000000;
    in.engine_running = in.filter_open = in.ipv6 = in.proxy_repaired = in.managed_override = REPORT_TRI_YES;
    in.rivals = 9; in.rescans_1h = 99; in.netkind_runs = 9;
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

/* The struct has no text field. As a real check: fill it with the bytes of
 * identifying strings (at every alignment) and look for them in the output. */
static void test_hostile_string(void) {
    static const char SRC[] = "192.168.1.77 DESKTOP-AB12CD3 ali@example.com C:\\Users\\ali ";
    static const char *const BAD[] = { "192.168", "DESKTOP", "ali@", "Users", "example", "AB12", "C:\\" };
    static char out[REPORT_MAX];
    report_in_t in;
    size_t shift, k, i;
    for (shift = 0; shift < sizeof(SRC) - 1; shift++) {
        int n;
        for (k = 0; k < sizeof(in); k++) ((unsigned char *)&in)[k] = (unsigned char)SRC[(k + shift) % (sizeof(SRC) - 1)];
        n = report_build(&in, out, sizeof(out));
        CHECK(n > 0 && report_selfcheck(out) == 0);
        for (i = 0; i < sizeof(BAD) / sizeof(BAD[0]); i++) CHECK(strstr(out, BAD[i]) == NULL);
    }
}

/* bug hunt F9: rescans_1h counted every full scan (the start-up scan, the
 * scan that finishes an interrupted one); only watchdog, network-change and
 * user rescans count, and a continued scan never counts twice */
static void test_rescan_counts(void) {
    int got;
    got = report_rescan_counts(REPORT_SCAN_OTHER, 0);
    checks++; if (got) { fails++; printf("FAIL F9: the start-up scan counted\n"); }
    got = report_rescan_counts(REPORT_SCAN_WATCHDOG, 0);
    checks++; if (!got) { fails++; printf("FAIL F9: a watchdog rescan not counted\n"); }
    got = report_rescan_counts(REPORT_SCAN_NETWORK, 0);
    checks++; if (!got) { fails++; printf("FAIL F9: a network-change rescan not counted\n"); }
    got = report_rescan_counts(REPORT_SCAN_USER, 0);
    checks++; if (!got) { fails++; printf("FAIL F9: the user's rescan not counted\n"); }
    for (int o = REPORT_SCAN_OTHER; o <= REPORT_SCAN_USER; o++) {
        got = report_rescan_counts(o, 1);
        checks++; if (got) { fails++; printf("FAIL F9: a scan finishing an interrupted one counted (%d)\n", o); }
    }
    got = report_rescan_counts(REPORT_SCAN_USER + 1, 0);
    checks++; if (got) { fails++; printf("FAIL F9: an unknown origin counted\n"); }
}

int main(void) {
    test_rescan_counts();
    test_selfcheck_cases();
    test_basic();
    test_golden();
    test_caps();
    test_random();
    test_hostile_string();
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
