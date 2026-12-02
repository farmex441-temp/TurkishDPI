/* From Shroudly (https://github.com/umutxyp/Shroudly), MIT License,
 * Copyright (c) 2026 Codeshare Technology Ltd - see THIRD_PARTY_LICENSES.txt. */
#ifndef SHROUDLY_TCPDPI_H
#define SHROUDLY_TCPDPI_H

#include <stddef.h>
#include <stdint.h>

/*
 * tcpdpi — packet-layer DPI-evasion helpers shared by the Advanced-mode raw
 * backends (raw_windows.c, raw_linux.c) and verified directly by the unit tests
 * (core/test/test_tcpdpi.c). Everything here is pure and platform-independent:
 * it reads and writes plain byte buffers holding IPv4/IPv6 + TCP headers,
 * computes the Internet checksums itself, and keeps one small bounded table of
 * measured hop counts. No sockets, no privileges, no OS packet API — so the
 * exact code the backends run at the packet layer is what the tests exercise,
 * on every platform the engine builds for.
 *
 * These are the techniques GoodbyeDPI and zapret use and that users on Türk
 * Telekom, Turkcell and Superonline rely on, wired conservatively: the decoys
 * built here always carry a deliberately bad TCP checksum (and a low TTL), so
 * even if a TTL estimate is wrong the server's stack drops the junk — the real
 * payload is only ever carried by the real, good-checksum segments.
 */

/* ───────── injected-RST classifier (GoodbyeDPI -p, "passive DPI") ─────────
 * Censors such as Türk Telekom and Turkcell inject a forged TCP RST to tear
 * down a blocked TLS/HTTP connection. A forged RST is recognised, kept as
 * narrow as the reference tools keep it, by ALL of:
 *   - the TCP RST flag is set (covers RST and RST+ACK),
 *   - the segment carries no TCP payload,
 *   - the source port is 80 or 443 (a monitored flow),
 *   - IPv4: the IP ID is in [0, TCPDPI_INJ_RST_IPID_MAX] — the small range the
 *           reference tools key on. A real server's reset normally carries a
 *           per-connection ID well above this window, BUT there is one genuine
 *           exception: Linux sends its socket-less resets (connection-refused
 *           to a closed port, resets of a flow whose socket is already gone)
 *           with DF set, and ip_select_ident_segs() then writes IP ID 0. So the
 *           exact fingerprint "DF set AND IP ID 0" is treated as a real reset
 *           and KEPT — otherwise a connect() to a closed 80/443 port would hang
 *           on its own timeout instead of failing fast. The trade-off is one
 *           false negative (a forged RST that also sets DF with IP ID 0 is let
 *           through); it fails safe, a dropped connection, never a swallowed one.
 *   - IPv6: the flow label is zero. (This v6 path is wired on Windows, where
 *           WinDivert queues both families; the Linux NFQUEUE backend queues
 *           IPv4 only, as GoodbyeDPI's passive RST drop also does.)
 * The caller only ever consults this for inbound segments whose source port is
 * 80 or 443, and drops a match only when its source is a server the engine
 * recently desynced (rawscope_touched in rawscope.h): a reset from any other
 * host passes. The constant is the exact rule, documented in one place. */
#define TCPDPI_INJ_RST_IPID_MAX 0x0F

/* pkt/len is one complete inbound IPv4 (…_rst4) or IPv6 (…_rst6) packet.
 * Returns 1 when it matches the injected-RST signature (the caller drops it),
 * 0 otherwise (the caller re-injects it unchanged). */
int tcpdpi_is_injected_rst4(const uint8_t *pkt, int len);
int tcpdpi_is_injected_rst6(const uint8_t *pkt, int len);

/* ───────── measured decoy TTL (GoodbyeDPI/zapret autottl) ─────────
 * Hop distance to the server from an inbound SYN-ACK's TTL / hop limit. Hosts
 * start the field at one of 64, 128 or 255 and every router decrements it, so
 * the distance is the initial value minus what arrived. Returns the hop count
 * (>= 1), or 0 when the value is in none of the three recognised bands
 * (unmeasurable — the caller then keeps the fixed configured decoy TTL). */
int tcpdpi_hops_from_ttl(int ttl);

/* Decoy TTL for a path `nhops` long: nhops - margin, floored at `min_ttl` (and
 * never below 1), so the decoy dies one or more hops before the server. */
int tcpdpi_decoy_ttl(int nhops, int margin, int min_ttl);

/* Bounded, self-expiring per-destination table of measured hop counts, keyed by
 * the server's IPv4 address (network byte order). Written when its SYN-ACK is
 * seen, read when its ClientHello is about to be faked. Used only from the
 * backend's single packet-loop thread, so no locking. */
#define TCPDPI_HOPS_CAP     512    /* at most this many destinations remembered */
#define TCPDPI_HOPS_TTL_MS  120000 /* an entry older than this is ignored/reused */
void tcpdpi_hops_reset(void);
void tcpdpi_hops_put(uint32_t ip_be, int hops, uint64_t now_ms);
int  tcpdpi_hops_get(uint32_t ip_be, uint64_t now_ms); /* 0 if absent/expired */

/* ───────── raw IPv4 TCP segment builders ─────────
 * Each writes one complete IPv4 + TCP segment into dst (capacity dstcap) from a
 * header template (the captured packet's IP and TCP headers) plus new fields,
 * and fills in the IPv4 total length, the IP ID, the IPv4 header checksum and
 * the TCP checksum. With bad_tcp_csum != 0 the TCP checksum is deliberately
 * inverted (TurkishDPI: except that a correct value of 0x0000 becomes 0x5a5a,
 * since its inverse 0xffff would be the same one's-complement value - see
 * tcpdpi_bad_csum) so the destination drops the segment (a decoy the DPI still ingests
 * but the server never accepts). ihl and tcphl are the header lengths in bytes.
 * Return the segment length, or 0 on any error (bad lengths, capacity) — never
 * a partially written buffer. */

/* A copy of the headers carrying payload[0,seg_len) at sequence `seq` with IP
 * TTL `ttl` and IP id `ip_id`. Used for the real split parts and the fakes. */
int tcpdpi_build_segment4(uint8_t *dst, size_t dstcap,
                          const uint8_t *ip_tmpl, int ihl,
                          const uint8_t *tcp_tmpl, int tcphl,
                          uint16_t ip_id, uint32_t seq, int ttl,
                          const uint8_t *payload, int seg_len,
                          int bad_tcp_csum);

/* seqovl (zapret split-seqovl): the real first segment, but its sequence number
 * moved back by `overlap` and `overlap` `pattern` bytes prepended to the
 * payload. The server discards the out-of-window prefix and keeps
 * real[0,real_len); the DPI reads the pattern bytes first. Good checksum,
 * normal TTL. `overlap` must be in [1, seq] and the result must fit dstcap. */
int tcpdpi_build_seqovl4(uint8_t *dst, size_t dstcap,
                         const uint8_t *ip_tmpl, int ihl,
                         const uint8_t *tcp_tmpl, int tcphl,
                         uint16_t ip_id, uint32_t seq, int ttl,
                         const uint8_t *real, int real_len,
                         int overlap, uint8_t pattern);

/* fakedsplit / fakeddisorder: the real payload split at `split_pos` into two
 * real segments, with one low-TTL junk fake at the split boundary mixed in.
 *   disorder == 0 (fakedsplit)   : real[0,split) , fake@split , real[split,n)
 *   disorder != 0 (fakeddisorder): real[split,n), fake@0     , real[0,split)
 * The real segments carry `ttl` and a good checksum; the one fake carries
 * `fake_ttl`, `pattern` junk and a bad TCP checksum, so it can never be
 * accepted by the server however the TTL lands. Fills segs[0..2] and *nsegs
 * (always 3), each a complete IPv4+TCP segment. Returns 1, or 0 on error. */
typedef struct {
  uint8_t data[2048];
  int     len;
  int     is_fake; /* 1 for the low-TTL junk segment */
} tcpdpi_seg;

int tcpdpi_build_fakedsplit4(tcpdpi_seg segs[3], int *nsegs,
                             const uint8_t *ip_tmpl, int ihl,
                             const uint8_t *tcp_tmpl, int tcphl,
                             uint16_t ip_id, uint32_t seq, int ttl,
                             const uint8_t *real, int real_len,
                             int split_pos, int fake_ttl, uint8_t pattern,
                             int disorder);

/* ───────── cutting the real first segment (zapret multisplit / multidisorder) ─────────
 * The plain decoy goes first and the real ClientHello after it. Sent whole, a
 * filter the decoy does not fool reads the whole name in one segment; programs
 * that ignore the proxy (and so get none of its techniques) stay blocked that
 * way. Cut, no segment carries the name a filter matches on.
 *
 * tcpdpi_split_points: where to cut a payload whose SNI / Host value is
 * payload[host_off, host_off+host_len): one byte into the name, and in the
 * middle of its second-level label ("dis|cord" in
 * remote-auth-gateway.discord.gg; the middle of the whole name when there is
 * no such label). Fills cuts[] ascending and distinct, each in (0, plen), and
 * returns how many (0 when there is no usable name: the caller sends the
 * payload whole). */
int tcpdpi_split_points(const uint8_t *payload, int plen, int host_off, int host_len, int cuts[2]);

/* The real payload as ncuts+1 real segments cut at cuts[0..ncuts) (ascending,
 * in (0, real_len)), each with `ttl` and a good checksum and the sequence
 * number of its first byte. reverse == 0: in order; reverse != 0: last first
 * (the receiver puts them back in order; a filter that does not, never sees the
 * name). Fills segs[] and *nsegs in the order to send. Returns 1, or 0 on any
 * error (the caller sends the payload whole).
 * TurkishDPI: this, tcpdpi_build_fakedsplit4, tcpdpi_build_tlsrec4 and
 * tcpdpi_build_tlsrec_pair are no longer used by the engine (it sends the
 * plans below); they are kept as the reference implementations the unit tests
 * compare the plans against, and give exactly their original output. */
int tcpdpi_build_multisplit4(tcpdpi_seg segs[3], int *nsegs,
                             const uint8_t *ip_tmpl, int ihl,
                             const uint8_t *tcp_tmpl, int tcphl,
                             uint16_t ip_id, uint32_t seq, int ttl,
                             const uint8_t *real, int real_len,
                             const int *cuts, int ncuts, int reverse);

/* ───────── splitting the TLS record itself (zapret tlsrec, GoodbyeDPI -r) ─────────
 * The cut above is a TCP one: it puts the name across two TCP segments. A DPI
 * that reassembles the TCP stream before it looks (as some do, Türkiye's
 * Superonline among them, issue #48) reads the whole name back out of the
 * segments and blocks it anyway. The proxy gets past such a filter by splitting
 * the TLS record, not the TCP stream: the ClientHello becomes two TLS records,
 * each a valid record of its own, with the name across the boundary. Rebuilt
 * from the stream, the handshake is identical; but a filter that matches the
 * name inside one record never sees it whole. This is the single technique the
 * engine's proxy tries first (tlsrec-sni-mid), done here at the packet layer so
 * every program gets it, proxy-aware or not.
 *
 * `real` is the outbound first-payload TCP segment, which must begin with a
 * complete TLS record (real[0]==0x16, and 5 + record-length <= real_len).
 * `cut` is a byte offset into `real` (as tcpdpi_split_points returns), which
 * must fall strictly inside that record's body (5 < cut < 5 + record_len). The
 * record is split there into two records; any bytes of `real` after the first
 * record are kept, unchanged, after the second. One TCP segment is written to
 * dst at `seq`, good checksum, TTL `ttl`. It is five bytes longer than `real`
 * (the second record's own 5-byte header), so the sender's later bytes on this
 * connection sit five behind what the server now expects: the caller shifts
 * them with the sequence-translation table below. Returns the segment length,
 * or 0 on any error (the caller then sends `real` unchanged). */
int tcpdpi_build_tlsrec4(uint8_t *dst, size_t dstcap,
                         const uint8_t *ip_tmpl, int ihl,
                         const uint8_t *tcp_tmpl, int tcphl,
                         uint16_t ip_id, uint32_t seq, int ttl,
                         const uint8_t *real, int real_len, int cut);

/* The same split, emitted as two TCP segments cut at the record boundary:
 * record 1 at `seq`, then record 2 (and any trailing bytes) at seq + its length.
 * Each segment is no larger than `real`, so growing the stream by five bytes can
 * never push a segment past the path MTU (one combined segment could), and the
 * two records travel in separate segments. Fills segs[0..1] and *nsegs (2).
 * Returns 1, or 0 on any error (the caller then sends `real` unchanged). The
 * connection still grows by TCPDPI_TLSREC_GROWTH overall, tracked as below. */
int tcpdpi_build_tlsrec_pair(tcpdpi_seg segs[2], int *nsegs,
                             const uint8_t *ip_tmpl, int ihl,
                             const uint8_t *tcp_tmpl, int tcphl,
                             uint16_t ip_id, uint32_t seq, int ttl,
                             const uint8_t *real, int real_len, int cut);

/* The extra bytes tcpdpi_build_tlsrec4 adds (one TLS record header). */
#define TCPDPI_TLSREC_GROWTH 5

/* ───────── TurkishDPI: payloads of any size, cut into bounded pieces ─────────
 * WinDivert sees outbound TCP before the NIC's segmentation offload, so one
 * captured segment can hold far more than one MSS (a ClientHello with a
 * post-quantum key share is ~1.8 KB; a sender may hand over up to 64 KB).
 *
 * The caller chooses the largest payload of one crafted piece (piece_max):
 *  - a captured packet that fits one wire packet (IP total length <=
 *    TCPDPI_WIRE_MAX) keeps the original limit, TCPDPI_SEG_MAX minus its
 *    headers - so everything such a packet produces is byte-identical to the
 *    original builders (as measured on real lines);
 *  - a larger one (segmentation offload) is cut into pieces of at most
 *    TCPDPI_PIECE_MAX bytes. (The original code handled these differently:
 *    up to TCPDPI_SEG_MAX bytes it still desynced them but built pieces
 *    larger than a 1500-byte MTU, DF copied - e.g. 20 + 32 + 1460 = 1512
 *    bytes; above TCPDPI_SEG_MAX it sent the original unmodified.) That
 *    fits a PPPoE link (1492) with any IPv4
 *    headers (60 + 60 + 1200 = 1320), and the IPv6 minimum MTU (1280) while
 *    the TCP header is at most 40 bytes (40 + 40 + 1200 = 1280; the usual 20
 *    or 32). It never depends on the path MTU.
 * tcpdpi_piece_limit() makes this choice.
 *
 * A plan is a list of pieces in the order they are to be sent. Each piece is a
 * byte range [off, off+len) of the payload (sent at seq + off), a flag for a
 * decoy (junk, decoy TTL, bad checksum) and `id`, the offset added to the
 * first IP id (so all ids of one plan are distinct). The real pieces of a plan
 * cover every payload byte exactly once and are contiguous in sequence. */
#define TCPDPI_SEG_MAX    1600  /* largest crafted IPv4/IPv6 packet (bytes) */
#define TCPDPI_WIRE_MAX   1500  /* a captured packet up to this: one wire packet */
#define TCPDPI_PIECE_MAX  1200  /* payload bytes per piece of a larger one */
#define TCPDPI_PIECES_MAX 64    /* enough for 65535 + growth bytes, 2 cuts, a decoy */
#define TCPDPI_FALLBACK_CUT 2   /* the cut when a ClientHello's name is not in it */

typedef struct {
  int off;   /* first payload byte */
  int len;   /* bytes, 1..piece_max */
  int fake;  /* 1: decoy piece (pattern bytes, decoy TTL, bad TCP checksum) */
  int id;    /* added to the first IP id */
} tcpdpi_piece;

/* piece_max for a captured packet of total length pkt_len with hdr_len
 * bytes of IP + TCP headers (see above). */
static inline int tcpdpi_piece_limit(int pkt_len, int hdr_len) {
  return pkt_len <= TCPDPI_WIRE_MAX ? TCPDPI_SEG_MAX - hdr_len : TCPDPI_PIECE_MAX;
}

/* A decoy's TCP checksum from the correct one: never a value that verifies. */
uint16_t tcpdpi_bad_csum(uint16_t good);

/* The real payload [0, plen) cut at cuts[0..ncuts) (ascending, each in
 * (0, plen), ncuts 0..4), every region between two cuts further divided into
 * runs of piece_max bytes from its start (so every cut stays a piece
 * boundary). reverse == 0: sent in sequence order; reverse != 0: in strictly
 * descending sequence order - the last bytes first, the piece holding byte 0
 * last (zapret's multidisorder; with one piece per region, exactly the old
 * 2- and 3-segment orders). Piece ids follow sequence order, as the old
 * builder numbered its segments. Returns the number of pieces, or 0 on an
 * invalid cut or when more than `cap` pieces would be needed. */
int tcpdpi_plan_split(tcpdpi_piece *out, int cap, int plen, const int *cuts, int ncuts, int reverse,
                      int piece_max);

/* fakedsplit / fakeddisorder for any size: the real payload split at `split`
 * (1 <= split < plen) into A = [0,split) and B = [split,plen), each cut into
 * runs as above, with one decoy piece at the boundary that shadows the first
 * piece_max bytes of the part sent after it:
 *   disorder == 0: A (in order), decoy@split, B (in order)
 *   disorder != 0: B (descending), decoy@0, A (descending)
 * Piece ids follow the send order (as tcpdpi_build_fakedsplit4 numbers them).
 * Returns the number of pieces, 0 on error. */
int tcpdpi_plan_fakedsplit(tcpdpi_piece *out, int cap, int plen, int split, int disorder, int piece_max);

/* One piece of a plan as a complete IPv4 + TCP segment: payload data[off,
 * off+len) at seq + off with `ttl` and a good checksum, or - for a decoy
 * piece - `len` bytes of `pattern` with `fake_ttl` and a bad TCP checksum. IP
 * id = ip_id + piece->id. Returns the segment length, 0 on error. */
int tcpdpi_build_piece4(uint8_t *dst, size_t dstcap,
                        const uint8_t *ip_tmpl, int ihl,
                        const uint8_t *tcp_tmpl, int tcphl,
                        uint16_t ip_id, uint32_t seq, int ttl, int fake_ttl, uint8_t pattern,
                        const uint8_t *data, const tcpdpi_piece *piece);

/* IPv6 (fixed header only, next header TCP): a copy of the 40-byte header
 * ip6_tmpl and the TCP header with payload[0,seg_len) at `seq`, hop limit
 * `hop`, the payload length set and the TCP checksum computed (inverted when
 * bad_tcp_csum != 0, except that a correct 0x0000 becomes 0x5a5a since 0xffff
 * would be equivalent: tcpdpi_bad_csum). Returns the packet length, 0 on error. */
int tcpdpi_build_segment6(uint8_t *dst, size_t dstcap,
                          const uint8_t *ip6_tmpl, const uint8_t *tcp_tmpl, int tcphl,
                          uint32_t seq, int hop, const uint8_t *payload, int seg_len,
                          int bad_tcp_csum);

/* tcpdpi_build_piece4 for IPv6 (no IP id). */
int tcpdpi_build_piece6(uint8_t *dst, size_t dstcap,
                        const uint8_t *ip6_tmpl, const uint8_t *tcp_tmpl, int tcphl,
                        uint32_t seq, int hop, int fake_hop, uint8_t pattern,
                        const uint8_t *data, const tcpdpi_piece *piece);

/* Where the real request is cut (the engine's choice, pure):
 *   split_pos > 0: after byte split_pos (or plen-1 when shorter);
 *   else inside the name (tcpdpi_split_points);
 *   else, for a TLS ClientHello where no cut inside the name is possible -
 *   the name is not in this segment (it lies in a later one, as with a large
 *   post-quantum ClientHello) or it is too short to cut (a 1-byte name) -
 *   after byte TCPDPI_FALLBACK_CUT, the cut preset 0 uses, instead of no cut.
 * Fills cuts[] (ascending) and returns how many (0: send the payload whole). */
int tcpdpi_choose_cuts(const uint8_t *payload, int plen, int is_tls, int host_off, int host_len,
                       int split_pos, int cuts[2]);

/* The two-record payload of tcpdpi_build_tlsrec4 written to dst (capacity
 * cap, which bounds the result: any size up to cap, not only one packet).
 * Returns its length (real_len + TCPDPI_TLSREC_GROWTH) and *rec1_len, where
 * record 2 begins; 0 on any error. */
int tcpdpi_tlsrec_form(uint8_t *dst, int cap, const uint8_t *real, int real_len, int cut, int *rec1_len);

/* Recompute the IPv4 and TCP checksums of a complete IPv4+TCP segment in place
 * (good checksums), after its sequence or acknowledgement number was changed by
 * the sequence translation below. `len` is the whole packet, `ihl` the IPv4
 * header length in bytes. */
void tcpdpi_refresh_csum4(uint8_t *pkt, int len, int ihl);

/* ───────── sequence-number translation for a grown connection ─────────
 * Splitting the TLS record adds TCPDPI_TLSREC_GROWTH bytes to the one segment,
 * so from that point every byte the client sends is five earlier in the stream
 * than the byte the server now acknowledges. For the rest of the connection the
 * backend must add the growth to the sequence number of each later outbound
 * segment, and take it back off the acknowledgement number of each inbound one,
 * so both stacks stay in step. This small table remembers, per connection (its
 * four-tuple, addresses and ports in network byte order), the growth and the
 * sequence at which it began.
 *
 * It is written and read only from the backend's single packet-loop thread, so
 * no locking. Entries live until the connection's FIN or RST is seen (the
 * backend calls _end then) or, as a backstop for a connection whose close is
 * never seen, until TCPDPI_XLATE_TTL_MS of silence. The table is sized for many
 * concurrent long-lived connections (a Discord gateway socket lasts hours);
 * when it is nonetheless full of live entries, _begin returns 0 and the caller
 * does not split that connection's record rather than ever corrupt another.
 *
 * TurkishDPI changes (2.1.0):
 *  - entries are found through a hash index on the four-tuple (one or a few
 *    probes per packet whatever the number of connections; formerly a linear
 *    scan);
 *  - the table knows where the bytes were inserted (tcpdpi_xlate_split), so an
 *    acknowledgement or SACK edge inside the grown segment maps to the right
 *    client number (it never exceeds what the client sent, never goes back),
 *    and a re-sent part of the grown segment can be rebuilt;
 *  - lifetime: a closed connection's entry (both FINs, or a reset, plus a
 *    grace period) is freed by the next _begin; an entry silent longer than
 *    TCPDPI_XLATE_TTL_MS only when the table needs the room; when it is still
 *    full, the one silent longest if silent longer than TCPDPI_XLATE_EVICT_MS
 *    (see there); otherwise the new connection is refused (counted).
 *    A reset does not end the translation at once: the client may ignore it
 *    (RFC 5961) and go on, and while it does the entry stays.
 * The packet-level functions (_seq_hdr, _ack_hdr) update the TCP checksum
 * incrementally (RFC 1624) instead of recomputing it. */
#define TCPDPI_XLATE_CAP     4096
#define TCPDPI_XLATE_TTL_MS  (6 * 3600 * 1000) /* a long-lived socket, untouched */

/* TurkishDPI: one connection's growth. The client's bytes before `ins` keep
 * their sequence numbers; `growth` bytes were inserted before the client's
 * byte `ins`, which with everything after it moves up by `growth`. For the
 * TLS record split: start = the ClientHello segment's sequence, ins = start +
 * the length of record 1 (header included), bytes = record 2's header and
 * len1 = record 1's new length field (on the wire at start+3, start+4; the
 * client's segment has the whole record's length there). */
typedef struct {
  uint32_t start;                          /* the grown segment's first byte */
  uint32_t ins;                            /* the inserted bytes went before this client byte */
  int      growth;                         /* 1..TCPDPI_TLSREC_GROWTH */
  uint8_t  bytes[TCPDPI_TLSREC_GROWTH];    /* the inserted bytes (known != 0) */
  uint16_t len1;                           /* record 1's length field on the wire (known != 0) */
  uint16_t seglen;                         /* payload bytes of the segment that was split (known != 0) */
  int      known;                          /* bytes and len1 filled in: a re-sent part can be rebuilt */
  int      rst_pending;                    /* out (_get): a reset passed and the client was silent since */
} tcpdpi_xlate_split;

void tcpdpi_xlate_reset(void);

/* A connection grew by `growth` bytes at outbound sequence `at_seq`. Returns 1
 * if remembered (the caller may send the grown segment), 0 if the table is full
 * of live connections (the caller must not grow this one). Refreshing an
 * existing four-tuple always succeeds. TurkishDPI: the bytes are taken as
 * inserted at at_seq (start = ins = at_seq), not known. */
int  tcpdpi_xlate_begin(uint32_t saddr, uint32_t daddr, uint16_t sport, uint16_t dport,
                        uint32_t at_seq, int growth, uint64_t now_ms);

/* TurkishDPI: the same with where and what the growth is. */
int  tcpdpi_xlate_begin_split(uint32_t saddr, uint32_t daddr, uint16_t sport, uint16_t dport,
                              const tcpdpi_xlate_split *s, uint64_t now_ms);

/* TurkishDPI: the connection's growth into *s (by the outbound four-tuple);
 * 1 when the connection is translated (its age is refreshed), 0 when not. */
int  tcpdpi_xlate_get(uint32_t saddr, uint32_t daddr, uint16_t sport, uint16_t dport,
                      tcpdpi_xlate_split *s, uint64_t now_ms);

/* TurkishDPI: the mappings (pure, serial arithmetic modulo 2^32).
 *  out: client sequence c -> wire: c at or after ins: c + growth; before: c.
 *  in:  wire acknowledgement / SACK edge w -> client:
 *         w <= ins                 -> w      (nothing inserted is covered)
 *         ins < w < ins + growth   -> ins    (only part of the inserted bytes)
 *         w >= ins + growth        -> w - growth
 *       non-decreasing in w, and in(out(c)) == c: never more than the client
 *       sent, never backwards. */
uint32_t tcpdpi_xlate_map_out(const tcpdpi_xlate_split *s, uint32_t c);
uint32_t tcpdpi_xlate_map_in(const tcpdpi_xlate_split *s, uint32_t w);

/* TurkishDPI: the TCP checksum ck after the bytes at offset `off` (from the
 * start of the TCP header) changed from oldb[0,n) to newb[0,n) - RFC 1624,
 * any alignment. For a checksum that was right it gives exactly what a full
 * computation gives (0x0000, never 0xffff). */
uint16_t tcpdpi_csum_update(uint16_t ck, int off, const uint8_t *oldb, const uint8_t *newb, int n);

/* TurkishDPI: the translation of one TCP header in place (tcp: the header,
 * tcphl bytes). csum != 0: the TCP checksum is updated incrementally; 0: it is
 * left as it is (an outbound packet whose checksum the NIC fills in).
 *  _seq_hdr: an outbound segment's sequence number;
 *  _ack_hdr: an inbound segment's acknowledgement number (when ACK is set)
 *            and every edge of its SACK option (RFC 2018); a block that covered
 *            only inserted bytes is removed (NOPs take its place); malformed
 *            options end the walk, a SACK option of another length than 2 + 8n
 *            is left alone.
 * Return 1 when something changed. */
int  tcpdpi_xlate_seq_hdr(const tcpdpi_xlate_split *s, uint8_t *tcp, int csum);
int  tcpdpi_xlate_ack_hdr(const tcpdpi_xlate_split *s, uint8_t *tcp, int tcphl, int csum);

/* Adjust an outbound segment's sequence `*seq` for its connection: += growth
 * when the segment is at or after where the growth began. Returns 1 if changed.
 * A matching entry's age is refreshed. */
int  tcpdpi_xlate_out(uint32_t saddr, uint32_t daddr, uint16_t sport, uint16_t dport,
                      uint32_t *seq, uint64_t now_ms);

/* Adjust an inbound segment's acknowledgement `*ack` for its connection
 * (TurkishDPI: with tcpdpi_xlate_map_in). The four-tuple is the inbound one
 * (server -> client); it is matched against the stored outbound tuple
 * reversed. Returns 1 if changed. */
int  tcpdpi_xlate_in(uint32_t saddr, uint32_t daddr, uint16_t sport, uint16_t dport,
                     uint32_t *ack, uint64_t now_ms);

/* Forget a connection (TurkishDPI: a new SYN reuses the four-tuple), by its
 * outbound four-tuple. */
void tcpdpi_xlate_end(uint32_t saddr, uint32_t daddr, uint16_t sport, uint16_t dport);

/* TurkishDPI: a FIN went out (inbound 0) or came in (inbound 1), by the
 * outbound four-tuple. The translation must go on through the close - the
 * FIN itself, its acknowledgement and the other side's FIN all carry shifted
 * numbers - so the entry is only retired TCPDPI_XLATE_CLOSE_MS after FINs
 * were seen both ways (it is reclaimed by the next _begin after that). */
#define TCPDPI_XLATE_CLOSE_MS 60000
void tcpdpi_xlate_fin(uint32_t saddr, uint32_t daddr, uint16_t sport, uint16_t dport,
                      int inbound, uint64_t now_ms);

/* TurkishDPI: the TCP flags of a segment of the connection (by the outbound
 * four-tuple; inbound 1 for one from the server): a reset retires the entry
 * TCPDPI_XLATE_RST_MS later unless the client sends anything but a reset
 * before that (it ignored the reset: RFC 5961 lets it); a FIN as
 * tcpdpi_xlate_fin. */
#define TCPDPI_XLATE_RST_MS 60000
void tcpdpi_xlate_flags(uint32_t saddr, uint32_t daddr, uint16_t sport, uint16_t dport,
                        int inbound, uint8_t flags, uint64_t now_ms);

/* TurkishDPI: new connections refused because the table was full of live
 * entries (they are not record-split), and entries evicted for room (silent
 * longer than TCPDPI_XLATE_EVICT_MS), since the last reset. When the table
 * is full after the closed and the TTL-silent entries went, the entry silent
 * longest is evicted if it has been silent longer than
 * TCPDPI_XLATE_EVICT_MS: an evicted connection that is still alive breaks,
 * a refused new one is merely not record-split (its site may stay blocked).
 * Windows sends TCP keep-alives only on sockets that ask for them (every 2 h
 * by default), browsers close idle HTTPS connections after minutes and
 * long-lived ones (WebSocket, push channels) send something well within 30
 * minutes - an HTTPS connection silent for 30 minutes is almost always gone.
 * Only a full table evicts, one entry per new connection. */
#define TCPDPI_XLATE_EVICT_MS (30 * 60 * 1000)
unsigned long tcpdpi_xlate_refused(void);
unsigned long tcpdpi_xlate_evicted(void);

/* How many connections are currently remembered (for the raw_stats line).
 * TurkishDPI: not counting closed or silent ones. */
int  tcpdpi_xlate_live(uint64_t now_ms);

#endif
