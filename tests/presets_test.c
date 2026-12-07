/* MSVC: /Isrc/engine /Isrc/engine/core /Isrc/app /Itests tests/presets_test.c src/engine/engine_args.c src/engine/policy.c src/engine/filtercase.c src/engine/decide.c src/engine/desync.c src/engine/core/proto.c src/engine/core/tcpdpi.c src/engine/core/udpdpi.c src/engine/core/rawscope.c */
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
#include "filtereval.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* A COPY of the app's build_args (src/app/engine_proc.c; src/app/app.c
 * before the split) - keep the two in step. Its literal pieces are below;
 * test_app_source() finds each of them in the app's source, so a change
 * there fails this test (when the test runs from the repository root). */
#define APP_PLACEHOLDER "{DNS}"
#define APP_DNS_FMT     "--resolver %s --resolver-port %u --resolver6 %s --resolver6-port %u%s"
#define APP_HYBRID      " --dns-hybrid"
#define APP_BLOCK_FMT   " --dns-block-ip %s"
#define APP_NO_PAYMENT  " --no-payment-exclude"

static void build_args(int preset, int dns, int hybrid, int payment, char *out, size_t cap) {
    const char *src = PRESETS[preset].args, *tag = strstr(src, APP_PLACEHOLDER);
    const dns_server_t *d = &DNS_SERVERS[dns];
    char dnsargs[512];
    int w;
    /* every piece must fit: a cut command line would test something else */
    w = snprintf(dnsargs, sizeof(dnsargs), APP_DNS_FMT, d->v4, d->port, d->v6, d->port, hybrid ? APP_HYBRID : "");
    CHECK(w > 0 && (size_t)w < sizeof(dnsargs));
    if (hybrid) {
        size_t l = strlen(dnsargs);
        w = snprintf(dnsargs + l, sizeof(dnsargs) - l, APP_BLOCK_FMT, "195.175.254.2");
        CHECK(w > 0 && (size_t)w < sizeof(dnsargs) - l);
    }
    if (tag) w = snprintf(out, cap, "%.*s%s%s", (int)(tag - src), src, dnsargs, tag + strlen(APP_PLACEHOLDER));
    else w = snprintf(out, cap, "%s", src);
    CHECK(w >= 0 && (size_t)w < cap);
    if (!payment) {
        size_t n = strlen(out);
        w = snprintf(out + n, cap - n, "%s", APP_NO_PAYMENT);
        CHECK(w > 0 && (size_t)w < cap - n);
    }
}

/* The copy above against the app's source: every literal piece must be in
 * the file that defines build_args. */
static void test_app_source(void) {
    static const char *const files[] = { "src/app/engine_proc.c", "src/app/app.c",
                                         "../../src/app/engine_proc.c", "../../src/app/app.c" };
    static const char *const pieces[] = { "\"" APP_PLACEHOLDER "\"", "\"" APP_DNS_FMT "\"", "\"" APP_HYBRID "\"",
                                          "\"" APP_BLOCK_FMT "\"", "\"" APP_NO_PAYMENT "\"" };
    static char text[1 << 20];
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        FILE *f = fopen(files[i], "rb");
        size_t n;
        if (!f) continue;
        n = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
        text[n] = 0;
        if (!strstr(text, "build_args(")) continue;
        for (size_t k = 0; k < sizeof(pieces) / sizeof(pieces[0]); k++) {
            if (!strstr(text, pieces[k])) printf("  %s no longer has %s: update build_args here\n", files[i], pieces[k]);
            CHECK(strstr(text, pieces[k]) != NULL);
        }
        printf("build_args copy matches %s\n", files[i]);
        return;
    }
    printf("note: the app's build_args source was not found from here (run from the repository root to compare)\n");
}

/* Every preset uses the placeholder (or no DNS options at all). */
static void test_placeholder(void) {
    for (int p = 0; p < PRESET_COUNT; p++)
        CHECK(strstr(PRESETS[p].args, APP_PLACEHOLDER) != NULL || strstr(PRESETS[p].args, "--dns") == NULL);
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
                        CHECK(diverts(&o, "hello", v6) == 1 && diverts(&o, "tls-on-80", v6) == 1);
                        CHECK(diverts(&o, "http-beyond-iplen", v6) == 0);
                        /* no record split on port 80: its later segments are never read */
                        CHECK(diverts(&o, "appdata-out-80", v6) == 0 && diverts(&o, "ack-in-80", v6) == 0);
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
    CHECK(parse_line("--resolver 1.2.3", &a) == 2 && parse_line("--resolver6 1.2.3.4", &a) == 2);
    CHECK(parse_line("--resolver-port 0", &a) == 2 && parse_line("--resolver-port 65536", &a) == 2 && parse_line("--resolver-port 53x", &a) == 2);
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
        CHECK(parse_line("--resolver 94.140.14.140 --resolver-port 5353 --dns-hybrid", &a) == 0);
        engine_args_filter(&a, 1, &o);
        CHECK(o.dns4_port == 5353 && o.dns6_port == 53 && o.dns_hybrid && !strcmp(o.dns4_addr, "94.140.14.140"));
        CHECK(((const uint8_t *)&a.dns4_port)[0] == 0x14 && ((const uint8_t *)&a.dns4_port)[1] == 0xe9);
        CHECK(parse_line("--dns-hybrid", &a) == 0 && !engine_args_hybrid(&a));           /* no resolver: no race */
    }
}

/* The resolver addresses go into the filter written from the parsed bytes,
 * never as typed: WinDivert's filter language rejects an IPv4 tail in an
 * IPv6 address (2.0.2 then failed to start with error 87). */
static void test_addresses(void) {
    static const struct { const char *in, *want; } V6[] = {
        { "::ffff:1.2.3.4", "0:0:0:0:0:ffff:102:304" },
        { "2A02:6B8::FEED:FF", "2a02:6b8:0:0:0:0:feed:ff" },
        { "2a02:6b8::feed:0ff", "2a02:6b8:0:0:0:0:feed:ff" },
        { "2a02:06b8:0000:0000:0000:0000:feed:00ff", "2a02:6b8:0:0:0:0:feed:ff" },
        { "::", "0:0:0:0:0:0:0:0" },
        { "2620:119:53::53", "2620:119:53:0:0:0:0:53" },
        { "ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255", "ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff" },
    };
    engine_args a;
    char line[256], f[POLICY_FILTER_CAP];
    policy_filter_opts o;
    for (size_t i = 0; i < sizeof(V6) / sizeof(V6[0]); i++) {
        snprintf(line, sizeof(line), "--resolver6 %s --resolver6-port 5353", V6[i].in);
        CHECK(parse_line(line, &a) == 0 && a.dns6);
        if (strcmp(a.dns6_text, V6[i].want)) printf("  %s -> %s\n", V6[i].in, a.dns6_text);
        CHECK(!strcmp(a.dns6_text, V6[i].want));
        engine_args_filter(&a, 1, &o);
        CHECK(policy_build_filter(f, sizeof(f), &o) > 0 && strstr(f, V6[i].want) &&
              (!strcmp(V6[i].in, V6[i].want) || !strstr(f, V6[i].in)));
    }
    CHECK(parse_line("--resolver 94.140.14.140", &a) == 0 && !strcmp(a.dns4_text, "94.140.14.140"));
    CHECK(parse_line("--resolver 0.0.0.0", &a) == 0 && !strcmp(a.dns4_text, "0.0.0.0"));
    CHECK(parse_line("--resolver 255.255.255.255", &a) == 0 && !strcmp(a.dns4_text, "255.255.255.255"));
}

/* ---------- the filter TEXT over the synthetic packets ----------
 * tests/filtereval.h evaluates the text policy_build_filter wrote for each
 * preset (DNS server 0 and 5, hybrid on and off, payment on and off) on
 * every filtercase packet; it must agree with filtercase_expected wherever
 * that is not EITHER. So a wrong clause fails in every CI job, not only in
 * the smoke job that has WinDivert.dll. Then the evaluator itself is shown
 * to notice clause damage (port 80 dropped from the ClientHello test, the
 * reset test loosened, the clean resolver's address changed). */
static int text_mismatches(const char *f, const policy_filter_opts *o, const engine_args *a, int quiet) {
    static uint8_t pkt[1600];
    filtercase_env env;
    int bad = 0;
    memset(&env, 0, sizeof(env));
    env.dns4 = a->dns4; env.dns6 = a->dns6;
    memcpy(env.dns4_addr, &a->dns4_addr, 4);
    memcpy(env.dns6_addr, a->dns6_addr, 16);
    env.dns4_port = o->dns4_port; env.dns6_port = o->dns6_port;
    for (int i = 0; i < filtercase_count(); i++) {
        filtercase_info info;
        int len = filtercase_build(i, &env, pkt, (int)sizeof(pkt), &info), want, got;
        if (len <= 0) continue;
        want = filtercase_expected(pkt, len, &info, o);
        got = filter_eval(f, pkt, len, info.v6, info.outbound);
        if (got < 0) { if (!quiet) printf("  evaluator cannot read the filter: %s\n", f); return 1000; }
        if (want != FILTERCASE_EITHER && got != want) {
            if (!quiet) printf("  filter text: %s is %sdiverted, must %sbe\n", info.name, got ? "" : "not ", want ? "" : "not ");
            bad++;
        }
    }
    return bad;
}

static void replace(char *f, size_t cap, const char *from, const char *to) {
    char *at = strstr(f, from), tmp[POLICY_FILTER_CAP];
    int w;
    if (!at) return;
    w = snprintf(tmp, sizeof(tmp), "%.*s%s%s", (int)(at - f), f, to, at + strlen(from));
    CHECK(w >= 0 && (size_t)w < sizeof(tmp));
    if (w < 0 || (size_t)w >= sizeof(tmp) || (size_t)w >= cap) return;   /* f stays as it was */
    memcpy(f, tmp, (size_t)w + 1);
}

static void test_filter_text(void) {
    char line[1024], f[POLICY_FILTER_CAP];
    engine_args a;
    policy_filter_opts o;
    int checked = 0;
    for (int p = 0; p < PRESET_COUNT; p++)
        for (int d = 0; d < DNS_SERVER_COUNT; d += 5)
            for (int h = 0; h <= 1; h++)
                for (int pay = 0; pay <= 1; pay++) {
                    build_args(p, d, h, pay, line, sizeof(line));
                    CHECK(parse_line(line, &a) == 0);
                    engine_args_filter(&a, a.payment, &o);
                    CHECK(policy_build_filter(f, sizeof(f), &o) > 0);
                    CHECK(text_mismatches(f, &o, &a, 0) == 0);
                    checked++;
                }
    printf("filter text evaluated for %d preset lines\n", checked);
    /* damage is noticed */
    build_args(0, 5, 1, 1, line, sizeof(line));
    CHECK(parse_line(line, &a) == 0);
    engine_args_filter(&a, a.payment, &o);
    {
        static const char *const dmg[][2] = {
            { "(tcp.DstPort == 443 or tcp.DstPort == 80)", "tcp.DstPort == 443" },
            { "tcp.Rst and tcp.PayloadLength == 0 and", "tcp.Rst and" },
            { "ip.Id <= 15", "ip.Id <= 16" },
            { "208.67.220.220", "208.67.220.221" },
            { "tcp.Payload[5] == 1", "tcp.Payload[5] == 2" },
            { "tcp.Payload[3] == 32) or (tcp.Payload[0] == 80", "tcp.Payload[3] == 33) or (tcp.Payload[0] == 80" },
        };
        for (size_t i = 0; i < sizeof(dmg) / sizeof(dmg[0]); i++) {
            CHECK(policy_build_filter(f, sizeof(f), &o) > 0);
            CHECK(strstr(f, dmg[i][0]) != NULL);
            replace(f, sizeof(f), dmg[i][0], dmg[i][1]);
            if (text_mismatches(f, &o, &a, 1) == 0) printf("  damage not noticed: %s\n", dmg[i][0]);
            CHECK(text_mismatches(f, &o, &a, 1) > 0);
        }
    }
}

/* ---------- a class is diverted iff something consumes it ----------
 * One scripted flow per family (SYN, SYN-ACK, ClientHello, alerts, data,
 * resets, port 80, QUIC, Discord voice, a second ClientHello and reset that
 * show the state the first part left) goes through decide_packet twice from
 * a fresh state: once every packet, once only the packets the filter for
 * these options diverts (filtercase_expected, which --check-args ties to the
 * real filter text in WinDivert.dll). Every packet the second run sees must
 * get exactly the same verdict and bytes; every packet it does not see must
 * have been passed unchanged by the first. A new reader of a packet class
 * that the filter does not divert fails here. It starts with an alert,
 * SYN-ACK and forged-looking reset from a server never desynced, so a reader
 * that lets those make a server "touched" or "no decoy" fails too.
 * Not in the flow: DNS (dns.c, not decide.c), and outbound packets whose IP
 * length field is 0 or below the capture by more than link padding
 * ("hello-iplen-zero", "http-beyond-iplen"): the engine takes the whole
 * capture as a large-send segment, while WinDivert's filter judges them by
 * the field and does not divert them - the engine handles them only in case
 * Windows ever hands one over. */
static const char *const FLOW[] = {
    "alert-in-other", "synack-other", "rst-forged-other", "hello-other", "rst-forged-other",
    "syn-out", "synack-in", "hello", "tls-alert-in", "hello", "ack-in", "ack-out", "appdata-out", "appdata-in",
    "encalert-out", "tls-alert-out", "tls-keyexch", "rst-real", "rst-id0-df", "rst-id16", "rst-payload",
    "rst-padded", "rst-forged-80", "tls-on-80", "appdata-out-80", "ack-in-80", "http-get", "http-body", "http-getx", "hello-iplen-stale",
    "quic-initial", "quic-short", "voice-discovery", "voice-stun", "frag-first", "frag-later", "frag-in",
    "rst-iplen-small", "rst-iplen-big", "hello", "tls-alert-out", "rst-forged", "hello", "rst-forged",
};
#define NFLOW ((int)(sizeof(FLOW) / sizeof(FLOW[0])))

typedef struct { int fed, verdict, changed; uint32_t h; } step_t;

static uint32_t fnv(uint32_t h, const uint8_t *p, int n) {
    for (int i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

static int find_case(const char *name, int v6, uint8_t *pkt, filtercase_info *info) {
    size_t k = strlen(name);
    for (int i = 0; i < filtercase_count(); i++) {
        int len = filtercase_build(i, NULL, pkt, 1600, info);
        if (len > 0 && info->v6 == v6 && !strncmp(info->name, name, k) && info->name[k] == ' ') return len;
    }
    return 0;
}

static void run_flow(const engine_args *a, const policy_filter_opts *o, int filtered, step_t *st) {
    static decide_ctx dc;
    static desync_out out;
    static uint8_t pkt[1600], before[1600];
    engine_args_decide(a, a->payment, &dc);
    decide_reset(&dc);
    for (int i = 0; i < NFLOW; i++)
        for (int v6 = 0; v6 <= 1; v6++) {
            step_t *s = &st[2 * i + v6];
            filtercase_info info;
            decide_result r;
            uint64_t now = 1000 + 10 * (uint64_t)(2 * i + v6);
            int len = find_case(FLOW[i], v6, pkt, &info), want;
            memset(s, 0, sizeof(*s));
            if (len <= 0) continue;                       /* IPv4-only case */
            want = filtercase_expected(pkt, len, &info, o);
            if (filtered && want != 1) continue;          /* not diverted (an "either" packet neither) */
            memcpy(before, pkt, (size_t)len);
            s->fed = 1;
            s->verdict = decide_packet(&dc, &out, pkt, len, v6, info.outbound, now, (uint32_t)now, &r);
            s->changed = memcmp(before, pkt, (size_t)len) != 0;
            s->h = fnv(2166136261u, pkt, len);
            if (s->verdict == DECIDE_SEND) {
                s->h = fnv(s->h, (const uint8_t *)&out.replaced, (int)sizeof(out.replaced));
                for (int k = 0; k < out.n; k++) s->h = fnv(s->h, out.pkt[k], out.len[k]);
            }
        }
}

/* Returns the number of differences; drop (if set) removes a filter feature
 * to show the check finds a consumer the filter forgot. */
static int consumer_diff(const char *line, void (*drop)(policy_filter_opts *), int quiet) {
    static step_t all[2 * NFLOW], some[2 * NFLOW];
    engine_args a;
    policy_filter_opts o;
    int bad = 0;
    CHECK(parse_line(line, &a) == 0);
    engine_args_filter(&a, a.payment, &o);
    if (drop) drop(&o);
    run_flow(&a, &o, 0, all);
    run_flow(&a, &o, 1, some);
    for (int i = 0; i < 2 * NFLOW; i++) {
        const char *name = FLOW[i / 2];
        int v6 = i & 1;
        if (!all[i].fed) continue;
        if (some[i].fed) {
            if (some[i].verdict != all[i].verdict || some[i].h != all[i].h || some[i].changed != all[i].changed) {
                if (!quiet) printf("  %s: step %d %s (IPv%d) differs when only diverted packets are fed\n", line,
                                   i / 2, name, v6 ? 6 : 4);
                bad++;
            }
        } else if (all[i].verdict != DECIDE_PASS || all[i].changed) {
            if (!quiet) printf("  %s: step %d %s (IPv%d) is not diverted but consumed (verdict %d)\n", line, i / 2,
                               name, v6 ? 6 : 4, all[i].verdict);
            bad++;
        }
    }
    return bad;
}

static void consumer_check(const char *line) { CHECK(consumer_diff(line, NULL, 0) == 0); }

/* the check has teeth: each consumer the filter "forgets" is found */
static void no_synack(policy_filter_opts *o) { o->autottl = 0; }
static void no_alerts(policy_filter_opts *o) { o->alert_watch = 0; }
static void no_resets(policy_filter_opts *o) { o->drop_rst = 0; }
static void no_quic(policy_filter_opts *o) { o->quic_block = 0; }
static void no_tlsrec(policy_filter_opts *o) { o->tlsrec = 0; }
static void no_voice(policy_filter_opts *o) { o->udp_fake = 0; }
static void decoyless(policy_filter_opts *o) { o->no_decoy = 1; }

static void test_consumers(void) {
    static const struct { const char *line; void (*drop)(policy_filter_opts *); } T[] = {
        { "--desync fake --split on --autottl 1 --drop-rst 1", no_synack },
        { "--desync fake --split on --autottl 1 --drop-rst 1", no_alerts },
        { "--desync fake --split on --autottl 1 --drop-rst 1", decoyless },
        { "--desync none --split disorder --split-pos 2 --drop-rst 1", no_resets },
        { "--desync none --split disorder --split-pos 2 --drop-rst 1", no_quic },
        { "--desync fake --split on --tlsrec 1 --drop-rst 1", no_tlsrec },
        { "--desync none --split on --udp-fake 1 --autottl 1 --drop-rst 1", no_voice },
        { "--desync none --split on --udp-fake 1 --autottl 1 --drop-rst 1", no_synack },
    };
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        int d = consumer_diff(T[i].line, T[i].drop, 1);
        if (!d) printf("  forgotten consumer not found: %s (mutation %u)\n", T[i].line, (unsigned)i);
        CHECK(d > 0);
    }
    static const char *const extra[] = {
        "--desync fake --split on --udp-fake 1 --autottl 1 --drop-rst 1",
        "--desync none --split on --udp-fake 1 --autottl 1 --drop-rst 1",
        "--desync none --split disorder --split-pos 2 --drop-rst 0 --autottl 0 --no-quic-block",
        "--desync fakedsplit --seqovl 3 --autottl 1 --drop-rst 1",
        "--desync fake --split off --tlsrec 1 --autottl 0 --drop-rst 0",
        "--desync none --split on --tlsrec 1 --drop-rst 1",
        "--desync fake --split on --autottl 1 --drop-rst 1 --no-payment-exclude",
        "--desync fake --split on --seqovl 2 --autottl 1 --fake-ttl 3 --drop-rst 1 --decoy-name www.google.com",
    };
    char line[1024];
    for (int p = 0; p < PRESET_COUNT; p++)
        for (int pay = 0; pay <= 1; pay++) {
            build_args(p, 0, 1, pay, line, sizeof(line));
            consumer_check(line);
        }
    for (size_t i = 0; i < sizeof(extra) / sizeof(extra[0]); i++) consumer_check(extra[i]);
}

int main(void) {
#ifdef _WIN32
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
#endif
    test_placeholder();
    test_app_source();
    test_presets();
    test_parser();
    test_addresses();
    test_filter_text();
    test_consumers();
    if (fails) { printf("%d of %d checks FAILED\n", fails, checks); return 1; }
    printf("presets_test: all %d checks passed\n", checks);
    return 0;
}
