/*
 * TurkishDPI - why does a site not open? (platform independent, no system calls)
 *
 * The probes (probe_collect_facts in probe.c) gather plain facts about one
 * host; diag_classify turns them into a verdict. Kept free of Win32 so it can
 * be unit tested anywhere (tests/diag_test.c) and reused on other platforms.
 */
#ifndef TURKISHDPI_DIAG_H
#define TURKISHDPI_DIAG_H

/* How a full HTTPS request ended (diag_https_class). */
typedef enum {
    DIAG_HTTPS_OK = 0,   /* an HTTP answer came back                               */
    DIAG_HTTPS_CERT,     /* TLS set-up failed: the certificate was not accepted
                            (cert_flags says why)                                  */
    DIAG_HTTPS_RESET,    /* connection reset / TLS channel error during set-up     */
    DIAG_HTTPS_TIMEOUT,  /* no answer before the deadline                          */
    DIAG_HTTPS_CONNECT,  /* the TCP connection itself failed                       */
    DIAG_HTTPS_NAME,     /* the name did not resolve                               */
    DIAG_HTTPS_OTHER     /* anything else (invalid answer, out of memory, ...)    */
} diag_https_t;

/* Why a certificate was not accepted. The values are WinHTTP's
 * WINHTTP_CALLBACK_STATUS_FLAG_* bits (kept identical so no table can drift). */
#define DIAG_CERT_REV_FAILED   0x00000001u   /* revocation could not be checked */
#define DIAG_CERT_INVALID      0x00000002u   /* malformed / otherwise invalid   */
#define DIAG_CERT_REVOKED      0x00000004u
#define DIAG_CERT_UNKNOWN_CA   0x00000008u   /* chain ends in an untrusted root */
#define DIAG_CERT_NAME         0x00000010u   /* name does not match the host    */
#define DIAG_CERT_DATE         0x00000020u   /* expired / not yet valid         */
#define DIAG_CERT_USAGE        0x00000040u   /* not a server certificate        */
#define DIAG_CERT_ANY          0x0000007Fu   /* every certificate reason above  */

typedef struct {
    int sys_n;       /* A records from the network's own resolver            */
    int sys_bogus;   /* ...of which block-page / sinkhole / private addresses */
    int clean_n;     /* A records from the clean resolver                     */
    int tcp_tried;   /* addresses a TCP connection to port 443 was tried on   */
    int tcp_ok;      /* 1 if any of them accepted the connection              */
    int https_ok;    /* full HTTPS request (TLS handshake + answer) worked     */
    /* Added in 2.2.0. Left at zero (DIAG_HTTPS_OK) by a caller that does not
     * know the reason, a failed request then counts as before (TLS_BLOCK). */
    int https_fail;           /* diag_https_t of the failed request           */
    unsigned cert_flags;      /* DIAG_CERT_* when https_fail == DIAG_HTTPS_CERT */
} diag_facts_t;

typedef enum {
    DIAG_OK,          /* opens                                                    */
    DIAG_NO_DNS,      /* no resolver knows the name: typo or site gone            */
    DIAG_DNS_POISON,  /* the network's resolver lies; TCP works: DPI tools help   */
    DIAG_TLS_BLOCK,   /* TCP works, TLS is cut (reset, time-out, channel error:
                         SNI filtering): DPI tools help                           */
    DIAG_IP_BLOCK,    /* no TCP connection at all while the internet works:
                         an IP-level block or the server is down - DPI cannot help */
    DIAG_CERT         /* the site's certificate was refused and DNS is not lying
                         (as far as we know): typically a block page served over
                         TLS, else interception, a portal, a wrong clock or a
                         broken site. Bypassable (searched like TLS_BLOCK); a
                         verdict of its own for the log and the report. Whether
                         the whole network intercepts is netkind's question.    */
} diag_t;

/*
 * Verdict order (first match wins):
 *   1. https_ok                                   -> DIAG_OK
 *   2. no resolver answered                       -> DIAG_NO_DNS
 *   3. TCP tried on the real addresses, none took -> DIAG_IP_BLOCK
 *   4. the network's resolver lies                -> DIAG_DNS_POISON
 *      (BEFORE anything certificate-related: a Turkish block-page address
 *      answers HTTPS with a certificate for another name, which is a DNS
 *      block the tool can get around, not interception)
 *   5. https_fail == DIAG_HTTPS_CERT              -> DIAG_CERT (bypassable)
 *   6. otherwise (reset, time-out, channel error, unknown) -> DIAG_TLS_BLOCK
 */
diag_t diag_classify(const diag_facts_t *f);
/* 1 if changing the DPI strategy can possibly fix this verdict. */
int    diag_bypassable(diag_t d);
const char *diag_code(diag_t d);   /* stable short name for the log */

/* A WinHTTP failure -> diag_https_t. err is the WinHTTP error code (0 = the
 * request worked), secure_flags the WINHTTP_CALLBACK_STATUS_FLAG_* bits of a
 * WINHTTP_CALLBACK_STATUS_SECURE_FAILURE notification (0 if none came).
 * *cert_flags (may be NULL) gets the DIAG_CERT_* bits of a certificate
 * failure, else 0. Only certificate reasons make DIAG_HTTPS_CERT: a secure
 * failure that carries nothing but SECURITY_CHANNEL_ERROR is a broken TLS
 * channel (an injected reset mid-handshake looks like that), DIAG_HTTPS_RESET. */
diag_https_t diag_https_class(unsigned long err, unsigned long secure_flags, unsigned *cert_flags);
const char *diag_https_code(diag_https_t h);   /* stable short name for the log */

#endif
