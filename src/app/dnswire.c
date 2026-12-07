/* TurkishDPI - DNS wire format and host names (pure C, see dnswire.h). */
#include <string.h>
#include "dnswire.h"

int dnsw_build_query(unsigned char *buf, size_t cap, const char *name, unsigned short id) {
    size_t pos = 12, total = 0;
    const char *p = name;
    if (cap < 512 || !*p) return 0;
    memset(buf, 0, 12);
    buf[0] = (unsigned char)(id >> 8);
    buf[1] = (unsigned char)(id & 0xFF);
    buf[2] = 0x01;              /* RD */
    buf[5] = 0x01;              /* QDCOUNT = 1 */
    while (*p) {
        const char *dot = strchr(p, '.');
        size_t l = dot ? (size_t)(dot - p) : strlen(p);
        if (l == 0 || l > 63) return 0;
        total += l + 1;
        if (total > DNSW_MAX_NAME + 1) return 0;
        buf[pos++] = (unsigned char)l;
        for (size_t i = 0; i < l; i++) {
            unsigned char c = (unsigned char)p[i];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '-' || c == '_'))
                return 0;
            buf[pos++] = c;
        }
        p += l;
        if (*p == '.') p++;
    }
    buf[pos++] = 0;
    buf[pos++] = 0; buf[pos++] = 1;   /* QTYPE A */
    buf[pos++] = 0; buf[pos++] = 1;   /* QCLASS IN */
    return (int)pos;
}

int dnsw_skip_name(const unsigned char *m, int len, int off) {
    int total = 0;
    if (!m || off < 0) return -1;
    while (off < len) {
        unsigned char l = m[off];
        if (l == 0) return off + 1;
        if ((l & 0xC0) == 0xC0) {
            int target;
            if (off + 2 > len) return -1;
            target = ((l & 0x3F) << 8) | m[off + 1];
            if (target >= off) return -1;          /* forward or self: loop */
            return off + 2;
        }
        if (l & 0xC0) return -1;                   /* reserved label types */
        total += l + 1;
        if (total > 255 || off + 1 + l >= len) return -1;
        off += l + 1;
    }
    return -1;
}

int dnsw_read_name(const unsigned char *m, int len, int off, char *out, int cap) {
    int end = -1, jumps = 0, n = 0, total = 0;
    if (!m || !out || cap < 1 || off < 0) return -1;
    for (;;) {
        unsigned char l;
        if (off >= len) return -1;
        l = m[off];
        if (l == 0) {
            if (end < 0) end = off + 1;
            break;
        }
        if ((l & 0xC0) == 0xC0) {
            int target;
            if (off + 2 > len) return -1;
            target = ((l & 0x3F) << 8) | m[off + 1];
            if (end < 0) end = off + 2;
            if (target >= off || ++jumps > 16) return -1;
            off = target;
            continue;
        }
        if (l & 0xC0) return -1;
        total += l + 1;
        if (total > 255 || off + 1 + l >= len) return -1;
        if (n + (n ? 1 : 0) + l + 1 > cap) return -1;
        if (n) out[n++] = '.';
        for (int i = 0; i < l; i++) {
            unsigned char c = m[off + 1 + i];
            out[n++] = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
        }
        off += l + 1;
    }
    out[n] = 0;
    return end;
}

int dnsw_bogus_ipv4(const unsigned char *a) {
    static const unsigned char block_pages[][4] = {
        { 195, 175, 254, 2 },     /* block page seen on Turk Telekom (2026); others not verified */
        { 193, 192, 98, 43 },
    };
    if (a[0] == 0 || a[0] == 127 || a[0] == 10 || a[0] >= 224) return 1;
    if (a[0] == 192 && a[1] == 168) return 1;
    if (a[0] == 172 && a[1] >= 16 && a[1] <= 31) return 1;
    if (a[0] == 169 && a[1] == 254) return 1;
    for (size_t i = 0; i < sizeof(block_pages) / sizeof(block_pages[0]); i++)
        if (!memcmp(a, block_pages[i], 4)) return 1;
    return 0;
}

static int be16(const unsigned char *p) { return (p[0] << 8) | p[1]; }

/* qname without a trailing dot, lower-cased, into out. */
static int canon_name(const char *s, char *out, int cap) {
    int n = 0;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (n + 1 >= cap) return 0;
        out[n++] = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
    }
    if (n && out[n - 1] == '.') n--;
    out[n] = 0;
    return 1;
}

dnsw_status_t dnsw_check_answer(const unsigned char *m, int len, unsigned short id,
                                const char *qname, uint32_t *addrs, int max, int *naddrs) {
    char want[DNSW_MAX_NAME + 2], got[DNSW_MAX_NAME + 2];
    int an, off, n = 0, seen = 0;

    if (naddrs) *naddrs = 0;
    if (!m || len < 12) return DNSW_MALFORMED;
    if (be16(m) != id) return DNSW_MISMATCH;
    if (!(m[2] & 0x80) || (m[2] & 0x78)) return DNSW_MISMATCH;   /* not a response / opcode */
    if (be16(m + 4) != 1) return DNSW_MISMATCH;
    an = be16(m + 6);
    if (!canon_name(qname, want, sizeof(want))) return DNSW_MISMATCH;
    off = dnsw_read_name(m, len, 12, got, sizeof(got));
    if (off < 0 || off + 4 > len) return DNSW_MALFORMED;
    /* Deliberate: names are compared as plain C strings (lower-cased); a label
     * that itself contains '.' or NUL cannot be told from two labels, which only
     * matters for names a resolver would never be asked for here. */
    if (strcmp(got, want) != 0 || be16(m + off) != 1 || be16(m + off + 2) != 1)
        return DNSW_MISMATCH;
    /* Only a reply to OUR question (id and question checked above) may report
     * an error: otherwise a stray or late packet could end a measurement. A
     * server that answers an error without echoing the question is ignored and
     * the measurement waits for its time limit. */
    if ((m[3] & 0x0F) != 0) return DNSW_RCODE;
    off += 4;
    for (int i = 0; i < an; i++) {
        int type, cls, rdlen;
        off = dnsw_skip_name(m, len, off);
        if (off < 0 || off + 10 > len) return DNSW_MALFORMED;
        type = be16(m + off);
        cls = be16(m + off + 2);
        rdlen = be16(m + off + 8);
        off += 10;
        if (rdlen > len - off) return DNSW_MALFORMED;
        if (type == 1 && cls == 1 && rdlen == 4) {
            if (dnsw_bogus_ipv4(m + off)) return DNSW_FORGED;
            seen++;
            if (addrs && n < max) memcpy(&addrs[n++], m + off, 4);
        }
        off += rdlen;
    }
    if (!seen) return DNSW_NO_A;
    if (naddrs) *naddrs = addrs ? n : (seen < max ? seen : max);
    return DNSW_OK;
}

int dnsw_pick_block_ips(int ncanary, const uint32_t isp[][DNSW_LEARN_ADDRS], const int *nisp,
                        const uint32_t clean[][DNSW_LEARN_ADDRS], const int *nclean,
                        char out[][16], int max) {
    uint32_t cand[DNSW_LEARN_ADDRS];
    int ncand = 0, nout = 0;

    if (ncanary > 8) ncanary = 8;
    for (int i = 0; i < ncanary; i++)
        for (int k = 0; k < nisp[i] && k < DNSW_LEARN_ADDRS; k++) {
            int dup = 0;
            for (int c = 0; c < ncand; c++) dup |= cand[c] == isp[i][k];
            if (!dup && ncand < DNSW_LEARN_ADDRS) cand[ncand++] = isp[i][k];
        }

    for (int c = 0; c < ncand && nout < max; c++) {
        int sites = 0, genuine = 0, verified = 0;
        for (int i = 0; i < ncanary; i++) {
            int has = 0;
            for (int k = 0; k < nisp[i] && k < DNSW_LEARN_ADDRS; k++) has |= isp[i][k] == cand[c];
            if (!has) continue;
            sites++;
            if (nclean[i] <= 0) continue;     /* clean query failed: neither confirms nor vetoes */
            verified++;
            for (int k = 0; k < nclean[i] && k < DNSW_LEARN_ADDRS; k++)
                genuine |= clean[i][k] == cand[c];
        }
        /* verified: sites with a usable clean answer; with !genuine none of them lists the address */
        if (sites >= 2 && !genuine && verified >= 2) {
            unsigned char b[4];
            char *o = out[nout++];
            int w = 0;
            memcpy(b, &cand[c], 4);
            for (int k = 0; k < 4; k++) {
                int v = b[k];
                if (v >= 100) o[w++] = (char)('0' + v / 100);
                if (v >= 10) o[w++] = (char)('0' + (v / 10) % 10);
                o[w++] = (char)('0' + v % 10);
                if (k < 3) o[w++] = '.';
            }
            o[w] = 0;
        }
    }
    return nout;
}

/* ---------------------------- host names ---------------------------- */

static int is_blank(unsigned short c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == 0xA0 || c == 0x3000 ||
           c == 0x200B || c == 0xFEFF;
}

/* '.', U+3002 ideographic full stop, U+FF0E fullwidth full stop, U+FF61 halfwidth
 * ideographic full stop: all are label separators for IDNA. */
static int is_dot(unsigned short c) {
    return c == '.' || c == 0x3002 || c == 0xFF0E || c == 0xFF61;
}

int dnsw_host_extract(const unsigned short *in, int n, unsigned short *out, int cap) {
    int s = 0, e, auth_end, host_start, host_end, len;
    if (!in || !out || cap < 1 || n < 0) return 0;
    out[0] = 0;
    while (s < n && in[s] && is_blank(in[s])) s++;
    e = s;
    while (e < n && in[e]) e++;
    while (e > s && is_blank(in[e - 1])) e--;
    /* "scheme://" (a scheme is letters, digits, + - .) and a leading "//" */
    for (int i = s; i + 2 < e; i++) {
        unsigned short c = in[i];
        if (c == ':') {
            if (i > s && in[i + 1] == '/' && in[i + 2] == '/') s = i + 3;
            break;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '+' || c == '-' || c == '.'))
            break;
    }
    if (e - s >= 2 && in[s] == '/' && in[s + 1] == '/') s += 2;
    /* authority = up to the first / \ ? # */
    auth_end = s;
    while (auth_end < e && in[auth_end] != '/' && in[auth_end] != '\\' && in[auth_end] != '?' &&
           in[auth_end] != '#')
        auth_end++;
    host_start = s;
    for (int i = s; i < auth_end; i++)
        if (in[i] == '@') host_start = i + 1;       /* last '@': user:pass@host */
    if (host_start < auth_end && in[host_start] == '[') return 0;   /* IPv6 literal */
    host_end = auth_end;
    for (int i = host_start; i < auth_end; i++)
        if (in[i] == ':') { host_end = i; break; }
    while (host_end > host_start && is_dot(in[host_end - 1])) host_end--;     /* any trailing dot */
    len = host_end - host_start;
    if (len <= 0 || len >= cap) return 0;
    for (int i = 0; i < len; i++) {
        if (in[host_start + i] == 0) return 0;
        out[i] = in[host_start + i];
    }
    out[len] = 0;
    return len;
}

int dnsw_host_check_ascii(char *s) {
    int labels = 0, total = 0, ll = 0, digit_first = 0;
    char c;
    if (!s || !*s) return 0;
    for (char *p = s; (c = *p) != 0; p++) {
        if (c >= 'A' && c <= 'Z') { c = (char)(c + 32); *p = c; }
        if (c == '.') {
            if (ll == 0 || s[total - 1] == '-') return 0;
            labels++; ll = 0; total++;
            continue;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
        if (c == '-' && ll == 0) return 0;
        if (ll == 0) digit_first = c >= '0' && c <= '9';
        ll++; total++;
        if (ll > 63 || total > DNSW_MAX_NAME) return 0;
    }
    if (ll == 0 || s[total - 1] == '-') return 0;
    labels++;
    if (labels < 2) return 0;
    if (digit_first) return 0;           /* a real top-level label never starts with a digit: no IPv4 literal in any spelling */
    return 1;
}
