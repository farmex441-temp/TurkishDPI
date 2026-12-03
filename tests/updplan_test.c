/* MSVC: /Isrc/app tests/updplan_test.c src/app/updplan.c src/app/updpkg.c */
/*
 * Tests the automatic updater's pure decisions (src/app/updplan.c):
 *   - schedule: every failure count, the jitter range and its ends, the
 *     clock going back, a never-run check;
 *   - install moment: EVERY combination of the facts over their interesting
 *     values (boundaries of the idle/overdue thresholds, every QUNS value and
 *     unknown ones) against a table written here from the rules as stated in
 *     updplan.h, independently of the code;
 *   - failed-tag memory and failure display; the failure count across a
 *     successful check followed by a failed download (back-off, banner);
 *     repair at start; how long another folder's journal is kept;
 *   - manifest: round trip, a list of malformed files, every one-byte change,
 *     deletion and truncation of a valid manifest (no crash; whatever parses
 *     writes back to exactly the same text - one canonical form);
 *   - WinDivert swap plan: every combination of zip contents x folder state x
 *     needed driver.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "updplan.h"
#include "updpkg.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 40) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

/* ---------- schedule ---------- */
static void test_schedule(void) {
    static const uint32_t rnds[] = { 0, 1, 2, 1799, 1800, 3600, 3601, 0x7FFFFFFFu, 0xFFFFFFFFu, 12345678u };
    for (int f = -2; f <= 6; f++) {
        uint64_t base = f <= 0 ? 6u * 3600u : f == 1 ? 3600u : f == 2 ? 6u * 3600u : 24u * 3600u;
        uint64_t j = base / 12, lo = ~(uint64_t)0, hi = 0;
        for (size_t i = 0; i < sizeof(rnds) / sizeof(rnds[0]); i++) {
            uint64_t w = updplan_wait_s(f, rnds[i]);
            CHECK(w >= base - j && w <= base + j, "fails %d rnd %u wait %lu", f, rnds[i], (unsigned long)w);
        }
        /* every value of the range is reachable and its ends are hit */
        for (uint32_t r = 0; r < 2 * j + 1; r++) {
            uint64_t w = updplan_wait_s(f, r);
            if (w < lo) lo = w;
            if (w > hi) hi = w;
        }
        CHECK(lo == base - j && hi == base + j, "fails %d range %lu..%lu", f, (unsigned long)lo,
              (unsigned long)hi);
    }
    CHECK(updplan_wait_s(0, 1800) == 6u * 3600u, "no jitter in the middle");
    /* next check */
    CHECK(updplan_next_check(1000, 0, 0, 0) == 1000, "never checked: now");
    CHECK(updplan_next_check(1000, 2000, 0, 0) == 1000, "last in the future: now");
    CHECK(updplan_next_check(100000, 1, 0, 1800) == 100000, "overdue: now");
    CHECK(updplan_next_check(1000000, 999000, 0, 1800) == 999000 + 6u * 3600u, "6 h after");
    CHECK(updplan_next_check(1000000, 999000, 1, 300) == 999000 + 3600u, "1 h after one failure");
    CHECK(updplan_next_check(1000000, 999000, 2, 1800) == 999000 + 6u * 3600u, "6 h after two");
    CHECK(updplan_next_check(1000000, 999000, 3, 7200) == 999000 + 24u * 3600u, "24 h after three");
    CHECK(updplan_next_check(1000000, 999000, 9, 7200) == 999000 + 24u * 3600u, "24 h after many");
    CHECK(updplan_next_check(1000000, 1000000, 0, 0) == 1000000 + 6u * 3600u - 1800u, "earliest end");
}

/* ---------- moment ---------- */
/* the rules as the owner stated them (a game is never interrupted) */
static int expect_moment(const updplan_facts_t *f) {
    int fs = f->quns == 2 || f->quns == 3 || f->quns == 4 || f->quns == 7;
    if (f->conflict_hold) return UPDPLAN_WAIT_BUSY;
    if (f->user_asked) return UPDPLAN_INSTALL;
    if (!f->auto_mode) return UPDPLAN_WAIT_OFF;
    if (f->next_start_only) return UPDPLAN_WAIT_NEXT_START;
    if (f->controller_busy) return UPDPLAN_WAIT_BUSY;
    if (f->quns == 1) return f->not_present_ms >= 60000u ? UPDPLAN_INSTALL : UPDPLAN_WAIT_LOCKING;
    if (fs) return UPDPLAN_WAIT_FULLSCREEN;
    if (f->window_in_use) return UPDPLAN_WAIT_WINDOW;
    if (f->staged_ms >= 604800000u && f->idle_ms >= 3600000u && f->quns == 5 && f->shell_foreground)
        return UPDPLAN_INSTALL;
    return UPDPLAN_WAIT_PRESENT;
}

static void test_moment(void) {
    static const int qv[] = { -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 99 };
    static const uint32_t np[] = { 0, 59999u, 60000u, 0xFFFFFFFFu };
    static const uint32_t idle[] = { 0, 600000u, 3599999u, 3600000u, 0xFFFFFFFFu };
    static const uint32_t staged[] = { 0, 86400000u, 604799999u, 604800000u, 0xFFFFFFFFu };
    int n = 0, installs = 0, bad = 0;
    for (int a = 0; a < 2; a++)
    for (int u = 0; u < 2; u++)
    for (int ns = 0; ns < 2; ns++)
    for (int b = 0; b < 2; b++)
    for (int c = 0; c < 2; c++)
    for (size_t q = 0; q < sizeof(qv) / sizeof(qv[0]); q++)
    for (size_t k = 0; k < sizeof(np) / sizeof(np[0]); k++)
    for (int w = 0; w < 2; w++)
    for (int sh = 0; sh < 2; sh++)
    for (size_t i = 0; i < sizeof(idle) / sizeof(idle[0]); i++)
    for (size_t s2 = 0; s2 < sizeof(staged) / sizeof(staged[0]); s2++) {
        updplan_facts_t f;
        int got, want;
        f.auto_mode = a; f.user_asked = u; f.next_start_only = ns; f.controller_busy = b; f.conflict_hold = c;
        f.quns = qv[q]; f.not_present_ms = np[k]; f.window_in_use = w; f.shell_foreground = sh;
        f.idle_ms = idle[i]; f.staged_ms = staged[s2];
        got = updplan_moment(&f);
        want = expect_moment(&f);
        n++;
        if (got != want && bad++ < 10)
            printf("FAIL a%d u%d ns%d b%d c%d q%d np %u w%d sh%d idle %u staged %u: got %s want %s\n", a, u, ns, b,
                   c, qv[q], np[k], w, sh, idle[i], staged[s2], updplan_moment_name(got), updplan_moment_name(want));
        checks++;
        if (got != want) fails++;
        if (got == UPDPLAN_INSTALL && !u) {
            installs++;
            /* the promise to a player: an automatic install only when nobody
             * is at the screen, or after a week with an hour without input
             * on the bare desktop */
            CHECK(qv[q] == 1 ? np[k] >= 60000u
                             : qv[q] == 5 && sh && idle[i] >= 3600000u && staged[s2] >= 604800000u,
                  "automatic install with someone possibly playing (q%d np %u sh%d idle %u)", qv[q], np[k], sh, idle[i]);
            CHECK(!c && !b && (!w || qv[q] == 1) && a && !ns, "never with the question open, the controller busy, the window in use (unless locked), "
                  "the switch off or after this run gave up");
        }
        if (got == UPDPLAN_INSTALL) CHECK(!c, "never with the conflict question open");
    }
    CHECK(installs > 0 && n == 2 * 2 * 2 * 2 * 2 * 11 * 4 * 2 * 2 * 5 * 5, "coverage %d", n);
    for (int m = 0; m <= UPDPLAN_WAIT_PRESENT; m++) CHECK(strcmp(updplan_moment_name(m), "?"), "name %d", m);
    CHECK(!strcmp(updplan_moment_name(42), "?"), "unknown name");
}

/* ---------- failures, failed tag ---------- */
static void test_tags(void) {
    for (int u = 0; u < 2; u++)
        for (int f = -1; f < 6; f++)
            CHECK(updplan_show_failure(u, f) == (f > 0 && (u || f >= 3)), "show u%d f%d", u, f);
    CHECK(updplan_tag_allowed("v2.1.1", "", 0), "no failed tag");
    CHECK(updplan_tag_allowed("v2.1.1", NULL, 5), "NULL failed tag");
    CHECK(updplan_tag_allowed("v2.1.1", "v2.1.1", 1), "the failed one, one strike: a second chance");
    CHECK(!updplan_tag_allowed("v2.1.1", "v2.1.1", 2), "the failed one, two strikes");
    CHECK(!updplan_tag_allowed("v2.1.1", "v2.1.1", 9), "the failed one, many strikes");
    CHECK(updplan_tag_allowed("v2.1.1", "v2.1.1", 0), "no strike (count missing): allowed");
    CHECK(updplan_tag_allowed("v2.1.2", "v2.1.1", 2), "a newer one");
    CHECK(updplan_tag_allowed("v2.1.0", "v2.1.1", 2), "another one");
    CHECK(updplan_tag_allowed("v2.1.1", "garbage", 2), "garbage failed tag ignored");
    CHECK(!updplan_tag_allowed("v2.1.1-rc1", "", 0), "pre-release never");
    CHECK(!updplan_tag_allowed("", "", 0), "empty tag never");
    /* strikes: a slow start once is a strike, twice blocks; a hard failure blocks at once */
    CHECK(updplan_strike(0, UPDPLAN_HO_TIMEOUT) == 1, "first timeout");
    CHECK(updplan_strike(1, UPDPLAN_HO_TIMEOUT) == 2, "second timeout");
    CHECK(updplan_strike(7, UPDPLAN_HO_TIMEOUT) == 2, "capped");
    CHECK(updplan_strike(-3, UPDPLAN_HO_TIMEOUT) == 1, "a broken stored count");
    CHECK(updplan_strike(0, UPDPLAN_HO_HARD) == 2 && updplan_strike(1, UPDPLAN_HO_HARD) == 2, "hard: at once");
    CHECK(updplan_strike(0, 99) == 2, "an unknown outcome counts fully");
    for (int prev = -2; prev < 5; prev++)
        for (int o = 1; o <= 2; o++)
            CHECK(updplan_tag_allowed("v2.1.1", "v2.1.1", updplan_strike(prev, o)) ==
                  (o == UPDPLAN_HO_TIMEOUT && prev <= 0), "strike prev %d outcome %d", prev, o);
    /* withdrawn / replaced releases */
    CHECK(updplan_keep_staged(1, "v2.1.1", "v2.1.1"), "the latest is the staged one: kept");
    CHECK(!updplan_keep_staged(1, "v2.1.2", "v2.1.1"), "a newer latest: dropped (fetched instead)");
    CHECK(!updplan_keep_staged(1, "v2.1.0", "v2.1.1"), "the staged one was withdrawn: dropped");
    CHECK(!updplan_keep_staged(0, "", "v2.1.1"), "nothing newer than this build: dropped");
    CHECK(updplan_keep_staged(-1, "", "v2.1.1"), "the check failed: kept");
    CHECK(updplan_keep_staged(0, "", ""), "nothing staged: nothing to drop");
    CHECK(updplan_keep_staged(1, "v2.1.1", ""), "nothing staged: nothing to drop (1)");
    CHECK(!updplan_keep_staged(1, "bad", "v2.1.1"), "a broken latest tag: dropped");
    CHECK(!updplan_failed_cleared("v2.1.1", ""), "nothing to clear");
    CHECK(!updplan_failed_cleared("v2.1.1", "v2.1.1"), "same: kept");
    CHECK(!updplan_failed_cleared("v2.1.0", "v2.1.1"), "older: kept");
    CHECK(updplan_failed_cleared("v2.1.2", "v2.1.1"), "newer: cleared");
    CHECK(updplan_failed_cleared("v3.0.0", "v2.9.9"), "major: cleared");
    CHECK(updplan_failed_cleared("v2.1.0", "x"), "garbage: cleared");
    CHECK(!updplan_failed_cleared("bad", "v2.1.1"), "bad latest: kept");
    CHECK(updplan_item_index("TurkishDPI.exe") == 0 && updplan_item_index("turkishdpi.EXE") == 0, "exe index");
    CHECK(updplan_item_index("WinDivert64.sys") == UPDPLAN_IDX_SYS64 && updplan_item_index("WinDivert32.sys") ==
          UPDPLAN_IDX_SYS32 && updplan_item_index("WinDivert.dll") == UPDPLAN_IDX_DLL, "WinDivert indices");
    CHECK(updplan_item_index("WinDivert64.sy") < 0 && updplan_item_index("WinDivert64.sysx") < 0 &&
          updplan_item_index("") < 0, "near misses");
    for (int i = 0; i < UPDPLAN_NITEMS; i++)
        CHECK(UPDPLAN_ITEMS[i].kind == (i == 0 ? UPDPLAN_EXE : i <= 3 ? UPDPLAN_WINDIVERT : UPDPLAN_TEXT), "kind %d", i);
}

/* ---------- the failure count, repair at start, foreign journals ---------- */
static void test_fails(void) {
    int f = 0, shown_at = 0;
    uint64_t waits[6];
    CHECK(updplan_fails_after(0, UPDPLAN_R_FAILED) == 1, "first failure");
    CHECK(updplan_fails_after(5, UPDPLAN_R_FAILED) == 6, "counts on");
    CHECK(updplan_fails_after(-4, UPDPLAN_R_FAILED) == 1, "a broken count");
    CHECK(updplan_fails_after(UPDPLAN_FAILS_CAP, UPDPLAN_R_FAILED) == UPDPLAN_FAILS_CAP, "capped");
    CHECK(updplan_fails_after(0x7FFFFFFF, UPDPLAN_R_FAILED) == UPDPLAN_FAILS_CAP, "no overflow");
    CHECK(updplan_fails_after(7, UPDPLAN_R_DONE) == 0 && updplan_fails_after(0, UPDPLAN_R_DONE) == 0, "done: 0");
    /* the regression: every check succeeds, every download/verify fails.
     * The count must grow (it was reset by the check and never passed 1):
     * the waits grow to 24 h and the automatic banner appears. */
    for (int i = 0; i < 6; i++) {
        f = updplan_fails_after(f, UPDPLAN_R_FAILED);       /* the check ok, then the stage failed */
        waits[i] = updplan_wait_s(f, 1800);
        if (!shown_at && updplan_show_failure(0, f)) shown_at = i + 1;
    }
    CHECK(f == 6, "six failures in a row: %d", f);
    CHECK(shown_at == UPDPLAN_SHOW_FAILS, "automatic banner after %d (got %d)", UPDPLAN_SHOW_FAILS, shown_at);
#define IN_BAND(w, base) ((w) >= (base) - (base) / 12 && (w) <= (base) + (base) / 12)
    CHECK(IN_BAND(waits[0], 3600u) && IN_BAND(waits[1], 6u * 3600u) && IN_BAND(waits[2], 24u * 3600u) &&
          IN_BAND(waits[5], 24u * 3600u), "back-off 1 h, 6 h, then 24 h");
    f = updplan_fails_after(f, UPDPLAN_R_DONE);             /* staged at last */
    CHECK(f == 0 && updplan_wait_s(f, 1800) == 6u * 3600u, "staged: the normal interval again");
#undef IN_BAND
    /* repair at start: only a normal start */
    CHECK(updplan_repair_at_start(0, 0), "normal start repairs");
    CHECK(!updplan_repair_at_start(1, 0), "never in the process an update started (the parent holds the journal)");
    CHECK(!updplan_repair_at_start(0, 1) && !updplan_repair_at_start(1, 1), "never in --selftest");
    /* another folder's journal: kept for a while, then dropped */
    CHECK(updplan_keep_foreign_journal(1, 0), "fresh: kept");
    CHECK(updplan_keep_foreign_journal(1, (int64_t)UPDPLAN_FOREIGN_JOURNAL_S - 1), "just under the bound: kept");
    CHECK(!updplan_keep_foreign_journal(1, (int64_t)UPDPLAN_FOREIGN_JOURNAL_S), "at the bound: dropped");
    CHECK(!updplan_keep_foreign_journal(1, (int64_t)1 << 40), "ancient: dropped");
    CHECK(!updplan_keep_foreign_journal(1, -1), "from the future (clock went back): dropped");
    CHECK(!updplan_keep_foreign_journal(0, 10), "time unknown: dropped");
}

/* ---------- manifest ---------- */
static void sample(updplan_manifest_t *m, int with_wd) {
    memset(m, 0, sizeof(*m));
    strcpy(m->tag, "v2.1.1");
    for (int i = 0; i < UPDPLAN_NITEMS; i++) {
        if (!with_wd && UPDPLAN_ITEMS[i].kind == UPDPLAN_WINDIVERT) continue;
        if (i == UPDPLAN_IDX_SYS32) continue;
        m->have[i] = 1;
        m->size[i] = (uint32_t)(1000 * (i + 1) + 7);
        for (int j = 0; j < 32; j++) m->sha[i][j] = (unsigned char)(i * 31 + j * 7);
    }
}

static int parse_str(const char *s, updplan_manifest_t *m) { return updplan_manifest_parse(s, strlen(s), m); }

static void test_manifest(void) {
    updplan_manifest_t m, p;
    char buf[UPDPLAN_MANIFEST_MAX], again[UPDPLAN_MANIFEST_MAX];
    size_t n, n2;
    static const char *H = "TurkishDPI staged update 1\n";
    static const char *SHA = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
    char t[512];

    sample(&m, 1);
    n = updplan_manifest_write(&m, buf, sizeof(buf));
    CHECK(n > 0 && n == strlen(buf), "written");
    CHECK(updplan_manifest_parse(buf, n, &p) && updplan_manifest_equal(&m, &p), "round trip");
    CHECK(!updplan_manifest_write(&m, buf, n), "one byte short (no room for the terminator)");
    CHECK(updplan_manifest_write(&m, buf, n + 1) == n, "exact room");
    sample(&m, 0);
    n = updplan_manifest_write(&m, buf, sizeof(buf));
    CHECK(updplan_manifest_parse(buf, n, &p) && updplan_manifest_equal(&m, &p) && !p.have[1], "without WinDivert");
    /* equality */
    sample(&m, 1); p = m; CHECK(updplan_manifest_equal(&m, &p), "equal");
    p.sha[2][31] ^= 1; CHECK(!updplan_manifest_equal(&m, &p), "sha differs");
    p = m; p.size[0]++; CHECK(!updplan_manifest_equal(&m, &p), "size differs");
    p = m; p.have[3] = 1; CHECK(!updplan_manifest_equal(&m, &p), "file set differs");
    p = m; strcpy(p.tag, "v2.1.2"); CHECK(!updplan_manifest_equal(&m, &p), "tag differs");
    /* invalid manifests are not written */
    sample(&m, 1); m.have[0] = 0; CHECK(!updplan_manifest_write(&m, buf, sizeof(buf)), "no exe");
    sample(&m, 1); strcpy(m.tag, "v2.1"); CHECK(!updplan_manifest_write(&m, buf, sizeof(buf)), "bad tag");
    sample(&m, 1); m.size[1] = 0; CHECK(!updplan_manifest_write(&m, buf, sizeof(buf)), "size 0");
    sample(&m, 1); m.size[1] = UPD_MAX_ENTRY + 1; CHECK(!updplan_manifest_write(&m, buf, sizeof(buf)), "too large");

    /* hand-written cases */
    snprintf(t, sizeof(t), "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nend\n", H, SHA);
    CHECK(parse_str(t, &p) && p.size[0] == 5 && p.sha[0][1] == 0x11, "minimal");
    {
        static const char *bad[] = {
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nend",                 /* no final newline */
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nend\nx",              /* data after end */
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nend\n\n",             /* empty line after end */
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\n",                    /* no end */
            "%stag v2.1.1\nfile LICENSE 5 %s\nend\n",                      /* no exe */
            "%stag v2.1.1-rc1\nfile TurkishDPI.exe 5 %s\nend\n",           /* pre-release */
            "%stag  v2.1.1\nfile TurkishDPI.exe 5 %s\nend\n",              /* two spaces */
            "%stag v2.1.1\r\nfile TurkishDPI.exe 5 %s\nend\n",             /* CRLF */
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\r\nend\n",
            "%stag v2.1.1\nfile turkishdpi.exe 5 %s\nend\n",               /* name not exact */
            "%stag v2.1.1\nfile evil.exe 5 %s\nend\n",
            "%stag v2.1.1\nfile ..\\TurkishDPI.exe 5 %s\nend\n",
            "%stag v2.1.1\nfile TurkishDPI.exe 0 %s\nend\n",               /* size 0 */
            "%stag v2.1.1\nfile TurkishDPI.exe 05 %s\nend\n",              /* leading zero */
            "%stag v2.1.1\nfile TurkishDPI.exe -5 %s\nend\n",
            "%stag v2.1.1\nfile TurkishDPI.exe 33554433 %s\nend\n",        /* > UPD_MAX_ENTRY */
            "%stag v2.1.1\nfile TurkishDPI.exe 1234567890 %s\nend\n",
            "%stag v2.1.1\nfile TurkishDPI.exe 5  %s\nend\n",
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %sa\nend\n",              /* 65 hex */
            "%stag v2.1.1\nfile TurkishDPI.exe 5\nend\n%s",
            "%stag v2.1.1\nfile TurkishDPI.exe %s\nend\n",
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nfile TurkishDPI.exe 5 %s\nend\n",   /* twice */
            "%stag v2.1.1\nFILE TurkishDPI.exe 5 %s\nend\n",
            "%sfile TurkishDPI.exe 5 %s\nend\n",                           /* no tag */
            "TurkishDPI staged update 2\ntag v2.1.1\nfile TurkishDPI.exe 5 %s\nend\n%s",
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nEND\n",
            "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nend \n",
        };
        for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
            if (!strncmp(bad[i], "Turk", 4)) snprintf(t, sizeof(t), bad[i], SHA, "");
            else snprintf(t, sizeof(t), bad[i], H, SHA, SHA);
            CHECK(!parse_str(t, &p), "bad manifest %lu accepted: %s", (unsigned long)i, t);
        }
    }
    {   /* upper-case hex is not the canonical form */
        char up[65];
        for (int i = 0; i < 64; i++) up[i] = SHA[i] >= 'a' ? (char)(SHA[i] - 32) : SHA[i];
        up[64] = 0;
        snprintf(t, sizeof(t), "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nend\n", H, up);
        CHECK(!parse_str(t, &p), "upper-case hex");
    }
    CHECK(!updplan_manifest_parse(NULL, 0, &p), "NULL");
    {   /* NUL inside */
        snprintf(t, sizeof(t), "%stag v2.1.1\nfile TurkishDPI.exe 5 %s\nend\n", H, SHA);
        n = strlen(t);
        t[40] = 0;
        CHECK(!updplan_manifest_parse(t, n, &p), "NUL byte");
    }
    {   /* too long overall */
        char *big = malloc(UPDPLAN_MANIFEST_MAX + 2);
        memset(big, 'x', UPDPLAN_MANIFEST_MAX + 1);
        memcpy(big, H, strlen(H));
        CHECK(!updplan_manifest_parse(big, UPDPLAN_MANIFEST_MAX + 1, &p), "over the size limit");
        free(big);
    }

    /* every one-byte change, deletion and truncation of a full manifest */
    sample(&m, 1);
    n = updplan_manifest_write(&m, buf, sizeof(buf));
    {
        int accepted = 0;
        static const unsigned char vals[] = { 0, '\n', ' ', '0', '9', 'a', 'f', 'g', 'A', 'x', 0x80, 0xFF };
        for (size_t pos = 0; pos < n; pos++) {
            char mut[UPDPLAN_MANIFEST_MAX];
            for (size_t v = 0; v < sizeof(vals); v++) {
                if ((unsigned char)buf[pos] == vals[v]) continue;
                memcpy(mut, buf, n);
                mut[pos] = (char)vals[v];
                if (updplan_manifest_parse(mut, n, &p)) {
                    accepted++;
                    n2 = updplan_manifest_write(&p, again, sizeof(again));
                    CHECK(n2 == n && !memcmp(again, mut, n), "accepted change at %lu is not canonical", (unsigned long)pos);
                    CHECK(!updplan_manifest_equal(&p, &m), "a change that parses describes something else");
                }
            }
            memcpy(mut, buf, pos);
            memcpy(mut + pos, buf + pos + 1, n - pos - 1);
            if (updplan_manifest_parse(mut, n - 1, &p)) {
                n2 = updplan_manifest_write(&p, again, sizeof(again));
                CHECK(n2 == n - 1 && !memcmp(again, mut, n - 1), "accepted deletion at %lu is not canonical", (unsigned long)pos);
            }
            CHECK(pos == 0 || !updplan_manifest_parse(buf, pos, &p) || pos == n, "truncated at %lu accepted", (unsigned long)pos);
        }
        /* changes inside the hex digits and sizes stay valid: there are some */
        CHECK(accepted > 0, "no mutation accepted at all (hex digits should be)");
    }
}

/* ---------- swap plan ---------- */
static void test_swap(void) {
    int wd[3] = { UPDPLAN_IDX_DLL, UPDPLAN_IDX_SYS64, UPDPLAN_IDX_SYS32 };
    int combos = 0;
    for (int need = 0; need < 2; need++) {
        int needed = need ? UPDPLAN_IDX_SYS32 : UPDPLAN_IDX_SYS64;
        for (int z = 0; z < 8; z++)
        for (int f0 = 0; f0 < 3; f0++)
        for (int f1 = 0; f1 < 3; f1++)
        for (int f2 = 0; f2 < 3; f2++) {
            int in_zip[UPDPLAN_NITEMS] = { 1, 0, 0, 0, 1, 1, 1, 1, 1 }, folder[UPDPLAN_NITEMS] = { 0 };
            int act[UPDPLAN_NITEMS], ok, want_ok;
            int fs[3] = { f0, f1, f2 };
            for (int k = 0; k < 3; k++) { in_zip[wd[k]] = (z >> k) & 1; folder[wd[k]] = fs[k]; }
            ok = updplan_swap_plan(in_zip, folder, needed, act);
            want_ok = in_zip[UPDPLAN_IDX_DLL] && in_zip[needed];
            combos++;
            CHECK(ok == want_ok, "z%d f%d%d%d need %d: ok %d", z, f0, f1, f2, needed, ok);
            for (int i = 0; i < UPDPLAN_NITEMS; i++) {
                int want = UPDPLAN_A_NONE;
                if (ok && UPDPLAN_ITEMS[i].kind == UPDPLAN_WINDIVERT) {
                    if (!in_zip[i]) want = folder[i] == UPDPLAN_F_ABSENT ? UPDPLAN_A_NONE : UPDPLAN_A_KEEP;
                    else if (folder[i] == UPDPLAN_F_ABSENT) want = UPDPLAN_A_ADD;
                    else if (folder[i] == UPDPLAN_F_SAME) want = UPDPLAN_A_KEEP;
                    else want = UPDPLAN_A_REPLACE;
                }
                CHECK(act[i] == want, "z%d f%d%d%d need %d item %d: %d want %d", z, f0, f1, f2, needed, i, act[i], want);
            }
        }
    }
    {
        int in_zip[UPDPLAN_NITEMS] = { 1, 1, 1, 1 }, folder[UPDPLAN_NITEMS] = { 0 }, act[UPDPLAN_NITEMS];
        CHECK(!updplan_swap_plan(in_zip, folder, 0, act), "needed index must be a driver");
        CHECK(!updplan_swap_plan(in_zip, folder, UPDPLAN_IDX_DLL, act), "the DLL is not a driver");
    }
    CHECK(combos == 2 * 8 * 27, "swap coverage");
}

int main(void) {
    test_schedule();
    test_moment();
    test_tags();
    test_fails();
    test_manifest();
    test_swap();
    printf("updplan_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
