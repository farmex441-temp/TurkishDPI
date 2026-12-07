/*
 * TurkishDPI - DNS redirection with the hybrid race (see dns.h).
 *
 * Questions are remembered in a small open-addressing table keyed by the
 * asking socket (address, port) and the transaction ID. An entry lives for a
 * few seconds - long enough for both answers of the race - and is replaced
 * when the same socket asks again with the same ID.
 *
 * Held answers (see "Holding" in dns.h) live in a separate small table with
 * their own copy of the packet, so an entry can be replaced while its answer
 * is held: the answer is then due at once instead of being lost.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <string.h>
#include "syslib.h"
#include "dns.h"

#define DNS_SLOTS     2048          /* power of two */
#define DNS_TTL_MS    6000          /* a question is answered within this */
#define DNS_PROBES    16            /* linear probing limit */
#define MAX_BLOCK     DNS_BLOCK_MAX
#define DNS_RESOLVERS 8             /* answer-time stats of asked resolvers */

typedef struct {
    uint8_t  used, is_ipv6, answered;
    uint8_t  asked_seen;            /* the asked resolver answered this question (anything) */
    uint8_t  nx_seen;               /* the clean resolver said NXDOMAIN to it */
    uint8_t  retx;                  /* the program sent it again: no answer-time sample (Karn) */
    uint8_t  hold;                  /* held clean answer: slot + 1, 0 none */
    uint16_t txid;
    uint32_t local_ip[4];
    uint16_t local_port;
    uint32_t server_ip[4];          /* where the program sent it */
    uint16_t server_port;
    uint64_t at;
} dns_entry;

typedef struct {
    uint8_t  used, filled, forced, is_ipv6;
    int      entry;                 /* index into table, -1 once the entry let go of it */
    uint64_t due;
    uint32_t server_ip[4];          /* the asked resolver (silence accounting) */
    uint16_t server_port;
    unsigned len, mlen;
    uint8_t  pkt[DNS_HOLD_PKT];
    uint8_t  meta[DNS_HOLD_META];
} dns_hold;

typedef struct {
    uint8_t  used, is_ipv6, misses;
    uint32_t ip[4];
    uint16_t port;
    uint32_t srtt;                  /* smoothed answer time, ms; 0 = no sample yet */
    uint64_t last_miss;             /* when its last hold ran out */
    uint64_t last;                  /* last use, for replacement */
} dns_resolver;

static dns_entry table[DNS_SLOTS];
static dns_hold holds[DNS_HOLD_SLOTS];
static dns_resolver resolvers[DNS_RESOLVERS];
static int hold_on, reserved = -1;
static unsigned long n_held, n_held_sent;
static int hybrid;
static uint32_t clean_v4, clean_v6[4];
static uint16_t clean_v4_port, clean_v6_port;
static uint32_t block_v4[MAX_BLOCK];
static uint8_t  block_v6[MAX_BLOCK][16];
static int n_block_v4, n_block_v6, builtins_added;

/* ---------- settings ---------- */
void dns_set_hybrid(int on) {
    hybrid = on ? 1 : 0;
    if (on && !builtins_added) {
        /* the block page seen on Turk Telekom (2026); other providers not
         * verified. Added whatever the order of the command-line options */
        builtins_added = 1;
        dns_add_block_ip("195.175.254.2");
        dns_add_block_ip("2a01:358:4014:a00::3");
    }
}

int dns_hybrid_enabled(void) { return hybrid; }

void dns_reset_for_test(void) {
    memset(table, 0, sizeof(table));
    memset(holds, 0, sizeof(holds));
    memset(resolvers, 0, sizeof(resolvers));
    reserved = -1;
    n_block_v4 = n_block_v6 = 0;
    builtins_added = 0;
    if (hybrid) dns_set_hybrid(1);
}

void dns_set_clean(uint32_t v4, uint16_t v4port, const uint32_t v6[4], uint16_t v6port) {
    clean_v4 = v4;
    clean_v4_port = v4port;
    memcpy(clean_v6, v6, sizeof(clean_v6));
    clean_v6_port = v6port;
}

int dns_add_block_ip(const char *ip) {
    struct in_addr a4;
    struct in6_addr a6;
    if (!ip) return 0;
    if (inet_pton(AF_INET, ip, &a4) == 1) {
        uint32_t v;
        memcpy(&v, &a4, 4);
        for (int i = 0; i < n_block_v4; i++)
            if (block_v4[i] == v) return 1;
        if (n_block_v4 >= MAX_BLOCK) return -1;
        block_v4[n_block_v4++] = v;
        return 1;
    }
    if (inet_pton(AF_INET6, ip, &a6) == 1) {
        for (int i = 0; i < n_block_v6; i++)
            if (!memcmp(block_v6[i], &a6, 16)) return 1;
        if (n_block_v6 >= MAX_BLOCK) return -1;
        memcpy(block_v6[n_block_v6++], &a6, 16);
        return 1;
    }
    return 0;
}

/* ---------- message parsing ---------- */
static unsigned rd16(const unsigned char *p) { return (unsigned)(p[0] << 8 | p[1]); }

/* Offset just past a (possibly compressed) name, or -1. */
static int name_end(const unsigned char *m, unsigned len, unsigned off) {
    for (int labels = 0; labels < 128 && off < len; labels++) {
        unsigned l = m[off];
        if (l == 0) return (int)off + 1;
        if ((l & 0xC0) == 0xC0) return off + 2 <= len ? (int)off + 2 : -1;
        if (l > 63) return -1;
        off += l + 1;
    }
    return -1;
}

int dns_is_dns_packet(const char *data, unsigned int len, int outgoing) {
    const unsigned char *m = (const unsigned char *)data;
    if (!data || len < 12) return 0;
    if (outgoing) return (m[2] & 0x80) == 0 && rd16(m + 4) >= 1;   /* question, QDCOUNT >= 1 */
    return (m[2] & 0x80) != 0;                                     /* answer */
}

/* RFC 1918 and link-local IPv4: what a LAN or VPN resolver may answer with. */
static int lan_v4(const unsigned char *a) {
    return a[0] == 10 || (a[0] == 192 && a[1] == 168) ||
           (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 169 && a[1] == 254);
}

/* An address no public answer should carry. lan_ok: the answer comes from a
 * resolver that is itself local (see resolver_is_local), so LAN addresses are
 * legitimate; 0/8, loopback, multicast and block-list addresses never are. */
static int bad_v4(const unsigned char *a, int lan_ok) {
    uint32_t v;
    if (a[0] == 0 || a[0] == 127 || a[0] >= 224) return 1;
    if (!lan_ok && lan_v4(a)) return 1;
    memcpy(&v, a, 4);
    for (int i = 0; i < n_block_v4; i++)
        if (block_v4[i] == v) return 1;
    return 0;
}

static int bad_v6(const unsigned char *a) {
    static const unsigned char zero[16];
    if (!memcmp(a, zero, 16)) return 1;                          /* :: */
    if (!memcmp(a, zero, 15) && a[15] == 1) return 1;            /* ::1 */
    for (int i = 0; i < n_block_v6; i++)
        if (!memcmp(a, block_v6[i], 16)) return 1;
    return 0;
}

/* A resolver on the LAN, a VPN or this machine: RFC 1918, 169.254/16, 127/8;
 * IPv6 ULA fc00::/7, link-local fe80::/10, ::1. Such a resolver answers local
 * names (router pages, NAS, printers, intranet) with LAN addresses. CGNAT
 * 100.64/10 is deliberately not local: there it is usually the carrier's own
 * (censoring) resolver.
 * Residual risk: a home router forwards its ISP's answers, so a censor that
 * answered with an RFC 1918 / 169.254 address would now be accepted unless
 * that address is on the block list (built-in, --dns-block-ip, learned per
 * network by the app). Turkish block pages are public addresses. */
static int resolver_is_local(const uint32_t ip[4], int v6) {
    unsigned char a[16];
    memcpy(a, ip, v6 ? 16 : 4);
    if (!v6)
        return lan_v4(a) || a[0] == 127;
    if ((a[0] & 0xFE) == 0xFC) return 1;                          /* fc00::/7 */
    if (a[0] == 0xFE && (a[1] & 0xC0) == 0x80) return 1;          /* fe80::/10 */
    {
        static const unsigned char zero[15];
        return !memcmp(a, zero, 15) && a[15] == 1;                /* ::1 */
    }
}

/* lan_ok: see bad_v4. IPv6 ULA/link-local answers were never forged, so
 * AAAA records need no such switch. */
static int answer_forged(const char *data, unsigned int len, int lan_ok) {
    const unsigned char *m = (const unsigned char *)data;
    unsigned qd, an;
    int off = 12;
    if (!data || len < 12) return 1;
    if ((m[3] & 0x0F) != 0) return 1;      /* NXDOMAIN, SERVFAIL, REFUSED...: untrusted */
    qd = rd16(m + 4);
    an = rd16(m + 6);
    for (unsigned i = 0; i < qd; i++) {
        off = name_end(m, len, (unsigned)off);
        if (off < 0 || (unsigned)off + 4 > len) return 1;
        off += 4;
    }
    for (unsigned i = 0; i < an; i++) {
        unsigned type, rdlen;
        off = name_end(m, len, (unsigned)off);
        if (off < 0 || (unsigned)off + 10 > len) return 1;
        type = rd16(m + off);
        rdlen = rd16(m + off + 8);
        off += 10;
        if ((unsigned)off + rdlen > len) return 1;
        if (type == 1 && rdlen == 4 && bad_v4(m + off, lan_ok)) return 1;
        if (type == 28 && rdlen == 16 && bad_v6(m + off)) return 1;
        off += (int)rdlen;
    }
    return 0;
}

int dns_answer_is_forged(const char *data, unsigned int len) {
    return answer_forged(data, len, 0);
}

/* ---------- the question table ---------- */
static int addr_eq(const uint32_t a[4], const uint32_t b[4], int v6) {
    return v6 ? !memcmp(a, b, 16) : a[0] == b[0];
}

static unsigned slot_of(const uint32_t ip[4], uint16_t port, uint16_t txid, int v6) {
    uint32_t h = 2166136261u;
    const unsigned char *p = (const unsigned char *)ip;
    for (int i = 0; i < (v6 ? 16 : 4); i++) h = (h ^ p[i]) * 16777619u;
    h = (h ^ port) * 16777619u;
    h = (h ^ txid) * 16777619u;
    return h & (DNS_SLOTS - 1);
}

static dns_entry *find(const uint32_t ip[4], uint16_t port, uint16_t txid, int v6, uint64_t now) {
    unsigned s = slot_of(ip, port, txid, v6);
    for (int i = 0; i < DNS_PROBES; i++) {
        dns_entry *e = &table[(s + i) & (DNS_SLOTS - 1)];
        if (!e->used) return NULL;
        if (now - e->at <= DNS_TTL_MS && e->is_ipv6 == v6 && e->txid == txid &&
            e->local_port == port && addr_eq(e->local_ip, ip, v6))
            return e;
    }
    return NULL;
}

/* The entry for this question: its own live one wherever it sits in the
 * probe run (the same question again - a retransmission or a new question
 * reusing the id), else the first free or expired slot, else the oldest.
 * The live match is searched first over the whole run: an entry before it
 * may have expired since it was placed, and taking that one would give the
 * question a second entry (before 2.2.0: its held answer was then delivered
 * after the real one, which matched the new entry). find() looks at the
 * same run and stops at a free slot; entries are never freed (only reused),
 * so a live match is never behind a free slot. */
static dns_entry *insert(const uint32_t ip[4], uint16_t port, uint16_t txid, int v6, uint64_t now) {
    unsigned s = slot_of(ip, port, txid, v6);
    dns_entry *victim = NULL;
    for (int i = 0; i < DNS_PROBES; i++) {
        dns_entry *e = &table[(s + i) & (DNS_SLOTS - 1)];
        if (!e->used) break;
        if (now - e->at <= DNS_TTL_MS && e->is_ipv6 == v6 && e->txid == txid && e->local_port == port &&
            addr_eq(e->local_ip, ip, v6))
            return e;                                  /* the same question again */
    }
    for (int i = 0; i < DNS_PROBES; i++) {
        dns_entry *e = &table[(s + i) & (DNS_SLOTS - 1)];
        if (!e->used || now - e->at > DNS_TTL_MS) return e;   /* free or expired */
        if (!victim || e->at < victim->at) victim = e;
    }
    return victim;                                     /* full run: replace the oldest */
}

static int from_clean(const uint32_t ip[4], uint16_t port, int v6) {
    return v6 ? (port == clean_v6_port && !memcmp(ip, clean_v6, 16))
              : (port == clean_v4_port && ip[0] == clean_v4);
}

/* ---------- held answers ---------- */
static int is_nxdomain(const char *data, unsigned int len) {
    return len >= 12 && (((const unsigned char *)data)[3] & 0x0F) == 3;
}

static dns_resolver *resolver_find(const uint32_t ip[4], uint16_t port, int v6) {
    for (int i = 0; i < DNS_RESOLVERS; i++) {
        dns_resolver *r = &resolvers[i];
        if (r->used && r->is_ipv6 == v6 && r->port == port && addr_eq(r->ip, ip, v6)) return r;
    }
    return NULL;
}

static dns_resolver *resolver_get(const uint32_t ip[4], uint16_t port, int v6, uint64_t now) {
    dns_resolver *r = resolver_find(ip, port, v6), *victim = &resolvers[0];
    if (r) { r->last = now; return r; }
    for (int i = 0; i < DNS_RESOLVERS; i++) {
        if (!resolvers[i].used) { victim = &resolvers[i]; break; }
        if (resolvers[i].last < victim->last) victim = &resolvers[i];
    }
    memset(victim, 0, sizeof(*victim));
    victim->used = 1;
    victim->is_ipv6 = (uint8_t)v6;
    memcpy(victim->ip, ip, v6 ? 16 : 4);
    victim->port = port;
    victim->last = now;
    return victim;
}

/* How long a clean NXDOMAIN waits for this resolver. */
static uint64_t hold_window(const dns_resolver *r) {
    uint64_t w;
    if (!r || !r->srtt) return DNS_HOLD_DEF_MS;
    w = 3ull * r->srtt + 100;
    return w < DNS_HOLD_MIN_MS ? DNS_HOLD_MIN_MS : w > DNS_HOLD_MAX_MS ? DNS_HOLD_MAX_MS : w;
}

/* e's held answer is due now (not a timeout). detach: e is being replaced
 * and lets go of it; otherwise taking it out still ends e's race. */
static void hold_due_now(dns_entry *e, uint64_t now, int detach) {
    if (e->hold) {
        dns_hold *h = &holds[e->hold - 1];
        h->forced = 1;
        if (h->due > now) h->due = now;
        if (detach) {
            h->entry = -1;
            e->hold = 0;
        }
    }
}

/* A HOLD verdict whose packet never came (dns_hold_put not called): the slot
 * is freed and the race ends as if the answer had been sent. */
static void unreserve(void) {
    if (reserved >= 0) {
        dns_hold *h = &holds[reserved];
        if (h->entry >= 0) {
            table[h->entry].hold = 0;
            table[h->entry].answered = 1;
        }
        memset(h, 0, sizeof(*h));
        reserved = -1;
    }
}

/* The race threw the held answer away: never delivered. */
static void hold_discard(dns_entry *e) {
    if (e->hold) {
        memset(&holds[e->hold - 1], 0, sizeof(dns_hold));
        e->hold = 0;
    }
}

void dns_set_hold(int on) { hold_on = on ? 1 : 0; }

int dns_hold_put(const void *pkt, unsigned len, const void *meta, unsigned mlen) {
    dns_hold *h;
    if (reserved < 0) return 0;
    if (!pkt || len == 0 || len > DNS_HOLD_PKT || mlen > DNS_HOLD_META || (mlen && !meta)) {
        unreserve();                   /* cannot hold it: the race ends with this answer, sent now */
        return 0;
    }
    h = &holds[reserved];
    reserved = -1;
    memcpy(h->pkt, pkt, len);
    h->len = len;
    if (mlen) memcpy(h->meta, meta, mlen);
    h->mlen = mlen;
    h->filled = 1;
    n_held++;
    return 1;
}

int dns_hold_take_due(uint64_t now, void *pkt, unsigned cap, unsigned *len,
                      void *meta, unsigned mcap, unsigned *mlen) {
    dns_hold *h = NULL;
    for (int i = 0; i < DNS_HOLD_SLOTS; i++) {
        dns_hold *c = &holds[i];
        if (c->used && c->filled && c->due <= now && (!h || c->due < h->due)) h = c;
    }
    if (!h) return 0;
    if (h->entry >= 0) {
        dns_entry *e = &table[h->entry];
        e->hold = 0;
        e->answered = 1;
        if (!h->forced && !e->asked_seen && now != UINT64_MAX) {
            /* the window ran out and the asked resolver said nothing */
            dns_resolver *r = resolver_get(h->server_ip, h->server_port, h->is_ipv6, now);
            if (r->misses < 255) r->misses++;
            r->last_miss = now;
        }
    }
    if (h->len <= cap && h->mlen <= mcap) {
        memcpy(pkt, h->pkt, h->len);
        if (h->mlen) memcpy(meta, h->meta, h->mlen);
        *len = h->len;
        *mlen = h->mlen;
    } else {
        *len = 0;                      /* a caller buffer too small: nothing to send */
        *mlen = 0;
    }
    memset(h, 0, sizeof(*h));
    n_held_sent++;
    return 1;
}

uint64_t dns_hold_next_due(void) {
    uint64_t next = UINT64_MAX;
    for (int i = 0; i < DNS_HOLD_SLOTS; i++)
        if (holds[i].used && holds[i].filled && holds[i].due < next) next = holds[i].due;
    return next;
}

void dns_hold_counts(unsigned long *held, unsigned long *delivered) {
    if (held) *held = n_held;
    if (delivered) *delivered = n_held_sent;
}

/* Reserves a slot for e's clean NXDOMAIN, or returns 0 (deliver now). */
static int hold_reserve(dns_entry *e, unsigned int len, uint64_t now) {
    dns_resolver *r;
    uint64_t due, end = e->at + DNS_TTL_MS;
    int slot = -1;
    /* nothing to wait for when the program asked the clean resolver itself
     * (its answers all count as the clean one's); 68: IPv4 with options, UDP */
    if (!hold_on || e->asked_seen || len + 68 > DNS_HOLD_PKT ||
        from_clean(e->server_ip, e->server_port, e->is_ipv6))
        return 0;
    r = resolver_find(e->server_ip, e->server_port, e->is_ipv6);
    if (r && r->misses >= DNS_HOLD_SILENT) {
        /* silent: nothing is held, until DNS_HOLD_SILENT_MS after the last
         * miss; then one probe with the shortest window. A probe that runs
         * out is a miss again: silent for another DNS_HOLD_SILENT_MS */
        if (now - r->last_miss < DNS_HOLD_SILENT_MS) return 0;
        due = now + DNS_HOLD_MIN_MS;
    } else {
        due = now + hold_window(r);
    }
    if (due > end) due = end;
    if (due <= now) return 0;
    for (int i = 0; i < DNS_HOLD_SLOTS; i++)
        if (!holds[i].used) { slot = i; break; }
    if (slot < 0) return 0;
    memset(&holds[slot], 0, sizeof(dns_hold));
    holds[slot].used = 1;
    holds[slot].entry = (int)(e - table);
    holds[slot].due = due;
    holds[slot].is_ipv6 = e->is_ipv6;
    memcpy(holds[slot].server_ip, e->server_ip, sizeof(e->server_ip));
    holds[slot].server_port = e->server_port;
    e->hold = (uint8_t)(slot + 1);
    reserved = slot;
    return 1;
}

int dns_handle_outgoing(const uint32_t srcip[4], uint16_t srcport,
                        const uint32_t dstip[4], uint16_t dstport,
                        const char *data, unsigned int len, uint8_t is_ipv6, uint64_t now) {
    const unsigned char *m = (const unsigned char *)data;
    dns_entry *e;
    if (!dns_is_dns_packet(data, len, 1)) return 0;
    e = insert(srcip, srcport, (uint16_t)rd16(m), is_ipv6, now);
    if (e->used && !e->answered && now - e->at <= DNS_TTL_MS && e->is_ipv6 == is_ipv6 &&
        e->txid == rd16(m) && e->local_port == srcport && addr_eq(e->local_ip, srcip, is_ipv6) &&
        e->server_port == dstport && addr_eq(e->server_ip, dstip, is_ipv6)) {
        /* a retransmission of an open question: the race (and a hold) goes on;
         * its answer time no longer says how fast the resolver is */
        e->retx = 1;
        e->at = now;
        return 1;
    }
    if (e->used && e->hold) hold_due_now(e, now, 1);   /* replaced: the held answer is due now */
    memset(e, 0, sizeof(*e));
    e->used = 1;
    e->is_ipv6 = is_ipv6;
    e->txid = (uint16_t)rd16(m);
    memcpy(e->local_ip, srcip, is_ipv6 ? 16 : 4);
    e->local_port = srcport;
    memcpy(e->server_ip, dstip, is_ipv6 ? 16 : 4);
    e->server_port = dstport;
    e->at = now;
    return 1;
}

static void fill(conntrack_info_t *ci, const dns_entry *e) {
    memset(ci, 0, sizeof(*ci));
    ci->is_ipv6 = e->is_ipv6;
    memcpy(ci->srcip, e->local_ip, e->is_ipv6 ? 16 : 4);
    ci->srcport = e->local_port;
    memcpy(ci->dstip, e->server_ip, e->is_ipv6 ? 16 : 4);
    ci->dstport = e->server_port;
}

int dns_handle_incoming(const uint32_t local_ip[4], uint16_t local_port,
                        const char *data, unsigned int len,
                        conntrack_info_t *ci, uint8_t is_ipv6, uint64_t now) {
    dns_entry *e;
    if (!dns_is_dns_packet(data, len, 0)) return 0;
    e = find(local_ip, local_port, (uint16_t)rd16((const unsigned char *)data), is_ipv6, now);
    if (!e) return 0;
    fill(ci, e);
    e->answered = 1;
    return 1;
}

int dns_handle_incoming_hybrid(const uint32_t local_ip[4], uint16_t local_port,
                               const uint32_t remote_ip[4], uint16_t remote_port,
                               const char *data, unsigned int len,
                               conntrack_info_t *ci, uint8_t is_ipv6, uint64_t now) {
    dns_entry *e;
    unreserve();
    if (!dns_is_dns_packet(data, len, 0)) return DNS_IN_NOT_OURS;
    e = find(local_ip, local_port, (uint16_t)rd16((const unsigned char *)data), is_ipv6, now);
    if (!e) return DNS_IN_NOT_OURS;
    if (from_clean(remote_ip, remote_port, is_ipv6)) {
        /* The clean resolver's first answer reaches the program at once (also
         * NODATA, SERVFAIL or a private address like plex.direct's), except
         * NXDOMAIN: "the name does not exist" waits for the asked resolver
         * for a bounded time while that one has not answered (a VPN or
         * split-DNS name only it knows); once the asked resolver answered
         * with something forged - a censored or really nonexistent name - it
         * is delivered at once, so such a name still fails fast. The caller
         * decides about trust (payment learning skips forged-looking ones). */
        int nx = is_nxdomain(data, len);
        if (e->answered) return DNS_IN_DROP;
        if (e->hold) {
            if (nx) return DNS_IN_DROP;                       /* the held one stands */
            hold_discard(e);                                  /* any other answer replaces it */
        } else if (nx) {
            e->nx_seen = 1;
            if (e->asked_seen)                                /* it answered a name the clean one does not know */
                resolver_get(e->server_ip, e->server_port, e->is_ipv6, now)->misses = 0;
            if (hold_reserve(e, len, now)) {
                fill(ci, e);
                return DNS_IN_HOLD;
            }
        }
        e->answered = 1;
        fill(ci, e);
        return DNS_IN_REWRITE;
    }
    if (remote_port == e->server_port && addr_eq(remote_ip, e->server_ip, is_ipv6)) {
        /* The resolver the question went to. When that address (taken from
         * the question, which this machine sent) is itself local - router,
         * VPN, local filter - LAN addresses in its answer are legitimate:
         * local names must keep resolving. Error codes, block-list addresses,
         * 0/8, loopback and multicast stay forged for every resolver. */
        int forged = answer_forged(data, len, resolver_is_local(e->server_ip, e->is_ipv6));
        dns_resolver *r = resolver_get(e->server_ip, e->server_port, e->is_ipv6, now);
        /* it answers names the clean resolver does not know: worth waiting
         * for again. Answers to other names (an A record it knows, while it
         * drops what it does not know) say nothing about that. */
        if (e->nx_seen) r->misses = 0;
        if (!e->asked_seen && !e->retx) {
            uint64_t t = now - e->at;
            uint32_t sample = (uint32_t)(t > DNS_TTL_MS ? DNS_TTL_MS : t);
            if (!sample) sample = 1;
            r->srtt = r->srtt ? (3 * r->srtt + sample) / 4 : sample;
        }
        e->asked_seen = 1;
        if (e->answered) return DNS_IN_DROP;              /* a late duplicate */
        if (forged) {
            hold_due_now(e, now, 0);                      /* a held clean answer is due now */
            return DNS_IN_DROP;                           /* the clean answer follows */
        }
        hold_discard(e);                                  /* beats a held clean NXDOMAIN */
        e->answered = 1;
        return DNS_IN_PASS;
    }
    /* someone else: never trusted, never ends the race */
    return dns_answer_is_forged(data, len) ? DNS_IN_DROP : DNS_IN_PASS_OTHER;
}

int dns_answer_matches(const uint32_t local_ip[4], uint16_t local_port,
                       const uint32_t remote_ip[4], uint16_t remote_port,
                       const char *data, unsigned int len, uint8_t is_ipv6, uint64_t now) {
    dns_entry *e;
    if (!dns_is_dns_packet(data, len, 0)) return 0;
    e = find(local_ip, local_port, (uint16_t)rd16((const unsigned char *)data), is_ipv6, now);
    return e && remote_port == e->server_port && addr_eq(remote_ip, e->server_ip, is_ipv6);
}

void flush_dns_cache(void) {
    typedef BOOL (WINAPI *flush_fn)(void);
    HMODULE h = load_system_dll(L"dnsapi.dll");
    if (h) {
        flush_fn f = (flush_fn)(void *)GetProcAddress(h, "DnsFlushResolverCache");
        if (f) f();
    }
}
