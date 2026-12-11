/*
 * TurkishDPI - M1, the encrypted-DNS measurement: the app's glue (see m1.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "app_int.h"
#include "dohm.h"
#include "dohreq.h"
#include "evline.h"
#include "probe.h"
#include "m1.h"

/* this session's results, for the network they belong to */
static SRWLOCK g_m1_lock = SRWLOCK_INIT;
static struct {
    wchar_t net[64];
    int udp, doh;              /* tri-states */
    int doh_set;               /* doh was measured this session (it may be 0) */
} g_m1;

static unsigned long long now_s(void) {
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return u.QuadPart / 10000000ull;
}

static void section(const wchar_t *net, wchar_t *sec, size_t cap) {
    _snwprintf(sec, cap, L"net_%ls", net);
    sec[cap - 1] = 0;
}

/* a stored tri-state, 0 when missing or not 0..2 */
static int ini_tri(const wchar_t *sec, const wchar_t *key) {
    wchar_t v[8];
    GetPrivateProfileStringW(sec, key, L"", v, 8, g_ini);
    return v[0] >= L'0' && v[0] <= L'2' && v[1] == 0 ? (int)(v[0] - L'0') : 0;
}

static void ini_put_tri(const wchar_t *sec, const wchar_t *key, int v) {
    wchar_t b[4];
    b[0] = (wchar_t)(L'0' + (v >= 0 && v <= 2 ? v : 0));
    b[1] = 0;
    WritePrivateProfileStringW(sec, key, b, g_ini);
}

static void remember_udp(const wchar_t *net, int udp) {
    AcquireSRWLockExclusive(&g_m1_lock);
    if (wcscmp(g_m1.net, net) != 0) {
        wcsncpy(g_m1.net, net, 63);
        g_m1.net[63] = 0;
        g_m1.doh_set = 0;
        g_m1.doh = 0;
    }
    g_m1.udp = udp;
    ReleaseSRWLockExclusive(&g_m1_lock);
}

static void remember_doh(const wchar_t *net, int doh) {
    AcquireSRWLockExclusive(&g_m1_lock);
    if (wcscmp(g_m1.net, net) == 0) {          /* m1_note_udp came first for this network */
        g_m1.doh = doh;
        g_m1.doh_set = 1;
    }
    ReleaseSRWLockExclusive(&g_m1_lock);
}

static int ini_small(const wchar_t *sec, const wchar_t *key, int lo, int hi) {
    int v = (int)GetPrivateProfileIntW(sec, key, 0, g_ini);
    return v < lo ? lo : v > hi ? hi : v;
}

static void ini_put_time(const wchar_t *sec, const wchar_t *key, unsigned long long t) {
    wchar_t v[32];
    _ui64tow(t, v, 10);
    WritePrivateProfileStringW(sec, key, v, g_ini);
}

/* one endpoint's EV tri-state: a local failure says nothing about the network */
static int ep_tri(dohm_why_t w) {
    if (w == DOHM_OK) return DOHM_TRI_YES;
    if (w == DOHM_LOCAL || w == DOHM_CANCEL) return DOHM_TRI_UNKNOWN;
    return DOHM_TRI_NO;
}

void m1_note_udp(const wchar_t *net, int best, int store) {
    wchar_t sec[96];
    int udp = dohm_udp_tri(best);
    if (!net || !net[0]) return;
    remember_udp(net, udp);
    if (!store) return;
    section(net, sec, 96);
    ini_put_tri(sec, L"du", udp);
}

int m1_doh_contact(const m1_in_t *in) {
    wchar_t net[64], sec[96], val[32];
    char a[32];
    unsigned long long last = 0, now = now_s();
    int have, i, udp = 0;
    dohm_gate_t g;
    dohm_outcome_t o;
    dohreq_result_t r[2];
    ev_line_t e;

    if (!in || !in->net || !in->net[0]) return M1_SKIPPED;
    /* the network this contact belongs to, fixed now */
    wcsncpy(net, in->net, 63);
    net[63] = 0;
    section(net, sec, 96);

    GetPrivateProfileStringW(sec, L"dm", L"", val, 32, g_ini);
    for (i = 0; i < 31 && val[i]; i++) a[i] = val[i] > 0 && val[i] < 0x80 ? (char)val[i] : '?';
    a[i] = 0;
    have = dohm_parse_time(a, &last);
    memset(&g, 0, sizeof(g));
    g.enabled = ini_int(L"DohMeasure", 1) != 0;
    g.gate_ok = in->gate_ok;
    g.parental = in->parental;
    g.net_known = _wcsicmp(net, L"unknown") != 0;
    g.route = in->route;
    g.due = dohm_due(now, have, last);
    g.can_store = in->learn;
    if (!dohm_should_contact(&g)) return M1_SKIPPED;

    /* From here on the requests have started and may have reached the
     * operators: whatever happens, dm= is written, so a cancelled or
     * discarded contact is tried again an hour later at the earliest, not at
     * once (dohm_retry_stamp; dd= and dt= stay as they were). */
    if (dohreq_measure(DOHREQ_EP, 2, DOHM_DEADLINE_MS, r) != 0) {
        ini_put_time(sec, L"dm", dohm_retry_stamp(now));
        log_line("dohm: interrupted, no result stored, again in an hour");
        return M1_CANCEL;
    }
    if (in->same_net && !in->same_net(net)) {
        /* the section of the network the contact started on */
        ini_put_time(sec, L"dm", dohm_retry_stamp(now));
        log_line("dohm: the network changed during the measurement, result discarded, again in an hour");
        return M1_DISCARD;
    }
    dohm_outcome(r[0].why, r[1].why, ini_small(sec, L"dt", 0, 9), now, &o);
    if (!o.store) {                             /* cancelled after all */
        ini_put_time(sec, L"dm", o.dm_s);
        log_line("dohm: interrupted, no result stored, again in an hour");
        return M1_CANCEL;
    }
    remember_doh(net, o.doh);
    /* the time first: whatever the outcome, the next contact is a day (after
     * a time-out: an hour) away */
    ini_put_time(sec, L"dm", o.dm_s);
    ini_put_tri(sec, L"dd", o.doh);
    _snwprintf(val, 31, L"%d", o.streak);
    val[31] = 0;
    WritePrivateProfileStringW(sec, L"dt", val, g_ini);

    AcquireSRWLockShared(&g_m1_lock);
    if (wcscmp(g_m1.net, net) == 0) udp = g_m1.udp;
    ReleaseSRWLockShared(&g_m1_lock);
    if (!udp) udp = ini_tri(sec, L"du");

    /* codes and numbers only: no address, no name, no answer */
    ev_begin(&e, "dohm");
    ev_int(&e, "udp", udp);
    ev_int(&e, "eng", in->engine ? 1 : 0);
    ev_int(&e, "cf", ep_tri(r[0].why));
    ev_int(&e, "gg", ep_tri(r[1].why));
    ev_int(&e, "doh", o.doh);
    ev_int(&e, "cfms", r[0].total_ms);
    ev_int(&e, "ggms", r[1].total_ms);
    ev_str(&e, "cfwhy", dohm_why_code(r[0].why));
    ev_str(&e, "ggwhy", dohm_why_code(r[1].why));
    log_line("%s", ev_end(&e));
    return M1_DONE;
}

void m1_report(const wchar_t *net, int *udp_clean_ok, int *doh_ok) {
    wchar_t sec[96];
    int udp = 0, doh = 0, mine = 0;
    *udp_clean_ok = *doh_ok = 0;
    if (!net || !net[0]) return;
    AcquireSRWLockShared(&g_m1_lock);
    if (wcscmp(g_m1.net, net) == 0) {
        mine = 1;
        udp = g_m1.udp;
        doh = g_m1.doh_set ? g_m1.doh : -1;
    }
    ReleaseSRWLockShared(&g_m1_lock);
    section(net, sec, 96);
    if (!mine || !udp) udp = ini_tri(sec, L"du");
    if (!mine || doh < 0) doh = ini_tri(sec, L"dd");
    *udp_clean_ok = udp;
    /* switched off: no DoH result is claimed, also not an older one */
    *doh_ok = ini_int(L"DohMeasure", 1) != 0 ? doh : 0;
}
