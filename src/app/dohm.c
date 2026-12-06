/*
 * TurkishDPI - M1, the encrypted-DNS measurement: pure decisions (see dohm.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "dohm.h"
#include "dnswire.h"
#include <string.h>

const char *dohm_why_code(dohm_why_t w) {
    static const char *const C[DOHM_WHY_COUNT] = {
        "ok", "connect", "timeout", "trust", "name", "date", "http", "size", "malformed", "forged", "cancel", "local"
    };
    return (int)w >= 0 && w < DOHM_WHY_COUNT ? C[w] : "?";
}

int dohm_due(unsigned long long now_s, int have, unsigned long long last_s) {
    if (!have) return 1;
    if (now_s < last_s) return 1;                      /* the clock went back: due once */
    return now_s - last_s >= DOHM_INTERVAL_S;
}

int dohm_should_contact(const dohm_gate_t *g) {
    return g && g->enabled && g->gate_ok && !g->parental && g->net_known && g->route && g->due &&
           g->can_store;
}

int dohm_parse_time(const char *s, unsigned long long *out) {
    unsigned long long v = 0;
    int n = 0;
    if (!s || !out) return 0;
    for (; s[n]; n++) {
        unsigned d;
        if (n >= 20 || s[n] < '0' || s[n] > '9') return 0;
        d = (unsigned)(s[n] - '0');
        if (v > (~0ull - d) / 10ull) return 0;          /* would not fit 64 bits */
        v = v * 10ull + d;
    }
    if (!n) return 0;
    *out = v;
    return 1;
}

int dohm_fold(dohm_why_t cf, dohm_why_t gg) {
    if (cf == DOHM_CANCEL || gg == DOHM_CANCEL) return DOHM_TRI_UNKNOWN;
    if (cf == DOHM_OK || gg == DOHM_OK) return DOHM_TRI_YES;
    if (cf == DOHM_LOCAL || gg == DOHM_LOCAL) return DOHM_TRI_UNKNOWN;
    return DOHM_TRI_NO;
}

unsigned long long dohm_retry_stamp(unsigned long long now_s) {
    const unsigned long long back = DOHM_INTERVAL_S - DOHM_RETRY_S;
    return now_s >= back ? now_s - back : 0;
}

void dohm_outcome(dohm_why_t cf, dohm_why_t gg, int streak, unsigned long long now_s, dohm_outcome_t *out) {
    if (!out) return;
    if (streak < 0) streak = 0;
    if (streak > 1) streak = 1;
    out->store = 1;
    out->doh = DOHM_TRI_NO;
    out->dm_s = now_s;
    out->streak = 0;
    if (cf == DOHM_CANCEL || gg == DOHM_CANCEL) {
        out->store = 0;
        out->doh = DOHM_TRI_UNKNOWN;
        out->dm_s = dohm_retry_stamp(now_s);
        out->streak = streak;
        return;
    }
    if (cf == DOHM_OK || gg == DOHM_OK) {
        out->doh = DOHM_TRI_YES;
        return;
    }
    if (cf == DOHM_LOCAL || gg == DOHM_LOCAL) {
        out->doh = DOHM_TRI_UNKNOWN;
        out->streak = streak;
        return;
    }
    if (cf == DOHM_TIMEOUT || gg == DOHM_TIMEOUT) {
        if (streak >= 1) return;                        /* the second in a row: NO */
        out->doh = DOHM_TRI_UNKNOWN;
        out->dm_s = dohm_retry_stamp(now_s);
        out->streak = 1;
        return;
    }
    /* both failed definitely: NO, streak 0 */
}

int dohm_udp_tri(int best) {
    return best >= 0 ? DOHM_TRI_YES : DOHM_TRI_NO;
}

/* winhttp.h values (fixed by the SDK; this file includes no Windows header) */
#define E_TIMEOUT           12002ul
#define E_CANCELLED         12017ul
#define E_CERT_DATE         12037ul
#define E_CERT_CN           12038ul
#define E_INVALID_CA        12045ul
#define E_CERT_REV_FAILED   12057ul
#define E_INVALID_CERT      12169ul
#define E_CERT_REVOKED      12170ul
#define E_SECURE_FAILURE    12175ul
#define E_CERT_WRONG_USAGE  12179ul
#define F_REV_FAILED   0x01ul
#define F_INVALID_CERT 0x02ul
#define F_REVOKED      0x04ul
#define F_INVALID_CA   0x08ul
#define F_CN_INVALID   0x10ul
#define F_DATE_INVALID 0x20ul
#define F_WRONG_USAGE  0x40ul

dohm_why_t dohm_map_error(unsigned long err, unsigned long secflags) {
    const unsigned long trust = F_REV_FAILED | F_INVALID_CERT | F_REVOKED | F_INVALID_CA | F_CN_INVALID | F_WRONG_USAGE;
    switch (err) {
    case E_TIMEOUT:          return DOHM_TIMEOUT;
    case E_CANCELLED:        return DOHM_CANCEL;
    case E_CERT_DATE:        return DOHM_DATE;
    case E_CERT_CN:
    case E_INVALID_CA:
    case E_CERT_REV_FAILED:
    case E_INVALID_CERT:
    case E_CERT_REVOKED:
    case E_CERT_WRONG_USAGE: return DOHM_TRUST;
    case E_SECURE_FAILURE:
        if (secflags & trust) return DOHM_TRUST;        /* a refused chain outranks its dates */
        if (secflags & F_DATE_INVALID) return DOHM_DATE;
        return DOHM_CONNECT;                            /* a TLS channel error, no certificate verdict */
    default:
        return DOHM_CONNECT;
    }
}

dohm_why_t dohm_check_response(unsigned long status, const unsigned char *body, size_t len) {
    dnsw_status_t s;
    if (status != 200) return DOHM_HTTP;
    if (len > DOHM_BODY_CAP) return DOHM_SIZE;
    if (!body) return DOHM_MALFORMED;
    s = dnsw_check_answer(body, (int)len, 0, DOHM_QNAME, NULL, 0, NULL);
    if (s == DNSW_OK) return DOHM_OK;
    if (s == DNSW_FORGED) return DOHM_FORGED;
    return DOHM_MALFORMED;
}

static int lc(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

int dohm_ctype_ok(const char *v, size_t len) {
    static const char want[] = "application/dns-message";
    const size_t wl = sizeof(want) - 1;
    size_t i = 0, k;
    if (!v) return 0;
    while (i < len && (v[i] == ' ' || v[i] == '\t')) i++;
    if (len - i < wl) return 0;
    for (k = 0; k < wl; k++)
        if (lc((unsigned char)v[i + k]) != want[k]) return 0;
    i += wl;
    while (i < len && (v[i] == ' ' || v[i] == '\t')) i++;
    return i == len || v[i] == ';';
}

/* ---------- the certificate name ---------- */

static int host_char(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

/* exact, ASCII case-insensitive; pat may hold anything (checked here) */
static int eq_ci(const unsigned char *pat, size_t len, const char *want, size_t wl) {
    if (len != wl) return 0;
    for (size_t i = 0; i < len; i++) {
        if (!host_char(pat[i])) return 0;
        if (lc(pat[i]) != lc((unsigned char)want[i])) return 0;
    }
    return 1;
}

int dohm_name_match(const unsigned char *pat, size_t len, const char *want) {
    size_t wl, dot = 0, dots = 0;
    if (!pat || !want || len == 0) return 0;
    wl = strlen(want);
    if (wl == 0 || len > 253) return 0;
    if (pat[0] != '*') return eq_ci(pat, len, want, wl);
    /* "*.rest": '*' is the whole left-most label, rest has two labels or more */
    if (len < 4 || pat[1] != '.') return 0;
    for (size_t i = 2; i < len; i++) {
        if (pat[i] == '.') dots++;
        if (!host_char(pat[i])) return 0;              /* a second '*', NUL, anything else */
    }
    if (dots < 1 || pat[len - 1] == '.' || pat[2] == '.') return 0;
    /* want = <one non-empty label> "." rest */
    while (dot < wl && want[dot] != '.') dot++;
    if (dot == 0 || dot >= wl) return 0;
    return eq_ci(pat + 2, len - 2, want + dot + 1, wl - dot - 1);
}

/*
 * DER, read forwards only. One TLV at m[*off] inside [0, end): the tag (one
 * byte; the high-tag form is refused), the value's offset and length.
 * Definite lengths only, at most 4 length bytes. Every index is checked
 * against end before it is used.
 */
typedef struct {
    unsigned tag;
    size_t val, len;
} tlv_t;

static int tlv_next(const unsigned char *m, size_t end, size_t *off, tlv_t *t) {
    size_t p = *off, l;
    unsigned b;
    if (p >= end || end - p < 2) return 0;
    t->tag = m[p];
    if ((t->tag & 0x1Fu) == 0x1Fu) return 0;
    b = m[p + 1];
    p += 2;
    if (b < 0x80) {
        l = b;
    } else {
        unsigned n = b & 0x7Fu;
        if (n == 0 || n > 4 || end - p < n) return 0;
        l = 0;
        for (unsigned i = 0; i < n; i++) l = (l << 8) | m[p + i];
        p += n;
    }
    if (l > end - p) return 0;
    t->val = p;
    t->len = l;
    *off = p + l;
    return 1;
}

/* the TLV at *off must carry `tag` */
static int tlv_want(const unsigned char *m, size_t end, size_t *off, unsigned tag, tlv_t *t) {
    return tlv_next(m, end, off, t) && t->tag == tag;
}

/* OIDs (contents only) */
static const unsigned char OID_SAN[] = { 0x55, 0x1D, 0x11 };   /* 2.5.29.17 */
static const unsigned char OID_CN[] = { 0x55, 0x04, 0x03 };    /* 2.5.4.3   */

static int oid_is(const unsigned char *m, const tlv_t *t, const unsigned char *oid, size_t n) {
    return t->tag == 0x06 && t->len == n && memcmp(m + t->val, oid, n) == 0;
}

/* The common names of the subject Name at [val, val+len): returns the count
 * and the last one's offset/length in *cn (any count other than 1 is never
 * matched). -1 if the Name does not parse. */
static int subject_cns(const unsigned char *m, const tlv_t *name, tlv_t *cn) {
    size_t off = name->val, end = name->val + name->len;
    int count = 0;
    while (off < end) {
        tlv_t rdn;
        size_t ro, re;
        if (!tlv_want(m, end, &off, 0x31, &rdn)) return -1;          /* SET OF */
        ro = rdn.val;
        re = rdn.val + rdn.len;
        while (ro < re) {
            tlv_t atv, oid, val;
            size_t ao, ae;
            if (!tlv_want(m, re, &ro, 0x30, &atv)) return -1;        /* SEQUENCE */
            ao = atv.val;
            ae = atv.val + atv.len;
            if (!tlv_next(m, ae, &ao, &oid) || !tlv_next(m, ae, &ao, &val)) return -1;
            if (oid_is(m, &oid, OID_CN, sizeof(OID_CN))) {
                count++;
                /* PrintableString, UTF8String, IA5String, T61String: bytes as
                 * they are (non-ASCII never matches); BMP / Universal never */
                if (val.tag == 0x13 || val.tag == 0x0C || val.tag == 0x16 || val.tag == 0x14) *cn = val;
                else memset(cn, 0, sizeof(*cn));
            }
        }
    }
    return count;
}

int dohm_cert_name_ok(const unsigned char *der, size_t len, const char *want) {
    tlv_t cert, tbs, t, subject, san, cn;
    size_t off = 0, end, toff;
    int nsan = 0, cns;

    memset(&san, 0, sizeof(san));
    memset(&cn, 0, sizeof(cn));
    if (!der || !want || !*want) return 0;
    if (!tlv_want(der, len, &off, 0x30, &cert)) return 0;
    end = cert.val + cert.len;
    off = cert.val;
    if (!tlv_want(der, end, &off, 0x30, &tbs)) return 0;
    end = tbs.val + tbs.len;
    toff = tbs.val;
    /* [0] version (optional), serial, signature, issuer, validity, subject,
     * subjectPublicKeyInfo, [1] [2] unique ids (optional), [3] extensions */
    if (!tlv_next(der, end, &toff, &t)) return 0;
    if (t.tag == 0xA0 && !tlv_next(der, end, &toff, &t)) return 0;
    if (t.tag != 0x02) return 0;                                      /* serial */
    if (!tlv_want(der, end, &toff, 0x30, &t)) return 0;               /* signature */
    if (!tlv_want(der, end, &toff, 0x30, &t)) return 0;               /* issuer */
    if (!tlv_want(der, end, &toff, 0x30, &t)) return 0;               /* validity */
    if (!tlv_want(der, end, &toff, 0x30, &subject)) return 0;
    if (!tlv_want(der, end, &toff, 0x30, &t)) return 0;               /* subjectPublicKeyInfo */
    while (toff < end) {
        if (!tlv_next(der, end, &toff, &t)) return 0;
        if (t.tag == 0x81 || t.tag == 0x82) continue;                 /* unique ids */
        if (t.tag != 0xA3) return 0;
        {
            tlv_t exts, ext, oid, v;
            size_t eo = t.val, ee = t.val + t.len, xo, xe;
            if (!tlv_want(der, ee, &eo, 0x30, &exts)) return 0;
            xo = exts.val;
            xe = exts.val + exts.len;
            while (xo < xe) {
                size_t io, ie;
                if (!tlv_want(der, xe, &xo, 0x30, &ext)) return 0;
                io = ext.val;
                ie = ext.val + ext.len;
                if (!tlv_want(der, ie, &io, 0x06, &oid)) return 0;
                if (!tlv_next(der, ie, &io, &v)) return 0;
                if (v.tag == 0x01 && !tlv_next(der, ie, &io, &v)) return 0;   /* critical */
                if (v.tag != 0x04) return 0;                                  /* extnValue */
                if (oid_is(der, &oid, OID_SAN, sizeof(OID_SAN))) {
                    nsan++;
                    san = v;
                }
            }
        }
    }
    if (nsan > 1) return 0;
    if (nsan == 1) {
        /* GeneralNames ::= SEQUENCE OF GeneralName; dNSName is [2] IA5String */
        tlv_t names, gn;
        size_t go = san.val, ge = san.val + san.len, no, ne;
        int match = 0;
        if (!tlv_want(der, ge, &go, 0x30, &names) || go != ge) return 0;
        no = names.val;
        ne = names.val + names.len;
        while (no < ne) {
            if (!tlv_next(der, ne, &no, &gn)) return 0;
            if (gn.tag != 0x82) continue;
            if (dohm_name_match(der + gn.val, gn.len, want)) match = 1;
        }
        return match;              /* any SAN extension: never the CN (dohm.h) */
    }
    cns = subject_cns(der, &subject, &cn);
    if (cns != 1 || cn.len == 0) return 0;
    return dohm_name_match(der + cn.val, cn.len, want);
}
