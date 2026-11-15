/*
 * TurkishDPI - pure decisions of the packet engine (see policy.h).
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "policy.h"
#include "core/udpdpi.h"
#include "core/tcpdpi.h"      /* TCPDPI_INJ_RST_IPID_MAX (header only) */

/* A bounded text buffer: an append that does not fit marks it as overflowed
 * and leaves the text as it was (terminated); nothing is written past cap. */
typedef struct { char *buf; size_t cap, len; int over; } textbuf;

static void tb_init(textbuf *t, char *buf, size_t cap) {
    t->buf = buf; t->cap = cap; t->len = 0; t->over = cap == 0;
    if (cap) buf[0] = 0;
}

static void tb_add(textbuf *t, const char *fmt, ...) {
    va_list ap;
    size_t room;
    int n;
    if (t->over) return;
    room = t->cap - t->len;
    va_start(ap, fmt);
    n = vsnprintf(t->buf + t->len, room, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= room) {        /* would not fit: keep what was there */
        t->buf[t->len] = 0;
        t->over = 1;
        return;
    }
    t->len += (size_t)n;
}

/* exact: what proto_inspect (core/proto.c) calls an HTTP request - a payload
 * that starts with one of its METHODS ("GET ", "POST ", ...; case and the
 * space matter). Single payload bytes only: their indexing is the same in
 * every WinDivert 2.x (as udp_windivert_clause does). */
static const char HTTP_EXACT[] =
    "(tcp.DstPort == 80 and tcp.PayloadLength >= 4 and ("
    "(tcp.Payload[0] == 71 and tcp.Payload[1] == 69 and tcp.Payload[2] == 84 and tcp.Payload[3] == 32) or "
    "(tcp.Payload[0] == 80 and ("
    "(tcp.Payload[1] == 85 and tcp.Payload[2] == 84 and tcp.Payload[3] == 32) or "
    "(tcp.PayloadLength >= 5 and tcp.Payload[1] == 79 and tcp.Payload[2] == 83 and tcp.Payload[3] == 84 and "
    "tcp.Payload[4] == 32) or "
    "(tcp.PayloadLength >= 6 and tcp.Payload[1] == 65 and tcp.Payload[2] == 84 and tcp.Payload[3] == 67 and "
    "tcp.Payload[4] == 72 and tcp.Payload[5] == 32))) or "
    "(tcp.PayloadLength >= 5 and tcp.Payload[0] == 72 and tcp.Payload[1] == 69 and tcp.Payload[2] == 65 and "
    "tcp.Payload[3] == 68 and tcp.Payload[4] == 32) or "
    "(tcp.PayloadLength >= 6 and tcp.Payload[0] == 84 and tcp.Payload[1] == 82 and tcp.Payload[2] == 65 and "
    "tcp.Payload[3] == 67 and tcp.Payload[4] == 69 and tcp.Payload[5] == 32) or "
    "(tcp.PayloadLength >= 7 and tcp.Payload[0] == 68 and tcp.Payload[1] == 69 and tcp.Payload[2] == 76 and "
    "tcp.Payload[3] == 69 and tcp.Payload[4] == 84 and tcp.Payload[5] == 69 and tcp.Payload[6] == 32) or "
    "(tcp.PayloadLength >= 8 and tcp.Payload[0] == 79 and tcp.Payload[1] == 80 and tcp.Payload[2] == 84 and "
    "tcp.Payload[3] == 73 and tcp.Payload[4] == 79 and tcp.Payload[5] == 78 and tcp.Payload[6] == 83 and "
    "tcp.Payload[7] == 32)))";

int policy_build_filter(char *f, size_t cap, const policy_filter_opts *o) {
    char udp[1024] = "", subbuf[512];
    textbuf t, sub;
    /* Who reads what (decide.c):
     *   ClientHello out (443/80) the desync (always)
     *   client TLS alert out     the decoy-hurt watch: only with decoys
     *   HTTP request out         the desync (always)
     *   reset in                 --drop-rst (and the tlsrec translation)
     *   SYN-ACK in               the hop table, read only for a decoy's TTL
     *                            (--autottl with TCP decoys or UDP decoys)
     *   TLS alert in             the decoy-hurt watch: only with decoys
     *   every IPv4 443/80 in/out the tlsrec translation (2.0.2: 443 only,
     *                            so a ClientHello to 80 that grew lost it) */
    int decoy;
    if (!f || !o) return -1;
    decoy = !o->no_decoy;
    tb_init(&t, f, cap);
    /* outbound web: the first request (TLS handshake records, HTTP), and the
     * client's own TLS alerts (a decoy that upset the server); with the TLS
     * record split, every IPv4 443 segment (their sequence numbers move) */
    /* exact: a ClientHello to 443 or 80 (proto_inspect desyncs one on either
     * port; the 2.0.2 filter took every port-80 segment with payload) */
    tb_add(&t, "(outbound and !loopback and tcp and (%s%s or %s))",
           !o->tlsrec ? "" : o->exact ? "(ip and (tcp.DstPort == 443 or tcp.DstPort == 80)) or "
                                      : "(ip and tcp.DstPort == 443) or ",
           o->exact ? (decoy ? "(tcp.PayloadLength >= 6 and tcp.Payload[1] == 3 and ((tcp.Payload[0] == 22 and "
                               "tcp.Payload[5] == 1 and (tcp.DstPort == 443 or tcp.DstPort == 80)) or "
                               "(tcp.DstPort == 443 and tcp.Payload[0] == 21)))"
                             : "((tcp.DstPort == 443 or tcp.DstPort == 80) and tcp.PayloadLength >= 6 and "
                               "tcp.Payload[1] == 3 and tcp.Payload[0] == 22 and tcp.Payload[5] == 1)")
                    : (decoy ? "(tcp.DstPort == 443 and tcp.PayloadLength >= 6 and tcp.Payload[1] == 3 and "
                               "(tcp.Payload[0] == 22 or tcp.Payload[0] == 21))"
                             : "(tcp.DstPort == 443 and tcp.PayloadLength >= 6 and tcp.Payload[1] == 3 and "
                               "tcp.Payload[0] == 22)"),
           o->exact ? HTTP_EXACT : "(tcp.DstPort == 80 and tcp.PayloadLength > 0)");
    /* QUIC Initials (both families) and Discord voice (IPv4) */
    if (o->quic_block && udp_windivert_clause(udp, sizeof(udp), 1, 0, UDP_PREFILTER_PAYLOAD) > 0)
        tb_add(&t, " or (outbound and !loopback and udp and %s)", udp);
    if (o->udp_fake && udp_windivert_clause(udp, sizeof(udp), 0, 1, UDP_PREFILTER_PAYLOAD) > 0)
        tb_add(&t, " or (outbound and !loopback and ip and udp and %s)", udp);
    /* DNS: the system's questions, and the answers to them */
    if (o->dns4 || o->dns6 || o->exclude) {
        int hybrid = o->dns_hybrid && (o->dns4 || o->dns6);
        tb_add(&t, " or (outbound and !loopback and udp and udp.DstPort == 53)");
        if (hybrid || (!o->dns4 && !o->dns6))
            tb_add(&t, " or (inbound and !loopback and udp and udp.SrcPort == 53)");
        if (o->dns4)
            tb_add(&t, " or (inbound and !loopback and udp and ip.SrcAddr == %s and udp.SrcPort == %u)",
                   o->dns4_addr ? o->dns4_addr : "", o->dns4_port);
        if (o->dns6)
            tb_add(&t, " or (inbound and !loopback and udp and ipv6.SrcAddr == %s and udp.SrcPort == %u)",
                   o->dns6_addr ? o->dns6_addr : "", o->dns6_port);
    }
    /* inbound: forged resets, SYN-ACKs (hop distance), TLS alerts, and the
     * acknowledgements of a connection whose record was split */
    tb_init(&sub, subbuf, sizeof(subbuf));
    /* exact: the translation also runs for a ClientHello sent to port 80
     * (the outer clause already limits this to source ports 443 and 80) */
    if (o->tlsrec) tb_add(&sub, o->exact ? "ip" : "(ip and tcp.SrcPort == 443)");
    /* exact: only what tcpdpi_is_injected_rst4/6 can call forged - no
     * payload; IPv4 an IP id in the injector's small window, except id 0
     * with DF (a real Linux reset); IPv6 a zero flow label */
    if (o->drop_rst && o->exact)
        tb_add(&sub, "%s(tcp.Rst and tcp.PayloadLength == 0 and ((ip and ip.Id <= %d and (ip.Id != 0 or ip.DF == 0)) or "
                     "(ipv6 and ipv6.FlowLabel == 0)))",
               sub.len ? " or " : "", TCPDPI_INJ_RST_IPID_MAX);
    else if (o->drop_rst)
        tb_add(&sub, "%stcp.Rst", sub.len ? " or " : "");
    if (o->autottl && (decoy || o->udp_fake)) tb_add(&sub, "%s(tcp.Syn and tcp.Ack)", sub.len ? " or " : "");
    if (o->alert_watch && decoy)
        tb_add(&sub, "%s(tcp.SrcPort == 443 and tcp.PayloadLength >= 7 and tcp.Payload[0] == 21 and tcp.Payload[1] == 3)",
               sub.len ? " or " : "");
    if (sub.over) return -1;
    if (sub.len)
        tb_add(&t, " or (inbound and !loopback and tcp and (tcp.SrcPort == 443 or tcp.SrcPort == 80) and (%s))", subbuf);
    return t.over ? -1 : (int)t.len;
}

/* ECH public ("outer") names: the visible server name of a connection that
 * uses real Encrypted Client Hello. Cloudflare uses one for all its zones;
 * it is the only widely deployed one. */
static const char *const ech_public_names[] = { "cloudflare-ech.com" };

int policy_ech_public_name(const char *name, size_t len) {
    if (!name) return 0;
    if (len > 0 && name[len - 1] == '.') len--;          /* a fully qualified "name." */
    for (size_t i = 0; i < sizeof(ech_public_names) / sizeof(ech_public_names[0]); i++) {
        const char *e = ech_public_names[i];
        size_t k = 0;
        if (strlen(e) != len) continue;
        while (k < len && tolower((unsigned char)name[k]) == e[k]) k++;
        if (k == len) return 1;
    }
    return 0;
}

int policy_excluded(int enabled, const char *name, size_t name_len, const void *daddr, int v6,
                    policy_name_fn name_listed, policy_ip_fn ip_learned) {
    int named = name && name_len > 0;
    if (!enabled) return 0;
    if (named && name_listed && name_listed(name, name_len)) return 1;
    if (named && !policy_ech_public_name(name, name_len)) return 0;   /* the site's own name decides */
    return ip_learned && daddr ? ip_learned(daddr, v6) != 0 : 0;
}
