/*
 * TurkishDPI - connectivity probes used by the auto-detector.
 *
 *  - probe_https(): does a real TLS handshake + HTTP HEAD with WinHTTP, so the
 *    result reflects DNS poisoning, SNI blocking and RST injection exactly the
 *    way a browser would see them (idea from Shroudly's blockcheck/autopilot).
 *  - probe_dns(): asks a resolver on a non-standard port for an A record to
 *    find out which DNS server is reachable from this network.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "syslib.h"
#include "sysdll.h"
#include "probe.h"
#include "dnswire.h"

typedef struct {
    const wchar_t *host;
    DWORD timeout_ms;
    volatile LONG ok;
    LONG ms;
} https_job_t;

/*
 * Phase timestamps (QueryPerformanceCounter) collected by the WinHTTP status
 * callback. What we report as a site's latency is the connection set-up time
 * (TCP + TLS handshake): that is what a DPI tool can add or remove. DNS time
 * and the server's own time to build its page are left out, otherwise a slow
 * web server would look like a slow bypass.
 */
typedef struct {
    LONGLONG connecting, sending;
} phase_t;

static LONGLONG qpc_now(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static void CALLBACK status_cb(HINTERNET h, DWORD_PTR ctx, DWORD status, LPVOID info, DWORD len) {
    phase_t *p = (phase_t *)ctx;
    (void)h; (void)info; (void)len;
    if (!p) return;
    if (status == WINHTTP_CALLBACK_STATUS_CONNECTING_TO_SERVER && !p->connecting)
        p->connecting = qpc_now();
    else if (status == WINHTTP_CALLBACK_STATUS_SENDING_REQUEST && !p->sending)
        p->sending = qpc_now();
}

/* Returns the connection set-up time in ms (>= 1), or -1 on failure. */
static int https_once(const wchar_t *host, DWORD timeout_ms) {
    int ok = 0;
    LONGLONG t0 = qpc_now();
    LARGE_INTEGER freq;
    phase_t ph = { 0, 0 };
    HINTERNET s = NULL, c = NULL, r = NULL;

    QueryPerformanceFrequency(&freq);
    /* A plain browser-like agent: the probed sites need not learn that
     * TurkishDPI is in use (the ISP cannot see it anyway, it is inside TLS). */
    s = WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64)",
                    WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) goto out;
    sysdll_winhttp_tls(s);
    WinHttpSetTimeouts(s, (int)timeout_ms, (int)timeout_ms, (int)timeout_ms, (int)timeout_ms);
    WinHttpSetStatusCallback(s, status_cb,
                             WINHTTP_CALLBACK_FLAG_CONNECT_TO_SERVER | WINHTTP_CALLBACK_FLAG_SEND_REQUEST,
                             0);
    c = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!c) goto out;
    r = WinHttpOpenRequest(c, L"HEAD", L"/", NULL, WINHTTP_NO_REFERER,
                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                           WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH);
    if (!r) goto out;
    {
        /* Fresh handshake every time, and the first answer counts: a redirect
         * already proves the site is reachable, following it only adds time. */
        DWORD opt = WINHTTP_DISABLE_KEEP_ALIVE | WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &opt, sizeof(opt));
    }
    if (!WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, (DWORD_PTR)&ph))
        goto out;
    if (!WinHttpReceiveResponse(r, NULL))
        goto out;
    {
        DWORD status = 0, len = sizeof(status);
        if (WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &len,
                                WINHTTP_NO_HEADER_INDEX))
            ok = status >= 100 && status < 600;
    }
out:
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) {
        WinHttpSetStatusCallback(s, NULL, 0, 0);
        WinHttpCloseHandle(s);
    }
    if (!ok) return -1;
    {
        LONGLONG a = ph.connecting ? ph.connecting : t0;
        LONGLONG b = ph.sending ? ph.sending : qpc_now();
        int ms = (int)((b - a) * 1000 / freq.QuadPart);
        return ms < 1 ? 1 : ms;
    }
}

static DWORD WINAPI https_thread(LPVOID p) {
    https_job_t *j = (https_job_t *)p;
    /* One retry: a single lost SYN must not condemn a working strategy. */
    int ms = https_once(j->host, j->timeout_ms);
    if (ms < 0) ms = https_once(j->host, j->timeout_ms);
    j->ms = ms;
    if (ms >= 0)
        InterlockedExchange(&j->ok, 1);
    return 0;
}

int probe_https_many(const wchar_t **hosts, int count, DWORD timeout_ms, int *results, int *lat_ms) {
    HANDLE th[PROBE_MAX_HOSTS];
    https_job_t jobs[PROBE_MAX_HOSTS];
    int i, n = count > PROBE_MAX_HOSTS ? PROBE_MAX_HOSTS : count, okc = 0;

    for (i = 0; i < n; i++) {
        jobs[i].host = hosts[i];
        jobs[i].timeout_ms = timeout_ms;
        jobs[i].ok = 0;
        jobs[i].ms = -1;
        th[i] = CreateThread(NULL, 64 * 1024, https_thread, &jobs[i],
                             STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!th[i]) https_thread(&jobs[i]);
    }
    for (i = 0; i < n; i++) {
        if (th[i]) {
            WaitForSingleObject(th[i], INFINITE);
            CloseHandle(th[i]);
        }
        if (results) results[i] = (int)jobs[i].ok;
        if (lat_ms) lat_ms[i] = (int)jobs[i].ms;
        if (jobs[i].ok) okc++;
    }
    return okc;
}

int probe_https(const wchar_t *host, DWORD timeout_ms) {
    const wchar_t *h[1] = { host };
    return probe_https_many(h, 1, timeout_ms, NULL, NULL) == 1;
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
 */
int probe_dns_ms(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms,
                 unsigned long *addrs, int *naddrs) {
    SOCKET s;
    struct sockaddr_in sa;
    unsigned char q[512], a[1500];
    unsigned short ids[DNS_MAX_TRIES];
    LONGLONG sent[DNS_MAX_TRIES];
    int ms = -1, tries = 0;
    LARGE_INTEGER f;

    if (naddrs) *naddrs = 0;
    if (dnsw_build_query(q, sizeof(q), name, 0) == 0) return -1;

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
    QueryPerformanceFrequency(&f);
    for (int attempt = 0; attempt < DNS_MAX_TRIES && ms < 0; attempt++) {
        int qlen, over = 0;
        LONGLONG deadline;

        ids[attempt] = new_dns_id(attempt > 0, attempt > 0 ? ids[attempt - 1] : 0);
        qlen = dnsw_build_query(q, sizeof(q), name, ids[attempt]);
        sent[attempt] = qpc_now();
        if (send(s, (const char *)q, qlen, 0) != qlen) break;
        tries = attempt + 1;
        deadline = sent[attempt] + (LONGLONG)timeout_ms * f.QuadPart / 1000;
        while (!over && ms < 0) {
            LONGLONG now = qpc_now(), got;
            DWORD left;
            int alen, k;
            if (now >= deadline) break;
            left = (DWORD)((deadline - now) * 1000 / f.QuadPart) + 1;
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&left, sizeof(left));
            alen = recv(s, (char *)a, sizeof(a), 0);
            got = qpc_now();
            if (alen < 0) {
                if (WSAGetLastError() == WSAEMSGSIZE) continue;   /* bigger than any answer we use: junk */
                break;                              /* time is up, or ICMP unreachable */
            }
            if (alen < 12) continue;
            for (k = 0; k < tries; k++)
                if (ids[k] == (unsigned short)((a[0] << 8) | a[1])) break;
            if (k == tries) continue;               /* not one of our queries */
            {
                uint32_t tmp[16];
                int n = 0;
                switch (dnsw_check_answer(a, alen, ids[k], name, tmp, 16, &n)) {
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
    return ms;
}

int probe_dns(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms) {
    return probe_dns_ms(server_v4, port, name, timeout_ms, NULL, NULL) >= 0;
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

    if (ncanary > LEARN_CANARIES) ncanary = LEARN_CANARIES;
    if (!res || !clean_v4 || strlen(clean_v4) >= sizeof(((probe_clean_t *)0)->v4)) return 0;
    if (ncanary < 1 || max < 1) return 0;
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
        {
            LONGLONG now = qpc_now();
            DWORD left = now >= t_end ? 0 : (DWORD)((t_end - now) * 1000 / f.QuadPart);
            WaitForSingleObject(th[i], left);       /* one deadline for all of them */
        }
        CloseHandle(th[i]);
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
 * -2 if no socket could be created (cannot tell). */
int probe_tcp_connect_ms(unsigned long ip, unsigned short port, DWORD timeout_ms) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in sa;
    u_long nb = 1;
    fd_set w, e;
    struct timeval tv;
    LARGE_INTEGER f, t0, t1;
    int ms = -1;
    if (s == INVALID_SOCKET) return -2;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = ip;
    ioctlsocket(s, FIONBIO, &nb);
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    connect(s, (struct sockaddr *)&sa, sizeof(sa));
    FD_ZERO(&w); FD_SET(s, &w);
    FD_ZERO(&e); FD_SET(s, &e);
    tv.tv_sec = (long)(timeout_ms / 1000);
    tv.tv_usec = (long)((timeout_ms % 1000) * 1000);
    if (select(0, NULL, &w, &e, &tv) == 1 && FD_ISSET(s, &w)) {
        int err = 0, l = sizeof(err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &l);
        if (err == 0) {
            QueryPerformanceCounter(&t1);
            ms = (int)((t1.QuadPart - t0.QuadPart) * 1000 / f.QuadPart);
            if (ms < 1) ms = 1;
        }
    }
    closesocket(s);
    return ms;
}

static int in_list(unsigned long ip, const char (*list)[16], int n) {
    for (int i = 0; i < n; i++) {
        struct in_addr a;
        if (inet_pton(AF_INET, list[i], &a) == 1 && a.s_addr == ip) return 1;
    }
    return 0;
}

typedef struct { const wchar_t *host; DWORD timeout_ms; int ok; } https_bg_t;

static DWORD WINAPI https_bg(LPVOID p) {
    https_bg_t *j = (https_bg_t *)p;
    const wchar_t *hs[1] = { j->host };
    j->ok = probe_https_many(hs, 1, j->timeout_ms, NULL, NULL) == 1;
    return 0;
}

void probe_collect_facts(const wchar_t *host, const char *clean_v4, unsigned short clean_port,
                         const char (*block_ips)[16], int nblock, DWORD timeout_ms,
                         diag_facts_t *out) {
    char name[256];
    unsigned long sys_ip[16], clean_ip[16], try_ip[2];
    int ntry = 0, n;
    https_bg_t job = { host, timeout_ms, 0 };
    HANDLE th;
    wchar_t ascii_host[DNSW_MAX_NAME + 2];

    memset(out, 0, sizeof(*out));
    /* A name with non-ASCII characters (IDN) must be in its punycode form
     * before it goes to DNS and WinHTTP; the caller should have done that
     * (probe_normalize_host), this is the safety net. */
    for (const wchar_t *c = host; *c; c++)
        if (*c >= 0x80) {
            if (!probe_normalize_host(host, ascii_host, DNSW_MAX_NAME + 2)) return;
            job.host = ascii_host;
            break;
        }
    if (WideCharToMultiByte(CP_ACP, 0, job.host, -1, name, sizeof(name), NULL, NULL) <= 0) return;

    /* The full HTTPS request takes longest: it runs while the facts below
     * are collected instead of after them. */
    th = CreateThread(NULL, 64 * 1024, https_bg, &job, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);

    /* The network's own resolver. Over TCP first: the engine diverts only UDP
     * port 53, so this sees the network's real (possibly forged) answers even
     * while protection runs (in hybrid mode the engine drops forged UDP
     * answers before the system sees them). Resolvers that refuse TCP fall
     * back to the normal query. */
    n = system_dns_a(name, SYSDNS_TCP_ONLY, sys_ip, 16);
    if (n < 0) n = system_dns_a(name, 0, sys_ip, 16);
    out->sys_n = n > 0 ? n : 0;
    for (int i = 0; i < out->sys_n; i++)
        if (dnsw_bogus_ipv4((const unsigned char *)&sys_ip[i]) || in_list(sys_ip[i], block_ips, nblock))
            out->sys_bogus++;
    /* the clean resolver */
    probe_dns_ms(clean_v4, clean_port, name, timeout_ms, clean_ip, &out->clean_n);

    /* TCP to the real addresses: the clean resolver's, else the network's
     * non-forged ones. Two are enough to tell "this address is dead". */
    for (int i = 0; i < out->clean_n && ntry < 2; i++) try_ip[ntry++] = clean_ip[i];
    for (int i = 0; i < out->sys_n && ntry < 2; i++)
        if (!dnsw_bogus_ipv4((const unsigned char *)&sys_ip[i]) && !in_list(sys_ip[i], block_ips, nblock))
            try_ip[ntry++] = sys_ip[i];
    for (int i = 0; i < ntry; i++) {
        out->tcp_tried++;
        if (probe_tcp_connect_ms(try_ip[i], 443, timeout_ms) >= 0) { out->tcp_ok = 1; break; }
    }
    if (th) {
        WaitForSingleObject(th, INFINITE);
        CloseHandle(th);
    } else {
        https_bg(&job);
    }
    out->https_ok = job.ok;
}
