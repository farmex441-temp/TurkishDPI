#ifndef TURKISHDPI_PROBE_H
#define TURKISHDPI_PROBE_H
#include <windows.h>
#include "diag.h"
#include "netkind.h"
struct reach_facts;   /* reach.h (not included here: ui.c has a reach_t of its own) */

#define PROBE_MAX_HOSTS 8

/*
 * Cancellation. One process-wide signal (a manual-reset event inside probe.c):
 * probe_cancel() sets it, probe_cancel_reset() clears it. Every probe below
 * that waits (HTTPS, DNS, block-page learning, site facts) watches it and
 * returns PROBE_CANCELLED within a few milliseconds: an HTTPS request in
 * flight is aborted (its WinHTTP request handle is closed by the thread that
 * owns it), a UDP/TCP wait ends, the parallel learning stops waiting for its
 * workers. A cancelled result is "no answer was obtained", never "failed":
 * no caller may record it, count it or change a state because of it.
 * While the signal is set, a new probe returns PROBE_CANCELLED at once.
 * Not cancellable on purpose: probe_tcp_connect_ms (the 400 ms loopback
 * proxy check in system.c, which would read "cancelled" as "nothing
 * listens"), probe_normalize_host, probe_flush_dns_cache and probe_flush_dns_names
 * (no waits).
 */
#define PROBE_CANCELLED (-100)
void probe_cancel(void);
void probe_cancel_reset(void);          /* no effect once latched */
int  probe_cancelled(void);              /* 1 while the signal is set */
/* Exit: sets the signal for good. No probe_cancel_reset, however it
 * interleaves with this call, can clear it afterwards. */
void probe_cancel_latch(void);
/* The signal itself (manual-reset event; NULL if it could not be created),
 * for waits outside probe.c (engine_set_cancel_event). Wait on it only:
 * never set or reset it directly, the functions above keep the latch. */
HANDLE probe_cancel_event(void);

/* Parallel HTTPS reachability test. Returns how many hosts answered, or
 * PROBE_CANCELLED. results[i]=1/0, lat_ms[i]=ms or -1 (both optional; on
 * PROBE_CANCELLED all 0 / -1). timeout_ms is ONE deadline for the whole
 * round: a host that does not answer in time is not tried again; a second
 * attempt is made only after a fast failure (probe_retry_worth). */
int  probe_https_many(const wchar_t **hosts, int count, DWORD timeout_ms, int *results, int *lat_ms);
/* 1 opened, 0 not, PROBE_CANCELLED */
int  probe_https(const wchar_t *host, DWORD timeout_ms);
/* The retry rule of one HTTPS probe (pure, exported for the tests): a second
 * attempt after a failure with WinHTTP error `err` when `left_ms` of the
 * round's deadline remain. Never after a time-out or a cancellation (the
 * round's time is what a retry would cost); after a fast failure (reset,
 * refused, name or TLS error) only when a full attempt still fits. */
#define PROBE_RETRY_MIN_LEFT_MS 1500u
int  probe_retry_worth(unsigned long err, DWORD left_ms);
/* 1 if server_v4:port answers an A query for name, 0 if not, PROBE_CANCELLED. Needs WSAStartup. */
int  probe_dns(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms);
/* Round-trip time in ms of a clean answer, -1 if none, PROBE_CANCELLED;
 * optionally returns its A records. */
int  probe_dns_ms(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms,
                  unsigned long *addrs, int *naddrs);
/* Block-page IPv4 addresses the network's resolver answers with (see probe.c):
 * the count, or PROBE_CANCELLED (nothing is to be stored then). */
int  probe_learn_block_ips(const char *clean_v4, unsigned short clean_port, char out[][16], int max);
/* The same with the two resolvers replaced (tests). system_a asks the
 * network's resolver for the A records of name, clean_a the clean one (the
 * address given to the function, passed back in `clean`); each stores up to
 * max addresses (network byte order) and returns the count, or -1 if the
 * query failed (a count above max is cut to max). One worker thread per
 * canary name, all at once. A worker that has not finished by deadline_ms is
 * abandoned, not waited for, and keeps running after this function has
 * returned: so the callbacks are plain functions that touch only their
 * arguments (copies owned by the worker) and static data, never the caller's
 * stack. At most 5 names; clean_v4 is at most 15 characters. Returns
 * PROBE_CANCELLED as soon as the cancel signal is set (the workers are
 * abandoned the same way). */
typedef struct { char v4[16]; unsigned short port; } probe_clean_t;
typedef struct {
    int (*system_a)(const char *name, unsigned long *ips, int max);
    int (*clean_a)(const probe_clean_t *clean, const char *name, unsigned long *ips, int max);
} probe_resolvers_t;
int  probe_learn_block_ips_ex(const probe_resolvers_t *res, const char *clean_v4, unsigned short clean_port,
                              const char *const *canary, int ncanary, DWORD deadline_ms,
                              char out[][16], int max);
/* Tests only: 1 if the system random generator is available; force_fallback
 * != 0 makes transaction ids come from the counter fallback (0 undoes it). */
int  probe_test_id_source(int force_fallback);
/* Tests only: HTTPS request contexts still allocated (each is freed after
 * WinHTTP's last callback for its request handle, HANDLE_CLOSING). */
long probe_test_live_requests(void);
/* Tests only: the port HTTPS probes connect to (default 443; 0 = 443). */
void probe_test_https_port(unsigned short port);
/* Tests only: replaces the system resolver look-up (DnsQuery_A, A records,
 * cache bypassed; flags: DNS_QUERY_* bits) of every query that runs on its
 * own thread (reach, network kind, site facts): returns the count written to
 * ips (<= max) or -1. NULL restores the real one. Set it only while no probe
 * runs and no abandoned query is still in flight. */
typedef int (*probe_sysdns_fn)(const char *name, unsigned long flags, unsigned long *ips, int max);
void probe_test_sysdns(probe_sysdns_fn fn);
/* Tests only: undo probe_cancel_latch. */
void probe_test_unlatch(void);
/* Empties the WHOLE Windows DNS resolver cache (every name the user looked
 * up). For the start/scan paths, where an engine (re)start must not leave
 * answers in the cache that came past no engine. */
void probe_flush_dns_cache(void);
/* Drops the cached answers of these names only (3.1.0): the watchdog's
 * probes then resolve them afresh through the running engine, the rest of the
 * user's cache stays. Falls back to probe_flush_dns_cache when dnsapi.dll
 * lacks the per-name export or when any per-name call returns FALSE. Names
 * longer than 255 characters are skipped. Returns 1 when the whole cache was
 * flushed (then a following call for more names is not needed), else 0. */
int probe_flush_dns_names(const wchar_t *const *names, int n);
/* What the user typed in the site box -> a host name that DNS and WinHTTP
 * accept: trimmed, scheme/user@/port/path/query stripped, lower case, non-ASCII
 * letters (Turkish c-cedilla, g-breve, dotless i, o/u-umlaut, s-cedilla, ...)
 * converted to punycode with IdnToAscii. out is
 * ASCII, at most cap-1 characters. Returns 1, or 0 for an invalid name (out
 * is then empty): no host, IPv6/IPv4 literal, bad characters, labels not 1..63,
 * fewer than two labels. */
int  probe_normalize_host(const wchar_t *typed, wchar_t *out, size_t cap);
/* TCP connection set-up to ip:port (ip in network byte order): ms, -1 if it
 * failed, -2 if no socket could be created. Not cancellable (see above). */
int  probe_tcp_connect_ms(unsigned long ip, unsigned short port, DWORD timeout_ms);
/* Facts for diag_classify about one host: the network's and the clean
 * resolver's answers (block_ips: learned block pages), TCP to port 443 of the
 * real addresses, and a full HTTPS request - with how it failed
 * (https_fail, cert_flags: a refused certificate is told from a reset or a
 * time-out). Returns 0, or PROBE_CANCELLED (the facts are then incomplete
 * and must not be classified). */
int  probe_collect_facts(const wchar_t *host, const char *clean_v4, unsigned short clean_port,
                         const char (*block_ips)[16], int nblock, DWORD timeout_ms,
                         diag_facts_t *out);
/* 3.0.0: the reachability test of up to PROBE_MAX_HOSTS built-in targets
 * (reach.h: the caller has STOPPED the engine and checked the 60 s rule).
 * Per target, all targets and the control name in parallel: the network's
 * resolver (system, cache bypassed, at most 3 s) and the clean one (2 x 1.5 s)
 * at once, then a TCP connection to port 443 of EVERY distinct real address
 * either gave (block_ips and bogus addresses left out, at most 16, all at
 * once, 3 s; no TLS, no data); the control name: the clean resolver, then
 * TCP to up to 4 of its addresses (ctl_clean / ctl_tcp of every target).
 * Bounded by budget_ms from its own start: then it sets stop (the caller's
 * manual-reset event, watched like the cancel signal by every wait of the
 * test) and joins its jobs; stop NULL: no budget (every job runs to its own
 * deadlines, about 5.5 s). Returns 0 - out[i].finished tells which targets'
 * tests ran to their end (the others are zeroed and must not be used) -,
 * PROBE_REACH_NOT_RUN (no usable clean DNS server or control name: nothing
 * was sent, out zeroed) or PROBE_CANCELLED (a command or exit: out zeroed).
 * Names that are not ASCII are not asked (complete = 0). nblock -1: the
 * network's block pages are not known - the system resolver's addresses are
 * then never tried nor counted as real (only the clean resolver's are).
 */
#define PROBE_REACH_NOT_RUN (-2)
int  probe_reach_many(const wchar_t *const *hosts, int n, const char *clean_v4, unsigned short clean_port,
                      const char (*block_ips)[16], int nblock, const wchar_t *control, HANDLE stop,
                      DWORD budget_ms, struct reach_facts *out);
/* probe_dns_ms, plus nx: 1 when the server's own answer said the name does not
 * exist (NXDOMAIN) or has no A record (NODATA); 0 for an answer with
 * addresses, a time-out, a lost packet or another error code (SERVFAIL,
 * REFUSED, ...). */
int  probe_dns_ms_nx(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms,
                     unsigned long *addrs, int *naddrs, int *nx);
/* One HTTPS request (probe_https's retry rule) that keeps how it failed:
 * 1 opened, 0 failed (*fail: diag_https_t), PROBE_CANCELLED. */
int  probe_https_class(const wchar_t *host, DWORD timeout_ms, int *fail);

/*
 * ---- What kind of network is this? (netkind.h classifies the facts) ----
 *
 * probe_collect_netkind: meant to run ONLY AFTER A FAILURE (control sites or
 * a site test failed) - it is not a background check. Cost: at most 5
 * connections in total (1 plain HTTP GET for the captive-portal check + one
 * HTTPS HEAD per control site, at most NETKIND_MAX_CTL = 4, never a second
 * attempt), one DNS query per control site to the network's resolver (over
 * TCP first, then UDP if the resolver refuses TCP - like probe_collect_facts),
 * and local reads (the user's proxy settings, Microsoft's root list in HKLM,
 * the adapters' DNS server list: a DNS answer sets net_up only when no
 * configured resolver is on the local network - DnsQuery does not say which
 * one answered, and a router's cache answers with the WAN down).
 * All of it in parallel under ONE deadline (timeout_ms), the DNS queries
 * included (3.1.0: one thread per name; a query still running at the
 * deadline is abandoned and counts as no answer); cancellable like every
 * probe (PROBE_CANCELLED: facts zeroed, nothing to record).
 *
 * What it never does: change any setting; use or detect a proxy (every
 * request is direct, WINHTTP_ACCESS_TYPE_NO_PROXY; no WPAD, no PAC download
 * or execution); follow a redirect; send cookies or Windows credentials;
 * ignore a certificate error (a refused certificate is read from the failed
 * request itself - the handshake stops there, no request is sent - and the
 * result is never a success); store, log or return a proxy address, a PAC
 * URL or a certificate name (names are reduced to nk_root_t / a vendor index
 * inside the probe; the leaf issuer only as a 64-bit hash, issuer_id, which
 * stays in memory).
 *
 * Interception needs at least NETKIND_MIN_CTL_INTERCEPT (3) control sites of
 * different operators with different public issuing CAs: the app's default
 * control list has two, so the caller adds PROBE_NETKIND_EXTRA_CTL for this
 * call (or passes its own list).
 *
 * The control sites' DNS answers count as poisoned when every address is a
 * bogon or in block_ips (learned block pages, may be NULL with nblock 0).
 */
#define PROBE_NETKIND_EXTRA_CTL L"www.apple.com"   /* Apple's own issuing CA */
int  probe_collect_netkind(const wchar_t *const *ctl, int nctl, const char (*block_ips)[16], int nblock,
                           DWORD timeout_ms, netkind_facts_t *out);

/* The captive-portal check alone: one plain HTTP GET of host:port/path, no
 * proxy, redirects not followed, at most 64 body bytes read. verdict is an
 * nk_captive_t: OPEN only for status 200 with exactly "Microsoft Connect
 * Test" as the body, PORTAL for any other answer (redirect, other status,
 * other body), UNKNOWN for no answer. The server's Date header (parsed with
 * netkind_http_date) and the system clock when it came, if there was one.
 * Returns 0 or PROBE_CANCELLED. */
typedef struct {
    int verdict;                 /* nk_captive_t */
    int status;                  /* HTTP status, 0 = no answer */
    int has_date;
    long long server_unix, local_unix;
} probe_captive_t;
int  probe_captive(const wchar_t *host, unsigned short port, const wchar_t *path, DWORD timeout_ms,
                   probe_captive_t *out);
/* Tests only: where probe_collect_netkind's captive check goes (NULL / 0 =
 * Microsoft's www.msftconnecttest.com:80/connecttest.txt). Not thread safe:
 * call while no collection runs. */
void probe_test_captive_target(const wchar_t *host, unsigned short port, const wchar_t *path);

#endif
