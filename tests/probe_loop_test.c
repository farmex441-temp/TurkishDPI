/* MSVC: /Isrc/app /Isrc/engine tests/probe_loop_test.c src/app/probe.c src/app/dnswire.c src/app/sysdll.c src/app/diag.c */
/*
 * TurkishDPI: the I/O half of src/app/probe.c, without admin and without
 * leaving the machine: a fake DNS server on 127.0.0.1 (late answers, a second
 * attempt, answers from the wrong port, forged, junk and oversized answers),
 * fake resolvers for the block-page learning (all queries at once, one
 * deadline, workers that outlive the call) and typed host names with Turkish
 * letters, including every input length around the limits.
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

static int recv_q(SOCKET s, unsigned char *q, struct sockaddr_in *from) {
    int fl = (int)sizeof(*from), tmo = 50;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tmo, sizeof(tmo));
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
    while (!v->stop && GetTickCount() - t_start < 15000) {
        unsigned short id;
        LONG k;
        n = recv_q(v->s, q, &from);
        if (n < 12) continue;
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

    ms = run(M_NORMAL, &v, a, &n, 1000, &took);
    printf("  normal: %d ms, %d addr(s)\n", ms, n);
    CHECK(ms >= 1 && ms < 800 && n == 1);
    CHECK(n == 1 && ((unsigned char *)&a[0])[0] == 93 && ((unsigned char *)&a[0])[3] == 34);

    /* the answer to attempt 1 arrives after attempt 2 was sent: it is timed
     * from attempt 1 (about the timeout), not from attempt 2 (a few ms) */
    ms = run(M_LATE, &v, a, &n, 400, &took);
    printf("  late answer to attempt 1: %d ms (queries %ld, ids %04x %04x)\n", ms, (long)v.nq, v.ids[0], v.ids[1]);
    CHECK(v.nq == 2);
    CHECK(v.ids[0] != v.ids[1]);              /* one id per attempt */
    CHECK(ms >= 300);

    /* attempt 1 lost, attempt 2 answered: timed from attempt 2 */
    ms = run(M_DROP_FIRST, &v, a, &n, 400, &took);
    printf("  first lost: %d ms (ids %04x %04x)\n", ms, v.ids[0], v.ids[1]);
    CHECK(v.nq == 2 && v.ids[0] != v.ids[1]);
    CHECK(ms >= 1 && ms < 380);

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
    ms = run(M_JUNK_FIRST, &v, a, &n, 1000, &took);
    CHECK(ms >= 1 && n == 1);

    /* a late error reply to attempt 1 must not end attempt 2 (it is the answer to a
     * query whose time is over; attempt 2 waits for its own answer) */
    ms = run(M_ERR_LATE, &v, a, &n, 400, &took);
    printf("  late NXDOMAIN to attempt 1, then the answer to 2: %d ms\n", ms);
    CHECK(v.nq == 2 && ms >= 1 && n == 1);

    /* a datagram larger than the buffer is junk, not the end of the attempt:
     * no second query, the real answer that follows is used */
    ms = run(M_BIG_FIRST, &v, a, &n, 1500, &took);
    printf("  oversized datagram first: %d ms (queries %ld)\n", ms, (long)v.nq);
    CHECK(ms >= 1 && n == 1 && v.nq == 1);

    /* no answer: both attempts used, about 2 x timeout */
    ms = run(M_SILENT, &v, a, &n, 300, &took);
    printf("  silence: %d, took %lu ms\n", ms, took);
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
    for (int i = 0; i < 600; i++)
        if (probe_dns_ms("127.0.0.1", v.port, "example.com", 1000, NULL, NULL) < 0) distinct = 0;
    srv_stop(&v, th);
    CHECK(distinct && v.nq == 600);
    for (int i = 0; i < 600; i++) ids[i] = v.ids[i];
    for (int i = 1; i < 600; i++) CHECK(ids[i] != ids[i - 1]);
    qsort(ids, 600, sizeof(ids[0]), cmp_us);
    for (int i = 1; i < 600; i++) distinct &= ids[i] != ids[i - 1];
    CHECK(distinct);                                   /* a counter, not luck: all 600 differ */
    probe_test_id_source(0);
    th = srv_start(&v, M_NORMAL);
    for (int i = 0; i < 50; i++) probe_dns_ms("127.0.0.1", v.port, "example.com", 1000, NULL, NULL);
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

static int fake_sys(const char *name, unsigned long *ips, int max) {
    int i = idx_of(name);
    (void)max;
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

    /* one at a time this takes 5 x (SYS + CLEAN) = 1500 ms, all at once about 300 */
    t0 = GetTickCount();
    n = probe_learn_block_ips_ex(&r, "9.9.9.9", 5353, names, 5, 8000, out, 8);
    took = GetTickCount() - t0;
    printf("  learn, all at once: %d address, %lu ms (one after the other: %d)\n", n, took, 5 * (SYS_MS + CLEAN_MS));
    CHECK(n == 1 && !strcmp(out[0], "195.175.254.2"));
    CHECK(took < 1200);
    CHECK(!g_bad_clean);

    /* one resolver query hangs (4 s): the deadline ends the wait, the others count */
    g_fake.hang = 2;
    t0 = GetTickCount();
    n = probe_learn_block_ips_ex(&r, "9.9.9.9", 5353, names, 5, 1200, out, 8);
    took = GetTickCount() - t0;
    printf("  learn, one hangs (deadline 1200): %d address, %lu ms\n", n, took);
    CHECK(n == 1 && !strcmp(out[0], "195.175.254.2"));      /* still two sites carry it */
    CHECK(took >= 1000 && took < 3500);                      /* the deadline, not the 4 s hang */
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
    Sleep(2500);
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

int main(void) {
    WSADATA w;
    if (!sysdll_init()) { printf("sysdll_init failed\n"); return 2; }
    WSAStartup(MAKEWORD(2, 2), &w);
    test_dns();
    test_ids();
    test_learn();
    test_names();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
