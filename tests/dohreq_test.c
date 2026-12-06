/* MSVC: /Isrc/app /Isrc/engine tests/dohreq_test.c src/app/dohreq.c src/app/dohm.c src/app/probe.c src/app/dnswire.c src/app/sysdll.c src/app/diag.c src/app/netkind.c */
/*
 * TurkishDPI: the WinHTTP half of M1 (src/app/dohreq.c) against a plain-HTTP
 * server on 127.0.0.1 - no TLS, no certificate, nothing installed, nothing
 * leaves the machine. What it shows:
 *  - the request: POST /dns-query, Content-Type and Accept
 *    application/dns-message, the fixed query (id 0, discord.com, A, RD, no
 *    EDNS), no cookie / authorization / proxy header;
 *  - the response handling: 200 + valid answer = ok; 500 = http; a body of
 *    4097 bytes (Content-Length or chunked) = size; exactly 4096 = ok; a
 *    Content-Length that claims less than is sent = malformed; a block-page
 *    answer = forged; a wrong Content-Type alone changes nothing;
 *  - the bounds: a server that never answers ends at the deadline (timeout),
 *    the cancel signal ends a request within milliseconds (cancel), two
 *    requests in parallel share one deadline;
 *  - the abort in SENDING_REQUEST: with a name check on a plain-HTTP endpoint
 *    there is no certificate, the callback closes the request, and the server
 *    receives ZERO bytes (the TCP connection opens, no request byte arrives);
 *  - HTTPS without a name to check is refused before any connection;
 *  - every request context is freed afterwards.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "probe.h"
#include "sysdll.h"
#include "dnswire.h"
#include "dohreq.h"

static int g_fail, g_checks;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

enum { SV_OK, SV_500, SV_BIG, SV_BIG_CHUNKED, SV_EXACT_CAP, SV_LIE, SV_FORGED, SV_CTYPE, SV_HOLD, SV_SLOW_OK };

typedef struct {
    SOCKET ls;
    unsigned short port;
    int mode;
    volatile LONG stop, accepted, bytes;     /* bytes: everything received, all connections */
    char req[2048];
    int reqlen;
    unsigned char body[600];
    int bodylen;
} srv_t;

/* reads one request: headers, then Content-Length bytes (2 s at most);
 * counts every byte into v->bytes. For SV_HOLD only counts until close. */
static void read_request(srv_t *v, SOCKET c) {
    int got = 0, want = -1;
    v->reqlen = 0;
    v->bodylen = 0;
    for (int k = 0; k < 100; k++) {
        fd_set rr;
        struct timeval t2 = { 0, 20000 };
        int n;
        char *hdr_end;
        FD_ZERO(&rr); FD_SET(c, &rr);
        if (select(0, &rr, NULL, NULL, &t2) != 1) continue;
        if (got >= (int)sizeof(v->req) - 1) break;
        n = recv(c, v->req + got, (int)sizeof(v->req) - 1 - got, 0);
        if (n <= 0) break;
        InterlockedExchangeAdd(&v->bytes, n);
        got += n;
        v->req[got] = 0;
        hdr_end = strstr(v->req, "\r\n\r\n");
        if (hdr_end && want < 0) {
            char low[2048];
            const char *cl;
            int i;
            for (i = 0; i < got && i < (int)sizeof(low) - 1; i++) low[i] = (char)tolower((unsigned char)v->req[i]);
            low[i] = 0;
            cl = strstr(low, "\ncontent-length:");
            want = (int)(hdr_end - v->req) + 4 + (cl ? atoi(cl + 16) : 0);
        }
        if (want >= 0 && got >= want) break;
    }
    v->reqlen = got;
    {
        char *hdr_end = strstr(v->req, "\r\n\r\n");
        if (hdr_end) {
            int off = (int)(hdr_end - v->req) + 4;
            v->bodylen = got - off;
            if (v->bodylen > (int)sizeof(v->body)) v->bodylen = (int)sizeof(v->body);
            if (v->bodylen > 0) memcpy(v->body, v->req + off, (size_t)v->bodylen);
        }
    }
}

/* the answer to the query in v->body with one A record ip */
static int make_answer(const srv_t *v, const unsigned char ip[4], unsigned char *out) {
    int n = v->bodylen;
    if (n < 12 || n > 512) return 0;
    memcpy(out, v->body, (size_t)n);
    out[2] |= 0x80;
    out[3] = 0x80;
    out[6] = 0;
    out[7] = 1;
    {
        static const unsigned char rr[12] = { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4 };
        memcpy(out + n, rr, 12);
        memcpy(out + n + 12, ip, 4);
    }
    return n + 16;
}

static void send_all(SOCKET c, const char *b, int n) {
    while (n > 0) {
        int k = send(c, b, n, 0);
        if (k <= 0) return;
        b += k;
        n -= k;
    }
}

static void answer(srv_t *v, SOCKET c) {
    static const unsigned char good[4] = { 162, 159, 137, 232 };
    static const unsigned char block[4] = { 195, 175, 254, 2 };
    static unsigned char body[6000];
    static char resp[7000];
    int bl = 0, n;
    const char *ct = "application/dns-message";
    const char *status = "200 OK";
    memset(body, 0, sizeof(body));
    switch (v->mode) {
    case SV_OK: case SV_SLOW_OK: bl = make_answer(v, good, body); break;
    case SV_CTYPE:      bl = make_answer(v, good, body); ct = "text/html"; break;
    case SV_FORGED:     bl = make_answer(v, block, body); break;
    case SV_500:        bl = make_answer(v, good, body); status = "500 Internal Server Error"; break;
    case SV_BIG:        make_answer(v, good, body); bl = DOHM_BODY_CAP + 1; break;
    case SV_EXACT_CAP:  make_answer(v, good, body); bl = DOHM_BODY_CAP; break;
    case SV_LIE:        bl = make_answer(v, good, body); break;
    case SV_BIG_CHUNKED: {
        int k = make_answer(v, good, body);
        (void)k;
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nTransfer-Encoding: chunked\r\n"
                     "Connection: close\r\n\r\n", ct);
        send_all(c, resp, n);
        for (int part = 0; part < 5; part++) {              /* 5 x 1000 = 5000 bytes */
            char h[16];
            int hl = snprintf(h, sizeof(h), "%x\r\n", 1000);
            send_all(c, h, hl);
            send_all(c, (const char *)body + part * 1000, 1000);
            send_all(c, "\r\n", 2);
        }
        send_all(c, "0\r\n\r\n", 5);
        return;
    }
    default: return;
    }
    if (v->mode == SV_SLOW_OK) Sleep(300);
    n = snprintf(resp, sizeof(resp), "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",
                 status, ct, v->mode == SV_LIE ? 10 : bl);
    if (n <= 0 || n + bl > (int)sizeof(resp)) return;
    memcpy(resp + n, body, (size_t)bl);
    send_all(c, resp, n + bl);
}

static DWORD WINAPI server(LPVOID p) {
    srv_t *v = (srv_t *)p;
    SOCKET held[64];
    int nheld = 0;
    while (!v->stop) {
        fd_set r;
        struct timeval tv = { 0, 20000 };
        SOCKET c;
        FD_ZERO(&r); FD_SET(v->ls, &r);
        if (select(0, &r, NULL, NULL, &tv) != 1) continue;
        c = accept(v->ls, NULL, NULL);
        if (c == INVALID_SOCKET) continue;
        InterlockedIncrement(&v->accepted);
        if (v->mode == SV_HOLD) {
            if (nheld < 64) held[nheld++] = c; else closesocket(c);
            continue;
        }
        read_request(v, c);
        answer(v, c);
        shutdown(c, SD_SEND);
        Sleep(20);
        closesocket(c);
    }
    for (int i = 0; i < nheld; i++) closesocket(held[i]);
    return 0;
}

static HANDLE srv_start(srv_t *v, int mode) {
    struct sockaddr_in a;
    int l = (int)sizeof(a);
    memset(v, 0, sizeof(*v));
    v->mode = mode;
    v->ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(v->ls, (struct sockaddr *)&a, sizeof(a));
    listen(v->ls, SOMAXCONN);
    getsockname(v->ls, (struct sockaddr *)&a, &l);
    v->port = ntohs(a.sin_port);
    return CreateThread(NULL, 0, server, v, 0, NULL);
}

static void srv_stop(srv_t *v, HANDLE th) {
    InterlockedExchange(&v->stop, 1);
    WaitForSingleObject(th, 5000);
    CloseHandle(th);
    closesocket(v->ls);
}

static int live_drain(void) {
    for (int i = 0; i < 200 && dohreq_test_live() != 0; i++) Sleep(10);
    return dohreq_test_live() == 0;
}

static dohreq_result_t one(int mode, const char *cert_name, DWORD tmo, srv_t *v, DWORD *took) {
    dohreq_ep_t ep;
    dohreq_result_t r;
    HANDLE th = srv_start(v, mode);
    DWORD t0;
    ep.host = L"127.0.0.1";
    ep.port = v->port;
    ep.secure = 0;
    ep.cert_name = cert_name;
    t0 = GetTickCount();
    dohreq_post(&ep, tmo, &r);
    *took = GetTickCount() - t0;
    Sleep(50);                                   /* let the server count what arrived */
    srv_stop(v, th);
    return r;
}

static void test_request_shape(void) {
    srv_t v;
    DWORD took;
    dohreq_result_t r = one(SV_OK, NULL, 3000, &v, &took);
    char low[2048];
    int i;
    unsigned char q[512];
    int qlen = dnsw_build_query(q, sizeof(q), DOHM_QNAME, 0);
    for (i = 0; i < v.reqlen && i < (int)sizeof(low) - 1; i++) low[i] = (char)tolower((unsigned char)v.req[i]);
    low[i] = 0;
    CHECK(r.why == DOHM_OK, "why %s err %lu status %lu", dohm_why_code(r.why), r.err, r.status);
    CHECK(r.status == 200 && r.ctype_ok == 1 && r.body_len > 12, "status %lu ctype %d len %d", r.status, r.ctype_ok, r.body_len);
    CHECK(r.reached_send == 1 && r.cert_read == -1 && r.name_ok == -1 && !r.aborted, "no check without a name");
    CHECK(!strncmp(v.req, "POST /dns-query HTTP/1.1\r\n", 26), "request line: %.30s", v.req);
    CHECK(strstr(low, "\r\ncontent-type: application/dns-message\r\n") != NULL, "content-type");
    CHECK(strstr(low, "\r\naccept: application/dns-message\r\n") != NULL, "accept");
    CHECK(strstr(low, "\r\nuser-agent: mozilla/5.0 (windows nt 10.0; win64; x64)\r\n") != NULL, "generic agent");
    CHECK(!strstr(low, "\ncookie:") && !strstr(low, "\nauthorization:") && !strstr(low, "\nproxy-"), "no cookie/auth/proxy");
    CHECK(!strstr(low, "turkishdpi"), "nothing names the program");
    CHECK(qlen > 0 && v.bodylen == qlen && !memcmp(v.body, q, (size_t)qlen), "the body is the fixed query (%d vs %d)",
          v.bodylen, qlen);
    CHECK(qlen > 12 && q[0] == 0 && q[1] == 0 && (q[2] & 0x01) && q[11] == 0, "id 0, RD, no additional (EDNS)");
    CHECK(took < 3000, "took %lu ms", took);
}

static void test_responses(void) {
    static const struct { int mode; dohm_why_t why; const char *what; } T[] = {
        { SV_500, DOHM_HTTP, "500" },
        { SV_BIG, DOHM_SIZE, "4097 bytes (Content-Length)" },
        { SV_BIG_CHUNKED, DOHM_SIZE, "5000 bytes chunked" },
        { SV_EXACT_CAP, DOHM_OK, "exactly 4096 bytes" },
        { SV_LIE, DOHM_MALFORMED, "Content-Length claims less than is sent" },
        { SV_FORGED, DOHM_FORGED, "block-page answer" },
        { SV_CTYPE, DOHM_OK, "wrong Content-Type alone" },
    };
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        srv_t v;
        DWORD took;
        dohreq_result_t r = one(T[i].mode, NULL, 3000, &v, &took);
        CHECK(r.why == T[i].why, "%s: why %s (err %lu, status %lu, len %d)", T[i].what, dohm_why_code(r.why), r.err,
              r.status, r.body_len);
        if (T[i].mode == SV_BIG || T[i].mode == SV_BIG_CHUNKED)
            CHECK(r.body_len == DOHM_BODY_CAP + 1, "%s: read one byte past the cap, no more (%d)", T[i].what, r.body_len);
        if (T[i].mode == SV_EXACT_CAP) CHECK(r.body_len == DOHM_BODY_CAP, "exact cap read %d", r.body_len);
        if (T[i].mode == SV_CTYPE) CHECK(r.ctype_ok == 0, "ctype reported wrong");
    }
}

static void test_deadline_cancel(void) {
    srv_t v;
    DWORD took;
    dohreq_result_t r = one(SV_HOLD, NULL, 800, &v, &took);
    CHECK(r.why == DOHM_TIMEOUT, "hold: why %s err %lu", dohm_why_code(r.why), r.err);
    CHECK(took >= 700 && took < 2500, "hold ended at the deadline: %lu ms", took);
}

static DWORD WINAPI canceller(LPVOID p) {
    Sleep((DWORD)(DWORD_PTR)p);
    probe_cancel();
    return 0;
}

static void test_cancel(void) {
    srv_t v;
    HANDLE th = srv_start(&v, SV_HOLD), ct;
    dohreq_ep_t ep = { L"127.0.0.1", 0, 0, NULL };
    dohreq_result_t r;
    DWORD t0, took;
    ep.port = v.port;
    probe_cancel_reset();
    ct = CreateThread(NULL, 0, canceller, (LPVOID)(DWORD_PTR)200, 0, NULL);
    t0 = GetTickCount();
    dohreq_post(&ep, 5000, &r);
    took = GetTickCount() - t0;
    if (ct) { WaitForSingleObject(ct, INFINITE); CloseHandle(ct); }
    CHECK(r.why == DOHM_CANCEL, "cancel: why %s", dohm_why_code(r.why));
    CHECK(took < 1500, "cancel ended promptly: %lu ms", took);
    /* while the signal is set, a new request does not start */
    t0 = GetTickCount();
    dohreq_post(&ep, 5000, &r);
    CHECK(r.why == DOHM_CANCEL && GetTickCount() - t0 < 200, "set signal: no request");
    {
        dohreq_ep_t two[2];
        dohreq_result_t rr[2];
        two[0] = ep; two[1] = ep;
        CHECK(dohreq_measure(two, 2, 3000, rr) == PROBE_CANCELLED, "measure reports the cancel");
    }
    probe_cancel_reset();
    srv_stop(&v, th);
}

static void test_abort_in_callback(void) {
    for (int round = 0; round < 5; round++) {
        srv_t v;
        DWORD took;
        dohreq_result_t r = one(SV_OK, "dns.google", 3000, &v, &took);
        /* no certificate to read (plain HTTP): what Windows 7/8.1 may do -
         * a local failure, never "no" */
        CHECK(r.why == DOHM_LOCAL, "abort: why %s err %lu", dohm_why_code(r.why), r.err);
        CHECK(r.reached_send == 1 && r.cert_read == 0 && r.aborted == 1, "abort facts: reached %d cert %d aborted %d",
              r.reached_send, r.cert_read, r.aborted);
        CHECK(v.accepted >= 1, "the connection was made (%ld)", v.accepted);
        CHECK(v.bytes == 0, "the server received %ld request bytes (must be 0)", v.bytes);
        CHECK(r.status == 0, "no response");
        if (round == 0) printf("  abort in SENDING_REQUEST: %ld connection(s), %ld bytes received, %lu ms\n",
                               v.accepted, v.bytes, took);
    }
}

static void test_https_needs_name(void) {
    dohreq_ep_t ep = { L"127.0.0.1", 1, 1, NULL };
    dohreq_result_t r;
    dohreq_post(&ep, 1000, &r);
    CHECK(r.why == DOHM_TRUST && !r.reached_send, "HTTPS without a name: refused before connecting");
    dohreq_post(NULL, 1000, &r);
    CHECK(r.why == DOHM_CONNECT, "NULL endpoint");
}

/* A failure after the request handle and its context exist, before the
 * send (the security-flags option): the handle is closed and the context
 * freed (S2), and nothing reaches the server. */
static void test_early_failure_frees(void) {
    srv_t v;
    HANDLE th = srv_start(&v, SV_OK);
    dohreq_ep_t ep = { L"127.0.0.1", 0, 1, "dns.google" };
    dohreq_result_t r;
    ep.port = v.port;
    CHECK(live_drain(), "before: %ld live", dohreq_test_live());
    dohreq_test_fail_secflags(1);
    for (int i = 0; i < 20; i++) {
        dohreq_post(&ep, 1000, &r);
        CHECK(r.why == DOHM_CONNECT && r.err == ERROR_INVALID_PARAMETER && !r.reached_send,
              "early failure: why %s err %lu", dohm_why_code(r.why), r.err);
    }
    dohreq_test_fail_secflags(0);
    CHECK(live_drain(), "early failure: request contexts freed (%ld live)", dohreq_test_live());
    Sleep(50);
    CHECK(v.bytes == 0, "early failure: nothing sent (%ld bytes)", v.bytes);
    srv_stop(&v, th);
}

static void test_parallel(void) {
    srv_t a, b;
    HANDLE ta = srv_start(&a, SV_SLOW_OK), tb = srv_start(&b, SV_HOLD);
    dohreq_ep_t ep[2] = { { L"127.0.0.1", 0, 0, NULL }, { L"127.0.0.1", 0, 0, NULL } };
    dohreq_result_t r[2];
    DWORD t0, took;
    int rc;
    ep[0].port = a.port;
    ep[1].port = b.port;
    t0 = GetTickCount();
    rc = dohreq_measure(ep, 2, 1000, r);
    took = GetTickCount() - t0;
    CHECK(rc == 0, "parallel: not cancelled");
    CHECK(r[0].why == DOHM_OK && r[1].why == DOHM_TIMEOUT, "parallel: %s / %s", dohm_why_code(r[0].why),
          dohm_why_code(r[1].why));
    CHECK(took >= 900 && took < 2500, "one deadline for both: %lu ms", took);
    CHECK(dohm_fold(r[0].why, r[1].why) == DOHM_TRI_YES, "fold: one worked");
    srv_stop(&a, ta);
    srv_stop(&b, tb);
}

int main(void) {
    WSADATA w;
    if (!sysdll_init()) { printf("sysdll_init failed\n"); return 1; }
    WSAStartup(MAKEWORD(2, 2), &w);
    probe_cancel_reset();
    test_request_shape();
    test_responses();
    test_deadline_cancel();
    test_cancel();
    test_abort_in_callback();
    test_https_needs_name();
    test_early_failure_frees();
    test_parallel();
    CHECK(live_drain(), "request contexts freed (%ld live)", dohreq_test_live());
    WSACleanup();
    printf("dohreq_test: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
