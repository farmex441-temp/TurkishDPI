/* MSVC: /Isrc/app /Isrc/engine tests/probe_loop_test.c src/app/probe.c src/app/dnswire.c src/app/sysdll.c src/app/diag.c */
/*
 * TurkishDPI: the I/O half of src/app/probe.c, without admin and without
 * leaving the machine: a fake DNS server on 127.0.0.1 (late answers, a second
 * attempt, answers from the wrong port, forged and junk answers), fake
 * resolvers for the block-page learning (all queries at once, one deadline)
 * and typed host names with Turkish letters.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "probe.h"
#include "sysdll.h"

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ------------------------- fake DNS server ------------------------- */

enum { M_NORMAL, M_LATE, M_DROP_FIRST, M_OTHER_PORT, M_FORGED, M_OTHER_NAME, M_OTHER_ID, M_JUNK_FIRST,
       M_TOO_LATE, M_NXDOMAIN_LATE_REAL };

typedef struct {
    int mode;
    SOCKET s, other;
    unsigned short port;
    unsigned short ids[4];
    int nq;
    volatile LONG ready;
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

static int recv_q(SOCKET s, unsigned char *q, struct sockaddr_in *from, int timeout_ms) {
    int fl = (int)sizeof(*from), n;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout_ms, sizeof(timeout_ms));
    n = recvfrom(s, (char *)q, 512, 0, (struct sockaddr *)from, &fl);
    return n;
}

static DWORD WINAPI server(LPVOID p) {
    srv_t *v = (srv_t *)p;
    static const unsigned char real[4] = { 93, 184, 216, 34 };
    static const unsigned char bad[4] = { 10, 0, 0, 1 };
    unsigned char q[512], r[600], q1[512];
    struct sockaddr_in from, from1;
    int n, q1len = 0;
    InterlockedExchange(&v->ready, 1);
    for (;;) {
        n = recv_q(v->s, q, &from, 2500);
        if (n < 12) break;
        if (v->nq < 4) v->ids[v->nq] = (unsigned short)((q[0] << 8) | q[1]);
        v->nq++;
        switch (v->mode) {
        case M_NORMAL:
            n = make_reply(q, n, real, (unsigned short)((q[0] << 8) | q[1]), 0, r);
            sendto(v->s, (char *)r, n, 0, (struct sockaddr *)&from, sizeof(from));
            break;
        case M_LATE:                       /* answer to query 1, sent only after query 2 */
            if (v->nq == 1) { memcpy(q1, q, (size_t)n); q1len = n; from1 = from; }
            else {
                int rn = make_reply(q1, q1len, real, v->ids[0], 0, r);
                sendto(v->s, (char *)r, rn, 0, (struct sockaddr *)&from1, sizeof(from1));
                return 0;
            }
            break;
        case M_DROP_FIRST:
            if (v->nq >= 2) {
                n = make_reply(q, n, real, (unsigned short)((q[0] << 8) | q[1]), 0, r);
                sendto(v->s, (char *)r, n, 0, (struct sockaddr *)&from, sizeof(from));
                return 0;
            }
            break;
        case M_OTHER_PORT:                 /* right id, wrong source port */
            n = make_reply(q, n, real, (unsigned short)((q[0] << 8) | q[1]), 0, r);
            sendto(v->other, (char *)r, n, 0, (struct sockaddr *)&from, sizeof(from));
            break;
        case M_FORGED:
            n = make_reply(q, n, bad, (unsigned short)((q[0] << 8) | q[1]), 0, r);
            sendto(v->s, (char *)r, n, 0, (struct sockaddr *)&from, sizeof(from));
            break;
        case M_OTHER_NAME:
            q[13] ^= 1;                     /* first letter of the question name */
            n = make_reply(q, n, real, (unsigned short)((q[0] << 8) | q[1]), 0, r);
            sendto(v->s, (char *)r, n, 0, (struct sockaddr *)&from, sizeof(from));
            break;
        case M_OTHER_ID:
            n = make_reply(q, n, real, (unsigned short)(((q[0] << 8) | q[1]) ^ 1), 0, r);
            sendto(v->s, (char *)r, n, 0, (struct sockaddr *)&from, sizeof(from));
            break;
        case M_JUNK_FIRST: {               /* garbage, a wrong-id answer, then the real one */
            unsigned char junk[3] = { 1, 2, 3 };
            int rn;
            sendto(v->s, (char *)junk, 3, 0, (struct sockaddr *)&from, sizeof(from));
            rn = make_reply(q, n, real, (unsigned short)(((q[0] << 8) | q[1]) ^ 0x100), 0, r);
            sendto(v->s, (char *)r, rn, 0, (struct sockaddr *)&from, sizeof(from));
            Sleep(30);
            rn = make_reply(q, n, real, (unsigned short)((q[0] << 8) | q[1]), 0, r);
            sendto(v->s, (char *)r, rn, 0, (struct sockaddr *)&from, sizeof(from));
            break;
        }
        case M_TOO_LATE:                   /* nothing before both attempts are over */
            break;
        case M_NXDOMAIN_LATE_REAL:         /* the reply is an error: the attempt ends at once */
            n = make_reply(q, n, real, (unsigned short)((q[0] << 8) | q[1]), 3, r);
            sendto(v->s, (char *)r, n, 0, (struct sockaddr *)&from, sizeof(from));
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

/* Runs probe_dns_ms against a fake server in the given mode. */
static int run(int mode, srv_t *v, unsigned long *addrs, int *naddrs, DWORD tmo, DWORD *took) {
    HANDLE th;
    int ms;
    DWORD t0;
    unsigned short p2;
    memset(v, 0, sizeof(*v));
    v->mode = mode;
    v->s = udp_bind(&v->port);
    v->other = udp_bind(&p2);
    th = CreateThread(NULL, 0, server, v, 0, NULL);
    while (!v->ready) Sleep(1);
    t0 = GetTickCount();
    ms = probe_dns_ms("127.0.0.1", v->port, "Example.com", tmo, addrs, naddrs);
    *took = GetTickCount() - t0;
    WaitForSingleObject(th, 4000);
    CloseHandle(th);
    closesocket(v->s);
    closesocket(v->other);
    return ms;
}

static void test_dns(void) {
    srv_t v;
    unsigned long a[16];
    int n = -1, ms;
    DWORD took;

    ms = run(M_NORMAL, &v, a, &n, 300, &took);
    printf("  normal: %d ms, %d addr(s)\n", ms, n);
    CHECK(ms >= 1 && ms < 250 && n == 1);
    CHECK(n == 1 && ((unsigned char *)&a[0])[0] == 93 && ((unsigned char *)&a[0])[3] == 34);

    /* the answer to attempt 1 arrives after attempt 2 was sent: it is timed
     * from attempt 1 (about the timeout), not from attempt 2 (a few ms) */
    ms = run(M_LATE, &v, a, &n, 300, &took);
    printf("  late answer to attempt 1: %d ms (queries %d, ids %04x %04x)\n", ms, v.nq, v.ids[0], v.ids[1]);
    CHECK(v.nq == 2);
    CHECK(v.ids[0] != v.ids[1]);              /* one id per attempt */
    CHECK(ms >= 250);

    /* attempt 1 lost, attempt 2 answered: timed from attempt 2 */
    ms = run(M_DROP_FIRST, &v, a, &n, 300, &took);
    printf("  first lost: %d ms (ids %04x %04x)\n", ms, v.ids[0], v.ids[1]);
    CHECK(v.nq == 2 && v.ids[0] != v.ids[1]);
    CHECK(ms >= 1 && ms < 250);

    /* an answer from another port than the one asked is not an answer */
    ms = run(M_OTHER_PORT, &v, a, &n, 300, &took);
    printf("  answer from another port: %d ms, took %lu\n", ms, took);
    CHECK(ms == -1 && n == 0);

    /* forged address, other question, other id: no result */
    ms = run(M_FORGED, &v, a, &n, 300, &took);
    CHECK(ms == -1 && n == 0 && took < 400);               /* a real reply ends the attempt at once */
    ms = run(M_NXDOMAIN_LATE_REAL, &v, a, &n, 300, &took);
    CHECK(ms == -1 && took < 400);
    ms = run(M_OTHER_NAME, &v, a, &n, 300, &took);
    CHECK(ms == -1 && n == 0);
    ms = run(M_OTHER_ID, &v, a, &n, 300, &took);
    CHECK(ms == -1 && n == 0);

    /* junk and wrong ids first, then the real answer in the same attempt */
    ms = run(M_JUNK_FIRST, &v, a, &n, 300, &took);
    printf("  junk first: %d ms\n", ms);
    CHECK(ms >= 1 && n == 1);

    /* no answer: both attempts used, about 2 x timeout */
    ms = run(M_TOO_LATE, &v, a, &n, 200, &took);
    printf("  silence: %d, took %lu ms\n", ms, took);
    CHECK(ms == -1 && v.nq == 2 && took >= 380 && took < 1200);

    /* bad server address / name */
    CHECK(probe_dns_ms("not an address", 53, "example.com", 100, NULL, NULL) == -1);
    CHECK(probe_dns_ms("127.0.0.1", 9, "bad name.com", 100, NULL, NULL) == -1);
}

/* ------------------------- block-page learning ------------------------- */

typedef struct { const char *name[5]; unsigned long isp[5][2]; int nisp[5]; unsigned long clean[5]; int slow; } fake_t;

static unsigned long ipn(int a, int b, int c, int d) {
    unsigned char x[4] = { (unsigned char)a, (unsigned char)b, (unsigned char)c, (unsigned char)d };
    unsigned long v = 0;
    memcpy(&v, x, 4);
    return v;
}

static fake_t g_fake;

static int idx_of(const char *name) {
    for (int i = 0; i < 5; i++) if (!strcmp(g_fake.name[i], name)) return i;
    return -1;
}

static int fake_sys(void *ctx, const char *name, unsigned long *ips, int max) {
    int i = idx_of(name);
    (void)ctx; (void)max;
    Sleep(400);
    if (i == g_fake.slow) Sleep(3000);
    if (i < 0) return -1;
    for (int k = 0; k < g_fake.nisp[i]; k++) ips[k] = g_fake.isp[i][k];
    return g_fake.nisp[i];
}

static int fake_clean(void *ctx, const char *name, unsigned long *ips, int max) {
    int i = idx_of(name);
    (void)ctx; (void)max;
    Sleep(400);
    if (i < 0) return -1;
    ips[0] = g_fake.clean[i];
    return 1;
}

static void test_learn(void) {
    static const char *const names[5] = { "a.example", "b.example", "c.example", "d.example", "e.example" };
    probe_resolvers_t r;
    char out[8][16];
    DWORD t0;
    int n;

    for (int i = 0; i < 5; i++) {
        g_fake.name[i] = names[i];
        g_fake.nisp[i] = 1;
        g_fake.isp[i][0] = i < 3 ? ipn(195, 175, 254, 2) : ipn(20 + i, 1, 1, 1);
        g_fake.clean[i] = ipn(9, 9, 9, i + 1);
    }
    g_fake.clean[3] = g_fake.isp[3][0];             /* genuine: the clean resolver agrees */
    g_fake.slow = -1;
    r.system_a = fake_sys; r.system_ctx = NULL; r.clean_a = fake_clean; r.clean_ctx = NULL;

    /* one at a time this takes 5 x (400 + 400) = 4000 ms */
    t0 = GetTickCount();
    n = probe_learn_block_ips_ex(&r, names, 5, 6000, out, 8);
    printf("  learn, all at once: %d address, %lu ms\n", n, GetTickCount() - t0);
    CHECK(n == 1 && !strcmp(out[0], "195.175.254.2"));
    CHECK(GetTickCount() - t0 < 1500);

    /* one resolver query hangs: the deadline ends the wait, the others count */
    g_fake.slow = 2;
    t0 = GetTickCount();
    n = probe_learn_block_ips_ex(&r, names, 5, 1200, out, 8);
    printf("  learn, one hangs (deadline 1200): %d address, %lu ms\n", n, GetTickCount() - t0);
    CHECK(n == 1 && !strcmp(out[0], "195.175.254.2"));      /* still two sites carry it */
    CHECK(GetTickCount() - t0 < 2200);
    g_fake.slow = 0;
    n = probe_learn_block_ips_ex(&r, names, 5, 1200, out, 8);
    CHECK(n == 1);
    g_fake.slow = 1;                                         /* now only site 0 and 2 are left... */
    g_fake.nisp[0] = 0;                                      /* ...and 0 has nothing: one site is no block page */
    n = probe_learn_block_ips_ex(&r, names, 5, 1200, out, 8);
    CHECK(n == 0);
    Sleep(3200);                                             /* let the abandoned workers finish (frees their jobs) */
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
    /* invalid */
    norm(L"", NULL);
    norm(L"   ", NULL);
    norm(L"localhost", NULL);
    norm(L"1.2.3.4", NULL);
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
        for (int i = 0; i < 300; i++) big[i] = L'\u00e7';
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
}

int main(void) {
    WSADATA w;
    if (!sysdll_init()) { printf("sysdll_init failed\n"); return 2; }
    WSAStartup(MAKEWORD(2, 2), &w);
    test_dns();
    test_learn();
    test_names();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
