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
 *     repair at start;
 *   - install journal (S3): format 2 round trip, every one-byte change,
 *     deletion and truncation (what parses is canonical), a list of malformed
 *     journals, 2.1.0's format and later ones; which exe runs (self / new /
 *     another file); the repair's action for EVERY combination of the facts
 *     and the step for every WinDivert file state, against tables written
 *     here from updplan.h;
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
}

/* ---------- the install journal (S3) ---------- */
static void fid(updplan_fid_t *f, uint32_t vol, uint64_t id, unsigned char fill) {
    f->vol = vol;
    f->id = id;
    memset(f->sha, fill, 32);
}

/* a journal of format 2 as the updater writes it: head, a replaced DLL, an
 * added driver, the exe aside */
static size_t sample_journal(char *out, size_t cap, int with_tail) {
    updplan_fid_t s, w, dn, dold, sn;
    size_t n, k;
    fid(&s, 0x1234abcdu, 0x0001000000000a01ull, 0x11);
    fid(&w, 0x1234abcdu, 0x0001000000000b02ull, 0x22);
    fid(&dn, 0x1234abcdu, 0x00020000000000c3ull, 0x33);
    fid(&dold, 0x1234abcdu, 0x00020000000000d4ull, 0x44);
    fid(&sn, 0x1234abcdu, 0x00020000000000e5ull, 0x55);
    n = updplan_journal_head(out, cap, "v2.2.1", "v2.2.0", "C:\\Users\\u\\Downloads\\TurkishDPI x64",
                             "TurkishDPI (1).exe", &s, &w);
    if (!n || !with_tail) return n;
    if (!(k = updplan_journal_wd(out + n, cap - n, UPDPLAN_IDX_DLL, "WinDivert.dll.123456.old", &dn, &dold))) return 0;
    n += k;
    if (!(k = updplan_journal_wd(out + n, cap - n, UPDPLAN_IDX_SYS64, NULL, &sn, NULL))) return 0;
    n += k;
    if (!(k = updplan_journal_exeaside(out + n, cap - n, "TurkishDPI (1).exe.99.old"))) return 0;
    return n + k;
}

/* writes j (format 2) back in the updater's order */
static size_t rewrite(const updplan_journal_t *j, char *out, size_t cap) {
    size_t n = updplan_journal_head(out, cap, j->tag, j->from, j->dir, j->exe, &j->self, &j->newexe), k;
    if (!n) return 0;
    for (int i = 0; i < j->nwd; i++) {
        const updplan_jwd_t *w = &j->wd[i];
        if (!(k = updplan_journal_wd(out + n, cap - n, w->idx, w->added ? NULL : w->aside, &w->newf, &w->oldf))) return 0;
        n += k;
    }
    if (j->exeaside[0]) {
        if (!(k = updplan_journal_exeaside(out + n, cap - n, j->exeaside))) return 0;
        n += k;
    }
    return n;
}

static int jparse_str(const char *s, updplan_journal_t *j) { return updplan_journal_parse(s, strlen(s), j); }

static void test_journal_format(void) {
    static char txt[UPDPLAN_JOURNAL_MAX], b[UPDPLAN_JOURNAL_MAX + 64], back[UPDPLAN_JOURNAL_MAX];
    updplan_journal_t j;
    size_t n = sample_journal(txt, sizeof(txt), 1), m;
    CHECK(n > 0, "sample written");
    CHECK(updplan_journal_parse(txt, n, &j) == UPDPLAN_JF_V2, "sample parses");
    CHECK(!strcmp(j.tag, "v2.2.1") && !strcmp(j.from, "v2.2.0") && !strcmp(j.exe, "TurkishDPI (1).exe") &&
          !strcmp(j.dir, "C:\\Users\\u\\Downloads\\TurkishDPI x64"), "head fields");
    CHECK(j.self.vol == 0x1234abcdu && j.self.id == 0x0001000000000a01ull && j.self.sha[31] == 0x11 &&
          j.newexe.id == 0x0001000000000b02ull && j.newexe.sha[0] == 0x22, "exe identities");
    CHECK(j.nwd == 2 && j.wd[0].idx == UPDPLAN_IDX_DLL && !j.wd[0].added &&
          !strcmp(j.wd[0].aside, "WinDivert.dll.123456.old") && j.wd[0].newf.id == 0x00020000000000c3ull &&
          j.wd[0].oldf.id == 0x00020000000000d4ull && j.wd[0].oldf.sha[5] == 0x44, "replaced DLL");
    CHECK(j.wd[1].idx == UPDPLAN_IDX_SYS64 && j.wd[1].added && j.wd[1].newf.sha[9] == 0x55, "added driver");
    CHECK(!strcmp(j.exeaside, "TurkishDPI (1).exe.99.old"), "exe aside");
    m = rewrite(&j, back, sizeof(back));
    CHECK(m == n && !memcmp(back, txt, n), "round trip");
    /* the head alone (nothing changed yet) is a valid journal too */
    m = sample_journal(b, sizeof(b), 0);
    CHECK(m && updplan_journal_parse(b, m, &j) == UPDPLAN_JF_V2 && j.nwd == 0 && !j.exeaside[0], "head only");

    /* every one-byte change, deletion and truncation: no crash, and what
     * still parses is canonical (writes back to exactly the same text) */
    {
        static const char repl[] = { 0, '\n', ' ', '0', 'f', 'F', 'g', '-', '.', 'x', '\r', '\t', (char)0xC3 };
        int parsed = 0;
        for (size_t i = 0; i < n; i++) {
            for (size_t r = 0; r < sizeof(repl); r++) {
                if (repl[r] == txt[i]) continue;
                memcpy(b, txt, n);
                b[i] = repl[r];
                if (updplan_journal_parse(b, n, &j) == UPDPLAN_JF_V2) {
                    parsed++;
                    m = rewrite(&j, back, sizeof(back));
                    CHECK(m == n && !memcmp(back, b, n), "changed byte %u -> 0x%02x parses but is not canonical",
                          (unsigned)i, (unsigned char)repl[r]);
                }
            }
            memcpy(b, txt, i);
            memcpy(b + i, txt + i + 1, n - i - 1);
            if (updplan_journal_parse(b, n - 1, &j) == UPDPLAN_JF_V2) {
                m = rewrite(&j, back, sizeof(back));
                CHECK(m == n - 1 && !memcmp(back, b, n - 1), "deleted byte %u parses but is not canonical", (unsigned)i);
            }
            /* a prefix parses only when it ends at a line end after the head */
            if (updplan_journal_parse(txt, i, &j) != UPDPLAN_JF_BAD)
                CHECK(i > 0 && txt[i - 1] == '\n', "prefix %u parses", (unsigned)i);
        }
        CHECK(parsed > 0, "some hex changes still parse (and stay canonical)");
    }

    /* malformed journals: each is unusable */
    {
        static const struct { const char *from, *to; const char *what; } bad[] = {
            { "journal 2\n", "journal 2\r\n", "CRLF" },
            { "journal 2\n", "journal 02\n", "leading zero in the format" },
            { "journal 2\n", "journal 0\n", "format 0" },
            { "journal 2\n", "journal  2\n", "two spaces" },
            { "tag v2.2.1\n", "tag V2.2.1\n", "bad tag" },
            { "tag v2.2.1\n", "tag v2.2.1-rc1\n", "pre-release tag" },
            { "from v2.2.0\n", "from 2.2.0\n", "bad from" },
            { "from v2.2.0\n", "", "no from (2.1.0 lines under a format 2 header)" },
            { "from v2.2.0\ndir", "dir", "from missing" },
            { "tag v2.2.1\nfrom v2.2.0\n", "from v2.2.0\ntag v2.2.1\n", "order" },
            { "exe TurkishDPI (1).exe\n", "exe a\\TurkishDPI.exe\n", "exe with a backslash" },
            { "exe TurkishDPI (1).exe\n", "exe C:x.exe\n", "exe with a colon" },
            { "exe TurkishDPI (1).exe\n", "exe \n", "empty exe" },
            { "dir C:", "dir \tC:", "control character" },
            { "self 1234abcd", "self 1234ABCD", "uppercase hex" },
            { "self 1234abcd", "self 1234abc", "short volume" },
            { "self 1234abcd 0001", "self 1234abcd  0001", "two spaces in an identity" },
            { "new 1234abcd 0001000000000b02", "new 1234abcd 0001000000000b0", "short file id" },
            { "\nwd WinDivert64.sys - ", "\nwd WinDivert64.sys -- ", "bad added marker" },
            { "wd WinDivert.dll WinDivert.dll.123456.old", "wd WinDivert.dll WinDivert64.sys.123456.old", "aside of another file" },
            { "wd WinDivert.dll WinDivert.dll.123456.old", "wd WinDivert.dll WinDivert.dll..old", "aside without digits" },
            { "wd WinDivert.dll WinDivert.dll.123456.old", "wd WinDivert.dll WinDivert.dll.12345678901.old", "aside with 11 digits" },
            { "wd WinDivert.dll ", "wd winDivert.dll ", "name not in its exact case" },
            { "wd WinDivert.dll ", "wd TurkishDPI.exe ", "not a WinDivert file" },
            { "wd WinDivert64.sys - ", "wd WinDivert.dll - ", "the same file twice" },
            { "exeaside TurkishDPI (1).exe.99.old\n", "exeaside TurkishDPI.exe.99.old\n", "exe aside of another name" },
            { "exeaside TurkishDPI (1).exe.99.old\n", "exeaside TurkishDPI (1).exe.99.old\nexeaside TurkishDPI (1).exe.98.old\n", "exeaside twice" },
            { "exeaside TurkishDPI (1).exe.99.old\n", "exeaside TurkishDPI (1).exe.99.old\nend\n", "an unknown line" },
            { "exeaside TurkishDPI (1).exe.99.old\n", "exeaside TurkishDPI (1).exe.99.old", "no final newline" },
            { "exeaside TurkishDPI (1).exe.99.old\n", "exeaside TurkishDPI (1).exe.99.old\n\n", "an empty line" },
        };
        for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
            const char *at = strstr(txt, bad[i].from);
            size_t pre, fl = strlen(bad[i].from), tl = strlen(bad[i].to);
            CHECK(at != NULL, "sample has \"%s\"", bad[i].from);
            if (!at) continue;
            pre = (size_t)(at - txt);
            memcpy(b, txt, pre);
            memcpy(b + pre, bad[i].to, tl);
            memcpy(b + pre + tl, at + fl, n - pre - fl);
            CHECK(updplan_journal_parse(b, n - fl + tl, &j) == UPDPLAN_JF_BAD && j.format == 0 && !j.tag[0],
                  "malformed (%s) is refused", bad[i].what);
        }
        /* a fourth WinDivert line, an exe aside before a wd line */
        memcpy(b, txt, n);
        b[n] = 0;
        strcat(b, "wd WinDivert32.sys - 1234abcd 0000000000000001 ");
        for (int i = 0; i < 64; i++) strcat(b, "a");
        strcat(b, "\n");
        CHECK(jparse_str(b, &j) == UPDPLAN_JF_BAD, "a line after exeaside");
        /* a NUL inside */
        memcpy(b, txt, n);
        b[n / 2] = 0;
        CHECK(updplan_journal_parse(b, n, &j) == UPDPLAN_JF_BAD, "NUL byte");
        /* too large */
        memset(b, 'a', sizeof(b));
        memcpy(b, txt, n);
        CHECK(updplan_journal_parse(b, UPDPLAN_JOURNAL_MAX + 1, &j) == UPDPLAN_JF_BAD, "over the size limit");
        CHECK(updplan_journal_parse(NULL, 0, &j) == UPDPLAN_JF_BAD && updplan_journal_parse("", 0, &j) == UPDPLAN_JF_BAD,
              "empty");
        /* a dir as long as the field allows, and one byte more */
        {
            updplan_fid_t f;
            static char dir[UPDPLAN_JOURNAL_STR + 1];
            fid(&f, 1, 2, 3);
            memset(dir, 'd', UPDPLAN_JOURNAL_STR - 1);
            dir[UPDPLAN_JOURNAL_STR - 1] = 0;
            m = updplan_journal_head(b, sizeof(b), "v1.0.0", "v0.9.0", dir, "a.exe", &f, &f);
            CHECK(m && updplan_journal_parse(b, m, &j) == UPDPLAN_JF_V2 && strlen(j.dir) == UPDPLAN_JOURNAL_STR - 1,
                  "the longest dir");
            dir[UPDPLAN_JOURNAL_STR - 1] = 'd';
            dir[UPDPLAN_JOURNAL_STR] = 0;
            CHECK(!updplan_journal_head(b, sizeof(b), "v1.0.0", "v0.9.0", dir, "a.exe", &f, &f), "too long: not written");
            m = updplan_journal_head(b, sizeof(b), "v1.0.0", "v0.9.0", "x", "a.exe", &f, &f);
            {   /* the same, typed into a journal by hand */
                static char k[UPDPLAN_JOURNAL_MAX];
                const char *d = strstr(b, "\ndir x\n");
                size_t pre = (size_t)(d - b) + 5;
                memcpy(k, b, pre);
                memcpy(k + pre, dir, UPDPLAN_JOURNAL_STR);
                memcpy(k + pre + UPDPLAN_JOURNAL_STR, d + 6, m - pre - 1);
                CHECK(updplan_journal_parse(k, m - 1 + UPDPLAN_JOURNAL_STR, &j) == UPDPLAN_JF_BAD, "too long: refused");
            }
            CHECK(!updplan_journal_head(b, 100, "v1.0.0", "v0.9.0", "x", "a.exe", &f, &f), "buffer too small");
            CHECK(!updplan_journal_head(b, sizeof(b), "1.0.0", "v0.9.0", "x", "a.exe", &f, &f), "bad tag not written");
            CHECK(!updplan_journal_head(b, sizeof(b), "v1.0.0", "v0.9.0", "x", "a\\b.exe", &f, &f), "bad exe not written");
            CHECK(!updplan_journal_wd(b, sizeof(b), 0, NULL, &f, NULL), "the exe is not a WinDivert line");
            CHECK(!updplan_journal_wd(b, sizeof(b), UPDPLAN_IDX_DLL, "WinDivert.dll.x.old", &f, &f), "bad aside not written");
        }
    }

    /* 2.1.0's format: tag, dir and exe */
    {
        const char *v1 = "TurkishDPI update journal 1\ntag v2.2.0\ndir C:\\Program Files\\TurkishDPI\nexe TurkishDPI.exe\n"
                         "wd WinDivert.dll WinDivert.dll.5.old\nwd WinDivert64.sys -\nexeaside TurkishDPI.exe.7.old\n";
        CHECK(jparse_str(v1, &j) == UPDPLAN_JF_V1 && !strcmp(j.tag, "v2.2.0") &&
              !strcmp(j.dir, "C:\\Program Files\\TurkishDPI") && !strcmp(j.exe, "TurkishDPI.exe") && j.nwd == 0,
              "2.1.0 journal");
        CHECK(jparse_str("TurkishDPI update journal 1\ntag v2.2.0\ndir C:\\x\nexe a.exe\n", &j) == UPDPLAN_JF_V1, "2.1.0 head");
        CHECK(jparse_str("TurkishDPI update journal 1\ntag -\ndir C:\\x\nexe a.exe\n", &j) == UPDPLAN_JF_BAD,
              "2.1.0 without a tag");
        CHECK(jparse_str("TurkishDPI update journal 1\ntag v2.2.0\nexe a.exe\ndir C:\\x\n", &j) == UPDPLAN_JF_BAD, "2.1.0 order");
        CHECK(jparse_str("TurkishDPI update journal 1\ntag v2.2.0\ndir C:\\x\nexe a.exe\nfoo bar\n", &j) == UPDPLAN_JF_BAD,
              "2.1.0 unknown line");
    }
    /* a later format: not read */
    CHECK(jparse_str("TurkishDPI update journal 3\nanything at all\n", &j) == UPDPLAN_JF_LATER, "format 3");
    CHECK(jparse_str("TurkishDPI update journal 1000\n", &j) == UPDPLAN_JF_LATER, "format 1000");
    CHECK(jparse_str("TurkishDPI update journal 10000\n", &j) == UPDPLAN_JF_BAD, "format with 5 digits");
    CHECK(jparse_str("TurkishDPI update journal 3x\n", &j) == UPDPLAN_JF_BAD, "format 3x");
    CHECK(jparse_str("TurkishDPI update journal 03\n", &j) == UPDPLAN_JF_BAD, "format 03");
    CHECK(jparse_str("TurkishDPI update journal 3", &j) == UPDPLAN_JF_BAD, "format 3 without newline");
    CHECK(jparse_str("TurkishDPI staged update 1\n", &j) == UPDPLAN_JF_BAD, "a manifest");
}

static void test_journal_identity(void) {
    updplan_journal_t j;
    updplan_fid_t r;
    memset(&j, 0, sizeof(j));
    j.format = UPDPLAN_JF_V2;
    fid(&j.self, 7, 100, 0xAA);
    fid(&j.newexe, 7, 200, 0xBB);
    fid(&r, 7, 100, 0xAA);
    CHECK(updplan_journal_exe_is(&j, 1, &r) == UPDPLAN_JX_SELF, "the old exe itself");
    CHECK(updplan_journal_exe_is(&j, 0, &r) == UPDPLAN_JX_UNKNOWN, "not readable");
    r.sha[3] ^= 1;
    CHECK(updplan_journal_exe_is(&j, 1, &r) == UPDPLAN_JX_OTHER, "same ID, other content (overwritten in place)");
    fid(&r, 8, 100, 0xAA);
    CHECK(updplan_journal_exe_is(&j, 1, &r) == UPDPLAN_JX_OTHER, "same ID on another volume");
    fid(&r, 7, 101, 0xAA);
    CHECK(updplan_journal_exe_is(&j, 1, &r) == UPDPLAN_JX_OTHER,
          "same content, another file (a fresh extraction of the same version)");
    fid(&r, 7, 200, 0xBB);
    CHECK(updplan_journal_exe_is(&j, 1, &r) == UPDPLAN_JX_NEW, "the new exe the transaction put in place");
    fid(&r, 7, 300, 0xBB);
    CHECK(updplan_journal_exe_is(&j, 1, &r) == UPDPLAN_JX_OTHER, "the new version's bytes in another file");
    fid(&j.newexe, 7, 100, 0xAA);
    fid(&r, 7, 100, 0xAA);
    CHECK(updplan_journal_exe_is(&j, 1, &r) == UPDPLAN_JX_OTHER, "matches both (a broken journal): neither");
    j.format = UPDPLAN_JF_V1;
    CHECK(updplan_journal_exe_is(&j, 1, &r) == UPDPLAN_JX_OTHER, "2.1.0 journals name no file");
}

static void test_journal_action(void) {
    static const int64_t ages[] = { -1, 0, 3600, (int64_t)UPDPLAN_JOURNAL_KEEP_S - 1, (int64_t)UPDPLAN_JOURNAL_KEEP_S,
                                    3 * 24 * 3600, 14 * 24 * 3600, (int64_t)1 << 40 };
    int combos = 0;
    /* the window: 2 days (it was 14) */
    CHECK(UPDPLAN_JOURNAL_KEEP_S == 2u * 24u * 3600u, "keep window 2 days");
    CHECK(updplan_journal_young(1, 0) && updplan_journal_young(1, 2 * 24 * 3600 - 1), "young");
    CHECK(!updplan_journal_young(1, 2 * 24 * 3600) && !updplan_journal_young(1, 3 * 24 * 3600), "3 days: old");
    CHECK(!updplan_journal_young(1, -1) && !updplan_journal_young(0, 10), "future or unknown: old");
    for (int fmt = 0; fmt <= 4; fmt++)
        for (int same = 0; same <= 1; same++)
            for (int ex = 0; ex <= 4; ex++)
                for (int vf = 0; vf <= 1; vf++)
                    for (int vt = 0; vt <= 1; vt++)
                        for (int known = 0; known <= 1; known++)
                            for (size_t a = 0; a < sizeof(ages) / sizeof(ages[0]); a++) {
                                updplan_jfacts_t f;
                                int young = known && ages[a] >= 0 && ages[a] < 2 * 24 * 3600, want, got;
                                f.format = fmt; f.same_place = same; f.exe_is = ex; f.ver_from = vf; f.ver_tag = vt;
                                f.age_known = known; f.age_s = ages[a];
                                /* the rules, written out independently */
                                if (fmt == UPDPLAN_JF_BAD || fmt > UPDPLAN_JF_LATER) want = UPDPLAN_JA_DROP;
                                else if (fmt == UPDPLAN_JF_V2 && same && ex == UPDPLAN_JX_SELF && vf && !vt)
                                    want = UPDPLAN_JA_ROLLBACK;
                                else if (fmt == UPDPLAN_JF_V2 && same && ex == UPDPLAN_JX_NEW && vt && !vf)
                                    want = UPDPLAN_JA_COMPLETE;
                                else if (fmt == UPDPLAN_JF_V1 && same) want = UPDPLAN_JA_DROP;
                                else want = young ? UPDPLAN_JA_KEEP : UPDPLAN_JA_DROP;
                                got = updplan_journal_action(&f);
                                CHECK(got == want, "fmt %d same %d exe %d from %d tag %d age %d/#%u: %d want %d", fmt,
                                      same, ex, vf, vt, known, (unsigned)a, got, want);
                                combos++;
                            }
    CHECK(combos == 5 * 2 * 5 * 2 * 2 * 2 * 8, "action coverage");
    /* the S3 cases by name */
    {
        updplan_jfacts_t f = { UPDPLAN_JF_V2, 1, UPDPLAN_JX_OTHER, 1, 0, 1, 60 };
        CHECK(updplan_journal_action(&f) == UPDPLAN_JA_KEEP, "fresh copy of the old version, same folder: nothing touched");
        f.age_s = 3 * 24 * 3600;
        CHECK(updplan_journal_action(&f) == UPDPLAN_JA_DROP, "... and dropped after 2 days (not 14)");
        f.age_s = 60;
        f.exe_is = UPDPLAN_JX_UNKNOWN;
        CHECK(updplan_journal_action(&f) == UPDPLAN_JA_KEEP, "own exe unreadable: kept, nothing touched");
        f.exe_is = UPDPLAN_JX_SELF;
        f.same_place = 0;
        CHECK(updplan_journal_action(&f) == UPDPLAN_JA_KEEP, "the same file under another path: nothing touched");
        f.same_place = 1;
        f.ver_from = 0;
        CHECK(updplan_journal_action(&f) == UPDPLAN_JA_KEEP, "self but another version (impossible): nothing touched");
        f.format = UPDPLAN_JF_V1;
        f.exe_is = UPDPLAN_JX_OTHER;
        f.ver_tag = 1;
        CHECK(updplan_journal_action(&f) == UPDPLAN_JA_DROP, "2.1.0 journal for this folder: dropped, never acted on");
        f.same_place = 0;
        CHECK(updplan_journal_action(&f) == UPDPLAN_JA_KEEP, "2.1.0 journal for another folder: kept 2 days");
    }
}

static void test_journal_steps(void) {
    int combos = 0;
    for (int act = 0; act <= 4; act++)
        for (int added = 0; added <= 1; added++)
            for (int at = 0; at <= 4; at++)
                for (int as = 0; as <= 4; as++) {
                    int want, got = updplan_journal_wd_step(act, added, at, as);
                    if (act == UPDPLAN_JA_ROLLBACK) {
                        if (added) want = at == UPDPLAN_JS_NEW ? UPDPLAN_JW_ASIDE : at == UPDPLAN_JS_BUSY ? UPDPLAN_JW_RETRY
                                        : at == UPDPLAN_JS_ABSENT ? UPDPLAN_JW_NOTHING : UPDPLAN_JW_LEAVE;
                        else if (at == UPDPLAN_JS_OLD) want = UPDPLAN_JW_NOTHING;
                        else if (at == UPDPLAN_JS_BUSY || as == UPDPLAN_JS_BUSY) want = UPDPLAN_JW_RETRY;
                        else if (as == UPDPLAN_JS_OLD && at == UPDPLAN_JS_NEW) want = UPDPLAN_JW_RESTORE;
                        else if (as == UPDPLAN_JS_OLD && at == UPDPLAN_JS_ABSENT) want = UPDPLAN_JW_PUT_BACK;
                        else want = UPDPLAN_JW_LEAVE;
                    } else if (act == UPDPLAN_JA_COMPLETE) {
                        want = at == UPDPLAN_JS_NEW ? UPDPLAN_JW_NOTHING : at == UPDPLAN_JS_BUSY ? UPDPLAN_JW_RETRY
                             : at == UPDPLAN_JS_ABSENT ? UPDPLAN_JW_CREATE : UPDPLAN_JW_LEAVE;
                    } else {
                        want = UPDPLAN_JW_NOTHING;
                    }
                    CHECK(got == want, "act %d added %d at %d aside %d: %d want %d", act, added, at, as, got, want);
                    /* nothing moved that is not exactly the file the update wrote */
                    if (got == UPDPLAN_JW_RESTORE) CHECK(at == UPDPLAN_JS_NEW && as == UPDPLAN_JS_OLD && !added, "restore guard");
                    if (got == UPDPLAN_JW_ASIDE)
                        CHECK(act == UPDPLAN_JA_ROLLBACK && added && at == UPDPLAN_JS_NEW, "aside guard");
                    combos++;
                }
    CHECK(combos == 5 * 2 * 5 * 5, "step coverage");
    CHECK(updplan_journal_wd_step(UPDPLAN_JA_ROLLBACK, 1, UPDPLAN_JS_NEW, UPDPLAN_JS_ABSENT) == UPDPLAN_JW_ASIDE,
          "F2: the added file the update wrote is moved aside");
    CHECK(updplan_journal_wd_step(UPDPLAN_JA_ROLLBACK, 1, UPDPLAN_JS_OTHER, UPDPLAN_JS_ABSENT) == UPDPLAN_JW_LEAVE,
          "S3: any other file at an added name stays (a fresh copy's driver)");
    CHECK(updplan_journal_wd_step(UPDPLAN_JA_ROLLBACK, 0, UPDPLAN_JS_OTHER, UPDPLAN_JS_OLD) == UPDPLAN_JW_LEAVE,
          "S3: a stale put-aside file never replaces a file someone else put there");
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
    test_journal_format();
    test_journal_identity();
    test_journal_action();
    test_journal_steps();
    printf("updplan_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
