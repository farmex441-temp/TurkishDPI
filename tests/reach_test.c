/* MSVC: /Isrc/app tests/reach_test.c src/app/reach.c */
/*
 * Tests src/app/reach.c (3.0.0, plan section 2.5 item 5: unreachable built-in
 * targets). Pure: no Win32, no clock - every time is a parameter. Pinned here:
 * the verdict of one test (a "no such name" only with the control name
 * resolved in the same round, an IP block only with the link proven), a
 * "no such name" never hiding a target (S2: a forged NXDOMAIN), the pair
 * rule (two IP verdicts at least 600 s apart, the 599/600 s boundary,
 * the 7-day limit), flapping verdicts never accumulating, the re-check schedule
 * (1 h, 6 h, 24 h, then every 3 days, each boundary), a target that opens
 * counting again at once, the clock going backwards (a day at most is a stall,
 * more forgets the state), the 60 s rule (59 999 / 60 000 ms), the score (a
 * target a method can open is never hidden, an empty required set, nothing
 * open = 0), and the stored text (round trip, hostile input, saturation, only
 * the names given are ever written).
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "reach.h"

static int fails, checks;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; if (fails < 40) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

#define T0 1800000000LL   /* 2027-01-15, an arbitrary Unix time */

static reach_facts_t facts(int complete, int sys_n, int sys_real, int clean_n, int naddr, int tcp_ok, int ctl_clean,
                           int ctl_tcp) {
    reach_facts_t f;
    f.complete = complete;
    f.sys_n = sys_n;
    f.sys_real = sys_real;
    f.clean_n = clean_n;
    f.naddr = naddr;
    f.tcp_ok = tcp_ok;
    f.ctl_clean = ctl_clean;
    f.ctl_tcp = ctl_tcp;
    f.clean_nx = 0;   /* set by the cases that need a real "no such name" */
    f.finished = 1;
    return f;
}

static void test_classify(void) {
    reach_facts_t f;
    /* inconclusive rounds never decide */
    f = facts(0, 0, 0, 0, 4, 0, 1, 1);
    CHECK(reach_classify(&f) == REACH_V_NONE, "incomplete -> none");
    f = facts(0, 2, 2, 2, 4, 1, 1, 1);
    CHECK(reach_classify(&f) == REACH_V_NONE, "incomplete even with a connection -> none");
    /* any accepted connection: open */
    f = facts(1, 2, 2, 2, 4, 1, 0, 0);
    CHECK(reach_classify(&f) == REACH_V_OPEN, "a connection -> open (even without the control)");
    /* every address refused / timed out: IP only with the link proven */
    f = facts(1, 2, 2, 2, 4, 0, 1, 1);
    CHECK(reach_classify(&f) == REACH_V_IP, "no connection, control connected -> ip");
    f = facts(1, 2, 2, 2, 4, 0, 1, 0);
    CHECK(reach_classify(&f) == REACH_V_NONE, "no connection, control did not connect -> none");
    /* the network's resolver forges (block page): the clean one's addresses decide */
    f = facts(1, 1, 0, 2, 2, 0, 1, 1);
    CHECK(reach_classify(&f) == REACH_V_IP, "forged system answer, clean addresses dead -> ip");
    f = facts(1, 1, 0, 2, 2, 1, 1, 1);
    CHECK(reach_classify(&f) == REACH_V_OPEN, "forged system answer, clean address connects -> open");
    /* only forged addresses, nothing real to try */
    f = facts(1, 1, 0, 0, 0, 0, 1, 1);
    CHECK(reach_classify(&f) == REACH_V_NONE, "only a block page -> none (a DNS block, not unreachable)");
    /* no such name: only a real NXDOMAIN / NODATA answer from the clean
     * resolver, and only when it resolved the control name */
    f = facts(1, 0, 0, 0, 0, 0, 1, 1);
    f.clean_nx = 1;
    CHECK(reach_classify(&f) == REACH_V_NAME, "nxdomain, control resolved -> name");
    f = facts(1, 0, 0, 0, 0, 0, 1, 0);
    f.clean_nx = 1;
    CHECK(reach_classify(&f) == REACH_V_NAME, "nxdomain, control resolved (tcp not needed) -> name");
    f = facts(1, 0, 0, 0, 0, 0, 0, 1);
    f.clean_nx = 1;
    CHECK(reach_classify(&f) == REACH_V_NONE, "nxdomain, control not resolved -> none");
    /* a timeout, a lost packet or SERVFAIL from the clean resolver is unknown,
     * not "no such name" (clean_nx 0) */
    f = facts(1, 0, 0, 0, 0, 0, 1, 1);
    CHECK(reach_classify(&f) == REACH_V_NONE, "clean resolver silent / servfail, control resolved -> none");
    f = facts(1, 0, 0, 0, 0, 0, 0, 0);
    CHECK(reach_classify(&f) == REACH_V_NONE, "nothing at all -> none");
    /* clean_nx never matters when addresses came back */
    f = facts(1, 2, 2, 2, 4, 0, 1, 1);
    f.clean_nx = 1;
    CHECK(reach_classify(&f) == REACH_V_IP, "addresses + a stale nx flag -> ip");
}

/* drives one target to OUT with verdict v at t0 and t0 + 600 */
static void make_out(reach_t *r, int v, long long t0) {
    reach_init(r);
    reach_verdict(r, v, t0);
    reach_verdict(r, v, t0 + REACH_PAIR_MIN_S);
}

static void test_pair(void) {
    reach_t r;
    /* the ten-minute boundary */
    reach_init(&r);
    CHECK(reach_verdict(&r, REACH_V_IP, T0) == REACH_EV_PENDING, "first verdict -> pending");
    CHECK(r.state == REACH_PENDING && r.kind == REACH_K_IP && r.first == T0, "pending ip at T0");
    CHECK(reach_counts(&r), "a pending target still counts");
    CHECK(!reach_due(&r, T0 + 599), "second test not due at 599 s");
    CHECK(reach_due(&r, T0 + 600), "second test due at 600 s");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 599) == REACH_EV_NONE, "agreeing verdict at 599 s: unchanged");
    CHECK(r.state == REACH_PENDING && r.first == T0, "the first verdict stays (not restarted) at 599 s");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 600) == REACH_EV_OUT, "agreeing verdict at 600 s -> out");
    CHECK(r.state == REACH_OUT && r.since == T0 + 600 && r.next == T0 + 600 + 3600 && r.rechecks == 0,
          "out since T0+600, first re-check 1 h later");
    CHECK(!reach_counts(&r), "an out target does not count");
    /* S2: a NAME verdict never starts or completes a pair - a forged NXDOMAIN
     * (plain UDP from the clean resolver, an ISP can answer in its place)
     * must not hide a target. Repeated every 10 min for a week: still OK. */
    reach_init(&r);
    for (long long t = T0; t <= T0 + REACH_PAIR_MAX_S; t += REACH_PAIR_MIN_S) {
        int ev = reach_verdict(&r, REACH_V_NAME, t);
        if (ev != REACH_EV_NONE || r.state != REACH_OK || !reach_counts(&r)) {
            CHECK(0, "forged nxdomain at +%lld: ev %d state %d", t - T0, ev, r.state);
            break;
        }
    }
    CHECK(r.state == REACH_OK && r.kind == REACH_K_NONE && reach_counts(&r), "forged nxdomain for a week: counts");
    /* nor on a pending IP pair: the pair is dropped, the target stays due */
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, T0);
    CHECK(reach_verdict(&r, REACH_V_NAME, T0 + 600) == REACH_EV_CLEARED && r.state == REACH_OK && r.suspect &&
          reach_counts(&r) && reach_due(&r, T0 + 600), "name on pending ip: pair dropped, suspect");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 1200) == REACH_EV_PENDING && r.first == T0 + 1200,
          "the next ip verdict is a first one again");
    /* the seven-day limit: a first verdict older than that starts over */
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, T0);
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + REACH_PAIR_MAX_S) == REACH_EV_OUT, "exactly 7 days apart: still a pair");
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, T0);
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + REACH_PAIR_MAX_S + 1) == REACH_EV_PENDING, "older: pending anew");
    CHECK(r.state == REACH_PENDING && r.first == T0 + REACH_PAIR_MAX_S + 1, "the pair restarts from the new time");
    /* inconclusive verdicts change nothing */
    reach_init(&r);
    CHECK(reach_verdict(&r, REACH_V_NONE, T0) == REACH_EV_NONE && r.state == REACH_OK, "none on ok: nothing");
    reach_verdict(&r, REACH_V_IP, T0);
    CHECK(reach_verdict(&r, REACH_V_NONE, T0 + 700) == REACH_EV_NONE && r.state == REACH_PENDING && r.first == T0,
          "none on pending: nothing");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 800) == REACH_EV_OUT, "the pair still completes after a none");
}

static void test_flapping(void) {
    reach_t r;
    long long t = T0;
    /* ip, name, ip, name ... ten minutes apart never makes a pair: each name
     * drops the pending ip, each ip is a first verdict again */
    reach_init(&r);
    for (int k = 0; k < 20; k++, t += 700) {
        int ev = reach_verdict(&r, k % 2 ? REACH_V_NAME : REACH_V_IP, t);
        if (k % 2) {
            CHECK(ev == REACH_EV_CLEARED && r.state == REACH_OK && r.suspect, "flapping %d: name drops the pair", k);
        } else {
            CHECK(ev == REACH_EV_PENDING, "flapping %d: pending anew", k);
            CHECK(r.state == REACH_PENDING && r.first == t, "flapping %d: the pair restarts", k);
        }
    }
    /* ip, open, ip: the open in between clears it */
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, T0);
    CHECK(reach_verdict(&r, REACH_V_OPEN, T0 + 300) == REACH_EV_CLEARED && r.state == REACH_OK, "open clears");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 900) == REACH_EV_PENDING, "ip after open: a new first verdict");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 1200) == REACH_EV_NONE, "only 300 s after the new first: not out");
    /* a probe round that opens it in between clears it too */
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, T0);
    CHECK(reach_seen(&r, 1, T0 + 100) == REACH_EV_CLEARED && r.state == REACH_OK, "seen open clears pending");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 700) == REACH_EV_PENDING, "and the pair starts over");
    /* a round that does not open it leaves a pending pair alone */
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, T0);
    CHECK(reach_seen(&r, 0, T0 + 100) == REACH_EV_NONE && r.state == REACH_PENDING && r.first == T0,
          "seen closed keeps pending");
}

static void test_schedule(void) {
    static const long long want[] = { 3600, 21600, 86400, 259200, 259200, 259200 };
    reach_t r;
    long long t;
    CHECK(reach_delay(-5) == 3600 && reach_delay(0) == 3600 && reach_delay(1) == 21600 && reach_delay(2) == 86400 &&
          reach_delay(3) == 259200 && reach_delay(1000000) == 259200, "reach_delay table");
    make_out(&r, REACH_V_IP, T0);
    t = T0 + REACH_PAIR_MIN_S;   /* marked */
    for (int k = 0; k < 6; k++) {
        long long due = t + want[k];
        CHECK(r.next == due, "re-check %d at +%lld", k, want[k]);
        CHECK(!reach_due(&r, due - 1), "re-check %d not due 1 s early", k);
        CHECK(reach_due(&r, due), "re-check %d due on time", k);
        CHECK(reach_verdict(&r, REACH_V_IP, due) == REACH_EV_RECHECK, "re-check %d: still unreachable", k);
        CHECK(r.state == REACH_OUT && r.rechecks == k + 1 && r.since == T0 + REACH_PAIR_MIN_S, "re-check %d state", k);
        t = due;
    }
    /* a NAME re-check is not evidence: nothing changes, the re-check stays due */
    {
        long long next = r.next;
        int rc = r.rechecks;
        CHECK(reach_verdict(&r, REACH_V_NAME, next) == REACH_EV_NONE && r.kind == REACH_K_IP && r.next == next &&
              r.rechecks == rc && reach_due(&r, next), "name re-check: unchanged, still due");
    }
    /* the re-check counter saturates */
    r.rechecks = REACH_RECHECK_CAP;
    CHECK(reach_verdict(&r, REACH_V_IP, r.next) == REACH_EV_RECHECK && r.rechecks == REACH_RECHECK_CAP,
          "re-checks saturate");
    /* inconclusive re-check: nothing changes (it stays due) */
    {
        long long next = r.next;
        CHECK(reach_verdict(&r, REACH_V_NONE, next + 5) == REACH_EV_NONE && r.next == next, "none: still due");
        CHECK(reach_due(&r, next + 5), "still due after an inconclusive test");
    }
}

static void test_back(void) {
    reach_t r;
    /* an out target that opens in any probe round counts again at once */
    make_out(&r, REACH_V_IP, T0);
    CHECK(reach_seen(&r, 1, T0 + 700) == REACH_EV_BACK, "seen open -> back");
    CHECK(r.state == REACH_OK && reach_counts(&r) && !r.suspect && r.rechecks == 0 && r.since == 0, "default again");
    /* also before its re-check is due, and through a test */
    make_out(&r, REACH_V_IP, T0);
    CHECK(reach_verdict(&r, REACH_V_OPEN, T0 + 601) == REACH_EV_BACK && reach_counts(&r), "open verdict -> back");
    /* a round that does not open it changes nothing */
    make_out(&r, REACH_V_IP, T0);
    CHECK(reach_seen(&r, 0, T0 + 700) == REACH_EV_NONE && r.state == REACH_OUT, "seen closed keeps out");
    /* suspect: a counting target that failed a round is due for a test */
    reach_init(&r);
    CHECK(!reach_due(&r, T0), "a fresh target is not due");
    CHECK(reach_seen(&r, 0, T0) == REACH_EV_NONE && r.suspect && reach_due(&r, T0), "failed a round -> due");
    CHECK(reach_seen(&r, 1, T0 + 1) == REACH_EV_NONE && !r.suspect && !reach_due(&r, T0 + 1),
          "opened: not suspect (no event: it always counted)");
    reach_seen(&r, 0, T0 + 2);
    CHECK(reach_verdict(&r, REACH_V_OPEN, T0 + 3) == REACH_EV_NONE && !r.suspect, "open test clears suspect");
}

static void test_clock(void) {
    reach_t r;
    /* behind by up to a day: a stall, nothing progresses early */
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, T0 + 10000);
    CHECK(r.hw == T0 + 10000, "hw follows the clock");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 10000 - 3600) == REACH_EV_NONE, "clock 1 h back: no pair");
    CHECK(r.state == REACH_PENDING && r.first == T0 + 10000 && r.hw == T0 + 10000, "state and hw unchanged");
    CHECK(!reach_due(&r, T0 + 10000 - 3600), "clock back: not due");
    CHECK(!reach_due(&r, T0 + 10000 + 599), "599 s after the first by the hw: not due");
    CHECK(reach_verdict(&r, REACH_V_IP, T0 + 10000 + 600) == REACH_EV_OUT, "the real ten minutes still count");
    /* out: a clock moved back does not make a re-check due early */
    CHECK(!reach_due(&r, r.next - REACH_BEHIND_MAX_S), "out, clock back a day: not due");
    /* behind by exactly a day: still a stall */
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, T0);
    CHECK(reach_verdict(&r, REACH_V_IP, T0 - REACH_BEHIND_MAX_S) == REACH_EV_NONE && r.state == REACH_PENDING,
          "exactly a day back: stall");
    /* behind by more than a day: forgotten (counts again), hw restarts */
    CHECK(reach_seen(&r, 0, T0 - REACH_BEHIND_MAX_S - 1) == REACH_EV_CLOCK, "more than a day back: clock event");
    CHECK(r.state == REACH_OK && reach_counts(&r) && r.hw == T0 - REACH_BEHIND_MAX_S - 1 && r.suspect,
          "forgotten, then this round's failure marks it suspect");
    make_out(&r, REACH_V_IP, T0);
    CHECK(reach_verdict(&r, REACH_V_IP, T0 - 2 * REACH_BEHIND_MAX_S) == REACH_EV_PENDING,
          "out, clock far back: forgotten, the verdict is a first one again");
    CHECK(reach_counts(&r), "and it counts");
    /* hostile times: clamped, no overflow */
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, -5);
    CHECK(r.state == REACH_OK || r.first >= 0, "negative time clamped");
    reach_init(&r);
    reach_verdict(&r, REACH_V_IP, 0x7FFFFFFFFFFFFFFFLL);
    CHECK(r.hw == REACH_TIME_MAX && r.first == REACH_TIME_MAX, "huge time clamped");
    CHECK(reach_verdict(&r, REACH_V_IP, 0x7FFFFFFFFFFFFFFFLL) == REACH_EV_NONE, "no pair at the clamp (0 s apart)");
    make_out(&r, REACH_V_IP, REACH_TIME_MAX - 600);
    CHECK(r.state == REACH_OUT && r.next == REACH_TIME_MAX, "next clamped at the end of time");
    /* a state filled by hand that cannot be: the default */
    reach_init(&r);
    r.state = 7;
    CHECK(reach_counts(&r) && !reach_due(&r, T0), "unknown state counts");
    reach_init(&r);
    r.state = REACH_OUT;
    r.kind = REACH_K_IP;
    CHECK(reach_counts(&r), "out without times is not out");
}

static void test_quiet(void) {
    CHECK(reach_quiet(0, 5), "no connection known: quiet");
    CHECK(!reach_quiet(1000, 1000 + 59999), "59 999 ms: not quiet");
    CHECK(reach_quiet(1000, 1000 + 60000), "60 000 ms: quiet");
    CHECK(!reach_quiet(5000, 4000), "clock behind the stamp: not quiet");
    CHECK(reach_quiet(1, 0xFFFFFFFFFFFFFFFFULL), "far later: quiet");
}

static void test_score(void) {
    reach_t r[REACH_MAX];
    int req;
    for (int i = 0; i < REACH_MAX; i++) reach_init(&r[i]);
    /* nothing unreachable: exactly the opened count, as before */
    {
        int o[3] = { 1, 0, 1 }, z[3] = { 0, 0, 0 }, a[3] = { 1, 1, 1 };
        CHECK(reach_score(o, r, 3, &req) == 2 && req == 3, "2 of 3");
        CHECK(reach_score(z, r, 3, &req) == 0 && req == 3, "none");
        CHECK(reach_score(a, r, 3, &req) == 3 && req == 3, "all");
    }
    /* target 1 out: neutral when it does not open */
    make_out(&r[1], REACH_V_IP, T0);
    {
        int o[3] = { 1, 0, 1 }, z[3] = { 0, 0, 0 }, p[3] = { 1, 0, 0 };
        CHECK(reach_score(o, r, 3, &req) == 3 && req == 2, "the others open: full");
        CHECK(reach_score(z, r, 3, &req) == 0 && req == 2, "nothing open: 0 (the link or the preset)");
        CHECK(reach_score(p, r, 3, &req) == 2 && req == 2, "one counting target closed: not full");
    }
    /* never hides a site a method could open: an out target that opens counts */
    {
        int o[3] = { 0, 1, 0 };
        CHECK(reach_score(o, r, 3, &req) == 1 && req == 3, "out target opened: counts, the others are missed");
        CHECK(reach_score(o, r, 3, &req) < 3, "so the method is not full");
    }
    /* every target out: nothing to verify */
    make_out(&r[0], REACH_V_IP, T0);
    make_out(&r[2], REACH_V_IP, T0);
    {
        int z[3] = { 0, 0, 0 }, o[3] = { 0, 0, 1 };
        CHECK(reach_score(z, r, 3, &req) == 3 && req == 0, "empty required set: n, required 0");
        CHECK(reach_score(o, r, 3, &req) == 3 && req == 1, "one opened: it counts (required 1)");
        CHECK(reach_score(z, r, 0, &req) == 0 && req == 0, "no targets: 0 of 0");
    }
    /* n clamped */
    {
        int all[REACH_MAX] = { 1, 1, 1, 1, 1, 1, 1, 1 };
        CHECK(reach_score(all, r, 99, &req) == REACH_MAX, "n clamped");
        CHECK(reach_score(all, r, -3, NULL) == 0, "negative n");
    }
}

/* every stored field (hw is not stored: checked on its own) */
static int same(const reach_t *a, const reach_t *b) {
    return a->state == b->state && a->kind == b->kind && a->suspect == b->suspect && a->first == b->first &&
           a->since == b->since && a->next == b->next && a->rechecks == b->rechecks;
}

static int commas(const wchar_t *s) {
    int n = 0;
    for (; *s && *s != L';'; s++) n += *s == L',';
    return n;
}

static void test_store(void) {
    const wchar_t *hosts[3] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com" };
    reach_t r[3], back[3];
    wchar_t text[REACH_TEXT_CAP];
    size_t len;
    for (int i = 0; i < 3; i++) reach_init(&r[i]);
    /* all default: nothing stored */
    CHECK(reach_format_list(hosts, r, 3, text, REACH_TEXT_CAP) == 0 && text[0] == 0, "default: empty text");
    CHECK(reach_parse_list(L"", hosts, 3, back) == 0 && reach_counts(&back[0]), "empty text: defaults");
    CHECK(reach_parse_list(NULL, hosts, 3, back) == 0, "no text: defaults");
    /* a mix round-trips */
    make_out(&r[0], REACH_V_IP, T0);
    reach_verdict(&r[0], REACH_V_IP, r[0].next);   /* one re-check */
    reach_verdict(&r[2], REACH_V_IP, T0 + 50);
    reach_seen(&r[1], 0, T0 + 60);                 /* suspect */
    len = reach_format_list(hosts, r, 3, text, REACH_TEXT_CAP);
    CHECK(len > 0 && wcslen(text) == len, "formatted");
    CHECK(wcsstr(text, L"discord.com,2,1,0,0,") == text, "out entry first: %ls", text);
    CHECK(reach_parse_list(text, hosts, 3, back) == 3, "three entries read");
    for (int i = 0; i < 3; i++)
        CHECK(same(&back[i], &r[i]), "entry %d round-trips", i);
    CHECK(commas(text) == 7, "seven numbers per entry, hw not stored: %ls", text);
    /* hw is rebuilt from the stored times: exact for the out and pending
     * entries, never ahead of the real one for the suspect OK entry */
    CHECK(back[0].hw == r[0].hw, "out entry: hw rebuilt (%lld, %lld)", back[0].hw, r[0].hw);
    CHECK(back[2].hw == r[2].hw, "pending entry: hw rebuilt");
    CHECK(back[1].hw <= r[1].hw, "suspect entry: hw not ahead");
    /* a probe round that only moves the clock changes no stored text (ur= is
     * not rewritten on every round) */
    {
        wchar_t again[REACH_TEXT_CAP];
        reach_seen(&r[1], 0, T0 + 5000);   /* still suspect */
        reach_seen(&r[0], 0, T0 + 5000);   /* out, before its re-check */
        reach_seen(&r[2], 0, T0 + 5000);   /* pending, no new verdict */
        CHECK(r[1].hw == T0 + 5000, "hw moved in memory");
        CHECK(reach_format_list(hosts, r, 3, again, REACH_TEXT_CAP) == len && !wcscmp(again, text),
              "clock-only change: same text: %ls", again);
    }
    /* case-insensitive names, order free, unknown names ignored, first entry wins */
    CHECK(reach_parse_list(L"other.example,2,1,0,0,5,6,0,6;WWW.Roblox.COM,0,0,1,0,0,0,0,7;www.roblox.com,1,1,0,9,0,0,0,9",
                           hosts, 3, back) == 1, "one matching entry");
    CHECK(back[1].state == REACH_OK && back[1].suspect == 1 && back[1].hw == 7, "the first entry for a name wins");
    CHECK(back[0].state == REACH_OK && !back[0].suspect && back[2].state == REACH_OK, "others default");
    /* an eighth number is hw (texts of the first 3.0.0 builds), later fields
     * are ignored (a newer version's) */
    CHECK(reach_parse_list(L"discord.com,1,1,0,100,0,0,0,100,42,abc", hosts, 3, back) == 1 && back[0].state == REACH_PENDING &&
          back[0].kind == REACH_K_IP && back[0].first == 100 && back[0].hw == 100, "extra fields ignored");
    CHECK(reach_parse_list(L"discord.com,2,1,0,0,5,6000,1,9000", hosts, 3, back) == 1 && back[0].state == REACH_OUT &&
          back[0].hw == 9000 && back[0].rechecks == 1, "an old text with hw: hw read");
    CHECK(reach_parse_list(L"discord.com,2,1,0,0,5,6000,1", hosts, 3, back) == 1 && back[0].state == REACH_OUT &&
          back[0].hw == 5, "a new text without hw: rebuilt from since");
    /* hostile entries are dropped: the target counts */
    {
        static const wchar_t *bad[] = {
            L"discord.com,2,1,0,0,5,6",                       /* one field short */
            L"discord.com,3,1,0,0,5,6,0,6",                   /* unknown state */
            L"discord.com,2,3,0,0,5,6,0,6",                   /* unknown kind */
            L"discord.com,2,2,0,0,5,6,0,6",                   /* S2: out by name (earlier 3.0.0) */
            L"discord.com,1,2,0,100,0,0,0,6",                 /* S2: pending by name (earlier 3.0.0) */
            L"discord.com,2,1,2,0,5,6,0,6",                   /* suspect not 0/1 */
            L"discord.com,2,1,0,0,0,0,0,6",                   /* out without since/next */
            L"discord.com,1,0,0,5,0,0,0,6",                   /* pending without kind */
            L"discord.com,1,1,0,0,0,0,0,6",                   /* pending without first */
            L"discord.com,2,1,0,0,5,6,0,-6",                  /* sign */
            L"discord.com,2,1,0,0,5,6,0,99999999999999999999999", /* overflow */
            L"discord.com,2,1,0,0,5,6,0,253402300800",        /* past the time limit */
            L"discord.com,2,1,0,0,5,6,0,",                    /* empty field */
            L"disc ord.com,2,1,0,0,5,6,0,6",                  /* bad name character */
            L",2,1,0,0,5,6,0,6",                              /* no name */
            L"discord.com;2,1,0,0,5,6,0,6",                   /* separator in the wrong place */
            L"discord.com,2,1,0,0,5,6,0,6x",                  /* junk after a number */
            L"çiscord.com,2,1,0,0,5,6,0,6",              /* non-ASCII */
        };
        for (size_t k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
            CHECK(reach_parse_list(bad[k], hosts, 3, back) == 0 && reach_counts(&back[0]) && !back[0].suspect,
                  "hostile entry %u dropped", (unsigned)k);
        }
    }
    /* saturation: a huge re-check count is capped, a time at the limit is kept */
    CHECK(reach_parse_list(L"discord.com,2,1,0,0,5,253402300799,99999999,253402300799", hosts, 3, back) == 1 &&
          back[0].rechecks == REACH_RECHECK_CAP && back[0].next == REACH_TIME_MAX, "saturated fields");
    /* a long name (over the cap) is not read, nor written */
    {
        static wchar_t longname[REACH_HOST_CAP + 8], line[REACH_HOST_CAP + 64];
        const wchar_t *lh[1] = { longname };
        for (int i = 0; i < REACH_HOST_CAP + 4; i++) longname[i] = L'a';
        longname[REACH_HOST_CAP + 4] = 0;
        swprintf(line, REACH_HOST_CAP + 64, L"%ls,2,1,0,0,5,6,0,6", longname);
        CHECK(reach_parse_list(line, lh, 1, back) == 0, "over-long name not read");
        make_out(&r[0], REACH_V_IP, T0);
        CHECK(reach_format_list(lh, r, 1, text, REACH_TEXT_CAP) == 0, "over-long name not written");
    }
    /* too small a buffer: nothing (never half an entry) */
    make_out(&r[0], REACH_V_IP, T0);
    CHECK(reach_format_list(hosts, r, 3, text, 10) == 0 && text[0] == 0, "small buffer: empty");
    CHECK(reach_format_list(hosts, r, 3, text, 0) == 0, "no buffer");
    /* every target at the maximum still fits REACH_TEXT_CAP */
    {
        static wchar_t names[REACH_MAX][REACH_HOST_CAP];
        const wchar_t *nh[REACH_MAX];
        reach_t full[REACH_MAX];
        for (int i = 0; i < REACH_MAX; i++) {
            for (int k = 0; k < REACH_HOST_CAP - 1; k++) names[i][k] = (wchar_t)(L'a' + i);
            names[i][REACH_HOST_CAP - 1] = 0;
            nh[i] = names[i];
            make_out(&full[i], REACH_V_IP, REACH_TIME_MAX - 700);
            full[i].rechecks = REACH_RECHECK_CAP;
        }
        len = reach_format_list(nh, full, REACH_MAX, text, REACH_TEXT_CAP);
        CHECK(len > 0 && len < REACH_TEXT_CAP, "the largest list fits (%u)", (unsigned)len);
        {
            reach_t all[REACH_MAX];
            CHECK(reach_parse_list(text, nh, REACH_MAX, all) == REACH_MAX, "all read back");
        }
    }
    /* only the names given are written: a user's site never appears unless the
     * caller passes it (app.c passes the built-in targets only) */
    {
        const wchar_t *two[2] = { L"discord.com", L"www.roblox.com" };
        reach_t s[2];
        reach_init(&s[0]);
        make_out(&s[1], REACH_V_IP, T0);
        len = reach_format_list(two, s, 2, text, REACH_TEXT_CAP);
        CHECK(len > 0 && !wcsstr(text, L"discord.com") && wcsstr(text, L"www.roblox.com") == text,
              "default entries are not written: %ls", text);
    }
}

static void test_codes(void) {
    CHECK(!strcmp(reach_ev_code(REACH_EV_OUT), "out") && !strcmp(reach_ev_code(99), "none"), "ev codes");
    CHECK(!strcmp(reach_v_code(REACH_V_NAME), "name") && !strcmp(reach_v_code(-1), "none"), "verdict codes");
    CHECK(!strcmp(reach_kind_code(REACH_K_IP), "ip") && !strcmp(reach_kind_code(5), "none"), "kind codes");
}

int main(void) {
    test_classify();
    test_pair();
    test_flapping();
    test_schedule();
    test_back();
    test_clock();
    test_quiet();
    test_score();
    test_store();
    test_codes();
    if (fails) printf("%d failures in %d checks\n", fails, checks);
    else printf("all passed (%d checks)\n", checks);
    return fails != 0;
}
