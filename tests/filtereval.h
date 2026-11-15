/*
 * TurkishDPI tests: a small evaluator for exactly the WinDivert filter
 * language that policy_build_filter (src/engine/policy.c) and
 * udp_windivert_clause (core/udpdpi.c) emit, so unit tests can run the
 * filter TEXT over filtercase.c's synthetic packets without WinDivert.dll.
 *
 * Grammar: expr = and {"or" and}; and = unary {"and" unary};
 * unary = "!" unary | "(" expr ")" | test; test = name [op value],
 * op one of == != >= <= > <; a bare name is true when nonzero/present.
 * Names: outbound inbound loopback ip ipv6 tcp udp, ip.Id ip.DF ip.SrcAddr,
 * ipv6.SrcAddr ipv6.FlowLabel, tcp.SrcPort tcp.DstPort tcp.PayloadLength
 * tcp.Payload[n] tcp.Rst tcp.Syn tcp.Ack, udp.SrcPort udp.DstPort
 * udp.PayloadLength udp.Payload[n]. Values: decimal, a.b.c.d, IPv6 text.
 * WinDivert's semantics as far as these filters need them: a field of a
 * layer the packet does not have, or a payload byte past the payload, makes
 * the test false; payload lengths come from the IP length field. Anything
 * else (an unknown name, a syntax error) is an error (-1), never a guess.
 *
 * Its verdicts are compared with filtercase_expected in tests/presets_test.c;
 * "--engine --check-args" compares the same cases with WinDivert.dll itself,
 * which keeps this evaluator honest.
 */
#ifndef TURKISHDPI_FILTEREVAL_H
#define TURKISHDPI_FILTEREVAL_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

typedef struct {
    const uint8_t *p;
    int len, v6, out;
    int l3, proto;          /* 6, 17, or 0: no transport layer seen */
    int l4, plen;           /* transport header offset, payload length (from the IP length field) */
    int poff;
    const char *s;          /* the text being parsed */
    int err;
} fe_t;

static unsigned fe_rd16(const uint8_t *p) { return (unsigned)((p[0] << 8) | p[1]); }

static void fe_skip(fe_t *e) { while (*e->s == ' ') e->s++; }

/* the next word (a name or a value) into w */
static int fe_word(fe_t *e, char *w, size_t cap) {
    size_t n = 0;
    fe_skip(e);
    while (*e->s && (strchr("._:[]", *e->s) || (*e->s >= '0' && *e->s <= '9') ||
                     (*e->s >= 'a' && *e->s <= 'z') || (*e->s >= 'A' && *e->s <= 'Z'))) {
        if (n + 1 < cap) w[n++] = *e->s;
        e->s++;
    }
    w[n] = 0;
    return n > 0;
}

static int fe_peek_kw(fe_t *e, const char *kw) {
    size_t k = strlen(kw);
    fe_skip(e);
    if (strncmp(e->s, kw, k)) return 0;
    if (e->s[k] && e->s[k] != ' ' && e->s[k] != '(' && e->s[k] != ')') return 0;
    e->s += k;
    return 1;
}

/* a field's value: 1 present (value in *v, address bytes in a), 0 absent */
static int fe_field(fe_t *e, const char *name, int64_t *v, uint8_t a[16], int *alen) {
    const uint8_t *p = e->p;
    int tcp = e->proto == 6, udp = e->proto == 17, idx;
    *alen = 0;
    if (!strcmp(name, "outbound")) { *v = e->out; return 1; }
    if (!strcmp(name, "inbound")) { *v = !e->out; return 1; }
    if (!strcmp(name, "loopback")) { *v = 0; return 1; }
    if (!strcmp(name, "ip")) { *v = !e->v6; return 1; }
    if (!strcmp(name, "ipv6")) { *v = e->v6; return 1; }
    if (!strcmp(name, "tcp")) { *v = tcp; return 1; }
    if (!strcmp(name, "udp")) { *v = udp; return 1; }
    if (!strncmp(name, "ip.", 3) && e->v6) return 0;
    if (!strncmp(name, "ipv6.", 5) && !e->v6) return 0;
    if (!strcmp(name, "ip.Id")) { *v = fe_rd16(p + 4); return 1; }
    if (!strcmp(name, "ip.DF")) { *v = (p[6] >> 6) & 1; return 1; }
    if (!strcmp(name, "ip.SrcAddr")) { memcpy(a, p + 12, 4); *alen = 4; return 1; }
    if (!strcmp(name, "ipv6.SrcAddr")) { memcpy(a, p + 8, 16); *alen = 16; return 1; }
    if (!strcmp(name, "ipv6.FlowLabel")) { *v = ((p[1] & 0x0f) << 16) | (p[2] << 8) | p[3]; return 1; }
    if (!strncmp(name, "tcp.", 4) && !tcp) return 0;
    if (!strncmp(name, "udp.", 4) && !udp) return 0;
    if (!strcmp(name, "tcp.SrcPort") || !strcmp(name, "udp.SrcPort")) { *v = fe_rd16(p + e->l4); return 1; }
    if (!strcmp(name, "tcp.DstPort") || !strcmp(name, "udp.DstPort")) { *v = fe_rd16(p + e->l4 + 2); return 1; }
    if (!strcmp(name, "tcp.PayloadLength") || !strcmp(name, "udp.PayloadLength")) { *v = e->plen; return 1; }
    if (!strcmp(name, "tcp.Rst")) { *v = (p[e->l4 + 13] >> 2) & 1; return 1; }
    if (!strcmp(name, "tcp.Syn")) { *v = (p[e->l4 + 13] >> 1) & 1; return 1; }
    if (!strcmp(name, "tcp.Ack")) { *v = (p[e->l4 + 13] >> 4) & 1; return 1; }
    if (sscanf(name, "tcp.Payload[%d]", &idx) == 1 || sscanf(name, "udp.Payload[%d]", &idx) == 1) {
        if (idx < 0 || idx >= e->plen) return 0;
        *v = p[e->poff + idx];
        return 1;
    }
    e->err = 1;                                       /* a name this evaluator does not know */
    return 0;
}

static int fe_expr(fe_t *e);

static int fe_test(fe_t *e) {
    char name[64], val[64], op[3] = "";
    int64_t v = 0, want = 0;
    uint8_t a[16], b[16];
    int alen = 0, present;
    if (!fe_word(e, name, sizeof(name))) { e->err = 1; return 0; }
    present = fe_field(e, name, &v, a, &alen);
    fe_skip(e);
    if (e->s[0] == '=' || e->s[0] == '!' || e->s[0] == '<' || e->s[0] == '>') {
        if (e->s[0] == '!' && e->s[1] != '=') { e->err = 1; return 0; }   /* "!" only before a test */
        op[0] = e->s[0];
        if (e->s[1] == '=') { op[1] = '='; e->s += 2; } else e->s += 1;
        if (!strcmp(op, "=")) { e->err = 1; return 0; }
        if (!fe_word(e, val, sizeof(val))) { e->err = 1; return 0; }
        if (alen) {                                   /* an address */
            int same;
            if (inet_pton(alen == 4 ? AF_INET : AF_INET6, val, b) != 1) { e->err = 1; return 0; }
            same = !memcmp(a, b, (size_t)alen);
            if (!strcmp(op, "==")) return present && same;
            if (!strcmp(op, "!=")) return present && !same;
            e->err = 1;
            return 0;
        }
        want = strtoll(val, NULL, 0);
        if (!present) return 0;
        if (!strcmp(op, "==")) return v == want;
        if (!strcmp(op, "!=")) return v != want;
        if (!strcmp(op, ">=")) return v >= want;
        if (!strcmp(op, "<=")) return v <= want;
        if (!strcmp(op, ">")) return v > want;
        if (!strcmp(op, "<")) return v < want;
        e->err = 1;
        return 0;
    }
    return present && v != 0;
}

static int fe_unary(fe_t *e) {
    fe_skip(e);
    if (*e->s == '!') { e->s++; return !fe_unary(e); }
    if (*e->s == '(') {
        int r;
        e->s++;
        r = fe_expr(e);
        fe_skip(e);
        if (*e->s != ')') { e->err = 1; return 0; }
        e->s++;
        return r;
    }
    return fe_test(e);
}

static int fe_and(fe_t *e) {
    int r = fe_unary(e);
    while (fe_peek_kw(e, "and")) r = fe_unary(e) && r;
    return r;
}

static int fe_expr(fe_t *e) {
    int r = fe_and(e);
    while (fe_peek_kw(e, "or")) r = fe_and(e) || r;
    return r;
}

/* 1 diverted, 0 not, -1 the text is outside this evaluator's grammar */
static int filter_eval(const char *filter, const uint8_t *p, int len, int v6, int outbound) {
    fe_t e;
    int r, field;
    memset(&e, 0, sizeof(e));
    e.p = p; e.len = len; e.v6 = v6; e.out = outbound; e.s = filter;
    if (v6) {
        e.l3 = 40;
        field = len >= 40 ? 40 + (int)fe_rd16(p + 4) : -1;
        if (len >= 40 && (p[6] == 6 || p[6] == 17)) e.proto = p[6];
    } else {
        e.l3 = len >= 20 ? (p[0] & 0x0f) * 4 : 20;
        field = len >= 20 ? (int)fe_rd16(p + 2) : -1;
        if (len >= 20 && (p[9] == 6 || p[9] == 17) && !(fe_rd16(p + 6) & 0x1fff)) e.proto = p[9];
    }
    /* a length field below the headers or past the capture: no transport
     * layer (these cases are not compared - FILTERCASE_EITHER) */
    e.l4 = e.l3;
    if (e.proto == 6 && field >= e.l3 + 20 && field <= len) {
        e.poff = e.l3 + ((p[e.l3 + 12] >> 4) & 0x0f) * 4;
        e.plen = field - e.poff;
        if (e.plen < 0) e.proto = 0;
    } else if (e.proto == 17 && field >= e.l3 + 8 && field <= len) {
        e.poff = e.l3 + 8;
        e.plen = field - e.poff;
    } else {
        e.proto = 0;
    }
    r = fe_expr(&e);
    fe_skip(&e);
    if (e.err || *e.s) return -1;
    return r;
}

#endif
