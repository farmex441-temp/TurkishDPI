/*
 * Fuzz target: src/engine/dns.c - DNS message checks and the hybrid race.
 *
 * Two modes, chosen by bit 7 of the first byte.
 *
 * RAW (bit 7 clear): hostile bytes. Input: [h0..h13] question answer...
 *   (the question is h13 bytes long)
 *   h0 bit0 hybrid on, bit1 IPv6, bit2 give the answer the question's
 *      transaction id, bit3 the asked resolver is the clean one, bit4 add a
 *      block-page address (h1..h4 as text)
 *   h1..h4 local address word  h5,h6 local port  h7..h10 resolver address
 *   word  h11 resolver port code  h12 the order the three senders answer in
 *   Holding is off here. Asserted: no crash or over-read on any bytes, and the
 *   verdicts are consistent with dns_answer_is_forged / dns_is_dns_packet
 *   (the clean resolver's first answer is REWRITE, later ones DROP, the asked
 *   resolver's first is PASS unless forged, someone else's DROP / PASS_OTHER,
 *   an untracked answer NOT_OURS). This mode checks the parser and the race
 *   against the module's own forged-answer predicate, not against an
 *   independent truth.
 *
 * MODEL (bit 7 set): the harness builds every message itself, so it knows
 *   what each answer is (NXDOMAIN, NODATA, an error rcode, a public, LAN,
 *   block-page or bogon address) and whether it must count as forged, from
 *   the documented rules - dns_answer_is_forged is never asked. Input:
 *   h0 bit0 IPv6, bit1 holding on; then up to 64 events of two bytes
 *   [op | slot << 3] [param]:
 *     op 0 the program asks (slot = socket and transaction id, 6 of them):
 *          resolver param & 3 (0 a LAN resolver, 1 a public VPN-like one,
 *          2 the ISP's, 3 the clean resolver itself), question type
 *          A/AAAA/HTTPS by (param >> 2) % 3
 *     op 1, 6 the clean resolver answers the slot's question (kind = param)
 *     op 2, 7 the asked resolver answers it
 *     op 3 the clock moves on (param + 1) * 8 ms; op 5: (param + 1) * 64 ms
 *     op 4 a third party answers
 *   After every event, everything due is taken out (as the engine does).
 *   An exact model (written from dns.h, "Holding", not from dns.c) predicts
 *   every verdict - when a hold MUST happen and when it must not (NXDOMAIN
 *   only, asked resolver not heard, not silent, not the clean one, window
 *   and lifetime), the windows (srtt EWMA, Karn), the silence rule (misses,
 *   reset only by an answer to an NXDOMAIN question, a 250 ms probe 30 s
 *   after the last miss), forced and timed
 *   releases - and which held answers come out of dns_hold_take_due when, in
 *   order of due time, each exactly once.
 *
 * dns_reset_for_test gives every MODEL input a clean state; RAW inputs share
 * the table (the clock moves on 100 s per input, so earlier questions have
 * expired). Built on Windows (MSVC or MinGW) because dns.c includes
 * winsock/windows.h.
 */
#include <stdio.h>
#include <string.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include "fuzz_common.h"
#include "dns.h"

static uint64_t g_t = 1000000;                 /* the clock handed to dns.c */

static void ip_of(uint32_t out[4], uint32_t w, int v6) {
    memset(out, 0, 16);
    out[0] = w;
    if (v6) { out[1] = w * 2654435761u; out[2] = w ^ 0x5a5a5a5au; out[3] = w + 17u; }
}

/* An independent restatement of "the asked resolver is itself local" (RFC 1918,
 * 169.254/16, 127/8; fc00::/7, fe80::/10, ::1; not CGNAT 100.64/10): written
 * from the documentation in dns.c, deliberately not shared with it. */
static int resolver_local_model(const uint32_t ip[4], int v6) {
    unsigned char a[16];
    memcpy(a, ip, 16);
    if (!v6)
        return a[0] == 10 || a[0] == 127 || (a[0] == 192 && a[1] == 168) ||
               (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 169 && a[1] == 254);
    if ((a[0] & 0xFE) == 0xFC) return 1;
    if (a[0] == 0xFE && (a[1] & 0xC0) == 0x80) return 1;
    for (int i = 0; i < 15; i++) if (a[i]) return 0;
    return a[15] == 1;
}

/* ======================= RAW mode ======================= */
static int raw_input(const uint8_t *data, size_t size) {
    enum { H = 14 };
    if (size < H) return 0;
    const uint8_t *h = data;
    size_t qlen = h[13];
    if (size < H + qlen) return 0;
    const char *q = (const char *)data + H;
    const char *a0 = q + qlen;
    unsigned alen = (unsigned)(size - H - qlen);
    int hybrid = h[0] & 1, v6 = (h[0] >> 1) & 1;
    uint8_t is6 = (uint8_t)v6;
    char abuf[1024];
    unsigned an = alen > sizeof abuf ? (unsigned)sizeof abuf : alen;
    char *a = abuf;
    memcpy(abuf, a0, an);
    alen = an;

    /* message checks that need no state */
    int forged = dns_answer_is_forged(a, alen);
    FUZZ_CHECK(forged == 0 || forged == 1);
    /* (dns_answer_is_forged does not look at the QR bit: a *question* is "not forged"
     * too; every caller gates on dns_is_dns_packet first, as the checks below do) */
    if (alen < 12) FUZZ_CHECK(forged == 1 && !dns_is_dns_packet(a, alen, 0));
    FUZZ_CHECK(dns_is_dns_packet(NULL, 0, 0) == 0 && dns_is_dns_packet(a, alen < 12 ? alen : 11, 1) == 0);
    FUZZ_CHECK(dns_answer_is_forged(NULL, 0) == 1);

    uint32_t local[4], resolver[4], clean[4], clean6[4], other[4];
    ip_of(local, ((uint32_t)h[1] << 24) | ((uint32_t)h[2] << 16) | ((uint32_t)h[3] << 8) | h[4], v6);
    ip_of(resolver, ((uint32_t)h[7] << 24) | ((uint32_t)h[8] << 16) | ((uint32_t)h[9] << 8) | h[10], v6);
    uint16_t lport = (uint16_t)((h[5] << 8) | h[6]), rport = (uint16_t)(h[11] ? h[11] : 53), cport = 5353;
    ip_of(clean, 0x01010101u, v6);
    ip_of(clean6, 0x01010101u, 1);
    ip_of(other, 0x09090909u, v6);
    dns_set_clean(clean[0], cport, clean6, cport);
    dns_set_hybrid(hybrid);
    FUZZ_CHECK(dns_hybrid_enabled() == hybrid);
    dns_set_hold(0);
    g_t += 100000;                                  /* every earlier question has expired */
    FUZZ_CHECK(dns_hold_next_due() == UINT64_MAX);  /* nothing held across inputs */
    if (h[0] & 16) {
        char t[32];
        snprintf(t, sizeof t, "%u.%u.%u.%u", h[1], h[2], h[3], h[4]);
        int added = dns_add_block_ip(t);
        FUZZ_CHECK(added == 1 || added == -1);       /* -1: the list is full, nothing added */
        if (added == 1) {
            /* on the list now: an A answer with this address is forged */
            unsigned char m[] = { 0, 1, 0x81, 0x80, 0, 1, 0, 1, 0, 0, 0, 0, 1, 'a', 0, 0, 1, 0, 1,
                                  0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, h[1], h[2], h[3], h[4] };
            FUZZ_CHECK(dns_answer_is_forged((const char *)m, sizeof m) == 1);
        }
        forged = dns_answer_is_forged(a, alen);          /* the block list may have grown */
    }
    if (h[0] & 8) memcpy(resolver, clean, sizeof resolver), rport = cport;
    if (alen >= 2 && qlen >= 2 && (h[0] & 4)) { a[0] = q[0]; a[1] = q[1]; forged = dns_answer_is_forged(a, alen); }

    /* the question */
    int tracked = dns_handle_outgoing(local, lport, resolver, rport, q, (unsigned)qlen, is6, g_t + 1);
    FUZZ_CHECK(tracked == (dns_is_dns_packet(q, (unsigned)qlen, 1) ? 1 : 0));
    if (!tracked) return 0;
    int same_id = alen >= 2 && (uint8_t)a[0] == (uint8_t)q[0] && (uint8_t)a[1] == (uint8_t)q[1];
    int answer_ok = dns_is_dns_packet(a, alen, 0);
    int ours = same_id && answer_ok;
    {
        int m = dns_answer_matches(local, lport, resolver, rport, a, alen, is6, g_t + 1);
        if (same_id) FUZZ_CHECK(m == answer_ok);
        else if (!answer_ok) FUZZ_CHECK(m == 0);
    }

    conntrack_info_t ci;
    if (!hybrid) {
        memset(&ci, 0xCC, sizeof ci);
        int r = dns_handle_incoming(local, lport, a, alen, &ci, is6, g_t + 1);
        if (same_id) FUZZ_CHECK(r == ours);
        else if (!answer_ok) FUZZ_CHECK(r == 0);
        if (r && same_id) {
            FUZZ_CHECK(ci.is_ipv6 == is6 && ci.srcport == lport && ci.dstport == rport);
            FUZZ_CHECK(ci.srcip[0] == local[0] && ci.dstip[0] == resolver[0]);
            if (v6) FUZZ_CHECK(!memcmp(ci.srcip, local, 16) && !memcmp(ci.dstip, resolver, 16));
        }
        return 0;
    }

    /* the race: three possible senders, in the order h12 says */
    int order[3] = { 0, 1, 2 };                       /* 0 clean, 1 asked resolver, 2 someone else */
    switch (h[12] % 6) {
        case 1: order[0] = 1; order[1] = 0; break;
        case 2: order[0] = 2; order[1] = 0; order[2] = 1; break;
        case 3: order[0] = 1; order[1] = 2; order[2] = 0; break;
        case 4: order[0] = 2; order[1] = 1; order[2] = 0; break;
        case 5: order[0] = 0; order[1] = 2; order[2] = 1; break;
        default: break;
    }
    int answered = 0;
    int asked_is_clean = (h[0] & 8) != 0;
    for (int k = 0; k < 3; k++) {
        int who = order[k], r;
        const uint32_t *rip = who == 0 ? clean : who == 1 ? resolver : other;
        uint16_t rp = who == 0 ? cport : who == 1 ? rport : 53;
        memset(&ci, 0xCC, sizeof ci);
        r = dns_handle_incoming_hybrid(local, lport, rip, rp, a, alen, &ci, is6, g_t + 1);
        FUZZ_CHECK(r >= DNS_IN_NOT_OURS && r <= DNS_IN_PASS_OTHER);   /* holding is off */
        if (!answer_ok) FUZZ_CHECK(r == DNS_IN_NOT_OURS);
        if (!ours) continue;
        int from_clean = who == 0 || (who == 1 && asked_is_clean);
        int is_asked = !from_clean && (who == 1 || (who == 2 && rp == rport && rip[0] == resolver[0]));
        if (from_clean) {
            FUZZ_CHECK(r == (answered ? DNS_IN_DROP : DNS_IN_REWRITE));
            if (r == DNS_IN_REWRITE) {
                FUZZ_CHECK(ci.is_ipv6 == is6 && ci.srcport == lport && ci.dstport == rport && ci.srcip[0] == local[0]);
                if (v6) FUZZ_CHECK(!memcmp(ci.srcip, local, 16) && !memcmp(ci.dstip, resolver, 16));
                answered = 1;
            }
        } else if (is_asked) {
            if (answered) FUZZ_CHECK(r == DNS_IN_DROP);
            else if (!forged) FUZZ_CHECK(r == DNS_IN_PASS);
            else if (resolver_local_model(resolver, v6)) FUZZ_CHECK(r == DNS_IN_PASS || r == DNS_IN_DROP);
            else FUZZ_CHECK(r == DNS_IN_DROP);
            if (r == DNS_IN_PASS) answered = 1;
        } else {
            FUZZ_CHECK(r == (forged ? DNS_IN_DROP : DNS_IN_PASS_OTHER));
        }
    }
    return 0;
}

/* ======================= MODEL mode ======================= */
enum { NSLOT = 6, NRES = 4, CLEAN_RES = 3, TTL = 6000, MAXEV = 64, MAXH = 64 };
enum { K_NX, K_NXA, K_NODATA, K_SERVFAIL, K_REFUSED, K_PUB, K_PUB6, K_LAN, K_BLOCK, K_BOGON,
       K_BLOCK6, K_ULA, K_LOOP6, NKIND };

typedef struct {
    int exists, res, qtype, answered, asked_seen, nx_seen, retx, hold;   /* hold: index into H, -1 none */
    uint64_t at;
} mq;
typedef struct { int used, slot, gen, linked, forced; uint64_t due; } mh;
typedef struct { uint32_t srtt; int misses; uint64_t last_miss; } mr;

static mq Q[NSLOT];
static mh Hd[MAXH];
static mr R[NRES];
static int nh, hold_model;
static uint64_t now_m;
static uint32_t res_ip[NRES][4], local_ip[4], other_ip[4], clean_ip4[4], clean_ip6[4];
static uint16_t res_port[NRES];
static int m_v6;

static void addr(uint32_t out[4], const char *s, int v6) {
    memset(out, 0, 16);
    inet_pton(v6 ? AF_INET6 : AF_INET, s, out);
}

static uint16_t lport_of(int j) { return htons((uint16_t)(30000 + j)); }
static uint16_t txid_of(int j) { return (uint16_t)(0x1000 + j); }

/* Builds an answer of kind k to slot j's question (name a.example). */
static int build_answer(unsigned char *m, int j, int k) {
    static const unsigned char qn[] = { 1, 'a', 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 0 };
    int o = 12, rcode = 0, type = 1, rdlen = 0;
    unsigned char rd[16];
    const char *a = NULL;
    switch (k) {
        case K_NX: rcode = 3; break;
        case K_NXA: rcode = 3; a = "203.0.113.77"; break;
        case K_NODATA: break;
        case K_SERVFAIL: rcode = 2; break;
        case K_REFUSED: rcode = 5; break;
        case K_PUB: a = "203.0.113.77"; break;
        case K_PUB6: a = "2606:4700::1"; break;
        case K_LAN: a = "192.168.1.50"; break;
        case K_BLOCK: a = "195.175.254.2"; break;
        case K_BOGON: a = "0.0.0.0"; break;
        case K_BLOCK6: a = "2a01:358:4014:a00::3"; break;
        case K_ULA: a = "fd00::50"; break;
        default: a = "::1"; break;                       /* K_LOOP6 */
    }
    if (a) {
        type = strchr(a, ':') ? 28 : 1;
        rdlen = type == 28 ? 16 : 4;
        inet_pton(type == 28 ? AF_INET6 : AF_INET, a, rd);
    }
    memset(m, 0, 64);
    m[0] = (unsigned char)(txid_of(j) >> 8); m[1] = (unsigned char)txid_of(j);
    m[2] = 0x81; m[3] = (unsigned char)(0x80 | rcode);
    m[5] = 1; m[7] = a ? 1 : 0;
    memcpy(m + o, qn, sizeof qn); o += (int)sizeof qn;
    m[o++] = 0; m[o++] = (unsigned char)Q[j].qtype; m[o++] = 0; m[o++] = 1;
    if (a) {
        unsigned char rr[] = { 0xC0, 12, 0, (unsigned char)type, 0, 1, 0, 0, 0, 60, 0, (unsigned char)rdlen };
        memcpy(m + o, rr, sizeof rr); o += (int)sizeof rr;
        memcpy(m + o, rd, (size_t)rdlen); o += rdlen;
    }
    return o;
}

/* What the harness put in: forged for the asked resolver (lan_ok: it is local). */
static int kind_forged(int k, int lan_ok) {
    switch (k) {
        case K_NODATA: case K_PUB: case K_PUB6: case K_ULA: return 0;
        case K_LAN: return !lan_ok;
        default: return 1;   /* error rcodes, block pages, 0.0.0.0, ::1 */
    }
}
static int kind_nx(int k) { return k == K_NX || k == K_NXA; }

static int live(int j) { return Q[j].exists && now_m - Q[j].at <= TTL; }

static uint64_t window_of(int r) {
    uint64_t w;
    if (!R[r].srtt) return 500;
    w = 3ull * R[r].srtt + 100;
    return w < 250 ? 250 : w > 1000 ? 1000 : w;
}

static void check_ci(const conntrack_info_t *ci, int j) {
    int r = Q[j].res;
    FUZZ_CHECK(ci->is_ipv6 == (uint8_t)m_v6 && ci->srcport == lport_of(j) && ci->dstport == res_port[r]);
    FUZZ_CHECK(!memcmp(ci->srcip, local_ip, m_v6 ? 16 : 4) && !memcmp(ci->dstip, res_ip[r], m_v6 ? 16 : 4));
}

/* Takes out what dns.c says is due and checks it against the model. */
static void take_due_model(uint64_t at) {
    for (;;) {
        uint8_t pkt[8], meta[4];
        unsigned len = 0, mlen = 0;
        int got = dns_hold_take_due(at, pkt, sizeof pkt, &len, meta, sizeof meta, &mlen);
        uint64_t mindue = UINT64_MAX;
        int any = 0;
        for (int i = 0; i < nh; i++)
            if (Hd[i].used && Hd[i].due <= at) { any = 1; if (Hd[i].due < mindue) mindue = Hd[i].due; }
        FUZZ_CHECK(got == any);
        if (!got) return;
        FUZZ_CHECK(len == 4 && !memcmp(pkt, "HELD", 4) && mlen == 2);
        int i = meta[1];
        FUZZ_CHECK(i < nh && Hd[i].used && Hd[i].slot == meta[0] && Hd[i].due == mindue);
        if (Hd[i].linked) {
            mq *q = &Q[Hd[i].slot];
            q->answered = 1;
            q->hold = -1;
            if (!Hd[i].forced && !q->asked_seen && at != UINT64_MAX) {
                if (R[q->res].misses < 255) R[q->res].misses++;
                R[q->res].last_miss = at;
            }
        }
        Hd[i].used = 0;
    }
}

static void model_ask(int j, int r, int qtype) {
    unsigned char m[64] = { 0, 0, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0,
                            1, 'a', 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 0, 0, 1, 0, 1 };
    mq *q = &Q[j];
    m[0] = (unsigned char)(txid_of(j) >> 8); m[1] = (unsigned char)txid_of(j);
    m[24] = (unsigned char)qtype;
    FUZZ_CHECK(dns_handle_outgoing(local_ip, lport_of(j), res_ip[r], res_port[r], (const char *)m, 27,
                                   (uint8_t)m_v6, now_m) == 1);
    if (live(j) && !q->answered && q->res == r) {
        q->retx = 1;                                  /* a retransmission */
        q->at = now_m;
        return;
    }
    if (q->exists && q->hold >= 0) {                  /* replaced: due now, detached */
        mh *h = &Hd[q->hold];
        h->linked = 0;
        h->forced = 1;
        if (h->due > now_m) h->due = now_m;
    }
    memset(q, 0, sizeof *q);
    q->exists = 1; q->res = r; q->qtype = qtype; q->at = now_m; q->hold = -1;
}

static void model_clean(int j, int k) {
    unsigned char m[64];
    conntrack_info_t ci;
    mq *q = &Q[j];
    int n = build_answer(m, j, k), v, want;
    const uint32_t *cip = m_v6 ? clean_ip6 : clean_ip4;
    v = dns_handle_incoming_hybrid(local_ip, lport_of(j), cip, res_port[CLEAN_RES], (const char *)m, (unsigned)n,
                                   &ci, (uint8_t)m_v6, now_m);
    if (v == DNS_IN_HOLD) {
        uint8_t meta[2] = { (uint8_t)j, (uint8_t)nh };
        FUZZ_CHECK(dns_hold_put("HELD", 4, meta, sizeof meta) == 1);
    }
    if (!live(j)) { FUZZ_CHECK(v == DNS_IN_NOT_OURS); return; }
    if (q->answered) want = DNS_IN_DROP;
    else if (q->hold >= 0) {
        if (kind_nx(k)) want = DNS_IN_DROP;
        else { Hd[q->hold].used = 0; q->hold = -1; q->answered = 1; want = DNS_IN_REWRITE; }
    } else {
        want = DNS_IN_REWRITE;
        if (kind_nx(k)) {
            q->nx_seen = 1;
            if (q->asked_seen) R[q->res].misses = 0;
            /* silent (3 misses) until 30 s after the last one; then a probe
             * with the shortest window */
            int silent = R[q->res].misses >= 3, probe = silent && now_m - R[q->res].last_miss >= 30000;
            if (hold_model && !q->asked_seen && q->res != CLEAN_RES && (!silent || probe)) {
                uint64_t due = now_m + (probe ? 250 : window_of(q->res)), end = q->at + TTL;
                if (due > end) due = end;
                if (due > now_m) {
                    FUZZ_CHECK(nh < MAXH);
                    Hd[nh].used = 1; Hd[nh].slot = j; Hd[nh].gen = nh; Hd[nh].linked = 1; Hd[nh].forced = 0;
                    Hd[nh].due = due;
                    q->hold = nh++;
                    want = DNS_IN_HOLD;
                }
            }
        }
        if (want == DNS_IN_REWRITE) q->answered = 1;
    }
    FUZZ_CHECK(v == want);
    if (v == DNS_IN_REWRITE || v == DNS_IN_HOLD) check_ci(&ci, j);
}

static void model_asked(int j, int k) {
    unsigned char m[64];
    conntrack_info_t ci;
    mq *q = &Q[j];
    int r, n, v, want, forged;
    if (!q->exists) return;                           /* nobody asked yet: nothing to send from */
    r = q->res;
    if (r == CLEAN_RES) { model_clean(j, k); return; } /* the asked one is the clean one */
    n = build_answer(m, j, k);
    v = dns_handle_incoming_hybrid(local_ip, lport_of(j), res_ip[r], res_port[r], (const char *)m, (unsigned)n,
                                   &ci, (uint8_t)m_v6, now_m);
    FUZZ_CHECK(v != DNS_IN_HOLD);
    if (!live(j)) { FUZZ_CHECK(v == DNS_IN_NOT_OURS); return; }
    forged = kind_forged(k, r == 0);
    if (q->nx_seen) R[r].misses = 0;
    if (!q->asked_seen && !q->retx) {
        uint64_t t = now_m - q->at;
        uint32_t s = (uint32_t)(t > TTL ? TTL : t);
        if (!s) s = 1;
        R[r].srtt = R[r].srtt ? (3 * R[r].srtt + s) / 4 : s;
    }
    q->asked_seen = 1;
    if (q->answered) want = DNS_IN_DROP;
    else if (forged) {
        want = DNS_IN_DROP;
        if (q->hold >= 0) {
            mh *h = &Hd[q->hold];
            h->forced = 1;
            if (h->due > now_m) h->due = now_m;
        }
    } else {
        want = DNS_IN_PASS;
        if (q->hold >= 0) { Hd[q->hold].used = 0; q->hold = -1; }
        q->answered = 1;
    }
    FUZZ_CHECK(v == want);
}

static void model_other(int j, int k) {
    unsigned char m[64];
    conntrack_info_t ci;
    int n = build_answer(m, j, k);
    int v = dns_handle_incoming_hybrid(local_ip, lport_of(j), other_ip, htons(53), (const char *)m, (unsigned)n,
                                       &ci, (uint8_t)m_v6, now_m);
    if (!live(j)) { FUZZ_CHECK(v == DNS_IN_NOT_OURS); return; }
    FUZZ_CHECK(v == (kind_forged(k, 0) ? DNS_IN_DROP : DNS_IN_PASS_OTHER));   /* strict: never local */
}

static int model_input(const uint8_t *data, size_t size) {
    static const int qtypes[3] = { 1, 28, 65 };
    static const char *v4res[NRES] = { "192.168.1.1", "203.0.113.53", "195.175.39.39", "94.140.14.140" };
    static const char *v6res[NRES] = { "fd00::1", "2001:db8::53", "2a01:358:1::1", "2a10:50c0::1:ff" };
    if (size < 1) return 0;
    m_v6 = data[0] & 1;
    hold_model = (data[0] >> 1) & 1;
    dns_set_hybrid(1);
    dns_reset_for_test();
    for (int r = 0; r < NRES; r++) {
        addr(res_ip[r], m_v6 ? v6res[r] : v4res[r], m_v6);
        res_port[r] = htons(r == CLEAN_RES ? 5353 : 53);
    }
    addr(clean_ip4, v4res[CLEAN_RES], 0);
    addr(clean_ip6, v6res[CLEAN_RES], 1);
    addr(local_ip, m_v6 ? "fd00::10" : "192.168.1.10", m_v6);
    addr(other_ip, m_v6 ? "2620:fe::9" : "9.9.9.9", m_v6);
    dns_set_clean(clean_ip4[0], htons(5353), clean_ip6, htons(5353));
    dns_set_hold(hold_model);
    memset(Q, 0, sizeof Q);
    memset(Hd, 0, sizeof Hd);
    memset(R, 0, sizeof R);
    for (int j = 0; j < NSLOT; j++) Q[j].hold = -1;
    nh = 0;
    g_t += 1000000;
    now_m = g_t;
    for (size_t i = 1, ev = 0; i + 1 < size && ev < MAXEV; i += 2, ev++) {
        int op = data[i] & 7, j = (data[i] >> 3) % NSLOT, p = data[i + 1];
        switch (op) {
            case 0: model_ask(j, p & 3, qtypes[(p >> 2) % 3]); break;
            case 1: case 6: model_clean(j, p % NKIND); break;
            case 2: case 7: model_asked(j, p % NKIND); break;
            case 3: now_m += (uint64_t)(p + 1) * 8; break;
            case 5: now_m += (uint64_t)(p + 1) * 64; break;
            default: model_other(j, p % NKIND); break;
        }
        take_due_model(now_m);
        {
            uint64_t next = UINT64_MAX;
            for (int k = 0; k < nh; k++) if (Hd[k].used && Hd[k].due < next) next = Hd[k].due;
            FUZZ_CHECK(dns_hold_next_due() == next);
        }
    }
    take_due_model(UINT64_MAX);                       /* shutdown: the rest, once each */
    FUZZ_CHECK(dns_hold_next_due() == UINT64_MAX);
    for (int k = 0; k < nh; k++) FUZZ_CHECK(!Hd[k].used);
    g_t = now_m;
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size >= 1 && (data[0] & 0x80)) return model_input(data, size);
    return raw_input(data, size);
}
