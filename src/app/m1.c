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
    int udp, doh;              /* tri-states; doh 0 = not measured this session */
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

static void remember(const wchar_t *net, int udp, int doh) {
    AcquireSRWLockExclusive(&g_m1_lock);
    if (wcscmp(g_m1.net, net) != 0) {
        wcsncpy(g_m1.net, net, 63);
        g_m1.net[63] = 0;
        g_m1.doh = 0;
    }
    g_m1.udp = udp;
    if (doh) g_m1.doh = doh;
    ReleaseSRWLockExclusive(&g_m1_lock);
}

int m1_after_pick_dns(const m1_in_t *in) {
    wchar_t sec[96], val[32];
    char a[32];
    int udp = dohm_udp_tri(in->best), doh, i;
    unsigned long long last = 0, now = now_s();
    int have = 0;
    dohm_gate_t g;
    dohreq_result_t r[2];
    ev_line_t e;

    if (!in->net || !in->net[0]) return 0;
    section(in->net, sec, 96);
    remember(in->net, udp, 0);
    if (in->learn) ini_put_tri(sec, L"du", udp);

    GetPrivateProfileStringW(sec, L"dm", L"", val, 32, g_ini);
    for (i = 0; i < 31 && val[i]; i++) a[i] = val[i] > 0 && val[i] < 0x80 ? (char)val[i] : '?';
    a[i] = 0;
    have = dohm_parse_time(a, &last);
    memset(&g, 0, sizeof(g));
    g.enabled = ini_int(L"DohMeasure", 1) != 0;
    g.gate_ok = in->gate_ok;
    g.parental = in->parental;
    g.net_known = _wcsicmp(in->net, L"unknown") != 0;
    g.route = in->route;
    g.due = dohm_due(now, have, last);
    g.can_store = in->learn;
    if (!dohm_should_contact(&g)) return 0;

    if (dohreq_measure(DOHREQ_EP, 2, DOHM_DEADLINE_MS, r) != 0) {
        log_line("dohm: interrupted, nothing stored");
        return -1;
    }
    doh = dohm_fold(r[0].why, r[1].why);
    remember(in->net, udp, doh);
    /* the time first: whatever the outcome, the next contact is a day away */
    _ui64tow(now, val, 10);
    WritePrivateProfileStringW(sec, L"dm", val, g_ini);
    ini_put_tri(sec, L"dd", doh);

    /* codes and numbers only: no address, no name, no answer */
    ev_begin(&e, "dohm");
    ev_int(&e, "udp", udp);
    ev_int(&e, "cf", r[0].why == DOHM_OK ? DOHM_TRI_YES : DOHM_TRI_NO);
    ev_int(&e, "gg", r[1].why == DOHM_OK ? DOHM_TRI_YES : DOHM_TRI_NO);
    ev_int(&e, "cfms", r[0].total_ms);
    ev_int(&e, "ggms", r[1].total_ms);
    ev_str(&e, "cfwhy", dohm_why_code(r[0].why));
    ev_str(&e, "ggwhy", dohm_why_code(r[1].why));
    log_line("%s", ev_end(&e));
    return 1;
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
        doh = g_m1.doh;
    }
    ReleaseSRWLockShared(&g_m1_lock);
    section(net, sec, 96);
    if (!mine || !udp) udp = ini_tri(sec, L"du");
    if (!mine || !doh) doh = ini_tri(sec, L"dd");
    *udp_clean_ok = udp;
    /* switched off: no DoH result is claimed, also not an older one */
    *doh_ok = ini_int(L"DohMeasure", 1) != 0 ? doh : 0;
}
