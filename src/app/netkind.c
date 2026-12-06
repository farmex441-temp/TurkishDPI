/*
 * TurkishDPI - network kind verdict and its pure helpers (see netkind.h).
 */
#include <string.h>
#include "netkind.h"

/* ---------- the verdict ---------- */

static int site_failed(const nk_site_t *s) {
    return s->https != DIAG_HTTPS_OK;
}

netkind_t netkind_classify(const netkind_facts_t *f) {
    int n = f->nctl, n_ok = 0, n_av = 0, n_poison = 0, n_foreign_ok = 0, n_cert_nonpublic = 0;
    int n_date = 0, n_direct_proven = 0;

    if (n < 0) n = 0;
    if (n > NETKIND_MAX_CTL) n = NETKIND_MAX_CTL;
    for (int i = 0; i < n; i++) {
        const nk_site_t *s = &f->ctl[i];
        if (!site_failed(s)) n_ok++;
        if (s->root == NK_ROOT_AV) n_av++;
        if (s->dns_poison) n_poison++;
        if (!site_failed(s) && s->root == NK_ROOT_FOREIGN) n_foreign_ok++;
        if (s->https == DIAG_HTTPS_CERT) {
            if (s->root != NK_ROOT_PUBLIC && s->root != NK_ROOT_AV) n_cert_nonpublic++;
            if (s->cert_flags & DIAG_CERT_DATE) n_date++;
            /* a TLS set-up that reached a public or AV chain went out directly */
            if (s->root == NK_ROOT_PUBLIC || s->root == NK_ROOT_AV) n_direct_proven++;
        }
    }
    /* 1. a login page: it also answers HTTPS with its own certificate */
    if (f->captive == NK_CAPTIVE_PORTAL && n_ok == 0)
        return NET_CAPTIVE;
    /* 2. certificates refused for their dates while the clock is not known good */
    if (n_date > 0 && f->clock != NK_CLOCK_OK)
        return NET_CLOCK;
    /* 3. somebody else's root on the control sites (never on DNS-poisoned
     *    ones: a block page's certificate is not interception) */
    if (n_av == 0 && n_poison == 0) {
        if (n_foreign_ok > 0)
            return NET_MANAGED_INTERCEPT;
        if (n > 0 && n_cert_nonpublic == n)
            return NET_MANAGED_INTERCEPT;
    }
    /* 4. the machine's own antivirus re-signs HTTPS: an ordinary network */
    if (n_av > 0)
        return NET_INTERCEPT_LOCAL_AV;
    /* 5. a proxy is configured and nothing goes out directly */
    if ((f->proxy_manual || f->proxy_pac) && n > 0 && n_ok == 0 && n_direct_proven == 0)
        return NET_MANAGED_PROXY;
    if (n_ok > 0)
        return NET_OPEN;
    return NET_UNKNOWN;
}

const char *netkind_code(netkind_t k) {
    switch (k) {
    case NET_UNKNOWN:            return "unknown";
    case NET_OPEN:               return "open";
    case NET_CAPTIVE:            return "captive";
    case NET_CLOCK:              return "clock";
    case NET_INTERCEPT_LOCAL_AV: return "local_av";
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

/* ---------- antivirus vendors ---------- */

static const struct {
    const char *vendor;
    const char *pat[4];        /* whole-word patterns, lower case, NULL-terminated */
} AV[] = {
    { "kaspersky",   { "kaspersky", NULL } },
    { "eset",        { "eset", NULL } },
    { "avast",       { "avast", NULL } },
    { "avg",         { "avg", NULL } },
    { "bitdefender", { "bitdefender", NULL } },
    { "norton",      { "norton", "symantec", "gen digital", NULL } },
    { "mcafee",      { "mcafee", NULL } },
    { "sophos_home", { "sophos home", NULL } },   /* not plain "sophos": its firewalls intercept */
    { "drweb",       { "dr.web", "drweb", "doctor web", NULL } },
    { "gdata",       { "g data", "gdata", NULL } },
    { "trendmicro",  { "trend micro", "trendmicro", NULL } },
    { "fsecure",     { "f-secure", "withsecure", NULL } },
    { "avira",       { "avira", NULL } },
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

/* the host part of "[scheme=][scheme://][user@]host[:port][/...]" in [b, e)
 * ("scheme=" only when proxy_entry): 1 local, 0 elsewhere, -1 no host */
static int entry_local(const char *b, const char *e, int proxy_entry) {
    const char *q, *h, *he;
    for (q = b; proxy_entry && q < e; q++)
        if (*q == '=') { b = q + 1; break; }
    for (q = b; q + 2 < e; q++)
        if (q[0] == ':' && q[1] == '/' && q[2] == '/') { b = q + 3; break; }
    for (q = b; q < e && *q != '/'; q++)
        if (*q == '@') b = q + 1;
    if (b >= e) return -1;
    if (*b == '[') {
        h = b + 1;
        for (he = h; he < e && *he != ']'; he++) {}
        if (he >= e) return -1;
    } else {
        h = b;
        for (he = h; he < e && *he != ':' && *he != '/' && *he != '?' && *he != '#'; he++) {}
    }
    if (he == h) return -1;
    return host_local(h, (size_t)(he - h));
}

int netkind_proxy_list_local(const char *list) {
    const char *p = list;
    int seen = 0;
    if (!list) return -1;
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
        if (r == 0) return 0;
        seen = 1;
    }
    return seen ? 1 : -1;
}

int netkind_pac_url_local(const char *url) {
    const char *e;
    if (!url) return 0;
    /* only http(s) URLs can name this computer; file: and the rest count as elsewhere */
    if (!((lc((unsigned char)url[0]) == 'h' && lc((unsigned char)url[1]) == 't' &&
           lc((unsigned char)url[2]) == 't' && lc((unsigned char)url[3]) == 'p')))
        return 0;
    for (e = url; *e && *e != ' ' && *e != '\t'; e++) {}
    {
        const char *q;
        int has = 0;
        for (q = url; q + 2 < e; q++)
            if (q[0] == ':' && q[1] == '/' && q[2] == '/') { has = 1; break; }
        if (!has) return 0;
    }
    return entry_local(url, e, 0) == 1;
}
