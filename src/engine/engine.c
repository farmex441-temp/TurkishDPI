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
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "windivert.h"
#include "core/proto.h"
#include "dns.h"
#include "exclude.h"
#include "policy.h"
#include "desync.h"
#include "decide.h"
#include "engine_args.h"
#include "filtercase.h"
#include "engine.h"
#include "version.h"

int engine_report_stats = 0;

static engine_args args;
static decide_ctx dctx;
static desync_out dout;        /* the loop is single-threaded: one output buffer */
static HANDLE wd = INVALID_HANDLE_VALUE;

/* ---------- counters for the app ---------- */
/* After the five fields the app reads (src/app/statsline.c ignores what follows):
 *   maxpay   the largest TCP payload of an outbound ClientHello segment seen
 *            (larger than one MSS: the stack hands segments over before NIC
 *            segmentation offload);
 *   in       inbound packets the filter diverted (packets counts both ways);
 *   dropped  packets swallowed (forged resets, QUIC Initials, DNS answers
 *            the hybrid race refused);
 *   lenmis   outbound TCP packets whose IP length field is not their
 *            captured length (what large-send segments look like here);
 *   held     clean NXDOMAIN answers held for the asked resolver (dns.h,
 *            "Holding");
 *   heldsent of those, delivered later (the others lost to that resolver's
 *            own answer). dns counts a held answer when it is delivered;
 *   xfull    ClientHellos not record-split because the tlsrec translation
 *            table was full of live connections.
 * The counters are unsigned 32-bit: they count modulo 2^32 (the Interlocked
 * functions take LONG, whose increment wraps), are read as ULONG and printed
 * with %lu - before 2.2.0 they were printed with %ld and went negative after
 * 2^31 packets (days at a tlsrec preset's packet rate). The app reads them
 * into unsigned long (src/app/statsline.c, at most 4294967295 each). */
static struct { volatile LONG packets, https, http, excluded, dns, maxpay, in, dropped, lenmis, held, heldsent, xfull; } stats;
#define NSTATS 12
static CRITICAL_SECTION stats_cs;   /* one STATS line at a time; none after the final one */
static int stats_final;

static void stats_print(int final) {
    ULONG now[NSTATS] = { (ULONG)stats.packets, (ULONG)stats.https, (ULONG)stats.http, (ULONG)stats.excluded,
                          (ULONG)stats.dns, (ULONG)stats.maxpay, (ULONG)stats.in, (ULONG)stats.dropped,
                          (ULONG)stats.lenmis, (ULONG)stats.held, (ULONG)stats.heldsent, (ULONG)stats.xfull };
    static ULONG last[NSTATS];
    static int printed;
    EnterCriticalSection(&stats_cs);
    if (!stats_final && (final || !printed || memcmp(now, last, sizeof(now)))) {
        memcpy(last, now, sizeof(now));
        printed = 1;
        printf("STATS packets=%lu https=%lu http=%lu excluded=%lu dns=%lu maxpay=%lu in=%lu dropped=%lu lenmis=%lu "
               "held=%lu heldsent=%lu xfull=%lu\n",
               now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7], now[8], now[9], now[10], now[11]);
        fflush(stdout);
    }
    if (final) stats_final = 1;
    LeaveCriticalSection(&stats_cs);
}

static DWORD WINAPI stats_reporter(LPVOID unused) {
    (void)unused;
    for (;;) {
        stats_print(0);
        Sleep(2000);
    }
    return 0;
}

/* ---------- note lines from the packet loop ---------- */
/* The loop never writes to stdout itself: stdout is a pipe the app reads,
 * and a write blocks while the pipe is full - e.g. while the app's reader is
 * stuck. The loop would then stop on its next note line (with the STATS
 * thread blocked inside printf, holding the CRT's stdout lock, on any line)
 * and every diverted packet with it. Its lines go into a small queue that
 * note_writer prints; when the queue is full a line is dropped and counted
 * (one "Engine note: N note lines dropped" line once the writer has caught
 * up). Without the writer (it could not be started) lines are still only
 * queued - never printed from the loop - and come out at the end of the
 * run (note_flush from the main thread); what does not fit is dropped and
 * counted the same way.
 * Lines are short ASCII and never start with one of the app's protocol
 * prefixes ("TurkishDPI engine", "Filter activated", "Error opening
 * filter:", "STATS "). */
#define NOTE_LINES 16
#define NOTE_LEN   160
static CRITICAL_SECTION note_cs;    /* the queue */
static CRITICAL_SECTION note_out;   /* taking and printing, so lines keep their order */
static char note_q[NOTE_LINES][NOTE_LEN];
static int note_head, note_count;
static unsigned long note_lost, note_lost_told;
static HANDLE note_wake;

static void note(const char *fmt, ...) {
    char line[NOTE_LEN];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    line[sizeof(line) - 1] = 0;
    EnterCriticalSection(&note_cs);
    if (note_count < NOTE_LINES) {
        memcpy(note_q[(note_head + note_count) % NOTE_LINES], line, sizeof(line));
        note_count++;
    } else {
        note_lost++;
    }
    LeaveCriticalSection(&note_cs);
    if (note_wake) SetEvent(note_wake);   /* NULL: no writer, the queue waits for the end of the run */
}

/* Prints every queued line (the writer thread, and once more at the end of
 * the run from the main thread). */
static void note_flush(void) {
    char line[NOTE_LEN];
    EnterCriticalSection(&note_out);
    for (;;) {
        unsigned long lost;
        int have;
        EnterCriticalSection(&note_cs);
        have = note_count > 0;
        if (have) {
            memcpy(line, note_q[note_head], sizeof(line));
            note_head = (note_head + 1) % NOTE_LINES;
            note_count--;
        }
        lost = note_lost;
        LeaveCriticalSection(&note_cs);
        if (have) {
            fputs(line, stdout);
            continue;
        }
        if (lost != note_lost_told) {   /* the queue caught up: say what it missed */
            printf("Engine note: %lu note lines dropped (output stalled)\n", lost - note_lost_told);
            note_lost_told = lost;
        }
        break;
    }
    LeaveCriticalSection(&note_out);
}

static DWORD WINAPI note_writer(LPVOID unused) {
    (void)unused;
    for (;;) {
        WaitForSingleObject(note_wake, INFINITE);
        note_flush();
    }
    return 0;
}

static void start_note_writer(void) {
    HANDLE t;
    note_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!note_wake) return;
    t = CreateThread(NULL, 64 * 1024, note_writer, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) {
        CloseHandle(note_wake);
        note_wake = NULL;
        return;
    }
    CloseHandle(t);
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
        note("Large first segment: %d bytes (IPv%d), left untouched (payment protection)\n", plen, v6 ? 6 : 4);
    else if (o->n > 0 && o->replaced)
        note("Large first segment: %d bytes (IPv%d), sent as %d pieces%s\n", plen, v6 ? 6 : 4,
             desync_real_count(o), o->n > desync_real_count(o) ? " after a decoy" : "");
    else
        note("Large first segment: %d bytes (IPv%d), passed unchanged%s\n", plen, v6 ? 6 : 4,
             o->n > 0 ? " after a decoy" : "");
}

/* An outbound TCP packet whose IP length field is not its captured length:
 * the first LENMIS_NOTES per run get a line (the app copies every line but
 * STATS into its log), so a real run shows what Windows hands over for
 * large-send segments. IPv6: the field is 40 + the payload length field. */
#define LENMIS_NOTES 5
static void note_lenmis(int captured, int field, int port, int v6) {
    static int notes;
    if (notes >= LENMIS_NOTES) return;
    notes++;
    note("Length field differs: captured %d, IP field %d, port %d (IPv%d)\n", captured, field, port, v6 ? 6 : 4);
}

/* A forged reset was dropped and decide.c says its distances are new (at
 * most DECIDE_RST_NOTES per run, only when they change): how many hops away
 * its sender is, estimated from its TTL / hop limit, and how far the server
 * is when the hop table knows it ("?" otherwise: the server's SYN-ACK is
 * diverted only with --autottl and decoys). A blocker much nearer than the
 * server is on the way (the ISP or the local network); one about as far as
 * the server is near it. No address, no name. */
static void note_rst(int blocker, int server) {
    char b[16], s[16];
    if (blocker >= 0) snprintf(b, sizeof(b), "%d", blocker); else strcpy(b, "?");
    if (server >= 0) snprintf(s, sizeof(s), "%d", server); else strcpy(s, "?");
    note("Reset distance: blocker_hops=%s server_hops=%s\n", b, s);
}

/* ================= DNS ================= */
/* dns.c is called from the loop and, for held answers (the hybrid race, see
 * dns.h "Holding"), from hold_releaser: dns_cs serialises every call into it.
 * A held answer is sent while dns_cs is held, so once hold_release_all has
 * set hold_stop under dns_cs no thread sends one any more. The loop itself
 * sends, right away, held answers that a packet made due (the asked
 * resolver's forged answer, a replaced question); hold_releaser sends those
 * whose window ended, also when no further packet arrives. */
static CRITICAL_SECTION dns_cs;
static HANDLE hold_wake;               /* set when a new answer is held */
static int hold_stop;                  /* under dns_cs: no more sending */

/* Sends every held answer due at now (UINT64_MAX: all). Called with dns_cs held. */
static void hold_send_due(uint64_t now) {
    static uint8_t buf[DNS_HOLD_PKT];
    WINDIVERT_ADDRESS a;
    unsigned len, mlen;
    while (dns_hold_take_due(now, buf, sizeof(buf), &len, &a, sizeof(a), &mlen)) {
        if (len == 0 || mlen != sizeof(a)) continue;
        pass(buf, len, &a);
        InterlockedIncrement(&stats.heldsent);
        InterlockedIncrement(&stats.dns);
    }
}

static DWORD WINAPI hold_releaser(LPVOID unused) {
    (void)unused;
    for (;;) {
        uint64_t now, next;
        DWORD wait;
        EnterCriticalSection(&dns_cs);
        if (hold_stop) {
            LeaveCriticalSection(&dns_cs);
            return 0;
        }
        now = GetTickCount64();
        hold_send_due(now);
        next = dns_hold_next_due();
        LeaveCriticalSection(&dns_cs);
        wait = next == UINT64_MAX ? INFINITE : next - now > 1000 ? 1000 : (DWORD)(next - now);
        WaitForSingleObject(hold_wake, wait);
    }
}

/* Holding needs hold_releaser: without it a clean NXDOMAIN is
 * delivered at once, as before. */
static void start_hold_releaser(void) {
    HANDLE t;
    hold_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!hold_wake) return;
    t = CreateThread(NULL, 64 * 1024, hold_releaser, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) return;
    CloseHandle(t);
    EnterCriticalSection(&dns_cs);
    dns_set_hold(1);
    LeaveCriticalSection(&dns_cs);
}

/* The loop ended (graceful stop, the handle gone): every held answer is
 * delivered now, none later. Nothing here relies on how the engine is
 * stopped; when it is terminated instead (TerminateProcess, the app's job
 * object), the NXDOMAINs held at that moment - at most DNS_HOLD_SLOTS, each
 * at most one window old - are lost and those programs ask again after
 * their resolver timeout (about 1 s for Windows' DNS client). */
static void hold_release_all(void) {
    EnterCriticalSection(&dns_cs);
    hold_stop = 1;
    dns_set_hold(0);
    hold_send_due(UINT64_MAX);
    LeaveCriticalSection(&dns_cs);
    if (hold_wake) SetEvent(hold_wake);
}

/* 1 when the packet was consumed (sent changed, or dropped). */
static int dns_outbound(uint8_t *pkt, UINT len, int v6, int l4, WINDIVERT_ADDRESS *addr) {
    uint32_t src[4] = { 0 }, dst[4] = { 0 };
    uint16_t sport, dport;
    const char *data = (const char *)pkt + l4 + 8;
    unsigned dlen = len - (UINT)l4 - 8;
    int redirect = v6 ? args.dns6 : args.dns4, tracked;
    uint64_t now = GetTickCount64();
    memcpy(src, pkt + (v6 ? 8 : 12), v6 ? 16 : 4);
    memcpy(dst, pkt + (v6 ? 24 : 16), v6 ? 16 : 4);
    memcpy(&sport, pkt + l4, 2);
    memcpy(&dport, pkt + l4 + 2, 2);
    EnterCriticalSection(&dns_cs);
    tracked = dns_handle_outgoing(src, sport, dst, dport, data, dlen, (uint8_t)v6, now);
    hold_send_due(now);                           /* the held answer of a question this one replaced */
    LeaveCriticalSection(&dns_cs);
    if (!tracked) return 0;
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
    int trusted = 0, rewrite = 0, held = 0, redirect = v6 ? args.dns6 : args.dns4;
    uint64_t now = GetTickCount64();
    memcpy(remote, pkt + (v6 ? 8 : 12), v6 ? 16 : 4);
    memcpy(local, pkt + (v6 ? 24 : 16), v6 ? 16 : 4);
    memcpy(&rport, pkt + l4, 2);
    memcpy(&lport, pkt + l4 + 2, 2);
    EnterCriticalSection(&dns_cs);
    if (redirect && dns_hybrid_enabled()) {
        int v = dns_handle_incoming_hybrid(local, lport, remote, rport, data, dlen, &ci, (uint8_t)v6, now);
        if (v == DNS_IN_DROP) {
            hold_send_due(now);                   /* a held answer this one made due */
            LeaveCriticalSection(&dns_cs);
            InterlockedIncrement(&stats.dropped);
            return 1;
        }
        held = v == DNS_IN_HOLD;
        rewrite = held || v == DNS_IN_REWRITE;
        trusted = rewrite || v == DNS_IN_PASS;
    } else if (redirect) {
        int from_clean = v6 ? (rport == args.dns6_port && !memcmp(remote, args.dns6_addr, 16))
                            : (rport == args.dns4_port && remote[0] == args.dns4_addr);
        if (from_clean && dns_handle_incoming(local, lport, data, dlen, &ci, (uint8_t)v6, now)) {
            rewrite = 1;
            trusted = 1;
        }
    } else {
        trusted = dns_answer_matches(local, lport, remote, rport, data, dlen, (uint8_t)v6, now);
    }
    if (rewrite) {
        /* looks like the answer of the resolver the program asked */
        memcpy(pkt + (v6 ? 8 : 12), ci.dstip, v6 ? 16 : 4);
        memcpy(pkt + l4, &ci.dstport, 2);
        memcpy(pkt + l4 + 2, &ci.srcport, 2);
        WinDivertHelperCalcChecksums(pkt, len, addr, 0);
        /* held: sent later by hold_send_due, exactly as it would be now; an
         * NXDOMAIN teaches payment learning nothing (exclude.c skips
         * error rcodes), so nothing is lost by skipping it.
         * When it cannot be held it goes out now like any rewrite. */
        if (held && dns_hold_put(pkt, len, addr, sizeof(*addr))) {
            LeaveCriticalSection(&dns_cs);
            InterlockedIncrement(&stats.held);
            SetEvent(hold_wake);
            return 1;
        }
        if (dns_hybrid_enabled()) InterlockedIncrement(&stats.dns);
    }
    LeaveCriticalSection(&dns_cs);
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
                note("Engine stopped: receive error %lu\n", (unsigned long)e);
                return 1;
            }
            Sleep(10);
            continue;
        }
        errors = 0;
        InterlockedIncrement(&stats.packets);
        if (!addr.Outbound) InterlockedIncrement(&stats.in);
        switch (decide_packet_ck(&dctx, &dout, pkt, (int)len, addr.IPv6, addr.Outbound,
                                 GetTickCount64(), (uint32_t)GetTickCount(), addr.TCPChecksum ? DECIDE_CK_TCP : 0, &r)) {
        case DECIDE_DROP:
            InterlockedIncrement(&stats.dropped);
            break;
        case DECIDE_DNS_OUT:
            if (!dns_outbound(pkt, len, addr.IPv6, r.l4, &addr)) pass(pkt, len, &addr);
            break;
        case DECIDE_DNS_IN:
            dns_inbound(pkt, len, addr.IPv6, r.l4, &addr);
            break;
        case DECIDE_REWRITE:           /* translated; checksum flag 0: the driver recomputes it (decide.h) */
            if (r.recompute) addr.TCPChecksum = 0;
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
        if (r.lenmis) {
            InterlockedIncrement(&stats.lenmis);
            note_lenmis((int)len, r.ipfield, r.dport, addr.IPv6);
        }
        if (r.xfull && InterlockedIncrement(&stats.xfull) == 1)
            note("Translation table full: new connections are not record-split\n");
        if (r.rst_note) note_rst(r.rst_blocker_hops, r.rst_server_hops);
    }
}


/* ================= --check-args ================= */
/* The filter for these arguments, checked with WinDivert.dll's own compiler
 * and evaluator - no driver, no administrator rights: the text compiles, and
 * every synthetic packet of filtercase.c is diverted exactly when a feature
 * that is on reads it. Exit 0 when both hold. */
static int check_filter(const char *filter, const policy_filter_opts *fo) {
    static uint8_t pkt[1600];
    char diverted[4096];
    size_t dl = 0;
    const char *err = NULL;
    UINT pos = 0;
    int wrong = 0, cases = 0;
    filtercase_env env;
    printf("Filter: %s\n", filter);
    if (!WinDivertHelperCompileFilter(filter, WINDIVERT_LAYER_NETWORK, NULL, 0, &err, &pos)) {
        DWORD e = GetLastError();
        if (err) {
            printf("Filter check: FAILED, invalid at byte %u: %s\n", pos, err);
            return 3;
        }
        printf("Filter check: FAILED, WinDivert.dll not usable (error %lu)\n", (unsigned long)e);
        return 4;
    }
    memset(&env, 0, sizeof(env));
    env.dns4 = args.dns4;
    env.dns6 = args.dns6;
    memcpy(env.dns4_addr, &args.dns4_addr, 4);
    memcpy(env.dns6_addr, args.dns6_addr, 16);
    env.dns4_port = fo->dns4_port;
    env.dns6_port = fo->dns6_port;
    diverted[0] = 0;
    for (int i = 0; i < filtercase_count(); i++) {
        filtercase_info info;
        WINDIVERT_ADDRESS a;
        int len = filtercase_build(i, &env, pkt, (int)sizeof(pkt), &info), want, got;
        if (len <= 0) continue;
        memset(&a, 0, sizeof(a));
        a.Layer = WINDIVERT_LAYER_NETWORK;
        a.Outbound = info.outbound ? 1 : 0;
        a.IPv6 = info.v6 ? 1 : 0;
        want = filtercase_expected(pkt, len, &info, fo);
        got = WinDivertHelperEvalFilter(filter, pkt, (UINT)len, &a) ? 1 : 0;
        cases++;
        if (want != FILTERCASE_EITHER && got != want) {
            printf("Filter check: %s is %s, but must %sbe\n", info.name, got ? "diverted" : "not diverted",
                   want ? "" : "not ");
            wrong++;
        }
        if (got || want == FILTERCASE_EITHER) {
            int n = snprintf(diverted + dl, sizeof(diverted) - dl, "%s%s%s", dl ? ", " : "", info.name,
                             want == FILTERCASE_EITHER ? (got ? " [either: yes]" : " [either: no]") : "");
            if (n > 0 && (size_t)n < sizeof(diverted) - dl) dl += (size_t)n;
        }
    }
    printf("Diverted: %s\n", diverted);
    printf("Filter check: %s (%u bytes, %d packet cases, %d wrong)\n", wrong ? "FAILED" : "ok",
           (unsigned)strlen(filter), cases, wrong);
    return wrong ? 5 : 0;
}

/* ================= graceful stop ================= */
/* --stop-on-stdin-eof: the app gives the engine the read end of an anonymous
 * pipe as stdin and keeps the only write end. Closing it - on purpose or
 * because the app died - is end-of-file here: receiving stops
 * (WinDivertShutdown), what WinDivert already queued is still decided and
 * re-injected, a final STATS line is printed and the engine exits with 0.
 * Bytes on the pipe are read and ignored. Nothing is named: no other process
 * can open the pipe or make it reach end-of-file. Without the option, or
 * when stdin is not a pipe, nothing changes (the app's job object and
 * TerminateProcess still end the engine). */
#define STOP_DRAIN_MS 5000
static HANDLE loop_done;
static volatile LONG stopping;

static DWORD WINAPI stdin_watch(LPVOID p) {
    HANDLE in = (HANDLE)p;
    char b[256];
    DWORD n;
    while (ReadFile(in, b, sizeof(b), &n, NULL) && n > 0) { }
    InterlockedExchange(&stopping, 1);
    printf("Engine stopping: stdin closed\n");
    WinDivertShutdown(wd, WINDIVERT_SHUTDOWN_RECV);
    if (WaitForSingleObject(loop_done, STOP_DRAIN_MS) != WAIT_OBJECT_0) {
        printf("Engine stopping: the queue did not drain in %d ms\n", STOP_DRAIN_MS);
        ExitProcess(1);
    }
    return 0;
}

static void start_stdin_watch(void) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), t;
    if (!in || in == INVALID_HANDLE_VALUE || GetFileType(in) != FILE_TYPE_PIPE) {
        printf("Engine note: --stop-on-stdin-eof ignored, stdin is not a pipe\n");
        return;
    }
    loop_done = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!loop_done) {
        printf("Engine note: --stop-on-stdin-eof unavailable (no event: %lu)\n", (unsigned long)GetLastError());
        return;
    }
    t = CreateThread(NULL, 64 * 1024, stdin_watch, in, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) {
        printf("Engine note: --stop-on-stdin-eof unavailable (no thread: %lu)\n", (unsigned long)GetLastError());
        return;
    }
    CloseHandle(t);
    /* before "Filter activated": the app decides at activation */
    printf("Engine: stdin watch active\n");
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
           "  --resolver IP --resolver-port N      clean IPv4 resolver for the system's DNS\n"
           "  --resolver6 IP --resolver6-port N    clean IPv6 resolver\n"
           "  --dns-hybrid            ask both; the first trustworthy answer wins\n"
           "  --dns-block-ip IP       a block-page address answers are checked against\n"
           "  --exclude FILE          never touch these domains (one per line)\n"
           "  --no-payment-exclude    also touch banks and payment systems (not recommended)\n"
           "  --check-args            only check these options and their filter (needs\n"
           "                          WinDivert.dll, never the driver); exit 0 when valid\n"
           "  --stop-on-stdin-eof     stop cleanly when stdin (a pipe) reaches end-of-file\n",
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
    InitializeCriticalSection(&stats_cs);
    InitializeCriticalSection(&dns_cs);
    InitializeCriticalSection(&note_cs);
    InitializeCriticalSection(&note_out);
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
    /* hybrid first: it adds the built-in block page, which must never be
     * the address a full list leaves out. A full list is reported, not
     * refused: the engine still protects, and the app passes at most 8
     * learned addresses (g_block_ips), 9 with the built-in one, of
     * DNS_BLOCK_MAX per family. */
    if (engine_args_hybrid(&args)) dns_set_hybrid(1);
    for (int i = 0; i < args.nblock; i++)
        if (dns_add_block_ip(args.block_ips[i]) < 0)
            printf("DNS block list full: %s ignored (at most %d per address family)\n", args.block_ips[i],
                   DNS_BLOCK_MAX);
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
        if (args.check_only) return 1;
        printf("Error opening filter: %lu\n", (unsigned long)ERROR_BUFFER_OVERFLOW);
        return 1;
    }
    if (args.check_only) return check_filter(filter, &fo);
    wd = WinDivertOpen(filter, WINDIVERT_LAYER_NETWORK, 0, 0);
    if (wd == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        printf("Error opening filter: %lu\n", (unsigned long)e);
        return 1;
    }
    if (args.dns4 || args.dns6) flush_dns_cache();
    /* the watcher (it needs wd) and its confirmation line come before
     * "Filter activated", so the app has both when activation arrives */
    if (args.stop_on_eof) start_stdin_watch();
    printf("Filter activated\n");
    if (engine_report_stats) {
        HANDLE t = CreateThread(NULL, 64 * 1024, stats_reporter, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (t) CloseHandle(t);
    }
    if (dns_hybrid_enabled()) start_hold_releaser();
    start_note_writer();
    {
        int rc = run_loop();
        hold_release_all();
        note_flush();                  /* the loop's last lines before the final ones */
        if (stopping && rc == 0) {
            if (engine_report_stats) stats_print(1);
            printf("Engine stopped\n");
        }
        if (loop_done) SetEvent(loop_done);
        WinDivertClose(wd);
        return rc;
    }
}
