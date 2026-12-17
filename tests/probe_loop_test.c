/* MSVC: /Isrc/app /Isrc/engine tests/probe_loop_test.c src/app/probe.c src/app/dnswire.c src/app/sysdll.c src/app/diag.c src/app/netkind.c */
/*
 * TurkishDPI: the I/O half of src/app/probe.c, without admin and without
 * leaving the machine: a fake DNS server on 127.0.0.1 (late answers, a second
 * attempt, answers from the wrong port, forged, junk and oversized answers),
 * fake resolvers for the block-page learning (all queries at once, one
 * deadline, workers that outlive the call) and typed host names with Turkish
 * letters, including every input length around the limits.
 * Cancellation (probe_cancel): HTTPS against a loopback TCP server that
 * accepts and never answers (TLS never completes) or resets at once, the
 * DNS probe against a silent fake, the learning with hanging resolvers and
 * the site facts - each must return PROBE_CANCELLED shortly after the signal,
 * also when the signal races with every phase and with completion (looped
 * a thousand times; run it under ASan), with every request context freed.
 * Network kind: the captive-portal check against a loopback HTTP server
 * (exact body, redirect not followed, other bodies and statuses, malformed
 * and oversized Date headers, no answer, cancel), the collector's connection
 * budget (1 + at most 4, no second attempt) and its cancellation, and the
 * failure reason in the site facts.
 *
 * Timing: nothing here depends on a thread finishing within a small window.
 * The fake sleeps are short, the bounds are several times wider than the
 * ideal values, so a loaded CI runner does not make it fail.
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

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ------------------------- fake DNS server ------------------------- */

enum { M_NORMAL, M_LATE, M_DROP_FIRST, M_OTHER_PORT, M_FORGED, M_OTHER_NAME, M_OTHER_ID, M_JUNK_FIRST,
       M_SILENT, M_NXDOMAIN, M_ERR_LATE, M_BIG_FIRST };

#define SRV_IDS 1024

typedef struct {
    int mode;
    SOCKET s, other;
    unsigned short port;
    unsigned short ids[SRV_IDS];
    volatile LONG nq;
    volatile LONG ready, stop;
} srv_t;

/* Reply to query q (header + question only) with one A record. */
static int make_reply(const unsigned char *q, int qlen, const unsigned char ip[4], unsigned short id,
                      int rcode, unsigned char *out) {
    memcpy(out, q, (size_t)qlen);
    out[0] = (unsigned char)(id >> 8); out[1] = (unsigned char)id;
    out[2] = 0x81; out[3] = (unsigned char)(0x80 | rcode);
    out[6] = 0; out[7] = (unsigned char)(rcode ? 0 : 1);
    if (rcode) return qlen;
    {
        int n = qlen;
        out[n++] = 0xC0; out[n++] = 0x0C; out[n++] = 0; out[n++] = 1; out[n++] = 0; out[n++] = 1;
        out[n++] = 0; out[n++] = 0; out[n++] = 0; out[n++] = 60; out[n++] = 0; out[n++] = 4;
        memcpy(out + n, ip, 4);
        return n + 4;
    }
}

/* Waits up to 50 ms for a query with select(), then reads it. Not SO_RCVTIMEO:
 * a blocking receive that times out is cancelled inside the stack, and under
 * CPU load a datagram that arrives at that moment was lost - the fake server
 * then never saw the probe's second query although the probe had sent it
 * (seen in most stress runs: probe took 2 x timeout, server counted 1 query). */
static int recv_q(SOCKET s, unsigned char *q, struct sockaddr_in *from) {
    int fl = (int)sizeof(*from);
    fd_set rs;
    struct timeval tv;
    FD_ZERO(&rs);
    FD_SET(s, &rs);
    tv.tv_sec = 0;
    tv.tv_usec = 50000;
    if (select(0, &rs, NULL, NULL, &tv) != 1) return -1;
    return recvfrom(s, (char *)q, 512, 0, (struct sockaddr *)from, &fl);
}

static void send_to(SOCKET s, const unsigned char *b, int n, const struct sockaddr_in *to) {
    sendto(s, (const char *)b, n, 0, (const struct sockaddr *)to, sizeof(*to));
}

static DWORD WINAPI server(LPVOID p) {
    srv_t *v = (srv_t *)p;
    static const unsigned char real[4] = { 93, 184, 216, 34 };
    static const unsigned char bad[4] = { 10, 0, 0, 1 };
    unsigned char q[512], r[600], q1[512];
    struct sockaddr_in from, from1;
    int n, q1len = 0;
    DWORD t_start = GetTickCount();

    memset(&from, 0, sizeof(from));
    memset(q1, 0, sizeof(q1));
    memset(r, 0, sizeof(r));
    memset(&from1, 0, sizeof(from1));
    InterlockedExchange(&v->ready, 1);
    /* stops only once nothing is queued any more: a query already sent is
     * always counted, even when this thread ran late (a loaded machine) */
    while (GetTickCount() - t_start < 15000) {
        unsigned short id;
        LONG k;
        n = recv_q(v->s, q, &from);
        if (n < 12) {
            if (v->stop) break;
            continue;
        }
        id = (unsigned short)((q[0] << 8) | q[1]);
        k = InterlockedIncrement(&v->nq);
        if (k <= SRV_IDS) v->ids[k - 1] = id;
        switch (v->mode) {
        case M_NORMAL:
            n = make_reply(q, n, real, id, 0, r);
            send_to(v->s, r, n, &from);
            break;
        case M_LATE:                       /* answer to query 1, sent only after query 2 */
            if (k == 1) { memcpy(q1, q, (size_t)n); q1len = n; from1 = from; }
            else if (k == 2) {
                int rn = make_reply(q1, q1len, real, v->ids[0], 0, r);
                send_to(v->s, r, rn, &from1);
            }
            break;
        case M_DROP_FIRST:
            if (k >= 2) {
                n = make_reply(q, n, real, id, 0, r);
                send_to(v->s, r, n, &from);
            }
            break;
        case M_OTHER_PORT:                 /* right id, wrong source port */
            n = make_reply(q, n, real, id, 0, r);
            send_to(v->other, r, n, &from);
            break;
        case M_FORGED:
            n = make_reply(q, n, bad, id, 0, r);
            send_to(v->s, r, n, &from);
            break;
        case M_OTHER_NAME:
            q[13] ^= 1;                     /* first letter of the question name */
            n = make_reply(q, n, real, id, 0, r);
            send_to(v->s, r, n, &from);
            break;
        case M_OTHER_ID:
            n = make_reply(q, n, real, (unsigned short)(id ^ 1), 0, r);
            send_to(v->s, r, n, &from);
            break;
        case M_JUNK_FIRST: {               /* garbage, a wrong-id answer, then the real one */
            unsigned char junk[3] = { 1, 2, 3 };
            int rn;
            send_to(v->s, junk, 3, &from);
            rn = make_reply(q, n, real, (unsigned short)(id ^ 0x100), 0, r);
            send_to(v->s, r, rn, &from);
            Sleep(30);
            rn = make_reply(q, n, real, id, 0, r);
            send_to(v->s, r, rn, &from);
            break;
        }
        case M_SILENT:
            break;
        case M_NXDOMAIN:                   /* an error reply to this very query */
            n = make_reply(q, n, real, id, 3, r);
            send_to(v->s, r, n, &from);
            break;
        case M_ERR_LATE:                   /* NXDOMAIN to query 1 after query 2 arrived, then the real answer to 2 */
            if (k == 1) { memcpy(q1, q, (size_t)n); q1len = n; from1 = from; }
            else if (k == 2) {
                int rn = make_reply(q1, q1len, real, v->ids[0], 3, r);
                send_to(v->s, r, rn, &from1);
                Sleep(80);
                rn = make_reply(q, n, real, id, 0, r);
                send_to(v->s, r, rn, &from);
            }
            break;
        case M_BIG_FIRST:                  /* a datagram bigger than the client's buffer, then the answer */
            if (k == 1) {
                static unsigned char big[1700];
                int rn;
                send_to(v->s, big, sizeof(big), &from);
                Sleep(60);
                rn = make_reply(q, n, real, id, 0, r);
                send_to(v->s, r, rn, &from);
            }
            break;
        }
    }
    return 0;
}

static SOCKET udp_bind(unsigned short *port) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in a;
    int l = (int)sizeof(a);
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(s, (struct sockaddr *)&a, sizeof(a));
    getsockname(s, (struct sockaddr *)&a, &l);
    *port = ntohs(a.sin_port);
    return s;
}

static HANDLE srv_start(srv_t *v, int mode) {
    unsigned short p2;
    HANDLE th;
    memset(v, 0, sizeof(*v));
    v->mode = mode;
    v->s = udp_bind(&v->port);
    v->other = udp_bind(&p2);
    th = CreateThread(NULL, 0, server, v, 0, NULL);
    while (!v->ready) Sleep(1);
    return th;
}

static void srv_stop(srv_t *v, HANDLE th) {
    InterlockedExchange(&v->stop, 1);
    WaitForSingleObject(th, 5000);
    CloseHandle(th);
    closesocket(v->s);
    closesocket(v->other);
}

/* Runs probe_dns_ms against a fake server in the given mode. */
static int run(int mode, srv_t *v, unsigned long *addrs, int *naddrs, DWORD tmo, DWORD *took) {
    HANDLE th = srv_start(v, mode);
    DWORD t0 = GetTickCount();
    int ms = probe_dns_ms("127.0.0.1", v->port, "Example.com", tmo, addrs, naddrs);
    *took = GetTickCount() - t0;
    srv_stop(v, th);
    return ms;
}

static void test_dns(void) {
    srv_t v;
    unsigned long a[16];
    int n = -1, ms;
    DWORD took;

    /* Where the fake answers at once, the timeout is generous (3000 ms): it
     * costs nothing when the answer comes, and on a loaded machine the fake's
     * thread or the probe's may wait a second for the CPU - that must not turn
     * the answer into a second attempt (the checks count the queries). */
    ms = run(M_NORMAL, &v, a, &n, 3000, &took);
    printf("  normal: %d ms, took %lu ms, %d addr(s), queries %ld\n", ms, took, n, (long)v.nq);
    /* answered in the first attempt, timed within the call (+ GetTickCount's 16 ms) */
    CHECK(ms >= 1 && (DWORD)ms <= took + 16 && n == 1 && v.nq == 1);
    CHECK(n == 1 && ((unsigned char *)&a[0])[0] == 93 && ((unsigned char *)&a[0])[3] == 34);

    /* the answer to attempt 1 arrives after attempt 2 was sent: it is timed
     * from attempt 1 (about the timeout), not from attempt 2 (a few ms) */
    /* (timeouts of 1500 ms: a loaded machine must not turn "late" into "lost") */
    ms = run(M_LATE, &v, a, &n, 1500, &took);
    printf("  late answer to attempt 1: %d ms, took %lu ms (queries %ld, ids %04x %04x)\n", ms, took, (long)v.nq,
           v.ids[0], v.ids[1]);
    CHECK(v.nq == 2);
    CHECK(v.ids[0] != v.ids[1]);              /* one id per attempt */
    CHECK(ms >= 1400);                        /* attempt 1's whole wait: 1500 ms */

    /* attempt 1 lost, attempt 2 answered: timed from attempt 2 */
    ms = run(M_DROP_FIRST, &v, a, &n, 1500, &took);
    printf("  first lost: %d ms, took %lu ms (queries %ld, ids %04x %04x)\n", ms, took, (long)v.nq, v.ids[0], v.ids[1]);
    CHECK(v.nq == 2 && v.ids[0] != v.ids[1]);
    /* from attempt 2, which was sent >= 1500 ms into the call; timed from
     * attempt 1 it would be about the whole call (holds however slow the machine) */
    CHECK(ms >= 1 && (DWORD)ms + 1400 <= took);

    /* an answer from another port than the one asked is not an answer */
    ms = run(M_OTHER_PORT, &v, a, &n, 300, &took);
    CHECK(ms == -1 && n == 0);

    /* forged address / error reply to our query: it ends the attempt at once
     * (both attempts together would take 2 x 1500 ms otherwise) */
    ms = run(M_FORGED, &v, a, &n, 1500, &took);
    CHECK(ms == -1 && n == 0 && took < 2500);
    ms = run(M_NXDOMAIN, &v, a, &n, 1500, &took);
    CHECK(ms == -1 && took < 2500);
    /* other question, other id: junk, no result */
    ms = run(M_OTHER_NAME, &v, a, &n, 300, &took);
    CHECK(ms == -1 && n == 0);
    ms = run(M_OTHER_ID, &v, a, &n, 300, &took);
    CHECK(ms == -1 && n == 0);

    /* junk and wrong ids first, then the real answer in the same attempt */
    ms = run(M_JUNK_FIRST, &v, a, &n, 3000, &took);
    CHECK(ms >= 1 && n == 1);

    /* a late error reply to attempt 1 must not end attempt 2 (it is the answer to a
     * query whose time is over; attempt 2 waits for its own answer) */
    ms = run(M_ERR_LATE, &v, a, &n, 1500, &took);
    printf("  late NXDOMAIN to attempt 1, then the answer to 2: %d ms, took %lu ms (queries %ld)\n", ms, took,
           (long)v.nq);
    CHECK(v.nq == 2 && ms >= 1 && n == 1);

    /* a datagram larger than the buffer is junk, not the end of the attempt:
     * no second query, the real answer that follows is used */
    ms = run(M_BIG_FIRST, &v, a, &n, 3000, &took);
    printf("  oversized datagram first: %d ms (queries %ld)\n", ms, (long)v.nq);
    CHECK(ms >= 1 && n == 1 && v.nq == 1);

    /* no answer: both attempts used, about 2 x timeout (the "lost" queries
     * seen here before were the fake server's own SO_RCVTIMEO loss, see recv_q) */
    ms = run(M_SILENT, &v, a, &n, 300, &took);
    printf("  silence: %d, took %lu ms, %ld queries seen\n", ms, took, (long)v.nq);
    CHECK(ms == -1 && v.nq == 2 && took >= 550 && took < 5000);

    /* bad server address / name */
    CHECK(probe_dns_ms("not an address", 53, "example.com", 100, NULL, NULL) == -1);
    CHECK(probe_dns_ms("127.0.0.1", 9, "bad name.com", 100, NULL, NULL) == -1);
}

/* Transaction ids: the real generator is there, and even the fallback never
 * gives two consecutive probes the same id. */
static int cmp_us(const void *x, const void *y) { return (int)*(const unsigned short *)x - (int)*(const unsigned short *)y; }

static void test_ids(void) {
    srv_t v;
    HANDLE th;
    unsigned short ids[600];
    int distinct = 1;

    CHECK(probe_test_id_source(0) == 1);               /* RtlGenRandom resolved, also in this exe */
    probe_test_id_source(1);                           /* force the fallback */
    th = srv_start(&v, M_NORMAL);
    /* 3000 ms: the fake answers at once, but one stall of a second in 600
     * rounds on a loaded machine would otherwise send a second query (601) */
    for (int i = 0; i < 600; i++)
        if (probe_dns_ms("127.0.0.1", v.port, "example.com", 3000, NULL, NULL) < 0) distinct = 0;
    srv_stop(&v, th);
    CHECK(distinct && v.nq == 600);
    for (int i = 0; i < 600; i++) ids[i] = v.ids[i];
    for (int i = 1; i < 600; i++) CHECK(ids[i] != ids[i - 1]);
    qsort(ids, 600, sizeof(ids[0]), cmp_us);
    for (int i = 1; i < 600; i++) distinct &= ids[i] != ids[i - 1];
    CHECK(distinct);                                   /* a counter, not luck: all 600 differ */
    probe_test_id_source(0);
    th = srv_start(&v, M_NORMAL);
    for (int i = 0; i < 50; i++) probe_dns_ms("127.0.0.1", v.port, "example.com", 3000, NULL, NULL);
    srv_stop(&v, th);
    for (int i = 1; i < 50; i++) CHECK(v.ids[i] != v.ids[i - 1]);   /* 2^-16 per pair: effectively never */
}

/* ------------------------- block-page learning ------------------------- */

#define SYS_MS   150
#define CLEAN_MS 150

typedef struct { const char *name[5]; unsigned long isp[5][2]; int nisp[5]; unsigned long clean[5]; int hang; } fake_t;

static unsigned long ipn(int a, int b, int c, int d) {
    unsigned char x[4];
    unsigned long v = 0;
    x[0] = (unsigned char)a; x[1] = (unsigned char)b; x[2] = (unsigned char)c; x[3] = (unsigned char)d;
    memcpy(&v, x, 4);
    return v;
}

static fake_t g_fake;
static volatile LONG g_bad_clean;

static int idx_of(const char *name) {
    for (int i = 0; i < 5; i++) if (!strcmp(g_fake.name[i], name)) return i;
    return -1;
}

/* "All queries at once", checked without a clock: while g_barrier is set,
 * every call waits (up to 5 s) until all 5 calls are inside the resolver at
 * the same time. Concurrent workers all get there; one after the other, the
 * first waits the 5 s alone and the peak stays 1. (The old check, "faster
 * than 5 x 300 ms", failed once at 1718 ms on a heavily loaded machine.) */
static volatile LONG g_barrier, g_inside, g_peak;

static int fake_sys(const char *name, unsigned long *ips, int max) {
    int i = idx_of(name);
    (void)max;
    if (g_barrier) {
        LONG now = InterlockedIncrement(&g_inside);
        DWORD t0 = GetTickCount();
        for (;;) {                                     /* record the peak */
            LONG p = g_peak;
            if (now <= p || InterlockedCompareExchange(&g_peak, now, p) == p) break;
        }
        while (g_peak < 5 && GetTickCount() - t0 < 5000) Sleep(1);
        InterlockedDecrement(&g_inside);
    }
    Sleep(SYS_MS);
    if (i >= 0 && i == g_fake.hang) Sleep(4000);        /* the network's resolver is stuck */
    if (i < 0) return -1;
    for (int k = 0; k < g_fake.nisp[i]; k++) ips[k] = g_fake.isp[i][k];
    return g_fake.nisp[i];
}

static int fake_clean(const probe_clean_t *c, const char *name, unsigned long *ips, int max) {
    int i = idx_of(name);
    (void)max;
    if (strcmp(c->v4, "9.9.9.9") || c->port != 5353) InterlockedExchange(&g_bad_clean, 1);
    Sleep(CLEAN_MS);
    if (i < 0) return -1;
    ips[0] = g_fake.clean[i];
    return 1;
}

/* What probe_learn_block_ips does: the clean resolver's address lives on the
 * caller's stack, and so do the names; the workers that outlive the call (the
 * network's resolver answers after the deadline) must not read either. Run
 * with -fsanitize=address -fsanitize-address-use-after-return=always to see a
 * violation. */
static volatile LONG g_late_seen, g_late_bad;

static int late_sys(const char *name, unsigned long *ips, int max) {
    (void)name; (void)max;
    Sleep(1200);
    ips[0] = ipn(1, 2, 3, 4);
    return 1;
}

static int late_clean(const probe_clean_t *c, const char *name, unsigned long *ips, int max) {
    (void)max;
    if (strcmp(c->v4, "9.9.9.9") || c->port != 5353 || (strcmp(name, "a.example") && strcmp(name, "b.example")))
        InterlockedExchange(&g_late_bad, 1);
    InterlockedIncrement(&g_late_seen);
    ips[0] = ipn(5, 6, 7, 8);
    return 1;
}

static int learn_like_wrapper(void) {
    char clean_v4[16];
    char names_buf[2][16];
    const char *names[2];
    probe_resolvers_t r;
    char out[4][16];
    strcpy(clean_v4, "9.9.9.9");
    strcpy(names_buf[0], "a.example");
    strcpy(names_buf[1], "b.example");
    names[0] = names_buf[0]; names[1] = names_buf[1];
    r.system_a = late_sys;
    r.clean_a = late_clean;
    return probe_learn_block_ips_ex(&r, clean_v4, 5353, names, 2, 300, out, 4);
}

static void scribble(void) {
    volatile char big[8192];
    for (int i = 0; i < 8192; i++) big[i] = (char)0xAB;
    (void)big[8191];                                    /* read back: GCC's unused-but-set */
}

static int over_sys(const char *name, unsigned long *ips, int max) {
    (void)name;
    for (int i = 0; i < max; i++) ips[i] = ipn(7, 7, 7, 7);
    return 1000;                                        /* a callback that lies about its count */
}

static int over_clean(const probe_clean_t *c, const char *name, unsigned long *ips, int max) {
    (void)c; (void)name;
    for (int i = 0; i < max; i++) ips[i] = ipn(8, 8, 8, 8);
    return 77;
}

static void test_learn(void) {
    static const char *const names[5] = { "a.example", "b.example", "c.example", "d.example", "e.example" };
    probe_resolvers_t r;
    char out[8][16];
    DWORD t0, took;
    int n;

    for (int i = 0; i < 5; i++) {
        g_fake.name[i] = names[i];
        g_fake.nisp[i] = 1;
        g_fake.isp[i][0] = i < 3 ? ipn(195, 175, 254, 2) : ipn(20 + i, 1, 1, 1);
        g_fake.clean[i] = ipn(9, 9, 9, i + 1);
    }
    g_fake.clean[3] = g_fake.isp[3][0];             /* genuine: the clean resolver agrees */
    g_fake.hang = -1;
    r.system_a = fake_sys; r.clean_a = fake_clean;

    /* one at a time this takes 5 x (SYS + CLEAN) = 1500 ms, all at once about
     * 300; whether they really run at once is what the barrier sees */
    InterlockedExchange(&g_inside, 0);
    InterlockedExchange(&g_peak, 0);
    InterlockedExchange(&g_barrier, 1);
    t0 = GetTickCount();
    n = probe_learn_block_ips_ex(&r, "9.9.9.9", 5353, names, 5, 8000, out, 8);
    took = GetTickCount() - t0;
    InterlockedExchange(&g_barrier, 0);
    printf("  learn, all at once: %d address, %lu ms, %ld queries in the resolver at once (one after the other: "
           "1, %d ms)\n", n, took, (long)g_peak, 5 * (SYS_MS + CLEAN_MS));
    CHECK(n == 1 && !strcmp(out[0], "195.175.254.2"));
    CHECK(g_peak == 5);                             /* all five queries at the same time */
    CHECK(!g_bad_clean);

    /* one resolver query hangs (4 s): the deadline ends the wait, the others
     * count (they need 300 ms; the deadline leaves a loaded machine 1.2 s
     * more and still ends the call well before the hang would) */
    g_fake.hang = 2;
    t0 = GetTickCount();
    n = probe_learn_block_ips_ex(&r, "9.9.9.9", 5353, names, 5, 1500, out, 8);
    took = GetTickCount() - t0;
    printf("  learn, one hangs (deadline 1500): %d address, %lu ms\n", n, took);
    CHECK(n == 1 && !strcmp(out[0], "195.175.254.2"));      /* still two sites carry it */
    CHECK(took >= 1400 && took < 3500);                      /* the deadline, not the 4.15 s hang */
    g_fake.hang = -1;

    /* only one site carries it: no block page */
    g_fake.nisp[0] = 0; g_fake.nisp[1] = 0;
    n = probe_learn_block_ips_ex(&r, "9.9.9.9", 5353, names, 5, 8000, out, 8);
    CHECK(n == 0);
    g_fake.nisp[0] = 1; g_fake.nisp[1] = 1;

    /* resolver callbacks that return counts far beyond the buffers: clamped, no overflow */
    r.system_a = over_sys; r.clean_a = over_clean;
    n = probe_learn_block_ips_ex(&r, "9.9.9.9", 5353, names, 5, 8000, out, 8);
    CHECK(n >= 0 && n <= 8);
    r.system_a = fake_sys; r.clean_a = fake_clean;

    /* workers that outlive the call own what they read */
    CHECK(learn_like_wrapper() == 0);
    scribble();
    /* they finish about 1.2 s later; a loaded machine may take longer */
    for (int i = 0; i < 1000 && g_late_seen < 2; i++) Sleep(10);
    printf("  late workers: %ld finished, bad data %ld\n", (long)g_late_seen, (long)g_late_bad);
    CHECK(g_late_seen == 2 && !g_late_bad);
    Sleep(4200);                                    /* let the abandoned hang finish (frees its job) */
}

/* ------------------------- typed host names ------------------------- */

static void norm(const wchar_t *typed, const wchar_t *want) {
    wchar_t out[300];
    int r = probe_normalize_host(typed, out, 300);
    g_checks++;
    if (want == NULL ? (r != 0 || out[0] != 0) : (r != 1 || wcscmp(out, want) != 0)) {
        g_fail++;
        printf("FAIL normalize \"%ls\" -> %d \"%ls\", wanted \"%ls\"\n", typed, r, out, want ? want : L"(invalid)");
    }
}

/* Every input length around and beyond the limits, ASCII and IDN: no overflow
 * (run under ASan/UBSan), and a valid name exactly when it should be. */
static void test_sweep(void) {
    static wchar_t in[1200];
    wchar_t out[300];
    for (int pass = 0; pass < 2; pass++)
        for (int t = 0; t <= 1100; t++) {
            int spacing = pass ? 45 : 58;
            int r, len;
            for (int i = 0; i < t; i++) {
                in[i] = L'a';
                if (t >= 5 && i % spacing == spacing - 1 && i < t - 8) in[i] = L'.';
            }
            if (t >= 5) {
                in[t - 4] = L'.'; in[t - 3] = L'c'; in[t - 2] = L'o'; in[t - 1] = L'm';
            }
            if (pass) in[0] = 0xE7;                       /* a Turkish letter: goes through IdnToAscii */
            in[t] = 0;
            r = probe_normalize_host(in, out, 300);
            len = (int)wcslen(out);
            if (r) {
                CHECK(len >= 5 && len <= 253);
                for (int i = 0; i < len; i++) CHECK(out[i] > 0 && out[i] < 0x80);
            } else {
                CHECK(len == 0);
            }
            if (!pass && t >= 5) CHECK(r == (t <= 253) && (!r || len == t));
            if (pass && t >= 5 && t <= 100) CHECK(r == 1);
        }
    /* a tiny output buffer for every size */
    for (size_t cap = 0; cap < 20; cap++) {
        wchar_t tiny[20];
        int r = probe_normalize_host(L"discord.com", tiny, cap);
        CHECK(r == (cap >= 12) && (cap == 0 || (r ? !wcscmp(tiny, L"discord.com") : tiny[0] == 0)));
    }
}

static void test_names(void) {
    norm(L"discord.com", L"discord.com");
    norm(L"  HTTPS://WWW.Roblox.COM:443/games?x=1#y ", L"www.roblox.com");
    norm(L"user@discord.com", L"discord.com");
    norm(L"discord.com.", L"discord.com");
    /* Turkish letters */
    norm(L"\u00e7i\u00e7ek.com", L"xn--iek-1lab.com");
    norm(L"https://\u00e7i\u00e7ek.com/yol", L"xn--iek-1lab.com");
    norm(L"b\u00fccher.de", L"xn--bcher-kva.de");
    norm(L"\u0131\u011fd\u0131r.gov.tr", L"xn--dr-wna5ec.gov.tr");
    norm(L"\u015f\u011f\u00fc\u00f6\u00e7\u0131.org", L"xn--7ca3ar3lvdtm.org");
    norm(L"www.\u00e7al\u0131\u015fkan.com.tr", L"www.xn--alkan-xra43c1l.com.tr");
    norm(L"\u0131spanak.com", L"xn--spanak-o9a.com");
    norm(L"\u00fcniversite.edu.tr", L"xn--niversite-p9a.edu.tr");
    norm(L"\u00dcN\u0130VERS\u0130TE.EDU.TR", L"xn--niversite-p9a.edu.tr");     /* upper case, dotted capital I */
    norm(L"\u00c7\u0130\u00c7EK.com", L"xn--iek-1lab.com");
    norm(L"\u00e7i\u00e7ek.com\u3002tr", L"xn--iek-1lab.com.tr");           /* ideographic full stop */
    /* a trailing dot is a trailing dot, whatever its shape */
    norm(L"\u00e7i\u00e7ek.com\u3002", L"xn--iek-1lab.com");
    norm(L"\u00e7i\u00e7ek.com\uff0e", L"xn--iek-1lab.com");
    norm(L"\u00e7i\u00e7ek.com\uff61", L"xn--iek-1lab.com");
    norm(L"discord.com\u3002\uff0e.", L"discord.com");
    /* invalid */
    norm(L"", NULL);
    norm(L"   ", NULL);
    norm(L"localhost", NULL);
    norm(L"1.2.3.4", NULL);
    norm(L"0x7f.0x0.0x0.0x1", NULL);                  /* IPv4 literals in any spelling */
    norm(L"1.2.3.0x4", NULL);
    norm(L"example.1b", NULL);
    norm(L"[::1]", NULL);
    norm(L"foo bar.com", NULL);
    norm(L"a..b.com", NULL);
    norm(L"-a.com", NULL);
    norm(L"\u00e7..com", NULL);
    norm(L"\u00e7 i.com", NULL);
    {
        wchar_t sep[] = { L'a', 0x2028, L'b', L'.', L'c', L'o', L'm', 0 };   /* line separator: prohibited */
        norm(sep, NULL);
    }
    {
        wchar_t big[1100];
        for (int i = 0; i < 1099; i++) big[i] = L'a';
        big[1099] = 0;
        norm(big, NULL);
        for (int i = 0; i < 300; i++) big[i] = 0xE7;
        big[300] = 0;
        wcscpy(big + 300, L".com");
        norm(big, NULL);
    }
    {
        wchar_t tiny[6];
        CHECK(probe_normalize_host(L"discord.com", tiny, 6) == 0 && tiny[0] == 0);
        CHECK(probe_normalize_host(L"discord.com", tiny, 0) == 0);
        CHECK(probe_normalize_host(NULL, tiny, 6) == 0);
    }
    test_sweep();
}

/* ------------------------- cancellation ------------------------- */

/*
 * A loopback TCP server for the HTTPS probes: mode TCP_HOLD accepts and never
 * answers (the TLS handshake never completes, like a dead or black-holed
 * site), TCP_RESET accepts and resets at once (a fast failure, like an
 * injected RST). It counts the connections it accepted and, of the held
 * ones, those that sent a TLS handshake record (0x16 0x03: a ClientHello,
 * i.e. a probe of ours - a stray local connection to the port sends none).
 */
enum { TCP_HOLD, TCP_RESET };

typedef struct {
    SOCKET ls;
    unsigned short port;
    int mode;
    volatile LONG accepted, hellos, stop;
    volatile LONG idle;   /* passes that found no connection waiting (see srv_drained) */
    SOCKET held[256];
    char hello[256];      /* held[i] sent a TLS handshake record */
    int nheld;
} tcpsrv_t;

/* Reads what held socket i sent so far (non-blocking): counts a ClientHello
 * once; 1 when the client closed it (EOF or reset). */
static int tcp_held_poll(tcpsrv_t *v, int i) {
    char buf[2048];
    u_long nb = 1;
    int n;
    ioctlsocket(v->held[i], FIONBIO, &nb);
    n = recv(v->held[i], buf, sizeof(buf), 0);
    if (n >= 2 && !v->hello[i] && (unsigned char)buf[0] == 0x16 && (unsigned char)buf[1] == 0x03) {
        v->hello[i] = 1;
        InterlockedIncrement(&v->hellos);
    }
    return n == 0 || (n < 0 && WSAGetLastError() != WSAEWOULDBLOCK);
}

static DWORD WINAPI tcp_server(LPVOID p) {
    tcpsrv_t *v = (tcpsrv_t *)p;
    while (!v->stop) {
        fd_set r;
        struct timeval tv = { 0, 20000 };
        SOCKET c;
        FD_ZERO(&r); FD_SET(v->ls, &r);
        /* forget held connections the client has closed (EOF or reset);
         * note the ClientHellos (every 20 ms, not only on a new accept) */
        for (int i = 0; i < v->nheld; i++) {
            if (tcp_held_poll(v, i)) {
                closesocket(v->held[i]);
                v->nheld--;
                v->held[i] = v->held[v->nheld];
                v->hello[i] = v->hello[v->nheld];
                i--;
            }
        }
        if (select(0, &r, NULL, NULL, &tv) != 1) {
            InterlockedIncrement(&v->idle);
            continue;
        }
        c = accept(v->ls, NULL, NULL);
        if (c == INVALID_SOCKET) continue;
        InterlockedIncrement(&v->accepted);
        if (v->mode == TCP_RESET || v->nheld >= 256) {
            struct linger lg = { 1, 0 };                /* close with RST */
            setsockopt(c, SOL_SOCKET, SO_LINGER, (const char *)&lg, sizeof(lg));
            closesocket(c);
        } else {
            v->hello[v->nheld] = 0;
            v->held[v->nheld++] = c;                    /* never answered */
        }
    }
    for (int i = 0; i < v->nheld; i++) closesocket(v->held[i]);
    v->nheld = 0;
    return 0;
}

/*
 * Waits until a fake server has accepted every connection queued so far: two
 * of its passes that found nothing waiting, both counted after this call
 * began (the first could be one that was already under way). Call it after
 * the probe returned and before checking `accepted`: the kernel completes a
 * loopback connect without the server thread, so a server that never answers
 * (TCP_HOLD, H_HOLD) may not have run accept() yet when the probe gives up -
 * on a loaded machine its thread can wait longer than the whole probe round.
 * A pass takes 20 ms; 0 when the thread did not get there within 10 s.
 */
static int srv_drained(volatile LONG *idle) {
    LONG start = *idle;
    for (int i = 0; i < 1000; i++) {
        if (*idle - start >= 2) return 1;
        Sleep(10);
    }
    return 0;
}

static HANDLE tcp_start(tcpsrv_t *v, int mode) {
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
    probe_test_https_port(v->port);
    return CreateThread(NULL, 0, tcp_server, v, 0, NULL);
}

static void tcp_stop(tcpsrv_t *v, HANDLE th) {
    InterlockedExchange(&v->stop, 1);
    WaitForSingleObject(th, 5000);
    CloseHandle(th);
    closesocket(v->ls);
    probe_test_https_port(0);
}

static LONGLONG qpc(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static double qms(LONGLONG a, LONGLONG b) {
    LARGE_INTEGER f; QueryPerformanceFrequency(&f);
    return (double)(b - a) * 1000.0 / (double)f.QuadPart;
}

/* Sets the cancel signal after `delay_us` microseconds (busy wait: Sleep's
 * 15 ms granularity would never hit the early phases), records when. */
typedef struct { LONG delay_us; volatile LONGLONG at; } canceller_t;

static DWORD WINAPI canceller(LPVOID p) {
    canceller_t *c = (canceller_t *)p;
    LARGE_INTEGER f;
    LONGLONG end;
    QueryPerformanceFrequency(&f);
    end = qpc() + (LONGLONG)c->delay_us * f.QuadPart / 1000000;
    if (c->delay_us >= 20000) Sleep((DWORD)(c->delay_us / 1000) - 10);
    while (qpc() < end) YieldProcessor();
    c->at = qpc();
    probe_cancel();
    return 0;
}

static HANDLE cancel_after(canceller_t *c, LONG delay_us) {
    c->delay_us = delay_us;
    c->at = 0;
    return CreateThread(NULL, 0, canceller, c, 0, NULL);
}

static void cancel_join(HANDLE th) {
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
}

/*
 * One race round's outcome. Cancelled: fine, and how long after the signal
 * it returned counts towards the worst case. Not cancelled: fine when the
 * round ended by itself before the signal or around it (on a loaded machine
 * a fake server can fail a round fast - a reset when it is out of
 * connections, a port in TIME_WAIT); a failure only when it returned
 * something else long after the signal was set.
 */
/*
 * 2000 ms: far below what a cancel that does not work costs - every round
 * here then runs to its own deadline or hang, at least 2.85 s after the
 * signal (https 5 s, facts/netkind 4 s, captive 5 s, dns 2 x 3 s, learning
 * hang 3 s) - and above what a loaded machine adds: with 1000 ms the worst of
 * 150 netkind rounds was 1141 ms once (48 busy threads on 16 cores, three
 * copies of this test); unloaded it is about 100 ms (printed as "worst").
 */
#define RACE_LATE_MS 2000.0
typedef struct { int cancelled, self_ended, bad; double worst; } race_t;

static void race_count(race_t *rc, int r, double after) {
    if (r == PROBE_CANCELLED) {
        rc->cancelled++;
        if (after > rc->worst) rc->worst = after;
    } else if (after <= RACE_LATE_MS) {
        rc->self_ended++;
    } else {
        rc->bad++;
    }
}

/* All request contexts freed (WinHTTP's HANDLE_CLOSING came for each). */
static int live_requests_drain(void) {
    for (int i = 0; i < 300 && probe_test_live_requests() != 0; i++) Sleep(10);
    return probe_test_live_requests() == 0;
}

static void test_retry_rule(void) {
    CHECK(!probe_retry_worth(ERROR_WINHTTP_TIMEOUT, 4000));
    CHECK(!probe_retry_worth(ERROR_WINHTTP_OPERATION_CANCELLED, 4000));
    CHECK(probe_retry_worth(ERROR_WINHTTP_CONNECTION_ERROR, PROBE_RETRY_MIN_LEFT_MS));
    CHECK(!probe_retry_worth(ERROR_WINHTTP_CONNECTION_ERROR, PROBE_RETRY_MIN_LEFT_MS - 1));
    CHECK(probe_retry_worth(ERROR_WINHTTP_CANNOT_CONNECT, 5000));
    CHECK(probe_retry_worth(ERROR_WINHTTP_NAME_NOT_RESOLVED, 3000));
    CHECK(probe_retry_worth(ERROR_WINHTTP_SECURE_FAILURE, 3000));
    CHECK(!probe_retry_worth(ERROR_WINHTTP_CONNECTION_ERROR, 0));
}

static void test_https_deadline(void) {
    tcpsrv_t v;
    HANDLE th;
    const wchar_t *h[1] = { L"127.0.0.1" };
    int ok[1], ms[1], r;
    LONGLONG t0;
    double took;

    /* Warm-up: the first WinHTTP request of the process loads the DLL and
     * starts its threads. On a loaded machine that took a whole 800 ms round
     * once (2433 ms, no connection made at all), so the timed rounds below
     * must not be the first. */
    th = tcp_start(&v, TCP_RESET);
    probe_https_many(h, 1, 5000, ok, ms);
    tcp_stop(&v, th);

    /* a site that never answers: ONE attempt, ends at the round's deadline
     * (1500 ms, was 800: room for the connect itself on a loaded machine) */
    th = tcp_start(&v, TCP_HOLD);
    t0 = qpc();
    r = probe_https_many(h, 1, 1500, ok, ms);
    took = qms(t0, qpc());
    CHECK(srv_drained(&v.idle));
    printf("  https, never answers (1500 ms round): %d, %.0f ms, %ld connection(s)\n", r, took, (long)v.accepted);
    CHECK(r == 0 && ok[0] == 0 && ms[0] == -1);
    CHECK(took >= 1400 && took < 2900);              /* the deadline, not twice it */
    CHECK(v.accepted == 1);                           /* no retry after a time-out */
    tcp_stop(&v, th);

    /* reset at once: a fast failure is tried a second time within the round */
    th = tcp_start(&v, TCP_RESET);
    t0 = qpc();
    r = probe_https_many(h, 1, 5000, ok, ms);
    took = qms(t0, qpc());
    CHECK(srv_drained(&v.idle));
    printf("  https, reset at once: %d, %.0f ms, %ld connection(s)\n", r, took, (long)v.accepted);
    CHECK(r == 0 && took < 4000);
    CHECK(v.accepted == 2);
    tcp_stop(&v, th);

    /* nothing listens: refused, retried, both fast */
    {
        tcpsrv_t dead;
        HANDLE dth = tcp_start(&dead, TCP_HOLD);
        unsigned short port = dead.port;
        tcp_stop(&dead, dth);                         /* the port is free again: refused */
        probe_test_https_port(port);
        t0 = qpc();
        r = probe_https_many(h, 1, 5000, ok, ms);
        took = qms(t0, qpc());
        /* (Windows retries a refused loopback SYN for about 2 s) */
        printf("  https, refused: %d, %.0f ms\n", r, took);
        CHECK(r == 0 && took < 6500);                 /* within the round's deadline */
        probe_test_https_port(0);
    }
    CHECK(live_requests_drain());
}

static void test_https_cancel(void) {
    tcpsrv_t v;
    HANDLE th, ct;
    canceller_t c;
    const wchar_t *h[3] = { L"127.0.0.1", L"127.0.0.1", L"127.0.0.1" };
    int ok[3], ms[3], r, bad = 0, nc = 0, nf = 0;
    DWORD hc0 = 0, hc1 = 0;
    LONGLONG t0;

    th = tcp_start(&v, TCP_HOLD);
    /* the signal already set: nothing is even tried */
    probe_cancel();
    t0 = qpc();
    r = probe_https_many(h, 3, 5000, ok, ms);
    CHECK(r == PROBE_CANCELLED && qms(t0, qpc()) < RACE_LATE_MS && ok[0] == 0 && ms[0] == -1);
    CHECK(probe_https(h[0], 5000) == PROBE_CANCELLED);
    Sleep(100);
    /* No probe of ours reached the server: no ClientHello. Not "no
     * connection at all": under heavy loopback load a stray local connect
     * to the fresh ephemeral port was seen once in 18 runs (it sends nothing). */
    if (v.accepted) printf("  (%ld connection(s) without a ClientHello: not ours)\n", (long)v.accepted - v.hellos);
    CHECK(v.hellos == 0);
    probe_cancel_reset();
    CHECK(!probe_cancelled());

    /* a cancel in the middle of a round on hosts that never answer */
    ct = cancel_after(&c, 300000);
    t0 = qpc();
    r = probe_https_many(h, 3, 5000, ok, ms);
    {
        double after = qms(c.at, qpc());
        cancel_join(ct);
        printf("  https cancelled after %.0f ms: returned %.1f ms after the signal\n", qms(t0, c.at), after);
        /* cancelled; or, on a loaded machine, failed by itself before the signal */
        CHECK(r == PROBE_CANCELLED ? after < RACE_LATE_MS : after <= RACE_LATE_MS);
    }
    probe_cancel_reset();
    CHECK(live_requests_drain());

    /* warm-up done: count handles, then race the cancel with every phase
     * (thread start, handle creation, connect, TLS) many times */
    GetProcessHandleCount(GetCurrentProcess(), &hc0);
    {
        race_t rc = { 0, 0, 0, 0.0 };
        for (int i = 0; i < 1000; i++) {
            ct = cancel_after(&c, (LONG)((i * 7919u) % 15000u));    /* 0..15 ms, spread */
            r = probe_https_many(h, 1 + i % 3, 5000, ok, ms);
            {
                LONGLONG tr = qpc();
                cancel_join(ct);
                race_count(&rc, r, qms(c.at, tr));   /* negative: it returned before the signal */
            }
            probe_cancel_reset();
        }
        printf("  https cancel race (hold): 1000 rounds, %d cancelled, %d ended by themselves, %d late, "
               "worst %.1f ms after the signal\n", rc.cancelled, rc.self_ended, rc.bad, rc.worst);
        CHECK(rc.bad == 0);
        CHECK(rc.cancelled > 0 && rc.worst < RACE_LATE_MS);
    }
    tcp_stop(&v, th);

    /* the same against fast failures: cancel races with the completion of
     * the failure and the retry */
    th = tcp_start(&v, TCP_RESET);
    bad = 0;
    for (int i = 0; i < 1000; i++) {
        ct = cancel_after(&c, (LONG)((i * 7919u) % 8000u));
        r = probe_https_many(h, 1 + i % 3, 5000, ok, ms);
        cancel_join(ct);
        if (r == PROBE_CANCELLED) nc++;
        else if (r == 0) nf++;
        else bad++;
        probe_cancel_reset();
    }
    printf("  https cancel race (reset): %d cancelled, %d failed first, %d wrong\n", nc, nf, bad);
    CHECK(bad == 0 && nc + nf == 1000);
    tcp_stop(&v, th);

    CHECK(live_requests_drain());
    Sleep(200);
    GetProcessHandleCount(GetCurrentProcess(), &hc1);
    printf("  handles before the races %lu, after %lu, request contexts alive %ld\n", hc0, hc1,
           probe_test_live_requests());
    /* Our own handles per request (its event, the worker thread) are gone:
     * every context was freed (above). The process count still grows by
     * about one per round: WinHTTP's own idle connection objects, which it
     * releases about two minutes later (measured: +300 after 300 rounds,
     * back below the start 150 s later; the synchronous code before this
     * change grew by two per round). So only a bound well under that. */
    CHECK(hc1 <= hc0 + 2 * 2000 + 100);
}

/*
 * The exit latch (probe_cancel_latch) against the controller's reset
 * (probe_cancel_reset) running at the same moment on another thread: once
 * both have returned, the signal must be set - whatever the interleaving.
 * The resetter hammers resets; the latch lands at a spread of moments.
 */
typedef struct { volatile LONG go, stop; } latch_race_t;

static DWORD WINAPI resetter(LPVOID p) {
    latch_race_t *lr = (latch_race_t *)p;
    while (!lr->go) YieldProcessor();
    while (!lr->stop) probe_cancel_reset();
    return 0;
}

static void test_cancel_latch(void) {
    int lost = 0;
    for (int i = 0; i < 3000; i++) {
        latch_race_t lr = { 0, 0 };
        HANDLE t;
        LARGE_INTEGER f;
        LONGLONG end;
        probe_test_unlatch();
        probe_cancel_reset();
        t = CreateThread(NULL, 0, resetter, &lr, 0, NULL);
        QueryPerformanceFrequency(&f);
        InterlockedExchange(&lr.go, 1);
        end = qpc() + (LONGLONG)(i % 50) * f.QuadPart / 1000000;   /* 0..49 us into the resets */
        while (qpc() < end) YieldProcessor();
        probe_cancel_latch();
        InterlockedExchange(&lr.stop, 1);
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t);
        if (!probe_cancelled()) lost++;
        probe_cancel_reset();                         /* latched: no effect */
        if (!probe_cancelled()) lost++;
    }
    printf("  exit latch vs reset: 3000 races, signal lost %d time(s)\n", lost);
    CHECK(lost == 0);
    probe_test_unlatch();
    probe_cancel_reset();
    CHECK(!probe_cancelled());
}

static void test_dns_cancel(void) {
    srv_t v;
    HANDLE th, ct;
    canceller_t c;
    unsigned long a[16];
    int n = 7, ms, bad = 0;
    LONGLONG t0;

    th = srv_start(&v, M_SILENT);
    probe_cancel();
    t0 = qpc();
    CHECK(probe_dns_ms("127.0.0.1", v.port, "example.com", 2000, a, &n) == PROBE_CANCELLED && n == 0);
    CHECK(probe_dns("127.0.0.1", v.port, "example.com", 2000) == PROBE_CANCELLED);
    CHECK(qms(t0, qpc()) < RACE_LATE_MS);                /* not the 2 x 2000 ms of the timeouts */
    probe_cancel_reset();

    ct = cancel_after(&c, 200000);
    ms = probe_dns_ms("127.0.0.1", v.port, "example.com", 3000, a, &n);
    {
        double after = qms(c.at, qpc());
        cancel_join(ct);
        printf("  dns cancelled: returned %.1f ms after the signal\n", after);
        CHECK(ms == PROBE_CANCELLED && n == 0 && after < RACE_LATE_MS);   /* not the 3000 ms timeout */
    }
    probe_cancel_reset();
    {
        race_t rc = { 0, 0, 0, 0.0 };
        for (int i = 0; i < 1000; i++) {
            ct = cancel_after(&c, (LONG)((i * 7919u) % 3000u));
            ms = probe_dns_ms("127.0.0.1", v.port, "example.com", 3000, NULL, NULL);
            {
                LONGLONG tr = qpc();
                cancel_join(ct);
                race_count(&rc, ms, qms(c.at, tr));
            }
            probe_cancel_reset();
        }
        printf("  dns cancel race: 1000 rounds, %d cancelled, %d ended by themselves, %d late, worst %.1f ms\n",
               rc.cancelled, rc.self_ended, rc.bad, rc.worst);
        CHECK(rc.bad == 0 && rc.cancelled > 0 && rc.worst < RACE_LATE_MS);
    }
    srv_stop(&v, th);

    /* a normal server: cancel races with the answer (either result, nothing else) */
    th = srv_start(&v, M_NORMAL);
    bad = 0;
    for (int i = 0; i < 1000; i++) {
        ct = cancel_after(&c, (LONG)((i * 7919u) % 1500u));
        ms = probe_dns_ms("127.0.0.1", v.port, "example.com", 3000, a, &n);
        cancel_join(ct);
        if (!(ms == PROBE_CANCELLED || (ms >= 1 && n == 1))) bad++;
        probe_cancel_reset();
    }
    printf("  dns cancel vs answer: %d wrong\n", bad);
    CHECK(bad == 0);
    srv_stop(&v, th);
}

static volatile LONG g_hang_done;

/* 3 s: longer than RACE_LATE_MS after the cancel at 150 ms, so a wait that
 * ignored the signal (and returned when the workers end) is caught */
static int hang_sys(const char *name, unsigned long *ips, int max) {
    (void)name; (void)max;
    Sleep(3000);
    ips[0] = ipn(1, 2, 3, 4);
    InterlockedIncrement(&g_hang_done);
    return 1;
}

static int hang_clean(const probe_clean_t *c, const char *name, unsigned long *ips, int max) {
    (void)c; (void)name; (void)max;
    ips[0] = ipn(5, 6, 7, 8);
    return 1;
}

static void test_learn_cancel(void) {
    static const char *const names[5] = { "a.example", "b.example", "c.example", "d.example", "e.example" };
    probe_resolvers_t r;
    char out[8][16];
    HANDLE ct;
    canceller_t c;
    int n;
    LONGLONG t0;

    r.system_a = hang_sys; r.clean_a = hang_clean;
    probe_cancel();
    t0 = qpc();
    n = probe_learn_block_ips_ex(&r, "9.9.9.9", 5353, names, 5, 6000, out, 8);
    CHECK(n == PROBE_CANCELLED && qms(t0, qpc()) < RACE_LATE_MS);   /* not the 3 s hang */
    probe_cancel_reset();
    InterlockedExchange(&g_hang_done, 0);

    ct = cancel_after(&c, 150000);
    n = probe_learn_block_ips_ex(&r, "9.9.9.9", 5353, names, 5, 6000, out, 8);
    {
        double after = qms(c.at, qpc());
        cancel_join(ct);
        printf("  learning cancelled: %d, returned %.1f ms after the signal\n", n, after);
        CHECK(n == PROBE_CANCELLED && after < RACE_LATE_MS);   /* not the 3 s hang */
    }
    probe_cancel_reset();
    scribble();
    /* the abandoned workers finish on their own copies (about 3 s; longer when loaded) */
    for (int i = 0; i < 1000 && g_hang_done < 5; i++) Sleep(10);
    CHECK(g_hang_done == 5);
}

static void test_facts_cancel(void) {
    srv_t v;
    tcpsrv_t t;
    HANDLE th, tt, ct;
    canceller_t c;
    diag_facts_t f;
    int r, bad = 0;
    double worst = 0;
    LONGLONG t0;

    th = srv_start(&v, M_SILENT);                     /* the clean resolver never answers */
    tt = tcp_start(&t, TCP_HOLD);                     /* HTTPS never completes */
    /* "localhost" is answered by Windows itself, without a network */
    t0 = qpc();
    r = probe_collect_facts(L"localhost", "127.0.0.1", v.port, NULL, 0, 400, &f);
    printf("  facts, no cancel (400 ms): %d, %.0f ms, https %d, clean %d\n", r, qms(t0, qpc()), f.https_ok, f.clean_n);
    CHECK(r == 0 && f.https_ok == 0 && f.clean_n == 0);

    probe_cancel();
    CHECK(probe_collect_facts(L"localhost", "127.0.0.1", v.port, NULL, 0, 4000, &f) == PROBE_CANCELLED);
    probe_cancel_reset();

    {
        race_t rc = { 0, 0, 0, 0.0 };
        for (int i = 0; i < 150; i++) {
            ct = cancel_after(&c, (LONG)(((i * 7919u) % 100u) * 1000u));
            r = probe_collect_facts(L"localhost", "127.0.0.1", v.port, NULL, 0, 4000, &f);
            {
                LONGLONG tr = qpc();
                cancel_join(ct);
                race_count(&rc, r, qms(c.at, tr));
            }
            probe_cancel_reset();
        }
        bad = rc.bad;
        worst = rc.worst;
        printf("  facts cancel race: 150 rounds, %d cancelled, %d ended by themselves, %d late, "
               "worst %.1f ms after the signal\n", rc.cancelled, rc.self_ended, bad, worst);
        CHECK(bad == 0 && rc.cancelled > 0 && worst < RACE_LATE_MS);
    }
    tcp_stop(&t, tt);
    srv_stop(&v, th);
    CHECK(live_requests_drain());
}

/* ------------------------- captive check and network kind ------------------------- */

/*
 * A loopback HTTP server for the captive-portal check: it reads one request
 * (up to the blank line) and answers according to its mode. It records the
 * request line and whether a Cookie or Authorization header was sent.
 */
enum { H_EXACT, H_REDIRECT, H_WRONG, H_LONG, H_NEWLINE, H_HOLD, H_OLD_DATE, H_BAD_DATE, H_HUGE_DATE,
       H_NO_DATE, H_404, H_DRIP };

typedef struct {
    SOCKET ls;
    unsigned short port;
    int mode;
    volatile LONG accepted, stop;
    volatile LONG idle;   /* passes that found no connection waiting (see srv_drained) */
    char req[1024];
    int got_cookie_or_auth;
} httpsrv_t;

static void http_date_now(char *out, size_t cap) {
    static const char *const D[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *const M[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    SYSTEMTIME t;
    GetSystemTime(&t);
    snprintf(out, cap, "%s, %02u %s %04u %02u:%02u:%02u GMT", D[t.wDayOfWeek], t.wDay, M[t.wMonth - 1], t.wYear,
             t.wHour, t.wMinute, t.wSecond);
}

static void http_answer(httpsrv_t *v, SOCKET c) {
    char resp[4096], date[64], big[1200];
    const char *body = "Microsoft Connect Test";
    int n = 0;
    http_date_now(date, sizeof(date));
    switch (v->mode) {
    case H_EXACT:
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Length: 22\r\n"
                     "Connection: close\r\n\r\n%s", date, body);
        break;
    case H_REDIRECT:
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 302 Found\r\nDate: %s\r\nLocation: http://portal.example/login\r\n"
                     "Content-Length: 0\r\nConnection: close\r\n\r\n", date);
        break;
    case H_WRONG:
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Length: 22\r\n"
                     "Connection: close\r\n\r\nMicrosoft Connect Tesx", date);
        break;
    case H_LONG:
        memset(big, 'x', sizeof(big));
        memcpy(big, body, 22);
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Length: %u\r\n"
                     "Connection: close\r\n\r\n%.*s", date, (unsigned)sizeof(big), (int)sizeof(big), big);
        break;
    case H_NEWLINE:
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Length: 23\r\n"
                     "Connection: close\r\n\r\n%s\n", date, body);
        break;
    case H_OLD_DATE:
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: Sun, 06 Nov 1994 08:49:37 GMT\r\n"
                     "Content-Length: 22\r\nConnection: close\r\n\r\n%s", body);
        break;
    case H_BAD_DATE:
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: Sun, 99 Foo 1994 8:9:7 \xc3\xbc\xff\r\n"
                     "Content-Length: 22\r\nConnection: close\r\n\r\n%s", body);
        break;
    case H_HUGE_DATE:
        memset(big, 'A', 1000);
        big[1000] = 0;
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\n"
                     "Content-Length: 22\r\nConnection: close\r\n\r\n%s", big, body);
        break;
    case H_NO_DATE:
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nContent-Length: 22\r\nConnection: close\r\n\r\n%s", body);
        break;
    case H_404:
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 404 Not Found\r\nDate: %s\r\nContent-Length: 22\r\n"
                     "Connection: close\r\n\r\n%s", date, body);
        break;
    case H_DRIP:      /* the right body, one byte per write */
        n = snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Length: 22\r\n"
                     "Connection: close\r\n\r\n", date);
        send(c, resp, n, 0);
        for (int i = 0; i < 22; i++) { send(c, body + i, 1, 0); Sleep(2); }
        return;
    default:
        return;
    }
    if (n > 0) send(c, resp, n, 0);
}

static DWORD WINAPI http_server(LPVOID p) {
    httpsrv_t *v = (httpsrv_t *)p;
    SOCKET held[256];
    int nheld = 0;
    while (!v->stop) {
        fd_set r;
        struct timeval tv = { 0, 20000 };
        SOCKET c;
        int got = 0;
        FD_ZERO(&r); FD_SET(v->ls, &r);
        if (select(0, &r, NULL, NULL, &tv) != 1) {
            InterlockedIncrement(&v->idle);
            continue;
        }
        c = accept(v->ls, NULL, NULL);
        if (c == INVALID_SOCKET) continue;
        InterlockedIncrement(&v->accepted);
        if (v->mode == H_HOLD) {                        /* never answered */
            if (nheld < 256) held[nheld++] = c; else closesocket(c);
            continue;
        }
        /* the request, up to the blank line (2 s at most) */
        for (int k = 0; k < 100 && got < (int)sizeof(v->req) - 1; k++) {
            fd_set rr;
            struct timeval t2 = { 0, 20000 };
            int n;
            FD_ZERO(&rr); FD_SET(c, &rr);
            if (select(0, &rr, NULL, NULL, &t2) != 1) continue;
            n = recv(c, v->req + got, (int)sizeof(v->req) - 1 - got, 0);
            if (n <= 0) break;
            got += n;
            v->req[got] = 0;
            if (strstr(v->req, "\r\n\r\n")) break;
        }
        v->req[got] = 0;
        for (char *q = v->req; *q; q++) *q = (char)tolower((unsigned char)*q);
        if (strstr(v->req, "\ncookie:") || strstr(v->req, "\nauthorization:") || strstr(v->req, "\nproxy-"))
            v->got_cookie_or_auth = 1;
        http_answer(v, c);
        shutdown(c, SD_SEND);
        Sleep(20);
        closesocket(c);
    }
    for (int i = 0; i < nheld; i++) closesocket(held[i]);
    return 0;
}

static HANDLE http_start(httpsrv_t *v, int mode) {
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
    return CreateThread(NULL, 0, http_server, v, 0, NULL);
}

static void http_stop(httpsrv_t *v, HANDLE th) {
    InterlockedExchange(&v->stop, 1);
    WaitForSingleObject(th, 5000);
    CloseHandle(th);
    closesocket(v->ls);
}

static void test_captive(void) {
    static const struct { int mode; int verdict; int status; int has_date; const char *what; } T[] = {
        { H_EXACT,     NK_CAPTIVE_OPEN,    200, 1, "200, exact body" },
        { H_DRIP,      NK_CAPTIVE_OPEN,    200, 1, "200, exact body one byte at a time" },
        { H_REDIRECT,  NK_CAPTIVE_PORTAL,  302, 1, "302 redirect (not followed)" },
        { H_WRONG,     NK_CAPTIVE_PORTAL,  200, 1, "200, other body" },
        { H_LONG,      NK_CAPTIVE_PORTAL,  200, 1, "200, body starts right but is long" },
        { H_NEWLINE,   NK_CAPTIVE_PORTAL,  200, 1, "200, body + newline (exact means exact)" },
        { H_404,       NK_CAPTIVE_PORTAL,  404, 1, "404 with the right body" },
        { H_OLD_DATE,  NK_CAPTIVE_OPEN,    200, 1, "1994 Date header" },
        { H_BAD_DATE,  NK_CAPTIVE_OPEN,    200, 0, "malformed Date header" },
        { H_HUGE_DATE, NK_CAPTIVE_OPEN,    200, 0, "1000-byte Date header" },
        { H_NO_DATE,   NK_CAPTIVE_OPEN,    200, 0, "no Date header" },
        { H_HOLD,      NK_CAPTIVE_UNKNOWN, 0,   0, "never answers (1500 ms)" },
    };
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        httpsrv_t v;
        HANDLE th = http_start(&v, T[i].mode);
        probe_captive_t c;
        LONGLONG t0 = qpc();
        /* H_HOLD: 1500 ms, room for the connect itself on a loaded machine
         * (`accepted == 1` below needs it) */
        int r = probe_captive(L"127.0.0.1", v.port, L"/connecttest.txt", T[i].mode == H_HOLD ? 1500 : 4000, &c);
        double took = qms(t0, qpc());
        CHECK(srv_drained(&v.idle));
        printf("  captive, %s: r %d verdict %d status %d date %d, %.0f ms\n", T[i].what, r, c.verdict, c.status,
               c.has_date, took);
        CHECK(r == 0 && c.verdict == T[i].verdict && c.status == T[i].status && c.has_date == T[i].has_date);
        CHECK(v.accepted == 1);                          /* one connection, the redirect is not followed */
        CHECK(v.got_cookie_or_auth == 0);
        if (T[i].mode != H_HOLD) CHECK(strncmp(v.req, "get /connecttest.txt http/1.1", 29) == 0);
        if (T[i].mode == H_EXACT) {
            long long d = c.server_unix - c.local_unix;
            CHECK(d > -120 && d < 120);
        }
        if (T[i].mode == H_OLD_DATE) CHECK(c.server_unix == 784111777LL);
        if (T[i].mode == H_HOLD) CHECK(took >= 1400 && took < 2900);
        http_stop(&v, th);
    }
    /* nothing listens: refused, no answer */
    {
        httpsrv_t v;
        HANDLE th = http_start(&v, H_EXACT);
        unsigned short port = v.port;
        probe_captive_t c;
        int r;
        http_stop(&v, th);
        r = probe_captive(L"127.0.0.1", port, L"/connecttest.txt", 3000, &c);
        CHECK(r == 0 && c.verdict == NK_CAPTIVE_UNKNOWN && c.status == 0);
    }
    /* cancel: already set, and while waiting for a server that never answers */
    {
        httpsrv_t v;
        HANDLE th = http_start(&v, H_HOLD), ct;
        canceller_t cc;
        probe_captive_t c;
        LONGLONG t0;
        int r;
        probe_cancel();
        CHECK(probe_captive(L"127.0.0.1", v.port, L"/connecttest.txt", 3000, &c) == PROBE_CANCELLED);
        probe_cancel_reset();
        ct = cancel_after(&cc, 200000);
        t0 = qpc();
        r = probe_captive(L"127.0.0.1", v.port, L"/connecttest.txt", 5000, &c);
        {
            double after = qms(cc.at, qpc());
            cancel_join(ct);
            printf("  captive cancelled after %.0f ms: returned %.1f ms after the signal\n", qms(t0, cc.at), after);
            CHECK(r == PROBE_CANCELLED && after < RACE_LATE_MS);
        }
        probe_cancel_reset();
        {
            race_t rc = { 0, 0, 0, 0.0 };
            for (int i = 0; i < 200; i++) {
                ct = cancel_after(&cc, (LONG)((i * 7919u) % 20000u));
                r = probe_captive(L"127.0.0.1", v.port, L"/connecttest.txt", 5000, &c);
                {
                    LONGLONG tr = qpc();
                    cancel_join(ct);
                    race_count(&rc, r, qms(cc.at, tr));
                }
                probe_cancel_reset();
            }
            printf("  captive cancel race: 200 rounds, %d cancelled, %d ended by themselves, %d late, "
                   "worst %.1f ms after the signal\n", rc.cancelled, rc.self_ended, rc.bad, rc.worst);
            CHECK(rc.bad == 0 && rc.cancelled > 0 && rc.worst < RACE_LATE_MS);
        }
        http_stop(&v, th);
    }
    CHECK(live_requests_drain());
}

/* the whole collector against loopback fakes: captive server + control
 * "sites" on a TCP server that resets or never answers (no TLS: the
 * certificate paths need real servers, see tests/probe_test.c) */
static void test_netkind_collect(void) {
    const wchar_t *ctl[6] = { L"127.0.0.1", L"127.0.0.1", L"127.0.0.1", L"127.0.0.1", L"127.0.0.1", L"127.0.0.1" };
    httpsrv_t hv;
    tcpsrv_t tv;
    HANDLE hth, tth;
    netkind_facts_t f;
    LONGLONG t0;
    int r;

    /* control sites reset, captive answers exactly: 1 + 4 connections even
     * for 6 control sites asked (clamped), no second attempt after a reset */
    hth = http_start(&hv, H_EXACT);
    tth = tcp_start(&tv, TCP_RESET);
    probe_test_captive_target(L"127.0.0.1", hv.port, L"/connecttest.txt");
    t0 = qpc();
    r = probe_collect_netkind(ctl, 6, NULL, 0, 4000, &f);
    CHECK(srv_drained(&hv.idle) && srv_drained(&tv.idle));
    printf("  netkind, resets: r %d -> %s, captive %d clock %d nctl %d, %ld+%ld connections, %.0f ms\n", r,
           netkind_code(netkind_classify(&f)), f.captive, f.clock, f.nctl, (long)hv.accepted, (long)tv.accepted,
           qms(t0, qpc()));
    CHECK(r == 0 && f.nctl == NETKIND_MAX_CTL && f.captive == NK_CAPTIVE_OPEN && f.clock == NK_CLOCK_OK);
    CHECK(hv.accepted == 1 && tv.accepted == NETKIND_MAX_CTL);       /* at most 5 connections */
    for (int i = 0; i < f.nctl; i++) {
        CHECK(f.ctl[i].https == DIAG_HTTPS_RESET || f.ctl[i].https == DIAG_HTTPS_OTHER);
        CHECK(f.ctl[i].root == NK_ROOT_NONE && f.ctl[i].cert_flags == 0);
    }
    CHECK(netkind_classify(&f) == NET_UNKNOWN);       /* all reset, no proxy: never "managed" */
    tcp_stop(&tv, tth);
    http_stop(&hv, hth);

    /* captive portal redirect + control sites that never answer: one
     * deadline. 2000 ms, not 800: the fake portal must get the CPU to answer
     * within the round (with 800 it did not once on a heavily loaded machine:
     * captive "unknown"); the bound still tells one deadline from two. */
    hth = http_start(&hv, H_REDIRECT);
    tth = tcp_start(&tv, TCP_HOLD);
    probe_test_captive_target(L"127.0.0.1", hv.port, L"/connecttest.txt");
    t0 = qpc();
    r = probe_collect_netkind(ctl, 2, NULL, 0, 2000, &f);
    {
        double took = qms(t0, qpc());
        printf("  netkind, portal + silent sites (2000 ms): r %d -> %s, %.0f ms\n", r,
               netkind_code(netkind_classify(&f)), took);
        CHECK(r == 0 && f.captive == NK_CAPTIVE_PORTAL && netkind_classify(&f) == NET_CAPTIVE);
        CHECK(f.ctl[0].https == DIAG_HTTPS_TIMEOUT && f.ctl[1].https == DIAG_HTTPS_TIMEOUT);
        CHECK(took >= 1900 && took < 3900);
    }
    http_stop(&hv, hth);

    /* the clock: a 1994 Date header on an otherwise open check */
    hth = http_start(&hv, H_OLD_DATE);
    probe_test_captive_target(L"127.0.0.1", hv.port, L"/connecttest.txt");
    r = probe_collect_netkind(ctl, 0, NULL, 0, 2000, &f);
    CHECK(r == 0 && f.captive == NK_CAPTIVE_OPEN && f.clock == NK_CLOCK_OFF && f.nctl == 0);
    http_stop(&hv, hth);

    /* cancellation: set before, and racing with every phase */
    hth = http_start(&hv, H_HOLD);
    probe_test_captive_target(L"127.0.0.1", hv.port, L"/connecttest.txt");
    probe_cancel();
    CHECK(probe_collect_netkind(ctl, 2, NULL, 0, 4000, &f) == PROBE_CANCELLED && f.nctl == 0);
    probe_cancel_reset();
    {
        race_t rc = { 0, 0, 0, 0.0 };
        canceller_t cc;
        HANDLE ct;
        for (int i = 0; i < 150; i++) {
            ct = cancel_after(&cc, (LONG)(((i * 7919u) % 60u) * 1000u));
            r = probe_collect_netkind(ctl, 1 + i % 4, NULL, 0, 4000, &f);
            {
                LONGLONG tr = qpc();
                cancel_join(ct);
                race_count(&rc, r, qms(cc.at, tr));
            }
            if (r == PROBE_CANCELLED) CHECK(f.nctl == 0 && f.captive == 0);
            probe_cancel_reset();
        }
        printf("  netkind cancel race: 150 rounds, %d cancelled, %d ended by themselves, %d late, "
               "worst %.1f ms after the signal\n", rc.cancelled, rc.self_ended, rc.bad, rc.worst);
        CHECK(rc.bad == 0 && rc.cancelled > 0 && rc.worst < RACE_LATE_MS);
    }
    tcp_stop(&tv, tth);
    http_stop(&hv, hth);
    probe_test_captive_target(NULL, 0, NULL);
    CHECK(live_requests_drain());
}

/* 3.1.0: the network kind's DNS queries end with its deadline. A stand-in
 * resolver (probe_test_sysdns): mode 0 holds every query until g_nkdns_gate
 * is set, 1 answers a block page at once, 2 refuses TCP and answers a block
 * page over UDP, 3 answers a block page after 1200 ms. */
static HANDLE g_nkdns_gate;
static volatile LONG g_nkdns_mode, g_nkdns_calls, g_nkdns_done, g_nkdns_tcp;

static int nkdns_fake(const char *name, unsigned long flags, unsigned long *ips, int max) {
    int r = -1;
    (void)name;
    InterlockedIncrement(&g_nkdns_calls);
    if (flags & 0x2u) InterlockedIncrement(&g_nkdns_tcp);           /* DNS_QUERY_USE_TCP_ONLY */
    if (g_nkdns_mode == 0) {
        WaitForSingleObject(g_nkdns_gate, 30000);
    } else if (!(g_nkdns_mode == 2 && (flags & 0x2u))) {              /* mode 2: UDP answers */
        if (g_nkdns_mode == 3) Sleep(1200);
        if (max > 0) { inet_pton(AF_INET, "195.175.254.2", &ips[0]); r = 1; }
    }
    InterlockedIncrement(&g_nkdns_done);
    return r;
}

static int nkdns_drained(void) {
    for (int i = 0; i < 500 && g_nkdns_done != g_nkdns_calls; i++) Sleep(10);
    return g_nkdns_done == g_nkdns_calls;
}

static void test_netkind_dns_deadline(void) {
    const wchar_t *ctl[3] = { L"a.example", L"b.example", L"c.example" };
    static const char blk[1][16] = { "195.175.254.2" };
    httpsrv_t hv;
    tcpsrv_t tv;
    HANDLE hth, tth;
    netkind_facts_t f;
    LONGLONG t0;
    double took;
    int r;

    g_nkdns_gate = CreateEventW(NULL, TRUE, FALSE, NULL);
    hth = http_start(&hv, H_EXACT);
    tth = tcp_start(&tv, TCP_RESET);
    probe_test_captive_target(L"127.0.0.1", hv.port, L"/connecttest.txt");
    probe_test_sysdns(nkdns_fake);

    /* a resolver that never answers: the run ends at its deadline, no
     * answer counts (fail open), every query was started at once */
    g_nkdns_mode = 0; g_nkdns_calls = g_nkdns_done = g_nkdns_tcp = 0;
    t0 = qpc();
    r = probe_collect_netkind(ctl, 3, blk, 1, 1500, &f);
    took = qms(t0, qpc());
    printf("  netkind, silent resolver (1500 ms): r %d, %ld queries, %.0f ms\n", r, (long)g_nkdns_calls, took);
    CHECK(r == 0 && f.nctl == 3 && took >= 1400 && took < 2500);
    CHECK(g_nkdns_calls == 3 && g_nkdns_tcp == 3);                  /* TCP first, no UDP after a time-out */
    for (int i = 0; i < 3; i++) CHECK(f.ctl[i].dns_poison == 0);
    SetEvent(g_nkdns_gate);                                         /* the abandoned queries end on their own */
    CHECK(nkdns_drained());
    ResetEvent(g_nkdns_gate);

    /* answers in time are used: a block page at once */
    g_nkdns_mode = 1; g_nkdns_calls = g_nkdns_done = g_nkdns_tcp = 0;
    r = probe_collect_netkind(ctl, 3, blk, 1, 1500, &f);
    CHECK(r == 0 && g_nkdns_calls == 3);
    for (int i = 0; i < 3; i++) CHECK(f.ctl[i].dns_poison == 1);
    CHECK(nkdns_drained());

    /* TCP refused: the UDP query of each name, still within the deadline */
    g_nkdns_mode = 2; g_nkdns_calls = g_nkdns_done = g_nkdns_tcp = 0;
    r = probe_collect_netkind(ctl, 3, blk, 1, 1500, &f);
    CHECK(r == 0 && g_nkdns_calls == 6 && g_nkdns_tcp == 3);
    for (int i = 0; i < 3; i++) CHECK(f.ctl[i].dns_poison == 1);
    CHECK(nkdns_drained());

    /* three slow answers (1200 ms each) in a 2500 ms run: in parallel, all
     * in time (one after another would take 3600 ms) */
    g_nkdns_mode = 3; g_nkdns_calls = g_nkdns_done = g_nkdns_tcp = 0;
    t0 = qpc();
    r = probe_collect_netkind(ctl, 3, blk, 1, 2500, &f);
    took = qms(t0, qpc());
    printf("  netkind, three 1200 ms answers (2500 ms): r %d, %.0f ms\n", r, took);
    CHECK(r == 0 && took < 3400);
    for (int i = 0; i < 3; i++) CHECK(f.ctl[i].dns_poison == 1);
    CHECK(nkdns_drained());

    /* cancelled while the resolver holds: ends at once */
    g_nkdns_mode = 0; g_nkdns_calls = g_nkdns_done = g_nkdns_tcp = 0;
    {
        canceller_t cc;
        HANDLE ct = cancel_after(&cc, 200000);
        t0 = qpc();
        r = probe_collect_netkind(ctl, 3, blk, 1, 4000, &f);
        took = qms(t0, qpc());
        cancel_join(ct);
        printf("  netkind, cancelled at 200 ms with the resolver silent: r %d, %.0f ms\n", r, took);
        CHECK(r == PROBE_CANCELLED && f.nctl == 0 && took < 1500);
    }
    probe_cancel_reset();
    SetEvent(g_nkdns_gate);
    CHECK(nkdns_drained());

    probe_test_sysdns(NULL);
    probe_test_captive_target(NULL, 0, NULL);
    tcp_stop(&tv, tth);
    http_stop(&hv, hth);
    CloseHandle(g_nkdns_gate);
    CHECK(live_requests_drain());
}

/* site facts now say how the HTTPS request failed */
static void test_facts_reason(void) {
    srv_t v;
    tcpsrv_t t;
    HANDLE th, tt;
    diag_facts_t f;
    int r;
    /* the clean resolver stays silent: no address outside this machine is
     * ever tried (127.0.0.1 itself is a bogon, never a TCP target; the
     * verdict is therefore dns_poison - only the reason is checked here) */
    th = srv_start(&v, M_SILENT);
    tt = tcp_start(&t, TCP_RESET);
    r = probe_collect_facts(L"127.0.0.1", "127.0.0.1", v.port, NULL, 0, 1000, &f);
    printf("  facts, reset: r %d https %d fail %s cert 0x%x -> %s\n", r, f.https_ok,
           diag_https_code((diag_https_t)f.https_fail), f.cert_flags, diag_code(diag_classify(&f)));
    CHECK(r == 0 && !f.https_ok && f.https_fail != DIAG_HTTPS_OK && f.https_fail != DIAG_HTTPS_CERT);
    CHECK(f.https_fail == DIAG_HTTPS_RESET && f.cert_flags == 0 && f.tcp_tried == 0);
    tcp_stop(&t, tt);
    tt = tcp_start(&t, TCP_HOLD);
    r = probe_collect_facts(L"127.0.0.1", "127.0.0.1", v.port, NULL, 0, 600, &f);
    CHECK(r == 0 && !f.https_ok && f.https_fail == DIAG_HTTPS_TIMEOUT);
    tcp_stop(&t, tt);
    srv_stop(&v, th);
    CHECK(live_requests_drain());
}

int main(void) {
    WSADATA w;
    if (!sysdll_init()) { printf("sysdll_init failed\n"); return 2; }
    WSAStartup(MAKEWORD(2, 2), &w);
    test_retry_rule();
    test_https_deadline();
    test_https_cancel();
    test_cancel_latch();
    test_dns_cancel();
    test_learn_cancel();
    test_facts_cancel();
    test_facts_reason();
    test_captive();
    test_netkind_collect();
    test_netkind_dns_deadline();
    test_dns();
    test_ids();
    test_learn();
    test_names();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
