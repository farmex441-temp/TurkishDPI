/*
 * TurkishDPI - M1's DoH requests over WinHTTP (see dohreq.h).
 *
 * The request handling follows probe.c's req_run: a context on the heap,
 * shared with WinHTTP's callback threads and reference counted (one
 * reference for the worker, one for WinHTTP, dropped by HANDLE_CLOSING).
 * One difference: the request handle may also be closed by the callback
 * (a certificate that does not name the DoH host). Whoever takes the handle
 * out of ctx->req with an interlocked exchange closes it, so it is closed
 * exactly once, and the worker never touches it after it was taken.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <string.h>
#include "syslib.h"
#include "sysdll.h"
#include "probe.h"
#include "dnswire.h"
#include "dohreq.h"

#ifndef SECURITY_FLAG_IGNORE_CERT_CN_INVALID
#define SECURITY_FLAG_IGNORE_CERT_CN_INVALID 0x00001000
#endif

const dohreq_ep_t DOHREQ_EP[2] = {
    { L"1.1.1.1", 443, 1, "cloudflare-dns.com" },
    { L"8.8.8.8", 443, 1, "dns.google" },
};

/* our own failure codes inside ctx->err (application range, never WinHTTP's) */
#define DOHREQ_ERR_NAME  0x20000201ul
#define DOHREQ_ERR_LOCAL 0x20000202ul   /* no certificate could be read */

#define RD_MAX (DOHM_BODY_CAP + 1)

typedef struct {
    volatile LONG refs;
    HANDLE ev;                     /* auto-reset: a completion or an error arrived */
    volatile LONG state;           /* 0 none, 1 request sent, 2 headers there, -1 error */
    volatile LONG err;
    volatile LONG secflags;
    volatile LONG rd_done, rd_len;
    /* QPC stamps: written by a callback thread, read by the worker; 64-bit,
     * so only through interlocked calls (a plain access can tear on x86) */
    volatile LONGLONG connecting, sending;
    HINTERNET volatile req;        /* the request handle until someone takes it to close it */
    const char *cert_name;         /* the check in SENDING_REQUEST; NULL = none */
    volatile LONG reached_send, cert_read, name_ok, aborted;
    unsigned char rdbuf[RD_MAX];   /* WinHttpReadData's target (see probe.c) */
} dctx_t;

static volatile LONG g_live;

long dohreq_test_live(void) {
    return (long)g_live;
}

#ifdef DOHREQ_TEST_HOOKS
static volatile LONG g_fail_secflags;   /* tests: the security-flags option fails */

void dohreq_test_fail_secflags(int on) {
    InterlockedExchange(&g_fail_secflags, on ? 1 : 0);
}
#define FAIL_SECFLAGS() (g_fail_secflags != 0)
#else
#define FAIL_SECFLAGS() 0
#endif

static LONGLONG stamp_get(volatile LONGLONG *p) {
    return InterlockedCompareExchange64(p, 0, 0);
}

/* the first stamp wins */
static void stamp_once(volatile LONGLONG *p, LONGLONG v) {
    InterlockedCompareExchange64(p, v, 0);
}

static LONGLONG qpc_now(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static LONGLONG qpc_freq(void) {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return f.QuadPart;
}

static DWORD ms_until(LONGLONG deadline) {
    LONGLONG now = qpc_now(), f = qpc_freq();
    if (now >= deadline) return 0;
    return (DWORD)((deadline - now) * 1000 / f);
}

static DWORD wait_or_cancel(HANDLE h, DWORD ms) {
    HANDLE w[2];
    w[0] = h;
    w[1] = probe_cancel_event();
    if (!w[1]) return WaitForSingleObject(h, ms);
    return WaitForMultipleObjects(2, w, FALSE, ms);
}

static dctx_t *ctx_new(void) {
    dctx_t *c = (dctx_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(dctx_t));
    if (!c) return NULL;
    c->ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!c->ev) {
        HeapFree(GetProcessHeap(), 0, c);
        return NULL;
    }
    c->refs = 1;
    c->cert_read = -1;
    c->name_ok = -1;
    InterlockedIncrement(&g_live);
    return c;
}

static void ctx_release(dctx_t *c) {
    if (InterlockedDecrement(&c->refs) == 0) {
        CloseHandle(c->ev);
        HeapFree(GetProcessHeap(), 0, c);
        InterlockedDecrement(&g_live);
    }
}

/* closes the request handle if nobody did yet; 1 = this call closed it */
static int req_take_close(dctx_t *c) {
    HINTERNET r = (HINTERNET)InterlockedExchangePointer((PVOID volatile *)&c->req, NULL);
    if (!r) return 0;
    WinHttpCloseHandle(r);
    return 1;
}

/* The name check in SENDING_REQUEST: 1 the certificate names c->cert_name. */
static int cert_check(HINTERNET h, dctx_t *c) {
    PCCERT_CONTEXT cert = NULL;
    DWORD len = sizeof(cert);
    int ok;
    if (!sysdll_crypt32() || !WinHttpQueryOption(h, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &cert, &len) || !cert) {
        InterlockedExchange(&c->cert_read, 0);
        return 0;
    }
    InterlockedExchange(&c->cert_read, 1);
    ok = cert->pbCertEncoded && cert->cbCertEncoded > 0 &&
         dohm_cert_name_ok(cert->pbCertEncoded, cert->cbCertEncoded, c->cert_name);
    sd_CertFreeCertificateContext(cert);
    InterlockedExchange(&c->name_ok, ok);
    return ok;
}

static void CALLBACK status_cb(HINTERNET h, DWORD_PTR ctx, DWORD status, LPVOID info, DWORD len) {
    dctx_t *c = (dctx_t *)ctx;
    if (!c) return;
    switch (status) {
    case WINHTTP_CALLBACK_STATUS_CONNECTING_TO_SERVER:
        stamp_once(&c->connecting, qpc_now());
        break;
    case WINHTTP_CALLBACK_STATUS_SENDING_REQUEST:
        stamp_once(&c->sending, qpc_now());
        InterlockedExchange(&c->reached_send, 1);
        if (c->cert_name && !cert_check(h, c)) {
            /* Not the DoH host (or no certificate): the query must not leave.
             * Report first, then close: after the close WinHTTP may drop its
             * reference at once, and the worker may already have dropped its
             * own - nothing touches c after WinHttpCloseHandle. */
            InterlockedExchange(&c->err, (LONG)(c->cert_read ? DOHREQ_ERR_NAME : DOHREQ_ERR_LOCAL));
            InterlockedExchange(&c->aborted, 1);
            InterlockedExchange(&c->state, -1);
            {
                HINTERNET r = (HINTERNET)InterlockedExchangePointer((PVOID volatile *)&c->req, NULL);
                SetEvent(c->ev);
                if (r) WinHttpCloseHandle(r);
            }
            return;
        }
        break;
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        InterlockedCompareExchange(&c->state, 1, 0);
        SetEvent(c->ev);
        break;
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
        if (c->state >= 0) InterlockedExchange(&c->state, 2);
        SetEvent(c->ev);
        break;
    case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE:
        if (info && len >= sizeof(DWORD)) {
            LONG add = (LONG)*(DWORD *)info, old;
            do old = c->secflags;
            while (InterlockedCompareExchange(&c->secflags, old | add, old) != old);
        }
        break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
        InterlockedExchange(&c->rd_len, (LONG)len);
        InterlockedExchange(&c->rd_done, 1);
        SetEvent(c->ev);
        break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        if (!c->aborted) {
            InterlockedExchange(&c->err, info ? (LONG)((WINHTTP_ASYNC_RESULT *)info)->dwError : 0);
            InterlockedExchange(&c->state, -1);
        }
        SetEvent(c->ev);
        break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
        ctx_release(c);                            /* WinHTTP's reference: its last callback */
        break;
    default:
        break;
    }
}

/* 1 reached `want`, 0 failed (*err), PROBE_CANCELLED */
static int wait_state(dctx_t *c, LONG want, LONGLONG deadline, unsigned long *err) {
    for (;;) {
        LONG st = c->state;
        DWORD left, r;
        if (st < 0) { *err = (unsigned long)c->err; return 0; }
        if (st >= want) return 1;
        left = ms_until(deadline);
        if (left == 0) { *err = ERROR_WINHTTP_TIMEOUT; return 0; }
        r = wait_or_cancel(c->ev, left);
        if (r == WAIT_OBJECT_0 + 1) return PROBE_CANCELLED;
        if (r != WAIT_OBJECT_0 && r != WAIT_TIMEOUT) { *err = ERROR_WINHTTP_TIMEOUT; return 0; }
    }
}

static int wait_read(dctx_t *c, LONGLONG deadline, unsigned long *err) {
    for (;;) {
        DWORD left, r;
        if (c->rd_done) return 1;
        if (c->state < 0) { *err = (unsigned long)c->err; return 0; }
        left = ms_until(deadline);
        if (left == 0) { *err = ERROR_WINHTTP_TIMEOUT; return 0; }
        r = wait_or_cancel(c->ev, left);
        if (r == WAIT_OBJECT_0 + 1) return PROBE_CANCELLED;
        if (r != WAIT_OBJECT_0 && r != WAIT_TIMEOUT) { *err = ERROR_WINHTTP_TIMEOUT; return 0; }
    }
}

static dohm_why_t why_of_err(unsigned long err, unsigned long secflags) {
    if (err == DOHREQ_ERR_NAME) return DOHM_NAME;
    if (err == DOHREQ_ERR_LOCAL) return DOHM_LOCAL;
    return dohm_map_error(err, secflags);
}

/* One POST until deadline (QPC). */
static void post_until(const dohreq_ep_t *ep, LONGLONG deadline, dohreq_result_t *out) {
    static const wchar_t HDRS[] = L"Content-Type: application/dns-message\r\nAccept: application/dns-message\r\n";
    unsigned char q[512];
    int qlen, res = -1, ok = 0, got = 0, local = 0;
    LONGLONG t0 = qpc_now();
    HINTERNET s = NULL, cn = NULL, r = NULL;
    dctx_t *ctx;
    DWORD left = ms_until(deadline);
    unsigned long err = ERROR_WINHTTP_TIMEOUT;

    memset(out, 0, sizeof(*out));
    out->tls_ms = -1;
    out->cert_read = -1;
    out->name_ok = -1;
    out->why = DOHM_TIMEOUT;
    if (!ep || !ep->host) { out->why = DOHM_CONNECT; return; }
    if (ep->secure && !ep->cert_name) { out->why = DOHM_TRUST; return; }   /* never HTTPS without the name check */
    if (probe_cancelled()) { out->why = DOHM_CANCEL; return; }
    if (left == 0) return;
    if (!sysdll_init()) { out->why = DOHM_LOCAL; return; }        /* winhttp.dll not loadable */
    qlen = dnsw_build_query(q, sizeof(q), DOHM_QNAME, 0);   /* id 0 (RFC 8484), A, RD, no EDNS */
    if (qlen <= 0) { out->why = DOHM_MALFORMED; return; }
    ctx = ctx_new();
    if (!ctx) { out->why = DOHM_LOCAL; return; }                  /* out of memory */
    ctx->cert_name = ep->cert_name;

    /* the probes' generic agent: nothing names TurkishDPI */
    s = WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64)", WINHTTP_ACCESS_TYPE_NO_PROXY,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    /* every failure before WinHttpSendRequest is this computer's, not the
     * network's (no traffic yet): why = local */
    local = 1;
    if (!s) { err = GetLastError(); goto out; }
    sysdll_winhttp_tls(s);
    WinHttpSetTimeouts(s, (int)left, (int)left, (int)left, (int)left);
    if (WinHttpSetStatusCallback(s, status_cb,
                                 WINHTTP_CALLBACK_FLAG_CONNECT_TO_SERVER | WINHTTP_CALLBACK_FLAG_SEND_REQUEST |
                                 WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES |
                                 WINHTTP_CALLBACK_FLAG_SECURE_FAILURE,
                                 0) == WINHTTP_INVALID_STATUS_CALLBACK) {
        err = GetLastError();
        goto out;
    }
    cn = WinHttpConnect(s, ep->host,
                        (INTERNET_PORT)(ep->port ? ep->port : ep->secure ? INTERNET_DEFAULT_HTTPS_PORT
                                                                        : INTERNET_DEFAULT_HTTP_PORT), 0);
    if (!cn) { err = GetLastError(); goto out; }
    r = WinHttpOpenRequest(cn, L"POST", L"/dns-query", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                           (ep->secure ? WINHTTP_FLAG_SECURE : 0) | WINHTTP_FLAG_REFRESH);
    if (!r) { err = GetLastError(); goto out; }
    /* in ctx->req at once, so every failure below closes it at out (the
     * callback can only take it once the request was sent) */
    InterlockedExchangePointer((PVOID volatile *)&ctx->req, r);
    {
        DWORD_PTR cv = (DWORD_PTR)ctx;
        InterlockedIncrement(&ctx->refs);          /* WinHTTP's, until HANDLE_CLOSING */
        if (!WinHttpSetOption(r, WINHTTP_OPTION_CONTEXT_VALUE, &cv, sizeof(cv))) {
            err = GetLastError();
            InterlockedDecrement(&ctx->refs);
            goto out;
        }
    }
    {
        DWORD opt = WINHTTP_DISABLE_KEEP_ALIVE | WINHTTP_DISABLE_REDIRECTS;
        DWORD cookies = WINHTTP_DISABLE_COOKIES;
        DWORD logon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
        WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &opt, sizeof(opt));
        WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &cookies, sizeof(cookies));
        WinHttpSetOption(r, WINHTTP_OPTION_AUTOLOGON_POLICY, &logon, sizeof(logon));
    }
    if (ep->secure) {
        /* the host is an IP literal: WinHTTP's own name check cannot pass;
         * the name is checked in SENDING_REQUEST instead. Nothing else. */
        DWORD sec = SECURITY_FLAG_IGNORE_CERT_CN_INVALID;
        if (FAIL_SECFLAGS() || !WinHttpSetOption(r, WINHTTP_OPTION_SECURITY_FLAGS, &sec, sizeof(sec))) {
            err = FAIL_SECFLAGS() ? ERROR_INVALID_PARAMETER : GetLastError();
            goto out;
        }
    }
    /* from here on the callback may close r (it lives in ctx->req) */
    local = 0;
    if (!WinHttpSendRequest(r, HDRS, (DWORD)-1L, q, (DWORD)qlen, (DWORD)qlen, (DWORD_PTR)ctx)) {
        err = ctx->aborted ? (unsigned long)ctx->err : GetLastError();
        goto out;
    }
    res = wait_state(ctx, 1, deadline, &err);
    if (res != 1) goto out;
    if (!WinHttpReceiveResponse(r, NULL)) { err = GetLastError(); res = -1; goto out; }
    res = wait_state(ctx, 2, deadline, &err);
    if (res != 1) goto out;
    {
        DWORD st = 0, len = sizeof(st);
        if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &st, &len, WINHTTP_NO_HEADER_INDEX)) {
            err = GetLastError();
            res = -1;
            goto out;
        }
        out->status = st;
    }
    {
        wchar_t w[96];
        DWORD len = sizeof(w) - sizeof(wchar_t);
        if (WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX, w, &len,
                                WINHTTP_NO_HEADER_INDEX)) {
            char a[96];
            DWORD n = len / sizeof(wchar_t), i;
            if (n > 95) n = 95;
            for (i = 0; i < n && w[i]; i++) a[i] = w[i] > 0 && w[i] < 0x80 ? (char)w[i] : '?';
            out->ctype_ok = dohm_ctype_ok(a, i);
        }
    }
    if (out->status == 200) {
        /* up to one byte past the cap, whatever Content-Length said (WinHTTP
         * removes chunked framing; the cap applies to the decoded body) */
        for (;;) {
            int rr;
            if (got >= RD_MAX) break;
            InterlockedExchange(&ctx->rd_done, 0);
            if (!WinHttpReadData(r, ctx->rdbuf + got, (DWORD)(RD_MAX - got), NULL)) {
                err = GetLastError();
                res = -1;
                goto out;
            }
            rr = wait_read(ctx, deadline, &err);
            if (rr == PROBE_CANCELLED) { res = PROBE_CANCELLED; goto out; }
            if (rr != 1) { res = -1; goto out; }
            if (ctx->rd_len <= 0) break;                       /* end of the body */
            got += ctx->rd_len > RD_MAX - got ? RD_MAX - got : (int)ctx->rd_len;
        }
    }
    ok = 1;
out:
    out->secflags = (unsigned long)ctx->secflags;
    /* this thread's handles, children first; r only if the callback did not
     * take it (closing it aborts anything still pending) */
    if (r) req_take_close(ctx);
    if (cn) WinHttpCloseHandle(cn);
    if (s) WinHttpCloseHandle(s);
    out->reached_send = ctx->reached_send != 0;
    out->cert_read = (int)ctx->cert_read;
    out->name_ok = (int)ctx->name_ok;
    out->aborted = ctx->aborted != 0;
    {
        LONGLONG c0 = stamp_get(&ctx->connecting), s0 = stamp_get(&ctx->sending);
        if (c0 && s0) out->tls_ms = (int)((s0 - c0) * 1000 / qpc_freq());
    }
    out->total_ms = (int)((qpc_now() - t0) * 1000 / qpc_freq());
    if (res == PROBE_CANCELLED) {
        out->why = DOHM_CANCEL;
    } else if (ok) {
        out->body_len = got;
        out->err = 0;
        out->why = dohm_check_response(out->status, ctx->rdbuf, (size_t)got);
    } else {
        if (ctx->aborted) err = (unsigned long)ctx->err;
        out->err = err;
        out->why = local ? DOHM_LOCAL : why_of_err(err, out->secflags);
        /* a deadline that coincided with the cancel signal: cancelled */
        if (out->why == DOHM_TIMEOUT && probe_cancelled()) out->why = DOHM_CANCEL;
    }
    ctx_release(ctx);
}

void dohreq_post(const dohreq_ep_t *ep, DWORD total_ms, dohreq_result_t *out) {
    post_until(ep, qpc_now() + (LONGLONG)total_ms * qpc_freq() / 1000, out);
}

typedef struct {
    const dohreq_ep_t *ep;
    LONGLONG deadline;
    dohreq_result_t *out;
} job_t;

static DWORD WINAPI job_run(LPVOID p) {
    job_t *j = (job_t *)p;
    post_until(j->ep, j->deadline, j->out);
    return 0;
}

int dohreq_measure(const dohreq_ep_t *ep, int n, DWORD total_ms, dohreq_result_t *out) {
    job_t jobs[2];
    HANDLE th[2] = { NULL, NULL };
    LONGLONG deadline = qpc_now() + (LONGLONG)total_ms * qpc_freq() / 1000;
    int cancelled = 0;
    if (n < 0) n = 0;
    if (n > 2) n = 2;
    for (int i = 0; i < n; i++) {
        jobs[i].ep = &ep[i];
        jobs[i].deadline = deadline;
        jobs[i].out = &out[i];
        th[i] = CreateThread(NULL, 64 * 1024, job_run, &jobs[i], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!th[i]) job_run(&jobs[i]);              /* same deadline, one after the other */
    }
    /* every worker ends by itself at the deadline or on the cancel signal */
    for (int i = 0; i < n; i++) {
        if (th[i]) {
            WaitForSingleObject(th[i], INFINITE);
            CloseHandle(th[i]);
        }
        if (out[i].why == DOHM_CANCEL) cancelled = 1;
    }
    return cancelled || probe_cancelled() ? PROBE_CANCELLED : 0;
}
