/*
 * TurkishDPI - connectivity probes used by the auto-detector.
 *
 *  - probe_https(): does a real TLS handshake + HTTP HEAD with WinHTTP, so the
 *    result reflects DNS poisoning, SNI blocking and RST injection exactly the
 *    way a browser would see them (idea from Shroudly's blockcheck/autopilot).
 *  - probe_dns(): asks a resolver on a non-standard port for an A record to
 *    find out which DNS server is reachable from this network.
 *  - probe_collect_netkind(): facts about the network as a whole after a
 *    failure (captive portal, clock, proxy settings read only, certificate
 *    failures and the root of the control sites' chains); see probe.h.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "syslib.h"
#include "sysdll.h"
#include "probe.h"
#include "reach.h"
#include "dnswire.h"
#include "netkind.h"

/* ---------- cancellation ---------- */

/* The cancel signal: a manual-reset event, created once on first use. */
static INIT_ONCE g_cancel_once = INIT_ONCE_STATIC_INIT;
static HANDLE g_cancel_ev;

static BOOL CALLBACK cancel_init(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o; (void)p; (void)c;
    g_cancel_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    return TRUE;
}

static HANDLE cancel_event(void) {
    InitOnceExecuteOnce(&g_cancel_once, cancel_init, NULL, NULL);
    return g_cancel_ev;
}

/*
 * Latched for good once probe_cancel_latch() ran (exit): from then on the
 * signal can never be cleared again. The latch is set before the event, and
 * a reset re-checks it after clearing the event, so a reset that raced with
 * the latch puts the signal back:
 *   latch:  latched = 1; SetEvent
 *   reset:  if (latched) return; ResetEvent; if (latched) SetEvent
 * Whatever the interleaving, after both have run the event is set (every
 * reset that cleared it after the latch's SetEvent sees latched = 1 in its
 * second check; the Interlocked operations are full barriers).
 */
static volatile LONG g_cancel_latched;

void probe_cancel(void) {
    HANDLE e = cancel_event();
    if (e) SetEvent(e);
}

void probe_cancel_latch(void) {
    InterlockedExchange(&g_cancel_latched, 1);
    probe_cancel();
}

void probe_cancel_reset(void) {
    HANDLE e = cancel_event();
    if (!e || InterlockedCompareExchange(&g_cancel_latched, 0, 0)) return;
    ResetEvent(e);
    if (InterlockedCompareExchange(&g_cancel_latched, 0, 0)) SetEvent(e);
}

void probe_test_unlatch(void) {
    InterlockedExchange(&g_cancel_latched, 0);
}

HANDLE probe_cancel_event(void) {
    return cancel_event();
}

int probe_cancelled(void) {
    HANDLE e = cancel_event();
    return e && WaitForSingleObject(e, 0) == WAIT_OBJECT_0;
}

/* Waits for h or the cancel signal, ms at most: WAIT_OBJECT_0 (h),
 * WAIT_OBJECT_0 + 1 (cancelled) or anything else (time-out, failure). */
static DWORD wait_or_cancel(HANDLE h, DWORD ms) {
    HANDLE w[2];
    w[0] = h;
    w[1] = cancel_event();
    if (!w[1]) return WaitForSingleObject(h, ms);
    return WaitForMultipleObjects(2, w, FALSE, ms);
}

/* The same with a caller's own stop event too (NULL none): either signal
 * returns WAIT_OBJECT_0 + 1. */
static DWORD wait_or_stop(HANDLE h, HANDLE stop, DWORD ms) {
    HANDLE w[3];
    DWORD n = 1, r;
    w[0] = h;
    if (cancel_event()) w[n++] = cancel_event();
    if (stop) w[n++] = stop;
    r = WaitForMultipleObjects(n, w, FALSE, ms);
    return r > WAIT_OBJECT_0 && r < WAIT_OBJECT_0 + n ? WAIT_OBJECT_0 + 1 : r;
}

static int stopped(HANDLE stop) {
    return stop && WaitForSingleObject(stop, 0) == WAIT_OBJECT_0;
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

/* ms from now until deadline (0 when passed) */
static DWORD ms_until(LONGLONG deadline) {
    LONGLONG now = qpc_now(), f = qpc_freq();
    if (now >= deadline) return 0;
    return (DWORD)((deadline - now) * 1000 / f);
}

/* ---------- HTTPS probes ---------- */

/*
 * One request context per attempt, on the heap. WinHTTP runs in asynchronous
 * mode: the worker thread that opened the handles is the only one that ever
 * calls WinHTTP on them and the only one that closes them - it waits for a
 * completion, the round's deadline or the cancel signal, then closes the
 * request handle itself, which aborts whatever is still in flight. So no
 * handle is ever closed twice or used after another thread closed it.
 *
 * The context is shared with WinHTTP's callback threads and reference
 * counted: one reference for the worker, one for WinHTTP, taken only once the
 * handle carries the context (WINHTTP_OPTION_CONTEXT_VALUE). WinHTTP's
 * reference is dropped by WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING, the last
 * callback WinHTTP makes for a handle; nothing after it touches the context.
 * Whoever drops the last reference frees it (and its event).
 *
 * Phase timestamps (QueryPerformanceCounter): what we report as a site's
 * latency is the connection set-up time (TCP + TLS handshake): that is what a
 * DPI tool can add or remove. DNS time and the server's own time to build its
 * page are left out, otherwise a slow web server would look like a slow
 * bypass.
 */
#define RD_CAP 64                  /* body bytes a probe ever reads (the captive check) */

typedef struct {
    volatile LONG refs;
    HANDLE ev;                     /* auto-reset: a completion or an error arrived */
    volatile LONG state;           /* 0 none, 1 request sent, 2 headers there, -1 error */
    volatile LONG err;             /* WinHTTP error of state -1 */
    volatile LONG secflags;        /* WINHTTP_CALLBACK_STATUS_FLAG_* of SECURE_FAILURE */
    volatile LONG rd_done;         /* the read in flight completed (rd_len bytes) */
    volatile LONG rd_len;
    LONGLONG connecting, sending;
    /* WinHttpReadData's target lives here, not on a stack: a read still in
     * flight when the request handle is closed can only write into memory
     * that stays allocated until WinHTTP's last callback (HANDLE_CLOSING) */
    char rdbuf[RD_CAP];
} req_ctx_t;

static volatile LONG g_live_req;   /* contexts allocated and not yet freed (tests) */

long probe_test_live_requests(void) {
    return (long)g_live_req;
}

static volatile LONG g_https_port = INTERNET_DEFAULT_HTTPS_PORT;

void probe_test_https_port(unsigned short port) {
    InterlockedExchange(&g_https_port, port ? port : INTERNET_DEFAULT_HTTPS_PORT);
}

static req_ctx_t *ctx_new(void) {
    req_ctx_t *c = (req_ctx_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(req_ctx_t));
    if (!c) return NULL;
    c->ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!c->ev) {
        HeapFree(GetProcessHeap(), 0, c);
        return NULL;
    }
    c->refs = 1;                                   /* the worker's */
    InterlockedIncrement(&g_live_req);
    return c;
}

static void ctx_release(req_ctx_t *c) {
    if (InterlockedDecrement(&c->refs) == 0) {
        CloseHandle(c->ev);
        HeapFree(GetProcessHeap(), 0, c);
        InterlockedDecrement(&g_live_req);
    }
}

static void CALLBACK status_cb(HINTERNET h, DWORD_PTR ctx, DWORD status, LPVOID info, DWORD len) {
    req_ctx_t *c = (req_ctx_t *)ctx;
    (void)h;
    if (!c) return;                                /* the session and connection handles */
    switch (status) {
    case WINHTTP_CALLBACK_STATUS_CONNECTING_TO_SERVER:
        if (!c->connecting) c->connecting = qpc_now();
        break;
    case WINHTTP_CALLBACK_STATUS_SENDING_REQUEST:
        if (!c->sending) c->sending = qpc_now();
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
        /* comes before the REQUEST_ERROR that ends the request */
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
        InterlockedExchange(&c->err, info ? (LONG)((WINHTTP_ASYNC_RESULT *)info)->dwError : 0);
        InterlockedExchange(&c->state, -1);
        SetEvent(c->ev);
        break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
        ctx_release(c);                            /* WinHTTP's reference: its last callback */
        break;
    default:
        break;
    }
}

/* Waits until the context reaches `want` (1 or 2): 1 reached, 0 failed
 * (*err set: the WinHTTP error, or ERROR_WINHTTP_TIMEOUT at the deadline),
 * PROBE_CANCELLED. */
static int wait_state(req_ctx_t *c, LONG want, LONGLONG deadline, unsigned long *err) {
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

/* Waits for the read in flight: 1 done (ctx->rd_len bytes), 0 failed (*err),
 * PROBE_CANCELLED. */
static int wait_read(req_ctx_t *c, LONGLONG deadline, unsigned long *err) {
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

/* ---------- the chain's root (network-kind diagnosis) ---------- */

/*
 * Microsoft's root program as this machine knows it: the authroot CTL that
 * Windows' automatic root update keeps in HKLM (admin-written). Loaded once
 * per collection; NULL ctl = not available (auto-update disabled, crypt32
 * missing): then no root can be called FOREIGN, only UNKNOWN.
 */
typedef struct { PCCTL_CONTEXT ctl; } nk_roots_t;

#define AUTHROOT_KEY L"SOFTWARE\\Microsoft\\SystemCertificates\\AuthRoot\\AutoUpdate"
#define AUTHROOT_MAX (8u << 20)

static void roots_load(nk_roots_t *rt) {
    HKEY k;
    DWORD type = 0, size = 0;
    BYTE *buf;
    rt->ctl = NULL;
    if (!sysdll_crypt32()) return;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, AUTHROOT_KEY, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExW(k, L"EncodedCtl", NULL, &type, NULL, &size) == ERROR_SUCCESS && type == REG_BINARY &&
        size > 0 && size <= AUTHROOT_MAX &&
        (buf = (BYTE *)HeapAlloc(GetProcessHeap(), 0, size)) != NULL) {
        DWORD got = size;
        if (RegQueryValueExW(k, L"EncodedCtl", NULL, &type, buf, &got) == ERROR_SUCCESS && type == REG_BINARY &&
            got > 0 && got <= size)
            rt->ctl = sd_CertCreateCTLContext(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, buf, got);   /* copies */
        HeapFree(GetProcessHeap(), 0, buf);
    }
    RegCloseKey(k);
}

static void roots_free(nk_roots_t *rt) {
    if (rt->ctl) sd_CertFreeCTLContext(rt->ctl);
    rt->ctl = NULL;
}

/* One name attribute of cert (issuer's when `issuer`) narrowed to ASCII and
 * matched against the antivirus table; the text is wiped before returning
 * (it is never stored, logged or returned). -1 if no vendor matched. */
static int name_vendor(PCCERT_CONTEXT cert, void *oid, int issuer) {
    wchar_t w[160];
    char a[160];
    DWORD n;
    int v = -1;
    n = sd_CertGetNameStringW(cert, CERT_NAME_ATTR_TYPE, issuer ? CERT_NAME_ISSUER_FLAG : 0, oid, w, 160);
    if (n > 1 && n <= 160) {
        DWORD i;
        for (i = 0; i + 1 < n && w[i]; i++) a[i] = w[i] > 0 && w[i] < 0x80 ? (char)w[i] : '?';
        a[i] = 0;
        v = netkind_av_match(a);
    }
    SecureZeroMemory(w, sizeof(w));
    SecureZeroMemory(a, sizeof(a));
    return v;
}

static int cert_vendor(PCCERT_CONTEXT cert, int issuer) {
    int v = name_vendor(cert, (void *)szOID_ORGANIZATION_NAME, issuer);
    if (v < 0) v = name_vendor(cert, (void *)szOID_COMMON_NAME, issuer);
    return v;
}

/*
 * The server certificate WinHTTP saw on request r (after an answer, or after
 * a certificate failure - the handshake got that far), its chain rebuilt
 * locally and its top classified:
 *   PUBLIC   the top is a self-signed root listed in the authroot CTL
 *   AV       the top's (or, for a partial chain, its issuer's) organisation
 *            or common name names an antivirus vendor (netkind_av_match)
 *   FOREIGN  a self-signed top that is neither, and the CTL was available
 *   UNKNOWN  anything that cannot be decided (partial chain without a vendor
 *            name, no CTL, chain building failed)
 * The chain is built from what the server sent plus the local stores only:
 * no AIA fetch, no root auto-update, no revocation check - no network traffic.
 * Nothing is trusted or changed because of the result.
 */
/* FNV-1a, 64 bit: the leaf's issuer name (DER) as an opaque id (0 reserved) */
static unsigned long long issuer_hash(PCCERT_CONTEXT cert) {
    unsigned long long h = 1469598103934665603ULL;
    const CERT_NAME_BLOB *b;
    if (!cert || !cert->pCertInfo) return 0;
    b = &cert->pCertInfo->Issuer;
    if (!b->pbData || b->cbData == 0) return 0;
    for (DWORD i = 0; i < b->cbData; i++) {
        h ^= b->pbData[i];
        h *= 1099511628211ULL;
    }
    return h ? h : 1;
}

static void chain_root(HINTERNET r, const nk_roots_t *rt, int *root, int *av, unsigned long long *issuer) {
    PCCERT_CONTEXT cert = NULL;
    PCCERT_CHAIN_CONTEXT chain = NULL;
    DWORD len = sizeof(cert);
    CERT_CHAIN_PARA para;

    *root = NK_ROOT_NONE;
    *av = -1;
    *issuer = 0;
    if (!sysdll_crypt32()) return;
    if (!WinHttpQueryOption(r, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &cert, &len) || !cert) return;
    *root = NK_ROOT_UNKNOWN;
    *issuer = issuer_hash(cert);
    ZeroMemory(&para, sizeof(para));
    /* the original (Windows 2000) layout: valid on every version */
    para.cbSize = (DWORD)(offsetof(CERT_CHAIN_PARA, RequestedUsage) + sizeof(CERT_USAGE_MATCH));
    if (sd_CertGetCertificateChain(NULL, cert, NULL, cert->hCertStore, &para,
                                   CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL | CERT_CHAIN_DISABLE_AUTH_ROOT_AUTO_UPDATE,
                                   NULL, &chain) && chain &&
        chain->cChain > 0 && chain->rgpChain[0] && chain->rgpChain[0]->cElement > 0) {
        PCERT_SIMPLE_CHAIN sc = chain->rgpChain[0];
        PCERT_CHAIN_ELEMENT top = sc->rgpElement[sc->cElement - 1];
        int self = (top->TrustStatus.dwInfoStatus & CERT_TRUST_IS_SELF_SIGNED) != 0;
        int v;
        if (self && rt && rt->ctl &&
            sd_CertFindSubjectInCTL(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, CTL_CERT_SUBJECT_TYPE,
                                    (void *)top->pCertContext, rt->ctl, 0)) {
            *root = NK_ROOT_PUBLIC;
        } else if ((v = cert_vendor(top->pCertContext, 0)) >= 0 ||
                   (!self && (v = cert_vendor(top->pCertContext, 1)) >= 0)) {
            *root = NK_ROOT_AV;
            *av = v;
        } else if (self && rt && rt->ctl) {
            *root = NK_ROOT_FOREIGN;
        }
    }
    if (chain) sd_CertFreeCertificateChain(chain);
    sd_CertFreeCertificateContext(cert);
}

/* ---------- one request ---------- */

typedef struct {
    /* in */
    const wchar_t *host;
    INTERNET_PORT port;
    int secure;                    /* HTTPS; else plain HTTP */
    const wchar_t *verb, *path;
    int want_body, want_date;
    const nk_roots_t *roots;       /* non-NULL: classify the chain's root (HTTPS) */
    /* out */
    unsigned long err;             /* WinHTTP error of a failure, 0 after an answer */
    unsigned long secflags;        /* SECURE_FAILURE flags seen */
    DWORD status;
    char body[RD_CAP + 1];         /* want_body: the first RD_CAP bytes, zero-terminated */
    int body_len, body_more;       /* body_more: there was more than RD_CAP bytes */
    char date[72];                 /* want_date: the Date header, ASCII */
    int has_date;
    long long local_unix;          /* the system clock when the headers came */
    int root, av;                  /* nk_root_t, vendor index */
    unsigned long long issuer_id;  /* leaf issuer hash, 0 = not seen */
} req_t;

static void req_init(req_t *q, const wchar_t *host, INTERNET_PORT port, int secure, const wchar_t *verb,
                     const wchar_t *path) {
    ZeroMemory(q, sizeof(*q));
    q->host = host;
    q->port = port;
    q->secure = secure;
    q->verb = verb;
    q->path = path;
    q->av = -1;
}

static long long unix_now(void) {
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (long long)((u.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

/* One attempt, until `deadline` (QPC). Returns the connection set-up time in
 * ms (>= 1) once an HTTP status came back, -1 on failure (q->err: WinHTTP
 * error), or PROBE_CANCELLED. No proxy, no redirects followed, no cookies,
 * no credentials ever sent (autologon policy "high"), keep-alive off. */
static int req_run(req_t *q, LONGLONG deadline) {
    int ok = 0, res = -1;
    LONGLONG t0 = qpc_now();
    HINTERNET s = NULL, c = NULL, r = NULL;
    req_ctx_t *ctx;
    DWORD left = ms_until(deadline);
    unsigned long *err = &q->err;

    *err = ERROR_WINHTTP_TIMEOUT;
    if (left == 0) return -1;
    if (probe_cancelled()) return PROBE_CANCELLED;
    ctx = ctx_new();
    if (!ctx) { *err = ERROR_NOT_ENOUGH_MEMORY; return -1; }
    /* A plain browser-like agent: the probed sites need not learn that
     * TurkishDPI is in use (the ISP cannot see it anyway, it is inside TLS). */
    s = WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64)",
                    WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                    WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!s) { *err = GetLastError(); goto out; }
    sysdll_winhttp_tls(s);
    WinHttpSetTimeouts(s, (int)left, (int)left, (int)left, (int)left);
    /* set before the request handle exists: it inherits the callback */
    if (WinHttpSetStatusCallback(s, status_cb,
                                 WINHTTP_CALLBACK_FLAG_CONNECT_TO_SERVER | WINHTTP_CALLBACK_FLAG_SEND_REQUEST |
                                 WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES |
                                 WINHTTP_CALLBACK_FLAG_SECURE_FAILURE,
                                 0) == WINHTTP_INVALID_STATUS_CALLBACK) {
        *err = GetLastError();
        goto out;
    }
    c = WinHttpConnect(s, q->host, q->port, 0);
    if (!c) { *err = GetLastError(); goto out; }
    r = WinHttpOpenRequest(c, q->verb, q->path, NULL, WINHTTP_NO_REFERER,
                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                           (q->secure ? WINHTTP_FLAG_SECURE : 0) | WINHTTP_FLAG_REFRESH);
    if (!r) { *err = GetLastError(); goto out; }
    {
        DWORD_PTR cv = (DWORD_PTR)ctx;
        /* From here on WinHTTP holds a reference: it calls back with ctx
         * until HANDLE_CLOSING. Without the context nothing would ever
         * report completion: give up (r is closed below, no callback can
         * name ctx). */
        InterlockedIncrement(&ctx->refs);
        if (!WinHttpSetOption(r, WINHTTP_OPTION_CONTEXT_VALUE, &cv, sizeof(cv))) {
            *err = GetLastError();
            InterlockedDecrement(&ctx->refs);      /* never handed out: still ours alone */
            goto out;
        }
    }
    {
        /* Fresh handshake every time, and the first answer counts: a redirect
         * already proves the site is reachable, following it only adds time.
         * No cookies, and never the user's Windows credentials. */
        DWORD opt = WINHTTP_DISABLE_KEEP_ALIVE | WINHTTP_DISABLE_REDIRECTS;
        DWORD cookies = WINHTTP_DISABLE_COOKIES;
        DWORD logon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
        WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &opt, sizeof(opt));
        /* separate calls: one the system might refuse cannot take the others with it */
        WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &cookies, sizeof(cookies));
        WinHttpSetOption(r, WINHTTP_OPTION_AUTOLOGON_POLICY, &logon, sizeof(logon));
    }
    if (!WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                            (DWORD_PTR)ctx)) {
        *err = GetLastError();
        goto out;
    }
    res = wait_state(ctx, 1, deadline, err);
    if (res != 1) goto out;
    if (!WinHttpReceiveResponse(r, NULL)) { *err = GetLastError(); res = -1; goto out; }
    res = wait_state(ctx, 2, deadline, err);
    if (res != 1) goto out;
    {
        DWORD status = 0, len = sizeof(status);
        if (WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &len,
                                WINHTTP_NO_HEADER_INDEX)) {
            ok = status >= 100 && status < 600;
            q->status = status;
        } else {
            *err = GetLastError();
        }
    }
    if (ok && q->want_date) {
        wchar_t w[64];
        DWORD len = sizeof(w) - sizeof(wchar_t);
        q->local_unix = unix_now();
        if (WinHttpQueryHeaders(r, WINHTTP_QUERY_DATE, WINHTTP_HEADER_NAME_BY_INDEX, w, &len,
                                WINHTTP_NO_HEADER_INDEX)) {
            DWORD n = len / sizeof(wchar_t), i;
            if (n > 63) n = 63;
            for (i = 0; i < n && w[i]; i++) q->date[i] = w[i] > 0 && w[i] < 0x80 ? (char)w[i] : '?';
            q->date[i] = 0;
            q->has_date = 1;
        }
    }
    if (ok && q->want_body) {
        int got = 0;
        for (;;) {
            int rr;
            if (got >= RD_CAP) { q->body_more = 1; break; }
            InterlockedExchange(&ctx->rd_done, 0);
            if (!WinHttpReadData(r, ctx->rdbuf + got, (DWORD)(RD_CAP - got), NULL)) {
                ok = 0;
                *err = GetLastError();
                break;
            }
            rr = wait_read(ctx, deadline, err);
            if (rr == PROBE_CANCELLED) { res = PROBE_CANCELLED; ok = 0; goto out; }
            if (rr != 1) { ok = 0; break; }
            if (ctx->rd_len <= 0) break;                       /* end of the body */
            got += ctx->rd_len > RD_CAP - got ? RD_CAP - got : (int)ctx->rd_len;
        }
        if (ok) {
            memcpy(q->body, ctx->rdbuf, (size_t)got);
            q->body[got] = 0;
            q->body_len = got;
        }
    }
    if (ok) *err = 0;
out:
    if (res != PROBE_CANCELLED) {
        q->secflags = (unsigned long)ctx->secflags;
        /* the certificate: after an answer, or after a certificate failure
         * (the handshake reached the server's certificate) */
        if (r && q->secure && q->roots &&
            (ok || (*err == ERROR_WINHTTP_SECURE_FAILURE && (q->secflags & DIAG_CERT_ANY))))
            chain_root(r, q->roots, &q->root, &q->av, &q->issuer_id);
    }
    /* this thread's handles, closed by this thread only, children first;
     * closing r aborts anything still pending on it */
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    if (res == PROBE_CANCELLED) {
        ctx_release(ctx);
        return PROBE_CANCELLED;
    }
    if (ok) {
        /* read before our reference goes: the timestamps were written before
         * the completions this thread waited for */
        LONGLONG a = ctx->connecting ? ctx->connecting : t0;
        LONGLONG b = ctx->sending ? ctx->sending : qpc_now();
        int ms = (int)((b - a) * 1000 / qpc_freq());
        ctx_release(ctx);
        return ms < 1 ? 1 : ms;
    }
    ctx_release(ctx);
    return -1;
}

/* One HTTPS HEAD attempt (see req_run). */
static int https_once(const wchar_t *host, LONGLONG deadline, unsigned long *err) {
    req_t q;
    int ms;
    req_init(&q, host, (INTERNET_PORT)g_https_port, 1, L"HEAD", L"/");
    ms = req_run(&q, deadline);
    *err = q.err;
    return ms;
}

int probe_retry_worth(unsigned long err, DWORD left_ms) {
    if (err == ERROR_WINHTTP_TIMEOUT || err == ERROR_WINHTTP_OPERATION_CANCELLED) return 0;
    return left_ms >= PROBE_RETRY_MIN_LEFT_MS;
}

typedef struct {
    const wchar_t *host;
    LONGLONG deadline;             /* the round's, shared by every host */
    int ok, ms, cancelled;
} https_job_t;

static DWORD WINAPI https_thread(LPVOID p) {
    https_job_t *j = (https_job_t *)p;
    unsigned long err = 0;
    int ms = https_once(j->host, j->deadline, &err);
    /* A second attempt only after a fast failure (an injected reset, a
     * refused connection, a name or TLS error that may be passing). Not after
     * a time-out: TCP itself already resends a lost SYN or segment within the
     * round (1-3 s retransmission timers in a 5 s round), so a second full
     * round mostly doubled the wait on a dead site (10 instead of 5 s). */
    if (ms == -1 && probe_retry_worth(err, ms_until(j->deadline)))
        ms = https_once(j->host, j->deadline, &err);
    j->cancelled = ms == PROBE_CANCELLED;
    j->ms = ms >= 0 ? ms : -1;
    j->ok = ms >= 0;
    return 0;
}

int probe_https_many(const wchar_t **hosts, int count, DWORD timeout_ms, int *results, int *lat_ms) {
    HANDLE th[PROBE_MAX_HOSTS];
    https_job_t jobs[PROBE_MAX_HOSTS];
    int i, n = count > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : count, okc = 0, cancelled = 0;
    LONGLONG deadline = qpc_now() + (LONGLONG)timeout_ms * qpc_freq() / 1000;

    if (n < 0) n = 0;
    for (i = 0; i < n; i++) {
        jobs[i].host = hosts[i];
        jobs[i].deadline = deadline;
        jobs[i].ok = 0;
        jobs[i].ms = -1;
        jobs[i].cancelled = 0;
        th[i] = CreateThread(NULL, 64 * 1024, https_thread, &jobs[i],
                             STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!th[i]) https_thread(&jobs[i]);
    }
    /* Every worker ends by itself at the deadline or on the cancel signal
     * (and then within milliseconds): waiting for all of them is bounded,
     * and the jobs on this stack outlive their threads. */
    for (i = 0; i < n; i++) {
        if (th[i]) {
            WaitForSingleObject(th[i], INFINITE);
            CloseHandle(th[i]);
        }
        if (jobs[i].cancelled) cancelled = 1;
        if (jobs[i].ok) okc++;
    }
    if (cancelled || probe_cancelled()) okc = PROBE_CANCELLED;
    for (i = 0; i < n; i++) {
        if (results) results[i] = okc == PROBE_CANCELLED ? 0 : jobs[i].ok;
        if (lat_ms) lat_ms[i] = okc == PROBE_CANCELLED ? -1 : jobs[i].ms;
    }
    return okc;
}

int probe_https(const wchar_t *host, DWORD timeout_ms) {
    const wchar_t *h[1] = { host };
    int r = probe_https_many(h, 1, timeout_ms, NULL, NULL);
    return r == PROBE_CANCELLED ? PROBE_CANCELLED : r == 1;
}

/* RtlGenRandom (advapi32!SystemFunction036), resolved by hand: its header
 * declaration differs between the MinGW and Microsoft SDKs. */
static volatile LONG g_force_fallback;

/* advapi32 is a KnownDLL; a process that does not link it (the test exe)
 * loads it from System32 and keeps it. */
static int random_bytes(void *buf, ULONG len) {
    typedef BOOLEAN (WINAPI *rtlgen_fn)(PVOID, ULONG);
    static rtlgen_fn f;                      /* resolved once; a race resolves it twice, harmlessly */
    if (!f) {
        HMODULE adv = GetModuleHandleW(L"advapi32.dll");
        if (!adv) adv = load_system_dll(L"advapi32.dll");
        if (adv) f = (rtlgen_fn)(void *)GetProcAddress(adv, "SystemFunction036");
    }
    return f && f(buf, len);
}

/* When no random generator is available: a counter run through an odd
 * multiplier and a per-process offset. That is a bijection on 16 bits, so no
 * two ids within 65536 consecutive queries of the process are equal. */
static unsigned short fallback_id(void) {
    static volatile LONG counter, offset;
    LONG c = InterlockedIncrement(&counter);
    if (!offset) {
        LONG o = (LONG)((GetTickCount() ^ (GetCurrentProcessId() << 7) ^ GetCurrentThreadId()) | 0x10000u);
        InterlockedCompareExchange(&offset, o, 0);
    }
    return (unsigned short)(((unsigned)c * 40503u) ^ (unsigned)offset);
}

int probe_test_id_source(int force_fallback) {
    unsigned short x;
    InterlockedExchange(&g_force_fallback, force_fallback != 0);
    return random_bytes(&x, sizeof(x)) ? 1 : 0;
}

/* A fresh, unpredictable transaction id that differs from `other` (an off-path
 * sender must not be able to forge the answer that decides which resolver is
 * used, and a late answer to one attempt must never pass for the next). */
static unsigned short new_dns_id(int have_other, unsigned short other) {
    unsigned short id = 0;
    for (int k = 0; k < 8; k++) {
        if (g_force_fallback || !random_bytes(&id, sizeof(id))) id = fallback_id();
        if (!have_other || id != other) return id;
    }
    return (unsigned short)(other + 1);
}

#define DNS_MAX_TRIES 2

/*
 * One query per attempt, each with its own id. An answer is attributed to the
 * attempt whose id it carries, so a late answer to attempt 1 that arrives
 * after attempt 2 was sent is timed from attempt 1's send time (before, both
 * attempts shared the id and such an answer looked far too fast). The socket
 * is connected: the stack drops datagrams from any other address or port.
 * Anything that is not the answer to one of our queries (other id, other
 * question, malformed) is ignored until the attempt's time is up; an answer
 * that is the real reply but not usable (NXDOMAIN, forged address, no A
 * record) ends the attempt.
 * The socket is non-blocking with an event (WSAEventSelect, FD_READ); each
 * wait is on that event and the cancel signal together.
 */
/* nx (may be NULL): set to 1 when the answer to an attempt's own query was a
 * real "no such name" (NXDOMAIN) or "no A record" (NODATA) - not a time-out,
 * a lost packet or another error code. stop: the caller's own stop event. */
static int dns_ms_core(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms,
                       unsigned long *addrs, int *naddrs, int *nx, HANDLE stop) {
    SOCKET s;
    WSAEVENT ev;
    struct sockaddr_in sa;
    unsigned char q[512], a[1500];
    unsigned short ids[DNS_MAX_TRIES];
    LONGLONG sent[DNS_MAX_TRIES];
    int ms = -1, tries = 0, cancelled = 0;
    LARGE_INTEGER f;

    if (naddrs) *naddrs = 0;
    if (nx) *nx = 0;
    if (dnsw_build_query(q, sizeof(q), name, 0) == 0) return -1;
    if (probe_cancelled() || stopped(stop)) return PROBE_CANCELLED;

    s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return -1;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (inet_pton(AF_INET, server_v4, &sa.sin_addr) != 1 ||
        connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        closesocket(s);
        return -1;
    }
    ev = WSACreateEvent();
    if (ev == WSA_INVALID_EVENT) {
        closesocket(s);
        return -1;
    }
    if (WSAEventSelect(s, ev, FD_READ) != 0) {
        closesocket(s);
        WSACloseEvent(ev);
        return -1;
    }
    QueryPerformanceFrequency(&f);
    for (int attempt = 0; attempt < DNS_MAX_TRIES && ms < 0 && !cancelled; attempt++) {
        int qlen, over = 0;
        LONGLONG deadline;

        ids[attempt] = new_dns_id(attempt > 0, attempt > 0 ? ids[attempt - 1] : 0);
        qlen = dnsw_build_query(q, sizeof(q), name, ids[attempt]);
        sent[attempt] = qpc_now();
        if (send(s, (const char *)q, qlen, 0) != qlen) break;
        tries = attempt + 1;
        deadline = sent[attempt] + (LONGLONG)timeout_ms * f.QuadPart / 1000;
        while (!over && ms < 0) {
            LONGLONG now, got;
            DWORD left, w;
            int alen, k;
            if (qpc_now() >= deadline) break;       /* also under a stream of junk */
            /* reset first: a datagram that arrives after this recv posts
             * FD_READ again, so the wait below never misses it */
            WSAResetEvent(ev);
            alen = recv(s, (char *)a, sizeof(a), 0);
            got = qpc_now();
            if (alen < 0) {
                int e = WSAGetLastError();
                if (e == WSAEMSGSIZE) continue;     /* bigger than any answer we use: junk */
                if (e != WSAEWOULDBLOCK) break;     /* ICMP unreachable */
                now = qpc_now();
                if (now >= deadline) break;         /* time is up */
                left = (DWORD)((deadline - now) * 1000 / f.QuadPart) + 1;
                w = wait_or_stop(ev, stop, left);
                if (w == WAIT_OBJECT_0 + 1) { cancelled = 1; break; }
                if (w != WAIT_OBJECT_0 && w != WAIT_TIMEOUT) break;
                continue;
            }
            if (alen < 12) continue;
            for (k = 0; k < tries; k++)
                if (ids[k] == (unsigned short)((a[0] << 8) | a[1])) break;
            if (k == tries) continue;               /* not one of our queries */
            {
                uint32_t tmp[16];
                int n = 0;
                int v = dnsw_check_answer(a, alen, ids[k], name, tmp, 16, &n);
                /* NXDOMAIN is rcode 3 (low four bits of byte 3); NODATA a
                 * well-formed answer without an A record */
                if (nx && k == attempt && (v == DNSW_NO_A || (v == DNSW_RCODE && (a[3] & 0x0F) == 3))) *nx = 1;
                switch (v) {
                case DNSW_OK:
                    ms = (int)((got - sent[k]) * 1000 / f.QuadPart);
                    if (ms < 1) ms = 1;
                    if (addrs && naddrs) {
                        for (int i = 0; i < n; i++) addrs[i] = (unsigned long)tmp[i];
                        *naddrs = n;
                    }
                    break;
                case DNSW_MALFORMED:
                case DNSW_MISMATCH:
                    break;                          /* junk: keep waiting */
                default:
                    /* A real but unusable reply (error code, forged address, no A
                     * record) to THIS attempt's query ends the attempt. One to an
                     * earlier attempt (it arrives after we sent the next query) is
                     * ignored: that query's time is over and this attempt waits for
                     * its own answer. */
                    if (k == attempt) over = 1;
                    break;
                }
            }
        }
    }
    closesocket(s);
    WSACloseEvent(ev);
    if (cancelled && ms < 0) {
        if (naddrs) *naddrs = 0;
        if (nx) *nx = 0;
        return PROBE_CANCELLED;
    }
    if (ms >= 0 && nx) *nx = 0;
    return ms;
}

int probe_dns_ms(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms,
                 unsigned long *addrs, int *naddrs) {
    return dns_ms_core(server_v4, port, name, timeout_ms, addrs, naddrs, NULL, NULL);
}

int probe_dns_ms_nx(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms,
                    unsigned long *addrs, int *naddrs, int *nx) {
    return dns_ms_core(server_v4, port, name, timeout_ms, addrs, naddrs, nx, NULL);
}

int probe_dns(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms) {
    int ms = probe_dns_ms(server_v4, port, name, timeout_ms, NULL, NULL);
    return ms == PROBE_CANCELLED ? PROBE_CANCELLED : ms >= 0;
}

/*
 * Learns the block-page addresses of the network's own resolver: asks it
 * (through the system resolver, cache bypassed) for sites that are commonly
 * blocked, and compares with a clean resolver. An address the network gives
 * for two or more different sites, which the clean resolver never gives for
 * them, is a block page (the decision is dnsw_pick_block_ips). Writes up to
 * max IPv4 addresses (dotted strings).
 */
#define SYSDNS_BYPASS_CACHE 0x00000008u   /* DNS_QUERY_BYPASS_CACHE */
#define SYSDNS_TCP_ONLY     0x00000002u   /* DNS_QUERY_USE_TCP_ONLY */

/*
 * A records of name from the system's (= the network's) resolver, cache
 * bypassed. Returns the number of addresses (0..max), or -1 if the query
 * itself failed. The one place that loads dnsapi.dll and walks DNS_RECORDA,
 * whose layout is declared by hand (verified for x86 and x64):
 * pNext, pName, wType, wDataLength, Flags, dwTtl, dwReserved, Data.
 */
static int system_dns_a(const char *name, DWORD flags, unsigned long *ips, int max) {
    typedef LONG (WINAPI *dnsq_fn)(PCSTR, WORD, DWORD, PVOID, PVOID *, PVOID *);
    typedef VOID (WINAPI *dnsfree_fn)(PVOID, int);
    struct rec { struct rec *next; char *name; WORD type, len; DWORD flags, ttl, res; DWORD ip; };
    HMODULE h = load_system_dll(L"dnsapi.dll");
    dnsq_fn q;
    dnsfree_fn fr;
    PVOID list = NULL;
    int n = -1;
    if (!h) return -1;
    q = (dnsq_fn)(void *)GetProcAddress(h, "DnsQuery_A");
    fr = (dnsfree_fn)(void *)GetProcAddress(h, "DnsRecordListFree");
    if (q && fr && q(name, 1 /* A */, flags | SYSDNS_BYPASS_CACHE, NULL, &list, NULL) == 0) {
        n = 0;
        for (struct rec *r = (struct rec *)list; r && n < max; r = r->next)
            if (r->type == 1) ips[n++] = r->ip;
        if (list) fr(list, 1);
    }
    FreeLibrary(h);
    return n;
}

#define LEARN_CANARIES 5
#define LEARN_ADDRS    DNSW_LEARN_ADDRS
#define LEARN_DEADLINE_MS 6000u    /* all queries together */

/*
 * One job per canary name, on the heap, owned by the worker thread and the
 * caller together (reference count). A worker whose resolver call returns
 * after the caller's deadline still reads its job - the name, the clean
 * resolver's address, the callbacks - so everything it touches is a copy made
 * before the thread starts, never a pointer into the caller's frame.
 */
typedef struct {
    probe_resolvers_t res;         /* function pointers: code, not data */
    probe_clean_t clean_at;        /* the clean resolver (copy) */
    char name[DNSW_MAX_NAME + 2];  /* the canary name (copy) */
    volatile LONG refs;            /* the worker and the waiting caller */
    volatile LONG done;            /* set after the results below are written */
    unsigned long isp[LEARN_ADDRS], clean[LEARN_ADDRS];
    int nisp, nclean;
} learn_job_t;

static void learn_release(learn_job_t *j) {
    if (InterlockedDecrement(&j->refs) == 0) HeapFree(GetProcessHeap(), 0, j);
}

static int default_system_a(const char *name, unsigned long *ips, int max) {
    return system_dns_a(name, 0, ips, max);
}

static int default_clean_a(const probe_clean_t *c, const char *name, unsigned long *ips, int max) {
    int n = 0;
    (void)max;                                       /* probe_dns_ms keeps up to 16 */
    if (probe_dns_ms(c->v4, c->port, name, 1500, ips, &n) < 0) return -1;
    return n;
}

static DWORD WINAPI learn_worker(LPVOID p) {
    learn_job_t *j = (learn_job_t *)p;
    int n = j->res.system_a(j->name, j->isp, LEARN_ADDRS);
    j->nisp = n > 0 ? (n < LEARN_ADDRS ? n : LEARN_ADDRS) : 0;     /* a callback may lie about its count */
    j->nclean = 0;
    if (j->nisp > 0) {
        n = j->res.clean_a(&j->clean_at, j->name, j->clean, LEARN_ADDRS);
        j->nclean = n < 0 ? -1 : (n < LEARN_ADDRS ? n : LEARN_ADDRS);   /* < 0: the query failed */
    }
    InterlockedExchange(&j->done, 1);
    learn_release(j);
    return 0;
}

int probe_learn_block_ips_ex(const probe_resolvers_t *res, const char *clean_v4, unsigned short clean_port,
                             const char *const *canary, int ncanary, DWORD deadline_ms,
                             char out[][16], int max) {
    HANDLE th[LEARN_CANARIES];
    learn_job_t *job[LEARN_CANARIES];
    uint32_t isp[LEARN_CANARIES][LEARN_ADDRS], clean[LEARN_CANARIES][LEARN_ADDRS];
    int nisp[LEARN_CANARIES], nclean[LEARN_CANARIES];
    LONGLONG t_end;
    LARGE_INTEGER f;
    int cancelled = 0;

    if (ncanary > LEARN_CANARIES) ncanary = LEARN_CANARIES;
    if (!res || !clean_v4 || strlen(clean_v4) >= sizeof(((probe_clean_t *)0)->v4)) return 0;
    if (ncanary < 1 || max < 1) return 0;
    if (probe_cancelled()) return PROBE_CANCELLED;
    QueryPerformanceFrequency(&f);
    t_end = qpc_now() + (LONGLONG)deadline_ms * f.QuadPart / 1000;

    /* all queries at once: the engine is stopped meanwhile */
    for (int i = 0; i < ncanary; i++) {
        job[i] = NULL;
        th[i] = NULL;
        if (strlen(canary[i]) > DNSW_MAX_NAME) continue;
        job[i] = (learn_job_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(learn_job_t));
        if (!job[i]) continue;
        job[i]->res = *res;
        strcpy(job[i]->name, canary[i]);
        strcpy(job[i]->clean_at.v4, clean_v4);
        job[i]->clean_at.port = clean_port;
        job[i]->refs = 2;
        th[i] = CreateThread(NULL, 64 * 1024, learn_worker, job[i], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!th[i]) learn_worker(job[i]);           /* no thread: run it here */
    }
    for (int i = 0; i < ncanary; i++) {
        if (!th[i]) continue;
        if (!cancelled) {
            LONGLONG now = qpc_now();
            DWORD left = now >= t_end ? 0 : (DWORD)((t_end - now) * 1000 / f.QuadPart);
            /* one deadline for all of them; the cancel signal ends the wait
             * for every worker at once (they are abandoned like late ones) */
            if (wait_or_cancel(th[i], left) == WAIT_OBJECT_0 + 1) cancelled = 1;
        }
        CloseHandle(th[i]);
    }
    if (cancelled || probe_cancelled()) {
        for (int i = 0; i < ncanary; i++)
            if (job[i]) learn_release(job[i]);
        return PROBE_CANCELLED;
    }
    for (int i = 0; i < ncanary; i++) {
        nisp[i] = 0;
        nclean[i] = 0;
        if (job[i] && job[i]->done) {
            nisp[i] = job[i]->nisp;
            nclean[i] = job[i]->nclean;
            for (int k = 0; k < nisp[i]; k++) isp[i][k] = (uint32_t)job[i]->isp[k];
            for (int k = 0; k < nclean[i]; k++) clean[i][k] = (uint32_t)job[i]->clean[k];
        }
        if (job[i]) learn_release(job[i]);          /* a worker that is late frees it itself */
    }
    return dnsw_pick_block_ips(ncanary, (const uint32_t (*)[LEARN_ADDRS])isp, nisp,
                               (const uint32_t (*)[LEARN_ADDRS])clean, nclean, out, max);
}

int probe_learn_block_ips(const char *clean_v4, unsigned short clean_port,
                          char out[][16], int max) {
    static const char *const canary[LEARN_CANARIES] = { "discord.com", "www.wattpad.com",
                                                        "www.roblox.com", "pastebin.com",
                                                        "imgur.com" };
    probe_resolvers_t r;
    r.system_a = default_system_a;
    r.clean_a = default_clean_a;
    return probe_learn_block_ips_ex(&r, clean_v4, clean_port, canary, LEARN_CANARIES,
                                    LEARN_DEADLINE_MS, out, max);
}

void probe_flush_dns_cache(void) {
    typedef BOOL (WINAPI *flush_fn)(void);
    HMODULE h = load_system_dll(L"dnsapi.dll");
    if (h) {
        flush_fn f = (flush_fn)(void *)GetProcAddress(h, "DnsFlushResolverCache");
        if (f) f();
        FreeLibrary(h);
    }
}

int probe_flush_dns_names(const wchar_t *const *names, int n) {
    /* DnsFlushResolverCacheEntry_W: exported by dnsapi.dll since Windows XP
     * (like DnsFlushResolverCache, not in the SDK headers); removes one
     * name's entry from the DNS client's cache. TRUE is success, also for a
     * name that is not cached; a FALSE (a Windows build on which the call
     * fails) must not leave the probes measuring the cache: the whole cache
     * then, once */
    typedef BOOL (WINAPI *flush1_fn)(PCWSTR);
    HMODULE h = load_system_dll(L"dnsapi.dll");
    flush1_fn f = h ? (flush1_fn)(void *)GetProcAddress(h, "DnsFlushResolverCacheEntry_W") : NULL;
    int failed = 0;
    if (!f) {
        if (h) FreeLibrary(h);
        probe_flush_dns_cache();         /* never measure an old answer: the whole cache then */
        return 1;
    }
    for (int i = 0; i < n; i++)
        if (names[i] && names[i][0] && wcslen(names[i]) < 256 && !f(names[i])) failed = 1;
    FreeLibrary(h);
    if (failed) probe_flush_dns_cache();
    return failed;
}

/* ---------- typed site names ---------- */

/* IdnToAscii lives in kernel32.dll on Windows 8 and later and in
 * normaliz.dll (System32 only) on Windows 7. */
static int idn_to_ascii(const wchar_t *src, int len, wchar_t *dst, int cap) {
    typedef int (WINAPI *idn_fn)(DWORD, LPCWSTR, int, LPWSTR, int);
    idn_fn f = NULL;
    HMODULE k = GetModuleHandleW(L"kernel32.dll"), lib = NULL;
    int r = 0;
    if (k) f = (idn_fn)(void *)GetProcAddress(k, "IdnToAscii");
    if (!f) {
        lib = load_system_dll(L"normaliz.dll");
        if (lib) f = (idn_fn)(void *)GetProcAddress(lib, "IdnToAscii");
    }
    if (f) r = f(0, src, len, dst, cap);
    if (lib) FreeLibrary(lib);
    return r;
}

int probe_normalize_host(const wchar_t *typed, wchar_t *out, size_t cap) {
    unsigned short in[1024], host[DNSW_MAX_NAME + 2];
    char ascii[DNSW_MAX_NAME + 2];
    int n = 0, len, wide = 0;

    if (!out || cap == 0) return 0;
    out[0] = 0;
    if (!typed) return 0;
    while (typed[n]) {
        if (n >= 1023) return 0;
        in[n] = (unsigned short)typed[n];
        n++;
    }
    /* The input is hostile: extract stops at cap-1 units, so what follows never
     * holds more than DNSW_MAX_NAME characters (a longer name is not a name,
     * in Unicode or in punycode, which is never shorter). */
    len = dnsw_host_extract(in, n, host, DNSW_MAX_NAME + 2);
    if (len <= 0 || len > DNSW_MAX_NAME) return 0;
    for (int i = 0; i < len; i++)
        if (host[i] >= 0x80) wide = 1;
    if (wide) {
        wchar_t w[DNSW_MAX_NAME + 2], a[DNSW_MAX_NAME + 2];
        int m;
        /* Deliberate (not a bug): U+0130 (capital dotted I) would become "i" + a
         * combining dot in IDNA and name another site; a Turkish typist who
         * writes a capital dotted I means plain "i". Everything else is left to
         * IdnToAscii (nameprep: case folding, "ss" for sharp s, ...). */
        for (int i = 0; i < len; i++) w[i] = host[i] == 0x130 ? L'i' : (wchar_t)host[i];
        m = idn_to_ascii(w, len, a, DNSW_MAX_NAME + 1);
        if (m <= 0 || m > DNSW_MAX_NAME) return 0;
        for (int i = 0; i < m; i++) {
            if (a[i] == 0 || a[i] >= 0x80) return 0;
            ascii[i] = (char)a[i];
        }
        ascii[m] = 0;
    } else {
        for (int i = 0; i < len; i++) ascii[i] = (char)host[i];
        ascii[len] = 0;
    }
    if (!dnsw_host_check_ascii(ascii)) return 0;
    n = (int)strlen(ascii);
    if ((size_t)n >= cap) return 0;
    for (int i = 0; i <= n; i++) out[i] = (wchar_t)(unsigned char)ascii[i];
    return 1;
}

/* ---------- facts for diagnosing one site (classified in diag.c) ---------- */


/* TCP connection set-up to ip:port (ip in network byte order). ms, or -1;
 * -2 if no socket could be created (cannot tell); PROBE_CANCELLED when
 * `cancellable` and the cancel signal came first. Non-blocking connect with
 * an event (FD_CONNECT) waited for together with the cancel signal. */
static int tcp_connect(unsigned long ip, unsigned short port, DWORD timeout_ms, int cancellable) {
    SOCKET s;
    WSAEVENT ev;
    struct sockaddr_in sa;
    LARGE_INTEGER f, t0, t1;
    int ms = -1;
    if (cancellable && probe_cancelled()) return PROBE_CANCELLED;
    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return -2;
    ev = WSACreateEvent();
    if (ev == WSA_INVALID_EVENT) { closesocket(s); return -2; }
    if (WSAEventSelect(s, ev, FD_CONNECT) != 0) {   /* also makes the socket non-blocking */
        closesocket(s);
        WSACloseEvent(ev);
        return -2;
    }
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = ip;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) == 0) {
        QueryPerformanceCounter(&t1);        /* connected at once (rare, non-blocking) */
        ms = (int)((t1.QuadPart - t0.QuadPart) * 1000 / f.QuadPart);
        if (ms < 1) ms = 1;
    } else if (WSAGetLastError() == WSAEWOULDBLOCK) {
        DWORD w = cancellable ? wait_or_cancel(ev, timeout_ms) : WaitForSingleObject(ev, timeout_ms);
        if (w == WAIT_OBJECT_0 + 1 && cancellable) {
            ms = PROBE_CANCELLED;
        } else if (w == WAIT_OBJECT_0) {
            WSANETWORKEVENTS ne;
            if (WSAEnumNetworkEvents(s, ev, &ne) == 0 && (ne.lNetworkEvents & FD_CONNECT) &&
                ne.iErrorCode[FD_CONNECT_BIT] == 0) {
                QueryPerformanceCounter(&t1);
                ms = (int)((t1.QuadPart - t0.QuadPart) * 1000 / f.QuadPart);
                if (ms < 1) ms = 1;
            }
        }
    }
    closesocket(s);
    WSACloseEvent(ev);
    return ms;
}

int probe_tcp_connect_ms(unsigned long ip, unsigned short port, DWORD timeout_ms) {
    return tcp_connect(ip, port, timeout_ms, 0);
}

/*
 * 1 if the DNS servers of every connected adapter are beyond the local
 * network (netkind_resolver_local). DnsQuery does not say which server
 * answered, so an answer only proves that the line carries traffic when no
 * configured resolver could have answered from its cache (a home router
 * while the WAN is down). 0 when any is local, none is configured, or the
 * list cannot be read. iphlpapi.dll is the one sysdll_init loaded from
 * System32 (never linked).
 */
static int dns_servers_beyond_lan(void) {
    typedef ULONG (WINAPI *gaa_fn)(ULONG, ULONG, PVOID, PIP_ADAPTER_ADDRESSES, PULONG);
    HMODULE h = GetModuleHandleW(L"iphlpapi.dll");
    gaa_fn gaa = h ? (gaa_fn)(void *)GetProcAddress(h, "GetAdaptersAddresses") : NULL;
    ULONG len = 16 * 1024, rc = ERROR_BUFFER_OVERFLOW;
    IP_ADAPTER_ADDRESSES *aa = NULL;
    int seen = 0, local = 0;
    if (!gaa) return 0;
    for (int tries = 0; tries < 3 && rc == ERROR_BUFFER_OVERFLOW; tries++) {
        if (aa) HeapFree(GetProcessHeap(), 0, aa);
        aa = (IP_ADAPTER_ADDRESSES *)HeapAlloc(GetProcessHeap(), 0, len);
        if (!aa) return 0;
        rc = gaa(AF_UNSPEC, GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                 GAA_FLAG_SKIP_FRIENDLY_NAME, NULL, aa, &len);
    }
    if (rc == NO_ERROR) {
        for (IP_ADAPTER_ADDRESSES *a = aa; a && !local; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp) continue;
            for (IP_ADAPTER_DNS_SERVER_ADDRESS *d = a->FirstDnsServerAddress; d && !local; d = d->Next) {
                const SOCKADDR *sa = d->Address.lpSockaddr;
                if (!sa) continue;
                if (sa->sa_family == AF_INET && d->Address.iSockaddrLength >= (INT)sizeof(SOCKADDR_IN)) {
                    local = netkind_resolver_local(4, (const unsigned char *)&((const SOCKADDR_IN *)sa)->sin_addr);
                } else if (sa->sa_family == AF_INET6 && d->Address.iSockaddrLength >= (INT)sizeof(SOCKADDR_IN6)) {
                    local = netkind_resolver_local(6, (const unsigned char *)&((const SOCKADDR_IN6 *)sa)->sin6_addr);
                } else {
                    local = 1;                       /* unknown family: proves nothing */
                }
                seen = 1;
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, aa);
    return rc == NO_ERROR && seen && !local;
}

static int in_list(unsigned long ip, const char (*list)[16], int n) {
    for (int i = 0; i < n; i++) {
        struct in_addr a;
        if (inet_pton(AF_INET, list[i], &a) == 1 && a.s_addr == ip) return 1;
    }
    return 0;
}

/*
 * system_dns_a on its own thread, so the wait can end on the cancel signal
 * (DnsQuery itself cannot be interrupted). The job is on the heap and
 * reference counted like the learning's: a worker abandoned by a cancelled
 * caller finishes on its own copy and frees it.
 */
typedef struct {
    volatile LONG refs;
    char name[256];
    DWORD flags;
    unsigned long ips[16];
    int n;
} sysdns_job_t;

static void sysdns_release(sysdns_job_t *j) {
    if (InterlockedDecrement(&j->refs) == 0) HeapFree(GetProcessHeap(), 0, j);
}

/* Tests only: stands in for system_dns_a in every sysdns_* job (NULL: the
 * real query). Set and cleared only while no job runs. */
static probe_sysdns_fn volatile g_sysdns_hook;

void probe_test_sysdns(probe_sysdns_fn fn) {
    g_sysdns_hook = fn;
}

static DWORD WINAPI sysdns_worker(LPVOID p) {
    sysdns_job_t *j = (sysdns_job_t *)p;
    probe_sysdns_fn hook = g_sysdns_hook;
    j->n = hook ? hook(j->name, j->flags, j->ips, 16) : system_dns_a(j->name, j->flags, j->ips, 16);
    sysdns_release(j);
    return 0;
}

/* The query started on its own thread (*th; NULL when it already ran here,
 * or for the job NULL: no memory - the caller then asks directly).
 * inline_ok 0: no thread means no job (NULL) - the query is never run on the
 * caller's thread, where nothing could interrupt it. */
static sysdns_job_t *sysdns_begin_x(const char *name, DWORD flags, HANDLE *th, int inline_ok) {
    sysdns_job_t *j;
    *th = NULL;
    if (strlen(name) >= sizeof(((sysdns_job_t *)0)->name)) return NULL;
    j = (sysdns_job_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(sysdns_job_t));
    if (!j) return NULL;
    strcpy(j->name, name);
    j->flags = flags;
    j->refs = 2;
    *th = CreateThread(NULL, 64 * 1024, sysdns_worker, j, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!*th) {
        if (!inline_ok) {                    /* both references: the job is gone */
            HeapFree(GetProcessHeap(), 0, j);
            return NULL;
        }
        sysdns_worker(j);                    /* no thread: ask here (it drops the worker's reference) */
    }
    return j;
}

static sysdns_job_t *sysdns_begin(const char *name, DWORD flags, HANDLE *th) {
    return sysdns_begin_x(name, flags, th, 1);
}

#define SYSDNS_TIMED_OUT (-3)

/* Its result after at most ms: the count, -1 (the query failed),
 * SYSDNS_TIMED_OUT (still running: abandoned) or PROBE_CANCELLED. */
static int sysdns_end_x(sysdns_job_t *j, HANDLE th, DWORD ms, unsigned long *ips, int max, HANDLE stop) {
    int n;
    if (th) {
        DWORD w = wait_or_stop(th, stop, ms);
        CloseHandle(th);
        if (w != WAIT_OBJECT_0) {            /* cancelled, timed out, or the wait failed: abandon it */
            sysdns_release(j);
            return w == WAIT_OBJECT_0 + 1 ? PROBE_CANCELLED : w == WAIT_TIMEOUT ? SYSDNS_TIMED_OUT : -1;
        }
    }
    n = j->n;
    if (n > max) n = max;
    for (int i = 0; i < n; i++) ips[i] = j->ips[i];
    sysdns_release(j);
    return n;
}

static int sysdns_end(sysdns_job_t *j, HANDLE th, DWORD ms, unsigned long *ips, int max) {
    return sysdns_end_x(j, th, ms, ips, max, NULL);
}

/* system_dns_a, or PROBE_CANCELLED (max <= 16) */
static int system_dns_a_c(const char *name, DWORD flags, unsigned long *ips, int max) {
    sysdns_job_t *j;
    HANDLE th;
    if (probe_cancelled()) return PROBE_CANCELLED;
    if (strlen(name) >= sizeof(j->name)) return -1;
    j = sysdns_begin(name, flags, &th);
    if (!j) return system_dns_a(name, flags, ips, max);
    return sysdns_end(j, th, INFINITE, ips, max);
}

typedef struct {
    const wchar_t *host;
    DWORD timeout_ms;
    int ok;                              /* 1, 0 or PROBE_CANCELLED */
    unsigned long err, secflags;         /* how the last attempt failed */
} https_bg_t;

/* probe_https of one host (same retry rule), keeping how it failed */
static DWORD WINAPI https_bg(LPVOID p) {
    https_bg_t *j = (https_bg_t *)p;
    LONGLONG deadline = qpc_now() + (LONGLONG)j->timeout_ms * qpc_freq() / 1000;
    req_t q;
    int ms;
    req_init(&q, j->host, (INTERNET_PORT)g_https_port, 1, L"HEAD", L"/");
    ms = req_run(&q, deadline);
    if (ms == -1 && probe_retry_worth(q.err, ms_until(deadline))) {
        req_init(&q, j->host, (INTERNET_PORT)g_https_port, 1, L"HEAD", L"/");
        ms = req_run(&q, deadline);
    }
    j->err = ms >= 0 ? 0 : q.err;
    j->secflags = ms >= 0 ? 0 : q.secflags;
    j->ok = ms == PROBE_CANCELLED || probe_cancelled() ? PROBE_CANCELLED : ms >= 0;
    return 0;
}

int probe_https_class(const wchar_t *host, DWORD timeout_ms, int *fail) {
    https_bg_t job = { host, timeout_ms, 0, 0, 0 };
    unsigned cert = 0;
    *fail = DIAG_HTTPS_OK;
    if (probe_cancelled()) return PROBE_CANCELLED;
    https_bg(&job);
    if (job.ok == PROBE_CANCELLED) return PROBE_CANCELLED;
    if (job.ok != 1) *fail = (int)diag_https_class(job.err, job.secflags, &cert);
    return job.ok == 1;
}

int probe_collect_facts(const wchar_t *host, const char *clean_v4, unsigned short clean_port,
                        const char (*block_ips)[16], int nblock, DWORD timeout_ms,
                        diag_facts_t *out) {
    char name[256];
    unsigned long sys_ip[16], clean_ip[16], try_ip[2];
    int ntry = 0, n, cancelled = 0;
    https_bg_t job = { host, timeout_ms, 0, 0, 0 };
    HANDLE th;
    wchar_t ascii_host[DNSW_MAX_NAME + 2];

    memset(out, 0, sizeof(*out));
    if (probe_cancelled()) return PROBE_CANCELLED;
    /* A name with non-ASCII characters (IDN) must be in its punycode form
     * before it goes to DNS and WinHTTP; the caller should have done that
     * (probe_normalize_host), this is the safety net. */
    for (const wchar_t *c = host; *c; c++)
        if (*c >= 0x80) {
            if (!probe_normalize_host(host, ascii_host, DNSW_MAX_NAME + 2)) return 0;
            job.host = ascii_host;
            break;
        }
    if (WideCharToMultiByte(CP_ACP, 0, job.host, -1, name, sizeof(name), NULL, NULL) <= 0) return 0;

    /* The full HTTPS request takes longest: it runs while the facts below
     * are collected instead of after them. It ends by itself on the cancel
     * signal too, so the wait for it at the end is short either way. */
    th = CreateThread(NULL, 64 * 1024, https_bg, &job, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);

    /* The network's own resolver. Over TCP first: the engine diverts only UDP
     * port 53, so this sees the network's real (possibly forged) answers even
     * while protection runs (in hybrid mode the engine drops forged UDP
     * answers before the system sees them). Resolvers that refuse TCP fall
     * back to the normal query. */
    n = system_dns_a_c(name, SYSDNS_TCP_ONLY, sys_ip, 16);
    if (n != PROBE_CANCELLED && n < 0) n = system_dns_a_c(name, 0, sys_ip, 16);
    if (n == PROBE_CANCELLED) cancelled = 1;
    out->sys_n = n > 0 ? n : 0;
    for (int i = 0; i < out->sys_n; i++)
        if (dnsw_bogus_ipv4((const unsigned char *)&sys_ip[i]) || in_list(sys_ip[i], block_ips, nblock))
            out->sys_bogus++;
    /* the clean resolver */
    if (!cancelled &&
        probe_dns_ms(clean_v4, clean_port, name, timeout_ms, clean_ip, &out->clean_n) == PROBE_CANCELLED)
        cancelled = 1;

    /* TCP to the real addresses: the clean resolver's, else the network's
     * non-forged ones. Two are enough to tell "this address is dead". */
    for (int i = 0; !cancelled && i < out->clean_n && ntry < 2; i++) try_ip[ntry++] = clean_ip[i];
    for (int i = 0; !cancelled && i < out->sys_n && ntry < 2; i++)
        if (!dnsw_bogus_ipv4((const unsigned char *)&sys_ip[i]) && !in_list(sys_ip[i], block_ips, nblock))
            try_ip[ntry++] = sys_ip[i];
    for (int i = 0; !cancelled && i < ntry; i++) {
        int ms = tcp_connect(try_ip[i], 443, timeout_ms, 1);
        if (ms == PROBE_CANCELLED) { cancelled = 1; break; }
        out->tcp_tried++;
        if (ms >= 0) { out->tcp_ok = 1; break; }
    }
    if (th) {
        WaitForSingleObject(th, INFINITE);
        CloseHandle(th);
    } else {
        https_bg(&job);
    }
    if (job.ok == PROBE_CANCELLED) cancelled = 1;
    out->https_ok = job.ok == 1;
    if (!cancelled && !out->https_ok)
        out->https_fail = (int)diag_https_class(job.err, job.secflags, &out->cert_flags);
    return cancelled ? PROBE_CANCELLED : 0;
}

/* ---------- is a built-in target reachable at all? (reach.h classifies) ---------- */

#define REACH_ADDRS     16      /* addresses tried per name (both resolvers together) */
#define REACH_SYSDNS_MS 3000u   /* the network's resolver, waited for while the clean one is asked */
#define REACH_CLEAN_MS  1500u   /* per attempt (probe_dns_ms tries twice) */
#define REACH_TCP_MS    2500u   /* every connection of one name together */

/*
 * TCP connections to `port` of every address at once under one deadline.
 * Returns 1 when one was accepted (the rest are dropped at once), 0 when none
 * was (refused, unreachable, timed out), PROBE_CANCELLED. *tried: addresses
 * a connection really went out to (a socket that could not be created is not
 * "tried": the caller cannot call the address dead).
 */
static int tcp_connect_any(const unsigned long *ip, int n, unsigned short port, DWORD timeout_ms, int *tried,
                           HANDLE stop) {
    SOCKET s[REACH_ADDRS];
    WSAEVENT ev[REACH_ADDRS];
    int live[REACH_ADDRS], ok = 0, cancelled = 0;
    HANDLE cancel = probe_cancel_event();
    LONGLONG deadline;
    *tried = 0;
    if (n > REACH_ADDRS) n = REACH_ADDRS;
    if (n < 0) n = 0;
    if (probe_cancelled() || stopped(stop)) return PROBE_CANCELLED;
    for (int i = 0; i < n; i++) {
        struct sockaddr_in sa;
        s[i] = INVALID_SOCKET;
        ev[i] = WSA_INVALID_EVENT;
        live[i] = 0;
        if (ok) continue;
        s[i] = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s[i] == INVALID_SOCKET) continue;
        ev[i] = WSACreateEvent();
        if (ev[i] == WSA_INVALID_EVENT || WSAEventSelect(s[i], ev[i], FD_CONNECT) != 0) continue;
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_port = htons(port);
        sa.sin_addr.s_addr = ip[i];
        (*tried)++;
        if (connect(s[i], (struct sockaddr *)&sa, sizeof(sa)) == 0) ok = 1;
        else if (WSAGetLastError() == WSAEWOULDBLOCK) live[i] = 1;
        /* else: refused at once - a failed address */
    }
    deadline = qpc_now() + (LONGLONG)timeout_ms * qpc_freq() / 1000;
    while (!ok && !cancelled) {
        HANDLE w[REACH_ADDRS + 2];
        int map[REACH_ADDRS], k = 0, extra = 0;
        DWORD left, r;
        for (int i = 0; i < n; i++)
            if (live[i]) {
                w[k] = ev[i];
                map[k] = i;
                k++;
            }
        left = ms_until(deadline);
        if (k == 0 || left == 0) break;
        if (cancel) w[k + extra++] = cancel;
        if (stop) w[k + extra++] = stop;
        r = WaitForMultipleObjects((DWORD)(k + extra), w, FALSE, left);
        if (extra && r >= WAIT_OBJECT_0 + (DWORD)k && r < WAIT_OBJECT_0 + (DWORD)(k + extra)) {
            cancelled = 1;
        } else if (r < WAIT_OBJECT_0 + (DWORD)k) {
            int i = map[r - WAIT_OBJECT_0];
            WSANETWORKEVENTS ne;
            live[i] = 0;
            if (WSAEnumNetworkEvents(s[i], ev[i], &ne) == 0 && (ne.lNetworkEvents & FD_CONNECT) &&
                ne.iErrorCode[FD_CONNECT_BIT] == 0)
                ok = 1;
        } else {
            break;                                   /* time is up, or the wait failed */
        }
    }
    for (int i = 0; i < n; i++) {
        if (s[i] != INVALID_SOCKET) closesocket(s[i]);
        if (ev[i] != WSA_INVALID_EVENT) WSACloseEvent(ev[i]);
    }
    return cancelled ? PROBE_CANCELLED : ok;
}

typedef struct {
    char name[DNSW_MAX_NAME + 2];       /* "" = not a usable name            */
    char clean_v4[16];
    unsigned short clean_port;
    const char (*block_ips)[16];        /* the caller's copy, alive until it returns */
    int nblock;
    int control;                        /* 1: the control name's job          */
    HANDLE stop;                        /* the caller's stop event (NULL none) */
    int cancelled;                      /* cut short (cancel, stop, no thread): unfinished */
    reach_facts_t f;                    /* a target's facts                   */
    int ctl_clean, ctl_tcp, ctl_done;   /* the control name's                 */
} reach_job_t;

static int ip_in(const unsigned long *a, int n, unsigned long ip) {
    for (int i = 0; i < n; i++)
        if (a[i] == ip) return 1;
    return 0;
}

static DWORD WINAPI reach_worker(LPVOID p) {
    reach_job_t *j = (reach_job_t *)p;
    unsigned long sys_ip[16], clean_ip[16], try_ip[REACH_ADDRS];
    int nclean = 0, nsys = 0, nt = 0, tried = 0, r, sys_done = 1, clean_nx = 0;
    sysdns_job_t *sj = NULL;
    HANDLE th = NULL;
    LONGLONG sys_deadline;

    memset(&j->f, 0, sizeof(j->f));
    if (!j->name[0]) return 0;
    if (j->control) {
        /* the clean resolver and the link, in the same round as the targets */
        r = dns_ms_core(j->clean_v4, j->clean_port, j->name, REACH_CLEAN_MS, clean_ip, &nclean, NULL, j->stop);
        if (r == PROBE_CANCELLED) { j->cancelled = 1; return 0; }
        j->ctl_clean = nclean > 0;
        if (nclean > 0) {
            r = tcp_connect_any(clean_ip, nclean < 4 ? nclean : 4, 443, REACH_TCP_MS, &tried, j->stop);
            if (r == PROBE_CANCELLED) { j->cancelled = 1; return 0; }
            j->ctl_tcp = r == 1;
        }
        j->ctl_done = 1;
        return 0;
    }
    /* both resolvers at once: the network's on its own thread (the engine is
     * stopped, so its real answers are seen), the clean one here */
    sys_deadline = qpc_now() + (LONGLONG)REACH_SYSDNS_MS * qpc_freq() / 1000;
    sj = sysdns_begin_x(j->name, 0, &th, 0);
    if (!sj) {                                   /* no memory or no thread: never asked inline */
        j->cancelled = 1;                        /* (that would ignore the stop event): unfinished */
        return 0;
    }
    r = dns_ms_core(j->clean_v4, j->clean_port, j->name, REACH_CLEAN_MS, clean_ip, &nclean, &clean_nx, j->stop);
    if (r == PROBE_CANCELLED) j->cancelled = 1;
    nsys = sysdns_end_x(sj, th, j->cancelled ? 0 : ms_until(sys_deadline), sys_ip, 16, j->stop);
    if (nsys == PROBE_CANCELLED) j->cancelled = 1;
    if (nsys == SYSDNS_TIMED_OUT) sys_done = 0;
    if (j->cancelled) return 0;
    if (nsys < 0) nsys = 0;
    if (nclean < 0) nclean = 0;
    j->f.sys_n = nsys;
    j->f.clean_n = nclean;
    j->f.clean_nx = clean_nx;
    /* every real address of either resolver, once: the clean one's first;
     * both filtered alike (bogus addresses and learned block pages) */
    for (int i = 0; i < nclean && nt < REACH_ADDRS; i++) {
        if (dnsw_bogus_ipv4((const unsigned char *)&clean_ip[i]) || in_list(clean_ip[i], j->block_ips, j->nblock))
            continue;
        if (!ip_in(try_ip, nt, clean_ip[i])) try_ip[nt++] = clean_ip[i];
    }
    for (int i = 0; i < nsys; i++) {
        /* nblock < 0: this network's block pages are not known - no answer of
         * the system resolver can be told from one, so none is used */
        if (j->nblock < 0 || dnsw_bogus_ipv4((const unsigned char *)&sys_ip[i]) ||
            in_list(sys_ip[i], j->block_ips, j->nblock))
            continue;
        j->f.sys_real++;
        if (nt < REACH_ADDRS && !ip_in(try_ip, nt, sys_ip[i])) try_ip[nt++] = sys_ip[i];
    }
    if (nt > 0) {
        r = tcp_connect_any(try_ip, nt, 443, REACH_TCP_MS, &tried, j->stop);
        if (r == PROBE_CANCELLED) { j->cancelled = 1; return 0; }
        j->f.naddr = tried;
        j->f.tcp_ok = r == 1;
    }
    /* complete: both resolvers answered or failed in time and every address
     * was really tried (or one connection was accepted) */
    j->f.complete = sys_done && (j->f.tcp_ok || tried == nt);
    j->f.finished = 1;
    return 0;
}

int probe_reach_many(const wchar_t *const *hosts, int n, const char *clean_v4, unsigned short clean_port,
                     const char (*block_ips)[16], int nblock, const wchar_t *control, HANDLE stop,
                     DWORD budget_ms, reach_facts_t *out) {
    reach_job_t job[PROBE_MAX_HOSTS + 1];
    HANDLE th[PROBE_MAX_HOSTS + 1], live[PROBE_MAX_HOSTS + 1];
    int ctl_clean = 0, ctl_tcp = 0, nlive = 0;

    if (n < 0) n = 0;
    if (n > PROBE_MAX_HOSTS) n = PROBE_MAX_HOSTS;
    for (int i = 0; i < n; i++) memset(&out[i], 0, sizeof(out[i]));
    if (!clean_v4 || strlen(clean_v4) >= sizeof(job[0].clean_v4) || !control) return PROBE_REACH_NOT_RUN;
    if (probe_cancelled() || stopped(stop)) return PROBE_CANCELLED;
    /* jobs 0..n-1: the targets, job n: the control name */
    for (int i = 0; i <= n; i++) {
        const wchar_t *h = i < n ? hosts[i] : control;
        memset(&job[i], 0, sizeof(job[i]));
        strcpy(job[i].clean_v4, clean_v4);
        job[i].clean_port = clean_port;
        job[i].block_ips = block_ips;
        job[i].nblock = nblock;
        job[i].control = i == n;
        job[i].stop = stop;
        /* normalised names are ASCII: anything else is not asked */
        if (!h || WideCharToMultiByte(CP_ACP, 0, h, -1, job[i].name, sizeof(job[i].name), NULL, NULL) <= 0)
            job[i].name[0] = 0;
        for (size_t k = 0; k < sizeof(job[i].name) && job[i].name[k]; k++)
            if ((unsigned char)job[i].name[k] >= 0x80 || job[i].name[k] == '?') { job[i].name[0] = 0; break; }
        th[i] = CreateThread(NULL, 64 * 1024, reach_worker, &job[i], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (th[i]) live[nlive++] = th[i];
        else job[i].cancelled = 1;               /* no thread: never run here (unbounded): unfinished */
    }
    /* the budget, from this test's own start: then the stop event ends every
     * job still running (each wait in a job watches it), and the jobs - they
     * live in this frame - are joined; a cancel signal ends them too */
    if (nlive > 0) {
        DWORD w = WaitForMultipleObjects((DWORD)nlive, live, TRUE, stop ? budget_ms : INFINITE);
        if (w != WAIT_OBJECT_0 && stop) SetEvent(stop);   /* past the budget (or the wait failed) */
        for (int i = 0; i < nlive; i++) WaitForSingleObject(live[i], INFINITE);
        for (int i = 0; i < nlive; i++) CloseHandle(live[i]);
    }
    /* a command or exit: nothing at all; the budget: what finished counts */
    if (probe_cancelled()) {
        for (int i = 0; i < n; i++) memset(&out[i], 0, sizeof(out[i]));
        return PROBE_CANCELLED;
    }
    if (job[n].ctl_done && !job[n].cancelled) {
        ctl_clean = job[n].ctl_clean;
        ctl_tcp = job[n].ctl_tcp;
    }
    for (int i = 0; i < n; i++) {
        if (job[i].cancelled || !job[i].f.finished) {
            memset(&out[i], 0, sizeof(out[i]));  /* unfinished: finished = 0, never classified */
            continue;
        }
        out[i] = job[i].f;
        out[i].ctl_clean = ctl_clean;
        out[i].ctl_tcp = ctl_tcp;
    }
    return 0;
}

/* ---------- facts about the network as a whole (classified in netkind.c) ---------- */

#define CAPTIVE_BODY     "Microsoft Connect Test"
static const wchar_t *g_cap_host = L"www.msftconnecttest.com";
static unsigned short g_cap_port = INTERNET_DEFAULT_HTTP_PORT;
static const wchar_t *g_cap_path = L"/connecttest.txt";

void probe_test_captive_target(const wchar_t *host, unsigned short port, const wchar_t *path) {
    g_cap_host = host ? host : L"www.msftconnecttest.com";
    g_cap_port = port ? port : INTERNET_DEFAULT_HTTP_PORT;
    g_cap_path = path ? path : L"/connecttest.txt";
}

static void captive_fill(const req_t *q, int ms, probe_captive_t *out) {
    long long t;
    ZeroMemory(out, sizeof(*out));
    if (ms < 0) return;                                    /* no answer: NK_CAPTIVE_UNKNOWN */
    out->status = (int)q->status;
    /* exactly the file's text: a portal's redirect, login page or block page differs */
    out->verdict = q->status == 200 && !q->body_more && q->body_len == (int)(sizeof(CAPTIVE_BODY) - 1) &&
                   memcmp(q->body, CAPTIVE_BODY, sizeof(CAPTIVE_BODY) - 1) == 0
                   ? NK_CAPTIVE_OPEN : NK_CAPTIVE_PORTAL;
    if (q->has_date && netkind_http_date(q->date, &t)) {
        out->has_date = 1;
        out->server_unix = t;
        out->local_unix = q->local_unix;
    }
}

int probe_captive(const wchar_t *host, unsigned short port, const wchar_t *path, DWORD timeout_ms,
                  probe_captive_t *out) {
    req_t q;
    int ms;
    LONGLONG deadline = qpc_now() + (LONGLONG)timeout_ms * qpc_freq() / 1000;
    ZeroMemory(out, sizeof(*out));
    if (!host || !path) return 0;
    req_init(&q, host, (INTERNET_PORT)(port ? port : INTERNET_DEFAULT_HTTP_PORT), 0, L"GET", path);
    q.want_body = 1;
    q.want_date = 1;
    ms = req_run(&q, deadline);
    if (ms == PROBE_CANCELLED) return PROBE_CANCELLED;
    captive_fill(&q, ms, out);
    SecureZeroMemory(&q, sizeof(q));
    return 0;
}

/* w -> ASCII into a (cap bytes); 0 if it does not fit (a is then empty) */
static int narrow_ascii(const wchar_t *w, char *a, size_t cap) {
    size_t i;
    for (i = 0; w[i]; i++) {
        if (i + 1 >= cap) { a[0] = 0; return 0; }
        a[i] = w[i] > 0 && w[i] < 0x80 ? (char)w[i] : '?';
    }
    a[i] = 0;
    return 1;
}

/*
 * The user's proxy settings, READ ONLY, reduced to flags. Nothing is
 * detected, downloaded or run: no WinHttpGetProxyForUrl, no WPAD, no PAC
 * script. The strings are only parsed for "on this computer or not", then
 * wiped and freed; neither the proxy's address nor the PAC URL leaves this
 * function.
 */
static void read_proxy(netkind_facts_t *f) {
    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG c;
    char a[1024];
    if (!sd_WinHttpGetIEProxyConfigForCurrentUser) return;
    ZeroMemory(&c, sizeof(c));
    if (!sd_WinHttpGetIEProxyConfigForCurrentUser(&c)) return;
    f->proxy_autodetect = c.fAutoDetect != 0;
    /* 1 local, 0 elsewhere, -1 unparseable (or too long): "not local, kind
     * unknown" - neither a remote nor a local claim comes from it */
    if (c.lpszAutoConfigUrl && c.lpszAutoConfigUrl[0]) {
        int r = narrow_ascii(c.lpszAutoConfigUrl, a, sizeof(a)) ? netkind_pac_url_local(a) : -1;
        if (r == 1) f->proxy_local = 1;
        else if (r == 0) f->proxy_pac = 1;
        else f->proxy_unknown = 1;
    }
    if (c.lpszProxy && c.lpszProxy[0]) {
        int r = narrow_ascii(c.lpszProxy, a, sizeof(a)) ? netkind_proxy_list_local(a) : -1;
        if (r == 1) f->proxy_local = 1;
        else if (r == 0) f->proxy_manual = 1;
        else f->proxy_unknown = 1;
    }
    SecureZeroMemory(a, sizeof(a));
    /* wiped before they go back to the heap */
    if (c.lpszAutoConfigUrl) {
        SecureZeroMemory(c.lpszAutoConfigUrl, wcslen(c.lpszAutoConfigUrl) * sizeof(wchar_t));
        GlobalFree(c.lpszAutoConfigUrl);
    }
    if (c.lpszProxy) {
        SecureZeroMemory(c.lpszProxy, wcslen(c.lpszProxy) * sizeof(wchar_t));
        GlobalFree(c.lpszProxy);
    }
    if (c.lpszProxyBypass) {
        SecureZeroMemory(c.lpszProxyBypass, wcslen(c.lpszProxyBypass) * sizeof(wchar_t));
        GlobalFree(c.lpszProxyBypass);
    }
}

typedef struct {
    req_t q;
    LONGLONG deadline;
    int ms;
} nk_job_t;

static DWORD WINAPI nk_job(LPVOID p) {
    nk_job_t *j = (nk_job_t *)p;
    j->ms = req_run(&j->q, j->deadline);
    return 0;
}

int probe_collect_netkind(const wchar_t *const *ctl, int nctl, const char (*block_ips)[16], int nblock,
                          DWORD timeout_ms, netkind_facts_t *out) {
    nk_job_t job[1 + NETKIND_MAX_CTL];
    HANDLE th[1 + NETKIND_MAX_CTL];
    nk_roots_t roots;
    LONGLONG deadline;
    int njob, cancelled = 0;
    long long server_t = 0, local_t = 0;
    int have_t = 0;

    ZeroMemory(out, sizeof(*out));
    if (!ctl || nctl < 0) nctl = 0;
    if (nctl > NETKIND_MAX_CTL) nctl = NETKIND_MAX_CTL;
    if (probe_cancelled()) return PROBE_CANCELLED;
    read_proxy(out);                                       /* settings only, no traffic */
    roots_load(&roots);
    deadline = qpc_now() + (LONGLONG)timeout_ms * qpc_freq() / 1000;

    /* connection 1: the captive-portal check (plain HTTP) */
    req_init(&job[0].q, g_cap_host, (INTERNET_PORT)g_cap_port, 0, L"GET", g_cap_path);
    job[0].q.want_body = 1;
    job[0].q.want_date = 1;
    /* connections 2..5: one HTTPS HEAD per control site, no second attempt */
    for (int i = 0; i < nctl; i++) {
        req_init(&job[1 + i].q, ctl[i], (INTERNET_PORT)g_https_port, 1, L"HEAD", L"/");
        job[1 + i].q.want_date = 1;
        job[1 + i].q.roots = &roots;
    }
    njob = 1 + nctl;
    for (int i = 0; i < njob; i++) {
        job[i].deadline = deadline;
        job[i].ms = -1;
        /* chain building runs on these threads: a roomier stack than the plain probes' */
        th[i] = CreateThread(NULL, 256 * 1024, nk_job, &job[i], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    }

    /* meanwhile: does the network's resolver lie about the control sites?
     * (poisoned sites are never evidence of interception). Over TCP first,
     * like probe_collect_facts: with hybrid DNS running the engine drops
     * forged UDP answers before the system sees them. An answer is also
     * evidence that the network carries traffic (net_up), but only when no
     * configured resolver sits on the local network: a router's cache answers
     * with the WAN down. And which control sites belong to one operator
     * (same last two labels). */
    /* 3.1.0: every name asked at once on its own thread, the TCP queries
     * first, then UDP for those whose TCP query failed, and all of it ends
     * with the run's deadline: DnsQuery's own time-outs (10 s per UDP query
     * to a silent resolver, more over TCP) no longer stretch the run while
     * the engine is stopped. A query still running at the deadline is
     * abandoned (it finishes on its own copy and frees it, as in reach) and
     * counts as no answer: no dns_poison, no net_up. */
    int dns_proves_up = dns_servers_beyond_lan();
    {
        char name[NETKIND_MAX_CTL][256];
        unsigned long ip[NETKIND_MAX_CTL][16];
        int n[NETKIND_MAX_CTL];
        sysdns_job_t *dj[NETKIND_MAX_CTL];
        HANDLE dth[NETKIND_MAX_CTL];
        for (int i = 0; i < nctl; i++) {
            out->ctl[i].op = i;
            n[i] = SYSDNS_TIMED_OUT;                       /* not asked: no answer */
            dj[i] = NULL;
            if (WideCharToMultiByte(CP_ACP, 0, ctl[i], -1, name[i], sizeof(name[i]), NULL, NULL) <= 0) {
                name[i][0] = 0;
                continue;
            }
            for (int k = 0; k < i; k++) {
                if (name[k][0] && netkind_same_operator(name[i], name[k])) {
                    out->ctl[i].op = out->ctl[k].op;
                    break;
                }
            }
            /* never inline: nothing could end a wait on this thread */
            dj[i] = sysdns_begin_x(name[i], SYSDNS_TCP_ONLY, &dth[i], 0);
        }
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < nctl; i++) {
                if (!dj[i]) continue;
                n[i] = sysdns_end_x(dj[i], dth[i], cancelled ? 0 : ms_until(deadline), ip[i], 16, NULL);
                dj[i] = NULL;
                if (n[i] == PROBE_CANCELLED) cancelled = 1;
            }
            if (pass || cancelled) break;
            for (int i = 0; i < nctl; i++)                 /* the resolver refused TCP: UDP */
                if (n[i] == -1 && ms_until(deadline) > 0)
                    dj[i] = sysdns_begin_x(name[i], 0, &dth[i], 0);
        }
        for (int i = 0; i < nctl && !cancelled; i++) {
            int bogus = 0;
            if (n[i] <= 0) continue;                       /* failed, timed out or empty */
            if (dns_proves_up) out->net_up = 1;
            for (int k = 0; k < n[i]; k++)
                if (dnsw_bogus_ipv4((const unsigned char *)&ip[i][k]) || in_list(ip[i][k], block_ips, nblock)) bogus++;
            out->ctl[i].dns_poison = bogus == n[i];
        }
    }

    /* every job ends by itself at the deadline or on the cancel signal */
    for (int i = 0; i < njob; i++) {
        if (th[i]) {
            WaitForSingleObject(th[i], INFINITE);
            CloseHandle(th[i]);
        } else {
            nk_job(&job[i]);                               /* no thread: run it here */
        }
        if (job[i].ms == PROBE_CANCELLED) cancelled = 1;
    }
    roots_free(&roots);
    if (cancelled || probe_cancelled()) {
        ZeroMemory(out, sizeof(*out));
        SecureZeroMemory(job, sizeof(job));
        return PROBE_CANCELLED;
    }

    {
        probe_captive_t cap;
        captive_fill(&job[0].q, job[0].ms, &cap);
        out->captive = cap.verdict;
        if (cap.status != 0) out->net_up = 1;          /* any HTTP answer */
        if (cap.has_date) {
            server_t = cap.server_unix;
            local_t = cap.local_unix;
            have_t = 1;
        }
    }
    out->nctl = nctl;
    for (int i = 0; i < nctl; i++) {
        nk_job_t *j = &job[1 + i];
        nk_site_t *s = &out->ctl[i];
        unsigned cf = 0;
        long long t;
        s->https = j->ms >= 0 ? DIAG_HTTPS_OK : (int)diag_https_class(j->q.err, j->q.secflags, &cf);
        s->cert_flags = cf;
        s->root = j->q.root;
        s->av = j->q.root == NK_ROOT_AV ? j->q.av : -1;
        s->issuer_id = j->q.issuer_id;
        /* a TLS set-up that reached a certificate went through the network */
        if (s->https == DIAG_HTTPS_OK || s->https == DIAG_HTTPS_CERT) out->net_up = 1;
        if (!have_t && j->ms >= 0 && j->q.has_date && netkind_http_date(j->q.date, &t)) {
            server_t = t;
            local_t = j->q.local_unix;
            have_t = 1;
        }
    }
    out->clock = have_t ? (int)netkind_clock(server_t, local_t) : NK_CLOCK_UNKNOWN;
    SecureZeroMemory(job, sizeof(job));
    return 0;
}
