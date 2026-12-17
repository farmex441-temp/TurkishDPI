/*
 * TurkishDPI - M1, the encrypted-DNS measurement (docs/design/D1-SIFRELI-DNS.md
 * section 4): the pure decisions. No Win32, no I/O, no globals
 * (tests/m1_test.c); dohreq.c sends the two requests, m1.c is the app's glue.
 *
 * What M1 records, per network, for the diagnostic report only:
 *  - udp_clean_ok: did any clean UDP resolver answer pick_dns truthfully;
 *  - doh_ok: at most once a day, did one DoH POST (RFC 8484) for the fixed
 *    name "discord.com" to Cloudflare (https://1.1.1.1/dns-query, TLS name
 *    cloudflare-dns.com) or Google (https://8.8.8.8/dns-query, dns.google)
 *    return a valid answer.
 * Nothing about an answer is kept except these tri-states and the time.
 */
#ifndef TURKISHDPI_DOHM_H
#define TURKISHDPI_DOHM_H
#include <stddef.h>

/* the fixed question (the name pick_dns asks every clean resolver) */
#define DOHM_QNAME "discord.com"
/* the response body cap: a 4097th byte is a failure (size), whatever the
 * Content-Length or the chunking said */
#define DOHM_BODY_CAP 4096
/* both requests together, one deadline */
#define DOHM_DEADLINE_MS 3000u
/* at most one DoH contact per network in this many seconds */
#define DOHM_INTERVAL_S (24ull * 3600ull)

/* tri-states, the same values as report.h's REPORT_TRI_* */
enum { DOHM_TRI_UNKNOWN = 0, DOHM_TRI_NO = 1, DOHM_TRI_YES = 2 };

/* Why one DoH contact ended as it did; the EV codes (dohm_why_code). */
typedef enum {
    DOHM_OK = 0,        /* status 200 and a valid answer                        */
    DOHM_CONNECT,       /* no connection, reset, refused, any other transport error */
    DOHM_TIMEOUT,       /* the deadline passed                                  */
    DOHM_TRUST,         /* WinHTTP refused the chain                            */
    DOHM_NAME,          /* the certificate does not name the DoH host           */
    DOHM_DATE,          /* WinHTTP: certificate expired or not yet valid        */
    DOHM_HTTP,          /* an HTTP status other than 200                        */
    DOHM_SIZE,          /* body over DOHM_BODY_CAP                              */
    DOHM_MALFORMED,     /* not a valid answer to our question (dnsw_check_answer) */
    DOHM_FORGED,        /* an answer with a bogus / block-page address          */
    DOHM_CANCEL,        /* the controller's cancel signal: nothing is recorded  */
    DOHM_LOCAL,         /* could not be measured on this computer: winhttp.dll /
                           crypt32.dll not loadable, no memory, or the server
                           certificate could not be read (Windows 7/8.1, D1 5.4).
                           Says nothing about the network: never "no"           */
    DOHM_WHY_COUNT
} dohm_why_t;

/* "ok", "connect", "timeout", "trust", "name", "date", "http", "size",
 * "malformed", "forged", "cancel", "local"; "?" out of range. */
const char *dohm_why_code(dohm_why_t w);

/*
 * The 24 h rule. have: a time of the last DoH contact is stored (ini dm=);
 * last_s / now_s: seconds since 1601 (FILETIME / 10^7). Due when nothing is
 * stored, when the stored time is in the future (the clock was set back - a
 * wrong clock can never suppress the measurement for good; the contact then
 * stores the current time, so it is due once) or when DOHM_INTERVAL_S or more
 * have passed. Returns 1 due, 0 not.
 */
int dohm_due(unsigned long long now_s, int have, unsigned long long last_s);

/*
 * Whether this pick_dns round makes the DoH contacts (D1 4.2): every one of
 * the inputs must hold - DohMeasure not 0, m1_allowed (netgate.h), no
 * parental-control verdict this session (m1_parental), a known network id,
 * a route out, dohm_due, and the learning permission (can_store). Returns 1
 * contact, 0 not. The UDP part (udp_clean_ok) needs no contact and is
 * recorded on every completed round.
 */
typedef struct {
    int enabled;        /* [TurkishDPI] DohMeasure != 0 */
    int gate_ok;        /* m1_allowed(&gate) */
    int parental;       /* m1_parental(...) */
    int net_known;      /* the network id is not "unknown" */
    int route;          /* a route out (app.c route_up) */
    int due;            /* dohm_due(...) */
    int can_store;      /* NK_ALLOW_LEARN: dm= can be written. Without it no
                           contact either (it could not be limited to once a day) */
} dohm_gate_t;
int dohm_should_contact(const dohm_gate_t *g);

/* Parses a stored decimal time (the ini value, ASCII). Returns 1 and *out
 * when the text is 1..20 digits only and fits 64 bits, else 0. */
int dohm_parse_time(const char *s, unsigned long long *out);

/* The two operators' results -> doh_ok: YES when at least one is OK;
 * UNKNOWN when either was cancelled (nothing may be recorded then) or, with
 * neither OK, when either could not be measured locally (DOHM_LOCAL); else NO.
 * (What is stored is dohm_outcome's decision, which also handles time-outs.) */
int dohm_fold(dohm_why_t cf, dohm_why_t gg);

/* after a contact that only timed out, or was cancelled or discarded once
 * it had started, the next one comes this much later */
#define DOHM_RETRY_S 3600ull

/* The dm= value that makes the next contact due DOHM_RETRY_S after now_s:
 * now_s - (DOHM_INTERVAL_S - DOHM_RETRY_S), 0 when now_s is smaller (a clock
 * near 1601; dohm_due then treats it as long past). */
unsigned long long dohm_retry_stamp(unsigned long long now_s);

/*
 * What one finished contact stores (D1 4.6, revised after review 2026-12-07).
 * streak: consecutive contacts on this network that ended with neither
 * request OK and at least one time-out (ini dt=, 0 when missing).
 *  - either CANCEL: no result (store = 0, dd / dt untouched), but dm is
 *    still written as dohm_retry_stamp(now): the requests had started and
 *    may have reached the operators, so the next try is an hour away, not
 *    at once (the same for a result discarded after a network change: m1.c
 *    writes dohm_retry_stamp itself);
 *  - either OK: doh YES, dm = now, streak 0;
 *  - neither OK, either LOCAL: doh UNKNOWN, dm = now (again in a day), streak
 *    unchanged (a local failure says nothing about the network);
 *  - neither OK, a TIMEOUT: the first such contact stores doh UNKNOWN with
 *    dm = now - (DOHM_INTERVAL_S - DOHM_RETRY_S), so it is due again in an
 *    hour, streak + 1; the second one in a row stores NO, dm = now, streak 0;
 *  - both failed definitely (connect, trust, name, date, http, size,
 *    malformed, forged): NO at once, dm = now, streak 0.
 * A negative or huge streak counts as 0 / 1.
 */
typedef struct {
    int store;                  /* 1 write dd/dt, 0 not (cancelled)                */
    int doh;                    /* the tri-state to store as dd                    */
    unsigned long long dm_s;    /* the time to store as dm - always written        */
    int streak;                 /* the new dt                                       */
} dohm_outcome_t;
void dohm_outcome(dohm_why_t cf, dohm_why_t gg, int streak, unsigned long long now_s, dohm_outcome_t *out);

/* udp_clean_ok from the last pick_dns round: best >= 0 -> YES, else NO. */
int dohm_udp_tri(int best);

/*
 * A WinHTTP failure -> why. err: the WinHTTP error (ERROR_WINHTTP_*, the
 * numbers are fixed by winhttp.h); secflags: the WINHTTP_CALLBACK_STATUS_FLAG_*
 * bits of SECURE_FAILURE seen. Date problems (CERT_DATE_INVALID) -> date;
 * any other certificate problem -> trust (the CN flag cannot come: CN is not
 * checked by WinHTTP here, our own name check decides); time-out -> timeout;
 * cancelled operation -> cancel; anything else -> connect.
 */
dohm_why_t dohm_map_error(unsigned long err, unsigned long secflags);

/*
 * The response, once the headers came. status: HTTP status; body/len: what was
 * read (at most DOHM_BODY_CAP + 1 bytes: len > DOHM_BODY_CAP means the body
 * was longer than the cap). The DNS validation decides
 * (dnsw_check_answer(body, len, id 0, DOHM_QNAME) == DNSW_OK); the
 * Content-Type is checked by the caller and only reported. Order: status,
 * size, then the answer (FORGED -> forged, anything else not OK -> malformed).
 */
dohm_why_t dohm_check_response(unsigned long status, const unsigned char *body, size_t len);

/* 1 when a Content-Type header value (ASCII, len bytes) is
 * "application/dns-message", case-insensitive, optionally followed by
 * parameters after ';' and surrounded by blanks. Informational only. */
int dohm_ctype_ok(const char *v, size_t len);

/*
 * The certificate NAME check (D1 5.4; trust and dates are WinHTTP's, never
 * relaxed). der/len: the server's leaf certificate (DER, from the
 * certificate context); want: the DoH host name, ASCII lower case.
 * Returns 1 when the certificate names `want`, else 0 (also for anything
 * that does not parse). Rules:
 *  - the subjectAltName extension's dNSName entries decide; the match is
 *    exact and ASCII case-insensitive;
 *  - a wildcard only as the whole left-most label ("*.example.com"), matching
 *    exactly one non-empty label, and only with at least two labels after it;
 *    any other '*' never matches;
 *  - an entry with a byte outside [A-Za-z0-9.-] (or '*' as above), an
 *    embedded NUL included, never matches;
 *  - the subject's common name counts only when the certificate has NO
 *    subjectAltName extension at all (then exactly one CN, same rules);
 *  - a certificate with two subjectAltName extensions never matches.
 * The parser reads DER only (definite lengths of at most 4 bytes, one-byte
 * tags), never past len, with no recursion.
 */
int dohm_cert_name_ok(const unsigned char *der, size_t len, const char *want);

/* One name entry (len bytes, not NUL-terminated) against want, by the rules
 * above (exported for the tests). */
int dohm_name_match(const unsigned char *pat, size_t len, const char *want);

#endif
