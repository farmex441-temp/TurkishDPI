#ifndef TURKISHDPI_PROBE_H
#define TURKISHDPI_PROBE_H
#include <windows.h>
#include "diag.h"

#define PROBE_MAX_HOSTS 8

/* Parallel HTTPS reachability test. Returns how many hosts answered. */
/* results[i]=1/0, lat_ms[i]=ms or -1 (both optional). */
int  probe_https_many(const wchar_t **hosts, int count, DWORD timeout_ms, int *results, int *lat_ms);
int  probe_https(const wchar_t *host, DWORD timeout_ms);
/* 1 if server_v4:port answers an A query for name. Needs WSAStartup. */
int  probe_dns(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms);
/* Round-trip time in ms of a clean answer, -1 if none; optionally returns its A records. */
int  probe_dns_ms(const char *server_v4, unsigned short port, const char *name, DWORD timeout_ms,
                  unsigned long *addrs, int *naddrs);
/* Block-page IPv4 addresses the network's resolver answers with (see probe.c). */
int  probe_learn_block_ips(const char *clean_v4, unsigned short clean_port, char out[][16], int max);
/* The same with the two resolvers replaced (tests): system_a asks the
 * network's resolver, clean_a the clean one, each for the A records of name
 * (up to max addresses, network byte order). They return the count, or -1 if
 * the query failed, and run on worker threads, one per canary name, all at
 * once; ctx must stay valid even after this function returns (a worker that
 * has not finished by deadline_ms is abandoned, not waited for). At most 5
 * names. */
typedef struct {
    int  (*system_a)(void *ctx, const char *name, unsigned long *ips, int max);
    void *system_ctx;
    int  (*clean_a)(void *ctx, const char *name, unsigned long *ips, int max);
    void *clean_ctx;
} probe_resolvers_t;
int  probe_learn_block_ips_ex(const probe_resolvers_t *res, const char *const *canary, int ncanary,
                              DWORD deadline_ms, char out[][16], int max);
void probe_flush_dns_cache(void);
/* What the user typed in the site box -> a host name that DNS and WinHTTP
 * accept: trimmed, scheme/user@/port/path/query stripped, lower case, non-ASCII
 * letters (Turkish c-cedilla, g-breve, dotless i, o/u-umlaut, s-cedilla, ...)
 * converted to punycode with IdnToAscii. out is
 * ASCII, at most cap-1 characters. Returns 1, or 0 for an invalid name (out
 * is then empty): no host, IPv6/IPv4 literal, bad characters, labels not 1..63,
 * fewer than two labels. */
int  probe_normalize_host(const wchar_t *typed, wchar_t *out, size_t cap);
/* TCP connection set-up to ip:port (ip in network byte order): ms, -1 if it
 * failed, -2 if no socket could be created. */
int  probe_tcp_connect_ms(unsigned long ip, unsigned short port, DWORD timeout_ms);
/* Facts for diag_classify about one host: the network's and the clean
 * resolver's answers (block_ips: learned block pages), TCP to port 443 of the
 * real addresses, and a full HTTPS request. */
void probe_collect_facts(const wchar_t *host, const char *clean_v4, unsigned short clean_port,
                         const char (*block_ips)[16], int nblock, DWORD timeout_ms,
                         diag_facts_t *out);

#endif
