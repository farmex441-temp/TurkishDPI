/*
 * TurkishDPI - synthetic packets of every class the engine's filter decides
 * about, and for each one whether a filter built with given options must
 * divert it (because an enabled feature reads or changes it). Pure.
 *
 * "--engine --check-args" runs each case through WinDivert.dll's
 * WinDivertHelperEvalFilter against the real filter text, so the filter's
 * WinDivert semantics (payload indexing, IPv4/IPv6 fields) are checked
 * against the engine's own parsers (proto_inspect, http_is_request,
 * tcpdpi_is_injected_rst4/6, quic_is_initial) in every CI smoke run;
 * tests/presets_test.c checks the cases themselves without the DLL.
 */
#ifndef TURKISHDPI_FILTERCASE_H
#define TURKISHDPI_FILTERCASE_H
#include <stdint.h>
#include "policy.h"

typedef struct {
    int dns4, dns6;                 /* a clean resolver of that family */
    uint8_t dns4_addr[4], dns6_addr[16];
    uint16_t dns4_port, dns6_port;  /* host order */
} filtercase_env;

typedef struct {
    char name[48];
    int v6, outbound;
    int from_clean;                 /* a DNS answer from the clean resolver */
} filtercase_info;

/* Number of cases (each in both families where it applies). */
int filtercase_count(void);

/* Builds case i into buf (cap >= 1600) and returns its length, 0 when the
 * case does not exist for this environment (a clean-resolver answer without
 * a resolver of that family). */
int filtercase_build(int i, const filtercase_env *env, uint8_t *buf, int cap, filtercase_info *info);

/* 1 when the filter for o must divert case i (built as above, len bytes), 0
 * when it must not, FILTERCASE_EITHER when the engine passes the packet
 * unchanged whether it sees it or not (IPv4 fragments, IP length fields
 * below the headers or past the capture): not compared. */
#define FILTERCASE_EITHER 2
int filtercase_expected(const uint8_t *pkt, int len, const filtercase_info *info, const policy_filter_opts *o);

#endif
