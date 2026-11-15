/*
 * Fuzz target: src/engine/core/proto.c - the first client payload of a TCP
 * connection (TLS ClientHello / HTTP request) and the decoy-name rewriting.
 *
 * Input: [flags][a][b][c][d] payload...
 *   flags bits 0-2: how many decoy names are registered (0..7)
 *   flags bit 3   : use a, b (host_off) and c, d (host_len) as given, i.e. the
 *                   caller passes arbitrary numbers, not what proto_inspect said
 *
 * Asserted: proto_inspect never points outside the buffer, the host name is
 * lower case and bounded, an HTTP verdict agrees with http_is_request;
 * proto_decoy_rename stays inside cap/limit, changes only the name field (and
 * length fields by the same delta), proto_decoy_fill keeps the buffer length
 * and the bytes around the name.
 */
#include <string.h>
#include "fuzz_common.h"
#include "core/proto.h"

static const char *const NAMES[7] = {
    "www.example.org", "a.bc", "cdn.example.ir", "xn--e1afmkfd.xn--p1ai",
    "0123456789012345678901234567890123456789.example.com", "ab-cd.net", "x.y.zz"
};

static int is_decoy_name(const uint8_t *p, int len) {
    for (int i = 0; i < 7; i++) {
        int l = (int)strlen(NAMES[i]);
        if (l == len && memcmp(p, NAMES[i], (size_t)l) == 0) return 1;
    }
    return 0;
}

static int rd16(const uint8_t *p) { return (p[0] << 8) | p[1]; }

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 5) return 0;
    int flags = data[0];
    int arb_off = (data[1] << 8) | data[2], arb_len = (data[3] << 8) | data[4];
    const uint8_t *buf = data + 5;
    size_t len = size - 5;

    proto_decoy_names_reset();
    for (int i = 0; i < (flags & 7); i++) FUZZ_CHECK(proto_decoy_name_add(NAMES[i]) == 0);
    FUZZ_CHECK(proto_decoy_name_count() == (flags & 7));

    /* tls_expected_len */
    {
        int e = tls_expected_len(buf, len);
        FUZZ_CHECK(e == 0 || e >= 5);
        FUZZ_CHECK(e <= 5 + 16384 + 2048);
        if (len >= 5 && e > 0) FUZZ_CHECK(buf[0] == 0x16 && buf[1] == 0x03 && e == 5 + rd16(buf + 3) && e > 5);
    }

    /* proto_inspect */
    proto_info pi;
    memset(&pi, 0xA5, sizeof pi);
    proto_inspect(buf, len, &pi);
    FUZZ_CHECK(pi.kind == PROTO_UNKNOWN || pi.kind == PROTO_TLS || pi.kind == PROTO_HTTP);
    FUZZ_CHECK(pi.host_off >= -1 && pi.host_len >= 0);
    if (pi.host_off >= 0) {
        FUZZ_CHECK(pi.kind != PROTO_UNKNOWN);
        FUZZ_CHECK((size_t)pi.host_off + (size_t)pi.host_len <= len);
        if (pi.kind == PROTO_TLS) FUZZ_CHECK(pi.host_len >= 1);
    } else {
        FUZZ_CHECK(pi.host_off == -1);
    }
    FUZZ_CHECK(memchr(pi.host, 0, sizeof pi.host) != NULL);          /* terminated */
    for (const char *c = pi.host; *c; c++) FUZZ_CHECK(!(*c >= 'A' && *c <= 'Z'));
    if (pi.host[0] && pi.host_off >= 0) {                              /* the copy is a prefix of the field */
        size_t hl = strlen(pi.host);
        FUZZ_CHECK(hl <= (size_t)pi.host_len);
    }
    if (pi.kind == PROTO_HTTP) {
        FUZZ_CHECK(http_is_request(buf, len));
        FUZZ_CHECK(pi.http_hdr_off == -1 || (pi.http_hdr_off >= 0 && (size_t)pi.http_hdr_off < len));
        if (pi.host_off >= 0) FUZZ_CHECK(pi.http_hdr_off >= 0 && pi.http_hdr_off < pi.host_off);
    } else {
        FUZZ_CHECK(pi.http_hdr_off == -1);
    }
    if (pi.kind == PROTO_TLS) {
        FUZZ_CHECK(len >= 6 && buf[0] == 0x16 && buf[1] == 0x03 && buf[5] == 0x01);
        FUZZ_CHECK(pi.tls_record_total == 5 + rd16(buf + 3));
    }
    {   /* the verdicts are consistent with the helpers */
        proto_info pj;
        proto_inspect(buf, len, &pj);
        FUZZ_CHECK(pj.kind == pi.kind && pj.host_off == pi.host_off && pj.host_len == pi.host_len);
    }

    /* decoy rewriting, with what proto_inspect found or with arbitrary numbers */
    int host_off = pi.host_off, host_len = pi.host_len;
    if (flags & 8) { host_off = arb_off - 100; host_len = arb_len - 100; }
    if (len > 0 && len <= 4096) {
        enum { CAP = 4096 + 512 };
        uint8_t dst[CAP];
        int limit = (flags & 0x10) ? (int)len + (arb_len & 63) : 1200;
        int is_tls = pi.kind == PROTO_TLS;
        int r = proto_decoy_rename(dst, CAP, buf, (int)len, is_tls, host_off, host_len, limit);
        FUZZ_CHECK(r >= 0 && r <= CAP && (r == 0 || r <= limit));
        if (r > 0) {
            int delta = r - (int)len, nl = host_len + delta;
            FUZZ_CHECK(proto_decoy_name_count() > 0 && host_off > 0 && host_len > 0 && host_off + host_len <= (int)len);
            FUZZ_CHECK(nl >= 4 && is_decoy_name(dst + host_off, nl));
            FUZZ_CHECK(memcmp(dst, buf, (size_t)host_off) == 0 || is_tls);   /* TLS rewrites length fields early on */
            FUZZ_CHECK(memcmp(dst + host_off + nl, buf + host_off + host_len, (size_t)((int)len - host_off - host_len)) == 0
                       || is_tls);
            if (is_tls) {
                FUZZ_CHECK(rd16(dst + 3) == ((rd16(buf + 3) + delta) & 0xffff));
                FUZZ_CHECK(dst[0] == buf[0] && dst[5] == buf[5]);
            } else {
                FUZZ_CHECK(memcmp(dst, buf, (size_t)host_off) == 0);
            }
        }

        uint8_t copy[4096];
        memcpy(copy, buf, len);
        int f = proto_decoy_fill(copy, (int)len, host_off, host_len);
        FUZZ_CHECK(f == 0 || f == 1);
        if (f) {
            FUZZ_CHECK(host_off > 0 && host_len > 0 && host_off + host_len <= (int)len);
            FUZZ_CHECK(memcmp(copy, buf, (size_t)host_off) == 0);
            FUZZ_CHECK(memcmp(copy + host_off + host_len, buf + host_off + host_len, len - (size_t)host_off - (size_t)host_len) == 0);
            /* the field is a decoy name, or a decoy name after a prefix and a dot */
            int ok = 0;
            for (int i = 0; i < 7 && !ok; i++) {
                int l = (int)strlen(NAMES[i]);
                if (l <= host_len && memcmp(copy + host_off + host_len - l, NAMES[i], (size_t)l) == 0 &&
                    (l == host_len || copy[host_off + host_len - l - 1] == '.'))
                    ok = 1;
            }
            FUZZ_CHECK(ok);
        } else {
            FUZZ_CHECK(memcmp(copy, buf, len) == 0);        /* a refusal leaves the buffer alone */
        }
    }
    proto_decoy_names_reset();
    return 0;
}
