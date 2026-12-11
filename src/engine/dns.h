/*
 * TurkishDPI - DNS redirection with the hybrid race.
 *
 * An ISP can block names by answering its own resolver's questions with a
 * block page (or NXDOMAIN) and intercept port 53 to any server (both seen on
 * Turk Telekom; other providers not verified). The engine therefore sends
 * the system's questions to a clean resolver on a non-standard port as well. In hybrid mode each question goes to both, and
 * the first trustworthy answer wins: the network's own fast, CDN-local answer
 * for ordinary names, the clean one where the network forged its answer.
 *
 * The clean resolver's NXDOMAIN does not end the race at once while the
 * asked resolver is still silent: it is held for a short, bounded time (see
 * "Holding" below), so that names only the system's resolver knows (VPN,
 * split DNS, a local zone) still resolve.
 *
 * Pure C over byte buffers (no WinDivert), unit tested in tests/dns_test.c.
 * The clock is passed in (milliseconds, e.g. GetTickCount64()). Not thread
 * safe: the caller serialises every call.
 * Addresses and ports are in network byte order; IPv4 uses element 0.
 */
#ifndef TURKISHDPI_DNS_H
#define TURKISHDPI_DNS_H
#include <stdint.h>

typedef struct conntrack_info {
    uint8_t  is_ipv6;
    uint32_t srcip[4];     /* the asking program's address */
    uint16_t srcport;      /* ... and port */
    uint32_t dstip[4];     /* the resolver it asked */
    uint16_t dstport;
} conntrack_info_t;

/* What to do with an inbound answer in hybrid mode. */
enum {
    DNS_IN_NOT_OURS = 0,   /* no question of ours: deliver unchanged */
    DNS_IN_REWRITE = 1,    /* the clean resolver's first answer (any rcode): rewrite to look like the asked one */
    DNS_IN_DROP = 2,       /* forged, or a late duplicate: drop */
    DNS_IN_PASS = 3,       /* the asked resolver's own clean answer (LAN addresses allowed from a local resolver): deliver, trusted */
    DNS_IN_PASS_OTHER = 4, /* a clean-looking answer from someone else: deliver, not trusted */
    DNS_IN_HOLD = 5        /* the clean resolver's NXDOMAIN while the asked one is silent:
                            * rewrite as for REWRITE, then give the finished packet to
                            * dns_hold_put; dns_hold_take_due hands it back when it is due */
};

void dns_set_hybrid(int on);
int  dns_hybrid_enabled(void);
/* The clean resolver, so its answers can be told apart. */
void dns_set_clean(uint32_t v4, uint16_t v4port, const uint32_t v6[4], uint16_t v6port);
/* An extra block-page address ("a.b.c.d" or IPv6 text): 1 when it is on the
 * list (added now or already there), 0 when it does not parse, -1 when the
 * list of its family is full (DNS_BLOCK_MAX addresses, the built-in one
 * included) and it was NOT added. */
#define DNS_BLOCK_MAX 32
int  dns_add_block_ip(const char *ip);
/* 1 if an answer must not be trusted: an error code, a block page, a private
 * or special address, or a message that does not parse. This is the strict
 * check for an answer whose sender is not known to be local; in the hybrid
 * race (dns_handle_incoming_hybrid) an answer from the asked resolver may
 * carry RFC 1918 / 169.254 addresses when that resolver's own address is
 * local (RFC 1918, 169.254, loopback, ULA, link-local; not CGNAT). */
int  dns_answer_is_forged(const char *data, unsigned int len);
/* 1 for a well-formed DNS question (outgoing) or answer (incoming). */
int  dns_is_dns_packet(const char *data, unsigned int len, int outgoing);

/* A question leaving the machine: remembered (1) when it is one. The same
 * question again (same socket, transaction ID and resolver) before its race
 * ended is a retransmission: the race and a hold go on as they are, and its
 * answer gives no answer-time sample (Karn's rule). Anything else that
 * replaces an entry with a held answer makes that answer due at once. */
int  dns_handle_outgoing(const uint32_t srcip[4], uint16_t srcport,
                         const uint32_t dstip[4], uint16_t dstport,
                         const char *data, unsigned int len, uint8_t is_ipv6, uint64_t now);
/* Non-hybrid: an answer from the clean resolver to a remembered question;
 * fills ci with the original question's addresses (1), else 0. */
int  dns_handle_incoming(const uint32_t local_ip[4], uint16_t local_port,
                         const char *data, unsigned int len,
                         conntrack_info_t *ci, uint8_t is_ipv6, uint64_t now);
/* Hybrid: the verdict for an answer, one of DNS_IN_*; ci filled for REWRITE
 * and HOLD. A HOLD must be followed by dns_hold_put before any other call. */
int  dns_handle_incoming_hybrid(const uint32_t local_ip[4], uint16_t local_port,
                                const uint32_t remote_ip[4], uint16_t remote_port,
                                const char *data, unsigned int len,
                                conntrack_info_t *ci, uint8_t is_ipv6, uint64_t now);
/* 1 if an answer belongs to a remembered question: same local address and
 * port, transaction ID, and sent by the server the question went to. */
int  dns_answer_matches(const uint32_t local_ip[4], uint16_t local_port,
                        const uint32_t remote_ip[4], uint16_t remote_port,
                        const char *data, unsigned int len, uint8_t is_ipv6, uint64_t now);

/* ---------- Holding (hybrid race) ----------
 * Only NXDOMAIN (rcode 3) is held: "the name does not exist" is what a public
 * resolver says about a name only the system's resolver knows. NODATA,
 * SERVFAIL, REFUSED and every other answer of the clean resolver are
 * delivered at once as before - a resolver that drops one query type (HTTPS
 * records, AAAA) must not delay every such answer. payment learning
 * (exclude_learn_dns) learns nothing from an NXDOMAIN.
 * The clean NXDOMAIN is held (DNS_IN_HOLD) when holding is on, the asked
 * resolver has not answered this question yet, that resolver is not known to
 * be silent, it is not the clean resolver itself, a hold slot is free and the
 * packet fits (DNS payload + 68 <= DNS_HOLD_PKT). Then:
 *   - the asked resolver's answer that is not forged (the rule that makes it
 *     DNS_IN_PASS when it comes first) wins: PASS, the held answer is thrown
 *     away and never delivered;
 *   - its forged answer (block page, error rcode, bogon, malformed) is
 *     dropped and makes the held answer due at once;
 *   - any other answer of the clean resolver (to a retransmission) replaces
 *     the held one: REWRITE, the held answer is thrown away; another
 *     NXDOMAIN is a duplicate: DROP;
 *   - otherwise the held answer is due when its window ends:
 *       window = clamp(3 * srtt + 100, 250, 1000) ms, srtt being the asked
 *       resolver's smoothed answer time (srtt = (3 * srtt + sample) / 4, the
 *       first sample taken as it is; 500 ms while it has none),
 *     and never later than the question's lifetime in the table.
 * Silence: a hold that runs out with no answer from the asked resolver is a
 * miss (a release forced by a packet, or at shutdown, is not). After
 * DNS_HOLD_SILENT misses nothing is held for that resolver. The count goes
 * back to 0 only when the resolver answers a question the clean resolver
 * said NXDOMAIN to (in either order, also late, also a forged answer): a
 * resolver that answers the names it knows but drops the ones it does not
 * stops costing a window per nonexistent name after DNS_HOLD_SILENT. While
 * it is silent, such a question is still noticed, so it can come back.
 * Silence also wears off by itself: DNS_HOLD_SILENT_MS after the last miss,
 * the next clean NXDOMAIN for that resolver is held again as a probe with the
 * shortest window (DNS_HOLD_MIN_MS, whatever srtt says). A probe that runs
 * out makes it silent for another DNS_HOLD_SILENT_MS (no escalation); its
 * answer to an NXDOMAIN question clears the state. So a resolver that never
 * answers costs one 250 ms wait per 30 s of activity, on nonexistent names
 * only - and a VPN that stalled for a moment (sleep, reconnect) is waited for
 * again within 30 s, before Windows caches a negative answer for minutes. 
 * Due answers are taken out exactly once (dns_hold_take_due); the caller sends
 * them as it would have sent the REWRITE. */
#define DNS_HOLD_SLOTS   32          /* answers held at the same time */
#define DNS_HOLD_PKT     2048        /* the largest held packet (IP header included) */
#define DNS_HOLD_META    128         /* caller's data stored with it (its packet address) */
#define DNS_HOLD_MIN_MS  250
#define DNS_HOLD_MAX_MS  1000
#define DNS_HOLD_DEF_MS  500
#define DNS_HOLD_SILENT  3
#define DNS_HOLD_SILENT_MS 30000     /* how long silence lasts after the last miss */

/* Holding is off until the caller can release held answers on time. */
void dns_set_hold(int on);
/* Stores the finished (rewritten) packet of the last DNS_IN_HOLD verdict and
 * meta (the caller's packet address). 1 when held; 0 when it cannot be (too
 * large, or no HOLD pending): the race is then over and the caller sends the
 * packet now, as for REWRITE. */
int  dns_hold_put(const void *pkt, unsigned len, const void *meta, unsigned mlen);
/* Takes the held answer that is due earliest if it is due at now (UINT64_MAX:
 * every held answer, e.g. at shutdown): copies it out, removes it, ends its
 * race and returns 1; 0 when nothing is due. A held answer comes out of this
 * at most once; one the race threw away never does. */
int  dns_hold_take_due(uint64_t now, void *pkt, unsigned cap, unsigned *len,
                       void *meta, unsigned mcap, unsigned *mlen);
/* When the next held answer is due (UINT64_MAX when none is held). */
uint64_t dns_hold_next_due(void);
/* Counters since start: answers held, and of those delivered. */
void dns_hold_counts(unsigned long *held, unsigned long *delivered);
/* Tests only: forgets every question, held answer, resolver statistic and
 * block-list address (the built-in ones come back when hybrid is on). */
void dns_reset_for_test(void);

/* Empties Windows' DNS cache (answers forged before the engine started). */
void flush_dns_cache(void);

#endif
