/*
 * TurkishDPI - what kind of network is this? (platform independent, no system calls)
 *
 * probe_collect_netkind (probe.c) gathers facts about the network as a whole:
 * the captive-portal check, the clock against an HTTP Date header, the user's
 * proxy settings (read only), whether the network carries traffic at all and,
 * per control site, how the HTTPS request ended, why a certificate was
 * refused, the leaf certificate's issuer (as a hash) and what kind of root
 * its chain ends in. netkind_classify turns them into one verdict;
 * netkind_allowed says what the controller may do on such a network,
 * netkind_hint what a diagnostic report may mention without acting on it.
 * Kept free of Win32 so every rule is table tested (tests/netkind_test.c).
 *
 * The "managed network" verdicts rest on strong evidence only (see
 * docs/GELISTIRME-PLANI-V3.md 2.4): a wrong "managed" at home would stop the
 * program from doing its job, a missed one only keeps today's behaviour.
 * Every doubtful case fails open.
 */
#ifndef TURKISHDPI_NETKIND_H
#define TURKISHDPI_NETKIND_H

#include <stddef.h>
#include "diag.h"

#define NETKIND_MAX_CTL 4            /* control sites looked at (one connection each) */
#define NETKIND_MIN_CTL_INTERCEPT 3  /* control sites needed before interception is decided */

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
    NK_ROOT_AV,                /* local security / filter software (antivirus
                                  HTTPS scanning, parental or ad filter): the
                                  name is historical, see netkind_av_match */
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
    unsigned long long issuer_id;  /* 64-bit hash of the LEAF certificate's
                                  issuer name (DER), 0 = no certificate seen.
                                  Memory only: never logged or stored.      */
    int op;                    /* operator: sites with equal op belong to one
                                  operator (same last two name labels,
                                  netkind_same_operator); the probe sets it to
                                  the index of the first such control site  */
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
    int proxy_unknown;         /* a proxy or PAC string that could not be parsed:
                                  neither local nor remote, never evidence (report only) */
    int net_up;                /* positive evidence that the network carries traffic:
                                  the system resolver answered for a control site while
                                  every configured resolver is beyond the local network
                                  (netkind_resolver_local), the captive check got an
                                  HTTP answer, or a control site's TLS set-up reached
                                  a certificate */
    int nctl;                  /* control sites below (0..NETKIND_MAX_CTL) */
    nk_site_t ctl[NETKIND_MAX_CTL];
} netkind_facts_t;

typedef enum {
    NET_UNKNOWN = 0,           /* nothing proves anything (e.g. everything times out) */
    NET_OPEN,                  /* the internet works; blocks are per site */
    NET_CAPTIVE,               /* a login page holds the connection       */
    NET_CLOCK,                 /* certificates fail because the clock is wrong */
    NET_INTERCEPT_LOCAL_AV,    /* local security / filter software scans HTTPS:
                                  carry on as normal                       */
    NET_MANAGED_INTERCEPT,     /* the network re-signs TLS with its own CA */
    NET_MANAGED_PROXY          /* only a configured proxy leads out       */
} netkind_t;

/*
 * Rules, first match wins (n = control sites, n_ok = those that answered):
 *  1. NET_CAPTIVE  captive == PORTAL and n_ok == 0.
 *                  First: a portal hijacks HTTPS too, with its own certificate.
 *  2. NET_CLOCK    certificates refused with DIAG_CERT_DATE on >= 2 control
 *                  sites while the clock is not known good, or on >= 1 while
 *                  it is known to be off. Before interception: a wrong clock
 *                  refuses every certificate and the user can fix it.
 *  3. NET_MANAGED_INTERCEPT
 *                  n >= NETKIND_MIN_CTL_INTERCEPT (3), no control site
 *                  DNS-poisoned, no local-filter root on any control site, and
 *                  an AGREEING PAIR: two control sites of different operators
 *                  (op) with the same non-zero issuer_id, each of which either
 *                  a) failed with a TRUST error (DIAG_CERT_UNKNOWN_CA or
 *                     DIAG_CERT_INVALID: Windows does not trust the chain -
 *                     independent of the root list; a name, date, usage or
 *                     revocation error alone never counts: one valid public
 *                     certificate for another name served for every site,
 *                     e.g. an ISP redirect, says nothing about the signer), or
 *                  b) answered over a chain ending in a FOREIGN root (needs
 *                     Microsoft's root list; without it b) never fires).
 *                  A site whose root is PUBLIC never takes part; UNKNOWN /
 *                  NONE roots never count on their own; one site never decides.
 *                  Why it holds: different operators' sites carry leaf
 *                  certificates from different issuing CAs; an intercepting
 *                  box signs every site with its own CA. Assumes the control
 *                  sites belong to different operators and do not share a
 *                  public issuing CA (no two Let's Encrypt / same-CDN sites).
 *                  Cost: an appliance that passes some control sites through
 *                  untouched, or signs each site with a different CA, is
 *                  missed (fails open). An undetected captive portal that
 *                  answers every site with one self-signed certificate is
 *                  reported as interception - accepted: no method helps before
 *                  the login, and the caller re-checks.
 *  4. NET_INTERCEPT_LOCAL_AV
 *                  a local-filter root on a control site (answered or refused).
 *  5. NET_MANAGED_PROXY
 *                  proxy_manual or proxy_pac (never autodetect, never
 *                  proxy_local / proxy_unknown), net_up, n >= 2, and every
 *                  control site failed at the connection level (CONNECT,
 *                  TIMEOUT or RESET). A NAME failure does not count: a dead
 *                  line or a Wi-Fi not up yet fails names too; a proxy-only
 *                  network whose resolver refuses outside names is therefore
 *                  missed (fails open). Without net_up: never.
 *  6. NET_OPEN     n_ok > 0.
 *  7. NET_UNKNOWN  everything else (all time-outs, resets, no control sites).
 */
netkind_t netkind_classify(const netkind_facts_t *f);
const char *netkind_code(netkind_t k);     /* stable short name for the log */
/* 1 for NET_MANAGED_INTERCEPT and NET_MANAGED_PROXY */
int netkind_managed(netkind_t k);

/* Report-only observations (bit set); they never change what the app does. */
#define NK_HINT_CERT_ODD        0x1u  /* a foreign root or a refused non-public chain
                                         was seen but the verdict is not interception */
#define NK_HINT_PROXY_UNPROVEN  0x2u  /* a remote proxy / PAC is set, nothing answered
                                         directly, but rule 5 was not met */
#define NK_HINT_PROXY_UNPARSED  0x4u  /* proxy_unknown */
unsigned netkind_hint(const netkind_facts_t *f);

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

/* Local security / filter software whose products re-sign HTTPS with a
 * locally installed root (antivirus HTTPS scanning, parental and ad
 * filters). name: ASCII (non-ASCII already replaced), any case. Returns the
 * vendor index, or -1. Whole words only ("eset" is not in "preset").
 * Limits: kaspersky, eset, mcafee, trend micro, bitdefender also name their
 * corporate gateways, and "comodo" names a former public CA - such a gateway
 * or chain reads as local software, i.e. "not managed" (fails open). */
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

/* A proxy list (as WinHttpGetIEProxyConfigForCurrentUser returns it,
 * narrowed to ASCII): 1 if every proxy host named is this computer
 * (127.0.0.0/8, localhost, ::1), 0 if every entry parses and at least one is
 * elsewhere, -1 if ANY entry cannot be parsed (or there is none) - wherever
 * it stands in the list. Forms: "host:port", "http=host:port;https=host:port",
 * "socks=host:port", lists separated by ';' or whitespace, IPv6 in [ ].
 * The caller treats -1 as "not local, kind unknown" (proxy_unknown): neither
 * a remote-proxy nor a local-proxy claim may come from it. */
int netkind_proxy_list_local(const char *list);
/* A PAC URL: 1 if it is http(s) and its host is this computer
 * ("http://127.0.0.1:8/x.pac"), 0 if it parses and is elsewhere (also any
 * non-http scheme such as file:), -1 if it cannot be parsed (no "://", no
 * host). The authority ends at '/', '?', '#' or '\\'. */
int netkind_pac_url_local(const char *url);
/* 1 if two host names have the same last two labels (www.google.com and
 * mail.google.com), i.e. one operator for the agreeing-pair rule. */
int netkind_same_operator(const char *a, const char *b);
/* 1 if a DNS resolver address is on this computer or the local network, so
 * an answer from it proves nothing about the line beyond (a home router's
 * cache answers while the WAN is down): IPv4 0/8, 10/8, 127/8, 172.16/12,
 * 192.168/16, 169.254/16; IPv6 ::, ::1, fc00::/7, fe80::/10, fec0::/10 and
 * IPv4-mapped forms of the above. Carrier CGNAT 100.64/10 is NOT local (the
 * carrier's resolver is beyond the line). family 4 (addr: 4 bytes, network
 * order) or 6 (16 bytes); anything else, or addr NULL, counts as local. */
int netkind_resolver_local(int family, const unsigned char *addr);

#endif
