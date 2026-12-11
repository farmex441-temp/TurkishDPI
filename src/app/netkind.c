/*
 * TurkishDPI - network kind verdict and its pure helpers (see netkind.h).
 */
#include <string.h>
#include "netkind.h"

/* ---------- the verdict ---------- */

typedef struct {
    int n, n_ok, n_local, n_poison, n_date, n_odd, pair;
    int all_conn_fail;            /* every site failed at connect / time-out / reset level */
} nk_sum_t;

/* certificate errors that say "Windows does not trust this chain": an
 * interceptor whose root is not installed always produces UNKNOWN_CA. A
 * name, date, usage or revocation error alone says nothing about who signed
 * it (a valid public certificate for another name, e.g. an ISP's "quota
 * exceeded" redirect on a machine without the root list). */
#define NK_TRUST_FLAGS (DIAG_CERT_UNKNOWN_CA | DIAG_CERT_INVALID)

/* A site that may take part in an agreeing pair: its leaf issuer is known
 * and either Windows refused the certificate for trust reasons, or it
 * answered over a FOREIGN root. A PUBLIC root never takes part. */
static int pair_candidate(const nk_site_t *s) {
    if (s->issuer_id == 0 || s->root == NK_ROOT_PUBLIC || s->root == NK_ROOT_AV) return 0;
    if (s->https == DIAG_HTTPS_CERT) return (s->cert_flags & NK_TRUST_FLAGS) != 0;
    return s->https == DIAG_HTTPS_OK && s->root == NK_ROOT_FOREIGN;
}

static void summarise(const netkind_facts_t *f, nk_sum_t *m) {
    int n = f->nctl;
    memset(m, 0, sizeof(*m));
    if (n < 0) n = 0;
    if (n > NETKIND_MAX_CTL) n = NETKIND_MAX_CTL;
    m->n = n;
    m->all_conn_fail = n > 0;
    for (int i = 0; i < n; i++) {
        const nk_site_t *s = &f->ctl[i];
        if (s->https == DIAG_HTTPS_OK) m->n_ok++;
        if (s->root == NK_ROOT_AV) m->n_local++;
        if (s->dns_poison) m->n_poison++;
        if (s->https == DIAG_HTTPS_CERT && (s->cert_flags & DIAG_CERT_DATE)) m->n_date++;
        /* what the 2.2.0 draft rule would have called interception: kept as a
         * report-only hint */
        if ((s->https == DIAG_HTTPS_OK && s->root == NK_ROOT_FOREIGN) ||
            (s->https == DIAG_HTTPS_CERT && s->root != NK_ROOT_PUBLIC && s->root != NK_ROOT_AV))
            m->n_odd++;
        if (s->https != DIAG_HTTPS_CONNECT && s->https != DIAG_HTTPS_TIMEOUT && s->https != DIAG_HTTPS_RESET)
            m->all_conn_fail = 0;
        for (int j = 0; j < i; j++)
            if (pair_candidate(s) && pair_candidate(&f->ctl[j]) && s->issuer_id == f->ctl[j].issuer_id &&
                s->op != f->ctl[j].op)
                m->pair = 1;
    }
}

netkind_t netkind_classify(const netkind_facts_t *f) {
    nk_sum_t m;
    summarise(f, &m);
    /* 1. a login page: it also answers HTTPS with its own certificate */
    if (f->captive == NK_CAPTIVE_PORTAL && m.n_ok == 0)
        return NET_CAPTIVE;
    /* 2. certificates refused for their dates: on two control sites, or on
     *    one while the clock is known to be off (one site alone with no Date
     *    header anywhere is just one expired certificate) */
    if (m.n_date >= 2 && f->clock != NK_CLOCK_OK)
        return NET_CLOCK;
    if (m.n_date >= 1 && f->clock == NK_CLOCK_OFF)
        return NET_CLOCK;
    /* 3. an agreeing pair: two operators' sites signed by the same issuer
     *    that Windows does not trust (or that ends in a foreign root). An
     *    undetected captive portal that answers every HTTPS site with one
     *    self-signed certificate lands here too - accepted: no method can
     *    help before the login, and the caller re-checks later. */
    if (m.n >= NETKIND_MIN_CTL_INTERCEPT && m.pair && m.n_poison == 0 && m.n_local == 0)
        return NET_MANAGED_INTERCEPT;
    /* 4. local security / filter software re-signs HTTPS: an ordinary network */
    if (m.n_local > 0)
        return NET_INTERCEPT_LOCAL_AV;
    /* 5. a proxy is configured, the network demonstrably carries traffic, and
     *    every direct connection to two or more control sites failed at the
     *    connection level (a name failure alone does not count) */
    if ((f->proxy_manual || f->proxy_pac) && f->net_up && m.n >= 2 && m.all_conn_fail)
        return NET_MANAGED_PROXY;
    if (m.n_ok > 0)
        return NET_OPEN;
    return NET_UNKNOWN;
}

unsigned netkind_hint(const netkind_facts_t *f) {
    nk_sum_t m;
    netkind_t k = netkind_classify(f);
    unsigned h = 0;
    summarise(f, &m);
    if (m.n_odd > 0 && k != NET_MANAGED_INTERCEPT && k != NET_INTERCEPT_LOCAL_AV && k != NET_CAPTIVE &&
        k != NET_CLOCK)
        h |= NK_HINT_CERT_ODD;
    if ((f->proxy_manual || f->proxy_pac) && k != NET_MANAGED_PROXY && m.n_ok == 0)
        h |= NK_HINT_PROXY_UNPROVEN;
    if (f->proxy_unknown)
        h |= NK_HINT_PROXY_UNPARSED;
    return h;
}

const char *netkind_code(netkind_t k) {
    switch (k) {
    case NET_UNKNOWN:            return "unknown";
    case NET_OPEN:               return "open";
    case NET_CAPTIVE:            return "captive";
    case NET_CLOCK:              return "clock";
    case NET_INTERCEPT_LOCAL_AV: return "local_filter";
    case NET_MANAGED_INTERCEPT:  return "managed_intercept";
    case NET_MANAGED_PROXY:      return "managed_proxy";
    }
    return "?";
}

int netkind_managed(netkind_t k) {
    return k == NET_MANAGED_INTERCEPT || k == NET_MANAGED_PROXY;
}

unsigned netkind_allowed(netkind_t k) {
    switch (k) {
    case NET_MANAGED_INTERCEPT:
    case NET_MANAGED_PROXY:
        return 0;
    case NET_CAPTIVE:
    case NET_CLOCK:
        return NK_ALLOW_ENGINE | NK_ALLOW_PROXY_REPAIR;
    default:
        return NK_ALLOW_ALL;
    }
}

/* ---------- local security / filter software ---------- */

static const struct {
    const char *vendor;
    const char *pat[4];        /* whole-word patterns, lower case, NULL-terminated */
} AV[] = {
    { "kaspersky",   { "kaspersky", NULL } },
    { "eset",        { "eset", NULL } },
    { "avast",       { "avast", NULL } },
    { "avg",         { "avg", NULL } },
    { "bitdefender", { "bitdefender", NULL } },
    { "norton",      { "norton", "gen digital", NULL } },     /* not "symantec": mostly corporate gateways */
    { "mcafee",      { "mcafee", NULL } },
    { "sophos_home", { "sophos home", NULL } },   /* not plain "sophos": its firewalls intercept */
    { "drweb",       { "dr.web", "drweb", "doctor web", NULL } },
    { "gdata",       { "g data", "gdata", NULL } },
    { "trendmicro",  { "trend micro", "trendmicro", NULL } },
    { "fsecure",     { "f-secure", "withsecure", NULL } },
    { "avira",       { "avira", NULL } },
    { "adguard",     { "adguard", NULL } },
    { "qustodio",    { "qustodio", NULL } },
    { "netnanny",    { "net nanny", "netnanny", NULL } },
    { "comodo",      { "comodo", "xcitium", NULL } },
    { "panda",       { "panda security", "panda", NULL } },
};
#define AV_N ((int)(sizeof(AV) / sizeof(AV[0])))

static int lc(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int alnum(int c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* pat (lower case) as a whole word anywhere in s */
static int word_in(const char *s, size_t n, const char *pat) {
    size_t m = strlen(pat);
    if (m == 0 || m > n) return 0;
    for (size_t i = 0; i + m <= n; i++) {
        size_t k = 0;
        if (i > 0 && alnum((unsigned char)s[i - 1])) continue;
        while (k < m && lc((unsigned char)s[i + k]) == (unsigned char)pat[k]) k++;
        if (k < m) continue;
        if (i + m < n && alnum((unsigned char)s[i + m])) continue;
        return 1;
    }
    return 0;
}

int netkind_av_match(const char *name) {
    size_t n;
    if (!name) return -1;
    n = strlen(name);
    for (int v = 0; v < AV_N; v++)
        for (int p = 0; AV[v].pat[p]; p++)
            if (word_in(name, n, AV[v].pat[p])) return v;
    return -1;
}

const char *netkind_av_name(int index) {
    return index >= 0 && index < AV_N ? AV[index].vendor : NULL;
}

int netkind_av_count(void) {
    return AV_N;
}

/* ---------- HTTP Date ---------- */

static const char *const MON[12] = { "jan", "feb", "mar", "apr", "may", "jun",
                                     "jul", "aug", "sep", "oct", "nov", "dec" };

/* days since 1970-01-01 of a civil date (proleptic Gregorian) */
static long long days_from_civil(long long y, int m, int d) {
    long long era, yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static int mdays(int y, int m) {
    static const int dm[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return dm[m - 1];
}

/* cursor helpers: every one stops at the terminating zero */
static void skip_sp(const char **p) {
    while (**p == ' ') (*p)++;
}

/* exactly `min`..`max` digits */
static int digits(const char **p, int min, int max, int *out) {
    int n = 0, v = 0;
    while (n < max && **p >= '0' && **p <= '9') {
        v = v * 10 + (**p - '0');
        (*p)++;
        n++;
    }
    if (n < min) return 0;
    if (**p >= '0' && **p <= '9') return 0;      /* more digits than allowed */
    *out = v;
    return 1;
}

static int month(const char **p, int *out) {
    char m[3];
    for (int i = 0; i < 3; i++) {
        if (!(*p)[i]) return 0;
        m[i] = (char)lc((unsigned char)(*p)[i]);
    }
    for (int i = 0; i < 12; i++)
        if (m[0] == MON[i][0] && m[1] == MON[i][1] && m[2] == MON[i][2]) {
            *p += 3;
            *out = i + 1;
            return 1;
        }
    return 0;
}

static int lit(const char **p, char c) {
    if (**p != c) return 0;
    (*p)++;
    return 1;
}

static int hms(const char **p, int *h, int *mi, int *s) {
    return digits(p, 2, 2, h) && lit(p, ':') && digits(p, 2, 2, mi) && lit(p, ':') && digits(p, 2, 2, s);
}

static int gmt(const char **p) {
    if (lc((unsigned char)(*p)[0]) != 'g' || lc((unsigned char)(*p)[1]) != 'm' ||
        lc((unsigned char)(*p)[2]) != 't')
        return 0;
    *p += 3;
    return 1;
}

int netkind_http_date(const char *s, long long *out) {
    const char *p;
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0, ok = 0;
    size_t len = 0;

    if (!s || !out) return 0;
    while (len <= 64 && s[len]) len++;
    if (len > 64 || len < 20) return 0;
    p = s;
    skip_sp(&p);
    /* the day name: letters only, then ',' (IMF / RFC 850) or ' ' (asctime) */
    {
        int n = 0;
        while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) { p++; n++; }
        if (n < 3 || n > 9) return 0;
    }
    if (*p == ',') {
        p++;
        skip_sp(&p);
        if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9' && p[2] == '-') {
            /* RFC 850: 06-Nov-94 08:49:37 GMT */
            int yy = 0;
            ok = digits(&p, 2, 2, &d) && lit(&p, '-') && month(&p, &mo) && lit(&p, '-') &&
                 digits(&p, 2, 2, &yy);
            if (ok) y = yy < 70 ? 2000 + yy : 1900 + yy;
        } else {
            /* IMF-fixdate: 06 Nov 1994 08:49:37 GMT (a one-digit day is tolerated) */
            ok = digits(&p, 1, 2, &d) && lit(&p, ' ') && month(&p, &mo) && lit(&p, ' ') &&
                 digits(&p, 4, 4, &y);
        }
        ok = ok && lit(&p, ' ') && hms(&p, &h, &mi, &se);
        if (ok) {
            skip_sp(&p);
            ok = gmt(&p);
        }
    } else if (*p == ' ') {
        /* asctime: Nov  6 08:49:37 1994 */
        p++;
        ok = month(&p, &mo) && lit(&p, ' ');
        if (ok) {
            skip_sp(&p);
            ok = digits(&p, 1, 2, &d) && lit(&p, ' ') && hms(&p, &h, &mi, &se) && lit(&p, ' ') &&
                 digits(&p, 4, 4, &y);
        }
    }
    if (!ok) return 0;
    skip_sp(&p);
    if (*p) return 0;                                  /* trailing junk */
    if (y < 1970 || y > 9999 || mo < 1 || mo > 12 || d < 1 || d > mdays(y, mo) ||
        h > 23 || mi > 59 || se > 60)
        return 0;
    *out = days_from_civil(y, mo, d) * 86400LL + h * 3600LL + mi * 60LL + se;
    return 1;
}

nk_clock_t netkind_clock(long long server_unix, long long local_unix) {
    long long d = server_unix - local_unix;
    if (d < 0) d = -d;
    return d > NETKIND_CLOCK_MAX_SKEW ? NK_CLOCK_OFF : NK_CLOCK_OK;
}

/* ---------- proxy settings ---------- */

/* host (n characters, no brackets) names this computer */
static int host_local(const char *h, size_t n) {
    static const char lh[] = "localhost";
    if (n == 9) {
        size_t i = 0;
        while (i < 9 && lc((unsigned char)h[i]) == lh[i]) i++;
        if (i == 9) return 1;
    }
    if (n == 3 && h[0] == ':' && h[1] == ':' && h[2] == '1') return 1;
    /* 127.x.y.z, strictly dotted decimal */
    if (n >= 7 && n <= 15 && h[0] == '1' && h[1] == '2' && h[2] == '7' && h[3] == '.') {
        int parts = 1, len = 0;                 /* fields after "127." */
        for (size_t i = 4; i < n; i++) {
            if (h[i] == '.') {
                if (len == 0) return 0;
                parts++;
                len = 0;
            } else if (h[i] >= '0' && h[i] <= '9') {
                if (++len > 3) return 0;
            } else {
                return 0;
            }
        }
        return parts == 3 && len > 0;
    }
    return 0;
}

/* the authority of a URL / proxy entry ends at any of these */
static int auth_end(char c) {
    return c == '/' || c == '?' || c == '#' || c == '\\';
}

/* the host part of "[scheme=][scheme://][user@]host[:port][/...]" in [b, e)
 * ("scheme=" only when proxy_entry): 1 local, 0 elsewhere, -1 no host.
 * The authority ends at '/', '?', '#' or '\\': an '@' after one of them is
 * not a user part ("http://evil.com?@127.0.0.1/" names evil.com). */
static int entry_local(const char *b, const char *e, int proxy_entry) {
    const char *q, *h, *he;
    for (q = b; proxy_entry && q < e; q++)
        if (*q == '=') { b = q + 1; break; }
    for (q = b; q + 2 < e; q++)
        if (q[0] == ':' && q[1] == '/' && q[2] == '/') { b = q + 3; break; }
    for (q = b; q < e && !auth_end(*q); q++)
        if (*q == '@') b = q + 1;
    if (b >= e) return -1;
    if (*b == '[') {
        h = b + 1;
        for (he = h; he < e && *he != ']'; he++) {}
        if (he >= e) return -1;
    } else {
        h = b;
        for (he = h; he < e && *he != ':' && !auth_end(*he); he++) {}
    }
    if (he == h) return -1;
    return host_local(h, (size_t)(he - h));
}

int netkind_proxy_list_local(const char *list) {
    const char *p = list;
    int seen = 0, remote = 0;
    if (!list) return -1;
    /* every entry is looked at: one unparseable entry makes the whole list
     * unparseable, wherever it stands */
    while (*p) {
        const char *b, *e;
        int r;
        while (*p == ';' || *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        b = p;
        while (*p && *p != ';' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
        e = p;
        r = entry_local(b, e, 1);
        if (r < 0) return -1;
        if (r == 0) remote = 1;
        seen = 1;
    }
    if (!seen) return -1;
    return remote ? 0 : 1;
}

int netkind_pac_url_local(const char *url) {
    const char *e, *q;
    int has = 0;
    if (!url) return -1;
    for (e = url; *e && *e != ' ' && *e != '\t'; e++) {}
    for (q = url; q + 2 < e; q++)
        if (q[0] == ':' && q[1] == '/' && q[2] == '/') { has = 1; break; }
    if (!has) return -1;
    /* only http(s) URLs can name this computer; file: and the rest are elsewhere */
    if (!(lc((unsigned char)url[0]) == 'h' && lc((unsigned char)url[1]) == 't' &&
          lc((unsigned char)url[2]) == 't' && lc((unsigned char)url[3]) == 'p'))
        return 0;
    return entry_local(url, e, 0);
}

/* ---------- operators ---------- */

/* the last two labels of a host name, [*b, *e) */
static int last_two(const char *h, const char **b, const char **e) {
    size_t n;
    int dots = 0;
    if (!h) return 0;
    n = strlen(h);
    while (n > 0 && h[n - 1] == '.') n--;              /* trailing root dot */
    if (n == 0) return 0;
    *e = h + n;
    *b = h;
    for (size_t i = n; i > 0; i--)
        if (h[i - 1] == '.' && ++dots == 2) { *b = h + i; break; }
    return 1;
}

int netkind_same_operator(const char *a, const char *b) {
    const char *ab, *ae, *bb, *be;
    if (!last_two(a, &ab, &ae) || !last_two(b, &bb, &be)) return 0;
    if (ae - ab != be - bb) return 0;
    for (const char *p = ab, *q = bb; p < ae; p++, q++)
        if (lc((unsigned char)*p) != lc((unsigned char)*q)) return 0;
    return 1;
}

/* ---------- resolvers ---------- */

static int v4_local(const unsigned char *a) {
    return a[0] == 0 ||                                   /* 0/8: unspecified */
           a[0] == 10 ||                                  /* 10/8 */
           a[0] == 127 ||                                 /* 127/8 */
           (a[0] == 172 && (a[1] & 0xF0) == 16) ||        /* 172.16/12 */
           (a[0] == 192 && a[1] == 168) ||                /* 192.168/16 */
           (a[0] == 169 && a[1] == 254);                  /* 169.254/16 */
}

int netkind_resolver_local(int family, const unsigned char *addr) {
    if (!addr) return 1;
    if (family == 4) return v4_local(addr);
    if (family == 6) {
        static const unsigned char mapped[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF };
        int zero = 1;
        for (int i = 0; i < 15; i++)
            if (addr[i]) { zero = 0; break; }
        if (zero && addr[15] <= 1) return 1;              /* :: and ::1 */
        if (memcmp(addr, mapped, 12) == 0) return v4_local(addr + 12);
        if ((addr[0] & 0xFE) == 0xFC) return 1;           /* fc00::/7 ULA */
        if (addr[0] == 0xFE && (addr[1] & 0xC0) == 0x80) return 1;   /* fe80::/10 link-local */
        if (addr[0] == 0xFE && (addr[1] & 0xC0) == 0xC0) return 1;   /* fec0::/10 site-local (Windows'
                                                                        fec0:0:0:ffff::1-3 defaults) */
        return 0;
    }
    return 1;
}
