/* MSVC: /Isrc/app tests/learn_test.c src/app/learn.c */
/*
 * TurkishDPI: per-network learning (src/app/learn.c) - stored records, ageing,
 * the preset order, network sections, the network id. Pure C, no Windows
 * headers: also built on Linux under ASan/UBSan.
 *
 *   gcc -O2 -Wall -Wextra -Isrc/app tests/learn_test.c src/app/learn.c -o build/learn_test
 */
#include "learn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

#define TODAY 20406   /* 2025-11-14; any day works */

static learn_rec_t rec(int t, int o, int ms, int day) {
    learn_rec_t r;
    r.trials = t; r.ok = o; r.ms = ms; r.day = day;
    return r;
}

static int sane(const learn_rec_t *r) {
    return r->trials >= 0 && r->trials <= LEARN_MAX_TRIALS && r->ok >= 0 && r->ok <= r->trials &&
           r->ms >= 0 && r->ms <= LEARN_MAX_MS && r->day >= 0 && r->day <= LEARN_MAX_DAY;
}

static int score_ok(double s) { return s > 0.0 && s < 1.0; }   /* also false for NaN */

static int is_perm(const int *o, int n) {
    int seen[LEARN_MAX_PRESETS] = { 0 };
    for (int i = 0; i < n; i++) {
        if (o[i] < 0 || o[i] >= n || seen[o[i]]) return 0;
        seen[o[i]] = 1;
    }
    return 1;
}

/* ---- 1. stored values: v2.0.2 compatibility, damaged values (finding F1-F4) */

static void test_parse_compat(void) {
    learn_rec_t r;
    wchar_t out[LEARN_VALUE_CAP];
    CHECK(learn_parse(L"12,10,150", &r) == 1);
    CHECK(r.trials == 12 && r.ok == 10 && r.ms == 150 && r.day == LEARN_DAY_NONE);
    CHECK(learn_parse(L"20,0,0", &r) == 1 && r.trials == 20 && r.ok == 0);
    CHECK(learn_parse(L"", &r) == 0 && r.trials == 0 && r.ok == 0);
    CHECK(learn_parse(NULL, &r) == 0 && r.trials == 0);
    /* new format, and a later version's extra fields are ignored */
    CHECK(learn_parse(L"7,6,140,20400", &r) == 1 && r.trials == 7 && r.ok == 6 && r.ms == 140 &&
          r.day == 20400);
    CHECK(learn_parse(L"7,6,140,20400,99,abc", &r) == 1 && r.trials == 7 && r.day == 20400);
    /* round trip: canonical values are written back unchanged (no rewrite) */
    CHECK(learn_parse(L"7,6,140,20400", &r) == 1);
    CHECK(learn_format(&r, out, LEARN_VALUE_CAP) > 0 && !wcscmp(out, L"7,6,140,20400"));
    /* an old value upgraded: same counts, a day appended */
    learn_parse(L"12,10,150", &r);
    r.day = TODAY;
    learn_format(&r, out, LEARN_VALUE_CAP);
    CHECK(!wcscmp(out, L"12,10,150,20406"));
    /* nothing learned: "" (the key is removed) */
    r = rec(0, 0, 0, TODAY);
    CHECK(learn_format(&r, out, LEARN_VALUE_CAP) == 0 && out[0] == 0);
    /* too small a buffer: empty, no overflow */
    r = rec(12, 10, 150, TODAY);
    CHECK(learn_format(&r, out, 5) == 0 && out[0] == 0);
}

static void test_parse_damaged(void) {
    static const wchar_t *bad[] = {
        L"-5,3,100", L"-2,0,0", L"5,9,100", L"99999999999999999999,1,1", L"abc", L"12,",
        L"12,x,3", L"1,1,999999999", L"4294967297,4294967297,1", L"  ", L",,,", L"+5,1,1",
        L"12,10,150,9999999", L"12,10,-1,5", L"2147483647,2147483647,2147483647,2147483647",
        L"0,5,10", L"3,3,3,-20000", L"1e5,1,1", L"0x10,1,1", L"5,5,5 trailing", L"\x00e7,1,1",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        learn_rec_t r;
        int order[2];
        learn_rec_t two[2];
        learn_parse(bad[i], &r);
        CHECK(sane(&r));
        CHECK(score_ok(learn_score(&r, TODAY)));
        two[0] = r; two[1] = rec(1, 1, 150, TODAY);
        learn_order(two, 2, TODAY, order);
        CHECK(is_perm(order, 2));
        for (int k = 0; k < 30; k++) learn_update(&r, k & 1, 2000000000, TODAY + k);
        CHECK(sane(&r));
    }
    {   /* ok > trials must not rank above a perfect record */
        learn_rec_t r[2];
        int order[2];
        learn_parse(L"1,9,100", &r[1]);
        r[0] = rec(20, 20, 100, TODAY);
        learn_order(r, 2, TODAY, order);
        CHECK(order[0] == 0);
        CHECK(learn_score(&r[1], TODAY) <= learn_score(&r[0], TODAY));
    }
    {   /* a huge count keeps its ratio when saturated */
        learn_rec_t r;
        learn_parse(L"40,30,100", &r);
        CHECK(r.trials == LEARN_MAX_TRIALS && r.ok == 15);
        learn_parse(L"999999999999,999999999999,100", &r);
        CHECK(r.trials == LEARN_MAX_TRIALS && r.ok == LEARN_MAX_TRIALS);
    }
    {   /* negative or non-numeric: never tried */
        learn_rec_t r;
        CHECK(learn_parse(L"-2,0,0", &r) == 0 && r.trials == 0);
        CHECK(learn_parse(L"abc", &r) == 0 && r.trials == 0);
        CHECK(learn_parse(L"12,10,-1,5", &r) == 0 && r.trials == 0);
    }
    {   /* a stored speed too large to blend without overflow */
        learn_rec_t r;
        learn_parse(L"1,1,2147483647", &r);
        learn_update(&r, 1, 200, TODAY);
        CHECK(r.ms > 0 && r.ms <= LEARN_MAX_MS);
    }
}

static unsigned rng = 12345;
static unsigned rnd(void) { rng = rng * 1103515245u + 12345u; return (rng >> 8) & 0xffffff; }

static void test_parse_fuzz(void) {
    static const wchar_t alpha[] = L"0123456789,,,--x 9999999";
    for (int c = 0; c < 50000; c++) {
        wchar_t s[48], out[LEARN_VALUE_CAP];
        int len = (int)(rnd() % 40);
        learn_rec_t r, r2;
        for (int i = 0; i < len; i++) s[i] = alpha[rnd() % (sizeof(alpha) / sizeof(wchar_t) - 1)];
        s[len] = 0;
        learn_parse(s, &r);
        if (!sane(&r)) { CHECK(sane(&r)); printf("  input \"%ls\"\n", s); break; }
        CHECK(score_ok(learn_score(&r, TODAY + (int)(rnd() % 400) - 200)));
        /* what is written reads back as the same record */
        if (learn_format(&r, out, LEARN_VALUE_CAP) > 0) {
            CHECK(learn_parse(out, &r2) == 1);
            CHECK(r2.trials == r.trials && r2.ok == r.ok && r2.ms == r.ms && r2.day == r.day);
        }
    }
}

/* ---- 2. ageing (finding F5) ------------------------------------------------ */

static void test_ageing(void) {
    learn_rec_t good = rec(20, 20, 150, TODAY), bad = rec(20, 0, 0, TODAY);
    double pg = 2.0, pb = -1.0;
    /* monotonic and bounded: a success fades towards 0.5 from above, a failure
     * from below, never crossing it (fully forgotten = 0.5, never tried);
     * same input, same output */
    for (int age = 0; age <= 400; age++) {
        double g = learn_score(&good, TODAY + age), b = learn_score(&bad, TODAY + age);
        CHECK(g <= pg && g >= 0.5 && g < 1.0);
        CHECK(b >= pb && b <= 0.5 && b > 0.0);
        CHECK(g == learn_score(&good, TODAY + age));
        pg = g; pb = b;
    }
    /* weighs half after one half-life */
    {
        learn_rec_t a = rec(20, 0, 0, TODAY);
        double s = learn_score(&a, TODAY + LEARN_HALF_LIFE);
        CHECK(s > 1.0 / 12.0 - 1e-9 && s < 1.0 / 12.0 + 1e-9);   /* (0+1)/(10+2) */
    }
    /* an old failure streak does not keep a preset at the bottom forever:
     * within ~2.5 months it is back among the never-tried presets */
    CHECK(learn_score(&bad, TODAY + 80) >= 0.5 - LEARN_TIER);
    {
        learn_rec_t r[2];
        int order[2];
        r[0] = rec(20, 0, 0, TODAY);   /* failed every time, long ago */
        r[1] = rec(0, 0, 0, 0);
        learn_order(r, 2, TODAY + 1, order);
        CHECK(order[0] == 1);
        learn_order(r, 2, TODAY + 90, order);
        CHECK(order[0] == 0);          /* hand-tuned order again */
    }
    /* an old success no longer outranks a fresh, equally fast record */
    {
        learn_rec_t r[2];
        int order[2];
        r[0] = rec(20, 20, 150, TODAY - 60);
        r[1] = rec(3, 3, 150, TODAY);
        learn_order(r, 2, TODAY, order);
        CHECK(order[0] == 1);
    }
    /* updating ages first: 20/20 four weeks old weighs 5/5, then the failure */
    {
        learn_rec_t r = rec(20, 20, 150, TODAY);
        learn_update(&r, 0, 0, TODAY + 28);
        CHECK(r.trials == 6 && r.ok == 5 && r.day == TODAY + 28 && r.ms == 150);
    }
    /* knowledge fades out: one result is forgotten after a half-life */
    {
        learn_rec_t r = rec(1, 1, 150, TODAY);
        CHECK(learn_known(&r, TODAY + 13));
        CHECK(!learn_known(&r, TODAY + 20));
        CHECK(learn_count_known(&r, 1, TODAY + 20) == 0);
    }
    /* a record without a day (v2.0.x) or from the future counts as today's */
    {
        learn_rec_t a = rec(10, 10, 150, LEARN_DAY_NONE), b = rec(10, 10, 150, TODAY + 50),
                    c = rec(10, 10, 150, TODAY);
        CHECK(learn_score(&a, TODAY) == learn_score(&c, TODAY));
        CHECK(learn_score(&b, TODAY) == learn_score(&c, TODAY));
        learn_update(&a, 1, 0, TODAY);
        CHECK(a.trials == 11 && a.ok == 11 && a.day == TODAY);
    }
    /* the history cap still halves */
    {
        learn_rec_t r = rec(20, 15, 150, TODAY);
        learn_update(&r, 1, 0, TODAY);
        CHECK(r.trials == 11 && r.ok == 8);
    }
}

/* ---- 3. speed-aware order (finding F6) ------------------------------------- */

static void test_order_speed(void) {
    int order[10];
    learn_rec_t r[10];
    /* new network: hand-tuned order */
    for (int i = 0; i < 10; i++) r[i] = rec(0, 0, 0, 0);
    learn_order(r, 10, TODAY, order);
    for (int i = 0; i < 10; i++) CHECK(order[i] == i);
    /* equal reliability, 6% speed difference: no reshuffle */
    r[0] = rec(10, 10, 160, TODAY);
    r[1] = rec(10, 10, 150, TODAY);
    learn_order(r, 2, TODAY, order);
    CHECK(order[0] == 0);
    /* the second preset at any speed the first is not >20% faster than or
     * slower than: the order never changes */
    for (int ms = 126; ms <= 400; ms++) {
        r[0] = rec(10, 10, 150, TODAY);
        r[1] = rec(10, 10, ms, TODAY);
        learn_order(r, 2, TODAY, order);
        CHECK(order[0] == 0);
    }
    /* more than 20% faster: first */
    r[0] = rec(10, 10, 150, TODAY);
    r[1] = rec(10, 10, 119, TODAY);
    learn_order(r, 2, TODAY, order);
    CHECK(order[0] == 1);
    r[0] = rec(10, 10, 300, TODAY);
    r[1] = rec(10, 10, 150, TODAY);
    learn_order(r, 2, TODAY, order);
    CHECK(order[0] == 1);
    /* reliability beats speed */
    r[0] = rec(10, 10, 300, TODAY);
    r[1] = rec(10, 5, 100, TODAY);
    learn_order(r, 2, TODAY, order);
    CHECK(order[0] == 0);
    /* one failure of the leader is not enough to switch (noise), two are */
    r[0] = rec(11, 10, 150, TODAY);
    r[1] = rec(10, 10, 150, TODAY);
    learn_order(r, 2, TODAY, order);
    CHECK(order[0] == 0);
    r[0] = rec(12, 10, 150, TODAY);
    learn_order(r, 2, TODAY, order);
    CHECK(order[0] == 1);
    /* measured working presets before untried ones, untried before failures */
    r[0] = rec(0, 0, 0, 0);
    r[1] = rec(3, 0, 0, TODAY);
    r[2] = rec(2, 2, 200, TODAY);
    learn_order(r, 3, TODAY, order);
    CHECK(order[0] == 2 && order[1] == 0 && order[2] == 1);
    CHECK(learn_best(r, 3, TODAY) == 2);
    r[2] = rec(2, 0, 0, TODAY);
    CHECK(learn_best(r, 3, TODAY) == -1);
    /* crafted history of a Turk Telekom-like line: three working presets at
     * 150/160/290 ms, the rest failing: 0 and 2 stay in hand-tuned order */
    for (int i = 0; i < 10; i++) r[i] = rec(4, 0, 0, TODAY);
    r[0] = rec(6, 6, 160, TODAY);
    r[2] = rec(6, 6, 150, TODAY);
    r[1] = rec(6, 6, 290, TODAY);
    learn_order(r, 10, TODAY, order);
    CHECK(order[0] == 0 && order[1] == 2 && order[2] == 1);
    CHECK(is_perm(order, 10));
}

static void test_order_fuzz(void) {
    for (int c = 0; c < 20000; c++) {
        learn_rec_t r[10];
        int order[10], order2[10], n = 1 + (int)(rnd() % 10), best, today = TODAY + (int)(rnd() % 100);
        for (int i = 0; i < n; i++) {
            int t = (int)(rnd() % 21);
            r[i] = rec(t, t ? (int)(rnd() % (t + 1)) : 0, (int)(rnd() % 3) ? (int)(rnd() % 600) : 0,
                       TODAY - (int)(rnd() % 120));
        }
        learn_order(r, n, today, order);
        learn_order(r, n, today, order2);
        CHECK(is_perm(order, n));
        CHECK(!memcmp(order, order2, sizeof(int) * n));   /* deterministic */
        /* a strictly more reliable tier comes first */
        for (int i = 0; i + 1 < n; i++)
            if (learn_score(&r[order[i + 1]], today) > learn_score(&r[order[i]], today) + LEARN_TIER + 1e-9) {
                CHECK(0);
                break;
            }
        /* one more success never moves a preset later */
        {   /* (a record of today below the cap, so the update only adds) */
            int p = (int)(rnd() % n), pos = 0, pos2 = 0, o1[10];
            learn_rec_t r1[10], r2[10];
            memcpy(r1, r, sizeof(r));
            r1[p].day = today;
            if (r1[p].trials >= LEARN_MAX_TRIALS) r1[p].trials = r1[p].ok = LEARN_MAX_TRIALS - 1;
            memcpy(r2, r1, sizeof(r1));
            learn_update(&r2[p], 1, 0, today);
            learn_order(r1, n, today, o1);
            learn_order(r2, n, today, order2);
            for (int i = 0; i < n; i++) { if (o1[i] == p) pos = i; if (order2[i] == p) pos2 = i; }
            CHECK(pos2 <= pos);
        }
        best = learn_best(r, n, today);
        CHECK(best == -1 || best == order[0]);
    }
    learn_order(NULL, 0, TODAY, NULL);   /* n = 0: nothing touched */
}

/* ---- 4. pruning (finding F8) ---------------------------------------------- */

static void test_prune(void) {
    int day[40];
    unsigned char cur[40], drop[40];
    int n;
    for (int i = 0; i < 40; i++) { day[i] = TODAY - 100 + i; cur[i] = 0; }
    cur[0] = 1;                                   /* in use, but the oldest */
    n = learn_prune_pick(day, cur, 40, LEARN_MAX_NETWORKS, drop);
    CHECK(n == 8);
    CHECK(drop[0] == 0);                          /* never the current one */
    for (int i = 1; i <= 8; i++) CHECK(drop[i] == 1);
    for (int i = 9; i < 40; i++) CHECK(drop[i] == 0);
    /* no more than the cap: nothing goes */
    CHECK(learn_prune_pick(day, cur, 32, LEARN_MAX_NETWORKS, drop) == 0);
    /* unknown day (v2.0.x section) counts as oldest; ties: earlier first */
    for (int i = 0; i < 5; i++) { day[i] = TODAY; cur[i] = 0; }
    day[3] = LEARN_DAY_NONE;
    n = learn_prune_pick(day, cur, 5, 3, drop);
    CHECK(n == 2 && drop[3] == 1 && drop[0] == 1 && drop[1] == 0 && drop[2] == 0 && drop[4] == 0);
    /* every one current (cannot happen) and cap 0: nothing current dropped */
    for (int i = 0; i < 5; i++) cur[i] = 1;
    CHECK(learn_prune_pick(day, cur, 5, 0, drop) == 0);
}

/* ---- 5. network id (finding F9-F11) ---------------------------------------- */

static learn_net_t net4(unsigned char a, unsigned char b, unsigned char c, unsigned char d) {
    learn_net_t n;
    memset(&n, 0, sizeof(n));
    n.has_route = 1;
    n.gw_family = 4;
    n.gw_addr[0] = a; n.gw_addr[1] = b; n.gw_addr[2] = c; n.gw_addr[3] = d;
    n.if_index = 7;
    return n;
}

static int id_chars_ok(const wchar_t *id) {
    size_t n = wcslen(id);
    if (n == 0 || n >= LEARN_ID_CAP) return 0;
    for (size_t i = 0; i < n; i++)
        if (!((id[i] >= L'0' && id[i] <= L'9') || (id[i] >= L'a' && id[i] <= L'z'))) return 0;
    return 1;
}

static void test_net_id(void) {
    static const unsigned char mac[6] = { 0x00, 0x11, 0x22, 0xaa, 0xbb, 0xcc };
    learn_net_t n;
    learn_net_memo_t memo;
    wchar_t id[LEARN_ID_CAP];
    memset(&memo, 0, sizeof(memo));

    /* v2.0 ids are kept: MAC, else the IPv4 gateway */
    n = net4(192, 168, 1, 1);
    CHECK(learn_net_id(&n, NULL, id) == LEARN_SRC_GW && !wcscmp(id, L"gwc0a80101"));
    n.has_mac = 1;                       /* an all-zero MAC (unresolved entry) is no MAC */
    CHECK(learn_net_id(&n, NULL, id) == LEARN_SRC_GW);
    memcpy(n.mac, mac, 6);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_MAC && !wcscmp(id, L"001122aabbcc"));
    /* ARP not answered a moment later (same gateway, same adapter): same id */
    n.has_mac = 0;
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_PREV && !wcscmp(id, L"001122aabbcc"));
    /* another gateway address or adapter: not the remembered network */
    n = net4(192, 168, 0, 1);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_GW && !wcscmp(id, L"gwc0a80001"));
    n = net4(192, 168, 1, 1);
    n.if_index = 9;
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_GW);
    /* IPv6-only network: the router's MAC from neighbour discovery */
    memset(&n, 0, sizeof(n));
    n.has_route = 1;
    n.gw_family = 6;
    n.gw_addr[0] = 0xfe; n.gw_addr[1] = 0x80; n.gw_addr[15] = 1;
    n.has_mac = 1;
    memcpy(n.mac, mac, 6);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_MAC && !wcscmp(id, L"001122aabbcc"));
    n.has_mac = 0;                       /* remembered for the IPv6 gateway too */
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_PREV && !wcscmp(id, L"001122aabbcc"));
    memset(&memo, 0, sizeof(memo));
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_UNKNOWN && !wcscmp(id, L"unknown"));
    /* PPPoE / VPN: default route without a next hop: the adapter */
    memset(&n, 0, sizeof(n));
    n.has_route = 1;
    n.gw_family = 0;
    n.has_guid = 1;
    for (int i = 0; i < 16; i++) n.if_guid[i] = (unsigned char)(i * 17 + 3);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_IFACE);
    CHECK(!wcsncmp(id, L"if", 2) && wcslen(id) == 14 && id_chars_ok(id));
    {
        wchar_t id2[LEARN_ID_CAP];
        learn_net_id(&n, &memo, id2);
        CHECK(!wcscmp(id, id2));         /* stable */
        n.if_guid[5] ^= 1;
        learn_net_id(&n, &memo, id2);
        CHECK(wcscmp(id, id2) != 0);     /* another adapter, another network */
    }
    n.has_guid = 0;
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_UNKNOWN);
    /* nothing at all */
    memset(&n, 0, sizeof(n));
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_UNKNOWN && !wcscmp(id, L"unknown"));
    /* gateway 0.0.0.0 reported as family 4 = on-link */
    n = net4(0, 0, 0, 0);
    CHECK(learn_net_id(&n, &memo, id) == LEARN_SRC_UNKNOWN);
    CHECK(id_chars_ok(id));
}

/* ---- 6. section text (write only what changed, in one go) ------------------ */

static void test_section(void) {
    static const wchar_t sec[] = L"Name=Wi-Fi\0e0=3,3,150\0 bt = 123\0Dns=2\0";
    size_t len = sizeof(sec) / sizeof(wchar_t) - 1;   /* without the final NUL */
    wchar_t out[256], v[32];
    learn_kv_t kv[4];
    size_t n;

    CHECK(learn_section_get(sec, len, L"e0", v, 32) == 1 && !wcscmp(v, L"3,3,150"));
    CHECK(learn_section_get(sec, len, L"BT", v, 32) == 1 && !wcscmp(v, L" 123"));
    CHECK(learn_section_get(sec, len, L"e1", v, 32) == 0 && v[0] == 0);
    CHECK(learn_section_get(sec, len, L"e0", v, 4) == 1 && !wcscmp(v, L"3,3"));

    kv[0].key = L"e0"; kv[0].value = L"4,4,150,20406";
    kv[1].key = L"u";  kv[1].value = L"20406";
    kv[2].key = L"Dns"; kv[2].value = NULL;
    n = learn_section_merge(sec, len, kv, 3, out, 256);
    {
        static const wchar_t want[] = L"Name=Wi-Fi\0e0=4,4,150,20406\0 bt = 123\0u=20406\0";
        CHECK(n == sizeof(want) / sizeof(wchar_t));
        CHECK(n && !memcmp(out, want, sizeof(want)));
    }
    /* empty section */
    n = learn_section_merge(L"", 0, kv, 2, out, 256);
    {
        static const wchar_t want[] = L"e0=4,4,150,20406\0u=20406\0";
        CHECK(n == sizeof(want) / sizeof(wchar_t) && !memcmp(out, want, sizeof(want)));
    }
    /* too small: 0, never past cap */
    {
        wchar_t small[12];
        for (int i = 0; i < 12; i++) small[i] = L'#';
        CHECK(learn_section_merge(sec, len, kv, 3, small, 12) == 0);
    }
    /* every key removed: an empty block */
    kv[0].key = L"Name"; kv[0].value = NULL;
    kv[1].key = L"e0"; kv[1].value = NULL;
    kv[2].key = L"bt"; kv[2].value = NULL;
    kv[3].key = L"dns"; kv[3].value = NULL;
    n = learn_section_merge(sec, len, kv, 4, out, 256);
    CHECK(n == 2 && out[0] == 0 && out[1] == 0);
}

static void test_day(void) {
    CHECK(learn_day_from_unix(0) == 0);
    CHECK(learn_day_from_unix(86400LL * 20406 + 5) == 20406);
    CHECK(learn_day_from_unix(-5) == LEARN_DAY_NONE);
    CHECK(learn_day_from_unix(86400LL * 1000000) == LEARN_DAY_NONE);   /* beyond LEARN_MAX_DAY */
}

int main(void) {
    test_parse_compat();
    test_parse_damaged();
    test_parse_fuzz();
    test_ageing();
    test_order_speed();
    test_order_fuzz();
    test_prune();
    test_net_id();
    test_section();
    test_day();
    if (fails) {
        printf("%d of %d checks FAILED\n", fails, checks);
        return 1;
    }
    printf("learn_test: all %d checks passed\n", checks);
    return 0;
}
