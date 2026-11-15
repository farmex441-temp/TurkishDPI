/* MSVC: /Isrc/engine /Isrc/engine/core /Isrc/app tests/presets_test.c src/engine/engine_args.c src/engine/policy.c src/engine/filtercase.c src/engine/decide.c src/engine/desync.c src/engine/core/proto.c src/engine/core/tcpdpi.c src/engine/core/udpdpi.c src/engine/core/rawscope.c */
/*
 * TurkishDPI: every strategy preset of src/app/presets.h, with every clean
 * DNS server substituted for {DNS} as the app does (hybrid race on and off,
 * payment protection on and off), goes through the engine's argument parser
 * (src/engine/engine_args.c) and its filter builder with the fit check - a
 * broken preset fails here in every CI job, without WinDivert. Also:
 *  - which packet classes each preset diverts (filtercase.c's cases): the
 *    table in the report, e.g. preset 0 sees no SYN-ACK and no TLS alert;
 *  - the parser's errors.
 * "--engine --check-args" (smoke.ps1) runs the same lines through
 * WinDivert.dll's own filter compiler and evaluator.
 *
 *   gcc -O2 -Wall -Isrc/engine -Isrc/engine/core -Isrc/app tests/presets_test.c src/engine/engine_args.c \
 *       src/engine/policy.c src/engine/filtercase.c src/engine/decide.c src/engine/desync.c \
 *       src/engine/core/proto.c src/engine/core/tcpdpi.c src/engine/core/udpdpi.c src/engine/core/rawscope.c \
 *       -lws2_32 -o build/presets_test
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
#include <wchar.h>
#include "engine_args.h"
#include "filtercase.h"
#include "core/proto.h"
#include "presets.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* The app's build_args (src/app/app.c): {DNS} replaced, the block-page
 * addresses after --dns-hybrid, " --no-payment-exclude" appended. */
static void build_args(int preset, int dns, int hybrid, int payment, char *out, size_t cap) {
    const char *src = PRESETS[preset].args, *tag = strstr(src, "{DNS}");
    const dns_server_t *d = &DNS_SERVERS[dns];
    char dnsargs[512];
    snprintf(dnsargs, sizeof(dnsargs), "--dns-addr %s --dns-port %u --dnsv6-addr %s --dnsv6-port %u%s",
             d->v4, d->port, d->v6, d->port, hybrid ? " --dns-hybrid --dns-block-ip 195.175.254.2" : "");
    if (tag) snprintf(out, cap, "%.*s%s%s", (int)(tag - src), src, dnsargs, tag + 5);
    else snprintf(out, cap, "%s", src);
    if (!payment) {
        size_t n = strlen(out);
        snprintf(out + n, cap - n, "%s", " --no-payment-exclude");
    }
}

/* Splits line in place into argv[1..] (argv[0] = "engine"); returns argc. */
static int split(char *line, char **argv, int max) {
    int n = 0;
    argv[n++] = (char *)"engine";
    for (char *t = strtok(line, " "); t && n < max; t = strtok(NULL, " ")) argv[n++] = t;
    return n;
}

static int parse_line(const char *text, engine_args *a) {
    static char line[1024];
    static const char *slots[128];
    char *argv[64];
    int argc;
    snprintf(line, sizeof(line), "%s", text);
    argc = split(line, argv, 64);
    proto_decoy_names_reset();
    return engine_args_parse(a, argc, argv, slots);
}

/* Which classes the filter of a diverts, by case name prefix. */
static int diverts(const policy_filter_opts *o, const char *name, int v6) {
    static uint8_t pkt[1600];
    filtercase_env env;
    memset(&env, 0, sizeof(env));
    for (int i = 0; i < filtercase_count(); i++) {
        filtercase_info info;
        int len = filtercase_build(i, &env, pkt, (int)sizeof(pkt), &info);
        size_t k = strlen(name);
        if (len <= 0 || info.v6 != v6) continue;
        if (!strncmp(info.name, name, k) && info.name[k] == ' ') return filtercase_expected(pkt, len, &info, o);
    }
    printf("  no case %s\n", name);
    return -1;
}

static void test_presets(void) {
    /* per preset: SYN-ACK in, TLS alert in, forged reset in, real reset in,
     * application data in, client alert out, TLS 1.2 key exchange out (IPv4) */
    static const struct { int synack, alert, rst, rstreal, datain, alertout, keyex; } T[] = {
        { 0, 0, 1, 0, 0, 0, 0 },   /* 0 Ters bölme (önerilen) */
        { 0, 1, 1, 0, 0, 1, 0 },   /* 1 + decoy TTL 5, --autottl 0 */
        { 1, 1, 1, 0, 0, 1, 0 },   /* 2 fakeddisorder, measured TTL */
        { 0, 1, 1, 0, 0, 1, 0 },   /* 3 split + decoy TTL 5, --autottl 0 */
        { 1, 1, 1, 1, 1, 1, 1 },   /* 4 tlsrec: every IPv4 443 segment */
        { 1, 1, 1, 0, 0, 1, 0 },   /* 5 */
        { 1, 1, 1, 0, 0, 1, 0 },   /* 6 */
        { 0, 0, 1, 0, 0, 0, 0 },   /* 7 = 0 without DNS redirection */
        { 0, 1, 1, 0, 0, 1, 0 },   /* 8 = 1 */
        { 1, 1, 1, 1, 1, 1, 1 },   /* 9 = 4 */
    };
    CHECK(PRESET_COUNT == (int)(sizeof(T) / sizeof(T[0])));
    for (int p = 0; p < PRESET_COUNT; p++) {
        for (int d = 0; d < DNS_SERVER_COUNT; d++)
            for (int h = 0; h <= 1; h++)
                for (int pay = 0; pay <= 1; pay++) {
                    char line[1024], f[POLICY_FILTER_CAP];
                    engine_args a;
                    policy_filter_opts o;
                    int r, n;
                    build_args(p, d, h, pay, line, sizeof(line));
                    r = parse_line(line, &a);
                    if (r != 0) printf("  preset %d: %s: parse %d at %s\n", p, line, r, a.bad ? a.bad : "?");
                    CHECK(r == 0);
                    engine_args_filter(&a, a.payment, &o);
                    n = policy_build_filter(f, sizeof(f), &o);
                    CHECK(n > 0 && n < POLICY_FILTER_CAP);
                    if (strstr(PRESETS[p].args, "{DNS}")) {
                        CHECK(a.dns4 && a.dns6 && engine_args_hybrid(&a) == h);
                        CHECK(strstr(f, DNS_SERVERS[d].v4) != NULL);
                    }
                    /* the table, IPv4 and IPv6 (the tlsrec rows only for IPv4) */
                    for (int v6 = 0; v6 <= 1; v6++) {
                        int t4 = !v6;
                        CHECK(diverts(&o, "hello", v6) == 1);
                        CHECK(diverts(&o, "http-get", v6) == 1 && diverts(&o, "http-body", v6) == 0);
                        CHECK(diverts(&o, "synack-in", v6) == T[p].synack);
                        CHECK(diverts(&o, "tls-alert-in", v6) == T[p].alert);
                        CHECK(diverts(&o, "rst-forged", v6) == T[p].rst);
                        CHECK(diverts(&o, "rst-real", v6) == (t4 ? T[p].rstreal : 0));
                        CHECK(diverts(&o, "appdata-in", v6) == (t4 ? T[p].datain : 0));
                        CHECK(diverts(&o, "tls-alert-out", v6) == T[p].alertout);
                        CHECK(diverts(&o, "tls-keyexch", v6) == (t4 ? T[p].keyex : 0));
                        CHECK(diverts(&o, "quic-initial", v6) == 1);
                        CHECK(diverts(&o, "dns-query", v6) == (pay || strstr(PRESETS[p].args, "{DNS}") != NULL));
                    }
                    /* the decision context follows the line */
                    {
                        decide_ctx dc;
                        engine_args_decide(&a, a.payment, &dc);
                        CHECK(dc.no_decoy == (strstr(line, "--desync none") != NULL));
                        CHECK(dc.dcfg.split_pos == (strstr(line, "--split-pos 2") ? 2 : 0));
                        CHECK(dc.cfg.tlsrec == (strstr(line, "--tlsrec 1") != NULL));
                        CHECK(dc.cfg.drop_rst == 1 && dc.cfg.quic_block == 1 && dc.cfg.udp_fake == 0);
                        CHECK(dc.dns4_port == (strstr(PRESETS[p].args, "{DNS}") ? DNS_SERVERS[d].port : 53));
                    }
                }
    }
    /* preset 0 by text: nothing inbound but resets (and DNS) */
    {
        char line[1024], f[POLICY_FILTER_CAP];
        engine_args a;
        policy_filter_opts o;
        build_args(0, 0, 1, 1, line, sizeof(line));
        CHECK(parse_line(line, &a) == 0);
        engine_args_filter(&a, 1, &o);
        CHECK(policy_build_filter(f, sizeof(f), &o) > 0);
        CHECK(!strstr(f, "tcp.Syn") && !strstr(f, "tcp.Payload[0] == 21") && strstr(f, "ipv6.FlowLabel == 0"));
        printf("preset 0 filter (%u bytes): %s\n", (unsigned)strlen(f), f);
    }
}

static void test_parser(void) {
    engine_args a;
    CHECK(parse_line("", &a) == 0 && a.payment && !a.no_decoy && a.cfg.autottl && a.cfg.drop_rst && !a.cfg.udp_fake);
    CHECK(parse_line("--help", &a) == 1 && a.help);
    CHECK(parse_line("--desync none --bogus", &a) == 2 && !strcmp(a.bad, "--bogus"));
    CHECK(parse_line("--fake-ttl", &a) == 2 && !strcmp(a.bad, "--fake-ttl"));            /* missing value */
    CHECK(parse_line("--fake-ttl 0", &a) == 2 && parse_line("--fake-ttl 256", &a) == 2);
    CHECK(parse_line("--split sideways", &a) == 2 && parse_line("--desync wild", &a) == 2);
    CHECK(parse_line("--split-pos 0", &a) == 2 && parse_line("--split-pos 1001", &a) == 2);
    CHECK(parse_line("--seqovl -1", &a) == 2);
    CHECK(parse_line("--dns-addr 1.2.3", &a) == 2 && parse_line("--dnsv6-addr 1.2.3.4", &a) == 2);
    CHECK(parse_line("--dns-port 0", &a) == 2 && parse_line("--dns-port 65536", &a) == 2 && parse_line("--dns-port 53x", &a) == 2);
    CHECK(parse_line("--dns-block-ip nonsense", &a) == 2 && !strcmp(a.bad, "--dns-block-ip"));
    CHECK(parse_line("--dns-block-ip 195.175.254.2 --dns-block-ip 2a01:358:4014:a00::3", &a) == 0 && a.nblock == 2);
    CHECK(parse_line("--decoy-name nodot", &a) == 2);
    CHECK(parse_line("--exclude a.txt --exclude b.txt", &a) == 0 && a.nxfiles == 2 && !strcmp(a.xfiles[1], "b.txt"));
    CHECK(parse_line("--check-args --stop-on-stdin-eof --no-payment-exclude --no-quic-block", &a) == 0 &&
          a.check_only && a.stop_on_eof && !a.payment && !a.cfg.quic_block);
    /* --desync none after a decoy mode, and the other way round */
    CHECK(parse_line("--desync fake --desync none", &a) == 0 && a.no_decoy);
    CHECK(parse_line("--desync none --desync fakeddisorder", &a) == 0 && !a.no_decoy &&
          a.cfg.desync_mode == RAW_DESYNC_FAKEDDISORDER);
    /* the ports are kept in network order, the filter gets them in host order */
    {
        policy_filter_opts o;
        CHECK(parse_line("--dns-addr 94.140.14.140 --dns-port 5353 --dns-hybrid", &a) == 0);
        engine_args_filter(&a, 1, &o);
        CHECK(o.dns4_port == 5353 && o.dns6_port == 53 && o.dns_hybrid && !strcmp(o.dns4_addr, "94.140.14.140"));
        CHECK(((const uint8_t *)&a.dns4_port)[0] == 0x14 && ((const uint8_t *)&a.dns4_port)[1] == 0xe9);
        CHECK(parse_line("--dns-hybrid", &a) == 0 && !engine_args_hybrid(&a));           /* no resolver: no race */
    }
}

int main(void) {
#ifdef _WIN32
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
#endif
    test_presets();
    test_parser();
    if (fails) { printf("%d of %d checks FAILED\n", fails, checks); return 1; }
    printf("presets_test: all %d checks passed\n", checks);
    return 0;
}
