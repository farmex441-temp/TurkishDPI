/*
 * TurkishDPI - DNS wire format and host names, pure C (no Win32, no sockets).
 *
 * Everything that looks at bytes which arrive from the network (a DNS answer)
 * or at text the user typed (a site name) lives here so that it can be unit
 * tested under sanitizers (tests/dnswire_test.c). probe.c does the I/O.
 */
#ifndef TURKISHDPI_DNSWIRE_H
#define TURKISHDPI_DNSWIRE_H
#include <stddef.h>
#include <stdint.h>

#define DNSW_MAX_NAME 253      /* longest presentation-format name */

/* Builds a query for an A record of name (ASCII letters, digits, '-', '_',
 * '.' only, optional trailing dot). Returns the length, 0 if the name is not
 * encodable or cap < 512. */
int dnsw_build_query(unsigned char *buf, size_t cap, const char *name, unsigned short id);

/* Offset just after the (possibly compressed) name that starts at off, or -1.
 * A compression pointer must point backwards into the message and ends the
 * name; reserved label types, labels running past the message and names
 * longer than 255 bytes are errors. */
int dnsw_skip_name(const unsigned char *m, int len, int off);

/* Decompresses the name at off into out (lower case, dots between labels, no
 * trailing dot; "" for the root). Follows pointers only backwards and at most
 * 16 times. Returns the offset after the name in the stream, or -1 (also if
 * the text does not fit cap). */
int dnsw_read_name(const unsigned char *m, int len, int off, char *out, int cap);

/* Addresses a real site never resolves to (forged/sinkhole answers):
 * 0/8, 10/8, 127/8, 169.254/16, 172.16/12, 192.168/16, 224/4 and up, and the
 * Turk Telekom block pages. a points to 4 bytes in network order. */
int dnsw_bogus_ipv4(const unsigned char *a);

typedef enum {
    DNSW_OK = 0,        /* a clean answer with at least one A record         */
    DNSW_MALFORMED,     /* too short, bad name, counts or lengths that lie   */
    DNSW_MISMATCH,      /* not the answer to this query (id, QR, question)   */
    DNSW_RCODE,         /* the server says error (NXDOMAIN, SERVFAIL, ...)   */
    DNSW_FORGED,        /* an A record that is a bogus address               */
    DNSW_NO_A           /* well-formed but without an A record               */
} dnsw_status_t;

/* Decides whether m (len bytes from the network) is the real answer to the
 * query (id, qname, type A, class IN). The whole answer section must parse;
 * any bogus A record makes the answer FORGED. Authority/additional records
 * are not looked at. On DNSW_OK up to max A records (network byte order, the
 * 4 bytes copied into a uint32_t) go to addrs and *naddrs is their count;
 * addrs may be NULL. *naddrs is set (0 unless OK). */
dnsw_status_t dnsw_check_answer(const unsigned char *m, int len, unsigned short id,
                                const char *qname, uint32_t *addrs, int max, int *naddrs);

/* The block-page decision of probe_learn_block_ips. isp[i] / nisp[i]: what
 * the network's resolver answered for canary site i; clean[i] / nclean[i]:
 * what the clean resolver answered (nclean[i] <= 0: that query failed or was
 * unusable). An address is a block page when at least two sites got it from
 * the network's resolver, for at least two of those sites the clean resolver
 * gave a usable answer, and no clean answer of any of them contains it. A
 * site whose clean query failed neither confirms nor vetoes. At most 16
 * distinct candidates are looked at (first seen first).
 * Writes dotted strings, returns the count (<= max). ncanary <= 8. */
#define DNSW_LEARN_ADDRS 16
int dnsw_pick_block_ips(int ncanary, const uint32_t isp[][DNSW_LEARN_ADDRS], const int *nisp,
                        const uint32_t clean[][DNSW_LEARN_ADDRS], const int *nclean,
                        char out[][16], int max);

/* ---- typed host names (UTF-16 code units, as the Windows edit box gives) ---- */

/* Cuts the host out of what the user typed: trims blanks, drops "scheme://",
 * "user@", ":port", the path, query and fragment and trailing dots. Copies it
 * to out (NUL-terminated) and returns its length; 0 if there is no host, it
 * is an IPv6 literal, or it does not fit cap (cap >= 1). Characters are not
 * validated here. U+3002, U+FF0E and U+FF61 count as dots (IDNA does). */
int dnsw_host_extract(const unsigned short *in, int n, unsigned short *out, int cap);

/* Checks an ASCII host and lower-cases it in place: labels of 1..63 letters, underscores,
 * digits and '-' (not at either end), at least two labels, total <= 253, a
 * last label that does not start with a digit (rejects IPv4 literals in any spelling). Returns 1 if
 * valid. */
int dnsw_host_check_ascii(char *s);

#endif
