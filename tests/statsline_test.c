/* MSVC: /Isrc/app tests/statsline_test.c src/app/statsline.c */
/*
 * Tests the engine "STATS" line parser (src/app/statsline.c): the engine's
 * own line format (src/engine/engine.c stats_print) round-trips for random
 * and extreme counters, and malformed lines are rejected without touching
 * the output. Before 3.0.0 the app used sscanf("packets=%lu https=%lu ...");
 * the hand parser gives the same values for every line the engine prints and
 * is stricter on the rest (no signs, no extra or missing spaces, no values
 * above 32 bits, nothing glued to the dns counter).
 */
#include <stdio.h>
#include <string.h>
#include "statsline.h"

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; if (fails < 40) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static unsigned rng = 20261208u;
static unsigned long rnd32(void) {
    unsigned long hi, lo;
    rng = rng * 1103515245u + 12345u; hi = (rng >> 8) & 0xFFFFu;
    rng = rng * 1103515245u + 12345u; lo = (rng >> 8) & 0xFFFFu;
    return (hi << 16) | lo;
}

/* the engine's format (the payload after "STATS ") */
static void engine_line(char *buf, size_t n, const unsigned long *v, int extra) {
    if (extra)
        snprintf(buf, n, "packets=%lu https=%lu http=%lu excluded=%lu dns=%lu maxpay=%lu in=%lu dropped=%lu "
                 "lenmis=%lu held=%lu heldsent=%lu xfull=%lu",
                 v[0], v[1], v[2], v[3], v[4], 1460ul, 7ul, 8ul, 9ul, 10ul, 11ul, 12ul);
    else
        snprintf(buf, n, "packets=%lu https=%lu http=%lu excluded=%lu dns=%lu", v[0], v[1], v[2], v[3], v[4]);
}

static void ok_line(const char *s, unsigned long a, unsigned long b, unsigned long c, unsigned long d,
                   unsigned long e) {
    unsigned long v[STATS_FIELDS] = { 1, 1, 1, 1, 1 };
    int ok = stats_line_parse(s, v);
    CHECK(ok && v[0] == a && v[1] == b && v[2] == c && v[3] == d && v[4] == e,
          "\"%s\": ok=%d %lu %lu %lu %lu %lu", s, ok, v[0], v[1], v[2], v[3], v[4]);
}

static void bad_line(const char *s) {
    unsigned long v[STATS_FIELDS] = { 11, 22, 33, 44, 55 };
    int ok = stats_line_parse(s, v);
    CHECK(!ok, "\"%s\" was accepted", s ? s : "(null)");
    CHECK(v[0] == 11 && v[1] == 22 && v[2] == 33 && v[3] == 44 && v[4] == 55, "\"%s\": output touched",
          s ? s : "(null)");
}

int main(void) {
    char buf[512];

    /* the engine's real lines */
    ok_line("packets=0 https=0 http=0 excluded=0 dns=0", 0, 0, 0, 0, 0);
    ok_line("packets=1234 https=56 http=7 excluded=3 dns=89 maxpay=1412 in=600 dropped=2 lenmis=0 held=0 "
           "heldsent=0 xfull=0", 1234, 56, 7, 3, 89);
    ok_line("packets=4294967295 https=4294967295 http=4294967295 excluded=4294967295 dns=4294967295",
           4294967295ul, 4294967295ul, 4294967295ul, 4294967295ul, 4294967295ul);
    ok_line("packets=1 https=2 http=3 excluded=4 dns=5 ", 1, 2, 3, 4, 5);       /* space, then nothing */
    ok_line("packets=1 https=2 http=3 excluded=4 dns=5 future=x y", 1, 2, 3, 4, 5);   /* later fields ignored */
    ok_line("packets=007 https=00 http=0000000000003 excluded=4 dns=5", 7, 0, 3, 4, 5);   /* leading zeros */

    /* round trip of the engine's format, random and extreme counters */
    for (int i = 0; i < 20000; i++) {
        unsigned long v[STATS_FIELDS], got[STATS_FIELDS];
        for (int k = 0; k < STATS_FIELDS; k++) {
            unsigned r = (unsigned)(rnd32() & 7u);
            v[k] = r == 0 ? 0ul : r == 1 ? 4294967295ul : r == 2 ? (rnd32() & 0xFFul) : rnd32();
        }
        engine_line(buf, sizeof(buf), v, i & 1);
        memset(got, 0xA5, sizeof(got));
        CHECK(stats_line_parse(buf, got) && !memcmp(got, v, sizeof(v)), "round trip: \"%s\"", buf);
    }

    /* malformed: rejected, output untouched */
    bad_line(NULL);
    bad_line("");
    bad_line("packets=1");
    bad_line("packets=1 https=2 http=3 excluded=4");
    bad_line("packets=1 https=2 http=3 excluded=4 dns=");
    bad_line("packets=1 https=2 http=3 excluded=4 dns=5x");            /* sscanf took 5 */
    bad_line("packets=1 https=2 http=3 excluded=4 dns=5\t");           /* only a space may follow */
    bad_line("packets=1 https=2 http=3 excluded=4 dns=5\r");
    bad_line(" packets=1 https=2 http=3 excluded=4 dns=5");            /* sscanf skipped it */
    bad_line("packets=1  https=2 http=3 excluded=4 dns=5");            /* sscanf: any run of spaces */
    bad_line("packets=1https=2 http=3 excluded=4 dns=5");              /* sscanf: no space needed */
    bad_line("packets=1\thttps=2 http=3 excluded=4 dns=5");
    bad_line("packets= 1 https=2 http=3 excluded=4 dns=5");            /* sscanf: %lu skips spaces */
    bad_line("packets=-1 https=2 http=3 excluded=4 dns=5");            /* sscanf: wrapped to 4294967295 */
    bad_line("packets=+1 https=2 http=3 excluded=4 dns=5");
    bad_line("packets=4294967296 https=2 http=3 excluded=4 dns=5");    /* above 32 bits */
    bad_line("packets=1 https=2 http=3 excluded=4 dns=99999999999999999999999");
    bad_line("packets=1 https=2 http=3 excluded=4 dns=0x10");
    bad_line("packets=x https=2 http=3 excluded=4 dns=5");
    bad_line("https=2 packets=1 http=3 excluded=4 dns=5");             /* order is fixed */
    bad_line("packets=1 http=3 https=2 excluded=4 dns=5");
    bad_line("Packets=1 https=2 http=3 excluded=4 dns=5");
    bad_line("packets:1 https=2 http=3 excluded=4 dns=5");
    bad_line("STATS packets=1 https=2 http=3 excluded=4 dns=5");       /* the caller strips "STATS " */

    /* every cut of a real line before the dns digits is rejected */
    {
        const char *full = "packets=12 https=34 http=56 excluded=78 dns=90 maxpay=1";
        size_t dnsd = strstr(full, "dns=") - full + 4;
        for (size_t n = 0; n < dnsd; n++) {
            memcpy(buf, full, n);
            buf[n] = 0;
            bad_line(buf);
        }
    }

    /* random bytes and random edits of a good line: never crash, and an
     * accepted line always has the five keys in order */
    for (int i = 0; i < 20000; i++) {
        unsigned long v[STATS_FIELDS];
        size_t len;
        strcpy(buf, "packets=12 https=34 http=56 excluded=78 dns=90 maxpay=1");
        len = strlen(buf);
        for (int k = 0; k < 3; k++) buf[rnd32() % len] = (char)(rnd32() & 0xFF);
        buf[len] = 0;
        if (i & 1) {
            size_t n = rnd32() % 64;
            for (size_t k = 0; k < n; k++) buf[k] = (char)(1 + rnd32() % 255);
            buf[n] = 0;
        }
        if (stats_line_parse(buf, v)) {
            const char *p = buf;
            const char *keys[] = { "packets=", "https=", "http=", "excluded=", "dns=" };
            int inorder = 1;
            for (int k = 0; k < STATS_FIELDS && inorder; k++) {
                p = strstr(p, keys[k]);
                inorder = p != NULL;
                if (p) p++;
            }
            CHECK(inorder && !strncmp(buf, "packets=", 8), "accepted odd line \"%s\"", buf);
        }
    }

    printf("statsline_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
