/*
 * TurkishDPI - the engine's per-packet decision (see decide.c). Pure: no
 * WinDivert, no Win32, so every rule is unit tested (tests/decide_test.c);
 * engine.c receives a packet, calls decide_packet and carries out the
 * verdict (send, pass, drop, hand DNS to dns.c).
 *
 * One parsed view (pkt_view) serves IPv4 and IPv6. The state the decisions
 * use - hop distances, translated connections, touched and no-decoy servers -
 * lives in the core tables (tcpdpi.c, rawscope.c), which are pure as well.
 */
#ifndef TURKISHDPI_DECIDE_H
#define TURKISHDPI_DECIDE_H
#include <stdint.h>
#include "core/raw_desync.h"
#include "core/udpdpi.h"
#include "desync.h"
#include "policy.h"

/* The largest capture that can carry link padding: Ethernet pads its
 * payload (the IP packet WinDivert captures) to 46 bytes. */
#define PKT_PAD_MAX 46

/* One received packet, parsed once. Offsets are from the packet start. */
typedef struct {
    uint8_t *pkt;
    int len;                 /* bytes captured */
    int v6, outbound;
    int l3;                  /* IP header length (IPv6: 40, no extension headers) */
    int proto;               /* 6 TCP or 17 UDP (anything else is not parsed) */
    const uint8_t *src, *dst;
    int alen;                /* 4 or 16 */
    int ttl;                 /* TTL / hop limit */
    int frag;                /* IPv4: a fragment (MF set or an offset) */
    int iplen;               /* the packet's length as used (= len; see pkt_view_parse) */
    int ipfield;             /* the IP length field (IPv6: 40 + payload length) */
    int lenmis;              /* ipfield is not the captured length */
    int badlen;              /* the field cannot be right (past the capture, below the headers) */
    uint16_t sport, dport;   /* host order */
    /* UDP: payload at l3 + 8, plen bytes. TCP: */
    int tcphl, poff, plen;
    uint8_t flags;
    uint32_t seq, ack;       /* host order */
    unsigned ck;             /* DECIDE_CK_* of the capture (decide_packet_ck) */
} pkt_view;

/* 1 when pkt holds a TCP or UDP packet the engine can look into (headers in
 * bounds; IPv6 without extension headers), with v filled in; 0 otherwise
 * (the packet is passed unchanged). */
int pkt_view_parse(pkt_view *v, uint8_t *pkt, int len, int v6, int outbound);

typedef struct {
    /* configuration */
    raw_config cfg;
    int no_decoy;            /* never a TCP decoy */
    int dns4, dns6;          /* a clean resolver for that family */
    uint16_t dns4_port, dns6_port;   /* host order */
    int dns_hybrid;          /* the hybrid race is on (engine_args_hybrid): DNS answers are judged */
    desync_cfg dcfg;
    int exclude;             /* payment exclusion active */
    policy_name_fn name_listed;
    policy_ip_fn ip_learned;
    /* state */
    uint16_t ipid;           /* IP id of the next crafted IPv4 segment */
    udp_flow_table flows;    /* Discord voice flows that got their decoys */
    /* "Reset distance" notes (decide_result.rst_note): how many were asked
     * for, and the last pair; all zero = none yet (a zeroed context is a
     * valid one) */
    int rst_notes, rst_last_blocker, rst_last_server;
} decide_ctx;

/* At most this many "Reset distance" notes per engine run. */
#define DECIDE_RST_NOTES 4

/* Resets the state of d (IP id, UDP flows) and of the core tables. */
void decide_reset(decide_ctx *d);

enum {
    DECIDE_PASS = 0,         /* re-inject unchanged */
    DECIDE_DROP,             /* swallow (forged reset, QUIC Initial) */
    DECIDE_SEND,             /* send out->pkt[0..n) in order, then the original unless out->replaced */
    DECIDE_REWRITE,          /* changed in place (sequence/ack translation), its TCP checksum
                                handled as decide_packet_ck says: pass it with the captured
                                flags (TCPChecksum cleared when r->recompute) */
    DECIDE_DNS_OUT,          /* a DNS question: dns.c decides (pass when it does not take it) */
    DECIDE_DNS_IN            /* a DNS answer: dns.c decides */
};

typedef struct {
    int verdict;             /* DECIDE_* */
    int crafted;             /* SEND: 1 TCP segments with their checksums in them, 0 UDP decoys */
    int l4;                  /* DNS_*: offset of the UDP header */
    int kind;                /* PROTO_TLS / PROTO_HTTP: a first request was desynced */
    int excluded;            /* payment protection left a first request alone */
    int tls_plen;            /* payload bytes of an outbound ClientHello, else 0 */
    int large;               /* a ClientHello larger than one wire packet (log it) */
    int lenmis;              /* an outbound TCP packet whose IP length field is not the captured length */
    int ipfield;             /* ... that field (IPv6: 40 + payload length) */
    int dport;               /* ... its destination port */
    int recompute;           /* REWRITE: send it with the TCP checksum flag clear (the driver
                                recomputes the checksum: a large-send segment, decide.c) */
    int xfull;               /* the translation table was full: this ClientHello is not record-split */
    /* DROP of a forged reset whose distance is worth a note: rst_note set,
     * rst_blocker_hops estimated from the reset's own TTL / hop limit
     * (decide_hops_guess), rst_server_hops the server's distance from its
     * SYN-ACK when the hop table has it (only with --autottl and decoys:
     * otherwise SYN-ACKs are not diverted), -1 unknown. Set only when the
     * pair differs from the last one noted, at most DECIDE_RST_NOTES times
     * per context. No address is involved. */
    int rst_note, rst_blocker_hops, rst_server_hops;
} decide_result;

/* Hops a packet came from its TTL / hop limit: the nearest common initial
 * value at or above it (64, 128, 255) minus the value. -1 for 0 (no
 * estimate). An estimate: a sender may start from any value. */
int decide_hops_guess(int ttl);

/* Decides what happens to one packet. pkt may be changed in place (REWRITE).
 * now_ms: a millisecond clock; tick: a 32-bit tick (UDP decoy seeds). */
int decide_packet(decide_ctx *d, desync_out *out, uint8_t *pkt, int len, int v6, int outbound,
                  uint64_t now_ms, uint32_t tick, decide_result *r);

/* What the capture says of the packet's TCP checksum: WinDivert's
 * WINDIVERT_ADDRESS.TCPChecksum flag. In the WinDivert 2.2.2 driver:
 *   on capture, outbound: flag = (no checksum offload was requested), i.e. 1
 *           when the field holds the full checksum, 0 when it holds the
 *           pseudo-header seed for the NIC;
 *     inbound: flag = (the NIC did NOT report the checksum as verified), so an
 *           inbound packet the NIC verified - and every RSC-coalesced one -
 *           arrives with 0, and 1 means the field is the one from the wire
 *           (right or wrong);
 *   on send: for every flag that is 0 the driver recomputes that checksum in
 *           software over its copy of the packet (both directions); the
 *           injected packet carries no offload metadata, so the stack checks
 *           an inbound one in software.
 * A translated packet (REWRITE) keeps the flags it was captured with:
 *   flag 0: the field is left alone (outbound) or updated (inbound, harmless):
 *           the driver recomputes it fully - the same result as 2.0.2's full
 *           recomputation;
 *   flag 1: the checksum is updated incrementally (RFC 1624) and must be, and
 *           is, exactly a full recomputation of a right one; a wrong inbound
 *           one stays wrong and the stack drops it.
 *   Exception: an outbound large-send segment (decide.c) - r->recompute.
 * decide_packet is decide_packet_ck with DECIDE_CK_TCP. */
#define DECIDE_CK_TCP 1u
int decide_packet_ck(decide_ctx *d, desync_out *out, uint8_t *pkt, int len, int v6, int outbound,
                     uint64_t now_ms, uint32_t tick, unsigned ck, decide_result *r);

/* Hop-table key of an IPv6 address (the table is keyed by 32 bits). */
uint32_t decide_key6(const uint8_t a[16]);

#endif
