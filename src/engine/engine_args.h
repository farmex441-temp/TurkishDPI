/*
 * TurkishDPI - the engine's command line (TurkishDPI.exe --engine ARGS).
 * Pure: no WinDivert, no Win32 beyond inet_pton, so every preset of
 * src/app/presets.h is parsed and its filter built in a unit test
 * (tests/presets_test.c). engine.c applies the result (block-page addresses
 * to dns.c, --exclude files to exclude.c) and runs the packet loop.
 */
#ifndef TURKISHDPI_ENGINE_ARGS_H
#define TURKISHDPI_ENGINE_ARGS_H
#include <stdint.h>
#include "core/raw_desync.h"
#include "policy.h"
#include "decide.h"

typedef struct {
    raw_config cfg;
    int no_decoy;                  /* --desync none: only the cut, never a decoy */
    int split_pos;                 /* > 0: cut the request after this byte */
    int dns4, dns6;                /* a clean resolver for that family */
    uint32_t dns4_addr;            /* network order */
    uint16_t dns4_port;            /* network order (default 53) */
    uint32_t dns6_addr[4];
    uint16_t dns6_port;
    char dns4_text[64], dns6_text[64];   /* for the filter: written from the parsed bytes
                                          * (dotted quad; eight hex groups), never as typed */
    int dns_hybrid;                /* --dns-hybrid (only meaningful with a clean resolver) */
    int payment;                   /* 0 after --no-payment-exclude */
    int help;                      /* -h / --help */
    int check_only;                /* --check-args: validate, never open the driver */
    int stop_on_eof;               /* --stop-on-stdin-eof (see engine.c, "Graceful stop") */
    const char **xfiles;           /* --exclude FILE, in order (pointers into argv) */
    int nxfiles;
    const char **block_ips;        /* --dns-block-ip IP, in order, already validated */
    int nblock;
    const char *bad;               /* the first unknown or invalid option */
} engine_args;

/* Parses argv[1..argc) (argv[0] is ignored). slots must hold 2 * argc
 * pointers: it backs xfiles and block_ips. Returns 0 when the line is valid,
 * 1 for --help, 2 for an unknown or invalid option (a->bad names it). The
 * only global it touches is the decoy-name list (proto_decoy_name_add). */
int engine_args_parse(engine_args *a, int argc, char *argv[], const char **slots);

/* The filter options for these arguments. exclude_on: payment exclusion is
 * active (exclude_enabled() after the lists were loaded). */
void engine_args_filter(const engine_args *a, int exclude_on, policy_filter_opts *o);

/* The decision context for these arguments (configuration only; the state
 * tables are reset by the caller). */
void engine_args_decide(const engine_args *a, int exclude_on, decide_ctx *d);

/* 1 when the hybrid race is on (dns.c is told so by engine.c). */
int engine_args_hybrid(const engine_args *a);

#endif
