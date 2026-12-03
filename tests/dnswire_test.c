/* MSVC: /Isrc/app tests/dnswire_test.c src/app/dnswire.c */
/*
 * TurkishDPI: DNS bytes from the network and typed host names (src/app/dnswire.c).
 * Pure C: builds on Linux with -fsanitize=address,undefined.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "dnswire.h"

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- a tiny response builder ---- */

typedef struct { unsigned char b[1500]; int n; } msg_t;

static void put8(msg_t *m, int v) { m->b[m->n++] = (unsigned char)v; }
static void put16(msg_t *m, int v) { put8(m, v >> 8); put8(m, v); }

static void put_name(msg_t *m, const char *name) {
    while (*name) {
        const char *dot = strchr(name, '.');
        int l = dot ? (int)(dot - name) : (int)strlen(name);
        put8(m, l);
        memcpy(m->b + m->n, name, (size_t)l);
        m->n += l;
        name += l;
        if (*name == '.') name++;
    }
    put8(m, 0);
}

static void header(msg_t *m, int id, int flags, int qd, int an) {
    m->n = 0;
    put16(m, id); put16(m, flags); put16(m, qd); put16(m, an); put16(m, 0); put16(m, 0);
}

static void rr_a(msg_t *m, const unsigned char ip[4]) {
    put16(m, 0xC00C); put16(m, 1); put16(m, 1); put16(m, 0); put16(m, 60); put16(m, 4);
    memcpy(m->b + m->n, ip, 4);
    m->n += 4;
}

static msg_t good(int an) {
    msg_t m;
    static const unsigned char ips[3][4] = { { 93, 184, 216, 34 }, { 104, 18, 2, 3 }, { 8, 8, 8, 8 } };
    memset(&m, 0, sizeof(m));
    header(&m, 0x1234, 0x8180, 1, an);
    put_name(&m, "Example.com"); put16(&m, 1); put16(&m, 1);
    for (int i = 0; i < an; i++) rr_a(&m, ips[i % 3]);
    return m;
}

static dnsw_status_t check(const msg_t *m, int len, int id, const char *q) {
    uint32_t a[16];
    int n;
    return dnsw_check_answer(m->b, len, (unsigned short)id, q, a, 16, &n);
}

static void test_good(void) {
    msg_t m = good(2);
    uint32_t a[16];
    int n = -1;
    unsigned char ip[4];
    CHECK(dnsw_check_answer(m.b, m.n, 0x1234, "example.com", a, 16, &n) == DNSW_OK);
    CHECK(n == 2);
    memcpy(ip, &a[1], 4);
    CHECK(ip[0] == 104 && ip[3] == 3);
    /* name match ignores case and a trailing dot; addrs may be NULL */
    CHECK(dnsw_check_answer(m.b, m.n, 0x1234, "EXAMPLE.com.", NULL, 0, &n) == DNSW_OK);
    CHECK(dnsw_check_answer(m.b, m.n, 0x1234, "example.com", NULL, 16, NULL) == DNSW_OK);
    /* only max addresses are returned */
    CHECK(dnsw_check_answer(m.b, m.n, 0x1234, "example.com", a, 1, &n) == DNSW_OK && n == 1);
}

static void test_truncation(void) {
    msg_t m = good(3);
    for (int len = 0; len < m.n; len++) {
        dnsw_status_t s = check(&m, len, 0x1234, "example.com");
        CHECK(s != DNSW_OK);
        /* the same bytes cut short in an answer-less message */
        (void)dnsw_skip_name(m.b, len, 12);
        {
            char nm[300];
            (void)dnsw_read_name(m.b, len, 12, nm, sizeof(nm));
        }
    }
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_OK);
    /* trailing bytes after the last record (authority/additional) are fine */
    m.b[m.n++] = 0; m.b[m.n++] = 0;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_OK);
    CHECK(dnsw_check_answer(NULL, 0, 1, "a.b", NULL, 0, NULL) == DNSW_MALFORMED);
}

static void test_names(void) {
    unsigned char m[64];
    char out[64];
    /* pointer to itself, to a later byte, two pointers pointing at each other */
    memset(m, 0, sizeof(m));
    m[12] = 0xC0; m[13] = 12;
    CHECK(dnsw_skip_name(m, 20, 12) == -1);
    CHECK(dnsw_read_name(m, 20, 12, out, sizeof(out)) == -1);
    m[12] = 0xC0; m[13] = 30;                          /* forward */
    CHECK(dnsw_skip_name(m, 40, 12) == -1);
    CHECK(dnsw_read_name(m, 40, 12, out, sizeof(out)) == -1);
    m[12] = 0xC0; m[13] = 14; m[14] = 0xC0; m[15] = 12;  /* loop */
    CHECK(dnsw_read_name(m, 20, 12, out, sizeof(out)) == -1);
    /* a valid backward pointer */
    memset(m, 0, sizeof(m));
    m[12] = 3; memcpy(m + 13, "ABC", 3); m[16] = 0;
    m[17] = 0xC0; m[18] = 12;
    CHECK(dnsw_skip_name(m, 20, 17) == 19);
    CHECK(dnsw_read_name(m, 20, 17, out, sizeof(out)) == 19 && !strcmp(out, "abc"));
    CHECK(dnsw_read_name(m, 20, 12, out, sizeof(out)) == 17 && !strcmp(out, "abc"));
    /* pointer cut in half */
    CHECK(dnsw_skip_name(m, 18, 17) == -1);
    /* reserved label types 0x40 and 0x80 */
    m[12] = 0x40; CHECK(dnsw_skip_name(m, 20, 12) == -1);
    m[12] = 0x80; CHECK(dnsw_skip_name(m, 20, 12) == -1);
    /* label that runs past the end / the last byte is its last */
    m[12] = 5; CHECK(dnsw_skip_name(m, 17, 12) == -1);
    m[12] = 4; m[17] = 0; CHECK(dnsw_skip_name(m, 18, 12) == 18);
    /* name that does not fit the caller's buffer */
    m[12] = 3; CHECK(dnsw_read_name(m, 20, 12, out, 3) == -1);
    CHECK(dnsw_read_name(m, 20, 12, out, 4) == 17);
    CHECK(dnsw_skip_name(m, 20, -1) == -1 && dnsw_skip_name(m, 20, 20) == -1);
    /* 300 bytes of labels without end: over 255 */
    {
        unsigned char big[400];
        for (int i = 0; i < 400; i += 5) { big[i] = 4; memset(big + i + 1, 'a', 4); }
        CHECK(dnsw_skip_name(big, 400, 0) == -1);
    }
    /* 17 pointer hops: each points to the previous one */
    {
        unsigned char ch[80];
        memset(ch, 0, sizeof(ch));
        ch[0] = 0;                                    /* root at 0 */
        for (int i = 1; i <= 20; i++) { ch[2 * i] = 0xC0; ch[2 * i + 1] = (unsigned char)(i == 1 ? 0 : 2 * (i - 1)); }
        CHECK(dnsw_read_name(ch, 80, 2 * 20, out, sizeof(out)) == -1);
        CHECK(dnsw_read_name(ch, 80, 2 * 10, out, sizeof(out)) == 2 * 10 + 2);
    }
}

static void test_lies(void) {
    msg_t m;
    /* rdlength longer than what is left */
    m = good(1); m.b[m.n - 5] = 0xFF; m.b[m.n - 6] = 0xFF;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MALFORMED);
    /* rdlength 4 -> 5: the record then runs one byte past the end */
    m = good(1); m.b[m.n - 5] = 5;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MALFORMED);
    /* rdlength 3: not an address, no A record left */
    m = good(1); m.b[m.n - 5] = 3;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MALFORMED || check(&m, m.n, 0x1234, "example.com") == DNSW_NO_A);
    /* ancount says 5, one record present */
    m = good(1); m.b[7] = 5;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MALFORMED);
    /* ancount 65535 */
    m = good(1); m.b[6] = 0xFF; m.b[7] = 0xFF;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MALFORMED);
    /* ancount 0: nothing to use */
    m = good(0);
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_NO_A);
    m = good(1); m.b[7] = 0;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_NO_A);
    /* qdcount 0 and 2 */
    m = good(1); m.b[5] = 0;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    m = good(1); m.b[5] = 2;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    /* question that runs off the end */
    m = good(0);
    CHECK(check(&m, 12 + 5, 0x1234, "example.com") == DNSW_MALFORMED);
}

static void test_mismatch(void) {
    msg_t m = good(1);
    CHECK(check(&m, m.n, 0x1235, "example.com") == DNSW_MISMATCH);     /* wrong id */
    CHECK(check(&m, m.n, 0x1234, "example.org") == DNSW_MISMATCH);     /* wrong question */
    CHECK(check(&m, m.n, 0x1234, "xample.com") == DNSW_MISMATCH);
    CHECK(check(&m, m.n, 0x1234, "") == DNSW_MISMATCH);
    m = good(1); m.b[2] = 0x01;                                        /* a query, not a response */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    m = good(1); m.b[2] = 0x80 | 0x10;                                 /* opcode 2 */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    m = good(1); m.b[3] = 0x83;                                        /* NXDOMAIN */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_RCODE);
    m.b[3] = 0x82;                                                     /* SERVFAIL */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_RCODE);
    m.b[3] = 0x85;                                                     /* REFUSED */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_RCODE);
    /* an error reply only counts for OUR question: id and question first */
    m = good(1); m.b[3] = 0x83;
    CHECK(check(&m, m.n, 0x1235, "example.com") == DNSW_MISMATCH);     /* other id */
    CHECK(check(&m, m.n, 0x1234, "example.org") == DNSW_MISMATCH);     /* other question */
    m.b[5] = 0;                                                        /* no question at all */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    m = good(1); m.b[3] = 0x82; m.b[12 + 13 + 1] = 2;                  /* SERVFAIL for an MX question */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    m = good(1); m.b[2] = 0x01; m.b[3] = 0x83;                         /* not a response, with an error code */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    m = good(1); m.b[12 + 13 + 1] = 2;                                 /* QTYPE MX */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    m = good(1); m.b[12 + 13 + 3] = 3;                                 /* QCLASS CH */
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MISMATCH);
    /* the question name is compressed in a way that loops */
    m = good(1); m.b[12] = 0xC0; m.b[13] = 12;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MALFORMED);
}

static void test_records(void) {
    static const unsigned char bad[][4] = {
        { 195, 175, 254, 2 }, { 193, 192, 98, 43 }, { 0, 0, 0, 0 }, { 127, 0, 0, 1 },
        { 10, 1, 2, 3 }, { 192, 168, 1, 1 }, { 172, 16, 0, 1 }, { 172, 31, 255, 1 },
        { 169, 254, 1, 1 }, { 224, 0, 0, 1 }, { 255, 255, 255, 255 }
    };
    static const unsigned char fine[][4] = {
        { 172, 15, 0, 1 }, { 172, 32, 0, 1 }, { 195, 175, 254, 3 }, { 192, 169, 1, 1 }, { 223, 1, 1, 1 }
    };
    msg_t m;
    unsigned char good_ip[4] = { 1, 2, 3, 4 };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        header(&m, 0x1234, 0x8180, 1, 1);
        put_name(&m, "example.com"); put16(&m, 1); put16(&m, 1);
        rr_a(&m, bad[i]);
        CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_FORGED);
        /* one bogus record among good ones poisons the answer */
        header(&m, 0x1234, 0x8180, 1, 2);
        put_name(&m, "example.com"); put16(&m, 1); put16(&m, 1);
        rr_a(&m, good_ip); rr_a(&m, bad[i]);
        CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_FORGED);
    }
    for (size_t i = 0; i < sizeof(fine) / sizeof(fine[0]); i++) {
        header(&m, 0x1234, 0x8180, 1, 1);
        put_name(&m, "example.com"); put16(&m, 1); put16(&m, 1);
        rr_a(&m, fine[i]);
        CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_OK);
    }
    /* a CNAME first (type 5, 6-byte rdata), then the A record */
    {
        uint32_t a[4];
        int n = 0;
        header(&m, 0x1234, 0x8180, 1, 2);
        put_name(&m, "example.com"); put16(&m, 1); put16(&m, 1);
        put16(&m, 0xC00C); put16(&m, 5); put16(&m, 1); put16(&m, 0); put16(&m, 60); put16(&m, 6);
        put8(&m, 3); memcpy(m.b + m.n, "foo", 3); m.n += 3; put16(&m, 0xC00C);
        put16(&m, 0xC00C); put16(&m, 1); put16(&m, 1); put16(&m, 0); put16(&m, 60); put16(&m, 4);
        memcpy(m.b + m.n, good_ip, 4); m.n += 4;
        CHECK(dnsw_check_answer(m.b, m.n, 0x1234, "example.com", a, 4, &n) == DNSW_OK && n == 1);
    }
    /* only an AAAA record: no A */
    header(&m, 0x1234, 0x8180, 1, 1);
    put_name(&m, "example.com"); put16(&m, 1); put16(&m, 1);
    put16(&m, 0xC00C); put16(&m, 28); put16(&m, 1); put16(&m, 0); put16(&m, 60); put16(&m, 16);
    memset(m.b + m.n, 7, 16); m.n += 16;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_NO_A);
    /* answer record with a bad owner name (reserved label type) */
    header(&m, 0x1234, 0x8180, 1, 1);
    put_name(&m, "example.com"); put16(&m, 1); put16(&m, 1);
    put8(&m, 0x80); put8(&m, 0); put16(&m, 1); put16(&m, 1); put16(&m, 0); put16(&m, 60); put16(&m, 4);
    memcpy(m.b + m.n, good_ip, 4); m.n += 4;
    CHECK(check(&m, m.n, 0x1234, "example.com") == DNSW_MALFORMED);
}

static void test_many(void) {
    /* as many records as fit one datagram (1500): 12 + 17 + n * 16 */
    msg_t m;
    uint32_t a[16];
    int n = 0, cnt = 90;
    unsigned char ip[4] = { 8, 8, 4, 4 };
    header(&m, 0x1234, 0x8180, 1, cnt);
    put_name(&m, "example.com"); put16(&m, 1); put16(&m, 1);
    for (int i = 0; i < cnt; i++) { ip[3] = (unsigned char)i; rr_a(&m, ip); }
    CHECK(m.n <= 1500);
    CHECK(dnsw_check_answer(m.b, m.n, 0x1234, "example.com", a, 16, &n) == DNSW_OK && n == 16);
    CHECK(dnsw_check_answer(m.b, m.n, 0x1234, "example.com", NULL, 16, &n) == DNSW_OK && n == 16);
    /* the 90th record is bogus: still found although only 16 are kept */
    { unsigned char b[4] = { 10, 0, 0, 1 }; m.n -= 16; rr_a(&m, b); }
    CHECK(dnsw_check_answer(m.b, m.n, 0x1234, "example.com", a, 16, &n) == DNSW_FORGED && n == 0);
}

static void test_build(void) {
    unsigned char q[512];
    char nm[64];
    int n = dnsw_build_query(q, sizeof(q), "www.Example.com.", 0xABCD);
    CHECK(n == 12 + 1 + 3 + 1 + 7 + 1 + 3 + 1 + 4);
    CHECK(q[0] == 0xAB && q[1] == 0xCD && q[2] == 1 && q[5] == 1);
    CHECK(dnsw_read_name(q, n, 12, nm, sizeof(nm)) == n - 4 && !strcmp(nm, "www.example.com"));
    CHECK(dnsw_build_query(q, 100, "a.b", 1) == 0);
    CHECK(dnsw_build_query(q, sizeof(q), "", 1) == 0);
    CHECK(dnsw_build_query(q, sizeof(q), "a..b", 1) == 0);
    CHECK(dnsw_build_query(q, sizeof(q), ".a", 1) == 0);
    CHECK(dnsw_build_query(q, sizeof(q), "a b.com", 1) == 0);
    CHECK(dnsw_build_query(q, sizeof(q), "\xC3\xA7.com", 1) == 0);      /* raw UTF-8 is not a DNS name here */
    CHECK(dnsw_build_query(q, sizeof(q), "xn--bcher-kva.de", 1) > 0);
    {
        char longl[80], longn[300];
        memset(longl, 'a', 64); longl[64] = 0;
        CHECK(dnsw_build_query(q, sizeof(q), longl, 1) == 0);
        memset(longn, 0, sizeof(longn));
        for (int i = 0; i < 70; i += 7) strcat(longn, "abcdef.");
        strcat(longn, "com");                                             /* 10*7+3 = 73: fine */
        CHECK(dnsw_build_query(q, sizeof(q), longn, 1) > 0);
        longn[0] = 0;
        for (int i = 0; i < 40; i++) strcat(longn, "abcdef.");            /* 280 > 253 */
        strcat(longn, "com");
        CHECK(dnsw_build_query(q, sizeof(q), longn, 1) == 0);
    }
}

/* ---- block-page decision ---- */

static uint32_t ip(int a, int b, int c, int d) {
    unsigned char x[4];
    uint32_t v;
    x[0] = (unsigned char)a; x[1] = (unsigned char)b; x[2] = (unsigned char)c; x[3] = (unsigned char)d;
    memcpy(&v, x, 4);
    return v;
}

static void test_learn(void) {
    uint32_t isp[5][DNSW_LEARN_ADDRS], clean[5][DNSW_LEARN_ADDRS];
    int nisp[5] = { 0 }, nclean[5] = { 0 };
    char out[8][16];
    int n;
    memset(isp, 0, sizeof(isp)); memset(clean, 0, sizeof(clean));
    /* block page on three canaries, clean answers differ */
    for (int i = 0; i < 3; i++) { isp[i][0] = ip(195, 175, 254, 2); nisp[i] = 1; }
    isp[3][0] = ip(1, 1, 1, 1); nisp[3] = 1;
    isp[4][0] = ip(2, 2, 2, 2); nisp[4] = 1;
    for (int i = 0; i < 5; i++) { clean[i][0] = ip(9, 9, 9, (unsigned char)i + 1); nclean[i] = 1; }
    clean[3][0] = ip(1, 1, 1, 1);
    n = dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8);
    CHECK(n == 1 && !strcmp(out[0], "195.175.254.2"));
    /* the address seen on two sites, but the clean resolver gives it for one: genuine */
    clean[1][0] = ip(195, 175, 254, 2);
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 0);
    clean[1][0] = ip(9, 9, 9, 2);
    /* only one site carries it */
    nisp[1] = 0; nisp[2] = 0;
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 0);
    nisp[1] = 1; nisp[2] = 1;
    /* the clean answer of a site that does not carry it does not matter */
    nclean[4] = -1;
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 1);
    nclean[4] = 1;
    /* A failed clean query neither confirms nor vetoes: at least two of the
     * sites that carry the address must have a usable clean answer without it.
     * Here three sites carry it. */
    nclean[2] = -1;                                   /* 2 verified + 1 failed: learned */
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 1);
    nclean[1] = -1;                                   /* 1 verified + 2 failed: not learned */
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 0);
    nclean[0] = -1;                                   /* all failed: nothing is learned */
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 0);
    nclean[0] = nclean[1] = nclean[2] = 1;
    /* a usable clean answer with no address (0) does not count as verified either */
    nclean[0] = 0; nclean[1] = 0;
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 0);
    nclean[0] = nclean[1] = 1;
    /* four sites verified, one failed: learned */
    isp[3][0] = ip(195, 175, 254, 2); clean[3][0] = ip(9, 9, 9, 4);
    nisp[3] = 1; nclean[3] = 1; nclean[2] = -1;
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 1);
    /* a shared CDN address: the clean resolver gives it for one site, the others
     * do not list it - still not a block page */
    clean[3][0] = ip(195, 175, 254, 2); nclean[2] = 1;
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 0);
    isp[3][0] = ip(1, 1, 1, 1); clean[3][0] = ip(1, 1, 1, 1);
    /* a persistently failing canary elsewhere does not block learning */
    nisp[4] = 1; nclean[4] = -1; isp[4][0] = ip(2, 2, 2, 2);
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 1);
    nclean[4] = 1;
    /* more than 16 distinct candidates: only the first 16 are looked at, order kept */
    {
        uint32_t big_isp[2][DNSW_LEARN_ADDRS], big_clean[2][DNSW_LEARN_ADDRS];
        int bn[2] = { 16, 16 }, bc[2] = { 1, 1 };
        char o2[20][16];
        for (int k = 0; k < 16; k++) { big_isp[0][k] = ip(60, 0, 0, k + 1); big_isp[1][k] = big_isp[0][k]; }
        big_clean[0][0] = big_clean[1][0] = ip(9, 9, 9, 9);
        CHECK(dnsw_pick_block_ips(2, big_isp, bn, big_clean, bc, o2, 20) == 16 && !strcmp(o2[0], "60.0.0.1") &&
              !strcmp(o2[15], "60.0.0.16"));
    }
    /* max and order of first appearance */
    isp[0][1] = ip(193, 192, 98, 43); isp[1][1] = ip(193, 192, 98, 43); nisp[0] = 2; nisp[1] = 2;
    n = dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8);
    CHECK(n == 2 && !strcmp(out[0], "195.175.254.2") && !strcmp(out[1], "193.192.98.43"));
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 1) == 1);
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 0) == 0);
    /* nothing answered */
    memset(nisp, 0, sizeof(nisp));
    CHECK(dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8) == 0);
    /* an address with 3-digit and 1-digit parts */
    nisp[0] = 1; nisp[1] = 1; isp[0][0] = ip(255, 0, 9, 100); isp[1][0] = ip(255, 0, 9, 100);
    n = dnsw_pick_block_ips(5, isp, nisp, clean, nclean, out, 8);
    CHECK(n == 1 && !strcmp(out[0], "255.0.9.100"));
}

/* ---- typed host names ---- */

static int ext(const char *utf8_ascii, char *out, int cap) {
    unsigned short in[600], o[600];
    int n = 0, r;
    while (utf8_ascii[n] && n < 599) { in[n] = (unsigned char)utf8_ascii[n]; n++; }
    in[n] = 0;
    r = dnsw_host_extract(in, n, o, cap);
    for (int i = 0; i <= r && i < cap; i++) out[i] = (char)o[i];
    return r;
}

static void expect_host(const char *typed, const char *want) {
    char out[300];
    int r = ext(typed, out, 300);
    g_checks++;
    if (want == NULL ? r != 0 : (r != (int)strlen(want) || strcmp(out, want) != 0)) {
        g_fail++;
        printf("FAIL host \"%s\" -> \"%s\" (%d), wanted \"%s\"\n", typed, r ? out : "", r, want ? want : "(none)");
    }
}

static void test_host_extract(void) {
    expect_host("discord.com", "discord.com");
    expect_host("  Discord.COM  ", "Discord.COM");
    expect_host("https://discord.com/", "discord.com");
    expect_host("HTTPS://discord.com/a/b?c=d#e", "discord.com");
    expect_host("http://discord.com:8080/x", "discord.com");
    expect_host("discord.com:443", "discord.com");
    expect_host("discord.com/path", "discord.com");
    expect_host("discord.com?x=1", "discord.com");
    expect_host("discord.com#top", "discord.com");
    expect_host("discord.com\\path", "discord.com");
    expect_host("user:pw@discord.com/x", "discord.com");
    expect_host("https://user@discord.com:1/x", "discord.com");
    expect_host("//discord.com/x", "discord.com");
    expect_host("discord.com.", "discord.com");
    expect_host("discord.com...", "discord.com");
    expect_host("ftp+ssh://x.org", "x.org");
    expect_host("\t\n discord.com \r\n", "discord.com");
    expect_host("a/b@c.com", "a");                         /* '@' after the path is not userinfo */
    expect_host("", NULL);
    expect_host("   ", NULL);
    expect_host("https://", NULL);
    expect_host("https:///path", NULL);
    expect_host("/path", NULL);
    expect_host(":80", NULL);
    expect_host(".", NULL);
    expect_host("[::1]", NULL);
    expect_host("http://[2001:db8::1]:80/", NULL);
    expect_host("foo bar.com", "foo bar.com");             /* interior blank: left to the validator */
    {
        char longh[300], out[300];
        memset(longh, 'a', 299); longh[299] = 0;
        CHECK(ext(longh, out, 300) == 299);
        CHECK(ext(longh, out, 299) == 0);                    /* does not fit */
        CHECK(ext("abc.de", out, 6) == 0 && ext("abc.de", out, 7) == 6);
    }
    /* non-ASCII (Turkish) text passes through untouched */
    {
        unsigned short in[] = { ' ', 0xE7, 0x69, 0xE7, 0x65, 0x6B, '.', 'c', 'o', 'm', ' ', 0 };
        unsigned short o[32];
        int r = dnsw_host_extract(in, 11, o, 32);
        CHECK(r == 9 && o[0] == 0xE7 && o[8] == 'm' && o[9] == 0);
        /* U+00A0 and U+3000 count as blanks, embedded NUL stops the text */
        { unsigned short b[] = { 0xA0, 0x3000, 'a', '.', 'b', 0x3000, 0 };
          CHECK(dnsw_host_extract(b, 6, o, 32) == 3); }
        /* trailing dots of any shape: ASCII, ideographic, fullwidth, halfwidth */
        { unsigned short b[] = { 'a', '.', 'b', 0x3002, 0xFF0E, 0xFF61, '.', ' ' };
          CHECK(dnsw_host_extract(b, 8, o, 32) == 3 && o[2] == 'b' && o[3] == 0); }
        { unsigned short b[] = { 0x3002, 0xFF61 };
          CHECK(dnsw_host_extract(b, 2, o, 32) == 0); }
        { unsigned short b[] = { 'a', '.', 'b', 0, 'x', 'y' };
          CHECK(dnsw_host_extract(b, 6, o, 32) == 3); }
    }
    CHECK(dnsw_host_extract(NULL, 0, NULL, 1) == 0);
}

static int valid(const char *s) {
    char b[400];
    strncpy(b, s, sizeof(b) - 1); b[sizeof(b) - 1] = 0;
    return dnsw_host_check_ascii(b);
}

static void test_host_check(void) {
    char b[300];
    CHECK(valid("discord.com"));
    CHECK(valid("www.roblox.com"));
    CHECK(valid("xn--bcher-kva.de"));
    CHECK(valid("a-b.c-d.example"));
    CHECK(valid("1.example"));
    CHECK(valid("123abc.com"));
    CHECK(valid("example.c0m"));
    CHECK(!valid(""));
    CHECK(!valid("localhost"));                 /* one label */
    CHECK(!valid("a..b"));
    CHECK(!valid(".a.b"));
    CHECK(!valid("a.b."));                      /* the extractor removes trailing dots */
    CHECK(!valid("-a.com"));
    CHECK(!valid("a-.com"));
    CHECK(!valid("a.-com"));
    CHECK(!valid("a.com-"));
    CHECK(valid("a_b.com") && valid("_dmarc.example.com"));
    CHECK(!valid("a b.com"));
    CHECK(!valid("a\xC3\xA7.com"));
    CHECK(!valid("a/b.com"));
    CHECK(!valid("a:b.com"));
    CHECK(!valid("1.2.3.4"));
    CHECK(!valid("999.999.999.999"));
    CHECK(!valid("example.123"));
    CHECK(!valid("0x7f.0x0.0x0.0x1"));          /* IPv4 literals in other spellings */
    CHECK(!valid("1.2.3.0x4"));
    CHECK(!valid("example.1b"));                /* a real last label never starts with a digit */
    /* lower-casing in place */
    strcpy(b, "WwW.RoBlOx.CoM");
    CHECK(dnsw_host_check_ascii(b) && !strcmp(b, "www.roblox.com"));
    /* label and total length limits */
    {
        char l63[70], l64[70];
        memset(l63, 'a', 63); strcpy(l63 + 63, ".com");
        memset(l64, 'a', 64); strcpy(l64 + 64, ".com");
        CHECK(valid(l63) && !valid(l64));
    }
    {
        char n[400];
        n[0] = 0;
        for (int i = 0; i < 25; i++) strcat(n, "abcdefghi.");     /* 250 chars */
        strcat(n, "com");                                        /* 253 */
        CHECK(valid(n));
        strcat(n, "m");                                          /* 254 */
        CHECK(!valid(n));
    }
}

int main(void) {
    test_good();
    test_truncation();
    test_names();
    test_lies();
    test_mismatch();
    test_records();
    test_many();
    test_build();
    test_learn();
    test_host_extract();
    test_host_check();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
