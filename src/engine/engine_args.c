/*
 * TurkishDPI - the engine's command line (see engine_args.h).
 */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine_args.h"
#include "core/proto.h"

static uint16_t to_be16(uint16_t v) {
    uint8_t b[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    uint16_t r;
    memcpy(&r, b, 2);
    return r;
}
static uint16_t from_be16(uint16_t v) {
    uint8_t b[2];
    memcpy(b, &v, 2);
    return (uint16_t)((b[0] << 8) | b[1]);
}

static int parse_port(const char *s, uint16_t *out) {
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (!end || end == s || *end || v <= 0 || v > 65535) return 0;
    *out = to_be16((uint16_t)v);
    return 1;
}

/* The resolver's address as it goes into the WinDivert filter: written from
 * the parsed bytes, never the user's text - WinDivert's filter language
 * rejects forms inet_pton accepts (an IPv4 tail "::ffff:1.2.3.4"), and only
 * digits, hex letters, dots and colons can end up in the filter. IPv6 as
 * eight hex groups without "::". */
static void addr4_text(char *out, size_t cap, const void *a4) {
    const uint8_t *b = (const uint8_t *)a4;
    snprintf(out, cap, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
}
static void addr6_text(char *out, size_t cap, const void *a6) {
    const uint8_t *b = (const uint8_t *)a6;
    snprintf(out, cap, "%x:%x:%x:%x:%x:%x:%x:%x",
             (unsigned)(b[0] << 8 | b[1]), (unsigned)(b[2] << 8 | b[3]), (unsigned)(b[4] << 8 | b[5]),
             (unsigned)(b[6] << 8 | b[7]), (unsigned)(b[8] << 8 | b[9]), (unsigned)(b[10] << 8 | b[11]),
             (unsigned)(b[12] << 8 | b[13]), (unsigned)(b[14] << 8 | b[15]));
}

/* What dns_add_block_ip accepts (dns.c). */
static int block_ip_ok(const char *s) {
    uint8_t b[16];
    return inet_pton(AF_INET, s, b) == 1 || inet_pton(AF_INET6, s, b) == 1;
}

int engine_args_parse(engine_args *a, int argc, char *argv[], const char **slots) {
    memset(a, 0, sizeof(*a));
    raw_config_defaults(&a->cfg, 4);
    a->cfg.udp_fake = 0;
    a->payment = 1;
    a->dns4_port = a->dns6_port = to_be16(53);
    a->xfiles = slots;
    a->block_ips = slots + (argc > 0 ? argc : 0);
    for (int i = 1; i < argc && !a->bad; i++) {
        const char *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        /* a missing value ends the parse (break leaves the for loop) */
#define NEED() if (!v) { a->bad = o; break; } i++
        if (!strcmp(o, "--fake-ttl")) { NEED(); a->cfg.fake_ttl = atoi(v); if (a->cfg.fake_ttl < 1 || a->cfg.fake_ttl > 255) a->bad = o; }
        else if (!strcmp(o, "--autottl")) { NEED(); a->cfg.autottl = atoi(v) ? 1 : 0; }
        else if (!strcmp(o, "--drop-rst")) { NEED(); a->cfg.drop_rst = atoi(v) ? 1 : 0; }
        else if (!strcmp(o, "--split")) {
            NEED();
            if (!strcmp(v, "off")) a->cfg.split = RAW_SPLIT_OFF;
            else if (!strcmp(v, "on")) a->cfg.split = RAW_SPLIT_ON;
            else if (!strcmp(v, "disorder")) a->cfg.split = RAW_SPLIT_DISORDER;
            else a->bad = o;
        }
        else if (!strcmp(o, "--desync")) {
            NEED();
            a->no_decoy = 0;
            if (!strcmp(v, "fake")) a->cfg.desync_mode = RAW_DESYNC_FAKE;
            else if (!strcmp(v, "fakedsplit")) a->cfg.desync_mode = RAW_DESYNC_FAKEDSPLIT;
            else if (!strcmp(v, "fakeddisorder")) a->cfg.desync_mode = RAW_DESYNC_FAKEDDISORDER;
            else if (!strcmp(v, "none")) { a->cfg.desync_mode = RAW_DESYNC_FAKE; a->no_decoy = 1; }
            else a->bad = o;
        }
        else if (!strcmp(o, "--split-pos")) { NEED(); a->split_pos = atoi(v); if (a->split_pos < 1 || a->split_pos > 1000) a->bad = o; }
        else if (!strcmp(o, "--seqovl")) { NEED(); a->cfg.seqovl = atoi(v); if (a->cfg.seqovl < 0 || a->cfg.seqovl > 1000) a->bad = o; }
        else if (!strcmp(o, "--tlsrec")) { NEED(); a->cfg.tlsrec = atoi(v) ? 1 : 0; }
        else if (!strcmp(o, "--decoy-name")) { NEED(); if (proto_decoy_name_add(v) != 0) a->bad = o; }
        else if (!strcmp(o, "--udp-fake")) { NEED(); a->cfg.udp_fake = atoi(v) ? 1 : 0; }
        else if (!strcmp(o, "--no-quic-block")) a->cfg.quic_block = 0;
        else if (!strcmp(o, "--resolver")) {
            NEED();
            if (inet_pton(AF_INET, v, &a->dns4_addr) != 1) a->bad = o;
            else { a->dns4 = 1; addr4_text(a->dns4_text, sizeof(a->dns4_text), &a->dns4_addr); }
        }
        else if (!strcmp(o, "--resolver-port")) { NEED(); if (!parse_port(v, &a->dns4_port)) a->bad = o; }
        else if (!strcmp(o, "--resolver6")) {
            NEED();
            if (inet_pton(AF_INET6, v, a->dns6_addr) != 1) a->bad = o;
            else { a->dns6 = 1; addr6_text(a->dns6_text, sizeof(a->dns6_text), a->dns6_addr); }
        }
        else if (!strcmp(o, "--resolver6-port")) { NEED(); if (!parse_port(v, &a->dns6_port)) a->bad = o; }
        else if (!strcmp(o, "--dns-hybrid")) a->dns_hybrid = 1;
        else if (!strcmp(o, "--dns-block-ip")) { NEED(); if (block_ip_ok(v)) a->block_ips[a->nblock++] = v; else a->bad = o; }
        else if (!strcmp(o, "--exclude")) { NEED(); a->xfiles[a->nxfiles++] = v; }
        else if (!strcmp(o, "--no-payment-exclude")) a->payment = 0;
        else if (!strcmp(o, "--check-args")) a->check_only = 1;
        else if (!strcmp(o, "--stop-on-stdin-eof")) a->stop_on_eof = 1;
        else if (!strcmp(o, "-h") || !strcmp(o, "--help")) { a->help = 1; return 1; }
        else a->bad = o;
#undef NEED
    }
    return a->bad ? 2 : 0;
}

int engine_args_hybrid(const engine_args *a) {
    return a->dns_hybrid && (a->dns4 || a->dns6);
}

void engine_args_filter(const engine_args *a, int exclude_on, policy_filter_opts *o) {
    memset(o, 0, sizeof(*o));
    o->tlsrec = a->cfg.tlsrec;
    o->quic_block = a->cfg.quic_block;
    o->udp_fake = a->cfg.udp_fake;
    o->drop_rst = a->cfg.drop_rst;
    o->autottl = a->cfg.autottl;
    o->alert_watch = 1;
    o->no_decoy = a->no_decoy;
    o->exact = 1;
    o->dns4 = a->dns4;
    o->dns6 = a->dns6;
    o->dns_hybrid = engine_args_hybrid(a);
    o->exclude = exclude_on;
    o->dns4_addr = a->dns4_text;
    o->dns6_addr = a->dns6_text;
    o->dns4_port = from_be16(a->dns4_port);
    o->dns6_port = from_be16(a->dns6_port);
}

void engine_args_decide(const engine_args *a, int exclude_on, decide_ctx *d) {
    memset(d, 0, sizeof(*d));
    d->cfg = a->cfg;
    d->no_decoy = a->no_decoy;
    d->dns4 = a->dns4;
    d->dns6 = a->dns6;
    d->dns4_port = from_be16(a->dns4_port);
    d->dns6_port = from_be16(a->dns6_port);
    d->dns_hybrid = engine_args_hybrid(a);
    d->dcfg.split = a->cfg.split;
    d->dcfg.desync_mode = a->cfg.desync_mode;
    d->dcfg.split_pos = a->split_pos;
    d->dcfg.seqovl = a->cfg.seqovl;
    d->dcfg.seqovl_pattern = a->cfg.seqovl_pattern;
    d->dcfg.fake_pattern = a->cfg.fake_pattern;
    d->dcfg.tlsrec = a->cfg.tlsrec;
    d->exclude = exclude_on;
}
