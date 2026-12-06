/* Tests the site-diagnosis classifier in src/app/diag.c (pure logic). */
#include <stdio.h>
#include "diag.h"

static int fails;

static void expect2(int sys_n, int sys_bogus, int clean_n, int tried, int tcp, int https,
                    int fail, unsigned cf, diag_t want) {
    diag_facts_t f = { sys_n, sys_bogus, clean_n, tried, tcp, https, fail, cf };
    diag_t got = diag_classify(&f);
    if (got != want) {
        printf("FAIL sys=%d/%d clean=%d tcp=%d/%d https=%d fail=%s cert=0x%x -> %s (want %s)\n",
               sys_n, sys_bogus, clean_n, tcp, tried, https, diag_https_code((diag_https_t)fail), cf,
               diag_code(got), diag_code(want));
        fails++;
    }
}

static void expect(int sys_n, int sys_bogus, int clean_n, int tried, int tcp, int https, diag_t want) {
    expect2(sys_n, sys_bogus, clean_n, tried, tcp, https, DIAG_HTTPS_OK, 0, want);
}

static void cls(unsigned long err, unsigned long sec, diag_https_t want, unsigned want_cf) {
    unsigned cf = 0xdead;
    diag_https_t got = diag_https_class(err, sec, &cf);
    if (got != want || cf != want_cf) {
        printf("FAIL class err=%lu sec=0x%lx -> %s 0x%x (want %s 0x%x)\n", err, sec, diag_https_code(got), cf,
               diag_https_code(want), want_cf);
        fails++;
    }
}

int main(void) {
    /* the 2.1 table: callers that do not know the failure reason */
    expect(2, 0, 2, 0, 0, 1, DIAG_OK);           /* opens, nothing else matters      */
    expect(1, 1, 1, 0, 0, 1, DIAG_OK);           /* opens thanks to TurkishDPI       */
    expect(0, 0, 0, 0, 0, 0, DIAG_NO_DNS);       /* nobody knows the name            */
    expect(1, 1, 2, 2, 0, 0, DIAG_IP_BLOCK);     /* forged DNS and the real IP dead  */
    expect(2, 0, 2, 2, 0, 0, DIAG_IP_BLOCK);     /* real IPs, no TCP                 */
    expect(1, 1, 2, 1, 1, 0, DIAG_DNS_POISON);   /* block page from ISP, TCP fine    */
    expect(0, 0, 2, 1, 1, 0, DIAG_DNS_POISON);   /* ISP returns nothing              */
    expect(2, 0, 2, 1, 1, 0, DIAG_TLS_BLOCK);    /* DNS fine, TCP fine, TLS cut: SNI */
    expect(2, 1, 2, 1, 1, 0, DIAG_TLS_BLOCK);    /* one bogus among real answers     */
    expect(2, 0, 0, 0, 0, 0, DIAG_TLS_BLOCK);    /* nothing tried: no IP verdict     */

    /* 2.2: the failure reason is known */
    /* Turkish block page: WinHTTP went to the forged address, got a certificate
     * for another name - DNS poisoning, decided before the certificate */
    expect2(1, 1, 2, 1, 1, 0, DIAG_HTTPS_CERT, DIAG_CERT_NAME, DIAG_DNS_POISON);
    expect2(1, 1, 2, 1, 1, 0, DIAG_HTTPS_CERT, DIAG_CERT_NAME | DIAG_CERT_UNKNOWN_CA, DIAG_DNS_POISON);
    expect2(0, 0, 2, 1, 1, 0, DIAG_HTTPS_CERT, DIAG_CERT_UNKNOWN_CA, DIAG_DNS_POISON);
    /* honest DNS, certificate refused: interception / portal / clock - not bypassable */
    expect2(2, 0, 2, 1, 1, 0, DIAG_HTTPS_CERT, DIAG_CERT_UNKNOWN_CA, DIAG_CERT);
    expect2(2, 0, 2, 1, 1, 0, DIAG_HTTPS_CERT, DIAG_CERT_DATE, DIAG_CERT);
    expect2(2, 1, 2, 1, 1, 0, DIAG_HTTPS_CERT, DIAG_CERT_NAME, DIAG_CERT);    /* not ALL forged */
    expect2(2, 0, 0, 0, 0, 0, DIAG_HTTPS_CERT, DIAG_CERT_NAME, DIAG_CERT);    /* nothing tried   */
    /* TCP dead beats a certificate (the cert came from somewhere else, e.g. a portal) */
    expect2(2, 0, 2, 2, 0, 0, DIAG_HTTPS_CERT, DIAG_CERT_UNKNOWN_CA, DIAG_IP_BLOCK);
    /* the catch-all stays for reset / time-out / channel errors after TCP worked */
    expect2(2, 0, 2, 1, 1, 0, DIAG_HTTPS_RESET, 0, DIAG_TLS_BLOCK);
    expect2(2, 0, 2, 1, 1, 0, DIAG_HTTPS_TIMEOUT, 0, DIAG_TLS_BLOCK);
    expect2(2, 0, 2, 1, 1, 0, DIAG_HTTPS_OTHER, 0, DIAG_TLS_BLOCK);
    expect2(2, 0, 2, 1, 1, 0, DIAG_HTTPS_CONNECT, 0, DIAG_TLS_BLOCK);
    /* https_ok wins over a stale reason */
    expect2(2, 0, 2, 1, 1, 1, DIAG_HTTPS_CERT, DIAG_CERT_NAME, DIAG_OK);

    if (!diag_bypassable(DIAG_TLS_BLOCK) || !diag_bypassable(DIAG_DNS_POISON) ||
        diag_bypassable(DIAG_IP_BLOCK) || diag_bypassable(DIAG_NO_DNS) || diag_bypassable(DIAG_OK) ||
        diag_bypassable(DIAG_CERT)) {
        printf("FAIL diag_bypassable\n");
        fails++;
    }

    /* WinHTTP error + secure-failure flags -> reason */
    cls(0, 0, DIAG_HTTPS_OK, 0);
    cls(0, 0x8, DIAG_HTTPS_OK, 0);                              /* flags without an error: ignored */
    cls(12175, 0x8, DIAG_HTTPS_CERT, DIAG_CERT_UNKNOWN_CA);    /* SECURE_FAILURE + INVALID_CA */
    cls(12175, 0x10 | 0x20, DIAG_HTTPS_CERT, DIAG_CERT_NAME | DIAG_CERT_DATE);
    cls(12175, 0x80000008ul, DIAG_HTTPS_CERT, DIAG_CERT_UNKNOWN_CA);   /* channel bit dropped */
    cls(12175, 0x80000000ul, DIAG_HTTPS_RESET, 0);             /* channel error only: not a cert */
    cls(12175, 0, DIAG_HTTPS_RESET, 0);
    cls(12175, 0x7F, DIAG_HTTPS_CERT, DIAG_CERT_ANY);
    cls(12175, 0xFF00, DIAG_HTTPS_RESET, 0);                   /* unknown bits only */
    cls(12037, 0, DIAG_HTTPS_CERT, DIAG_CERT_DATE);
    cls(12038, 0, DIAG_HTTPS_CERT, DIAG_CERT_NAME);
    cls(12045, 0, DIAG_HTTPS_CERT, DIAG_CERT_UNKNOWN_CA);
    cls(12057, 0, DIAG_HTTPS_CERT, DIAG_CERT_REV_FAILED);
    cls(12169, 0, DIAG_HTTPS_CERT, DIAG_CERT_INVALID);
    cls(12170, 0, DIAG_HTTPS_CERT, DIAG_CERT_REVOKED);
    cls(12179, 0, DIAG_HTTPS_CERT, DIAG_CERT_USAGE);
    cls(12002, 0, DIAG_HTTPS_TIMEOUT, 0);
    cls(12002, 0x8, DIAG_HTTPS_TIMEOUT, 0);                    /* stale flags + time-out */
    cls(12030, 0, DIAG_HTTPS_RESET, 0);
    cls(12157, 0, DIAG_HTTPS_RESET, 0);
    cls(12029, 0, DIAG_HTTPS_CONNECT, 0);
    cls(12007, 0, DIAG_HTTPS_NAME, 0);
    cls(12152, 0, DIAG_HTTPS_OTHER, 0);
    cls(12044, 0, DIAG_HTTPS_OTHER, 0);                         /* client certificate wanted */
    cls(8, 0, DIAG_HTTPS_OTHER, 0);
    {
        diag_https_t h = diag_https_class(12175, 0x8, NULL);   /* cert_flags optional */
        if (h != DIAG_HTTPS_CERT) { printf("FAIL class without cert_flags\n"); fails++; }
    }
    printf(fails ? "%d failures\n" : "all passed\n", fails);
    return fails != 0;
}
