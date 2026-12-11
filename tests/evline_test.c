/* MSVC: /Isrc/app tests/evline_test.c src/app/evline.c */
/*
 * Tests the "EV" line formatter (src/app/evline.c): the exact text of normal
 * lines, and for hostile inputs (control characters, '=', spaces, quotes,
 * non-ASCII bytes, huge values, many pairs, NULL) the property every line
 * must keep: printable ASCII only, "EV " prefix, key=value pairs, at most
 * EV_MAX characters, terminated.
 */
#include <stdio.h>
#include <string.h>
#include "evline.h"

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; if (fails < 40) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static unsigned rng = 12345u;
static unsigned rnd(void) { rng = rng * 1103515245u + 12345u; return (rng >> 8) & 0xFFFFFFu; }

/* the property: returns 1 when the line is well formed */
static int well_formed(const char *s) {
    size_t n = strlen(s);
    const char *p;
    if (n > EV_MAX || strncmp(s, "EV ", 3) != 0) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x21 && c != ' ') return 0;
        if (c > 0x7E) return 0;
        if (c == '"' || c == '\\' || c == '\'' || c == '%' || c == '\t') return 0;
        if (c == ' ' && (i + 1 == n || s[i + 1] == ' ')) return 0;   /* no empty pair, no trailing space */
    }
    /* every space-separated token after "EV" is key=value with one '=' */
    p = s + 3;
    while (*p) {
        const char *e = strchr(p, ' ');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        int eq = 0;
        size_t at = 0;
        for (size_t i = 0; i < len; i++) if (p[i] == '=') { eq++; at = i; }
        if (eq != 1 || at == 0 || at + 1 == len) return 0;
        for (size_t i = 0; i < at; i++) {
            char c = p[i];
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return 0;
        }
        p += len;
        if (*p == ' ') p++;
    }
    return 1;
}

static void test_exact(void) {
    ev_line_t e;
    int r[3] = { 1, 0, 1 }, ms[3] = { 148, -1, 139 };
    ev_begin(&e, "trial");
    ev_int(&e, "m", 3);
    ev_ints(&e, "r", r, 3);
    ev_ints(&e, "ms", ms, 3);
    ev_frac(&e, "sc", 2, 3);
    ev_str(&e, "why", "startup");
    CHECK(!strcmp(ev_end(&e), "EV type=trial m=3 r=1,0,1 ms=148,-1,139 sc=2/3 why=startup"), "exact: %s", e.buf);
    CHECK(well_formed(e.buf), "exact well formed");

    /* type=pause (3.0.0, app.h): the two forms app.c's ev_pause writes */
    ev_begin(&e, "pause");
    ev_str(&e, "act", "start");
    ev_int(&e, "min", 60);
    CHECK(!strcmp(ev_end(&e), "EV type=pause act=start min=60"), "pause start: %s", e.buf);
    CHECK(well_formed(e.buf), "pause start well formed");
    ev_begin(&e, "pause");
    ev_str(&e, "act", "timeout");
    ev_int(&e, "late", 2147483647L);
    ev_int(&e, "held", 1);
    CHECK(!strcmp(ev_end(&e), "EV type=pause act=timeout late=2147483647 held=1"), "pause timeout: %s", e.buf);
    CHECK(well_formed(e.buf), "pause timeout well formed");

    /* type=dohm (M1, app.h): the line m1.c writes, at its longest */
    ev_begin(&e, "dohm");
    ev_int(&e, "udp", 2);
    ev_int(&e, "eng", 1);
    ev_int(&e, "cf", 1);
    ev_int(&e, "gg", 2);
    ev_int(&e, "doh", 2);
    ev_int(&e, "cfms", 2999);
    ev_int(&e, "ggms", 143);
    ev_str(&e, "cfwhy", "malformed");
    ev_str(&e, "ggwhy", "ok");
    CHECK(!strcmp(ev_end(&e),
                  "EV type=dohm udp=2 eng=1 cf=1 gg=2 doh=2 cfms=2999 ggms=143 cfwhy=malformed ggwhy=ok"),
          "dohm: %s", e.buf);
    CHECK(well_formed(e.buf) && !e.cut, "dohm well formed, not cut");

    ev_begin(&e, NULL);
    ev_str(&e, NULL, NULL);
    ev_str(&e, "", "");
    CHECK(!strcmp(ev_end(&e), "EV type=- _=- _=-"), "NULL/empty: %s", e.buf);

    ev_begin(&e, "x");
    ev_str(&e, "Key With Space", "a b=c\"d\n\x01\xC3\xA7");
    CHECK(!strcmp(ev_end(&e), "EV type=x _ey__ith__pa=a_b_c_d____"), "sanitised: %s", e.buf);
    CHECK(well_formed(e.buf), "sanitised well formed");
}

static void test_bounds(void) {
    ev_line_t e;
    char big[1000];
    memset(big, 'v', sizeof(big) - 1);
    big[sizeof(big) - 1] = 0;
    ev_begin(&e, "big");
    for (int i = 0; i < 50; i++) ev_str(&e, "k", big);
    ev_end(&e);
    CHECK(strlen(e.buf) <= EV_MAX, "length %u", (unsigned)strlen(e.buf));
    CHECK(strstr(e.buf, " cut=1") != NULL, "cut marker present");
    CHECK(well_formed(e.buf), "big well formed: %s", e.buf);
    /* the value cap */
    ev_begin(&e, "cap");
    ev_str(&e, "k", big);
    ev_end(&e);
    CHECK(strlen(e.buf) == strlen("EV type=cap k=") + EV_VAL_MAX, "value capped: %u", (unsigned)strlen(e.buf));
    /* many ints */
    {
        int many[40];
        for (int i = 0; i < 40; i++) many[i] = -2000000000 + i;
        ev_begin(&e, "ints");
        ev_ints(&e, "r", many, 40);
        ev_end(&e);
        CHECK(well_formed(e.buf) && strlen(e.buf) <= EV_MAX, "ints: %s", e.buf);
    }
    /* ev_end twice: one marker */
    ev_begin(&e, "twice");
    for (int i = 0; i < 20; i++) ev_str(&e, "k", big);
    ev_end(&e);
    ev_end(&e);
    CHECK(strstr(e.buf, " cut=1") == strrchr(e.buf, ' ') && strstr(strstr(e.buf, " cut=1") + 2, "cut=") == NULL,
          "one marker: %s", e.buf);
}

static void test_random(void) {
    for (int round = 0; round < 20000; round++) {
        ev_line_t e;
        char key[40], val[200], type[40];
        int np = (int)(rnd() % 30);
        for (size_t i = 0; i < sizeof(type) - 1; i++) type[i] = (char)(rnd() % 256);
        type[rnd() % sizeof(type)] = 0;
        type[sizeof(type) - 1] = 0;
        ev_begin(&e, type);
        for (int p = 0; p < np; p++) {
            size_t kl = rnd() % sizeof(key), vl = rnd() % sizeof(val);
            for (size_t i = 0; i < kl; i++) key[i] = (char)(1 + rnd() % 255);
            key[kl] = 0;
            for (size_t i = 0; i < vl; i++) val[i] = (char)(1 + rnd() % 255);
            val[vl] = 0;
            switch (rnd() % 3) {
            case 0: ev_str(&e, key, val); break;
            case 1: ev_int(&e, key, (long)(rnd() - 0x800000)); break;
            default: ev_frac(&e, key, (long)rnd(), -(long)rnd()); break;
            }
        }
        ev_end(&e);
        checks++;
        if (!well_formed(e.buf) || e.len != strlen(e.buf)) {
            if (++fails < 40) printf("FAIL random round %d: %s\n", round, e.buf);
        }
    }
}

int main(void) {
    test_exact();
    test_bounds();
    test_random();
    printf("evline_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
