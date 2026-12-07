/* MSVC: /Isrc/app tests/netgate_test.c src/app/netgate.c src/app/netkind.c */
/*
 * Tests the managed-network gate (src/app/netgate.c) with named scenarios:
 * a school network that intercepts (two agreeing runs), a home line with a
 * one-off odd verdict, disagreeing pairs, the proxy state's faster re-check
 * and early exit, leaving the interception state only on OPEN with two
 * control sites, captive / clock notes, the user's override, a network
 * change, the proxy scrub for an over-the-shoulder elevation, and the
 * confirmation gap (S5: one engine stop per network per 10 min).
 */
#include <stdio.h>
#include <string.h>
#include "netgate.h"

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; if (fails < 40) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static netgate_t fresh(const wchar_t *net) {
    netgate_t g;
    netgate_reset(&g);
    netgate_net(&g, net, 0);
    return g;
}

static void school_intercept(void) {
    netgate_t g = fresh(L"aabbccddeeff");
    CHECK(netgate_allowed(&g) == NK_ALLOW_ALL, "idle allows all");
    /* run 1: nothing visible, confirmation due */
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0) == NG_ACT_CONFIRM, "first run confirms");
    CHECK(!netgate_managed(&g) && netgate_allowed(&g) == NK_ALLOW_ALL, "pending changes nothing");
    /* run 2 agrees */
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 1) == NG_ACT_ENTER, "second agreeing run enters");
    CHECK(netgate_managed(&g) && netgate_allowed(&g) == 0, "managed: nothing allowed");
    CHECK(netgate_recheck_ms(&g) == NETGATE_RECHECK_INTERCEPT_MS, "30 min re-check");
    CHECK(NETGATE_RECHECK_INTERCEPT_MS == 1800000ul, "30 min");
    /* re-checks: unknown / captive / one control site open: stays */
    CHECK(netgate_result(&g, NET_UNKNOWN, 0, 0) == NG_ACT_STAY, "unknown stays");
    CHECK(netgate_result(&g, NET_CAPTIVE, 0, 0) == NG_ACT_STAY, "captive stays (intercept)");
    CHECK(netgate_result(&g, NET_OPEN, 1, 0) == NG_ACT_STAY, "open with one site stays");
    CHECK(netgate_result(&g, NET_INTERCEPT_LOCAL_AV, 2, 0) == NG_ACT_STAY, "local filter stays");
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0) == NG_ACT_STAY, "managed again stays");
    CHECK(netgate_managed(&g), "still managed");
    /* left only with OPEN and two control sites */
    CHECK(netgate_result(&g, NET_OPEN, 2, 0) == NG_ACT_LEAVE, "open with two sites leaves");
    CHECK(!netgate_managed(&g) && netgate_allowed(&g) == NK_ALLOW_ALL && netgate_recheck_ms(&g) == 0, "left");
    CHECK(g.run == 8, "run counter %d", g.run);
}

static void home_odd_once(void) {
    netgate_t g = fresh(L"home");
    /* a home line: one odd interception verdict, then OPEN */
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0) == NG_ACT_CONFIRM, "odd first");
    CHECK(netgate_result(&g, NET_OPEN, 3, 1) == NG_ACT_NONE, "confirmation open: nothing");
    CHECK(!netgate_managed(&g) && g.phase == NG_IDLE, "idle again");
    /* confirmation UNKNOWN: nothing, the attempt ends */
    CHECK(netgate_result(&g, NET_MANAGED_PROXY, 0, 0) == NG_ACT_CONFIRM, "proxy first");
    CHECK(netgate_result(&g, NET_UNKNOWN, 0, 1) == NG_ACT_NONE && g.phase == NG_IDLE, "confirmation unknown ends");
    /* disagreeing managed kinds: no state, no endless confirmations */
    CHECK(netgate_result(&g, NET_MANAGED_PROXY, 0, 0) == NG_ACT_CONFIRM, "proxy first again");
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 1) == NG_ACT_NONE && g.phase == NG_IDLE, "disagreeing pair");
    /* a confirmation without a pending verdict is not a first run */
    CHECK(netgate_result(&g, NET_MANAGED_PROXY, 0, 1) == NG_ACT_NONE && g.phase == NG_IDLE, "stray confirmation");
    /* a cancelled confirmation drops the pending verdict; a managed state survives a cancel */
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0) == NG_ACT_CONFIRM, "pending before cancel");
    netgate_cancel(&g);
    CHECK(g.phase == NG_IDLE && netgate_allowed(&g) == NK_ALLOW_ALL, "cancel drops it");
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0);
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 1);
    netgate_cancel(&g);
    CHECK(netgate_managed(&g), "cancel keeps a managed state");
    netgate_result(&g, NET_OPEN, 2, 0);
    /* unknown never changes anything */
    CHECK(netgate_result(&g, NET_UNKNOWN, 0, 0) == NG_ACT_NONE && netgate_allowed(&g) == NK_ALLOW_ALL, "unknown");
}

static void proxy_state(void) {
    netgate_t g = fresh(L"office");
    CHECK(netgate_result(&g, NET_MANAGED_PROXY, 0, 0) == NG_ACT_CONFIRM, "proxy 1");
    CHECK(netgate_result(&g, NET_MANAGED_PROXY, 0, 1) == NG_ACT_ENTER, "proxy 2 enters");
    CHECK(netgate_recheck_ms(&g) == NETGATE_RECHECK_PROXY_MS && NETGATE_RECHECK_PROXY_MS == 120000ul, "2 min");
    CHECK(netgate_result(&g, NET_MANAGED_PROXY, 0, 0) == NG_ACT_STAY, "proxy stays");
    /* left on the first run that is not MANAGED_PROXY */
    CHECK(netgate_result(&g, NET_UNKNOWN, 0, 0) == NG_ACT_LEAVE_OFFLINE && !netgate_managed(&g), "unknown -> offline");
    g = fresh(L"office");
    netgate_result(&g, NET_MANAGED_PROXY, 0, 0);
    netgate_result(&g, NET_MANAGED_PROXY, 0, 1);
    CHECK(netgate_result(&g, NET_OPEN, 1, 0) == NG_ACT_LEAVE, "open (one site) leaves the proxy state");
    g = fresh(L"office");
    netgate_result(&g, NET_MANAGED_PROXY, 0, 0);
    netgate_result(&g, NET_MANAGED_PROXY, 0, 1);
    CHECK(netgate_result(&g, NET_CAPTIVE, 0, 0) == NG_ACT_NOTE && g.note == NET_CAPTIVE, "captive note");
    CHECK(!netgate_managed(&g), "left");
    g = fresh(L"office");
    netgate_result(&g, NET_MANAGED_PROXY, 0, 0);
    netgate_result(&g, NET_MANAGED_PROXY, 0, 1);
    CHECK(netgate_result(&g, NET_INTERCEPT_LOCAL_AV, 0, 0) == NG_ACT_LEAVE, "local filter leaves proxy state");
    /* proxy state + an interception run: still managed, now interception */
    g = fresh(L"office");
    netgate_result(&g, NET_MANAGED_PROXY, 0, 0);
    netgate_result(&g, NET_MANAGED_PROXY, 0, 1);
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0) == NG_ACT_STAY && g.kind == NET_MANAGED_INTERCEPT,
          "kind taken over");
    CHECK(netgate_recheck_ms(&g) == NETGATE_RECHECK_INTERCEPT_MS, "interval follows the kind");
}

static void notes(void) {
    netgate_t g = fresh(L"cafe");
    CHECK(netgate_result(&g, NET_CAPTIVE, 0, 0) == NG_ACT_NOTE && g.note == NET_CAPTIVE, "captive");
    CHECK(netgate_allowed(&g) == (NK_ALLOW_ENGINE | NK_ALLOW_PROXY_REPAIR), "captive bits");
    CHECK(!netgate_managed(&g) && netgate_recheck_ms(&g) == 0, "captive is not managed");
    CHECK(netgate_result(&g, NET_UNKNOWN, 0, 0) == NG_ACT_NONE && g.note == NET_CAPTIVE, "unknown keeps the note");
    netgate_link_ok(&g);
    CHECK(g.note == NET_UNKNOWN && netgate_allowed(&g) == NK_ALLOW_ALL, "link ok clears");
    CHECK(netgate_result(&g, NET_CLOCK, 0, 0) == NG_ACT_NOTE && g.note == NET_CLOCK, "clock");
    CHECK(netgate_result(&g, NET_OPEN, 2, 0) == NG_ACT_NONE && g.note == NET_UNKNOWN, "open clears");
    /* a pending confirmation that finds a portal */
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0) == NG_ACT_CONFIRM, "pending");
    CHECK(netgate_result(&g, NET_CAPTIVE, 0, 1) == NG_ACT_NOTE && g.phase == NG_IDLE, "pending -> captive note");
}

static void override_and_netchange(void) {
    netgate_t g = fresh(L"school");
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0);
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 1);
    CHECK(netgate_managed(&g), "managed");
    netgate_override(&g);
    CHECK(!netgate_managed(&g) && netgate_allowed(&g) == NK_ALLOW_ALL, "override ends it");
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0) == NG_ACT_OVERRIDDEN, "overridden, no confirmation");
    CHECK(!netgate_managed(&g) && g.phase == NG_IDLE, "no state");
    /* the same network again (identified again): override kept */
    CHECK(netgate_net(&g, L"school", 1) == 1 && g.override_on, "same net");
    /* F5: an override held only in memory (its ini write failed, or kept
     * in memory on purpose) survives a re-identification that reads 0 */
    CHECK(netgate_net(&g, L"school", 0) == 1 && g.override_on, "memory override kept");
    CHECK(netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0) == NG_ACT_OVERRIDDEN, "still overridden");
    /* ... but not on another network, nor back on the first one after it */
    CHECK(netgate_net(&g, L"home", 0) == 0 && !g.override_on, "other net: no override");
    CHECK(netgate_net(&g, L"school", 0) == 0 && !g.override_on, "back: memory override gone");
    /* a stored override read for a managed network ends the state */
    g = fresh(L"school");
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0);
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 1);
    CHECK(netgate_net(&g, L"school", 1) == 1 && !netgate_managed(&g), "stored override");
    /* another network: everything reset */
    g = fresh(L"school");
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0);
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 1);
    CHECK(netgate_net(&g, L"home", 0) == 0 && !netgate_managed(&g) && g.run == 0 && g.phase == NG_IDLE, "reset");
    /* a pending verdict does not survive a network change either */
    netgate_result(&g, NET_MANAGED_PROXY, 0, 0);
    CHECK(netgate_net(&g, L"other", 0) == 0 && g.phase == NG_IDLE, "pending reset");
    /* a long id is cut, not overflowed */
    {
        wchar_t longid[100];
        for (int i = 0; i < 99; i++) longid[i] = L'a';
        longid[99] = 0;
        netgate_net(&g, longid, 0);
        CHECK(wcslen(g.net) == NETGATE_NET_LEN - 1, "cut id");
    }
}

static void scrub(void) {
    netkind_facts_t f;
    memset(&f, 0, sizeof(f));
    f.proxy_manual = f.proxy_pac = f.proxy_autodetect = f.proxy_local = f.proxy_unknown = 1;
    f.net_up = 1;
    f.nctl = 3;
    for (int i = 0; i < 3; i++) { f.ctl[i].https = DIAG_HTTPS_TIMEOUT; f.ctl[i].av = -1; f.ctl[i].op = i; }
    {
        netkind_facts_t a = f;
        a.proxy_local = a.proxy_unknown = 0;
        netgate_scrub_proxy(&a, 1);
        CHECK(netkind_classify(&a) == NET_MANAGED_PROXY, "same user: proxy facts count");
    }
    netgate_scrub_proxy(&f, 0);
    CHECK(!f.proxy_manual && !f.proxy_pac && !f.proxy_autodetect && !f.proxy_local && !f.proxy_unknown, "scrubbed");
    CHECK(netkind_classify(&f) != NET_MANAGED_PROXY, "other user: no managed proxy");
    f.proxy_manual = 1;
    netgate_scrub_proxy(&f, -1);
    CHECK(!f.proxy_manual, "unknown user scrubbed too");
    f.ctl[0].https = DIAG_HTTPS_OK;
    f.ctl[2].https = DIAG_HTTPS_OK;
    CHECK(netgate_ok_count(&f) == 2, "ok count");
    f.nctl = 99;
    CHECK(netgate_ok_count(&f) <= NETKIND_MAX_CTL, "ok count bounded");
}

/* the first verdict of a run that is not a confirmation, with the gap applied
 * as app.c's netkind_run does */
static netgate_act_t first(netgate_t *g, int kind, int engine, unsigned long long now) {
    return netgate_gap(g, netgate_result(g, kind, 0, 0), engine, now);
}

/* a confirmation run, recorded as app.c's netkind_run does */
static netgate_act_t confirm(netgate_t *g, int kind, int n_ok, unsigned long long now) {
    netgate_act_t a = netgate_result(g, kind, n_ok, 1);
    netgate_confirmed(g, a, kind, now);
    return a;
}

static void confirmation_gap(void) {
    const unsigned long long T = 5000000ull, GAP = NETGATE_CONFIRM_GAP_MS;
    netgate_t g;
    CHECK(GAP == 600000ull, "the gap is 10 minutes");
    /* S5: a home line whose site tests keep giving an odd interception verdict
     * (e.g. one bank with an unusual chain): the first one stops the engine
     * for the confirmation, which says OPEN; the next ones within 10 min are
     * only noted and the engine keeps running */
    g = fresh(L"home");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T) == NG_ACT_CONFIRM, "first verdict: confirm (stop)");
    CHECK(confirm(&g, NET_OPEN, 3, T + 20000) == NG_ACT_NONE && g.stop_valid, "confirmation open: gap starts");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 20000 + 60000) == NG_ACT_DEFERRED, "1 min later: deferred");
    CHECK(g.phase == NG_IDLE && !netgate_managed(&g) && netgate_allowed(&g) == NK_ALLOW_ALL,
          "deferred: nothing pending, nothing shown");
    CHECK(first(&g, NET_MANAGED_PROXY, 1, T + 20000 + GAP - 1) == NG_ACT_DEFERRED, "1 ms before the end: deferred");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 20000 + GAP) == NG_ACT_CONFIRM, "at 10 min: confirm again");
    /* K4-D: an inconclusive confirmation (UNKNOWN) opens no gap: the next
     * first verdict is confirmed at once */
    CHECK(confirm(&g, NET_UNKNOWN, 0, T + 20000 + GAP + 20000) == NG_ACT_NONE, "confirmation unknown: nothing");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 20000 + GAP + 30000) == NG_ACT_CONFIRM, "D: unknown: no gap");
    /* a confirmation that says OPEN again opens it again */
    CHECK(confirm(&g, NET_OPEN, 3, T + 20000 + GAP + 50000) == NG_ACT_NONE, "confirmation open");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 20000 + GAP + 60000) == NG_ACT_DEFERRED, "and deferred again");
    /* with no engine running a confirmation stops nothing: never deferred */
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 0, T + 20000 + GAP + 70000) == NG_ACT_CONFIRM, "no engine: confirm");
    CHECK(g.phase == NG_PENDING, "pending as before");
    /* K4-D: a borderline real managed network - the confirmation disagrees
     * (the other managed kind) or is inconclusive: no gap, so each first
     * verdict is confirmed and the managed state can be entered */
    g = fresh(L"borderline");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T) == NG_ACT_CONFIRM, "D: borderline first");
    CHECK(confirm(&g, NET_MANAGED_PROXY, 0, T + 20000) == NG_ACT_NONE && !g.stop_valid, "D: disagreeing kind: no gap");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 30000) == NG_ACT_CONFIRM, "D: next verdict confirmed at once");
    CHECK(confirm(&g, NET_UNKNOWN, 0, T + 50000) == NG_ACT_NONE && !g.stop_valid, "D: unknown: no gap");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 60000) == NG_ACT_CONFIRM, "D: confirmed again");
    CHECK(confirm(&g, NET_MANAGED_INTERCEPT, 0, T + 80000) == NG_ACT_ENTER && netgate_managed(&g), "D: entered");
    /* an older gap is left as it was by a confirmation with the other
     * managed kind (neither extended nor cleared) */
    g = fresh(L"older");
    first(&g, NET_MANAGED_INTERCEPT, 1, T);
    confirm(&g, NET_OPEN, 3, T + 20000);          /* gap from T + 20000 */
    first(&g, NET_MANAGED_INTERCEPT, 0, T + 30000);   /* no engine: confirmed */
    CHECK(confirm(&g, NET_MANAGED_PROXY, 0, T + 50000) == NG_ACT_NONE && g.stop_valid && g.stop_at == T + 20000,
          "D: disagreeing kind: the older gap unchanged");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 20000 + GAP - 1) == NG_ACT_DEFERRED &&
          first(&g, NET_MANAGED_INTERCEPT, 1, T + 20000 + GAP) == NG_ACT_CONFIRM, "D: it ends when it would have");
    /* a local filter (LOCAL_AV) is conclusive: it opens the gap */
    g = fresh(L"av");
    first(&g, NET_MANAGED_INTERCEPT, 1, T);
    CHECK(confirm(&g, NET_INTERCEPT_LOCAL_AV, 3, T + 20000) == NG_ACT_NONE && g.stop_valid, "D: local filter: gap");
    /* captive / clock: no gap (the engine is stopped and offline shown anyway) */
    g = fresh(L"portal");
    first(&g, NET_MANAGED_INTERCEPT, 1, T);
    CHECK(confirm(&g, NET_CAPTIVE, 0, T + 20000) == NG_ACT_NOTE && !g.stop_valid, "D: captive: no gap");
    /* a clock behind the stamp counts as inside the gap */
    g = fresh(L"home");
    first(&g, NET_MANAGED_INTERCEPT, 1, T);
    confirm(&g, NET_OPEN, 3, T);
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T - 1) == NG_ACT_DEFERRED, "clock behind: deferred");
    /* only CONFIRM is ever deferred: other actions pass unchanged */
    CHECK(netgate_gap(&g, NG_ACT_NONE, 1, T) == NG_ACT_NONE && netgate_gap(&g, NG_ACT_NOTE, 1, T) == NG_ACT_NOTE &&
          netgate_gap(&g, NG_ACT_STAY, 1, T) == NG_ACT_STAY && netgate_gap(&g, NG_ACT_ENTER, 1, T) == NG_ACT_ENTER,
          "non-confirm actions unchanged");
    /* a school network: a cancelled confirmation (the user clicked during the
     * 20 s wait) opens no gap - the next first verdict stops the engine again
     * and the pair can complete */
    g = fresh(L"school");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T) == NG_ACT_CONFIRM, "school: confirm");
    netgate_cancel(&g);   /* cancelled: netgate_confirmed is not called */
    CHECK(!g.stop_valid, "cancelled: no gap");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 30000) == NG_ACT_CONFIRM, "the next verdict confirms at once");
    CHECK(confirm(&g, NET_MANAGED_INTERCEPT, 0, T + 50000) == NG_ACT_ENTER && netgate_managed(&g), "entered");
    CHECK(!g.stop_valid, "enter: no gap");
    /* left again (OPEN with two sites); a new first verdict right after is
     * confirmed, not deferred (the enter cleared the gap) */
    CHECK(netgate_result(&g, NET_OPEN, 2, 0) == NG_ACT_LEAVE, "left");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 60000) == NG_ACT_CONFIRM, "after leaving: confirm");
    /* the managed state's re-checks are never deferred */
    confirm(&g, NET_MANAGED_INTERCEPT, 0, T + 80000);
    CHECK(first(&g, NET_UNKNOWN, 1, T + 90000) == NG_ACT_STAY && netgate_managed(&g), "re-check stays");
    /* the gap belongs to one network: another one starts without it */
    g = fresh(L"home");
    first(&g, NET_MANAGED_INTERCEPT, 1, T);
    confirm(&g, NET_OPEN, 3, T);
    CHECK(netgate_net(&g, L"cafe", 0) == 0 && !g.stop_valid, "another network: no gap");
    CHECK(first(&g, NET_MANAGED_INTERCEPT, 1, T + 1000) == NG_ACT_CONFIRM, "another network: confirm");
    /* the same network id again keeps it */
    g = fresh(L"home");
    first(&g, NET_MANAGED_INTERCEPT, 1, T);
    confirm(&g, NET_OPEN, 3, T);
    CHECK(netgate_net(&g, L"home", 0) == 1 && g.stop_valid, "same network: gap kept");
}

static void codes(void) {
    CHECK(!strcmp(netgate_act_code(NG_ACT_DEFERRED), "deferred"), "deferred code");
    for (int a = NG_ACT_NONE; a <= NG_ACT_DEFERRED; a++)
        CHECK(strcmp(netgate_act_code((netgate_act_t)a), "?") != 0, "code %d", a);
}

static void issuer_groups(void) {
    unsigned long long ids[6] = { 0xAAull, 0, 0xBBull, 0xAAull, 0xCCull, 0xBBull };
    int g[6], want[6] = { 1, 0, 2, 1, 3, 2 };
    netgate_issuer_groups(ids, 6, g);
    for (int i = 0; i < 6; i++) CHECK(g[i] == want[i], "group %d: %d want %d", i, g[i], want[i]);
    {   /* all unseen, and n = 0 writes nothing */
        unsigned long long z[3] = { 0, 0, 0 };
        int h[3] = { 9, 9, 9 };
        netgate_issuer_groups(z, 3, h);
        CHECK(h[0] == 0 && h[1] == 0 && h[2] == 0, "no certificate: 0");
        h[0] = 7;
        netgate_issuer_groups(z, 0, h);
        CHECK(h[0] == 7, "n = 0");
    }
    {   /* the same id everywhere: one group; first seen later still numbers from 1 */
        unsigned long long s[4] = { 0, 0x1234567890ull, 0x1234567890ull, 0x1234567890ull };
        int h[4];
        netgate_issuer_groups(s, 4, h);
        CHECK(h[0] == 0 && h[1] == 1 && h[2] == 1 && h[3] == 1, "one group");
    }
}

/* M1 (dohm.h): the DoH contacts only in the plain state - every phase x note x
 * override combination, then the states a real sequence produces. */
static void m1_gate(void) {
    static const int phases[] = { NG_IDLE, NG_PENDING, NG_MANAGED };
    static const int notes_[] = { NET_UNKNOWN, NET_CAPTIVE, NET_CLOCK, NET_OPEN, NET_MANAGED_PROXY };
    netgate_t g;
    CHECK(!m1_allowed(NULL), "m1: NULL");
    for (int p = 0; p < 3; p++)
        for (int n = 0; n < 5; n++)
            for (int o = 0; o < 2; o++) {
                netgate_reset(&g);
                g.phase = phases[p];
                g.note = notes_[n];
                g.override_on = o;
                CHECK(m1_allowed(&g) == (p == 0 && n == 0 && o == 0), "m1 phase %d note %d override %d", p, n, o);
            }
    g = fresh(L"aabbccddeeff");
    CHECK(m1_allowed(&g), "m1: fresh network");
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 0);
    CHECK(!m1_allowed(&g), "m1: pending");
    netgate_result(&g, NET_MANAGED_INTERCEPT, 0, 1);
    CHECK(!m1_allowed(&g), "m1: managed");
    netgate_override(&g);
    CHECK(!m1_allowed(&g) && netgate_allowed(&g) == NK_ALLOW_ALL, "m1: overridden (netgate_allowed would say all)");
    g = fresh(L"aabbccddeeff");
    netgate_result(&g, NET_CAPTIVE, 0, 0);
    CHECK(!m1_allowed(&g), "m1: captive note");
    netgate_link_ok(&g);
    CHECK(m1_allowed(&g), "m1: note cleared");
    netgate_result(&g, NET_CLOCK, 0, 0);
    CHECK(!m1_allowed(&g), "m1: clock note");
    netgate_net(&g, L"112233445566", 0);
    CHECK(m1_allowed(&g), "m1: another network starts plain");
}

static void m1_parental_vendor(void) {
    netkind_facts_t f;
    int nvendors = netkind_av_count(), seen = 0;
    memset(&f, 0, sizeof(f));
    f.nctl = 2;
    f.ctl[0].av = f.ctl[1].av = -1;
    CHECK(!m1_parental(0, NET_INTERCEPT_LOCAL_AV, &f), "parental: no kept verdict");
    CHECK(!m1_parental(1, NET_INTERCEPT_LOCAL_AV, NULL), "parental: no facts");
    CHECK(!m1_parental(1, NET_INTERCEPT_LOCAL_AV, &f), "parental: no vendor");
    for (int v = 0; v < nvendors; v++) {
        const char *name = netkind_av_name(v);
        int want = !strcmp(name, "qustodio") || !strcmp(name, "netnanny") || !strcmp(name, "adguard");
        seen += want;
        f.ctl[1].av = v;
        CHECK(m1_parental(1, NET_INTERCEPT_LOCAL_AV, &f) == want, "parental: vendor %s", name);
        CHECK(!m1_parental(1, NET_OPEN, &f), "parental: only with LOCAL_AV (%s)", name);
        CHECK(!m1_parental(1, NET_MANAGED_INTERCEPT, &f), "parental: not for managed (%s)", name);
        CHECK(!m1_parental(0, NET_INTERCEPT_LOCAL_AV, &f), "parental: not without a verdict (%s)", name);
    }
    CHECK(seen == 3, "parental: the three vendors exist in netkind's table (%d)", seen);
    f.ctl[1].av = 999;
    CHECK(!m1_parental(1, NET_INTERCEPT_LOCAL_AV, &f), "parental: index out of range");
    f.ctl[0].av = 0;
    for (int v = 0; v < nvendors; v++)
        if (!strcmp(netkind_av_name(v), "adguard")) f.ctl[3].av = v;
    f.nctl = 3;                                  /* the fourth site is not counted */
    CHECK(!m1_parental(1, NET_INTERCEPT_LOCAL_AV, &f), "parental: only nctl sites");
    f.nctl = 99;                                 /* clamped to NETKIND_MAX_CTL */
    CHECK(m1_parental(1, NET_INTERCEPT_LOCAL_AV, &f), "parental: nctl clamped");
    f.nctl = -1;
    CHECK(!m1_parental(1, NET_INTERCEPT_LOCAL_AV, &f), "parental: negative nctl");
}

int main(void) {
    m1_gate();
    m1_parental_vendor();
    issuer_groups();
    school_intercept();
    home_odd_once();
    proxy_state();
    notes();
    override_and_netchange();
    scrub();
    confirmation_gap();
    codes();
    printf("netgate_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
