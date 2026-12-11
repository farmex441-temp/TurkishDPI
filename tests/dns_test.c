/* Tests forged-answer detection and the hybrid DNS race in src/engine/dns.c. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <string.h>
#include "dns.h"

static int fails;
#define EXPECT(cond, what) do { if (!(cond)) { printf("FAIL: %s\n", what); fails++; } } while (0)

/* The clock handed to dns.c (milliseconds). The tests before test_hold run
 * with holding off and a fixed time, as the race behaved before holding. */
static uint64_t T = 1000000;

/* Builds a response: id, rcode, one question (discord.com) and one answer. */
static int build(unsigned char *m, unsigned short id, int rcode, int type, const unsigned char *rdata, int rdlen) {
    static const unsigned char qname[] = { 7, 'd', 'i', 's', 'c', 'o', 'r', 'd', 3, 'c', 'o', 'm', 0 };
    int o = 12;
    memset(m, 0, 512);
    m[0] = (unsigned char)(id >> 8); m[1] = (unsigned char)id;
    m[2] = 0x81; m[3] = (unsigned char)(0x80 | rcode);
    m[5] = 1;                       /* QDCOUNT */
    m[7] = rdata ? 1 : 0;           /* ANCOUNT */
    memcpy(m + o, qname, sizeof(qname)); o += sizeof(qname);
    m[o++] = 0; m[o++] = (unsigned char)type; m[o++] = 0; m[o++] = 1;
    if (rdata) {
        m[o++] = 0xC0; m[o++] = 12;            /* compressed name -> question */
        m[o++] = 0; m[o++] = (unsigned char)type; m[o++] = 0; m[o++] = 1;
        m[o++] = 0; m[o++] = 0; m[o++] = 0; m[o++] = 60;
        m[o++] = 0; m[o++] = (unsigned char)rdlen;
        memcpy(m + o, rdata, (size_t)rdlen); o += rdlen;
    }
    return o;
}

/* Like build(), with a second A record appended to the answer section. */
static int build2(unsigned char *m, unsigned short id, const unsigned char a1[4], const unsigned char a2[4]) {
    int o = build(m, id, 0, 1, a1, 4);
    m[7] = 2;                       /* ANCOUNT */
    m[o++] = 0xC0; m[o++] = 12;
    m[o++] = 0; m[o++] = 1; m[o++] = 0; m[o++] = 1;
    m[o++] = 0; m[o++] = 0; m[o++] = 0; m[o++] = 60;
    m[o++] = 0; m[o++] = 4;
    memcpy(m + o, a2, 4); o += 4;
    return o;
}

/* Question from local:lport to resolver:53, which answers A 192.168.1.20.
 * accepted: expect DNS_IN_PASS (and the clean duplicate dropped); otherwise
 * expect DNS_IN_DROP and the clean answer rewritten. */
static void lan_answer_case(const uint32_t local[4], uint16_t lport, const uint32_t resolver[4],
                            const uint32_t clean[4], uint16_t cport, const unsigned char *q,
                            int v6, int accepted, const char *what) {
    unsigned char m[512], lan[4] = { 192, 168, 1, 20 }, real[4] = { 162, 159, 137, 232 };
    uint16_t p53 = htons(53);
    conntrack_info_t ci;
    int n;
    char msg[160];
    EXPECT(dns_handle_outgoing(local, lport, resolver, p53, (const char *)q, 29, (uint8_t)v6, T), "tracked for edge");
    n = build(m, (unsigned short)(q[0] << 8 | q[1]), 0, 1, lan, 4);
    snprintf(msg, sizeof(msg), "%s: %s", what, accepted ? "accepted" : "strict (dropped)");
    EXPECT(dns_handle_incoming_hybrid(local, lport, resolver, p53, (char *)m, (unsigned)n, &ci, (uint8_t)v6, T)
           == (accepted ? DNS_IN_PASS : DNS_IN_DROP), msg);
    n = build(m, (unsigned short)(q[0] << 8 | q[1]), 0, 1, real, 4);
    snprintf(msg, sizeof(msg), "%s: clean answer %s", what, accepted ? "dropped as duplicate" : "rewritten");
    EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, (uint8_t)v6, T)
           == (accepted ? DNS_IN_DROP : DNS_IN_REWRITE), msg);
}

/* ================= holding a clean negative answer ================= */
/* One question: a socket, a transaction id, the resolver it went to. Every
 * case uses its own socket port, so cases do not share table entries. */
typedef struct { uint32_t local[4], res[4]; uint16_t lport, rport; unsigned short id; int v6; } hq;

static uint32_t g_clean[4], g_clean6[4];
static uint16_t g_cport;

static void hq_init(hq *q, const char *local, const char *res, unsigned short port, unsigned short id) {
    memset(q, 0, sizeof(*q));
    q->v6 = strchr(local, ':') != NULL;
    inet_pton(q->v6 ? AF_INET6 : AF_INET, local, q->local);
    inet_pton(q->v6 ? AF_INET6 : AF_INET, res, q->res);
    q->lport = htons(port);
    q->rport = htons(53);
    q->id = id;
}

static int hq_ask_to(const hq *q, const uint32_t res[4], uint16_t rport, uint64_t now) {
    unsigned char m[64] = { 0, 0, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0,
                            8, 'i', 'n', 't', 'r', 'a', 'n', 'e', 't', 4, 'c', 'o', 'r', 'p', 0, 0, 1, 0, 1 };
    m[0] = (unsigned char)(q->id >> 8);
    m[1] = (unsigned char)q->id;
    if (q->v6) m[28] = 28;
    return dns_handle_outgoing(q->local, q->lport, res, rport, (char *)m, 31, (uint8_t)q->v6, now);
}

static int hq_ask(const hq *q, uint64_t now) { return hq_ask_to(q, q->res, q->rport, now); }

/* An answer to q: rcode, and one A (4 bytes) / AAAA (16 bytes) record or none. */
static int hq_msg(unsigned char *m, const hq *q, int rcode, const char *addr) {
    unsigned char a[16];
    int v6a = addr && strchr(addr, ':') != NULL;
    if (addr) inet_pton(v6a ? AF_INET6 : AF_INET, addr, a);
    return build(m, q->id, rcode, v6a || (!addr && q->v6) ? 28 : 1, addr ? a : NULL, v6a ? 16 : 4);
}

static uint8_t held_pkt[DNS_HOLD_PKT];

/* The verdict for an answer from sender:sport. A HOLD is completed with
 * dns_hold_put (packet: "HELD" + the transaction id, meta: the local port). */
static int hq_answer_from(const hq *q, const uint32_t sender[4], uint16_t sport, int rcode, const char *addr,
                          uint64_t now, conntrack_info_t *ci) {
    unsigned char m[512];
    conntrack_info_t c;
    int n = hq_msg(m, q, rcode, addr);
    int v = dns_handle_incoming_hybrid(q->local, q->lport, sender, sport, (char *)m, (unsigned)n,
                                       ci ? ci : &c, (uint8_t)q->v6, now);
    if (v == DNS_IN_HOLD) {
        uint8_t pkt[6] = { 'H', 'E', 'L', 'D', (uint8_t)(q->id >> 8), (uint8_t)q->id };
        EXPECT(dns_hold_put(pkt, sizeof(pkt), &q->lport, sizeof(q->lport)) == 1, "held answer stored");
    }
    return v;
}

static int hq_clean(const hq *q, int rcode, const char *addr, uint64_t now) {
    return hq_answer_from(q, q->v6 ? g_clean6 : g_clean, g_cport, rcode, addr, now, NULL);
}

static int hq_sys(const hq *q, int rcode, const char *addr, uint64_t now) {
    return hq_answer_from(q, q->res, q->rport, rcode, addr, now, NULL);
}

/* Takes one due answer; 1 and its transaction id in *id when there was one. */
static int take(uint64_t now, unsigned short *id) {
    unsigned len = 0, mlen = 0;
    uint16_t port = 0;
    int r = dns_hold_take_due(now, held_pkt, sizeof(held_pkt), &len, &port, sizeof(port), &mlen);
    if (r) {
        EXPECT(len == 6 && !memcmp(held_pkt, "HELD", 4) && mlen == sizeof(port), "the held packet comes back as stored");
        if (id) *id = (unsigned short)(held_pkt[4] << 8 | held_pkt[5]);
    }
    return r;
}

/* Drains everything still held (each must come out exactly once). */
static int drain(void) {
    int n = 0;
    while (take(UINT64_MAX, NULL)) n++;
    return n;
}

static void test_hold(void) {
    unsigned short id = 0;
    unsigned long held0, sent0, held1, sent1;
    unsigned port = 20000;
    hq q;
    uint64_t t;
    conntrack_info_t ci;

    inet_pton(AF_INET, "94.140.14.140", g_clean);
    g_cport = htons(5353);
    inet_pton(AF_INET6, "2a10:50c0::ad1:ff", g_clean6);
    dns_set_clean(g_clean[0], g_cport, g_clean6, g_cport);
    dns_set_hold(1);
    T += 100000;                                   /* every earlier question has expired */
    dns_hold_counts(&held0, &sent0);

    /* --- the defect: a name only the system's resolver knows --- */
    /* (a) a LAN resolver (router, local zone) answering with a LAN address */
    hq_init(&q, "192.168.1.10", "192.168.1.254", (unsigned short)port++, 0x1001);
    t = T;
    EXPECT(hq_ask(&q, t), "a: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 20) == DNS_IN_HOLD, "a: clean NXDOMAIN held while the LAN resolver is silent");
    EXPECT(dns_hold_next_due() == t + 20 + DNS_HOLD_DEF_MS, "a: due after the default window");
    EXPECT(!take(t + 60, NULL), "a: nothing due yet");
    EXPECT(hq_sys(&q, 0, "192.168.1.20", t + 60) == DNS_IN_PASS, "a: the LAN answer wins");
    EXPECT(dns_hold_next_due() == UINT64_MAX && drain() == 0, "a: the held NXDOMAIN is never delivered");
    EXPECT(hq_clean(&q, 3, NULL, t + 70) == DNS_IN_DROP, "a: a later clean answer is a duplicate");

    /* (b) a public-looking VPN / corporate resolver with a public answer */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1002);
    t = T + 1000;
    EXPECT(hq_ask(&q, t), "b: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 30) == DNS_IN_HOLD, "b: clean NXDOMAIN held");
    EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 180) == DNS_IN_PASS, "b: the VPN resolver's answer wins after 180 ms");
    EXPECT(drain() == 0, "b: nothing delivered from the hold");
    EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 190) == DNS_IN_DROP, "b: a duplicate of the winner is dropped");

    /* (b2) the same resolver answering with an RFC 1918 address: the existing
     * forged rule (a public resolver may not answer with LAN addresses)
     * applies - dropped, and the held NXDOMAIN is delivered at once */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1003);
    t = T + 2000;
    EXPECT(hq_ask(&q, t), "b2: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 30) == DNS_IN_HOLD, "b2: held");
    EXPECT(hq_sys(&q, 0, "10.20.30.40", t + 100) == DNS_IN_DROP, "b2: a public resolver's LAN answer is still forged");
    EXPECT(take(t + 100, &id) && id == 0x1003, "b2: the held NXDOMAIN is due at once");
    EXPECT(!take(UINT64_MAX, NULL), "b2: ... and comes out once");

    /* (c) the ISP's resolver for a blocked name: a forged answer never wins
     * and makes the held clean answer due at once */
    {
        static const struct { int rcode; const char *addr, *what; } forged[] = {
            { 0, "195.175.254.2", "c1: block page" },
            { 3, NULL, "c2: forged NXDOMAIN" },
            { 2, NULL, "c3: SERVFAIL" },
            { 5, NULL, "c4: REFUSED" },
            { 0, "0.0.0.0", "c5: 0.0.0.0" },
            { 0, "127.0.0.1", "c6: loopback" },
        };
        for (unsigned i = 0; i < sizeof(forged) / sizeof(forged[0]); i++) {
            char msg[96];
            hq_init(&q, "192.168.1.10", "195.175.39.39", (unsigned short)port++, (unsigned short)(0x1100 + i));
            t = T + 3000 + 1000 * i;
            EXPECT(hq_ask(&q, t), "c: tracked");
            EXPECT(hq_clean(&q, 3, NULL, t + 30) == DNS_IN_HOLD, "c: clean NXDOMAIN held");
            snprintf(msg, sizeof(msg), "%s from the asked resolver is dropped", forged[i].what);
            EXPECT(hq_sys(&q, forged[i].rcode, forged[i].addr, t + 45) == DNS_IN_DROP, msg);
            snprintf(msg, sizeof(msg), "%s: held NXDOMAIN delivered at once", forged[i].what);
            EXPECT(take(t + 45, &id) && id == (unsigned short)(0x1100 + i), msg);
            EXPECT(!take(UINT64_MAX, NULL), "c: delivered exactly once");
            EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 60) == DNS_IN_DROP, "c: a later asked answer loses (race over)");
            EXPECT(hq_clean(&q, 3, NULL, t + 60) == DNS_IN_DROP, "c: a later clean answer loses");
        }
    }
    /* (c') the usual order on a Turkish line: the ISP's forged answer comes
     * first; the clean negative answer is then delivered without any wait */
    hq_init(&q, "192.168.1.10", "195.175.39.39", (unsigned short)port++, 0x1200);
    t = T + 10000;
    EXPECT(hq_ask(&q, t), "c': tracked");
    EXPECT(hq_sys(&q, 3, NULL, t + 8) == DNS_IN_DROP, "c': ISP NXDOMAIN dropped");
    EXPECT(hq_clean(&q, 3, NULL, t + 40) == DNS_IN_REWRITE, "c': clean NXDOMAIN delivered at once (no hold)");
    /* a blocked name that exists: block page first, clean positive at once */
    hq_init(&q, "192.168.1.10", "195.175.39.39", (unsigned short)port++, 0x1201);
    EXPECT(hq_ask(&q, t), "c'': tracked");
    EXPECT(hq_sys(&q, 0, "195.175.254.2", t + 8) == DNS_IN_DROP, "c'': block page dropped");
    EXPECT(hq_clean(&q, 0, "162.159.137.232", t + 40) == DNS_IN_REWRITE, "c'': clean answer delivered");
    /* clean positive first: never held, the ISP's block page later dropped */
    hq_init(&q, "192.168.1.10", "195.175.39.39", (unsigned short)port++, 0x1202);
    EXPECT(hq_ask(&q, t), "c''': tracked");
    EXPECT(hq_clean(&q, 0, "162.159.137.232", t + 5) == DNS_IN_REWRITE, "c''': a positive clean answer is never held");
    EXPECT(hq_sys(&q, 0, "195.175.254.2", t + 8) == DNS_IN_DROP, "c''': the late block page dropped");

    /* (d) the asked resolver never answers: released when the window ends,
     * with no further packet (the caller polls dns_hold_next_due) */
    hq_init(&q, "192.168.1.10", "198.51.100.1", (unsigned short)port++, 0x1300);
    t = T + 20000;
    EXPECT(hq_ask(&q, t), "d: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 40) == DNS_IN_HOLD, "d: held");
    EXPECT(dns_hold_next_due() == t + 40 + DNS_HOLD_DEF_MS, "d: due after the default window");
    EXPECT(!take(t + 40 + DNS_HOLD_DEF_MS - 1, NULL), "d: not 1 ms early");
    EXPECT(take(t + 40 + DNS_HOLD_DEF_MS, &id) && id == 0x1300, "d: released when due");
    EXPECT(!take(UINT64_MAX, NULL), "d: released exactly once");
    EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 900) == DNS_IN_DROP, "d: a very late system answer is dropped");

    /* --- the window adapts to the asked resolver's answer time --- */
    /* 198.51.100.1 answered once, after 900 ms (case d): 3 * 900 + 100 -> the 1000 ms cap */
    hq_init(&q, "192.168.1.10", "198.51.100.1", (unsigned short)port++, 0x1400);
    t = T + 30000;
    EXPECT(hq_ask(&q, t), "w: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "w: held");
    EXPECT(dns_hold_next_due() == t + 10 + DNS_HOLD_MAX_MS, "w: slow resolver -> the 1000 ms cap");
    EXPECT(hq_sys(&q, 0, "203.0.113.11", t + 20) == DNS_IN_PASS, "w: answer within the window wins");
    /* a fast resolver (20 ms): 3 * 20 + 100 = 160 -> the 250 ms floor */
    hq_init(&q, "192.168.1.10", "198.51.100.2", (unsigned short)port++, 0x1401);
    t = T + 31000;
    EXPECT(hq_ask(&q, t), "w2: tracked");
    EXPECT(hq_sys(&q, 0, "203.0.113.12", t + 20) == DNS_IN_PASS, "w2: fast answer");
    q.id = 0x1402;
    EXPECT(hq_ask(&q, t + 100), "w2: next question");
    EXPECT(hq_clean(&q, 3, NULL, t + 110) == DNS_IN_HOLD, "w2: held");
    EXPECT(dns_hold_next_due() == t + 110 + DNS_HOLD_MIN_MS, "w2: fast resolver -> the 250 ms floor");
    EXPECT(take(t + 110 + DNS_HOLD_MIN_MS, NULL), "w2: released at the floor");
    /* a 100 ms resolver: 3 * 100 + 100 = 400 ms */
    hq_init(&q, "192.168.1.10", "198.51.100.3", (unsigned short)port++, 0x1403);
    t = T + 32000;
    EXPECT(hq_ask(&q, t), "w3: tracked");
    EXPECT(hq_sys(&q, 0, "203.0.113.13", t + 100) == DNS_IN_PASS, "w3: answer after 100 ms");
    q.id = 0x1404;
    EXPECT(hq_ask(&q, t + 200), "w3: next question");
    EXPECT(hq_clean(&q, 3, NULL, t + 210) == DNS_IN_HOLD, "w3: held");
    EXPECT(dns_hold_next_due() == t + 210 + 400, "w3: 3 * srtt + 100");
    EXPECT(drain() == 1, "w3: drained");

    /* --- a silent resolver stops costing time after DNS_HOLD_SILENT misses --- */
    {
        uint64_t ts = T + 40000;
        for (int i = 0; i < DNS_HOLD_SILENT; i++) {
            hq_init(&q, "192.168.1.10", "198.51.100.9", (unsigned short)port++, (unsigned short)(0x1500 + i));
            EXPECT(hq_ask(&q, ts), "s: tracked");
            EXPECT(hq_clean(&q, 3, NULL, ts + 10) == DNS_IN_HOLD, "s: held while not known silent");
            EXPECT(take(ts + 10 + DNS_HOLD_DEF_MS, NULL), "s: ran out");
            ts += 1000;
        }
        hq_init(&q, "192.168.1.10", "198.51.100.9", (unsigned short)port++, 0x1510);
        EXPECT(hq_ask(&q, ts), "s: tracked");
        EXPECT(hq_clean(&q, 3, NULL, ts + 10) == DNS_IN_REWRITE, "s: silent resolver: delivered at once");
        /* it answers that question after all (late, even forged): holding resumes */
        EXPECT(hq_sys(&q, 3, NULL, ts + 120) == DNS_IN_DROP, "s: its late answer loses");
        q.id = 0x1512;
        EXPECT(hq_ask(&q, ts + 200), "s: tracked");
        EXPECT(hq_clean(&q, 3, NULL, ts + 210) == DNS_IN_HOLD, "s: holding again once it answered an NXDOMAIN name");
        EXPECT(drain() == 1, "s: drained");
    }

    /* --- retransmissions, replacement, several questions --- */
    /* the same question again to the same resolver: the hold goes on */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1600);
    t = T + 50000;
    EXPECT(hq_ask(&q, t), "r: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 30) == DNS_IN_HOLD, "r: held");
    {
        uint64_t due = dns_hold_next_due();
        EXPECT(hq_ask(&q, t + 200), "r: retransmission tracked");
        EXPECT(dns_hold_next_due() == due, "r: the retransmission keeps the deadline");
    }
    EXPECT(hq_clean(&q, 3, NULL, t + 230) == DNS_IN_DROP, "r: clean answer to the retransmission is a duplicate");
    EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 300) == DNS_IN_PASS, "r: the system answer still wins");
    EXPECT(drain() == 0, "r: nothing delivered from the hold");
    /* a clean positive answer (to a retransmission) replaces a held NXDOMAIN */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1601);
    EXPECT(hq_ask(&q, t), "r2: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 30) == DNS_IN_HOLD, "r2: clean NXDOMAIN held");
    EXPECT(hq_answer_from(&q, g_clean, g_cport, 0, "162.159.137.232", t + 60, &ci) == DNS_IN_REWRITE,
           "r2: a clean positive replaces the held NXDOMAIN");
    EXPECT(ci.dstip[0] == q.res[0] && ci.dstport == q.rport && ci.srcport == q.lport, "r2: rewrite targets the asked resolver");
    EXPECT(drain() == 0, "r2: the held NXDOMAIN is never delivered");
    EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 90) == DNS_IN_DROP, "r2: the system answer is now late");
    /* the same socket and id asking another resolver: the held answer is due now */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1602);
    EXPECT(hq_ask(&q, t), "r3: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 30) == DNS_IN_HOLD, "r3: held");
    {
        uint32_t other[4] = { 0 };
        inet_pton(AF_INET, "203.0.113.54", other);
        EXPECT(hq_ask_to(&q, other, q.rport, t + 100), "r3: asked another resolver");
    }
    EXPECT(take(t + 100, &id) && id == 0x1602, "r3: the held answer of the replaced question is due at once");
    EXPECT(!take(UINT64_MAX, NULL), "r3: exactly once");
    /* several questions in flight, each with its own hold */
    {
        hq a, b;
        hq_init(&a, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1700);
        hq_init(&b, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1701);
        t = T + 60000;
        EXPECT(hq_ask(&a, t) && hq_ask(&b, t + 1), "m: two tracked");
        EXPECT(hq_clean(&a, 3, NULL, t + 20) == DNS_IN_HOLD && hq_clean(&b, 3, NULL, t + 21) == DNS_IN_HOLD,
               "m: both NXDOMAINs held");
        EXPECT(hq_sys(&b, 0, "203.0.113.20", t + 50) == DNS_IN_PASS, "m: b's answer wins");
        EXPECT(take(UINT64_MAX, &id) && id == 0x1700, "m: only a's hold is left");
        EXPECT(!take(UINT64_MAX, NULL), "m: and it came out once");
    }
    /* earliest due first */
    {
        hq a, b;
        hq_init(&a, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1710);
        hq_init(&b, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1711);
        t = T + 61000;
        EXPECT(hq_ask(&a, t) && hq_ask(&b, t), "o: tracked");
        EXPECT(hq_clean(&b, 3, NULL, t + 10) == DNS_IN_HOLD && hq_clean(&a, 3, NULL, t + 20) == DNS_IN_HOLD, "o: held");
        EXPECT(take(UINT64_MAX, &id) && id == 0x1711, "o: the earlier one first");
        EXPECT(take(UINT64_MAX, &id) && id == 0x1710, "o: then the later one");
    }
    /* a clean NODATA (AAAA of an IPv4-only name) is never held: delivered at
     * once, the system's NODATA is a late duplicate (as on the base) */
    hq_init(&q, "fd00::10", "2001:db8::53", (unsigned short)port++, 0x1720);
    t = T + 62000;
    EXPECT(hq_ask(&q, t), "n: v6 tracked");
    EXPECT(hq_clean(&q, 0, NULL, t + 10) == DNS_IN_REWRITE, "n: clean NODATA (AAAA) delivered at once");
    EXPECT(hq_sys(&q, 0, NULL, t + 30) == DNS_IN_DROP, "n: the system's NODATA is late");
    EXPECT(drain() == 0, "n: nothing held");
    /* IPv6: a VPN-only AAAA name */
    q.id = 0x1721;
    EXPECT(hq_ask(&q, t + 100), "n2: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 110) == DNS_IN_HOLD, "n2: v6 clean NXDOMAIN held");
    EXPECT(hq_sys(&q, 0, "2001:db8::10", t + 200) == DNS_IN_PASS, "n2: the AAAA answer wins");
    /* a clean SERVFAIL is never held (as on the base: it wins when first) */
    hq_init(&q, "192.168.1.10", "195.175.39.39", (unsigned short)port++, 0x1730);
    EXPECT(hq_ask(&q, t), "f: tracked");
    EXPECT(hq_clean(&q, 2, NULL, t + 5) == DNS_IN_REWRITE, "f: clean SERVFAIL delivered at once");
    EXPECT(hq_sys(&q, 0, "203.0.113.30", t + 15) == DNS_IN_DROP, "f: the system answer is late");
    EXPECT(drain() == 0, "f: nothing held");

    /* --- limits --- */
    /* the program asked the clean resolver itself: nothing to wait for */
    {
        hq c;
        hq_init(&c, "192.168.1.10", "94.140.14.140", (unsigned short)port++, 0x1800);
        c.rport = g_cport;
        EXPECT(hq_ask(&c, t), "l: tracked");
        EXPECT(hq_clean(&c, 3, NULL, t + 5) == DNS_IN_REWRITE, "l: asked = clean: delivered at once");
    }
    /* every hold slot taken: delivered at once */
    t = T + 70000;
    for (int i = 0; i < DNS_HOLD_SLOTS; i++) {
        hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, (unsigned short)(0x1900 + i));
        EXPECT(hq_ask(&q, t), "l2: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 5) == DNS_IN_HOLD, "l2: held");
    }
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1950);
    EXPECT(hq_ask(&q, t), "l2: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 5) == DNS_IN_REWRITE, "l2: no free slot: delivered at once");
    EXPECT(drain() == DNS_HOLD_SLOTS, "l2: shutdown releases every held answer once");
    /* a packet that does not fit: dns_hold_put says no, the race is over */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1960);
    t = T + 71000;
    EXPECT(hq_ask(&q, t), "l3: tracked");
    {
        unsigned char m[512];
        int n = hq_msg(m, &q, 3, NULL);
        static uint8_t big[DNS_HOLD_PKT + 1];
        EXPECT(dns_handle_incoming_hybrid(q.local, q.lport, g_clean, g_cport, (char *)m, (unsigned)n, &ci, 0, t + 5) ==
               DNS_IN_HOLD, "l3: hold verdict");
        EXPECT(dns_hold_put(big, sizeof(big), NULL, 0) == 0, "l3: too large: not held");
        EXPECT(dns_hold_put(big, 10, NULL, 0) == 0, "l3: no HOLD pending: put refuses");
    }
    EXPECT(dns_hold_next_due() == UINT64_MAX, "l3: nothing held");
    EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 30) == DNS_IN_DROP, "l3: race over: the system answer is late");
    /* a HOLD verdict whose put never came is undone by the next verdict */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1961);
    EXPECT(hq_ask(&q, t), "l4: tracked");
    {
        unsigned char m[512];
        int n = hq_msg(m, &q, 3, NULL);
        EXPECT(dns_handle_incoming_hybrid(q.local, q.lport, g_clean, g_cport, (char *)m, (unsigned)n, &ci, 0, t + 5) ==
               DNS_IN_HOLD, "l4: hold verdict");
    }
    EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 30) == DNS_IN_DROP && dns_hold_next_due() == UINT64_MAX,
           "l4: the unfinished hold is dropped, nothing leaks");
    /* a question whose clean answer comes late: the hold never outlives it */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1962);
    t = T + 72000;
    EXPECT(hq_ask(&q, t), "l5: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 5800) == DNS_IN_HOLD, "l5: held");
    EXPECT(dns_hold_next_due() == t + 6000, "l5: due when the question expires");
    EXPECT(drain() == 1, "l5: drained");
    /* the table replacing an entry whose answer is held: due now, not lost */
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1970);
    t = T + 80000;
    EXPECT(hq_ask(&q, t), "e: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 1) == DNS_IN_HOLD, "e: held");
    {
        hq f;
        int got = 0;
        hq_init(&f, "192.168.1.11", "203.0.113.53", 1, 0);
        for (unsigned i = 0; i < 40000 && !got; i++) {
            f.lport = htons((unsigned short)(1 + i % 60000));
            f.id = (unsigned short)(i * 7919u);
            hq_ask(&f, t + 2);
            got = dns_hold_next_due() <= t + 2;
        }
        EXPECT(got, "e: flooding the table replaced the held entry, its answer became due at once");
        EXPECT(take(t + 2, &id) && id == 0x1970, "e: released");
        EXPECT(!take(UINT64_MAX, NULL), "e: exactly once");
    }
    /* holding off: the old behaviour */
    dns_set_hold(0);
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x1980);
    t = T + 90000;
    EXPECT(hq_ask(&q, t), "off: tracked");
    EXPECT(hq_clean(&q, 3, NULL, t + 5) == DNS_IN_REWRITE, "off: delivered at once");
    EXPECT(hq_sys(&q, 0, "203.0.113.10", t + 20) == DNS_IN_DROP, "off: the system answer loses");

    dns_hold_counts(&held1, &sent1);
    EXPECT(held1 >= held0 && sent1 <= held1 - held0 + sent0, "counts: never more delivered than held");
    T += 200000;
}

/* An answer of exactly dlen DNS bytes (NXDOMAIN, padded with zeros). */
static int hq_padded(unsigned char *m, const hq *q, int rcode, unsigned dlen) {
    int n = hq_msg(m, q, rcode, NULL);
    if ((unsigned)n < dlen) memset(m + n, 0, dlen - (unsigned)n);
    return (int)dlen;
}

/* Questions of one type (qtype in the question) for hq. */
static int hq_ask_type(const hq *q, int qtype, uint64_t now) {
    unsigned char m[64] = { 0, 0, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0,
                            8, 'i', 'n', 't', 'r', 'a', 'n', 'e', 't', 4, 'c', 'o', 'r', 'p', 0, 0, 1, 0, 1 };
    m[0] = (unsigned char)(q->id >> 8);
    m[1] = (unsigned char)q->id;
    m[28] = (unsigned char)qtype;
    return dns_handle_outgoing(q->local, q->lport, q->res, q->rport, (char *)m, 31, (uint8_t)q->v6, now);
}

static void hold_fresh(void) {
    dns_reset_for_test();
    dns_set_clean(g_clean[0], g_cport, g_clean6, g_cport);
    dns_set_hold(1);
}

/* The follow-up rules: NXDOMAIN only, misses, Karn, EWMA, size cap. */
static void test_hold_rules(void) {
    hq q;
    unsigned short id = 0;
    uint64_t t = T + 300000;
    unsigned port = 30000;

    /* 1. only NXDOMAIN is held: NODATA, SERVFAIL, REFUSED, FORMERR, NOTIMP
     *    are delivered at once for A, AAAA and HTTPS (65) questions */
    hold_fresh();
    {
        static const int rc[] = { 0, 1, 2, 4, 5 }, qt[] = { 1, 28, 65 };
        for (unsigned i = 0; i < sizeof(rc) / sizeof(rc[0]); i++)
            for (unsigned k = 0; k < sizeof(qt) / sizeof(qt[0]); k++) {
                char msg[64];
                hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, (unsigned short)(0x2000 + i * 8 + k));
                EXPECT(hq_ask_type(&q, qt[k], t), "never: tracked");
                snprintf(msg, sizeof(msg), "never: rcode %d, type %d delivered at once", rc[i], qt[k]);
                EXPECT(hq_clean(&q, rc[i], NULL, t + 5) == DNS_IN_REWRITE, msg);
            }
        EXPECT(dns_hold_next_due() == UINT64_MAX, "never: nothing held");
        /* and NXDOMAIN for each of the three types is */
        for (unsigned k = 0; k < sizeof(qt) / sizeof(qt[0]); k++) {
            hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, (unsigned short)(0x2100 + k));
            EXPECT(hq_ask_type(&q, qt[k], t), "nx: tracked");
            EXPECT(hq_clean(&q, 3, NULL, t + 5) == DNS_IN_HOLD, "nx: NXDOMAIN held whatever the type");
        }
        EXPECT(drain() == 3, "nx: drained");
    }

    /* 2. the reviewer's case: a router answers A in 20 ms and drops HTTPS
     *    (65) / AAAA questions; the clean resolver answers NODATA in 40 ms:
     *    50 of 50 delivered at once, nothing held */
    hold_fresh();
    t += 10000;
    for (int i = 0; i < 50; i++) {
        hq a, h;
        uint64_t ti = t + (uint64_t)i * 100;
        hq_init(&a, "192.168.1.10", "192.168.1.1", (unsigned short)port++, (unsigned short)(0x2200 + i));
        hq_init(&h, "192.168.1.10", "192.168.1.1", (unsigned short)port++, (unsigned short)(0x2300 + i));
        EXPECT(hq_ask_type(&a, 1, ti) && hq_ask_type(&h, i % 2 ? 65 : 28, ti), "drop: tracked");
        EXPECT(hq_sys(&a, 0, "192.168.1.30", ti + 20) == DNS_IN_PASS, "drop: A from the router");
        EXPECT(hq_clean(&h, 0, NULL, ti + 40) == DNS_IN_REWRITE, "drop: clean NODATA for HTTPS/AAAA at once");
        EXPECT(!take(ti + 99, NULL), "drop: nothing ever due");
    }
    EXPECT(dns_hold_next_due() == UINT64_MAX, "drop: nothing held");

    /* 3. the same adapted to NXDOMAIN: a forwarder that answers the names it
     *    knows (A in 20 ms) and drops the ones it does not; the clean resolver
     *    says NXDOMAIN in 40 ms. Three windows, then never again - its
     *    answers to other names do not make it worth waiting for */
    hold_fresh();
    t += 20000;
    {
        int held = 0, at_once = 0;
        for (int i = 0; i < 50; i++) {
            hq a, x;
            uint64_t ti = t + (uint64_t)i * 1000;
            int v;
            hq_init(&a, "192.168.1.10", "203.0.113.53", (unsigned short)port++, (unsigned short)(0x2400 + i));
            hq_init(&x, "192.168.1.10", "203.0.113.53", (unsigned short)port++, (unsigned short)(0x2500 + i));
            EXPECT(hq_ask(&a, ti) && hq_ask(&x, ti), "fwd: tracked");
            EXPECT(hq_sys(&a, 0, "203.0.113.10", ti + 20) == DNS_IN_PASS, "fwd: a known name answered");
            v = hq_clean(&x, 3, NULL, ti + 40);
            if (v == DNS_IN_HOLD) {
                held++;
                EXPECT(i < DNS_HOLD_SILENT || i == 33, "fwd: held: the first three, then the probe 30 s after the last miss");
                EXPECT(!take(ti + 40 + DNS_HOLD_MIN_MS - 1, NULL), "fwd: not early");
                EXPECT(take(ti + 40 + DNS_HOLD_MIN_MS, &id) && id == 0x2500 + i, "fwd: released at the window (srtt 20 -> 250)");
            } else {
                EXPECT(v == DNS_IN_REWRITE, "fwd: otherwise delivered at once");
                at_once++;
            }
        }
        /* misses at t+290, t+1290, t+2290; silent until t+32290: the question
         * at t+33040 is a probe, which runs out (t+33290): silent again */
        EXPECT(held == DNS_HOLD_SILENT + 1 && at_once == 50 - DNS_HOLD_SILENT - 1,
               "fwd: three windows, then one probe per 30 s");
        /* it answers an NXDOMAIN name once (a VPN name after all): back */
        hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x2600);
        EXPECT(hq_ask(&q, t + 60000), "fwd: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 60040) == DNS_IN_REWRITE, "fwd: still silent: at once");
        EXPECT(hq_sys(&q, 0, "203.0.113.11", t + 60100) == DNS_IN_DROP, "fwd: its answer to that name comes late");
        q.id = 0x2601;
        EXPECT(hq_ask(&q, t + 61000), "fwd: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 61040) == DNS_IN_HOLD, "fwd: waited for again");
        EXPECT(hq_sys(&q, 0, "203.0.113.12", t + 61100) == DNS_IN_PASS, "fwd: and it wins");
        /* an answer that came BEFORE the clean NXDOMAIN counts as well */
        for (int i = 0; i < DNS_HOLD_SILENT; i++) {
            hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, (unsigned short)(0x2610 + i));
            EXPECT(hq_ask(&q, t + 62000 + 1000 * (uint64_t)i), "fwd2: tracked");
            EXPECT(hq_clean(&q, 3, NULL, t + 62010 + 1000 * (uint64_t)i) == DNS_IN_HOLD, "fwd2: held");
            EXPECT(take(dns_hold_next_due(), NULL), "fwd2: ran out");
        }
        hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x2620);
        EXPECT(hq_ask(&q, t + 70000), "fwd2: tracked");
        EXPECT(hq_sys(&q, 3, NULL, t + 70005) == DNS_IN_DROP, "fwd2: the resolver's NXDOMAIN first");
        EXPECT(hq_clean(&q, 3, NULL, t + 70040) == DNS_IN_REWRITE, "fwd2: clean NXDOMAIN at once (asked already answered)");
        q.id = 0x2621;
        EXPECT(hq_ask(&q, t + 71000), "fwd2: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 71040) == DNS_IN_HOLD, "fwd2: it answers unknown names: waited for again");
        EXPECT(drain() == 1, "fwd2: drained");
    }

    /* 4. forced releases are not misses (M8): two misses, then a replaced
     *    question, a forged answer and a shutdown release, then one more
     *    miss makes three */
    hold_fresh();
    t += 100000;
    {
        uint32_t other[4] = { 0 };
        inet_pton(AF_INET, "198.51.100.77", other);
        for (int i = 0; i < 2; i++) {
            hq_init(&q, "192.168.1.10", "198.51.100.70", (unsigned short)port++, (unsigned short)(0x2700 + i));
            EXPECT(hq_ask(&q, t), "m8: tracked");
            EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "m8: held");
            EXPECT(take(t + 10 + DNS_HOLD_DEF_MS, NULL), "m8: a miss");
            t += 1000;
        }
        for (int i = 0; i < 4; i++) {
            hq_init(&q, "192.168.1.10", "198.51.100.70", (unsigned short)port++, (unsigned short)(0x2710 + i));
            EXPECT(hq_ask(&q, t), "m8: tracked");
            EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "m8: still held after forced releases");
            EXPECT(hq_ask_to(&q, other, q.rport, t + 20), "m8: the question replaced");
            EXPECT(take(t + 20, NULL), "m8: forced release");
            t += 1000;
        }
        hq_init(&q, "192.168.1.10", "198.51.100.70", (unsigned short)port++, 0x2720);
        EXPECT(hq_ask(&q, t), "m8: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "m8: held");
        EXPECT(take(UINT64_MAX, NULL), "m8: shutdown release");
        t += 1000;
        hq_init(&q, "192.168.1.10", "198.51.100.70", (unsigned short)port++, 0x2721);
        EXPECT(hq_ask(&q, t), "m8: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "m8: two misses only: held");
        EXPECT(take(t + 10 + DNS_HOLD_DEF_MS, NULL), "m8: the third miss");
        t += 1000;
        hq_init(&q, "192.168.1.10", "198.51.100.70", (unsigned short)port++, 0x2722);
        EXPECT(hq_ask(&q, t), "m8: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_REWRITE, "m8: three misses: silent");
    }

    /* 5. a detached hold does not end the new question's race (M19) */
    hold_fresh();
    t += 100000;
    {
        uint32_t other[4] = { 0 };
        hq n2;
        inet_pton(AF_INET, "203.0.113.54", other);
        hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x2800);
        EXPECT(hq_ask(&q, t), "m19: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "m19: held");
        EXPECT(hq_ask_to(&q, other, q.rport, t + 20), "m19: same socket and id to another resolver");
        EXPECT(take(t + 20, &id) && id == 0x2800, "m19: the old answer released");
        n2 = q;
        memcpy(n2.res, other, sizeof(other));
        EXPECT(hq_sys(&n2, 0, "203.0.113.20", t + 40) == DNS_IN_PASS, "m19: the new question's race is still open");
    }

    /* 6. EWMA (M10) and Karn: answers after 100, 200, 400 ms give windows of
     *    500 (no sample), 400, 475, 679 ms; an answer to a retransmitted
     *    question gives no sample */
    hold_fresh();
    t += 100000;
    {
        static const unsigned ans[] = { 100, 200, 400 };
        static const unsigned win[] = { 500, 400, 475, 679 };
        for (int i = 0; i < 4; i++) {
            char msg[64];
            hq_init(&q, "192.168.1.10", "198.51.100.80", (unsigned short)port++, (unsigned short)(0x2900 + i));
            EXPECT(hq_ask(&q, t), "ewma: tracked");
            EXPECT(hq_clean(&q, 3, NULL, t + 1) == DNS_IN_HOLD, "ewma: held");
            snprintf(msg, sizeof(msg), "ewma: window %u ms", win[i]);
            EXPECT(dns_hold_next_due() == t + 1 + win[i], msg);
            if (i < 3) EXPECT(hq_sys(&q, 0, "203.0.113.40", t + ans[i]) == DNS_IN_PASS, "ewma: answered");
            else EXPECT(drain() == 1, "ewma: drained");
            t += 2000;
        }
        /* retransmitted after 1 s, answered 50 ms later: no sample */
        hq_init(&q, "192.168.1.10", "198.51.100.80", (unsigned short)port++, 0x2910);
        EXPECT(hq_ask(&q, t), "karn: tracked");
        EXPECT(hq_ask(&q, t + 1000), "karn: retransmitted");
        EXPECT(hq_sys(&q, 0, "203.0.113.40", t + 1050) == DNS_IN_PASS, "karn: answered");
        t += 2000;
        hq_init(&q, "192.168.1.10", "198.51.100.80", (unsigned short)port++, 0x2911);
        EXPECT(hq_ask(&q, t), "karn: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 1) == DNS_IN_HOLD, "karn: held");
        EXPECT(dns_hold_next_due() == t + 1 + 679, "karn: the window did not change");
        EXPECT(drain() == 1, "karn: drained");
    }

    /* 7. the size cap (M15): DNS payload + 68 <= DNS_HOLD_PKT */
    hold_fresh();
    t += 100000;
    {
        static unsigned char m[DNS_HOLD_PKT];
        conntrack_info_t ci;
        unsigned fit = DNS_HOLD_PKT - 68;
        hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x2a00);
        EXPECT(hq_ask(&q, t), "cap: tracked");
        EXPECT(dns_handle_incoming_hybrid(q.local, q.lport, g_clean, g_cport, (char *)m,
                                          (unsigned)hq_padded(m, &q, 3, fit + 1), &ci, 0, t + 5) == DNS_IN_REWRITE,
               "cap: one byte too large: delivered at once");
        q.id = 0x2a01;
        EXPECT(hq_ask(&q, t), "cap: tracked");
        EXPECT(dns_handle_incoming_hybrid(q.local, q.lport, g_clean, g_cport, (char *)m,
                                          (unsigned)hq_padded(m, &q, 3, fit), &ci, 0, t + 5) == DNS_IN_HOLD,
               "cap: exactly fitting: held");
        EXPECT(dns_hold_put(m, fit + 48, &q.lport, sizeof(q.lport)) == 1, "cap: stored");
        {
            unsigned len = 0, mlen = 0;
            uint16_t meta = 0;
            EXPECT(dns_hold_take_due(UINT64_MAX, held_pkt, sizeof(held_pkt), &len, &meta, sizeof(meta), &mlen) &&
                   len == fit + 48, "cap: comes back whole");
        }
    }
    /* 8. silence wears off (a VPN that stalled for a moment): three run-outs
     *    make it silent; a VPN name inside 30 s is delivered at once; 30 s
     *    after the last miss the next NXDOMAIN is a probe with the shortest
     *    window, and the VPN answer wins */
    hold_fresh();
    t += 100000;
    {
        uint64_t last = 0;
        for (int i = 0; i < DNS_HOLD_SILENT; i++) {
            hq_init(&q, "192.168.1.10", "10.8.0.1", (unsigned short)port++, (unsigned short)(0x2b00 + i));
            EXPECT(hq_ask(&q, t), "probe: tracked");
            EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "probe: held");
            last = t + 10 + DNS_HOLD_DEF_MS;
            EXPECT(take(last, NULL), "probe: ran out");
            t += 1000;
        }
        hq_init(&q, "192.168.1.10", "10.8.0.1", (unsigned short)port++, 0x2b10);
        EXPECT(hq_ask(&q, last + DNS_HOLD_SILENT_MS - 20), "probe: tracked");
        EXPECT(hq_clean(&q, 3, NULL, last + DNS_HOLD_SILENT_MS - 1) == DNS_IN_REWRITE,
               "probe: 1 ms before the 30 s are over: delivered at once");
        hq_init(&q, "192.168.1.10", "10.8.0.1", (unsigned short)port++, 0x2b11);
        EXPECT(hq_ask(&q, last + DNS_HOLD_SILENT_MS - 5), "probe: tracked");
        EXPECT(hq_clean(&q, 3, NULL, last + DNS_HOLD_SILENT_MS) == DNS_IN_HOLD, "probe: after 30 s: held again");
        EXPECT(dns_hold_next_due() == last + DNS_HOLD_SILENT_MS + DNS_HOLD_MIN_MS, "probe: with the shortest window");
        EXPECT(hq_sys(&q, 0, "10.8.1.5", last + DNS_HOLD_SILENT_MS + 120) == DNS_IN_PASS, "probe: the VPN answer wins");
        EXPECT(drain() == 0, "probe: nothing delivered from the hold");
        /* it answered an NXDOMAIN question: no longer silent, the normal window */
        hq_init(&q, "192.168.1.10", "10.8.0.1", (unsigned short)port++, 0x2b12);
        t = last + DNS_HOLD_SILENT_MS + 1000;
        EXPECT(hq_ask(&q, t), "probe: tracked");
        EXPECT(hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "probe: held as usual");
        EXPECT(dns_hold_next_due() == t + 10 + 3 * 125 + 100, "probe: the window from its srtt (125 ms) again");
        EXPECT(drain() == 1, "probe: drained");
    }
    /* a dead resolver: exactly one 250 ms hold per 30 s, nothing longer */
    hold_fresh();
    t += 100000;
    {
        uint64_t last = 0;
        int probes = 0, wrong = 0;
        for (int i = 0; i < DNS_HOLD_SILENT; i++) {
            hq_init(&q, "192.168.1.10", "10.9.0.1", (unsigned short)port++, (unsigned short)(0x2c00 + i));
            EXPECT(hq_ask(&q, t) && hq_clean(&q, 3, NULL, t + 10) == DNS_IN_HOLD, "dead: held");
            last = t + 10 + DNS_HOLD_DEF_MS;
            EXPECT(take(last, NULL), "dead: ran out");
            t += 1000;
        }
        for (int k = 0; k < 120; k++) {                   /* a nonexistent name every second for 2 minutes */
            uint64_t tk = t + (uint64_t)k * 1000;
            int v;
            hq_init(&q, "192.168.1.10", "10.9.0.1", (unsigned short)(port + (unsigned)k), (unsigned short)(0x2d00 + k));
            EXPECT(hq_ask(&q, tk), "dead: tracked");
            v = hq_clean(&q, 3, NULL, tk + 10);
            if (v == DNS_IN_HOLD) {
                probes++;
                if (tk + 10 - last < DNS_HOLD_SILENT_MS || dns_hold_next_due() != tk + 10 + DNS_HOLD_MIN_MS) wrong++;
                EXPECT(take(tk + 10 + DNS_HOLD_MIN_MS, NULL), "dead: the probe ran out");
                last = tk + 10 + DNS_HOLD_MIN_MS;
            } else if (v != DNS_IN_REWRITE || tk + 10 - last >= DNS_HOLD_SILENT_MS) {
                wrong++;
            }
        }
        port += 120;
        EXPECT(!wrong, "dead: a probe exactly when 30 s have passed since the last miss, with 250 ms");
        /* last miss at +2510; probes at +33010, +64010, +95010 (each 30 s
         * after the previous probe ran out): three in 120 s */
        EXPECT(probes == 3, "dead: three 250 ms probes in 120 s (one per 30 s)");
    }

    /* 9. a retransmission refreshes the question's send time (K2): the clean
     *    answer 6.5 s after the first send, 1.5 s after the retransmission,
     *    still belongs to it */
    hold_fresh();
    t += 100000;
    hq_init(&q, "192.168.1.10", "203.0.113.53", (unsigned short)port++, 0x2e00);
    EXPECT(hq_ask(&q, t), "k2: tracked");
    EXPECT(hq_ask(&q, t + 5000), "k2: retransmitted");
    EXPECT(hq_clean(&q, 3, NULL, t + 6500) == DNS_IN_HOLD, "k2: the clean answer still finds the question");
    EXPECT(dns_hold_next_due() == t + 6500 + DNS_HOLD_DEF_MS, "k2: the lifetime counts from the retransmission");
    EXPECT(drain() == 1, "k2: drained");

    hold_fresh();
    dns_set_hold(0);
    T = t + 100000;
}

/* --dns-block-ip: a full list says so instead of dropping silently */
static void test_block_list(void) {
    char ip[32];
    int added = 0, r = 1;
    EXPECT(dns_add_block_ip("195.175.254.2") == 1, "built-in again: already listed");
    for (int i = 0; i < 64 && r == 1; i++) {
        snprintf(ip, sizeof(ip), "198.18.0.%d", i + 1);
        r = dns_add_block_ip(ip);
        if (r == 1) added++;
    }
    EXPECT(r == -1, "a full IPv4 list reports -1");
    EXPECT(added == DNS_BLOCK_MAX - 1, "room for 32 IPv4 addresses (built-in + 31; the list was reset with the test state)");
    EXPECT(dns_add_block_ip("198.18.0.1") == 1, "an address already listed is still reported as listed");
    EXPECT(dns_add_block_ip("2001:db8::1") == 1, "IPv6 has its own list");
    {
        unsigned char m[512], a[4];
        inet_pton(AF_INET, ip, a);           /* the one that did not fit */
        EXPECT(!dns_answer_is_forged((char *)m, (unsigned)build(m, 1, 0, 1, a, 4)), "the refused address is not on the list");
        inet_pton(AF_INET, "198.18.0.30", a);
        EXPECT(dns_answer_is_forged((char *)m, (unsigned)build(m, 1, 0, 1, a, 4)), "a listed address is");
    }
}

/* ================= one question, one table entry ================= */
/* dns.c's slot hash (FNV-1a over address, port, transaction id; 2048 slots),
 * so a test can make two questions share a home slot. */
static unsigned test_slot(const uint32_t ip[4], uint16_t port, uint16_t txid, int v6) {
    uint32_t h = 2166136261u;
    const unsigned char *p = (const unsigned char *)ip;
    for (int i = 0; i < (v6 ? 16 : 4); i++) h = (h ^ p[i]) * 16777619u;
    h = (h ^ port) * 16777619u;
    h = (h ^ txid) * 16777619u;
    return h & 2047u;
}

/* A retransmitted question must find its own live entry even when an
 * expired entry sits before it in the probe run. Before 2.2.0 the
 * retransmission took the expired slot: a second entry for the same
 * question, the real answer matched the new one, and the clean NXDOMAIN held
 * for the old one was still delivered after it - and the resolver was
 * charged a miss it did not cause. */
static void test_retx_slot(void) {
    hq a, b;
    uint64_t t;
    unsigned s;
    int found = 0;
    dns_reset_for_test();
    dns_set_hold(1);
    T += 100000;
    t = T;
    hq_init(&a, "10.0.0.5", "203.0.113.53", 50000, 0x1234);
    hq_init(&b, "10.0.0.5", "203.0.113.53", 0, 0);
    s = test_slot(a.local, a.lport, a.id, 0);
    /* another socket of this machine whose question has the same home slot */
    for (uint32_t p = 1; p < 65536 && !found; p++)
        for (uint32_t id = 0; id < 65536; id += 97)
            if ((uint16_t)p != a.lport && test_slot(b.local, (uint16_t)p, (uint16_t)id, 0) == s) {
                b.lport = (uint16_t)p;
                b.id = (unsigned short)id;
                found = 1;
                break;
            }
    EXPECT(found, "retx: a colliding question exists");
    EXPECT(hq_ask(&b, t), "retx: b takes the home slot");
    EXPECT(hq_ask(&a, t + 5500), "retx: a goes to the next slot");
    EXPECT(hq_clean(&a, 3, NULL, t + 5600) == DNS_IN_HOLD, "retx: the clean NXDOMAIN is held for a");
    /* b has expired; a's retransmission must stay with its live entry */
    EXPECT(hq_ask(&a, t + 6050), "retx: a asked again");
    EXPECT(hq_sys(&a, 0, "203.0.113.10", t + 6080) == DNS_IN_PASS, "retx: the asked resolver's real answer wins");
    EXPECT(drain() == 0, "retx: the held NXDOMAIN is never delivered after the real answer");
    EXPECT(hq_clean(&a, 3, NULL, t + 6090) == DNS_IN_DROP, "retx: a late clean answer is a duplicate");
    /* the retransmission still ends nothing else: a later new question on
     * the same socket with another id is tracked as usual */
    {
        hq c = a;
        c.id = 0x4321;
        EXPECT(hq_ask(&c, t + 6100), "retx: another question of the socket is tracked");
        EXPECT(hq_sys(&c, 0, "203.0.113.11", t + 6120) == DNS_IN_PASS, "retx: and answered");
    }
    /* a live entry that is a different question (other resolver) is replaced
     * in place, never duplicated */
    {
        hq d = a;
        d.id = 0x5555;
        d.lport = htons(50001);
        EXPECT(hq_ask(&d, t + 7000), "retx: d asked");
        EXPECT(hq_clean(&d, 3, NULL, t + 7010) == DNS_IN_HOLD, "retx: d's clean NXDOMAIN held");
        inet_pton(AF_INET, "198.51.100.53", d.res);
        EXPECT(hq_ask(&d, t + 7020), "retx: d asked again, of another resolver");
        EXPECT(take(t + 7020, NULL), "retx: the replaced question's held answer is due at once");
        EXPECT(drain() == 0, "retx: exactly once");
    }
    dns_set_hold(0);
}

int main(void) {
    unsigned char m[512];
    unsigned char blk[4] = { 195, 175, 254, 2 }, real[4] = { 162, 159, 137, 232 }, lo[4] = { 127, 0, 0, 1 };
    unsigned char v6blk[16], v6real[16];
    int n;
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    inet_pton(AF_INET6, "2a01:358:4014:a00::3", v6blk);
    inet_pton(AF_INET6, "2606:4700::6810:84e5", v6real);
    dns_set_hybrid(1);

    n = build(m, 1, 0, 1, blk, 4);    EXPECT(dns_answer_is_forged((char *)m, (unsigned)n), "BTK block page is forged");
    n = build(m, 1, 0, 1, real, 4);   EXPECT(!dns_answer_is_forged((char *)m, (unsigned)n), "real A is clean");
    n = build(m, 1, 0, 1, lo, 4);     EXPECT(dns_answer_is_forged((char *)m, (unsigned)n), "loopback is forged");
    n = build(m, 1, 3, 1, NULL, 0);   EXPECT(dns_answer_is_forged((char *)m, (unsigned)n), "NXDOMAIN untrusted");
    n = build(m, 1, 0, 28, v6blk, 16); EXPECT(dns_answer_is_forged((char *)m, (unsigned)n), "IPv6 block page forged");
    n = build(m, 1, 0, 28, v6real, 16); EXPECT(!dns_answer_is_forged((char *)m, (unsigned)n), "real AAAA clean");
    n = build(m, 1, 0, 28, NULL, 0);  EXPECT(!dns_answer_is_forged((char *)m, (unsigned)n), "empty NOERROR clean");
    EXPECT(dns_add_block_ip("10.1.2.3") == 1 && dns_add_block_ip("nonsense") == 0, "block ip parsing");
    m[12] = 0xC0; m[13] = 0xFF;       /* broken pointer must not crash */
    (void)dns_answer_is_forged((char *)m, 20);

    /* Hybrid race: query from 192.168.1.10:5000 to 192.168.1.1:53, clean = 94.140.14.140:5353 */
    {
        uint32_t local[4] = { 0 }, isp[4] = { 0 }, clean[4] = { 0 }, v6[4] = { 0 };
        uint16_t lport = htons(5000), p53 = htons(53), cport = htons(5353);
        conntrack_info_t ci;
        unsigned char q[64] = { 0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0,
                                7, 'd', 'i', 's', 'c', 'o', 'r', 'd', 3, 'c', 'o', 'm', 0, 0, 1, 0, 1 };
        inet_pton(AF_INET, "192.168.1.10", local);
        inet_pton(AF_INET, "192.168.1.1", isp);
        inet_pton(AF_INET, "94.140.14.140", clean);
        dns_set_clean(clean[0], cport, v6, 0);

        /* 1) ISP answers first with a clean answer -> passes, clean answer later dropped */
        EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "query tracked");
        n = build(m, 0x1234, 0, 1, real, 4);
        EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_PASS, "clean ISP answer passes");
        EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP, "late duplicate dropped");

        /* 2) ISP forges -> dropped, clean answer rewritten to look like the ISP */
        EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "query re-tracked on same port");
        n = build(m, 0x1234, 0, 1, blk, 4);
        EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP, "forged ISP answer dropped");
        n = build(m, 0x1234, 0, 1, real, 4);
        EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE, "clean answer rewritten");
        EXPECT(ci.dstip[0] == isp[0] && ci.dstport == p53 && ci.srcport == lport, "rewrite targets original resolver");

        /* 2b) a clean-looking answer from a third address neither wins the race
         *     nor counts as trusted; the real resolver's answer still passes */
        {
            uint32_t other[4] = { 0 };
            inet_pton(AF_INET, "10.9.9.9", other);
            EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for 2b");
            n = build(m, 0x1234, 0, 1, real, 4);
            EXPECT(dns_handle_incoming_hybrid(local, lport, other, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_PASS_OTHER,
                   "third-party answer is untrusted");
            EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_PASS,
                   "resolver answer still wins after a third-party one");
            /* query tracking used without redirection */
            EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for match");
            EXPECT(dns_answer_matches(local, lport, isp, p53, (char *)m, (unsigned)n, 0, T), "answer matches its query");
            EXPECT(!dns_answer_matches(local, lport, other, p53, (char *)m, (unsigned)n, 0, T), "other sender does not match");
            /* malformed answers are never trusted */
            n = build(m, 0x1234, 0, 1, real, 4);
            EXPECT(dns_answer_is_forged((char *)m, (unsigned)n - 2), "truncated answer is untrusted");
        }

        /* 2c) a name that does not exist: the network's NXDOMAIN is held back
         *     (it may be censorship), the clean resolver's NXDOMAIN gets through
         *     at once instead of the program waiting for a timeout */
        EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for 2c");
        n = build(m, 0x1234, 3, 1, NULL, 0);
        EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
               "network NXDOMAIN held back");
        EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE,
               "clean NXDOMAIN delivered");
        EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
               "clean duplicate dropped");
        /* a LAN-style name whose real answer is a private address */
        EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for private");
        {
            unsigned char lan[4] = { 192, 168, 1, 50 };
            n = build(m, 0x1234, 0, 1, lan, 4);
        }
        EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE,
               "clean private answer delivered");

        /* 3) wrong transaction ID is not ours */
        EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked again");
        n = build(m, 0x9999, 0, 1, real, 4);
        EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_NOT_OURS, "foreign txid ignored");

        /* 4) local names: a resolver on the LAN/VPN answers with LAN addresses */
        {
            static const struct { const char *resolver, *answer, *what; } ok[] = {
                { "192.168.1.1", "192.168.1.20",  "router answers a LAN name" },
                { "10.8.0.1",    "10.0.0.20",     "VPN resolver answers an intranet name" },
                { "172.20.0.53", "172.20.4.4",    "172.16/12 resolver and answer" },
                { "192.168.1.1", "169.254.10.10", "link-local answer from a LAN resolver" },
            };
            for (unsigned i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) {
                uint32_t res[4] = { 0 };
                unsigned char a[4];
                inet_pton(AF_INET, ok[i].resolver, res);
                inet_pton(AF_INET, ok[i].answer, a);
                EXPECT(dns_handle_outgoing(local, lport, res, p53, (char *)q, 29, 0, T), "tracked for local name");
                n = build(m, 0x1234, 0, 1, a, 4);
                EXPECT(dns_handle_incoming_hybrid(local, lport, res, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_PASS, ok[i].what);
                n = build(m, 0x1234, 3, 1, NULL, 0);
                EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
                       "clean NXDOMAIN after a local answer is a late duplicate");
            }
        }
        /* 4b) a LAN resolver still cannot pass a block page, a block-listed
         *     private address (--dns-block-ip 10.1.2.3 above), loopback,
         *     0.0.0.0 or multicast: dropped, the clean answer is rewritten */
        {
            static const char *bad[] = { "195.175.254.2", "10.1.2.3", "127.0.0.1", "0.0.0.0", "224.0.0.251" };
            for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
                unsigned char a[4];
                inet_pton(AF_INET, bad[i], a);
                EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for 4b");
                n = build(m, 0x1234, 0, 1, a, 4);
                EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
                       bad[i]);
                n = build(m, 0x1234, 0, 1, real, 4);
                EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE,
                       "clean answer rewritten after a LAN resolver's forged one");
                EXPECT(ci.dstip[0] == isp[0] && ci.dstport == p53, "rewrite targets the LAN resolver");
            }
        }
        /* 4c) a LAN resolver's NXDOMAIN is still held back (the router may
         *     forward the ISP's censorship); the clean NXDOMAIN gets through */
        EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for 4c");
        n = build(m, 0x1234, 3, 1, NULL, 0);
        EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
               "LAN resolver NXDOMAIN held back");
        EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE,
               "clean NXDOMAIN delivered after a LAN NXDOMAIN");
        /* 4d) malformed answers from a LAN resolver are still dropped */
        {
            unsigned char lan[4] = { 192, 168, 1, 20 };
            EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for 4d");
            n = build(m, 0x1234, 0, 1, lan, 4);
            EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n - 2, &ci, 0, T) == DNS_IN_DROP,
                   "truncated LAN answer dropped");
            /* the public check itself is unchanged: a private address is
             * forged when the sender is unknown (payment learning relies on it) */
            EXPECT(dns_answer_is_forged((char *)m, (unsigned)n), "private address forged without a resolver context");
            /* 4e) a third party on the LAN answering with a LAN address is
             *     neither trusted nor delivered (unchanged) */
            {
                uint32_t other[4] = { 0 };
                inet_pton(AF_INET, "192.168.1.2", other);
                EXPECT(dns_handle_incoming_hybrid(local, lport, other, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
                       "third-party LAN answer still dropped");
            }
        }
        /* 4f) a public asked resolver answering with a private address: as
         *     before, the answer is treated as forged (dropped) and the clean
         *     resolver's answer is rewritten in its place */
        {
            uint32_t pub[4] = { 0 };
            unsigned char lan[4] = { 192, 168, 1, 20 };
            inet_pton(AF_INET, "195.175.39.39", pub);
            EXPECT(dns_handle_outgoing(local, lport, pub, p53, (char *)q, 29, 0, T), "tracked for 4f");
            n = build(m, 0x1234, 0, 1, lan, 4);
            EXPECT(dns_handle_incoming_hybrid(local, lport, pub, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
                   "public resolver's private answer dropped");
            n = build(m, 0x1234, 3, 1, NULL, 0);
            EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE,
                   "clean answer rewritten after a public resolver's private one");
            EXPECT(ci.dstip[0] == pub[0], "rewrite targets the public resolver");
        }
        /* 4g) the check uses the address the question went to, not the
         *     packet's claimed source: a public question cannot be answered
         *     with a LAN address by a LAN host claiming to be the resolver */
        {
            uint32_t pub[4] = { 0 };
            unsigned char lan[4] = { 192, 168, 1, 20 };
            inet_pton(AF_INET, "8.8.8.8", pub);
            EXPECT(dns_handle_outgoing(local, lport, pub, p53, (char *)q, 29, 0, T), "tracked for 4g");
            n = build(m, 0x1234, 0, 1, lan, 4);
            EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
                   "LAN sender cannot answer a public question with a LAN address");
            EXPECT(dns_handle_incoming_hybrid(local, lport, pub, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
                   "public resolver's LAN answer still dropped");
        }
        /* 4h) a CGNAT resolver (100.64/10) is usually the carrier's own one:
         *     strict - its private answer is dropped, the clean one rewritten */
        {
            uint32_t cg[4] = { 0 };
            inet_pton(AF_INET, "100.64.0.1", cg);
            lan_answer_case(local, lport, cg, clean, cport, q, 0, 0, "CGNAT resolver answers a LAN name");
            EXPECT(dns_handle_outgoing(local, lport, cg, p53, (char *)q, 29, 0, T), "tracked for 4h");
            n = build(m, 0x1234, 0, 1, real, 4);
            EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE &&
                   ci.dstip[0] == cg[0], "rewrite targets the CGNAT resolver");
        }
        /* 4i) port check: the question went to 192.168.1.1:53; an answer from
         *     192.168.1.1:5353 is not the asked resolver but a third party, so
         *     the strict check applies: its LAN address makes it DNS_IN_DROP,
         *     the race is not ended and the clean answer is rewritten */
        {
            unsigned char lan[4] = { 192, 168, 1, 20 };
            uint16_t p5353 = htons(5353);
            EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for 4i");
            n = build(m, 0x1234, 0, 1, lan, 4);
            EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p5353, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
                   "LAN answer from the resolver's address but another port dropped");
            n = build(m, 0x1234, 0, 1, real, 4);
            EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE,
                   "race not ended by the wrong-port answer: clean answer rewritten");
            EXPECT(ci.dstip[0] == isp[0] && ci.dstport == p53, "rewrite targets 192.168.1.1:53");
        }
        /* 4j) range edges of the local-resolver test, each answering 192.168.1.20 */
        {
            static const struct { const char *resolver; int accepted; } edge[] = {
                { "172.15.0.1", 0 }, { "172.32.0.1", 0 }, { "169.253.0.1", 0 },
                { "100.63.255.255", 0 }, { "100.64.0.1", 0 }, { "100.127.255.254", 0 }, { "100.128.0.1", 0 },
                { "172.16.0.1", 1 }, { "172.31.255.254", 1 }, { "169.254.1.1", 1 }, { "127.0.0.1", 1 },
            };
            for (unsigned i = 0; i < sizeof(edge) / sizeof(edge[0]); i++) {
                uint32_t res[4] = { 0 };
                inet_pton(AF_INET, edge[i].resolver, res);
                lan_answer_case(local, lport, res, clean, cport, q, 0, edge[i].accepted, edge[i].resolver);
            }
        }
        /* 4k) mixed answer from a LAN resolver: a LAN address and the block
         *     page in one message -> dropped, the clean answer rewritten */
        {
            unsigned char lan[4] = { 192, 168, 1, 20 };
            EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for 4k");
            n = build2(m, 0x1234, lan, blk);
            EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_DROP,
                   "LAN address plus block page from a LAN resolver dropped");
            n = build(m, 0x1234, 0, 1, real, 4);
            EXPECT(dns_handle_incoming_hybrid(local, lport, clean, cport, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_REWRITE,
                   "clean answer rewritten after a mixed answer");
            /* the second record is really parsed: two LAN addresses pass */
            EXPECT(dns_handle_outgoing(local, lport, isp, p53, (char *)q, 29, 0, T), "tracked for 4k2");
            n = build2(m, 0x1234, lan, lan);
            EXPECT(dns_handle_incoming_hybrid(local, lport, isp, p53, (char *)m, (unsigned)n, &ci, 0, T) == DNS_IN_PASS,
                   "two LAN addresses from a LAN resolver pass");
        }
    }

    /* 5) IPv6: ULA / link-local resolvers and answers */
    {
        uint32_t local6[4], res6[4], ll6[4], pub6[4], clean6[4], clean4 = 0;
        uint16_t lport = htons(5001), p53 = htons(53), cport = htons(5353);
        conntrack_info_t ci;
        unsigned char ula[16], lla[16];
        unsigned char q[64] = { 0x43, 0x21, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0,
                                7, 'd', 'i', 's', 'c', 'o', 'r', 'd', 3, 'c', 'o', 'm', 0, 0, 28, 0, 1 };
        inet_pton(AF_INET6, "fd00::10", local6);
        inet_pton(AF_INET6, "fd00::1", res6);
        inet_pton(AF_INET6, "fe80::1", ll6);
        inet_pton(AF_INET6, "2001:4860:4860::8888", pub6);
        inet_pton(AF_INET6, "2a10:50c0::ad1:ff", clean6);
        inet_pton(AF_INET6, "fd00::20", ula);
        inet_pton(AF_INET6, "fe80::20", lla);
        inet_pton(AF_INET, "94.140.14.140", &clean4);
        dns_set_clean(clean4, cport, clean6, cport);

        /* Regression guards: the next two cases (ULA and link-local AAAA from
         * a ULA / link-local resolver) also passed before the local-resolver
         * rule - bad_v6 never rejected those addresses. */
        EXPECT(dns_handle_outgoing(local6, lport, res6, p53, (char *)q, 29, 1, T), "v6 tracked");
        n = build(m, 0x4321, 0, 28, ula, 16);
        EXPECT(dns_handle_incoming_hybrid(local6, lport, res6, p53, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_PASS,
               "ULA resolver answers a ULA address");
        EXPECT(dns_handle_incoming_hybrid(local6, lport, clean6, cport, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_DROP,
               "v6 clean late duplicate dropped");

        EXPECT(dns_handle_outgoing(local6, lport, ll6, p53, (char *)q, 29, 1, T), "v6 tracked link-local");
        n = build(m, 0x4321, 0, 28, lla, 16);
        EXPECT(dns_handle_incoming_hybrid(local6, lport, ll6, p53, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_PASS,
               "link-local resolver answers a link-local address");

        /* an IPv4 private address in an A answer carried over IPv6 from a ULA resolver */
        EXPECT(dns_handle_outgoing(local6, lport, res6, p53, (char *)q, 29, 1, T), "v6 tracked for A");
        {
            unsigned char lan[4] = { 192, 168, 1, 20 };
            n = build(m, 0x4321, 0, 1, lan, 4);
        }
        EXPECT(dns_handle_incoming_hybrid(local6, lport, res6, p53, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_PASS,
               "ULA resolver answers a private A record");

        /* IPv6 range edges, each asked resolver answering A 192.168.1.20 */
        {
            static const struct { const char *resolver; int accepted; } edge[] = {
                { "fec0::1", 0 }, { "fe00::1", 0 }, { "::ffff:192.168.1.1", 0 },
                { "fd00::1", 1 }, { "fc00::1", 1 }, { "fe80::1", 1 }, { "febf::1", 1 }, { "::1", 1 },
            };
            for (unsigned i = 0; i < sizeof(edge) / sizeof(edge[0]); i++) {
                uint32_t res[4] = { 0 };
                inet_pton(AF_INET6, edge[i].resolver, res);
                lan_answer_case(local6, lport, res, clean6, cport, q, 1, edge[i].accepted, edge[i].resolver);
            }
        }

        /* block page from a ULA resolver: dropped, clean rewritten */
        EXPECT(dns_handle_outgoing(local6, lport, res6, p53, (char *)q, 29, 1, T), "v6 tracked for block");
        n = build(m, 0x4321, 0, 28, v6blk, 16);
        EXPECT(dns_handle_incoming_hybrid(local6, lport, res6, p53, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_DROP,
               "ULA resolver's IPv6 block page dropped");
        n = build(m, 0x4321, 0, 28, v6real, 16);
        EXPECT(dns_handle_incoming_hybrid(local6, lport, clean6, cport, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_REWRITE,
               "v6 clean answer rewritten");
        EXPECT(!memcmp(ci.dstip, res6, 16) && ci.dstport == p53, "v6 rewrite targets the ULA resolver");

        /* a ULA resolver's NXDOMAIN is still held back */
        EXPECT(dns_handle_outgoing(local6, lport, res6, p53, (char *)q, 29, 1, T), "v6 tracked for NX");
        n = build(m, 0x4321, 3, 28, NULL, 0);
        EXPECT(dns_handle_incoming_hybrid(local6, lport, res6, p53, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_DROP,
               "ULA resolver NXDOMAIN held back");

        /* public IPv6 resolver: unchanged - ULA AAAA was never forged and still
         * passes; a private A record is still forged */
        EXPECT(dns_handle_outgoing(local6, lport, pub6, p53, (char *)q, 29, 1, T), "v6 tracked public");
        n = build(m, 0x4321, 0, 28, ula, 16);
        EXPECT(dns_handle_incoming_hybrid(local6, lport, pub6, p53, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_PASS,
               "public v6 resolver's ULA answer passes (as before)");
        EXPECT(dns_handle_outgoing(local6, lport, pub6, p53, (char *)q, 29, 1, T), "v6 tracked public A");
        {
            unsigned char lan[4] = { 10, 0, 0, 20 };
            n = build(m, 0x4321, 0, 1, lan, 4);
        }
        EXPECT(dns_handle_incoming_hybrid(local6, lport, pub6, p53, (char *)m, (unsigned)n, &ci, 1, T) == DNS_IN_DROP,
               "public v6 resolver's private A answer dropped (as before)");
    }
    test_hold();
    test_hold_rules();
    test_block_list();
    test_retx_slot();
    printf(fails ? "%d failures\n" : "all passed\n", fails);
    return fails != 0;
}
