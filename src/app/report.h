/*
 * TurkishDPI - the diagnostic report ("Raporu kopyala"), pure part.
 *
 * A friend on another network (a school, another ISP) copies this text and
 * sends it to the developer, who can tell from it what kind of network it is
 * and why sites do not open. The one guarantee that matters more than any
 * feature: the text can never identify the person, the machine or the network.
 *
 * How that is kept (docs/GELISTIRME-PLANI-V3.md 2.4, package F1):
 *  - the report is built from report_in_t, a whitelist of numbers, flags,
 *    enums and indexes into fixed tables. There is no text field at all, so
 *    nothing the user, the network or the machine wrote can reach the output;
 *  - every integer is clamped before it is printed, an enum or index outside
 *    its table prints as "?", counts and times are printed as buckets;
 *  - report_selfcheck is DEFENCE IN DEPTH, not a parser: a heuristic filter
 *    that rejects address-, path-, mail-, host-name- and identifier-like text
 *    and long digit/hex runs. It cannot recognise every possible identifier;
 *    the guarantee comes from the struct having no free text, and every
 *    change must keep it that way (never add a char array or a pointer).
 *    report_build runs it on its own output and returns a fixed fallback
 *    report if it ever fails.
 *
 * CALLER CONTRACT: zero the whole struct first (memset), then fill what is
 * known. Every enum-like field is defined so that 0 means "unknown / none"
 * and prints that; a fact is only claimed when the caller set it. Fields
 * stored as "value + 1" are marked below.
 * Pure C (no Win32), tested in tests/report_test.c. Nothing here sends or
 * stores anything: the caller shows the text and copies it only when the
 * user presses the button.
 */
#ifndef TURKISHDPI_REPORT_H
#define TURKISHDPI_REPORT_H

#include <stddef.h>

#define REPORT_MAX            4096   /* a buffer this big always fits the whole report */
#define REPORT_LINE_MAX       78     /* longest line, without the CR LF */
#define REPORT_MAX_CTL        4      /* control sites (netkind.h NETKIND_MAX_CTL) */
#define REPORT_MAX_METHODS    16
#define REPORT_MAX_TARGETS    6
#define REPORT_MAX_USER_SITES 8

/* architecture */
enum { REPORT_ARCH_UNKNOWN = 0, REPORT_ARCH_X64 = 1, REPORT_ARCH_X86 = 2 };

/* The app's state; the wiring maps its own states to these. */
enum {
    REPORT_STATE_OTHER = 0,
    REPORT_STATE_STARTING,
    REPORT_STATE_SCANNING,
    REPORT_STATE_ACTIVE,
    REPORT_STATE_PARTIAL,
    REPORT_STATE_STANDBY,
    REPORT_STATE_PAUSED,
    REPORT_STATE_ERROR,
    REPORT_STATE_OFFLINE,
    REPORT_STATE_NOT_HERE      /* "Bu ağda çalışmıyor" (managed network) */
};

enum { REPORT_MODE_UNKNOWN = 0, REPORT_MODE_AUTO = 1, REPORT_MODE_MANUAL = 2 };

/* yes / no / unknown for the tri-state fields; 0 = unknown */
enum { REPORT_TRI_UNKNOWN = 0, REPORT_TRI_NO = 1, REPORT_TRI_YES = 2 };

/* provider label (index into a fixed table in report.c; never an address) */
enum {
    REPORT_PROV_UNKNOWN = 0,
    REPORT_PROV_TURK_TELEKOM,
    REPORT_PROV_TURKCELL,
    REPORT_PROV_VODAFONE,
    REPORT_PROV_TURKNET,
    REPORT_PROV_KABLONET,
    REPORT_PROV_OTHER,
    REPORT_PROV_COUNT
};

/* one built-in target's result with the running method */
enum { REPORT_RES_NOT_TRIED = 0, REPORT_RES_OK = 1, REPORT_RES_FAIL = 2 };

/* what the last site test came to */
enum {
    REPORT_OUT_NONE = 0,
    REPORT_OUT_OPENED,         /* opened with a method */
    REPORT_OUT_NOT_BYPASSABLE,
    REPORT_OUT_NOT_FOUND,
    REPORT_OUT_CANCELLED
};

typedef struct {
    int seen;                  /* 1 = this slot holds a result; 0 prints "bilinmiyor" */
    int https;                 /* diag_https_t                              */
    unsigned cert_flags;       /* DIAG_CERT_* bits                          */
    int root;                  /* nk_root_t: none/public/local filter/foreign/unknown */
    int dns_poison;            /* flag                                      */
    int issuer_group;          /* 0 = no certificate seen; sites with the same
                                  leaf issuer carry the same number 1, 2, ...
                                  in order of appearance (never the hash)   */
} report_site_t;

typedef struct {
    int index;                 /* preset index (presets.h), 0..63           */
    int cls;                   /* LEARN_CLASS_WORKED / NONE / FAILED        */
    int trials, ok;            /* printed as buckets only                   */
    int ms;                    /* smoothed set-up time, <= 0 = unknown      */
} report_method_t;

typedef struct {
    int result;                /* REPORT_RES_*                              */
    int ms;                    /* <= 0 = unknown                            */
} report_target_t;

typedef struct {
    /* program and machine */
    int ver_major, ver_minor, ver_patch;
    int arch;                  /* REPORT_ARCH_* (0 = unknown)               */
    int win_major, win_minor, win_build;
    int elevated;              /* running elevated as the same user         */

    /* state */
    int state;                 /* REPORT_STATE_*                            */
    int reason;                /* reason code 0..63                         */
    int mode;                  /* REPORT_MODE_* (0 = unknown)               */
    int paused;

    /* network kind (netkind.h) */
    int netkind;               /* netkind_t                                 */
    unsigned hint_bits;        /* NK_HINT_*                                 */
    int captive;               /* nk_captive_t                              */
    int clock;                 /* nk_clock_t                                */
    int proxy_autodetect, proxy_pac, proxy_manual, proxy_local, proxy_unknown;
    int net_up;
    int nsites;                /* control sites, 0..REPORT_MAX_CTL          */
    report_site_t site[REPORT_MAX_CTL];
    int av_vendor;             /* netkind_av_name index + 1, 0 = none       */
    int provider;              /* REPORT_PROV_*                             */

    /* DNS */
    int dns_hybrid;
    int dns_resolver;          /* presets.h DNS_SERVERS index + 1, 0 = none;
                                  printed as the index, no name             */
    int dns_block_count;       /* learned block addresses: printed as a bucket */
    int dns_forged;            /* REPORT_TRI_*: system resolver forged?     */
    int udp_clean_ok;          /* REPORT_TRI_*: a clean UDP resolver answered
                                  truthfully in the last DNS measurement (M1) */
    int doh_ok;                /* REPORT_TRI_*: encrypted DNS (DoH) to
                                  Cloudflare or Google worked here (M1)     */

    /* methods on this network */
    int active_method;         /* index running now + 1, 0 = none           */
    int fast_start;            /* fast start used                           */
    int nmethods;              /* 0..REPORT_MAX_METHODS                     */
    report_method_t method[REPORT_MAX_METHODS];

    /* built-in targets, by index */
    int ntargets;              /* 0..REPORT_MAX_TARGETS                     */
    report_target_t target[REPORT_MAX_TARGETS];
    int user_sites;            /* the user's own sites: counts only, 0..8   */
    int user_sites_open;

    /* last site test (never its name) */
    int has_last_test;         /* 0 prints "yok" for the three fields below */
    int last_diag;             /* diag_t (-1 also means none)               */
    int last_https;            /* diag_https_t                              */
    int last_outcome;          /* REPORT_OUT_*                              */

    /* engine */
    int driver_error;          /* last driver error code, 0 = none; printed
                                  only if it is on a fixed list, else "diger" */
    int reset_hops;            /* hops to the blocker's resets, <= 0 = unknown */
    int server_known;
    int lat_with_ms;           /* control-site latency with / without the engine, */
    int lat_without_ms;        /* <= 0 = unknown                            */

    /* settings */
    int payment_protection, autostart, auto_update;
    int watchdog_min;          /* 0 = unknown, else clamped 1..240, printed as a bucket */

    /* relative ages: seconds + 1, 0 = unknown (never an absolute time) */
    int age_last_scan_s;
    int age_last_netchange_s;

    /* added for the wiring of 2.2.0: all tri-state (REPORT_TRI_*) or counts */
    int engine_running;        /* tri                                       */
    int filter_open;           /* tri: the engine printed "Filter activated" */
    int rivals;                /* other DPI tools detected, clamped 0..9, printed 0 / 1 / 2+ */
    int ipv6;                  /* tri: the machine has IPv6 connectivity    */
    int proxy_repaired;        /* tri: a broken system proxy was repaired this session */
    int rescans_1h;            /* rescans in the last hour: 0, 1, 2-5, >5   */
    int managed_override;      /* tri: the user chose "Yine de çalıştır" here */
    int netkind_runs;          /* diagnosis runs that agreed: 0, 1, 2+      */

    /* 3.0.0 (U3d): the engine's counters since it started (its STATS line),
       printed as word buckets only, never as numbers. No payment
       pass-through counter: even as a bucket it would tell the reader that
       bank / payment sites were used. */
    int counters_known;        /* 1 = the engine's first STATS line arrived */
    unsigned long cnt_packets, cnt_https, cnt_http, cnt_dns;

    /* 3.0.0 (L2): tri (REPORT_TRI_*): every built-in test site is unreachable
       on this network, so nothing verifies the running method (home's
       "Doğrulanamıyor"); printed in the Durum section */
    int unverified;
} report_in_t;

/*
 * Builds the report as UTF-8 text with CR LF line endings into out. Returns
 * the length (always NUL-terminated, never more than cap - 1), or -1 when in
 * or out is NULL or cap is 0. A cap of REPORT_MAX or more always holds the
 * whole report; a smaller one cuts it after a whole line and ends with a line
 * that says so (a cap too small even for that gives ""). The text passes
 * report_selfcheck; if it ever did not, a fixed fallback report is returned.
 * Deterministic: the same input gives the same text.
 */
int report_build(const report_in_t *in, char *out, size_t cap);

/*
 * Which full scans count for rescans_1h ("son 1 saatte yeniden tarama"):
 * one started by the watchdog (a confirmed failure, a stale partial state),
 * by a network change (or a wake from sleep), or by the user's "Yeniden
 * tara". Not the start-up scan, a resume, a settings or site-test fallback,
 * and never a scan that only finishes an interrupted one of the same
 * sequence (continued != 0): that is the same rescan, not another.
 */
enum { REPORT_SCAN_OTHER = 0, REPORT_SCAN_WATCHDOG, REPORT_SCAN_NETWORK, REPORT_SCAN_USER };
int report_rescan_counts(int origin, int continued);

/*
 * The anonymity rules, applied to ANY text. Returns 0 when it passes, else:
 *   1 text is NULL
 *   2 a byte that is not allowed (allowed: [A-Za-z0-9 ._+<>()=,:%?-], CR LF
 *     and the twelve Turkish letters, UTF-8, of the fixed headings)
 *   3 backslash or '@'
 *   4 "://"
 *   5 number groups: four or more numbers joined by '.', ',' or '-' (spaces
 *     around the separator allowed), or three or more joined by '.' unless
 *     the line starts with "program: ", "windows: " or "TurkishDPI "
 *   6 MAC or IPv6 fragment: a run of hex digits, ':' and '-' with two or more
 *     separators and groups of at most 4 characters (aa:bb:cc, aa-bb-cc,
 *     aa:bb-cc:dd, fe80::1)
 *   7 digit run too long: 5 or more digits (6 or more on a line that starts
 *     with "windows: ", the Windows build number)
 *  10 host name: letter or digit, '.', letter (example.com); a final dot and
 *     digit '.' digit pass
 *  11 odd token: a letters/digits token of 8+ characters made only of hex
 *     digits with a letter in it, or any all-hex token of 12+; or
 *     UPPERCASE-alnum like DESKTOP-AB12CD3 (2+ capitals, '-', a digit, 10+
 *     characters)
 *   8 control character, or a CR / LF that is not part of CR LF
 *   9 a line longer than REPORT_LINE_MAX bytes
 * Per line the order is 8, 3, 2, 9, then 4, 5, 6, 7, 10, 11; the first failure wins.
 */
int report_selfcheck(const char *text);

#endif
