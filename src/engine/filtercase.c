/*
 * TurkishDPI - synthetic packets for the filter check (see filtercase.h).
 */
#include <string.h>
#include "filtercase.h"
#include "core/proto.h"
#include "core/tcpdpi.h"

enum { PAY_NONE, PAY_HELLO, PAY_CKE, PAY_ALERT, PAY_APPDATA, PAY_ENCALERT, PAY_TEXT,
       PAY_QUIC, PAY_QUIC_SHORT, PAY_DNSQ, PAY_DNSA, PAY_DISCOVERY, PAY_STUN, PAY_RSTDATA, PAY_PADDED };
enum { FROM_SERVER, FROM_CLEAN };

typedef struct {
    const char *name;
    uint8_t out, proto, flags, v4only, from;
    uint16_t sport, dport;     /* 0 in sport for an outbound case: the client's port */
    uint8_t ttl, df;
    uint16_t ipid;
    uint32_t flow;
    uint8_t pay;
    const char *text;
    uint8_t frag;              /* FRAG_*: an IPv4 fragment */
    uint8_t ipmode;            /* IPLEN_*: the IP header's length field */
    uint8_t other;             /* 1: another server (93.184.216.35 / 2001:db8::a) */
} desc_t;
enum { FRAG_NONE, FRAG_FIRST, FRAG_LATER };
/* the field: right; nonzero below the headers; past the capture; the
 * headers only; 60 payload bytes of a longer capture (stale); 0 */
enum { IPLEN_RIGHT, IPLEN_SMALL, IPLEN_BIG, IPLEN_HEADERS, IPLEN_STALE, IPLEN_ZERO };

#define TCPF(f) 6, f
#define OUT 1
#define IN 0
static const desc_t CASES[] = {
    /* outbound TLS on 443 */
    { "hello",        OUT, TCPF(0x18), 0, 0, 0, 443, 128, 1, 0x4242, 0x12345, PAY_HELLO, NULL },
    { "tls-keyexch",  OUT, TCPF(0x18), 0, 0, 0, 443, 128, 1, 0x4243, 0x12345, PAY_CKE, NULL },
    { "tls-alert-out",OUT, TCPF(0x18), 0, 0, 0, 443, 128, 1, 0x4244, 0x12345, PAY_ALERT, NULL },
    { "appdata-out",  OUT, TCPF(0x18), 0, 0, 0, 443, 128, 1, 0x4245, 0x12345, PAY_APPDATA, NULL },
    { "encalert-out", OUT, TCPF(0x18), 0, 0, 0, 443, 128, 1, 0x4246, 0x12345, PAY_ENCALERT, NULL },
    { "syn-out",      OUT, TCPF(0x02), 0, 0, 0, 443, 128, 1, 0x4247, 0x12345, PAY_NONE, NULL },
    { "ack-out",      OUT, TCPF(0x10), 0, 0, 0, 443, 128, 1, 0x4248, 0x12345, PAY_NONE, NULL },
    /* outbound on 80: every request method of proto.c, and near misses */
    { "http-get",     OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "GET / HTTP/1.1\r\nHost: example.com\r\n\r\n" },
    { "http-post",    OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "POST /f HTTP/1.1\r\n" },
    { "http-put",     OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "PUT /f HTTP/1.1\r\n" },
    { "http-head",    OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "HEAD / HTTP/1.1\r\n" },
    { "http-delete",  OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "DELETE /f HTTP/1.1\r\n" },
    { "http-options", OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "OPTIONS * HTTP/1.1\r\n" },
    { "http-patch",   OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "PATCH /f HTTP/1.1\r\n" },
    { "http-trace",   OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "TRACE / HTTP/1.1\r\n" },
    { "http-get-min", OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "GET " },
    { "http-options-min", OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "OPTIONS " },
    { "http-get3",    OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "GET" },
    { "http-getx",    OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "GETX / HTTP/1.1\r\n" },
    { "http-lower",   OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "get / HTTP/1.1\r\n" },
    { "http-post4",   OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "POST" },
    { "http-posts",   OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "POSTS / HTTP/1.1\r\n" },
    { "http-pu",      OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "PU" },
    { "http-patch5",  OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "PATCH" },
    { "http-patchy",  OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "PATCHY /" },
    { "http-delete6", OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "DELETE" },
    { "http-options7",OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "OPTIONS" },
    { "http-head4",   OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "HEAD" },
    { "http-trace5",  OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "TRACE" },
    { "http-connect", OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "CONNECT a:443 HTTP/1.1\r\n" },
    { "http-body",    OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "name=value&other=1" },
    /* a ClientHello to port 80: desynced like one to 443 (proto_inspect) */
    { "tls-on-80",    OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 0x4249, 0x12345, PAY_HELLO, NULL },
    /* later segments of such a connection: never read (no record split on
     * port 80, so nothing to translate) */
    { "appdata-out-80", OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 0x424c, 0x12345, PAY_APPDATA, NULL },
    { "ack-in-80",    IN, TCPF(0x10), 0, 0, 80, 0, 52, 1, 0x1115, 0x777, PAY_NONE, NULL },
    /* an HTTP request line after the end the IP header gives: not payload */
    { "http-beyond-iplen", OUT, TCPF(0x18), 0, 0, 0, 80, 128, 1, 1, 7, PAY_TEXT, "GET / HTTP/1.1\r\n", 0, IPLEN_HEADERS },
    /* IPv4 fragments: never changed (decide.c); diverting them is harmless */
    { "frag-first",   OUT, TCPF(0x18), 1, 0, 0, 443, 128, 0, 0x424a, 0, PAY_HELLO, NULL, FRAG_FIRST },
    { "frag-later",   OUT, TCPF(0x18), 1, 0, 0, 443, 128, 0, 0x424b, 0, PAY_HELLO, NULL, FRAG_LATER },
    { "frag-in",      IN, TCPF(0x18), 1, 0, 443, 0, 52, 0, 0x1114, 0, PAY_APPDATA, NULL, FRAG_FIRST },
    /* inbound from 443 / 80 */
    { "synack-in",    IN, TCPF(0x12), 0, 0, 443, 0, 52, 1, 0, 0x777, PAY_NONE, NULL },
    { "tls-alert-in", IN, TCPF(0x18), 0, 0, 443, 0, 52, 1, 0x1111, 0x777, PAY_ALERT, NULL },
    { "appdata-in",   IN, TCPF(0x18), 0, 0, 443, 0, 52, 1, 0x1112, 0x777, PAY_APPDATA, NULL },
    { "ack-in",       IN, TCPF(0x10), 0, 0, 443, 0, 52, 1, 0x1113, 0x777, PAY_NONE, NULL },
    { "rst-forged",   IN, TCPF(0x04), 0, 0, 443, 0, 52, 0, 3, 0, PAY_NONE, NULL },
    { "rst-forged-80",IN, TCPF(0x14), 0, 0, 80, 0, 52, 0, 3, 0, PAY_NONE, NULL },
    { "rst-real",     IN, TCPF(0x14), 0, 0, 443, 0, 52, 1, 0x7a12, 0x5a5a5, PAY_NONE, NULL },
    { "rst-id0-df",   IN, TCPF(0x14), 1, 0, 443, 0, 52, 1, 0, 0x5a5a5, PAY_NONE, NULL },
    { "rst-id0",      IN, TCPF(0x14), 1, 0, 443, 0, 52, 0, 0, 0x5a5a5, PAY_NONE, NULL },
    { "rst-id15",     IN, TCPF(0x04), 1, 0, 443, 0, 52, 1, 15, 0x5a5a5, PAY_NONE, NULL },
    { "rst-id16",     IN, TCPF(0x04), 1, 0, 443, 0, 52, 1, 16, 0x5a5a5, PAY_NONE, NULL },
    { "rst-payload",  IN, TCPF(0x04), 0, 0, 443, 0, 52, 0, 3, 0, PAY_RSTDATA, NULL },
    { "rst-padded",   IN, TCPF(0x04), 0, 0, 443, 0, 52, 0, 3, 0, PAY_PADDED, NULL },
    /* IP length fields that cannot be right: the engine uses the capture */
    { "rst-iplen-small", IN, TCPF(0x04), 0, 0, 443, 0, 52, 0, 3, 0, PAY_NONE, NULL, 0, IPLEN_SMALL },
    { "rst-iplen-big",   IN, TCPF(0x04), 0, 0, 443, 0, 52, 0, 3, 0, PAY_NONE, NULL, 0, IPLEN_BIG },
    /* a ClientHello whose field is stale (smaller than the capture) or 0:
     * the engine takes the whole capture (a large-send segment); WinDivert
     * judges by the field - it diverts the first (its first 60 bytes are a
     * ClientHello), not the second */
    { "hello-iplen-stale", OUT, TCPF(0x18), 0, 0, 0, 443, 128, 1, 0x424d, 0x12345, PAY_HELLO, NULL, 0, IPLEN_STALE },
    { "hello-iplen-zero",  OUT, TCPF(0x18), 0, 0, 0, 443, 128, 1, 0x424e, 0x12345, PAY_HELLO, NULL, 0, IPLEN_ZERO },
    /* a server the engine has not desynced (yet) */
    { "synack-other",   IN, TCPF(0x12), 0, 0, 443, 0, 52, 1, 0, 0x777, PAY_NONE, NULL, 0, 0, 1 },
    { "alert-in-other", IN, TCPF(0x18), 0, 0, 443, 0, 52, 1, 0x1116, 0x777, PAY_ALERT, NULL, 0, 0, 1 },
    { "rst-forged-other", IN, TCPF(0x04), 0, 0, 443, 0, 52, 0, 3, 0, PAY_NONE, NULL, 0, 0, 1 },
    { "hello-other",    OUT, TCPF(0x18), 0, 0, 0, 443, 128, 1, 0x424f, 0x12345, PAY_HELLO, NULL, 0, 0, 1 },
    { "rst-other-port", IN, TCPF(0x04), 0, 0, 8443, 0, 52, 0, 3, 0, PAY_NONE, NULL },
    /* UDP */
    { "quic-initial", OUT, 17, 0, 0, 0, 0, 443, 128, 0, 1, 7, PAY_QUIC, NULL },
    { "quic-short",   OUT, 17, 0, 0, 0, 0, 443, 128, 0, 1, 7, PAY_QUIC_SHORT, NULL },
    { "dns-query",    OUT, 17, 0, 0, 0, 0, 53, 128, 0, 1, 7, PAY_DNSQ, NULL },
    { "dns-answer",   IN, 17, 0, 0, FROM_SERVER, 53, 0, 60, 0, 2, 7, PAY_DNSA, NULL },
    { "dns-clean",    IN, 17, 0, 0, FROM_CLEAN, 0, 0, 60, 0, 2, 7, PAY_DNSA, NULL },
    { "voice-discovery", OUT, 17, 0, 1, 0, 0, 50003, 128, 0, 1, 7, PAY_DISCOVERY, NULL },
    { "voice-stun",   OUT, 17, 0, 1, 0, 0, 3478, 128, 0, 1, 7, PAY_STUN, NULL },
};
#define NCASES ((int)(sizeof(CASES) / sizeof(CASES[0])))

int filtercase_count(void) { return 2 * NCASES; }

static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static unsigned rd16(const uint8_t *p) { return (unsigned)((p[0] << 8) | p[1]); }

/* A ClientHello naming example.com, as browsers send it in short. */
static int hello(uint8_t *b) {
    static const char host[] = "example.com";
    int hl = (int)sizeof(host) - 1, p = 0, plen = 120;
    b[p++] = 0x16; b[p++] = 3; b[p++] = 1; wr16(b + p, (unsigned)(plen - 5)); p += 2;
    b[p++] = 1; b[p++] = 0; wr16(b + p, (unsigned)(plen - 9)); p += 2;
    b[p++] = 3; b[p++] = 3;
    for (int i = 0; i < 32; i++) b[p++] = (uint8_t)(i * 7);
    b[p++] = 0;                                       /* session id */
    b[p++] = 0; b[p++] = 2; b[p++] = 0x13; b[p++] = 0x01;
    b[p++] = 1; b[p++] = 0;
    wr16(b + p, (unsigned)(plen - p - 2)); p += 2;
    b[p++] = 0; b[p++] = 0; wr16(b + p, (unsigned)(hl + 5)); p += 2; wr16(b + p, (unsigned)(hl + 3)); p += 2;
    b[p++] = 0; wr16(b + p, (unsigned)hl); p += 2; memcpy(b + p, host, (size_t)hl); p += hl;
    b[p++] = 0; b[p++] = 0x15; wr16(b + p, (unsigned)(plen - p - 2)); p += 2;
    while (p < plen) b[p++] = 0;
    return plen;
}

static int payload(const desc_t *d, uint8_t *b) {
    int n = 0;
    switch (d->pay) {
    case PAY_HELLO: return hello(b);
    case PAY_CKE:                                     /* TLS 1.2 ClientKeyExchange */
        b[0] = 0x16; b[1] = 3; b[2] = 3; wr16(b + 3, 37); b[5] = 0x10; b[6] = 0; wr16(b + 7, 33); b[9] = 32;
        for (n = 10; n < 42; n++) b[n] = (uint8_t)n;
        return 42;
    case PAY_ALERT:
        b[0] = 0x15; b[1] = 3; b[2] = 3; wr16(b + 3, 2); b[5] = 2; b[6] = 40;
        return 7;
    case PAY_APPDATA:
        b[0] = 0x17; b[1] = 3; b[2] = 3; wr16(b + 3, 32);
        for (n = 5; n < 37; n++) b[n] = (uint8_t)(n * 3);
        return 37;
    case PAY_ENCALERT:
        b[0] = 0x17; b[1] = 3; b[2] = 3; wr16(b + 3, 19);
        for (n = 5; n < 24; n++) b[n] = (uint8_t)(n * 5);
        return 24;
    case PAY_TEXT:
        n = (int)strlen(d->text);
        memcpy(b, d->text, (size_t)n);
        return n;
    case PAY_QUIC:
        b[0] = 0xc3; wr32(b + 1, 1); b[5] = 8;
        for (n = 6; n < 40; n++) b[n] = (uint8_t)n;
        return 40;
    case PAY_QUIC_SHORT:
        b[0] = 0x43;
        for (n = 1; n < 40; n++) b[n] = (uint8_t)n;
        return 40;
    case PAY_DNSQ:
    case PAY_DNSA: {
        static const uint8_t q[] = { 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 3, 'c', 'o', 'm', 0, 0, 1, 0, 1 };
        wr16(b, 0x1234); wr16(b + 2, d->pay == PAY_DNSA ? 0x8180 : 0x0100);
        wr16(b + 4, 1); wr16(b + 6, d->pay == PAY_DNSA ? 1 : 0); wr16(b + 8, 0); wr16(b + 10, 0);
        memcpy(b + 12, q, sizeof(q));
        n = 12 + (int)sizeof(q);
        if (d->pay == PAY_DNSA) {
            static const uint8_t a[] = { 0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 93, 184, 216, 34 };
            memcpy(b + n, a, sizeof(a));
            n += (int)sizeof(a);
        }
        return n;
    }
    case PAY_DISCOVERY:
        memset(b, 0, 74);
        b[1] = 1; b[3] = 70;
        return 74;
    case PAY_STUN:
        memset(b, 0, 20);
        b[1] = 1; b[4] = 0x21; b[5] = 0x12; b[6] = 0xa4; b[7] = 0x42;
        return 20;
    case PAY_RSTDATA:
        memcpy(b, "oops", 4);
        return 4;
    default:
        return 0;
    }
}

int filtercase_build(int i, const filtercase_env *env, uint8_t *buf, int cap, filtercase_info *info) {
    static const uint8_t loc4[4] = { 192, 168, 1, 10 }, rem4[4] = { 93, 184, 216, 34 };
    static const uint8_t loc6[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5 };
    static const uint8_t rem6[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9 };
    static const uint8_t rem4b[4] = { 93, 184, 216, 35 };
    static const uint8_t rem6b[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x0a };
    const desc_t *d;
    uint8_t pay[200];
    int v6, l3, l4len, plen, len;
    uint16_t sport, dport;
    const uint8_t *remote;
    if (i < 0 || i >= 2 * NCASES || !buf || cap < 1600) return 0;
    d = &CASES[i / 2];
    v6 = i & 1;
    if (v6 && d->v4only) return 0;
    remote = d->other ? (v6 ? rem6b : rem4b) : v6 ? rem6 : rem4;
    sport = d->out ? 50123 : d->sport;
    dport = d->out ? d->dport : 50123;
    if (d->from == FROM_CLEAN) {
        if (v6 ? !env || !env->dns6 : !env || !env->dns4) return 0;
        remote = v6 ? env->dns6_addr : env->dns4_addr;
        sport = v6 ? env->dns6_port : env->dns4_port;
    }
    plen = payload(d, pay);
    l3 = v6 ? 40 : 20;
    l4len = d->proto == 6 ? 20 : 8;
    len = l3 + l4len + plen;
    memset(buf, 0, (size_t)(l3 + l4len));
    if (v6) {
        buf[0] = (uint8_t)(0x60 | 0);
        buf[1] = (uint8_t)((d->flow >> 16) & 0x0f); buf[2] = (uint8_t)(d->flow >> 8); buf[3] = (uint8_t)d->flow;
        wr16(buf + 4, (unsigned)(l4len + plen)); buf[6] = d->proto; buf[7] = d->ttl;
        memcpy(buf + 8, d->out ? loc6 : remote, 16);
        memcpy(buf + 24, d->out ? remote : loc6, 16);
    } else {
        buf[0] = 0x45; wr16(buf + 2, (unsigned)len); wr16(buf + 4, d->ipid); buf[6] = d->df ? 0x40 : 0;
        buf[8] = d->ttl; buf[9] = d->proto;
        memcpy(buf + 12, d->out ? loc4 : remote, 4);
        memcpy(buf + 16, d->out ? remote : loc4, 4);
    }
    wr16(buf + l3, sport);
    wr16(buf + l3 + 2, dport);
    if (d->proto == 6) {
        wr32(buf + l3 + 4, 0x10000000u); wr32(buf + l3 + 8, (d->flags & 0x10) ? 0x20000000u : 0);
        buf[l3 + 12] = 0x50; buf[l3 + 13] = d->flags; wr16(buf + l3 + 14, 64240);
    } else {
        wr16(buf + l3 + 4, (unsigned)(8 + plen));
    }
    memcpy(buf + l3 + l4len, pay, (size_t)plen);
    if (!v6 && d->frag == FRAG_FIRST) buf[6] |= 0x20;                 /* MF */
    if (!v6 && d->frag == FRAG_LATER) wr16(buf + 6, 185);             /* offset 1480 */
    if (d->ipmode == IPLEN_SMALL) { if (v6) wr16(buf + 4, 4); else wr16(buf + 2, 10); }
    if (d->ipmode == IPLEN_BIG) { if (v6) wr16(buf + 4, (unsigned)(l4len + plen + 20)); else wr16(buf + 2, (unsigned)(len + 20)); }
    if (d->ipmode == IPLEN_HEADERS) { if (v6) wr16(buf + 4, (unsigned)l4len); else wr16(buf + 2, (unsigned)(l3 + l4len)); }
    if (d->ipmode == IPLEN_STALE) { if (v6) wr16(buf + 4, (unsigned)(l4len + 60)); else wr16(buf + 2, (unsigned)(l3 + l4len + 60)); }
    if (d->ipmode == IPLEN_ZERO) wr16(buf + (v6 ? 4 : 2), 0);
    if (d->pay == PAY_PADDED) {            /* link padding after the IP packet */
        memset(buf + len, 0, 6);
        len += 6;
    }
    if (info) {
        size_t k = strlen(d->name);
        if (k > sizeof(info->name) - 6) k = sizeof(info->name) - 6;
        memcpy(info->name, d->name, k);
        memcpy(info->name + k, v6 ? " (v6)" : " (v4)", 6);
        info->v6 = v6;
        info->outbound = d->out;
        info->from_clean = d->from == FROM_CLEAN;
    }
    return len;
}

/* What the filter must divert, from what the engine reads (decide.c and
 * dns.c through engine.c): */
int filtercase_expected(const uint8_t *pkt, int len, const filtercase_info *info, const policy_filter_opts *o) {
    int v6 = info->v6, l3 = v6 ? 40 : 20, proto = pkt[v6 ? 6 : 9];
    int decoy = !o->no_decoy, dnsany = o->dns4 || o->dns6 || o->exclude;
    int hybrid = o->dns_hybrid && (o->dns4 || o->dns6);
    unsigned sport = rd16(pkt + l3), dport = rd16(pkt + l3 + 2);
    /* the IP packet: bytes after the length the IP header gives are not
     * payload (decide.c); a length field below the headers or past the
     * capture is ignored there - WinDivert may treat it either way, and the
     * engine passes such a packet like any other it does not act on */
    int l4min = proto == 6 ? 20 : 8;
    int iplen = v6 ? 40 + (int)rd16(pkt + 4) : (int)rd16(pkt + 2);
    if (iplen < l3 + l4min || iplen > len) return FILTERCASE_EITHER;
    len = iplen;
    /* IPv4 fragments: decide.c never changes one */
    if (!v6 && proto == 6 && (rd16(pkt + 6) & 0x3fff)) return FILTERCASE_EITHER;
    if (proto == 6) {
        int tcphl = ((pkt[l3 + 12] >> 4) & 0x0f) * 4, plen = len - l3 - tcphl;
        const uint8_t *p = pkt + l3 + tcphl;
        uint8_t flags = pkt[l3 + 13];
        if (info->outbound) {
            proto_info pi;
            int rec = plen >= 6 && p[1] == 3;
            if (dport != 443 && dport != 80) return 0;
            /* sequence translation (the record split only on 443) */
            if (dport == 443 && o->tlsrec && !v6) return 1;
            if (!o->exact)                                            /* the 2.0.2 filter */
                return dport == 80 ? plen > 0 : rec && (p[0] == 22 || (decoy && p[0] == 21));
            proto_inspect(p, (size_t)(plen > 0 ? plen : 0), &pi);
            /* the desync: a ClientHello on either port, an HTTP request on
             * 80 (one on 443 was never diverted, before 2.1.0 either) */
            if (pi.kind == PROTO_TLS || (dport == 80 && pi.kind == PROTO_HTTP)) return 1;
            return dport == 443 && decoy && rec && p[0] == 21;        /* decoy-hurt watch */
        }
        if (sport != 443 && sport != 80) return 0;
        if (o->tlsrec && !v6 && sport == 443) return 1;               /* ack translation */
        if (o->drop_rst && (flags & 0x04) &&
            (!o->exact || (v6 ? tcpdpi_is_injected_rst6(pkt, len) : tcpdpi_is_injected_rst4(pkt, len))))
            return 1;                                                 /* forged resets */
        if (o->autottl && (decoy || o->udp_fake) && (flags & 0x12) == 0x12) return 1;  /* hop distance */
        return o->alert_watch && decoy && sport == 443 && plen >= 7 && p[0] == 21 && p[1] == 3;
    }
    if (proto == 17) {
        int plen = len - l3 - 8;
        const uint8_t *p = pkt + l3 + 8;
        if (info->outbound) {
            if (dport == 53) return dnsany;
            if (o->quic_block && dport == 443 && plen >= 5 && p[0] >= 128) return 1;
            return o->udp_fake && !v6 && (dport == 3478 || (dport >= 19302 && dport <= 19309) || dport >= 50000) &&
                   plen >= 20 && p[0] == 0 && p[1] == 1 &&
                   ((plen == 74 && p[2] == 0 && p[3] == 70) || (p[4] == 0x21 && p[5] == 0x12 && p[6] == 0xa4 && p[7] == 0x42));
        }
        if (!dnsany) return 0;
        if (info->from_clean) return v6 ? o->dns6 : o->dns4;   /* its exact address and port */
        return sport == 53 && (hybrid || (!o->dns4 && !o->dns6));
    }
    return 0;
}
