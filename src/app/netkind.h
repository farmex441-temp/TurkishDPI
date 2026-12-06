/*
 * TurkishDPI - what kind of network is this? (platform independent, no system calls)
 *
 * probe_collect_netkind (probe.c) gathers facts about the network as a whole:
 * the captive-portal check, the clock against an HTTP Date header, the user's
 * proxy settings (read only) and, per control site, how the HTTPS request
 * ended, why a certificate was refused and what kind of root its chain ends
 * in. netkind_classify turns them into one verdict; netkind_allowed says what
 * the controller may do on such a network. Kept free of Win32 so every rule
 * is table tested (tests/netkind_test.c).
 *
 * The "managed network" verdicts rest on strong evidence only (see
 * docs/GELISTIRME-PLANI-V3.md 2.4): a wrong "managed" at home would stop the
 * program from doing its job, a missed one only keeps today's behaviour.
 */
#ifndef TURKISHDPI_NETKIND_H
#define TURKISHDPI_NETKIND_H

#include <stddef.h>
#include "diag.h"

#define NETKIND_MAX_CTL 4      /* control sites looked at (one connection each) */

/* Captive-portal check (plain HTTP GET of Microsoft's connectivity-test file). */
typedef enum {
    NK_CAPTIVE_UNKNOWN = 0,    /* not run, or no answer at all            */
    NK_CAPTIVE_OPEN,           /* 200 with exactly the expected body      */
    NK_CAPTIVE_PORTAL          /* a redirect, another status or body      */
} nk_captive_t;

/* The system clock against a server's Date header. */
typedef enum {
    NK_CLOCK_UNKNOWN = 0,      /* no usable Date header                   */
    NK_CLOCK_OK,               /* within NETKIND_CLOCK_MAX_SKEW           */
    NK_CLOCK_OFF               /* further apart than that                 */
} nk_clock_t;
#define NETKIND_CLOCK_MAX_SKEW (24LL * 3600)   /* seconds */

/* The root a control site's certificate chain ends in, on THIS machine. */
typedef enum {
    NK_ROOT_NONE = 0,          /* no certificate was seen (no TLS set-up) */
    NK_ROOT_PUBLIC,            /* listed in Microsoft's root program      */
    NK_ROOT_AV,                /* an antivirus product's HTTPS scanning   */
    NK_ROOT_FOREIGN,           /* neither: someone else's root            */
    NK_ROOT_UNKNOWN            /* a chain was seen, its root not classifiable
                                  (partial chain, root program list missing) */
} nk_root_t;

typedef struct {
    int https;                 /* diag_https_t; DIAG_HTTPS_OK = answered  */
    unsigned cert_flags;       /* DIAG_CERT_* when https == DIAG_HTTPS_CERT */
    int root;                  /* nk_root_t                               */
    int av;                    /* vendor index (netkind_av_name) when NK_ROOT_AV, else -1 */
    int dns_poison;            /* the network's resolver gave only forged or
                                  block-page addresses for this site        */
} nk_site_t;

typedef struct {
    int captive;               /* nk_captive_t */
    int clock;                 /* nk_clock_t   */
    /* user's proxy settings (WinHttpGetIEProxyConfigForCurrentUser), flags only */
    int proxy_autodetect;      /* "detect automatically" ticked (Windows' default!) */
    int proxy_pac;             /* a PAC URL that is not on this computer  */
    int proxy_manual;          /* a manual proxy that is not on this computer */
    int proxy_local;           /* a manual proxy or PAC URL on this computer (a local
                                  tool; sys_proxy_repair's business, not a managed network) */
    int nctl;                  /* control sites below (0..NETKIND_MAX_CTL) */
    nk_site_t ctl[NETKIND_MAX_CTL];
} netkind_facts_t;

typedef enum {
    NET_UNKNOWN = 0,           /* nothing proves anything (e.g. everything times out) */
    NET_OPEN,                  /* the internet works; blocks are per site */
    NET_CAPTIVE,               /* a login page holds the connection       */
    NET_CLOCK,                 /* certificates fail because the clock is wrong */
    NET_INTERCEPT_LOCAL_AV,    /* local antivirus scans HTTPS: carry on as normal */
    NET_MANAGED_INTERCEPT,     /* the network re-signs TLS with its own root */
    NET_MANAGED_PROXY          /* only a configured proxy leads out       */
} netkind_t;

/*
 * Rules, first match wins (n_ok = control sites that answered; a site with
 * dns_poison never counts as interception evidence):
 *  1. NET_CAPTIVE  captive == PORTAL and n_ok == 0.
 *                  First: a portal hijacks HTTPS too, with its own certificate,
 *                  which rules 3/4 would read as interception.
 *  2. NET_CLOCK    a control site failed with DIAG_CERT_DATE and the clock is
 *                  not known to be right (OFF or UNKNOWN). Before interception:
 *                  a wrong clock refuses every certificate, the user can fix it.
 *  3. NET_MANAGED_INTERCEPT
 *                  no AV root seen on any control site, no control site
 *                  poisoned, and either
 *                  a) a control site answered over a chain ending in a
 *                     FOREIGN root (trusted here, not public, not AV), or
 *                  b) there is at least one control site and every one failed
 *                     with a certificate error whose chain ends in a FOREIGN /
 *                     UNKNOWN / unseen root (never PUBLIC: a public chain with
 *                     a wrong name is a misrouted site, not interception).
 *  4. NET_INTERCEPT_LOCAL_AV
 *                  an AV root on a control site (answered or refused).
 *  5. NET_MANAGED_PROXY
 *                  proxy_manual or proxy_pac, and every control site failed
 *                  (any reason except a certificate whose root is PUBLIC or
 *                  AV: those prove a direct TLS path exists).
 *                  proxy_autodetect alone never counts (it is on by default).
 *  6. NET_OPEN     n_ok > 0.
 *  7. NET_UNKNOWN  everything else (all time-outs, resets, no control sites).
 */
netkind_t netkind_classify(const netkind_facts_t *f);
const char *netkind_code(netkind_t k);     /* stable short name for the log */
/* 1 for NET_MANAGED_INTERCEPT and NET_MANAGED_PROXY */
int netkind_managed(netkind_t k);

/* What the controller may do on a network of this kind (bit set). */
#define NK_ALLOW_ENGINE        0x1u   /* run the packet engine                    */
#define NK_ALLOW_SEARCH        0x2u   /* search presets (scan, site test)         */
#define NK_ALLOW_LEARN         0x4u   /* record learning stats / block IPs        */
#define NK_ALLOW_PROXY_REPAIR  0x8u   /* sys_proxy_repair                         */
#define NK_ALLOW_ALL           0xFu
/*
 *  NET_MANAGED_*        nothing: no engine, no search, no records, no repair.
 *  NET_CAPTIVE/CLOCK    engine and proxy repair as before, but no search and no
 *                       records: what fails there is not a DPI block, a search
 *                       would only learn nonsense for this network.
 *  everything else      everything (today's behaviour).
 */
unsigned netkind_allowed(netkind_t k);

/* ---- helpers for the probes (pure, tested) ---- */

/* Antivirus vendors whose products scan HTTPS with a locally installed root.
 * name: ASCII (non-ASCII already replaced), any case. Returns the vendor
 * index, or -1. Matches whole words only ("eset" is not in "preset"). */
int netkind_av_match(const char *name);
const char *netkind_av_name(int index);    /* "kaspersky", ...; NULL if out of range */
int netkind_av_count(void);

/* RFC 7231 HTTP-date -> seconds since 1970 (UTC). Accepts the IMF-fixdate
 * form and the two obsolete ones (RFC 850, asctime); anything else, a field
 * out of range or a string longer than 64 characters gives 0 (and *out is
 * left alone). Never reads beyond the terminating zero. */
int netkind_http_date(const char *s, long long *out);
/* server Date vs local clock, both seconds since 1970 */
nk_clock_t netkind_clock(long long server_unix, long long local_unix);

/* Proxy setting strings (as WinHttpGetIEProxyConfigForCurrentUser returns
 * them, narrowed to ASCII): 1 if every proxy host named is this computer
 * (127.0.0.0/8, localhost, ::1), 0 if any is elsewhere or it cannot be
 * parsed. Forms: "host:port", "http=host:port;https=host:port",
 * "socks=host:port", lists separated by ';' or whitespace, IPv6 in [ ]. */
int netkind_proxy_list_local(const char *list);
/* A PAC URL: 1 if its host is this computer ("http://127.0.0.1:8/x.pac"). */
int netkind_pac_url_local(const char *url);

#endif
