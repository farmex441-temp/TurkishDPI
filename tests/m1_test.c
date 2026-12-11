/* MSVC: /Isrc/app /Itests tests/m1_test.c src/app/dohm.c src/app/dnswire.c */
/*
 * Tests M1's pure decisions (src/app/dohm.c, docs/design/D1-SIFRELI-DNS.md
 * section 4): the 24 h rule with clock jumps, the stored-time parser, the
 * contact gate (each input alone switches the contact off), the result fold
 * (cancel records nothing), the WinHTTP error mapping, the response check
 * (status, the 4096-byte cap, block-page answer -> forged, id / question
 * mismatch -> malformed, a body that claims less than it holds), the
 * Content-Type check, and the certificate NAME check against fixed
 * certificates (tests/dohcert_vectors.h) plus every truncation and many
 * single-byte mutations of them (must never read past the buffer: run it
 * under ASan).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dohm.h"
#include "dnswire.h"
#include "dohcert_vectors.h"

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; if (fails < 60) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

#define DAY (24ull * 3600ull)

static void test_due(void) {
    unsigned long long now = 13400000000ull;   /* seconds since 1601, around 2025 */
    CHECK(dohm_due(now, 0, 0), "nothing stored: due");
    CHECK(dohm_due(now, 0, now), "have=0 ignores the value");
    CHECK(!dohm_due(now, 1, now), "just now: not due");
    CHECK(!dohm_due(now, 1, now - 1), "1 s ago");
    CHECK(!dohm_due(now, 1, now - DAY + 1), "a day minus 1 s");
    CHECK(dohm_due(now, 1, now - DAY), "exactly a day");
    CHECK(dohm_due(now, 1, now - 400 * DAY), "long ago");
    CHECK(dohm_due(now, 1, 0), "stored 0");
    /* the clock went back (or a stored time from the future): due, once */
    CHECK(dohm_due(now, 1, now + 1), "future by 1 s");
    CHECK(dohm_due(now, 1, now + 365 * DAY), "future by a year");
    CHECK(dohm_due(now, 1, ~0ull), "future, max");
    CHECK(!dohm_due(now + 10, 1, now), "after the contact stored now: not due again");
    CHECK(dohm_due(0, 1, 1), "now 0, stored 1");
    CHECK(!dohm_due(~0ull, 1, ~0ull - 5), "near the top, no overflow");
    CHECK(dohm_due(~0ull, 1, 0), "max - 0");
}

static void test_parse(void) {
    unsigned long long v = 7;
    CHECK(dohm_parse_time("0", &v) && v == 0, "0");
    CHECK(dohm_parse_time("13400000000", &v) && v == 13400000000ull, "normal");
    CHECK(dohm_parse_time("18446744073709551615", &v) && v == ~0ull, "max");
    v = 7;
    CHECK(!dohm_parse_time("18446744073709551616", &v) && v == 7, "max + 1");
    CHECK(!dohm_parse_time("99999999999999999999", &v), "20 nines");
    CHECK(!dohm_parse_time("000000000000000000001", &v), "21 digits");
    CHECK(!dohm_parse_time("", &v), "empty");
    CHECK(!dohm_parse_time(NULL, &v), "NULL");
    CHECK(!dohm_parse_time("1", NULL), "NULL out");
    CHECK(!dohm_parse_time("-1", &v), "sign");
    CHECK(!dohm_parse_time(" 1", &v) && !dohm_parse_time("1 ", &v), "blanks");
    CHECK(!dohm_parse_time("12a", &v) && !dohm_parse_time("0x10", &v), "letters");
    CHECK(!dohm_parse_time("1?", &v), "the narrowed non-ASCII mark");
}

static void test_gate(void) {
    dohm_gate_t all = { 1, 1, 0, 1, 1, 1, 1 }, g;
    CHECK(dohm_should_contact(&all), "all hold");
    CHECK(!dohm_should_contact(NULL), "NULL");
    g = all; g.enabled = 0;   CHECK(!dohm_should_contact(&g), "DohMeasure=0");
    g = all; g.gate_ok = 0;   CHECK(!dohm_should_contact(&g), "pending / managed / override / note");
    g = all; g.parental = 1;  CHECK(!dohm_should_contact(&g), "parental filter");
    g = all; g.net_known = 0; CHECK(!dohm_should_contact(&g), "network id unknown");
    g = all; g.route = 0;     CHECK(!dohm_should_contact(&g), "no route");
    g = all; g.due = 0;       CHECK(!dohm_should_contact(&g), "within 24 h");
    g = all; g.can_store = 0; CHECK(!dohm_should_contact(&g), "no learning permission");
    /* exhaustive: contact iff every input says yes */
    for (int m = 0; m < 128; m++) {
        dohm_gate_t x;
        x.enabled = m & 1; x.gate_ok = (m >> 1) & 1; x.parental = !((m >> 2) & 1);
        x.net_known = (m >> 3) & 1; x.route = (m >> 4) & 1; x.due = (m >> 5) & 1; x.can_store = (m >> 6) & 1;
        CHECK(dohm_should_contact(&x) == (m == 127), "gate mask %d", m);
    }
}

static void test_fold(void) {
    CHECK(DOHM_TRI_UNKNOWN == 0 && DOHM_TRI_NO == 1 && DOHM_TRI_YES == 2, "tri values = REPORT_TRI_*");
    for (int a = 0; a < DOHM_WHY_COUNT; a++)
        for (int b = 0; b < DOHM_WHY_COUNT; b++) {
            int want = a == DOHM_CANCEL || b == DOHM_CANCEL ? DOHM_TRI_UNKNOWN
                     : a == DOHM_OK || b == DOHM_OK         ? DOHM_TRI_YES
                     : a == DOHM_LOCAL || b == DOHM_LOCAL   ? DOHM_TRI_UNKNOWN
                                                            : DOHM_TRI_NO;
            CHECK(dohm_fold((dohm_why_t)a, (dohm_why_t)b) == want, "fold %d %d", a, b);
        }
    CHECK(dohm_udp_tri(0) == DOHM_TRI_YES && dohm_udp_tri(5) == DOHM_TRI_YES, "udp yes");
    CHECK(dohm_udp_tri(-1) == DOHM_TRI_NO && dohm_udp_tri(-100) == DOHM_TRI_NO, "udp no");
}

static void test_codes(void) {
    static const char *const want[] = { "ok", "connect", "timeout", "trust", "name", "date", "http", "size",
                                        "malformed", "forged", "cancel", "local" };
    CHECK(sizeof(want) / sizeof(want[0]) == DOHM_WHY_COUNT, "code count");
    for (int i = 0; i < DOHM_WHY_COUNT; i++) {
        const char *c = dohm_why_code((dohm_why_t)i);
        CHECK(!strcmp(c, want[i]), "code %d: %s", i, c);
        for (const char *p = c; *p; p++) CHECK(*p >= 'a' && *p <= 'z', "code %s: a-z only", c);
    }
    CHECK(!strcmp(dohm_why_code(DOHM_WHY_COUNT), "?") && !strcmp(dohm_why_code((dohm_why_t)-1), "?"), "out of range");
}

/* the definite failures: one of them on both sides is NO at once */
static int definite(int w) {
    return w != DOHM_OK && w != DOHM_TIMEOUT && w != DOHM_CANCEL && w != DOHM_LOCAL;
}

#define NOW 13400000000ull   /* a 2025 time in seconds since 1601 */

static void test_outcome_table(void) {
    for (int a = 0; a < DOHM_WHY_COUNT; a++)
        for (int b = 0; b < DOHM_WHY_COUNT; b++)
            for (int st = -1; st <= 3; st++) {
                dohm_outcome_t o;
                int s1 = st < 0 ? 0 : st > 1 ? 1 : st;
                memset(&o, 0x55, sizeof(o));
                dohm_outcome((dohm_why_t)a, (dohm_why_t)b, st, NOW, &o);
                if (a == DOHM_CANCEL || b == DOHM_CANCEL) {
                    CHECK(!o.store && o.dm_s == NOW - (DAY - DOHM_RETRY_S) && o.streak == s1,
                          "outcome %d %d %d: cancel -> no result, dm an hour from due", a, b, st);
                    continue;
                }
                CHECK(o.store == 1, "outcome %d %d %d: stored", a, b, st);
                if (a == DOHM_OK || b == DOHM_OK) {
                    CHECK(o.doh == DOHM_TRI_YES && o.dm_s == NOW && o.streak == 0, "outcome %d %d %d: yes", a, b, st);
                } else if (a == DOHM_LOCAL || b == DOHM_LOCAL) {
                    CHECK(o.doh == DOHM_TRI_UNKNOWN && o.dm_s == NOW && o.streak == s1,
                          "outcome %d %d %d: local -> unknown, a day, streak kept", a, b, st);
                } else if (a == DOHM_TIMEOUT || b == DOHM_TIMEOUT) {
                    if (s1 == 0)
                        CHECK(o.doh == DOHM_TRI_UNKNOWN && o.dm_s == NOW - (DAY - DOHM_RETRY_S) && o.streak == 1,
                              "outcome %d %d %d: first time-out -> unknown, an hour", a, b, st);
                    else
                        CHECK(o.doh == DOHM_TRI_NO && o.dm_s == NOW && o.streak == 0,
                              "outcome %d %d %d: second time-out -> no", a, b, st);
                } else {
                    CHECK(definite(a) && definite(b), "outcome %d %d: both definite", a, b);
                    CHECK(o.doh == DOHM_TRI_NO && o.dm_s == NOW && o.streak == 0, "outcome %d %d %d: no at once", a, b,
                          st);
                }
            }
    {
        dohm_outcome_t o;
        dohm_outcome(DOHM_TIMEOUT, DOHM_TIMEOUT, 0, 100, &o);   /* a clock near 1601 */
        CHECK(o.store && o.dm_s == 0 && o.streak == 1, "retry stamp never wraps");
        CHECK(dohm_retry_stamp(0) == 0 && dohm_retry_stamp(DAY - DOHM_RETRY_S) == 0 &&
              dohm_retry_stamp(NOW) == NOW - DAY + DOHM_RETRY_S, "dohm_retry_stamp");
        CHECK(!dohm_due(NOW + DOHM_RETRY_S - 1, 1, dohm_retry_stamp(NOW)) &&
              dohm_due(NOW + DOHM_RETRY_S, 1, dohm_retry_stamp(NOW)), "retry stamp: due after exactly an hour");
        dohm_outcome(DOHM_TIMEOUT, DOHM_TIMEOUT, 0, 0, NULL);  /* no crash */
    }
}

/* One network over time: what is stored (dm, dd, dt) and when the next
 * contact is due, as m1.c does it. */
typedef struct {
    int have, dd, dt;
    unsigned long long dm;
} net_t;

static int run(net_t *n, unsigned long long now, dohm_why_t cf, dohm_why_t gg) {
    dohm_outcome_t o;
    if (!dohm_due(now, n->have, n->dm)) return -1;   /* no contact */
    dohm_outcome(cf, gg, n->dt, now, &o);
    n->have = 1;
    n->dm = o.dm_s;                                  /* always written (m1.c) */
    if (!o.store) return 0;
    n->dd = o.doh;
    n->dt = o.streak;
    return 1;
}

static void test_outcome_sequences(void) {
    net_t n;
    const unsigned long long H = 3600ull;

    /* ok */
    memset(&n, 0, sizeof(n));
    CHECK(run(&n, NOW, DOHM_OK, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_YES && n.dt == 0, "seq ok");
    CHECK(run(&n, NOW + H, DOHM_OK, DOHM_OK) == -1, "seq ok: not again within the day");
    CHECK(run(&n, NOW + DAY, DOHM_OK, DOHM_OK) == 1, "seq ok: due after a day");

    /* timeout -> timeout: unknown, an hour later NO */
    memset(&n, 0, sizeof(n));
    CHECK(run(&n, NOW, DOHM_TIMEOUT, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_UNKNOWN && n.dt == 1, "seq t: unknown");
    CHECK(run(&n, NOW + H - 1, DOHM_TIMEOUT, DOHM_TIMEOUT) == -1, "seq t: not before the hour");
    CHECK(run(&n, NOW + H, DOHM_TIMEOUT, DOHM_CONNECT) == 1 && n.dd == DOHM_TRI_NO && n.dt == 0, "seq t t: no");
    CHECK(n.dm == NOW + H, "seq t t: a day from the second");
    CHECK(run(&n, NOW + H + DAY - 1, DOHM_OK, DOHM_OK) == -1 && run(&n, NOW + H + DAY, DOHM_OK, DOHM_OK) == 1 &&
          n.dd == DOHM_TRI_YES, "seq t t: then a day");

    /* timeout -> ok */
    memset(&n, 0, sizeof(n));
    run(&n, NOW, DOHM_CONNECT, DOHM_TIMEOUT);
    CHECK(n.dd == DOHM_TRI_UNKNOWN && n.dt == 1, "seq t ok: unknown first");
    CHECK(run(&n, NOW + H, DOHM_TIMEOUT, DOHM_OK) == 1 && n.dd == DOHM_TRI_YES && n.dt == 0, "seq t ok: yes");
    /* a later single time-out starts over: unknown, not no */
    CHECK(run(&n, NOW + H + DAY, DOHM_TIMEOUT, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_UNKNOWN && n.dt == 1,
          "seq t ok t: unknown again");

    /* timeout -> definite */
    memset(&n, 0, sizeof(n));
    run(&n, NOW, DOHM_TIMEOUT, DOHM_TIMEOUT);
    CHECK(run(&n, NOW + 2 * H, DOHM_TRUST, DOHM_NAME) == 1 && n.dd == DOHM_TRI_NO && n.dt == 0, "seq t def: no");

    /* definite at once */
    memset(&n, 0, sizeof(n));
    CHECK(run(&n, NOW, DOHM_FORGED, DOHM_HTTP) == 1 && n.dd == DOHM_TRI_NO && n.dt == 0 && n.dm == NOW, "seq def");

    /* local: unknown, a day, the streak is kept */
    memset(&n, 0, sizeof(n));
    run(&n, NOW, DOHM_TIMEOUT, DOHM_TIMEOUT);
    CHECK(run(&n, NOW + H, DOHM_LOCAL, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_UNKNOWN && n.dt == 1 && n.dm == NOW + H,
          "seq t local: unknown, a day, streak kept");
    CHECK(run(&n, NOW + H + DAY, DOHM_TIMEOUT, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_NO, "seq t local t: no");

    /* cancel: no result, but not again before an hour */
    memset(&n, 0, sizeof(n));
    n.dd = DOHM_TRI_YES;                             /* an older result stays */
    CHECK(run(&n, NOW, DOHM_CANCEL, DOHM_OK) == 0 && n.have && n.dd == DOHM_TRI_YES && n.dt == 0,
          "seq cancel: no result");
    CHECK(run(&n, NOW + 60, DOHM_OK, DOHM_OK) == -1 && run(&n, NOW + H - 1, DOHM_OK, DOHM_OK) == -1,
          "seq cancel: not again within the hour");
    /* cancel -> ok */
    CHECK(run(&n, NOW + H, DOHM_OK, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_YES && n.dm == NOW + H,
          "seq cancel ok: yes, then a day");
    /* cancel -> cancel: an hour each time, never a burst */
    memset(&n, 0, sizeof(n));
    CHECK(run(&n, NOW, DOHM_TIMEOUT, DOHM_CANCEL) == 0, "seq cancel cancel: first");
    CHECK(run(&n, NOW + H - 1, DOHM_CANCEL, DOHM_CANCEL) == -1, "seq cancel cancel: not within the hour");
    CHECK(run(&n, NOW + H, DOHM_CANCEL, DOHM_CANCEL) == 0 && n.dm == NOW + H - DAY + DOHM_RETRY_S && !n.dd,
          "seq cancel cancel: second after the hour, no result");
    /* a cancel keeps the time-out streak: timeout, cancel, timeout -> no */
    memset(&n, 0, sizeof(n));
    run(&n, NOW, DOHM_TIMEOUT, DOHM_TIMEOUT);
    run(&n, NOW + H, DOHM_CANCEL, DOHM_TIMEOUT);
    CHECK(n.dt == 1 && n.dd == DOHM_TRI_UNKNOWN, "seq t cancel: streak kept");
    CHECK(run(&n, NOW + 2 * H, DOHM_TIMEOUT, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_NO, "seq t cancel t: no");
    /* discard (m1.c: network changed during the contact): dm = the retry stamp only */
    memset(&n, 0, sizeof(n));
    n.have = 1;
    n.dm = dohm_retry_stamp(NOW);                    /* what m1.c writes on M1_DISCARD */
    CHECK(!n.dd && !dohm_due(NOW + H - 1, n.have, n.dm) && dohm_due(NOW + H, n.have, n.dm),
          "seq discard: no result, again after an hour");
    CHECK(run(&n, NOW + H, DOHM_OK, DOHM_OK) == 1 && n.dd == DOHM_TRI_YES, "seq discard ok");

    /* clock set back: after a time-out stamp, and after a normal one */
    memset(&n, 0, sizeof(n));
    run(&n, NOW, DOHM_TIMEOUT, DOHM_TIMEOUT);
    CHECK(run(&n, NOW - (DAY - DOHM_RETRY_S) - 1, DOHM_TIMEOUT, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_NO,
          "seq t, clock back: due, second time-out -> no");
    memset(&n, 0, sizeof(n));
    run(&n, NOW, DOHM_OK, DOHM_OK);
    CHECK(run(&n, NOW - 10, DOHM_TIMEOUT, DOHM_TIMEOUT) == 1 && n.dd == DOHM_TRI_UNKNOWN &&
          n.dm == NOW - 10 - (DAY - DOHM_RETRY_S), "seq ok, clock back: due once, time-out -> unknown");
    CHECK(run(&n, NOW - 10 + H, DOHM_OK, DOHM_OK) == 1 && n.dd == DOHM_TRI_YES, "seq clock back: an hour later");
}

static void test_map(void) {
    CHECK(dohm_map_error(12002, 0) == DOHM_TIMEOUT, "timeout");
    CHECK(dohm_map_error(12017, 0) == DOHM_CANCEL, "cancelled");
    CHECK(dohm_map_error(12029, 0) == DOHM_CONNECT, "cannot connect");
    CHECK(dohm_map_error(12030, 0) == DOHM_CONNECT, "connection error");
    CHECK(dohm_map_error(12007, 0) == DOHM_CONNECT, "name not resolved");
    CHECK(dohm_map_error(12157, 0) == DOHM_CONNECT, "secure channel error");
    CHECK(dohm_map_error(0, 0) == DOHM_CONNECT, "0");
    CHECK(dohm_map_error(12037, 0) == DOHM_DATE, "cert date");
    CHECK(dohm_map_error(12038, 0) == DOHM_TRUST, "cert CN (never expected)");
    CHECK(dohm_map_error(12045, 0) == DOHM_TRUST, "invalid CA");
    CHECK(dohm_map_error(12169, 0) == DOHM_TRUST && dohm_map_error(12170, 0) == DOHM_TRUST &&
          dohm_map_error(12057, 0) == DOHM_TRUST && dohm_map_error(12179, 0) == DOHM_TRUST, "other cert errors");
    CHECK(dohm_map_error(12175, 0x20) == DOHM_DATE, "secure failure: date only");
    CHECK(dohm_map_error(12175, 0x08) == DOHM_TRUST, "secure failure: unknown CA");
    CHECK(dohm_map_error(12175, 0x28) == DOHM_TRUST, "secure failure: CA + date -> trust");
    CHECK(dohm_map_error(12175, 0x04) == DOHM_TRUST && dohm_map_error(12175, 0x01) == DOHM_TRUST &&
          dohm_map_error(12175, 0x02) == DOHM_TRUST && dohm_map_error(12175, 0x40) == DOHM_TRUST &&
          dohm_map_error(12175, 0x10) == DOHM_TRUST, "secure failure flags");
    CHECK(dohm_map_error(12175, 0x80000000ul) == DOHM_CONNECT, "secure failure: channel only");
    CHECK(dohm_map_error(12175, 0) == DOHM_CONNECT, "secure failure, no flags");
}

/* ---- DNS answers for the response check ---- */

/* an answer to the query for name (id), with n A records ips[i] */
static int answer(unsigned char *m, const char *name, unsigned short id, int rcode, const unsigned char (*ips)[4], int n) {
    int len = dnsw_build_query(m, 512, name, id);
    if (len <= 0) return 0;
    m[2] |= 0x80;                                  /* QR */
    m[3] = (unsigned char)(0x80 | rcode);          /* RA, rcode */
    m[6] = 0;
    m[7] = (unsigned char)n;
    for (int i = 0; i < n; i++) {
        static const unsigned char rr[12] = { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4 };
        memcpy(m + len, rr, 12);
        memcpy(m + len + 12, ips[i], 4);
        len += 16;
    }
    return len;
}

static void test_response(void) {
    static const unsigned char good[2][4] = { { 162, 159, 137, 232 }, { 162, 159, 128, 233 } };
    static const unsigned char block[1][4] = { { 195, 175, 254, 2 } };
    static const unsigned char lan[1][4] = { { 10, 0, 0, 1 } };
    static unsigned char m[DOHM_BODY_CAP + 2];
    int n;

    n = answer(m, DOHM_QNAME, 0, 0, good, 2);
    CHECK(n > 0 && dohm_check_response(200, m, (size_t)n) == DOHM_OK, "valid answer");
    CHECK(dohm_check_response(201, m, (size_t)n) == DOHM_HTTP, "201");
    CHECK(dohm_check_response(204, m, (size_t)n) == DOHM_HTTP, "204");
    CHECK(dohm_check_response(301, m, (size_t)n) == DOHM_HTTP, "redirect not followed");
    CHECK(dohm_check_response(400, m, (size_t)n) == DOHM_HTTP, "400");
    CHECK(dohm_check_response(500, m, (size_t)n) == DOHM_HTTP, "500");
    CHECK(dohm_check_response(0, m, (size_t)n) == DOHM_HTTP, "no status");
    CHECK(dohm_check_response(200, NULL, 0) == DOHM_MALFORMED, "empty body");
    CHECK(dohm_check_response(200, m, 0) == DOHM_MALFORMED, "0 bytes");
    for (int k = 1; k < n; k++)
        CHECK(dohm_check_response(200, m, (size_t)k) != DOHM_OK, "truncated to %d", k);
    /* a valid message followed by padding up to the cap: still the message
     * decides (trailing bytes are not looked at by dnsw_check_answer) */
    memset(m + n, 0, sizeof(m) - (size_t)n);
    CHECK(dohm_check_response(200, m, DOHM_BODY_CAP) == DOHM_OK, "4096 bytes: inside the cap");
    CHECK(dohm_check_response(200, m, DOHM_BODY_CAP + 1) == DOHM_SIZE, "4097 bytes: size, whatever it holds");
    CHECK(dohm_check_response(404, m, DOHM_BODY_CAP + 1) == DOHM_HTTP, "status first");

    n = answer(m, DOHM_QNAME, 0, 0, block, 1);
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_FORGED, "block page -> forged");
    n = answer(m, DOHM_QNAME, 0, 0, lan, 1);
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_FORGED, "bogon -> forged");
    n = answer(m, DOHM_QNAME, 0x1234, 0, good, 1);
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_MALFORMED, "id != 0");
    n = answer(m, "discord.gg", 0, 0, good, 1);
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_MALFORMED, "another question");
    n = answer(m, DOHM_QNAME, 0, 3, good, 0);
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_MALFORMED, "NXDOMAIN");
    n = answer(m, DOHM_QNAME, 0, 2, good, 0);
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_MALFORMED, "SERVFAIL");
    n = answer(m, DOHM_QNAME, 0, 0, good, 0);
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_MALFORMED, "no A record");
    /* a body that claims more records than it holds (the length lies) */
    n = answer(m, DOHM_QNAME, 0, 0, good, 1);
    m[7] = 5;
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_MALFORMED, "ANCOUNT lies");
    n = answer(m, DOHM_QNAME, 0, 0, good, 1);
    m[n - 5] = 0x40;                               /* RDLENGTH 0x40 > what is there */
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_MALFORMED, "RDLENGTH lies");
    n = answer(m, DOHM_QNAME, 0, 0, good, 1);
    m[2] &= 0x7F;                                  /* a query, not an answer */
    CHECK(dohm_check_response(200, m, (size_t)n) == DOHM_MALFORMED, "QR=0");
}

static void test_ctype(void) {
    static const char *const yes[] = { "application/dns-message", "Application/DNS-Message",
                                       "  application/dns-message  ", "application/dns-message; charset=x",
                                       "application/dns-message;" };
    static const char *const no[] = { "", "text/html", "application/dns-messages", "application/dns-messag",
                                      "application/dns-json", "xapplication/dns-message",
                                      "application/dns-message x", "application/dns" };
    for (size_t i = 0; i < sizeof(yes) / sizeof(yes[0]); i++)
        CHECK(dohm_ctype_ok(yes[i], strlen(yes[i])), "ctype yes: %s", yes[i]);
    for (size_t i = 0; i < sizeof(no) / sizeof(no[0]); i++)
        CHECK(!dohm_ctype_ok(no[i], strlen(no[i])), "ctype no: %s", no[i]);
    CHECK(!dohm_ctype_ok(NULL, 0), "ctype NULL");
    CHECK(!dohm_ctype_ok("application/dns-message", 10), "ctype cut by len");
}

/* ---- the certificate name ---- */

static int nm(const char *pat, const char *want) {
    return dohm_name_match((const unsigned char *)pat, strlen(pat), want);
}

static void test_name_match(void) {
    CHECK(nm("dns.google", "dns.google"), "exact");
    CHECK(nm("DNS.GOOGLE", "dns.google") && nm("Dns.Google", "dns.google"), "case");
    CHECK(!nm("dns.google.", "dns.google"), "trailing dot");
    CHECK(!nm("dns.googl", "dns.google") && !nm("ns.google", "dns.google") && !nm("xdns.google", "dns.google"),
          "near misses");
    CHECK(!nm("", "dns.google") && !dohm_name_match(NULL, 3, "dns.google"), "empty / NULL");
    CHECK(!dohm_name_match((const unsigned char *)"dns.google", 10, NULL), "NULL want");
    CHECK(!dohm_name_match((const unsigned char *)"dns.google", 10, ""), "empty want");
    CHECK(dohm_name_match((const unsigned char *)"dns.google\0x", 10, "dns.google"), "len counts, not NUL");
    CHECK(!dohm_name_match((const unsigned char *)"dns.google\0x", 12, "dns.google"), "embedded NUL");
    CHECK(!dohm_name_match((const unsigned char *)"dns\0google", 10, "dns.google"), "NUL for a dot");
    CHECK(!nm("dns.go\xC3\xB6gle", "dns.google") && !nm("dns.goo gle", "dns.google") && !nm("dns.google/", "dns.google"),
          "other bytes");
    /* wildcards */
    CHECK(nm("*.cloudflare-dns.com", "a.cloudflare-dns.com"), "wildcard one label");
    CHECK(!nm("*.cloudflare-dns.com", "cloudflare-dns.com"), "wildcard needs a label");
    CHECK(!nm("*.cloudflare-dns.com", "a.b.cloudflare-dns.com"), "wildcard: one label only");
    CHECK(!nm("*.google", "dns.google"), "wildcard needs two labels after it");
    CHECK(!nm("*.com", "cloudflare-dns.com"), "*.com");
    CHECK(!nm("*", "dns.google") && !nm("*.", "dns.google") && !nm("*..google", "x..google"), "bare / empty");
    CHECK(!nm("d*.google", "dns.google") && !nm("*ns.google", "dns.google") && !nm("dns.*.google", "dns.x.google"),
          "partial-label wildcards");
    CHECK(!nm("*.*.google", "a.b.google") && !nm("**.dns.google", "a.dns.google"), "two stars");
    CHECK(!nm("*.dns.google", "dns.google"), "*.dns.google vs dns.google");
    CHECK(nm("*.DNS.google", "x.dns.google"), "wildcard case");
    CHECK(!nm("*.dns.google.", "x.dns.google"), "wildcard trailing dot");
    CHECK(!nm("*.dns.google", ".dns.google"), "empty first label of want");
}

typedef struct { const char *what; const unsigned char *der; size_t len; const char *want; int ok; } certcase_t;

static void test_certs(void) {
    static const certcase_t C[] = {
        { "google",           CERT_GOOGLE, sizeof(CERT_GOOGLE), "dns.google", 1 },
        { "google vs cf",     CERT_GOOGLE, sizeof(CERT_GOOGLE), "cloudflare-dns.com", 0 },
        { "cloudflare",       CERT_CLOUDFLARE, sizeof(CERT_CLOUDFLARE), "cloudflare-dns.com", 1 },
        { "cloudflare vs gg", CERT_CLOUDFLARE, sizeof(CERT_CLOUDFLARE), "dns.google", 0 },
        { "SAN other names, CN = dns.google", CERT_OTHER, sizeof(CERT_OTHER), "dns.google", 0 },
        { "other: its own SAN", CERT_OTHER, sizeof(CERT_OTHER), "www.example.com", 1 },
        { "IP SAN only, CN = dns.google", CERT_IPONLY, sizeof(CERT_IPONLY), "dns.google", 0 },
        { "no SAN, CN = dns.google", CERT_NOSAN, sizeof(CERT_NOSAN), "dns.google", 1 },
        { "no SAN, CN other", CERT_NOSANOTHER, sizeof(CERT_NOSANOTHER), "dns.google", 0 },
        { "wild: *.google d*.google *.*.google", CERT_WILD, sizeof(CERT_WILD), "dns.google", 0 },
        { "wild: *.dns.google", CERT_WILD, sizeof(CERT_WILD), "x.dns.google", 1 },
        { "wildok vs bare name", CERT_WILDOK, sizeof(CERT_WILDOK), "cloudflare-dns.com", 0 },
        { "embedded NUL", CERT_NUL, sizeof(CERT_NUL), "dns.google", 0 },
        { "upper case SAN", CERT_UPPER, sizeof(CERT_UPPER), "dns.google", 1 },
        { "expired: the name check does not care", CERT_EXPIRED, sizeof(CERT_EXPIRED), "dns.google", 1 },
    };
    for (size_t i = 0; i < sizeof(C) / sizeof(C[0]); i++)
        CHECK(dohm_cert_name_ok(C[i].der, C[i].len, C[i].want) == C[i].ok, "cert %s", C[i].what);
    CHECK(!dohm_cert_name_ok(NULL, 100, "dns.google"), "NULL der");
    CHECK(!dohm_cert_name_ok(CERT_GOOGLE, sizeof(CERT_GOOGLE), NULL), "NULL want");
    CHECK(!dohm_cert_name_ok(CERT_GOOGLE, sizeof(CERT_GOOGLE), ""), "empty want");
}

/* Every prefix of a certificate (heap copy of exactly that size, so ASan sees
 * any read past it) must not match unless it still holds the whole thing, and
 * single-byte changes must never crash. */
static void test_cert_hostile(void) {
    static const struct { const unsigned char *d; size_t n; const char *want; } V[] = {
        { CERT_GOOGLE, sizeof(CERT_GOOGLE), "dns.google" },
        { CERT_CLOUDFLARE, sizeof(CERT_CLOUDFLARE), "cloudflare-dns.com" },
        { CERT_NOSAN, sizeof(CERT_NOSAN), "dns.google" },
    };
    unsigned rng = 0x2468ACE1u;
    for (size_t v = 0; v < sizeof(V) / sizeof(V[0]); v++) {
        int matched_short = 0, mut_ok = 0;
        for (size_t k = 0; k <= V[v].n; k++) {
            unsigned char *b = (unsigned char *)malloc(k ? k : 1);
            if (!b) continue;
            memcpy(b, V[v].d, k);
            if (dohm_cert_name_ok(b, k, V[v].want) && k < V[v].n) matched_short++;
            free(b);
        }
        CHECK(matched_short == 0, "cert %u: a truncated certificate matched %d times", (unsigned)v, matched_short);
        for (int round = 0; round < 20000; round++) {
            unsigned char *b = (unsigned char *)malloc(V[v].n);
            size_t at;
            if (!b) continue;
            memcpy(b, V[v].d, V[v].n);
            rng = rng * 1103515245u + 12345u;
            at = (rng >> 8) % V[v].n;
            rng = rng * 1103515245u + 12345u;
            b[at] = (unsigned char)(rng >> 16);
            if (round % 3 == 0) {                  /* a second change */
                rng = rng * 1103515245u + 12345u;
                b[(rng >> 8) % V[v].n] ^= (unsigned char)(1u << ((rng >> 4) & 7));
            }
            mut_ok += dohm_cert_name_ok(b, V[v].n, V[v].want);
            free(b);
        }
        /* most single changes hit the key or signature and leave the name: just count */
        printf("  cert %u: %d of 20000 mutated copies still name %s\n", (unsigned)v, mut_ok, V[v].want);
        checks++;
    }
    /* length forms */
    {
        static const unsigned char indefinite[] = { 0x30, 0x80, 0x30, 0x80, 0, 0, 0, 0 };
        static const unsigned char longlen[] = { 0x30, 0x85, 0x01, 0x00, 0x00, 0x00, 0x00 };
        static const unsigned char hightag[] = { 0x3F, 0x01, 0x00 };
        static const unsigned char huge[] = { 0x30, 0x84, 0xFF, 0xFF, 0xFF, 0xF0, 0x30, 0x00 };
        CHECK(!dohm_cert_name_ok(indefinite, sizeof(indefinite), "dns.google"), "indefinite length");
        CHECK(!dohm_cert_name_ok(longlen, sizeof(longlen), "dns.google"), "5 length bytes");
        CHECK(!dohm_cert_name_ok(hightag, sizeof(hightag), "dns.google"), "high tag form");
        CHECK(!dohm_cert_name_ok(huge, sizeof(huge), "dns.google"), "length past the end");
        CHECK(!dohm_cert_name_ok(huge, 1, "dns.google") && !dohm_cert_name_ok(huge, 0, "dns.google"), "1 / 0 bytes");
    }
}

int main(void) {
    test_due();
    test_parse();
    test_gate();
    test_fold();
    test_outcome_table();
    test_outcome_sequences();
    test_codes();
    test_map();
    test_response();
    test_ctype();
    test_name_match();
    test_certs();
    test_cert_hostile();
    printf("m1_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
