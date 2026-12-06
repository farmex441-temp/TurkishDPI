/*
 * TurkishDPI - --selftest: after the first scan, checks the targets, payment
 * pass-through and the engine's latency, writes SELFTEST lines, exits.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "app_int.h"

int g_selftest = 0;        /* --selftest: scan, verify, log, exit */

/* --selftest: verifies the running preset, payment pass-through and logs a verdict. */
void selftest_finish(void) {
    static const wchar_t *pay[] = { L"www.paypal.com", L"www.garantibbva.com.tr", L"www.iyzico.com" };
    int pok[3], score, ms = -1, raw = 0, counting = 0, all = 0;
    unsigned long ex0, ex1;
    Sleep(1500);
    score = g_ntargets ? targets_score(&ms) : 0;
    /* 3.0.0: the round as measured - how many of the counting built-in
     * targets opened, how many count (an unreachable one does not, reach.h)
     * and how many opened in all; targets_score's own value treats
     * unreachable ones as neutral and must not make a PASS, nor may an opened
     * unreachable one stand in for a counting one that failed */
    if (g_ntargets && score != PROBE_CANCELLED) targets_last_raw(&raw, &counting, &all);
    EnterCriticalSection(&g_lock);
    ex0 = g_ui.st_excluded;
    LeaveCriticalSection(&g_lock);
    probe_flush_dns_cache();
    probe_https_many(pay, 3, 8000, pok, NULL);
    Sleep(3500);   /* let the engine report its counters */
    EnterCriticalSection(&g_lock);
    ex1 = g_ui.st_excluded;
    LeaveCriticalSection(&g_lock);
    log_line("SELFTEST state=%d preset=%d targets=%d/%d (of %d built-in, %d opened in all) avg_ms=%d "
             "engine_alive=%d", (int)g_ui.kind, g_running_preset, raw, counting, g_ntargets, all, ms, engine_alive());
    log_line("SELFTEST payment paypal=%d garanti=%d iyzico=%d excluded_before=%lu excluded_after=%lu",
             pok[0], pok[1], pok[2], ex0, ex1);
    log_line("SELFTEST stats packets=%lu https=%lu http=%lu dns=%lu",
             g_ui.st_packets, g_ui.st_https, g_ui.st_http, g_ui.st_dns);
    /* Latency the engine adds: the same unblocked sites, with and without it
     * (best of three rounds each, connection set-up time only). */
    {
        int on = -1, off = -1, round_ms[PROBE_MAX_HOSTS], okv[PROBE_MAX_HOSTS];
        for (int pass = 0; pass < 2; pass++) {
            int *best = pass ? &off : &on;
            if (pass) { engine_stop(); Sleep(500); }
            for (int k = 0; k < 3; k++) {
                int sum = 0, n = 0;
                probe_https_many(g_control, g_ncontrol, 5000, okv, round_ms);
                for (int i = 0; i < g_ncontrol; i++)
                    if (okv[i]) { sum += round_ms[i]; n++; }
                if (n && (*best < 0 || sum / n < *best)) *best = sum / n;
            }
        }
        log_line("SELFTEST latency (control sites, TCP+TLS): with engine %d ms, without %d ms, "
                 "difference %d ms", on, off, (on >= 0 && off >= 0) ? on - off : 0);
    }
    /* PASS needs something verified: at least one counting target, and every
     * counting one opened */
    log_line("SELFTEST %s", (g_ui.kind == ST_ACTIVE || g_ui.kind == ST_STANDBY) && counting > 0 &&
                            raw >= counting && pok[0] + pok[1] + pok[2] == 3 && ex1 > ex0 ? "PASS" : "CHECK");
    app_exit();
}
