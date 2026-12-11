/* Tests the network-kind verdict and its pure helpers in src/app/netkind.c. */
#include <stdio.h>
#include <string.h>
#include "netkind.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* control-site shorthands: { https, cert_flags, root, av, dns_poison, issuer_id }
 * (op is filled in by the table runner: every site its own operator unless
 * the row says sites 0 and 1 share one) */
#define S_OK(root)               { DIAG_HTTPS_OK, 0, root, -1, 0, 0, 0 }
#define S_OKI(root, iss)         { DIAG_HTTPS_OK, 0, root, -1, 0, iss, 0 }
#define S_OK_AV(v)               { DIAG_HTTPS_OK, 0, NK_ROOT_AV, v, 0, 0xA0, 0 }
#define S_CERT(fl, root, iss)    { DIAG_HTTPS_CERT, fl, root, -1, 0, iss, 0 }
#define S_CERT_AV(fl, v)         { DIAG_HTTPS_CERT, fl, NK_ROOT_AV, v, 0, 0xA0, 0 }
#define S_CERT_POISON(fl, root, iss) { DIAG_HTTPS_CERT, fl, root, -1, 1, iss, 0 }
#define S_FAIL(kind)             { kind, 0, NK_ROOT_NONE, -1, 0, 0, 0 }
#define TMO S_FAIL(DIAG_HTTPS_TIMEOUT)

typedef struct {
    const char *what;
    int captive, clock, autodetect, pac, manual, local, unknown, net_up, same_op01;
    int nctl;
    nk_site_t ctl[NETKIND_MAX_CTL];
    netkind_t want;
    unsigned hint;                 /* expected netkind_hint, ~0u = not checked */
} row_t;

#define PUB NK_ROOT_PUBLIC
#define FOR NK_ROOT_FOREIGN
#define UNK NK_ROOT_UNKNOWN
#define NONE NK_ROOT_NONE
#define CA  DIAG_CERT_UNKNOWN_CA
#define CN  DIAG_CERT_NAME
#define DT  DIAG_CERT_DATE
#define OP  NK_CAPTIVE_OPEN
#define PO  NK_CAPTIVE_PORTAL
#define CK  NK_CLOCK_OK
#define X   0x1111ULL               /* an interceptor's issuer */
#define G   0x2222ULL               /* three different public issuers */
#define M   0x3333ULL
#define A   0x4444ULL
#define ANY (~0u)
#define ODD NK_HINT_CERT_ODD

/*                 captive clock auto pac man local unk up same */
static const row_t ROWS[] = {
    /* ordinary home networks */
    { "home, all fine", OP, CK, 1, 0, 0, 0, 0, 1, 0, 3, { S_OKI(PUB, G), S_OKI(PUB, M), S_OKI(PUB, A) }, NET_OPEN, 0 },
    { "home, captive check not run", 0, 0, 0, 0, 0, 0, 0, 1, 0, 2, { S_OK(PUB), S_OK(PUB) }, NET_OPEN, 0 },
    { "home with Kaspersky HTTPS scanning", OP, CK, 1, 0, 0, 0, 0, 1, 0, 3,
      { S_OK_AV(0), S_OK_AV(0), S_OK_AV(0) }, NET_INTERCEPT_LOCAL_AV, 0 },
    { "Kaspersky + one site excluded from scanning", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_OK_AV(0), S_OKI(PUB, M), S_OK_AV(0) }, NET_INTERCEPT_LOCAL_AV, 0 },
    { "local filter seen, two sites foreign with one issuer: local wins (fails open)", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_OK_AV(1), S_OKI(FOR, X), S_OKI(FOR, X) }, NET_INTERCEPT_LOCAL_AV, ANY },
    { "local filter root not trusted by WinHTTP: refused, vendor issuer", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT_AV(CA, 2), S_CERT_AV(CA, 2), S_CERT_AV(CA, 2) }, NET_INTERCEPT_LOCAL_AV, 0 },
    { "ISP DNS block page on every control site, one issuer: poisoned, not interception", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT_POISON(CN | CA, FOR, X), S_CERT_POISON(CN | CA, FOR, X), S_CERT_POISON(CN | CA, FOR, X) },
      NET_UNKNOWN, ODD },
    { "ISP DNS block page on one control site, the others fine", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT_POISON(CN, UNK, X), S_OKI(PUB, M), S_OKI(PUB, A) }, NET_OPEN, ODD },
    { "proxy configured but direct works", OP, CK, 1, 1, 1, 0, 0, 1, 0, 2, { S_OK(PUB), S_OK(PUB) }, NET_OPEN, 0 },
    { "proxy configured, one control site works", OP, CK, 0, 0, 1, 0, 0, 1, 0, 2, { S_OK(PUB), TMO }, NET_OPEN, 0 },
    { "everything times out", 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, { TMO, TMO }, NET_UNKNOWN, 0 },
    { "everything times out, auto-detect ticked (Windows default)", 0, 0, 1, 0, 0, 0, 0, 0, 0, 2, { TMO, TMO },
      NET_UNKNOWN, 0 },
    { "everything resets", OP, CK, 0, 0, 0, 0, 0, 1, 0, 2,
      { S_FAIL(DIAG_HTTPS_RESET), S_FAIL(DIAG_HTTPS_RESET) }, NET_UNKNOWN, 0 },
    { "no names resolve", 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, { S_FAIL(DIAG_HTTPS_NAME), S_FAIL(DIAG_HTTPS_NAME) },
      NET_UNKNOWN, 0 },
    { "local proxy tool left behind, nothing works", 0, 0, 0, 0, 0, 1, 0, 1, 0, 2,
      { S_FAIL(DIAG_HTTPS_CONNECT), S_FAIL(DIAG_HTTPS_CONNECT) }, NET_UNKNOWN, 0 },
    { "no control sites at all", OP, CK, 0, 1, 1, 0, 0, 1, 0, 0, { { 0 } }, NET_UNKNOWN, ANY },
    { "no control sites, portal", PO, 0, 0, 0, 0, 0, 0, 1, 0, 0, { { 0 } }, NET_CAPTIVE, 0 },
    { "one site works, one site's chain is public with a wrong name", OP, CK, 0, 0, 0, 0, 0, 1, 0, 2,
      { S_OK(PUB), S_CERT(CN, PUB, G) }, NET_OPEN, 0 },

    /* the reviewer's list (M2) */
    { "3 public + 1 foreign: one odd site never decides", OP, CK, 0, 0, 0, 0, 0, 1, 0, 4,
      { S_OKI(PUB, G), S_OKI(PUB, M), S_OKI(PUB, A), S_OKI(FOR, X) }, NET_OPEN, ODD },
    { "one control site only, certificate refused", OP, CK, 0, 0, 0, 0, 0, 1, 0, 1, { S_CERT(CA, FOR, X) },
      NET_UNKNOWN, ODD },
    { "root update disabled: every site UNKNOWN_CA over partial chains, real (different) issuers",
      OP, CK, 0, 0, 0, 0, 0, 1, 0, 3, { S_CERT(CA, UNK, G), S_CERT(CA, UNK, M), S_CERT(CA, UNK, A) },
      NET_UNKNOWN, ODD },
    { "every site refused, one issuer", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CA, FOR, X), S_CERT(CA, FOR, X), S_CERT(CA, UNK, X) }, NET_MANAGED_INTERCEPT, 0 },
    { "two sites answer over one FOREIGN issuer, one public (exempted)", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_OKI(FOR, X), S_OKI(PUB, M), S_OKI(FOR, X) }, NET_MANAGED_INTERCEPT, 0 },
    { "one issuer, root list missing, sites answered: not decidable", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_OKI(UNK, X), S_OKI(UNK, X), S_OKI(UNK, X) }, NET_OPEN, 0 },
    { "one issuer + a vendor match: local filter", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CA, FOR, X), S_CERT(CA, FOR, X), S_CERT_AV(CA, 13) }, NET_INTERCEPT_LOCAL_AV, ANY },
    /* accepted: no method helps before the login; the wiring re-checks */
    { "undetected portal: one self-signed issuer on every site", NK_CAPTIVE_UNKNOWN, 0, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CA | CN, FOR, X), S_CERT(CA | CN, FOR, X), S_CERT(CA | CN, FOR, X) }, NET_MANAGED_INTERCEPT, 0 },
    /* only trust errors (UNKNOWN_CA, INVALID) make a pair: no root list
     * (Windows 7, root update off) behind a box that answers every 443
     * connection with one valid public certificate for another name */
    { "no root list, one public cert for another name on every site: NAME only", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CN, UNK, X), S_CERT(CN, UNK, X), S_CERT(CN, UNK, X) }, NET_UNKNOWN, ODD },
    { "NAME only, same issuer, a fourth site answers", OP, CK, 0, 0, 0, 0, 0, 1, 0, 4,
      { S_CERT(CN, UNK, X), S_CERT(CN, UNK, X), S_CERT(CN, UNK, X), S_OKI(PUB, A) }, NET_OPEN, ODD },
    { "UNKNOWN_CA | NAME, same issuer: still counts", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CA | CN, UNK, X), S_CERT(CA | CN, UNK, X), S_CERT(CA | CN, UNK, X) }, NET_MANAGED_INTERCEPT, 0 },
    { "INVALID, same issuer: counts", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(DIAG_CERT_INVALID, UNK, X), S_CERT(DIAG_CERT_INVALID, FOR, X), S_OKI(PUB, A) },
      NET_MANAGED_INTERCEPT, 0 },
    { "USAGE / REVOCATION / DATE only, same foreign issuer: never a pair", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(DIAG_CERT_USAGE, FOR, X), S_CERT(DIAG_CERT_REV_FAILED | DIAG_CERT_REVOKED, FOR, X),
        S_CERT(DT, UNK, X) }, NET_UNKNOWN, ODD },
    { "NAME only on one site + a trust error on another: no pair", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CN, UNK, X), S_CERT(CA, UNK, X), S_OKI(PUB, A) }, NET_OPEN, ODD },
    { "a NAME-only refusal over a FOREIGN root does not join an answered foreign site", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CN, FOR, X), S_OKI(FOR, X), S_OKI(PUB, A) }, NET_OPEN, ODD },
    /* stability (B9) */
    { "agreeing pair + one site timed out", OP, CK, 0, 0, 0, 0, 0, 1, 0, 4,
      { S_CERT(CA, FOR, X), TMO, S_CERT(CA, FOR, X), S_CERT(CA, FOR, X) }, NET_MANAGED_INTERCEPT, 0 },
    { "agreeing pair, the other two timed out", OP, CK, 0, 0, 0, 0, 0, 1, 0, 4,
      { TMO, S_OKI(FOR, X), TMO, S_CERT(CA, UNK, X) }, NET_MANAGED_INTERCEPT, 0 },
    { "one odd site, three time-outs", 0, 0, 0, 0, 0, 0, 0, 1, 0, 4, { S_OKI(FOR, X), TMO, TMO, TMO }, NET_OPEN, ODD },
    { "one refused site, three time-outs", 0, 0, 0, 0, 0, 0, 0, 1, 0, 4, { S_CERT(CA, FOR, X), TMO, TMO, TMO },
      NET_UNKNOWN, ODD },
    /* what a pair is not */
    { "same issuer, but one operator (sites 0 and 1)", OP, CK, 0, 0, 0, 0, 0, 1, 1, 3,
      { S_CERT(CA, FOR, X), S_CERT(CA, FOR, X), S_OKI(PUB, A) }, NET_OPEN, ODD },
    { "agreeing pair but only two control sites", OP, CK, 0, 0, 0, 0, 0, 1, 0, 2,
      { S_CERT(CA, FOR, X), S_CERT(CA, FOR, X) }, NET_UNKNOWN, ODD },
    { "two public sites share an issuer (one public CA)", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_OKI(PUB, G), S_OKI(PUB, G), S_OKI(PUB, A) }, NET_OPEN, 0 },
    { "public chains with wrong names, one issuer: never a pair", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CN, PUB, G), S_CERT(CN, PUB, G), S_CERT(CN, PUB, G) }, NET_UNKNOWN, 0 },
    { "certificates refused, issuer never seen", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CA, NONE, 0), S_CERT(CA, NONE, 0), S_CERT(CA, NONE, 0) }, NET_UNKNOWN, ODD },
    { "one refused + one answered over the same foreign issuer + one public", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CA, FOR, X), S_OKI(FOR, X), S_OKI(PUB, A) }, NET_MANAGED_INTERCEPT, 0 },
    { "one issuer, a refusal and an answer whose root is UNKNOWN", OP, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CA, UNK, X), S_OKI(UNK, X), S_OKI(PUB, A) }, NET_OPEN, ODD },

    /* captive portals */
    { "portal: redirect, HTTPS hijacked with its own cert", PO, CK, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(CA | CN, FOR, X), S_CERT(CA | CN, UNK, X), S_CERT(CA | CN, FOR, X) }, NET_CAPTIVE, 0 },
    { "portal: HTTPS silently dropped", PO, 0, 0, 0, 0, 0, 0, 1, 0, 2, { TMO, TMO }, NET_CAPTIVE, 0 },
    { "portal page but HTTPS works", PO, CK, 0, 0, 0, 0, 0, 1, 0, 2, { S_OK(PUB), S_OK(PUB) }, NET_OPEN, 0 },
    { "portal + date errors: portal first", PO, NK_CLOCK_OFF, 0, 0, 0, 0, 0, 1, 0, 2,
      { S_CERT(DT, PUB, G), S_CERT(DT, PUB, M) }, NET_CAPTIVE, 0 },

    /* clock */
    { "clock off, certificates expired", OP, NK_CLOCK_OFF, 0, 0, 0, 0, 0, 1, 0, 2,
      { S_CERT(DT, PUB, G), S_CERT(DT, PUB, M) }, NET_CLOCK, 0 },
    { "clock off, one date-invalid site", OP, NK_CLOCK_OFF, 0, 0, 0, 0, 0, 1, 0, 2,
      { S_CERT(DT, PUB, G), TMO }, NET_CLOCK, 0 },
    { "clock unknown, one date-invalid site: not enough", 0, NK_CLOCK_UNKNOWN, 0, 0, 0, 0, 0, 1, 0, 2,
      { S_CERT(DT, PUB, G), TMO }, NET_UNKNOWN, 0 },
    { "clock unknown, one date-invalid site, the other fine", 0, NK_CLOCK_UNKNOWN, 0, 0, 0, 0, 0, 1, 0, 2,
      { S_CERT(DT, PUB, G), S_OK(PUB) }, NET_OPEN, 0 },
    { "clock unknown, two date-invalid sites", 0, NK_CLOCK_UNKNOWN, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(DT, PUB, G), TMO, S_CERT(DT, PUB, M) }, NET_CLOCK, 0 },
    { "clock off but certificates fine", OP, NK_CLOCK_OFF, 0, 0, 0, 0, 0, 1, 0, 2, { S_OK(PUB), S_OK(PUB) },
      NET_OPEN, 0 },
    { "clock off, nothing answers", 0, NK_CLOCK_OFF, 0, 0, 0, 0, 0, 0, 0, 2, { TMO, TMO }, NET_UNKNOWN, 0 },
    { "clock off + foreign interceptor: clock first", OP, NK_CLOCK_OFF, 0, 0, 0, 0, 0, 1, 0, 3,
      { S_CERT(DT | CA, FOR, X), S_CERT(DT | CA, FOR, X), S_CERT(DT | CA, FOR, X) }, NET_CLOCK, 0 },
    { "clock known good, interceptor (root not installed) with expired certificates", OP, CK, 0, 0, 0, 0, 0, 1, 0,
      3, { S_CERT(DT | CA, FOR, X), S_CERT(DT | CA, FOR, X), S_CERT(DT | CA, FOR, X) }, NET_MANAGED_INTERCEPT, 0 },
    { "clock known good, date errors only over one foreign issuer: not a trust error", OP, CK, 0, 0, 0, 0, 0, 1, 0,
      3, { S_CERT(DT, FOR, X), S_CERT(DT, FOR, X), S_CERT(DT, FOR, X) }, NET_UNKNOWN, ODD },

    /* managed proxy */
    { "manual proxy, network up, direct 443 times out", NK_CAPTIVE_UNKNOWN, 0, 0, 0, 1, 0, 0, 1, 0, 2, { TMO, TMO },
      NET_MANAGED_PROXY, 0 },
    { "PAC, network up, direct 443 refused / reset", NK_CAPTIVE_UNKNOWN, 0, 1, 1, 0, 0, 0, 1, 0, 2,
      { S_FAIL(DIAG_HTTPS_CONNECT), S_FAIL(DIAG_HTTPS_RESET) }, NET_MANAGED_PROXY, 0 },
    { "leftover remote proxy, line down (M1)", NK_CAPTIVE_UNKNOWN, 0, 0, 0, 1, 0, 0, 0, 0, 2, { TMO, TMO },
      NET_UNKNOWN, NK_HINT_PROXY_UNPROVEN },
    { "leftover PAC, Wi-Fi not up yet: names fail", 0, 0, 0, 1, 0, 0, 0, 0, 0, 2,
      { S_FAIL(DIAG_HTTPS_NAME), S_FAIL(DIAG_HTTPS_NAME) }, NET_UNKNOWN, NK_HINT_PROXY_UNPROVEN },
    { "proxy, network up, only name failures: not enough", OP, 0, 0, 1, 1, 0, 0, 1, 0, 2,
      { S_FAIL(DIAG_HTTPS_NAME), S_FAIL(DIAG_HTTPS_NAME) }, NET_UNKNOWN, NK_HINT_PROXY_UNPROVEN },
    { "proxy, one time-out, one name failure", OP, 0, 0, 0, 1, 0, 0, 1, 0, 2,
      { TMO, S_FAIL(DIAG_HTTPS_NAME) }, NET_UNKNOWN, NK_HINT_PROXY_UNPROVEN },
    { "proxy, one control site only", OP, 0, 0, 0, 1, 0, 0, 1, 0, 1, { TMO }, NET_UNKNOWN, NK_HINT_PROXY_UNPROVEN },
    { "proxy, but a public chain was reached directly", OP, CK, 0, 0, 1, 0, 0, 1, 0, 2,
      { S_CERT(CN, PUB, G), TMO }, NET_UNKNOWN, NK_HINT_PROXY_UNPROVEN },
    { "proxy is a local tool only", 0, 0, 0, 0, 0, 1, 0, 1, 0, 2, { TMO, TMO }, NET_UNKNOWN, 0 },
    { "unparseable proxy string only", 0, 0, 0, 0, 0, 0, 1, 1, 0, 2, { TMO, TMO }, NET_UNKNOWN,
      NK_HINT_PROXY_UNPARSED },
    { "proxy + portal page: portal first", PO, 0, 0, 0, 1, 0, 0, 1, 0, 2, { TMO, TMO }, NET_CAPTIVE, ANY },
};

static void test_rows(void) {
    for (size_t i = 0; i < sizeof(ROWS) / sizeof(ROWS[0]); i++) {
        const row_t *r = &ROWS[i];
        netkind_facts_t f;
        netkind_t got;
        unsigned hint;
        memset(&f, 0, sizeof(f));
        f.captive = r->captive;
        f.clock = r->clock;
        f.proxy_autodetect = r->autodetect;
        f.proxy_pac = r->pac;
        f.proxy_manual = r->manual;
        f.proxy_local = r->local;
        f.proxy_unknown = r->unknown;
        f.net_up = r->net_up;
        f.nctl = r->nctl;
        memcpy(f.ctl, r->ctl, sizeof(f.ctl));
        for (int k = 0; k < NETKIND_MAX_CTL; k++) f.ctl[k].op = k;
        if (r->same_op01) f.ctl[1].op = f.ctl[0].op;
        got = netkind_classify(&f);
        hint = netkind_hint(&f);
        checks++;
        if (got != r->want || (r->hint != ANY && hint != r->hint)) {
            fails++;
            printf("FAIL row %u \"%s\": %s hint 0x%x (want %s hint 0x%x)\n", (unsigned)i, r->what, netkind_code(got),
                   hint, netkind_code(r->want), r->hint);
        }
        /* the order of the control sites never matters */
        {
            netkind_facts_t g = f;
            for (int k = 0; k < f.nctl && f.nctl > 0; k++) g.ctl[k] = f.ctl[f.nctl - 1 - k];
            checks++;
            if (f.nctl > 0 && f.nctl <= NETKIND_MAX_CTL && netkind_classify(&g) != got) {
                fails++;
                printf("FAIL row %u \"%s\": reversed order gives %s\n", (unsigned)i, r->what,
                       netkind_code(netkind_classify(&g)));
            }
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
    /* exhaustive over small worlds: a single site never makes MANAGED_INTERCEPT,
     * and nothing ever gives MANAGED_PROXY without net_up */
    {
        static const int H[] = { DIAG_HTTPS_OK, DIAG_HTTPS_CERT, DIAG_HTTPS_TIMEOUT, DIAG_HTTPS_RESET,
                                 DIAG_HTTPS_NAME, DIAG_HTTPS_CONNECT };
        static const int R[] = { NK_ROOT_NONE, NK_ROOT_PUBLIC, NK_ROOT_FOREIGN, NK_ROOT_UNKNOWN };
        static const unsigned long long I[] = { 0, X, G };
        int bad_single = 0, bad_proxy = 0, cases = 0;
        for (int n = 1; n <= 4; n++) {
            /* sites 1..n-1 fixed per pass, site 0 varied; plus all-equal worlds */
            for (int h = 0; h < 6; h++)
                for (int ro = 0; ro < 4; ro++)
                    for (int is = 0; is < 3; is++)
                        for (int bg = 0; bg < 4; bg++)
                            for (int up = 0; up < 2; up++) {
                                netkind_facts_t f;
                                memset(&f, 0, sizeof(f));
                                f.nctl = n;
                                f.net_up = up;
                                f.proxy_manual = 1;
                                f.clock = NK_CLOCK_OK;
                                for (int k = 0; k < n; k++) {
                                    f.ctl[k].op = k;
                                    f.ctl[k].av = -1;
                                    f.ctl[k].https = DIAG_HTTPS_TIMEOUT;
                                    f.ctl[k].issuer_id = (unsigned long long)(k + 100);   /* all different */
                                    if (bg == 1) { f.ctl[k].https = DIAG_HTTPS_OK; f.ctl[k].root = NK_ROOT_PUBLIC; }
                                    if (bg == 2) { f.ctl[k].https = DIAG_HTTPS_CERT; f.ctl[k].root = NK_ROOT_UNKNOWN;
                                                   f.ctl[k].cert_flags = DIAG_CERT_UNKNOWN_CA; }
                                    if (bg == 3) { f.ctl[k].https = DIAG_HTTPS_NAME; }
                                }
                                f.ctl[0].https = H[h];
                                f.ctl[0].root = R[ro];
                                f.ctl[0].issuer_id = I[is];
                                if (H[h] == DIAG_HTTPS_CERT) f.ctl[0].cert_flags = DIAG_CERT_UNKNOWN_CA;
                                cases++;
                                if (netkind_classify(&f) == NET_MANAGED_INTERCEPT) bad_single++;
                                if (!up && netkind_classify(&f) == NET_MANAGED_PROXY) bad_proxy++;
                            }
        }
        printf("  exhaustive: %d worlds, single-site interception %d, proxy without net_up %d\n", cases, bad_single,
               bad_proxy);
        CHECK(bad_single == 0 && bad_proxy == 0);
    }
}

#undef PUB
#undef FOR
#undef UNK
#undef NONE
#undef CA
#undef CN
#undef DT
#undef OP
#undef PO
#undef CK
#undef X
#undef G
#undef M
#undef A
#undef ANY
#undef ODD
#undef TMO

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
    CHECK(strcmp(netkind_code(NET_INTERCEPT_LOCAL_AV), "local_filter") == 0);
}

static void test_operator(void) {
    CHECK(netkind_same_operator("www.google.com", "mail.google.com"));
    CHECK(netkind_same_operator("www.google.com", "GOOGLE.COM."));
    CHECK(netkind_same_operator("google.com", "google.com"));
    CHECK(!netkind_same_operator("www.google.com", "www.microsoft.com"));
    CHECK(!netkind_same_operator("www.apple.com", "www.microsoft.com"));
    CHECK(!netkind_same_operator("agoogle.com", "google.com"));
    CHECK(!netkind_same_operator("", "google.com"));
    CHECK(!netkind_same_operator(NULL, "google.com"));
    CHECK(!netkind_same_operator("com", "google.com"));
    CHECK(netkind_same_operator("localhost", "localhost"));
}

/* every combination of certificate flags on 4 sites of 4 operators with one
 * issuer and a non-public root: managed only with a trust flag (UNKNOWN_CA or
 * INVALID) on at least two of them, or answered over a FOREIGN root */
static void test_trust_flags(void) {
    int bad = 0, cases = 0;
    for (unsigned fl = 1; fl <= DIAG_CERT_ANY; fl++)
        for (int root = NK_ROOT_FOREIGN; root <= NK_ROOT_UNKNOWN; root++)
            for (int ntrust = 0; ntrust <= 4; ntrust++) {
                netkind_facts_t f;
                int want;
                memset(&f, 0, sizeof(f));
                f.nctl = 4;
                f.clock = NK_CLOCK_OK;
                f.captive = NK_CAPTIVE_OPEN;
                for (int k = 0; k < 4; k++) {
                    f.ctl[k].https = DIAG_HTTPS_CERT;
                    f.ctl[k].root = root;
                    f.ctl[k].av = -1;
                    f.ctl[k].op = k;
                    f.ctl[k].issuer_id = 0x5555;
                    /* the first ntrust sites keep fl, the rest lose the trust bits */
                    f.ctl[k].cert_flags = k < ntrust ? fl : (fl & ~(DIAG_CERT_UNKNOWN_CA | DIAG_CERT_INVALID));
                    if (f.ctl[k].cert_flags == 0) f.ctl[k].cert_flags = DIAG_CERT_NAME;
                }
                want = (fl & (DIAG_CERT_UNKNOWN_CA | DIAG_CERT_INVALID)) && ntrust >= 2;
                cases++;
                if ((netkind_classify(&f) == NET_MANAGED_INTERCEPT) != want) bad++;
            }
    printf("  trust flags: %d worlds, %d wrong\n", cases, bad);
    CHECK(bad == 0);
}

static void test_resolver(void) {
    static const struct { unsigned char a[4]; int local; } V4[] = {
        { { 192, 168, 1, 1 }, 1 },   { { 192, 168, 255, 255 }, 1 }, { { 10, 0, 0, 1 }, 1 },
        { { 10, 255, 255, 254 }, 1 }, { { 172, 16, 0, 1 }, 1 },     { { 172, 31, 255, 1 }, 1 },
        { { 169, 254, 1, 1 }, 1 },   { { 127, 0, 0, 1 }, 1 },       { { 127, 53, 0, 9 }, 1 },
        { { 0, 0, 0, 0 }, 1 },
        { { 8, 8, 8, 8 }, 0 },       { { 1, 1, 1, 1 }, 0 },         { { 195, 175, 39, 39 }, 0 },
        { { 172, 15, 255, 255 }, 0 }, { { 172, 32, 0, 1 }, 0 },     { { 192, 169, 1, 1 }, 0 },
        { { 192, 167, 1, 1 }, 0 },   { { 169, 253, 1, 1 }, 0 },     { { 11, 0, 0, 1 }, 0 },
        { { 100, 64, 0, 1 }, 0 },    { { 100, 127, 255, 1 }, 0 },   /* carrier CGNAT: beyond the line */
        { { 126, 255, 255, 255 }, 0 }, { { 128, 0, 0, 1 }, 0 },
    };
    static const struct { unsigned char a[16]; int local; } V6[] = {
        { { 0 }, 1 },                                                                  /* :: */
        { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }, 1 },                    /* ::1 */
        { { 0xfc, 0 }, 1 }, { { 0xfd, 0x12, 0x34 }, 1 },                              /* ULA */
        { { 0xfe, 0x80 }, 1 }, { { 0xfe, 0xbf, 0xff }, 1 },                           /* link-local */
        { { 0xfe, 0xc0, 0, 0, 0, 0, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 1 }, 1 },        /* fec0:0:0:ffff::1 */
        { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 192, 168, 0, 1 }, 1 },          /* ::ffff:192.168.0.1 */
        { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 8, 8, 4, 4 }, 0 },              /* ::ffff:8.8.4.4 */
        { { 0x20, 0x01, 0x48, 0x60, 0x48, 0x60, 0, 0, 0, 0, 0, 0, 0, 0, 0x88, 0x88 }, 0 },  /* 2001:4860:4860::8888 */
        { { 0xfb, 0xff }, 0 }, { { 0xfe, 0x7f }, 0 },                                 /* just outside */
        { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2 }, 0 },                    /* ::2 */
        { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 0 },                    /* ::100 */
    };
    for (size_t i = 0; i < sizeof(V4) / sizeof(V4[0]); i++) {
        checks++;
        if (netkind_resolver_local(4, V4[i].a) != V4[i].local) {
            fails++;
            printf("FAIL resolver %u.%u.%u.%u (want %d)\n", V4[i].a[0], V4[i].a[1], V4[i].a[2], V4[i].a[3],
                   V4[i].local);
        }
    }
    for (size_t i = 0; i < sizeof(V6) / sizeof(V6[0]); i++) {
        checks++;
        if (netkind_resolver_local(6, V6[i].a) != V6[i].local) {
            fails++;
            printf("FAIL resolver v6 row %u (want %d)\n", (unsigned)i, V6[i].local);
        }
    }
    CHECK(netkind_resolver_local(4, NULL) == 1);
    CHECK(netkind_resolver_local(5, V4[10].a) == 1);
    CHECK(netkind_resolver_local(0, V4[10].a) == 1);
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
        { "McAfee, Inc.", "mcafee" },
        { "Sophos Home Web Protection", "sophos_home" },
        { "Doctor Web, Ltd.", "drweb" },
        { "Dr.Web SpIDer Gate", "drweb" },
        { "G DATA Mail Security Root", "gdata" },
        { "Trend Micro Inc.", "trendmicro" },
        { "F-Secure Corporation", "fsecure" },
        { "WithSecure Oyj", "fsecure" },
        { "Avira Operations GmbH", "avira" },
        { "AdGuard Personal CA", "adguard" },
        { "Qustodio Root CA", "qustodio" },
        { "Net Nanny Root", "netnanny" },
        { "NetNanny", "netnanny" },
        { "COMODO Internet Security", "comodo" },
        { "Xcitium", "comodo" },
        { "Panda Security", "panda" },
        { "kaspersky", "kaspersky" },
        { "x-KASPERSKY-y", "kaspersky" },
        /* not local software */
        { "Symantec Corporation", NULL },         /* mostly corporate gateways now */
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
        { "pandas", NULL },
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
    CHECK(netkind_av_count() == 18);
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
        { "evil.com?@127.0.0.1:80", 0 },       /* the '@' is past the authority */
        { "evil.com#@127.0.0.1:80", 0 },
        { "", -1 },
        { ";;  ;", -1 },
        { "http=", -1 },
        { "[::1", -1 },
        { ":8080", -1 },
        /* M5: one unparseable entry makes the whole list unparseable, wherever
         * it stands - neither a local nor a remote claim comes from it */
        { "[;evil.com:80", -1 },
        { "evil.com:80;[", -1 },
        { "127.0.0.1:80;[", -1 },
        { "[;127.0.0.1:80", -1 },
        { "http=;https=127.0.0.1:80", -1 },
        { "evil.com:80;http=", -1 },
    };
    static const struct { const char *s; int want; } U[] = {
        { "http://127.0.0.1:8000/proxy.pac", 1 },
        { "HTTP://localhost/x.pac", 1 },
        { "http://[::1]:9/p.pac", 1 },
        { "http://127.0.0.1/p.pac?x=wpad.example.com", 1 },
        { "http://127.0.0.1?@evil.com/", 1 },  /* host is 127.0.0.1, "@evil.com" is the query */
        { "http://user@127.0.0.1/p.pac", 1 },
        { "http://wpad.school.local/wpad.dat", 0 },
        { "https://pac.example.com/p.pac", 0 },
        { "file://C:/p.pac", 0 },
        { "ftp://127.0.0.1/p.pac", 0 },
        /* M4: the authority ends at '/', '?', '#', '\\' */
        { "http://evil.com?@127.0.0.1/", 0 },
        { "http://evil.com#@127.0.0.1/", 0 },
        { "http://evil.com\\@127.0.0.1/", 0 },
        { "http://evil.com/@127.0.0.1/", 0 },
        { "http://evil.com?x@localhost/", 0 },
        /* unparseable: -1 (the caller: proxy_unknown) */
        { "127.0.0.1/p.pac", -1 },
        { "http://", -1 },
        { "http:///p.pac", -1 },
        { "http://[::1/p.pac", -1 },
        { "h", -1 },
        { "", -1 },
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
    CHECK(netkind_pac_url_local(NULL) == -1);
    /* M5, the caller's side: proxy_unknown alone is neither a managed proxy
     * nor a local tool, whatever the control sites did */
    {
        netkind_facts_t f;
        memset(&f, 0, sizeof(f));
        f.proxy_unknown = 1;
        f.net_up = 1;
        f.nctl = 3;
        for (int i = 0; i < 3; i++) { f.ctl[i].https = DIAG_HTTPS_TIMEOUT; f.ctl[i].av = -1; f.ctl[i].op = i; }
        CHECK(netkind_classify(&f) == NET_UNKNOWN);
        CHECK(netkind_hint(&f) == NK_HINT_PROXY_UNPARSED);
        f.proxy_manual = 1;           /* a parsed remote entry elsewhere still counts */
        CHECK(netkind_classify(&f) == NET_MANAGED_PROXY);
    }
}

int main(void) {
    test_rows();
    test_allowed();
    test_operator();
    test_resolver();
    test_trust_flags();
    test_av();
    test_date();
    test_proxy();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
