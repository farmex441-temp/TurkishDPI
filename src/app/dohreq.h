/*
 * TurkishDPI - M1's two DoH requests (docs/design/D1-SIFRELI-DNS.md 4.3, 5.4):
 * the WinHTTP half. The decisions are pure (dohm.h); this file only sends.
 *
 * One request = one DoH POST of a fixed query for DOHM_QNAME (id 0, A, RD,
 * no EDNS) to https://<IP literal>/dns-query, made exactly like the probes'
 * req_run (probe.c): WinHTTP from System32 (sysdll), asynchronous, no proxy,
 * no redirects, no cookies, autologon policy "high", WINHTTP_FLAG_REFRESH,
 * keep-alive off, the TLS 1.2 helper on Windows 7/8.0, the probes' generic
 * user agent. WinHTTP checks the chain and the dates and is never relaxed;
 * only SECURITY_FLAG_IGNORE_CERT_CN_INVALID is set (the host is an IP
 * literal). The NAME is ours: in WINHTTP_CALLBACK_STATUS_SENDING_REQUEST the
 * server certificate (WINHTTP_OPTION_SERVER_CERT_CONTEXT) must name the DoH
 * host (dohm_cert_name_ok), otherwise the request handle is closed right
 * there, before the query is sent (why = name; no readable certificate:
 * local - Windows 7/8.1 may not hand it over, D1 5.4). The body is read up to DOHM_BODY_CAP + 1 bytes.
 *
 * Bounds: one total deadline for everything (no blocking WinHTTP call: the
 * handles are asynchronous and closed at the deadline), and the probes'
 * cancel signal (probe.h): a request in flight is aborted within
 * milliseconds and reports DOHM_CANCEL. Every thread started here has ended
 * when dohreq_measure returns.
 */
#ifndef TURKISHDPI_DOHREQ_H
#define TURKISHDPI_DOHREQ_H
#include <windows.h>
#include "dohm.h"

typedef struct {
    const wchar_t *host;       /* an IP literal, e.g. L"1.1.1.1"                      */
    unsigned short port;       /* 0 = 443 (HTTPS) / 80 (plain)                         */
    int secure;                /* 1 HTTPS (M1). 0 plain HTTP: doh_probe's loopback
                                  fake and the tests only                              */
    const char *cert_name;     /* the name the certificate must carry. Required for
                                  HTTPS (NULL refuses the request: why = trust). With
                                  plain HTTP: NULL = no check; non-NULL = the check
                                  runs and fails (there is no certificate), which is
                                  how the fake shows that the abort stops the send */
} dohreq_ep_t;

/* the two M1 endpoints, in the EV order cf, gg */
extern const dohreq_ep_t DOHREQ_EP[2];

typedef struct {
    dohm_why_t why;
    int tls_ms;                /* connection set-up (TCP + TLS) in ms, -1 not reached  */
    int total_ms;              /* the whole request                                     */
    int reached_send;          /* SENDING_REQUEST came                                  */
    int cert_read;             /* -1 not tried, 0 no certificate, 1 read                */
    int name_ok;               /* -1 not checked, 0 no, 1 yes                           */
    int aborted;               /* the callback closed the request before the send       */
    unsigned long err;         /* WinHTTP error of a failure, 0 otherwise               */
    unsigned long secflags;    /* SECURE_FAILURE flags seen                              */
    unsigned long status;      /* HTTP status, 0 none                                   */
    int ctype_ok;              /* Content-Type was application/dns-message (reported only) */
    int body_len;              /* bytes read, at most DOHM_BODY_CAP + 1                 */
} dohreq_result_t;

/* One POST of the fixed query to ep, until total_ms. *out is always filled.
 * Calls sysdll_init itself (not loadable: why = local). */
void dohreq_post(const dohreq_ep_t *ep, DWORD total_ms, dohreq_result_t *out);

/* n (<= 2) endpoints in parallel under ONE deadline of total_ms. Returns 0,
 * or PROBE_CANCELLED when the cancel signal came (then nothing may be
 * recorded). out[i] for ep[i]. */
int dohreq_measure(const dohreq_ep_t *ep, int n, DWORD total_ms, dohreq_result_t *out);

/* Tests only: request contexts still allocated (freed after WinHTTP's last
 * callback, HANDLE_CLOSING). */
long dohreq_test_live(void);

#ifdef DOHREQ_TEST_HOOKS
/* Tests only (compiled in only with -DDOHREQ_TEST_HOOKS, never in the app):
 * 1 makes setting the security flags of an HTTPS request fail (after the
 * request handle and its context exist), 0 back to normal. */
void dohreq_test_fail_secflags(int on);
#endif

#endif
