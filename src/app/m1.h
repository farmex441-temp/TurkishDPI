/*
 * TurkishDPI - M1, the encrypted-DNS measurement: the app's glue (m1.c).
 * Decisions: dohm.h (pure); requests: dohreq.h; gate: netgate.h.
 *
 * Two steps, both on the controller thread (D1 4.2, revised after review
 * 2026-12-07):
 *  - m1_note_udp, after every completed (not cancelled) pick_dns round:
 *    udp_clean_ok, no traffic of its own. app.c then marks the DoH contact
 *    as pending for that network;
 *  - m1_doh_contact, from the controller's deferred path once the scan has
 *    ended and the chosen preset's engine runs: the two DoH requests, every
 *    gate evaluated at that moment. It never runs inside a scan, so it never
 *    delays the first preset trial.
 * Whatever happens here changes nothing about protection.
 *
 * Stored per network, [net_<id>] of the ini, only with NK_ALLOW_LEARN (like
 * bt=) and never by --selftest: du= udp_clean_ok, dd= doh_ok (tri-states
 * 0/1/2), dm= the time of the last DoH contact (seconds since 1601; an hour
 * later again after a time-out, a cancel or a discarded result:
 * dohm_retry_stamp), dt= time-outs in a row (0/1).
 * Log: one "EV type=dohm" line per stored DoH measurement (app.h). Nothing
 * else about the answers is kept.
 */
#ifndef TURKISHDPI_M1_H
#define TURKISHDPI_M1_H
#include <wchar.h>

/* udp_clean_ok for network net from pick_dns's best (-1 none): kept in
 * memory; written as du= only with store (NK_ALLOW_LEARN and not the
 * self-test). */
void m1_note_udp(const wchar_t *net, int best, int store);

typedef struct {
    const wchar_t *net;        /* smart_network_id() when the contact starts */
    int gate_ok;               /* m1_allowed(&g_gate) */
    int parental;              /* m1_parental(...) for this network's kept verdict */
    int route;                 /* route_up() */
    int learn;                 /* NK_ALLOW_LEARN */
    int engine;                /* the engine runs (EV eng=) */
    /* asked after the requests: 1 when still on network net and no network
     * change is pending; otherwise the result is discarded (log line only) */
    int (*same_net)(const wchar_t *net);
} m1_in_t;

#define M1_DONE     1          /* contacts made, result stored, EV line written    */
#define M1_SKIPPED  0          /* not made: not due, switched off, a gate          */
#define M1_CANCEL  (-1)        /* the cancel signal: no result; dm= = an hour away  */
#define M1_DISCARD (-2)        /* the network changed meanwhile: likewise           */
int m1_doh_contact(const m1_in_t *in);

/* The report's two fields for network net (REPORT_TRI_* values): this
 * session's results for that network, else what the ini holds, else 0. */
void m1_report(const wchar_t *net, int *udp_clean_ok, int *doh_ok);

#endif
