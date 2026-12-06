/*
 * TurkishDPI - M1, the encrypted-DNS measurement: the app's glue (m1.c).
 * Decisions: dohm.h (pure); requests: dohreq.h; gate: netgate.h.
 *
 * Called by app.c's pick_dns after every completed (not cancelled) round, on
 * the controller thread. Whatever happens here, the scan continues exactly
 * as without it: the return value is informational only.
 *
 * Stored per network, [net_<id>] of the ini, only with NK_ALLOW_LEARN (like
 * bt=): du= udp_clean_ok, dd= doh_ok (tri-states 0/1/2), dm= the time of the
 * last DoH contact (seconds since 1601). Log: one "EV type=dohm" line per
 * DoH measurement (app.h). Nothing else about the answers is kept.
 */
#ifndef TURKISHDPI_M1_H
#define TURKISHDPI_M1_H
#include <wchar.h>

typedef struct {
    int best;                  /* pick_dns: the truthful resolver chosen, -1 none */
    int gate_ok;               /* m1_allowed(&g_gate) */
    int parental;              /* m1_parental(...) for this network's kept verdict */
    int route;                 /* route_up() */
    int learn;                 /* NK_ALLOW_LEARN */
    const wchar_t *net;        /* smart_network_id() */
} m1_in_t;

/* 1 the DoH contacts were made and recorded, 0 not made (not due, switched
 * off, gate), -1 interrupted by the cancel signal (nothing of it stored). */
int m1_after_pick_dns(const m1_in_t *in);

/* The report's two fields for network net (REPORT_TRI_* values): this
 * session's results for that network, else what the ini holds, else 0. */
void m1_report(const wchar_t *net, int *udp_clean_ok, int *doh_ok);

#endif
