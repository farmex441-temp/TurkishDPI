/*
 * TurkishDPI - the packet engine.
 *
 * One WinDivert handle sees only what the engine acts on (policy.c builds the
 * filter from the features that are on): the first request of web
 * connections, QUIC Initials, DNS, and the inbound packets an enabled feature
 * reads. What happens to each packet is decided by decide.c (pure, unit
 * tested): for a TLS ClientHello or an HTTP request a decoy copy that reaches
 * the ISP's filter but dies before the server (low TTL, bad TCP checksum, the
 * name scrambled) and/or the real request cut so that no segment carries the
 * whole name (composed by desync.c); resets the filter forges against such a
 * connection are dropped. This file only receives, carries out the verdict
 * and reports.
 * Payment and bank connections are never touched (exclude.c); DNS goes to a
 * clean resolver as well (dns.c, the hybrid race).
 *
 * The packet backend this is built on - receive, decide, re-inject, the
 * crafted segments with their own checksums - is adapted from Shroudly's
 * (core/src/raw_windows.c, https://github.com/umutxyp/Shroudly), together
 * with the helpers in src/engine/core/:
 *
 *   MIT License, Copyright (c) 2026 Codeshare Technology Ltd
 *   Permission is hereby granted, free of charge, to any person obtaining a
 *   copy of this software and associated documentation files (the
 *   "Software"), to deal in the Software without restriction, including
 *   without limitation the rights to use, copy, modify, merge, publish,
 *   distribute, sublicense, and/or sell copies of the Software, and to permit
 *   persons to whom the Software is furnished to do so, subject to the
 *   following conditions: The above copyright notice and this permission
 *   notice shall be included in all copies or substantial portions of the
 *   Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.
 *   (Full text: THIRD_PARTY_LICENSES.txt.)
 *
 * TurkishDPI's own parts: WinDivert loaded only from pinned files
 * (windivert_dyn.c), the IPv6 path, DNS redirection, payment exclusion, the
 * command line and the status lines for the app.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "windivert.h"
#include "core/proto.h"
#include "core/tcpdpi.h"
#include "dns.h"
#include "exclude.h"
#include "policy.h"
#include "desync.h"
#include "decide.h"
#include "engine_args.h"
#include "engine.h"
#include "version.h"

int engine_report_stats = 0;

static engine_args args;
static decide_ctx dctx;
static desync_out dout;        /* the loop is single-threaded: one output buffer */
static HANDLE wd = INVALID_HANDLE_VALUE;

/* ---------- counters for the app ---------- */
/* maxpay: the largest TCP payload of an outbound ClientHello segment seen
 * (larger than one MSS means the stack hands segments over before NIC
 * segmentation offload). It is appended at the END of the STATS line: the
 * app's sscanf reads the first five fields and ignores what follows. */
static struct { volatile LONG packets, https, http, excluded, dns, maxpay; } stats;

static DWORD WINAPI stats_reporter(LPVOID unused) {
    LONG last[6] = { -1, -1, -1, -1, -1, -1 };
    (void)unused;
    for (;;) {
        LONG now[6] = { stats.packets, stats.https, stats.http, stats.excluded, stats.dns, stats.maxpay };
        if (memcmp(now, last, sizeof(now))) {
            memcpy(last, now, sizeof(now));
            printf("STATS packets=%ld https=%ld http=%ld excluded=%ld dns=%ld maxpay=%ld\n",
                   now[0], now[1], now[2], now[3], now[4], now[5]);
            fflush(stdout);
        }
        Sleep(2000);
    }
    return 0;
}

/* ---------- sending ---------- */
static void pass(const uint8_t *pkt, UINT len, const WINDIVERT_ADDRESS *a) {
    WinDivertSend(wd, pkt, len, NULL, a);
}

/* A crafted segment whose checksums are already in it (a deliberately bad
 * one included): marked so the stack does not recompute them. */
static void send_crafted(const uint8_t *seg, int len, const WINDIVERT_ADDRESS *base, int v6) {
    WINDIVERT_ADDRESS a = *base;
    if (len <= 0) return;
    a.Outbound = 1;
    a.IPv6 = v6 ? 1 : 0;
    a.IPChecksum = 1;
    a.TCPChecksum = 1;
    WinDivertSend(wd, seg, (UINT)len, NULL, &a);
}

/* A first request larger than one wire packet (segmentation offload) gets a
 * plain log line - the first one and then each new maximum at least 25 %
 * larger, at most LARGE_NOTES per run. Worded so that none of the app's
 * protocol prefixes ("TurkishDPI engine", "Filter activated", "Error
 * opening filter:", "STATS ") can match it. */
#define LARGE_NOTES 6
static void note_large(int plen, int v6, const desync_out *o, int excluded) {
    static int notes, last;
    if (plen <= last + last / 4 || notes >= LARGE_NOTES) return;
    last = plen;
    notes++;
    if (excluded)
        printf("Large first segment: %d bytes (IPv%d), left untouched (payment protection)\n", plen, v6 ? 6 : 4);
    else if (o->n > 0 && o->replaced)
        printf("Large first segment: %d bytes (IPv%d), sent as %d pieces%s\n", plen, v6 ? 6 : 4,
               desync_real_count(o), o->n > desync_real_count(o) ? " after a decoy" : "");
    else
        printf("Large first segment: %d bytes (IPv%d), passed unchanged%s\n", plen, v6 ? 6 : 4,
               o->n > 0 ? " after a decoy" : "");
}

/* ================= DNS ================= */
/* 1 when the packet was consumed (sent changed, or dropped). */
static int dns_outbound(uint8_t *pkt, UINT len, int v6, int l4, WINDIVERT_ADDRESS *addr) {
    uint32_t src[4] = { 0 }, dst[4] = { 0 };
    uint16_t sport, dport;
    const char *data = (const char *)pkt + l4 + 8;
    unsigned dlen = len - (UINT)l4 - 8;
    int redirect = v6 ? args.dns6 : args.dns4;
    memcpy(src, pkt + (v6 ? 8 : 12), v6 ? 16 : 4);
    memcpy(dst, pkt + (v6 ? 24 : 16), v6 ? 16 : 4);
    memcpy(&sport, pkt + l4, 2);
    memcpy(&dport, pkt + l4 + 2, 2);
    if (!dns_handle_outgoing(src, sport, dst, dport, data, dlen, (uint8_t)v6)) return 0;
    if (!redirect) return 0;                      /* only remembered (payment learning) */
    if (dns_hybrid_enabled()) pass(pkt, len, addr); /* the network's resolver asked too */
    if (v6) memcpy(pkt + 24, args.dns6_addr, 16);
    else memcpy(pkt + 16, &args.dns4_addr, 4);
    memcpy(pkt + l4 + 2, v6 ? &args.dns6_port : &args.dns4_port, 2);
    WinDivertHelperCalcChecksums(pkt, len, addr, 0);
    pass(pkt, len, addr);
    if (!dns_hybrid_enabled()) InterlockedIncrement(&stats.dns);
    return 1;
}

static int dns_inbound(uint8_t *pkt, UINT len, int v6, int l4, WINDIVERT_ADDRESS *addr) {
    uint32_t local[4] = { 0 }, remote[4] = { 0 };
    uint16_t lport, rport;
    const char *data = (const char *)pkt + l4 + 8;
    unsigned dlen = len - (UINT)l4 - 8;
    conntrack_info_t ci;
    int trusted = 0, rewrite = 0, redirect = v6 ? args.dns6 : args.dns4;
    memcpy(remote, pkt + (v6 ? 8 : 12), v6 ? 16 : 4);
    memcpy(local, pkt + (v6 ? 24 : 16), v6 ? 16 : 4);
    memcpy(&rport, pkt + l4, 2);
    memcpy(&lport, pkt + l4 + 2, 2);
    if (redirect && dns_hybrid_enabled()) {
        int v = dns_handle_incoming_hybrid(local, lport, remote, rport, data, dlen, &ci, (uint8_t)v6);
        if (v == DNS_IN_DROP) return 1;
        rewrite = v == DNS_IN_REWRITE;
        trusted = rewrite || v == DNS_IN_PASS;
    } else if (redirect) {
        int from_clean = v6 ? (rport == args.dns6_port && !memcmp(remote, args.dns6_addr, 16))
                            : (rport == args.dns4_port && remote[0] == args.dns4_addr);
        if (from_clean && dns_handle_incoming(local, lport, data, dlen, &ci, (uint8_t)v6)) {
            rewrite = 1;
            trusted = 1;
        }
    } else {
        trusted = dns_answer_matches(local, lport, remote, rport, data, dlen, (uint8_t)v6);
    }
    if (rewrite) {
        /* looks like the answer of the resolver the program asked */
        memcpy(pkt + (v6 ? 8 : 12), ci.dstip, v6 ? 16 : 4);
        memcpy(pkt + l4, &ci.dstport, 2);
        memcpy(pkt + l4 + 2, &ci.srcport, 2);
        WinDivertHelperCalcChecksums(pkt, len, addr, 0);
        if (dns_hybrid_enabled()) InterlockedIncrement(&stats.dns);
    }
    /* payment learning: only answers to our questions from the server asked
     * (or the clean one), and never one that looks forged */
    if (trusted && exclude_enabled() && !dns_answer_is_forged(data, dlen)) exclude_learn_dns(data, dlen);
    pass(pkt, len, addr);
    return 1;
}

/* ================= the loop ================= */
static int run_loop(void) {
    static uint8_t pkt[65535];
    WINDIVERT_ADDRESS addr;
    decide_result r;
    UINT len;
    int errors = 0;
    for (;;) {
        if (!WinDivertRecv(wd, pkt, sizeof(pkt), &len, &addr)) {
            DWORD e = GetLastError();
            if (e == ERROR_NO_DATA) return 0;               /* shut down */
            if (e == ERROR_INSUFFICIENT_BUFFER) continue;   /* a packet too big for us: dropped by WinDivert */
            if (++errors >= 100) {                          /* the handle is gone: let the app restart us */
                printf("Engine stopped: receive error %lu\n", (unsigned long)e);
                return 1;
            }
            Sleep(10);
            continue;
        }
        errors = 0;
        InterlockedIncrement(&stats.packets);
        switch (decide_packet(&dctx, &dout, pkt, (int)len, addr.IPv6, addr.Outbound,
                              GetTickCount64(), (uint32_t)GetTickCount(), &r)) {
        case DECIDE_DROP:
            break;
        case DECIDE_DNS_OUT:
            if (!dns_outbound(pkt, len, addr.IPv6, r.l4, &addr)) pass(pkt, len, &addr);
            break;
        case DECIDE_DNS_IN:
            dns_inbound(pkt, len, addr.IPv6, r.l4, &addr);
            break;
        case DECIDE_REWRITE:
            WinDivertHelperCalcChecksums(pkt, len, &addr, 0);
            pass(pkt, len, &addr);
            break;
        case DECIDE_SEND:
            for (int i = 0; i < dout.n; i++) {
                if (r.crafted) send_crafted(dout.pkt[i], dout.len[i], &addr, addr.IPv6);
                else WinDivertSend(wd, dout.pkt[i], (UINT)dout.len[i], NULL, &addr);
            }
            if (!dout.replaced) pass(pkt, len, &addr);
            break;
        default:
            pass(pkt, len, &addr);
            break;
        }
        if (r.tls_plen > stats.maxpay) InterlockedExchange(&stats.maxpay, r.tls_plen);
        if (r.excluded) InterlockedIncrement(&stats.excluded);
        else if (r.kind) InterlockedIncrement(r.kind == PROTO_TLS ? &stats.https : &stats.http);
        if (r.large) note_large(r.tls_plen, addr.IPv6, &dout, r.excluded);
    }
}

/* ================= command line ================= */
static void usage(void) {
    printf("TurkishDPI engine %s\n"
           "  --fake-ttl N            decoy TTL when the hop distance is unknown (default 4)\n"
           "  --autottl 0|1           decoy TTL from the measured hop distance (default 1)\n"
           "  --drop-rst 0|1          drop the resets the filter forges (default 1)\n"
           "  --split off|on|disorder cut the real request so no segment holds the whole name\n"
           "  --split-pos N           cut it after byte N instead (e.g. 2), not inside the name\n"
           "  --desync fake|fakedsplit|fakeddisorder|none   decoy technique (none: only the cut)\n"
           "  --seqovl N              overlap the first segment by N bytes (IPv4)\n"
           "  --tlsrec 0|1            split the ClientHello's TLS record in two (IPv4)\n"
           "  --decoy-name HOST       a name the network allows, carried by decoys\n"
           "  --udp-fake 0|1          decoys ahead of Discord voice datagrams (default 0)\n"
           "  --no-quic-block         keep QUIC (by default its Initial is dropped)\n"
           "  --dns-addr IP --dns-port N        clean IPv4 resolver for the system's DNS\n"
           "  --dnsv6-addr IP --dnsv6-port N    clean IPv6 resolver\n"
           "  --dns-hybrid            ask both; the first trustworthy answer wins\n"
           "  --dns-block-ip IP       a block-page address answers are checked against\n"
           "  --exclude FILE          never touch these domains (one per line)\n"
           "  --no-payment-exclude    also touch banks and payment systems (not recommended)\n",
           TURKISHDPI_VERSION_A);
}

int engine_main(int argc, char *argv[]) {
    char filter[POLICY_FILTER_CAP];
    policy_filter_opts fo;
    const char **slots = (const char **)calloc((size_t)(argc > 0 ? 2 * argc : 2), sizeof(*slots));
    WSADATA w;
    int pr;

    WSAStartup(MAKEWORD(2, 2), &w);
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!slots) {
        printf("Unknown or invalid option: out of memory\n");
        return 2;
    }
    pr = engine_args_parse(&args, argc, argv, slots);
    if (pr == 1) { usage(); free(slots); return 0; }
    if (pr == 2) {
        printf("Unknown or invalid option: %s\n", args.bad);
        usage();
        free(slots);
        return 2;
    }
    for (int i = 0; i < args.nblock; i++) dns_add_block_ip(args.block_ips[i]);
    /* the user's lists after the built-in one: until it is loaded, room is
     * reserved for it; without payment protection it is never loaded and the
     * user's lists may use the whole set */
    if (args.payment) exclude_load_builtin();
    else exclude_skip_builtin();
    /* an unreadable --exclude file is therefore reported only after the
     * whole command line was parsed (same message, usage and exit code 2) */
    for (int i = 0; i < args.nxfiles; i++) {
        if (exclude_load_list(args.xfiles[i]) < 0) {
            printf("Unknown or invalid option: --exclude %s\n", args.xfiles[i]);
            usage();
            free(slots);
            return 2;
        }
    }
    free(slots);                 /* the pointers into argv are not used any more */
    args.xfiles = args.block_ips = NULL;
    if (engine_args_hybrid(&args)) dns_set_hybrid(1);
    dns_set_clean(args.dns4_addr, args.dns4_port, args.dns6_addr, args.dns6_port);
    engine_args_decide(&args, exclude_enabled(), &dctx);
    dctx.name_listed = exclude_check_hostname;
    dctx.ip_learned = exclude_check_ip;
    decide_reset(&dctx);

    printf("TurkishDPI engine %s\n", TURKISHDPI_VERSION_A);
    printf("decoy=%s ttl=%d autottl=%d split=%s split_pos=%d drop_rst=%d seqovl=%d tlsrec=%d quic_block=%d "
           "dns=%s payment_exclude=%d\n",
           args.no_decoy ? "none" : args.cfg.desync_mode == RAW_DESYNC_FAKEDSPLIT ? "fakedsplit"
                         : args.cfg.desync_mode == RAW_DESYNC_FAKEDDISORDER ? "fakeddisorder" : "fake",
           args.cfg.fake_ttl, args.cfg.autottl,
           args.cfg.split == RAW_SPLIT_OFF ? "off" : args.cfg.split == RAW_SPLIT_DISORDER ? "disorder" : "on",
           args.split_pos, args.cfg.drop_rst, args.cfg.seqovl, args.cfg.tlsrec, args.cfg.quic_block,
           args.dns4 || args.dns6 ? (dns_hybrid_enabled() ? "hybrid" : "redirect") : "system", args.payment);

    engine_args_filter(&args, exclude_enabled(), &fo);
    if (policy_build_filter(filter, sizeof(filter), &fo) < 0) {
        printf("Engine filter does not fit its %u-byte buffer: not started\n", (unsigned)sizeof(filter));
        printf("Error opening filter: %lu\n", (unsigned long)ERROR_BUFFER_OVERFLOW);
        return 1;
    }
    wd = WinDivertOpen(filter, WINDIVERT_LAYER_NETWORK, 0, 0);
    if (wd == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        printf("Error opening filter: %lu\n", (unsigned long)e);
        return 1;
    }
    if (args.dns4 || args.dns6) flush_dns_cache();
    printf("Filter activated\n");
    if (engine_report_stats) {
        HANDLE t = CreateThread(NULL, 64 * 1024, stats_reporter, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (t) CloseHandle(t);
    }
    {
        int rc = run_loop();
        WinDivertClose(wd);
        return rc;
    }
}
