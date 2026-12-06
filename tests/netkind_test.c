/* Tests the network-kind verdict and its pure helpers in src/app/netkind.c. */
#include <stdio.h>
#include <string.h>
#include "netkind.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* control-site shorthands */
#define S_OK(root)            { DIAG_HTTPS_OK, 0, root, -1, 0 }
#define S_OK_AV(v)            { DIAG_HTTPS_OK, 0, NK_ROOT_AV, v, 0 }
#define S_CERT(fl, root)      { DIAG_HTTPS_CERT, fl, root, -1, 0 }
#define S_CERT_AV(fl, v)      { DIAG_HTTPS_CERT, fl, NK_ROOT_AV, v, 0 }
#define S_CERT_POISON(fl, root) { DIAG_HTTPS_CERT, fl, root, -1, 1 }
#define S_FAIL(kind)          { kind, 0, NK_ROOT_NONE, -1, 0 }

typedef struct {
    const char *what;
    int captive, clock, autodetect, pac, manual, local;
    int nctl;
    nk_site_t ctl[NETKIND_MAX_CTL];
    netkind_t want;
} row_t;

#define PUB NK_ROOT_PUBLIC
#define FOR NK_ROOT_FOREIGN
#define UNK NK_ROOT_UNKNOWN
#define NONE NK_ROOT_NONE
#define CA  DIAG_CERT_UNKNOWN_CA
#define CN  DIAG_CERT_NAME
#define DT  DIAG_CERT_DATE

static const row_t ROWS[] = {
    /* ordinary home networks */
    { "home, all fine", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 1, 0, 0, 0, 2, { S_OK(PUB), S_OK(PUB) }, NET_OPEN },
    { "home, captive check not run", 0, 0, 0, 0, 0, 0, 2, { S_OK(PUB), S_OK(PUB) }, NET_OPEN },
    { "home with Kaspersky HTTPS scanning", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 1, 0, 0, 0, 2,
      { S_OK_AV(0), S_OK_AV(0) }, NET_INTERCEPT_LOCAL_AV },
    { "Kaspersky + one site excluded from scanning", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_OK_AV(0), S_OK(PUB) }, NET_INTERCEPT_LOCAL_AV },
    { "AV root seen, other site foreign: AV wins (never managed on doubt)", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_OK_AV(1), S_OK(FOR) }, NET_INTERCEPT_LOCAL_AV },
    { "AV root not installed for WinHTTP: refused, AV issuer", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT_AV(CA, 2), S_CERT_AV(CA, 2) }, NET_INTERCEPT_LOCAL_AV },
    { "ISP DNS block page on both control sites (cert for another name)", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT_POISON(CN, PUB), S_CERT_POISON(CN, UNK) }, NET_UNKNOWN },
    { "ISP DNS block page, foreign chain, poisoned: not interception", 0, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT_POISON(CA | CN, FOR), S_CERT_POISON(CA | CN, FOR) }, NET_UNKNOWN },
    { "ISP DNS block page on one control site, the other fine", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT_POISON(CN, UNK), S_OK(PUB) }, NET_OPEN },
    { "proxy configured but direct works", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 1, 1, 1, 0, 2,
      { S_OK(PUB), S_OK(PUB) }, NET_OPEN },
    { "proxy configured, one control site works", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 1, 0, 2,
      { S_OK(PUB), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_OPEN },
    { "everything times out", 0, 0, 0, 0, 0, 0, 2,
      { S_FAIL(DIAG_HTTPS_TIMEOUT), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_UNKNOWN },
    { "everything times out, auto-detect ticked (Windows default)", 0, 0, 1, 0, 0, 0, 2,
      { S_FAIL(DIAG_HTTPS_TIMEOUT), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_UNKNOWN },
    { "everything resets", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_FAIL(DIAG_HTTPS_RESET), S_FAIL(DIAG_HTTPS_RESET) }, NET_UNKNOWN },
    { "no names resolve", 0, 0, 0, 0, 0, 0, 2,
      { S_FAIL(DIAG_HTTPS_NAME), S_FAIL(DIAG_HTTPS_NAME) }, NET_UNKNOWN },
    { "local proxy tool left behind, nothing works", 0, 0, 0, 0, 0, 1, 2,
      { S_FAIL(DIAG_HTTPS_CONNECT), S_FAIL(DIAG_HTTPS_CONNECT) }, NET_UNKNOWN },
    { "no control sites at all", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 1, 1, 0, 0, { { 0 } }, NET_UNKNOWN },
    { "no control sites, portal", NK_CAPTIVE_PORTAL, 0, 0, 0, 0, 0, 0, { { 0 } }, NET_CAPTIVE },
    { "one site works, one site's chain is public with a wrong name", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_OK(PUB), S_CERT(CN, PUB) }, NET_OPEN },

    /* captive portals */
    { "portal: redirect, HTTPS hijacked with its own cert", NK_CAPTIVE_PORTAL, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT(CA | CN, FOR), S_CERT(CA | CN, UNK) }, NET_CAPTIVE },
    { "portal: HTTPS silently dropped", NK_CAPTIVE_PORTAL, 0, 0, 0, 0, 0, 2,
      { S_FAIL(DIAG_HTTPS_TIMEOUT), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_CAPTIVE },
    { "portal page but HTTPS works (logged in already / odd proxy)", NK_CAPTIVE_PORTAL, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_OK(PUB), S_OK(PUB) }, NET_OPEN },
    { "portal + date errors: portal first", NK_CAPTIVE_PORTAL, NK_CLOCK_OFF, 0, 0, 0, 0, 2,
      { S_CERT(DT, PUB), S_CERT(DT, PUB) }, NET_CAPTIVE },

    /* clock */
    { "clock off, certificates expired", NK_CAPTIVE_OPEN, NK_CLOCK_OFF, 0, 0, 0, 0, 2,
      { S_CERT(DT, PUB), S_CERT(DT, PUB) }, NET_CLOCK },
    { "clock unknown, certificates date-invalid", 0, NK_CLOCK_UNKNOWN, 0, 0, 0, 0, 2,
      { S_CERT(DT, PUB), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_CLOCK },
    { "clock off but certificates fine (skew within validity)", NK_CAPTIVE_OPEN, NK_CLOCK_OFF, 0, 0, 0, 0, 2,
      { S_OK(PUB), S_OK(PUB) }, NET_OPEN },
    { "clock off, nothing answers (not the clock's fault)", 0, NK_CLOCK_OFF, 0, 0, 0, 0, 2,
      { S_FAIL(DIAG_HTTPS_TIMEOUT), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_UNKNOWN },
    { "clock off + foreign interceptor: clock first (user can fix it)", NK_CAPTIVE_OPEN, NK_CLOCK_OFF, 0, 0, 0, 0, 2,
      { S_CERT(DT | CA, FOR), S_CERT(DT | CA, FOR) }, NET_CLOCK },
    { "clock known good, interceptor's certs expired", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT(DT, FOR), S_CERT(DT, FOR) }, NET_MANAGED_INTERCEPT },

    /* managed interception */
    { "MEB root installed: chains end in a foreign root", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_OK(FOR), S_OK(FOR) }, NET_MANAGED_INTERCEPT },
    { "MEB root installed, microsoft.com exempted from inspection", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_OK(FOR), S_OK(PUB) }, NET_MANAGED_INTERCEPT },
    { "MEB root not installed: every site refused, foreign issuer", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT(CA, FOR), S_CERT(CA, FOR) }, NET_MANAGED_INTERCEPT },
    { "MEB root not installed: partial chains (issuer unknown)", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT(CA, UNK), S_CERT(CA | CN, UNK) }, NET_MANAGED_INTERCEPT },
    { "refused, certificate never seen", 0, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT(CA, NONE), S_CERT(CA, NONE) }, NET_MANAGED_INTERCEPT },
    { "only one control site refused, the other times out", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT(CA, FOR), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_UNKNOWN },
    { "one refused (foreign), one refused (public, wrong name)", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { S_CERT(CA, FOR), S_CERT(CN, PUB) }, NET_UNKNOWN },
    { "foreign root + a proxy configured: interception first", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 1, 1, 0, 2,
      { S_CERT(CA, FOR), S_CERT(CA, FOR) }, NET_MANAGED_INTERCEPT },
    { "foreign root on a poisoned control site, other fine", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 2,
      { { DIAG_HTTPS_OK, 0, NK_ROOT_FOREIGN, -1, 1 }, S_OK(PUB) }, NET_OPEN },
    { "four control sites, all foreign", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 0, 0, 4,
      { S_OK(FOR), S_OK(FOR), S_OK(FOR), S_OK(FOR) }, NET_MANAGED_INTERCEPT },

    /* managed proxy */
    { "manual proxy, direct 443 times out", NK_CAPTIVE_UNKNOWN, 0, 0, 0, 1, 0, 2,
      { S_FAIL(DIAG_HTTPS_TIMEOUT), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_MANAGED_PROXY },
    { "PAC, direct 443 refused", NK_CAPTIVE_UNKNOWN, 0, 1, 1, 0, 0, 2,
      { S_FAIL(DIAG_HTTPS_CONNECT), S_FAIL(DIAG_HTTPS_RESET) }, NET_MANAGED_PROXY },
    { "proxy, internal DNS does not resolve outside names", 0, 0, 0, 1, 1, 0, 2,
      { S_FAIL(DIAG_HTTPS_NAME), S_FAIL(DIAG_HTTPS_NAME) }, NET_MANAGED_PROXY },
    { "proxy, but a public chain was reached directly", NK_CAPTIVE_OPEN, NK_CLOCK_OK, 0, 0, 1, 0, 2,
      { S_CERT(CN, PUB), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_UNKNOWN },
    { "proxy is a local tool only", 0, 0, 0, 0, 0, 1, 2,
      { S_FAIL(DIAG_HTTPS_TIMEOUT), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_UNKNOWN },
    { "proxy + portal page: portal first", NK_CAPTIVE_PORTAL, 0, 0, 0, 1, 0, 2,
      { S_FAIL(DIAG_HTTPS_TIMEOUT), S_FAIL(DIAG_HTTPS_TIMEOUT) }, NET_CAPTIVE },
};

static void test_rows(void) {
    for (size_t i = 0; i < sizeof(ROWS) / sizeof(ROWS[0]); i++) {
        const row_t *r = &ROWS[i];
        netkind_facts_t f;
        netkind_t got;
        memset(&f, 0, sizeof(f));
        f.captive = r->captive;
        f.clock = r->clock;
        f.proxy_autodetect = r->autodetect;
        f.proxy_pac = r->pac;
        f.proxy_manual = r->manual;
        f.proxy_local = r->local;
        f.nctl = r->nctl;
        memcpy(f.ctl, r->ctl, sizeof(f.ctl));
        got = netkind_classify(&f);
        checks++;
        if (got != r->want) {
            fails++;
            printf("FAIL row %u \"%s\": %s (want %s)\n", (unsigned)i, r->what, netkind_code(got),
                   netkind_code(r->want));
        }
    }
    /* out-of-range counts are clamped, never read past the array */
    {
        netkind_facts_t f;
        memset(&f, 0, sizeof(f));
        f.nctl = 99;
        for (int i = 0; i < NETKIND_MAX_CTL; i++) f.ctl[i].https = DIAG_HTTPS_TIMEOUT;
        CHECK(netkind_classify(&f) == NET_UNKNOWN);
        f.nctl = -5;
        CHECK(netkind_classify(&f) == NET_UNKNOWN);
    }
}

static void test_allowed(void) {
    CHECK(netkind_allowed(NET_MANAGED_INTERCEPT) == 0);
    CHECK(netkind_allowed(NET_MANAGED_PROXY) == 0);
    CHECK(netkind_managed(NET_MANAGED_INTERCEPT) && netkind_managed(NET_MANAGED_PROXY));
    CHECK(!netkind_managed(NET_INTERCEPT_LOCAL_AV) && !netkind_managed(NET_UNKNOWN) &&
          !netkind_managed(NET_OPEN) && !netkind_managed(NET_CAPTIVE) && !netkind_managed(NET_CLOCK));
    CHECK(netkind_allowed(NET_OPEN) == NK_ALLOW_ALL);
    CHECK(netkind_allowed(NET_UNKNOWN) == NK_ALLOW_ALL);
    CHECK(netkind_allowed(NET_INTERCEPT_LOCAL_AV) == NK_ALLOW_ALL);
    CHECK(netkind_allowed(NET_CAPTIVE) == (NK_ALLOW_ENGINE | NK_ALLOW_PROXY_REPAIR));
    CHECK(netkind_allowed(NET_CLOCK) == (NK_ALLOW_ENGINE | NK_ALLOW_PROXY_REPAIR));
    for (int k = NET_UNKNOWN; k <= NET_MANAGED_PROXY; k++)
        CHECK(strcmp(netkind_code((netkind_t)k), "?") != 0);
}

static void test_av(void) {
    static const struct { const char *name; const char *vendor; } T[] = {
        { "Kaspersky Anti-Virus Personal Root Certificate", "kaspersky" },
        { "AO Kaspersky Lab", "kaspersky" },
        { "ESET SSL Filter CA", "eset" },
        { "ESET, spol. s r. o.", "eset" },
        { "Avast Web/Mail Shield Root", "avast" },
        { "AVG Web/Mail Shield Root", "avg" },
        { "Bitdefender Personal CA.Net-Defender", "bitdefender" },
        { "Norton Web/Mail Shield Root", "norton" },
        { "Gen Digital Inc.", "norton" },
        { "Symantec Corporation", "norton" },
        { "McAfee, Inc.", "mcafee" },
        { "Sophos Home Web Protection", "sophos_home" },
        { "Doctor Web, Ltd.", "drweb" },
        { "Dr.Web SpIDer Gate", "drweb" },
        { "G DATA Mail Security Root", "gdata" },
        { "Trend Micro Inc.", "trendmicro" },
        { "F-Secure Corporation", "fsecure" },
        { "WithSecure Oyj", "fsecure" },
        { "Avira Operations GmbH", "avira" },
        { "kaspersky", "kaspersky" },
        { "x-KASPERSKY-y", "kaspersky" },
        /* not antivirus */
        { "Sophos SSL CA_C123", NULL },          /* a Sophos firewall */
        { "MEB SERTIFIKA", NULL },
        { "Fortinet", NULL },
        { "FortiGate CA", NULL },
        { "DigiCert Global Root G2", NULL },
        { "GTS Root R1", NULL },
        { "preset reset", NULL },                 /* "eset" inside words */
        { "Kasperskyish", NULL },
        { "avgx", NULL },
        { "mavast", NULL },
        { "", NULL },
        { "G", NULL },
    };
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        int v = netkind_av_match(T[i].name);
        const char *got = netkind_av_name(v);
        checks++;
        if (T[i].vendor ? (!got || strcmp(got, T[i].vendor) != 0) : v != -1) {
            fails++;
            printf("FAIL av \"%s\" -> %s (want %s)\n", T[i].name, got ? got : "none",
                   T[i].vendor ? T[i].vendor : "none");
        }
    }
    CHECK(netkind_av_match(NULL) == -1);
    CHECK(netkind_av_name(-1) == NULL && netkind_av_name(netkind_av_count()) == NULL);
    CHECK(netkind_av_count() == 13);
}

static void test_date(void) {
    static const struct { const char *s; long long want; } OK[] = {
        { "Sun, 06 Nov 1994 08:49:37 GMT", 784111777LL },
        { "Sunday, 06-Nov-94 08:49:37 GMT", 784111777LL },
        { "Sun Nov  6 08:49:37 1994", 784111777LL },
        { "Thu, 01 Jan 1970 00:00:00 GMT", 0LL },
        { "Sun, 06 Dec 2026 12:00:00 GMT", 1796558400LL },
        { "Tue, 29 Feb 2028 23:59:59 GMT", 1835481599LL },
        { "Fri, 31 Dec 9999 23:59:59 GMT", 253402300799LL },
        { "Wed, 6 Nov 2024 01:02:03 GMT", 1730854923LL },      /* one-digit day tolerated */
        { "  Sun, 06 Nov 1994 08:49:37 GMT  ", 784111777LL },
        { "sun, 06 nov 1994 08:49:37 gmt", 784111777LL },
        { "Monday, 01-Jan-01 00:00:00 GMT", 978307200LL },     /* 2-digit year < 70 = 20xx */
    };
    static const char *const BAD[] = {
        "", "x", "GMT", "Sun, 06 Nov 1994", "Sun, 06 Nov 1994 08:49:37", "Sun, 06 Nov 1994 08:49:37 UTC",
        "Sun, 06 Nov 1994 08:49:37 GMTX", "Sun, 32 Nov 1994 08:49:37 GMT", "Sun, 31 Nov 1994 08:49:37 GMT",
        "Sun, 29 Feb 2100 08:49:37 GMT", "Sun, 00 Nov 1994 08:49:37 GMT", "Sun, 06 Xyz 1994 08:49:37 GMT",
        "Sun, 06 Nov 1969 08:49:37 GMT", "Sun, 06 Nov 19944 08:49:37 GMT", "Sun, 06 Nov 994 08:49:37 GMT",
        "Sun, 06 Nov 1994 24:00:00 GMT", "Sun, 06 Nov 1994 23:60:00 GMT", "Sun, 06 Nov 1994 23:59:61 GMT",
        "Sun, 06 Nov 1994 8:49:37 GMT", "Sun, 06 Nov 1994 08:49:7 GMT", "Sun 06 Nov 1994 08:49:37 GMT",
        "Sun, 006 Nov 1994 08:49:37 GMT", "Sun,06Nov1994 08:49:37 GMT", "Sunday, 06-Nov-1994 08:49:37 GMT",
        "Sun Nov  6 08:49:37", "Sun Nov  6 08:49:37 94", "Sun Nov 6 08:49:37 1994 extra",
        "Sun, 06 Nov 1994 08:49:37 GMT                                         padding",
        "Su, 06 Nov 1994 08:49:37 GMT", "Sundayyyyy, 06 Nov 1994 08:49:37 GMT", "1, 06 Nov 1994 08:49:37 GMT",
        "Sun, -6 Nov 1994 08:49:37 GMT", "Sun, 06 Nov +994 08:49:37 GMT", "Sun, 06 No",
        "Sun, 06 Nov 1994 08:49:37 G", "Sun, 06 Nov 1994 08:49:37 GM", "Sun Nov",
        "Sun, 06 Nov 1994 08:49:37 GMT\x01", "\xff\xfe\xfd\xfc\xfb\xfa\xf9\xf8\xf7\xf6\xf5\xf4\xf3\xf2\xf1\xf0\xef\xee\xed\xec",
    };
    for (size_t i = 0; i < sizeof(OK) / sizeof(OK[0]); i++) {
        long long t = -1;
        int r = netkind_http_date(OK[i].s, &t);
        checks++;
        if (!r || t != OK[i].want) {
            fails++;
            printf("FAIL date \"%s\" -> %d %lld (want %lld)\n", OK[i].s, r, t, OK[i].want);
        }
    }
    for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); i++) {
        long long t = 12345;
        int r = netkind_http_date(BAD[i], &t);
        checks++;
        if (r || t != 12345) {
            fails++;
            printf("FAIL bad date #%u accepted (%lld)\n", (unsigned)i, t);
        }
    }
    CHECK(netkind_http_date(NULL, NULL) == 0);
    {
        long long t;
        CHECK(netkind_http_date(NULL, &t) == 0);
        CHECK(netkind_http_date("Sun, 06 Nov 1994 08:49:37 GMT", NULL) == 0);
    }
    /* fuzz-like: every prefix of good dates, every single-byte change, and
     * pseudo-random strings must never crash and never give a value outside
     * the parser's range (run it under ASan) */
    {
        char buf[80];
        unsigned x = 12345u;
        for (size_t i = 0; i < sizeof(OK) / sizeof(OK[0]); i++) {
            size_t n = strlen(OK[i].s);
            for (size_t k = 0; k <= n; k++) {
                long long t = 0;
                memcpy(buf, OK[i].s, k);
                buf[k] = 0;
                if (netkind_http_date(buf, &t)) CHECK(t >= 0 && t <= 253402300799LL);
            }
            for (size_t k = 0; k < n; k++)
                for (int c = 0; c < 256; c += 7) {
                    long long t = 0;
                    memcpy(buf, OK[i].s, n + 1);
                    buf[k] = (char)(c ? c : 1);
                    if (netkind_http_date(buf, &t)) CHECK(t >= 0 && t <= 253402300799LL);
                }
        }
        for (int round = 0; round < 200000; round++) {
            long long t = 0;
            int n;
            x = x * 1103515245u + 12345u;
            n = (int)((x >> 16) % 70u);
            for (int k = 0; k < n; k++) {
                static const char pool[] = "SunMoTeWdhFriaJbpyJlgOcNvD ,:-0123456789GMT\x80";
                x = x * 1103515245u + 12345u;
                buf[k] = pool[(x >> 16) % (sizeof(pool) - 1)];
            }
            buf[n] = 0;
            if (netkind_http_date(buf, &t)) CHECK(t >= 0 && t <= 253402300799LL);
        }
    }
    CHECK(netkind_clock(1000000, 1000000) == NK_CLOCK_OK);
    CHECK(netkind_clock(1000000 + NETKIND_CLOCK_MAX_SKEW, 1000000) == NK_CLOCK_OK);
    CHECK(netkind_clock(1000000 + NETKIND_CLOCK_MAX_SKEW + 1, 1000000) == NK_CLOCK_OFF);
    CHECK(netkind_clock(1000000, 1000000 + NETKIND_CLOCK_MAX_SKEW + 1) == NK_CLOCK_OFF);
    CHECK(netkind_clock(0, 253402300799LL) == NK_CLOCK_OFF);
}

static void test_proxy(void) {
    static const struct { const char *s; int want; } P[] = {
        { "127.0.0.1:8080", 1 },
        { "localhost:10808", 1 },
        { "LocalHost:1", 1 },
        { "[::1]:8080", 1 },
        { "http=127.0.0.1:8080;https=127.0.0.1:8080", 1 },
        { "http=127.0.0.1:8080 https=127.0.0.2:8443", 1 },
        { "socks=127.0.0.1:1080", 1 },
        { "http://127.0.0.1:3128", 1 },
        { "127.0.0.1", 1 },
        { "proxy.meb.k12.tr:8080", 0 },
        { "10.0.0.1:3128", 0 },
        { "http=127.0.0.1:8080;https=10.1.1.1:8080", 0 },
        { "127.0.0.1.evil.com:80", 0 },
        { "localhost.evil.com:80", 0 },
        { "1270.0.0.1:80", 0 },
        { "127.0.0.1234:80", 0 },
        { "127..0.1:80", 0 },
        { "127.0.0:80", 0 },
        { "[::2]:80", 0 },
        { "user@127.0.0.1:80", 1 },
        { "", -1 },
        { ";;  ;", -1 },
        { "http=", -1 },
        { "[::1", -1 },
        { ":8080", -1 },
    };
    static const struct { const char *s; int want; } U[] = {
        { "http://127.0.0.1:8000/proxy.pac", 1 },
        { "HTTP://localhost/x.pac", 1 },
        { "http://[::1]:9/p.pac", 1 },
        { "http://127.0.0.1/p.pac?x=wpad.example.com", 1 },
        { "http://wpad.school.local/wpad.dat", 0 },
        { "https://pac.example.com/p.pac", 0 },
        { "file://C:/p.pac", 0 },
        { "127.0.0.1/p.pac", 0 },
        { "http://", 0 },
        { "h", 0 },
        { "", 0 },
    };
    for (size_t i = 0; i < sizeof(P) / sizeof(P[0]); i++) {
        int r = netkind_proxy_list_local(P[i].s);
        checks++;
        if (r != P[i].want) { fails++; printf("FAIL proxy \"%s\" -> %d (want %d)\n", P[i].s, r, P[i].want); }
    }
    for (size_t i = 0; i < sizeof(U) / sizeof(U[0]); i++) {
        int r = netkind_pac_url_local(U[i].s);
        checks++;
        if (r != U[i].want) { fails++; printf("FAIL pac \"%s\" -> %d (want %d)\n", U[i].s, r, U[i].want); }
    }
    CHECK(netkind_proxy_list_local(NULL) == -1);
    CHECK(netkind_pac_url_local(NULL) == 0);
}

int main(void) {
    test_rows();
    test_allowed();
    test_av();
    test_date();
    test_proxy();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
