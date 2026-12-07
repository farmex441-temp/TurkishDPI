/*
 * Unit test for src/app/uidetails.c: the "Ayrıntılar" page's content
 * geometry, its scroll arithmetic (clamp, bring into view, position
 * indicator, wheel with high-resolution deltas, page keys) and its texts
 * (docs/design/V3-SPEC.md sections 3 and 10). Pure C, no Win32.
 *
 *   gcc -Isrc/app tests/uidetails_test.c src/app/uidetails.c src/app/uihome.c -o uidetails_test
 *   cl /std:c17 /utf-8 /Isrc\app tests\uidetails_test.c src\app\uidetails.c src\app\uihome.c
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "uidetails.h"

static int fails, checks;

static const char *esc(const wchar_t *w) {
    static char buf[4][600];
    static int k;
    char *b = buf[k++ & 3];
    int n = 0;
    if (!w) return "(null)";
    for (; *w && n < 590; w++) {
        unsigned c = (unsigned)*w;
        if (c >= 32 && c < 127) b[n++] = (char)c;
        else n += snprintf(b + n, 600 - (size_t)n, "\\u%04X", c & 0xFFFFu);
    }
    b[n] = 0;
    return b;
}

#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL line %d: ", __LINE__); \
                              printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CHECK_W(a, b, what) CHECK(!wcscmp((a), (b)), "%s: got \"%s\", want \"%s\"", what, esc(a), esc(b))

/* every character is 8 px wide */
static int mono(void *ctx, const wchar_t *s, int len) {
    (void)ctx;
    (void)s;
    return len * 8;
}

/* mono, counting the measurements */
static int g_calls;
static int counting(void *ctx, const wchar_t *s, int len) {
    g_calls++;
    return mono(ctx, s, len);
}

static void test_layout(void) {
    ud_in_t in;
    ud_layout_t l;
    memset(&in, 0, sizeof(in));
    in.nsites = 3;
    ud_layout(&in, &l);
    CHECK(l.row_y[UD_ROW_NET] == 0 && l.row_y[UD_ROW_LEARNED] == 160, "rows %d..%d", l.row_y[0], l.row_y[4]);
    CHECK(l.divider_y == 208, "divider %d", l.divider_y);
    CHECK(l.rescan_y == 221, "rescan %d", l.rescan_y);
    CHECK(l.sites_y == 257, "sites %d", l.sites_y);
    CHECK(l.height == 257 + 96, "height %d", l.height);
    CHECK(l.height <= UD_VIEW_H, "three sites fit the view (%d > %d)", l.height, UD_VIEW_H);
    in.nsites = 4;
    ud_layout(&in, &l);
    CHECK(l.height > UD_VIEW_H, "four sites scroll (%d)", l.height);
    /* a method name on two lines and three sites: still exactly in view */
    in.nsites = 3;
    in.method_two = 1;
    ud_layout(&in, &l);
    CHECK(l.height == UD_VIEW_H, "two-line method, three sites: %d", l.height);
    in.method_two = 0;
    /* no sites: one "Test sitesi yok" row */
    in.nsites = 0;
    ud_layout(&in, &l);
    CHECK(l.nsite_rows == 1 && l.height == 257 + 32, "no sites: %d rows, %d", l.nsite_rows, l.height);
    /* notices first, 36 apart; two-line rows 56 */
    in.nnotice = 6;
    in.net_two = 1;
    in.method_two = 1;
    in.nsites = 8;
    ud_layout(&in, &l);
    CHECK(l.nnotice == 6 && l.notice_y[5] == 180, "notice 5 at %d", l.notice_y[5]);
    CHECK(l.row_y[UD_ROW_NET] == 216 && l.row_h[UD_ROW_NET] == 56, "net row %d/%d", l.row_y[0], l.row_h[0]);
    CHECK(l.row_y[UD_ROW_METHOD] == 272 && l.row_h[UD_ROW_METHOD] == 56, "method %d", l.row_y[1]);
    CHECK(l.row_y[UD_ROW_SPEED] == 328 && l.row_h[UD_ROW_SPEED] == 40, "speed %d", l.row_y[2]);
    CHECK(l.divider_y == 216 + 56 + 56 + 120 + 8, "divider %d", l.divider_y);
    CHECK(l.height == l.sites_y + 8 * 32, "height %d", l.height);
    for (int i = 0; i < 6; i++) CHECK(l.notice_h[i] == 32, "notice %d is %d high", i, l.notice_h[i]);
    /* U3f: a notice whose text takes two lines is 48 high, the rest move down 16 */
    in.notice_two[1] = 1;
    in.notice_two[4] = 1;
    ud_layout(&in, &l);
    CHECK(l.notice_y[1] == 36 && l.notice_h[1] == 48 && l.notice_y[2] == 88 && l.notice_h[2] == 32,
          "two-line notice 1: %d/%d, next at %d", l.notice_y[1], l.notice_h[1], l.notice_y[2]);
    CHECK(l.notice_y[5] == 180 + 32 && l.notice_h[4] == 48, "notice 5 at %d", l.notice_y[5]);
    CHECK(l.row_y[UD_ROW_NET] == 216 + 32, "net row after two-line notices: %d", l.row_y[UD_ROW_NET]);
    in.notice_two[1] = in.notice_two[4] = 0;
    /* out-of-range notice counts are bounded */
    in.nnotice = 99;
    ud_layout(&in, &l);
    CHECK(l.nnotice == UH_MAX_NOTICES, "nnotice %d", l.nnotice);
    in.nnotice = -3;
    ud_layout(&in, &l);
    CHECK(l.nnotice == 0 && l.row_y[0] == 0, "negative nnotice %d", l.nnotice);
}

static void test_scroll(void) {
    int y, h, acc;
    CHECK(ud_max_offset(300, 369) == 0, "fits");
    CHECK(ud_max_offset(500, 369) == 131, "max %d", ud_max_offset(500, 369));
    CHECK(ud_clamp(-5, 500, 369) == 0, "clamp low");
    CHECK(ud_clamp(400, 500, 369) == 131, "clamp high");
    CHECK(ud_clamp(50, 500, 369) == 50, "clamp mid");
    CHECK(ud_clamp(50, 300, 369) == 0, "content shrank: back to 0");
    /* reveal: already visible -> unchanged; below -> bottom aligned; above -> top aligned */
    CHECK(ud_reveal(0, 10, 42, 500, 369) == 0, "visible");
    CHECK(ud_reveal(0, 400, 432, 500, 369) == 432 - 369, "below %d", ud_reveal(0, 400, 432, 500, 369));
    CHECK(ud_reveal(100, 50, 82, 500, 369) == 50, "above");
    CHECK(ud_reveal(0, 480, 520, 500, 369) == 131, "clamped at the end");
    CHECK(ud_reveal(0, 100, 600, 1000, 369) == 100, "taller than the view: top");
    CHECK(ud_reveal(0, -4, 20, 500, 369) == 0, "margin above the top");
    /* thumb */
    CHECK(!ud_thumb(0, 300, 369, 361, 24, &y, &h) && y == 0 && h == 0, "no thumb when it fits");
    CHECK(ud_thumb(0, 738, 369, 361, 24, &y, &h) && y == 0 && h == 181, "half: y %d h %d", y, h);
    CHECK(ud_thumb(369, 738, 369, 361, 24, &y, &h) && y == 361 - 181, "end: y %d", y);
    CHECK(ud_thumb(10000, 738, 369, 361, 24, &y, &h) && y == 361 - 181, "beyond the end: clamped, y %d", y);
    CHECK(ud_thumb(0, 100000, 369, 361, 24, &y, &h) && h == 24, "min height %d", h);
    CHECK(ud_thumb(99631, 100000, 369, 361, 24, &y, &h) && y + h == 361, "min thumb ends at the track's end");
    /* the page's own heights (ui.c: track UD_VIEW_H - 8, minimum 24): one
     * content height for the offset range and the thumb, so the thumb is as
     * tall at every offset, starts at the track's top at 0, never moves back,
     * and ends exactly at the track's bottom at the largest offset */
    {
        ud_in_t in;
        ud_layout_t l;
        int bad = 0, cases = 0;
        memset(&in, 0, sizeof(in));
        for (in.nnotice = 0; in.nnotice <= 6; in.nnotice++)
            for (in.net_two = 0; in.net_two <= 1; in.net_two++)
                for (in.method_two = 0; in.method_two <= 1; in.method_two++)
                    for (in.nsites = 0; in.nsites <= 8; in.nsites++) {
                        int max, h0 = -1, prev = -1, off;
                        ud_layout(&in, &l);
                        max = ud_max_offset(l.height, UD_VIEW_H);
                        if (!max) continue;
                        cases++;
                        for (off = 0; off <= max; off++) {
                            if (!ud_thumb(off, l.height, UD_VIEW_H, UD_VIEW_H - 8, 24, &y, &h)) { bad++; break; }
                            if (h0 < 0) h0 = h;
                            if (h != h0 || y < prev || (off == 0 && y != 0) ||
                                (off == max && y + h != UD_VIEW_H - 8) || (off < max && y + h > UD_VIEW_H - 8)) {
                                bad++;
                                printf("  thumb: notices %d two %d/%d sites %d off %d/%d: y %d h %d (h0 %d)\n",
                                       in.nnotice, in.net_two, in.method_two, in.nsites, off, max, y, h, h0);
                                break;
                            }
                            prev = y;
                        }
                    }
        CHECK(!bad && cases > 0, "thumb vs offset: %d bad of %d layouts", bad, cases);
        /* --ui-preview details-many (8 sites, one value on two lines): content
         * 257 + 16 + 8 x 32 = 529 with no padding under the last site row,
         * offsets 0..160, thumb 252 high at y 0 and at y 109 (ends at 361) */
        memset(&in, 0, sizeof(in));
        in.method_two = 1;
        in.nsites = 8;
        ud_layout(&in, &l);
        CHECK(l.height == 529 && ud_max_offset(l.height, UD_VIEW_H) == 160, "details-many: height %d", l.height);
        CHECK(ud_thumb(0, l.height, UD_VIEW_H, UD_VIEW_H - 8, 24, &y, &h) && y == 0 && h == 252, "details-many at 0: y %d h %d", y, h);
        CHECK(ud_thumb(160, l.height, UD_VIEW_H, UD_VIEW_H - 8, 24, &y, &h) && y == 109 && h == 252, "details-many at the end: y %d h %d", y, h);
    }
    /* wheel: 120 per notch, 3 lines of 20 px */
    acc = 0;
    CHECK(ud_wheel(&acc, 120, 3, 20, 337) == 60 && acc == 0, "one notch");
    CHECK(ud_wheel(&acc, -240, 3, 20, 337) == -120, "two notches down");
    /* high-resolution: 15 per event, eight events = one notch */
    acc = 0;
    {
        int sum = 0;
        for (int i = 0; i < 8; i++) sum += ud_wheel(&acc, 15, 3, 20, 337);
        CHECK(sum == 60 && acc == 0, "hi-res sum %d acc %d", sum, acc);
        /* 1 unit at a time: 2 px per 4 units (1/120 notch = 0.5 px) */
        sum = 0;
        for (int i = 0; i < 120; i++) sum += ud_wheel(&acc, 1, 3, 20, 337);
        CHECK(sum == 60 && acc == 0, "unit steps %d acc %d", sum, acc);
    }
    /* a remainder is dropped when the direction changes */
    acc = 0;
    CHECK(ud_wheel(&acc, 1, 1, 20, 337) == 0 && acc == 20, "remainder %d", acc);
    CHECK(ud_wheel(&acc, -1, 1, 20, 337) == 0 && acc == -20, "direction change dropped: %d", acc);
    /* page per notch, no scrolling */
    acc = 0;
    CHECK(ud_wheel(&acc, 120, -1, 20, 337) == 337, "page");
    CHECK(ud_wheel(&acc, 120, 0, 20, 337) == 0, "lines 0");
    CHECK(ud_wheel(&acc, 0, 3, 20, 337) == 0, "delta 0");
    /* keys */
    CHECK(ud_key(UD_KEY_PAGE_DOWN, 0, 600, 369, 337) == 231, "page down clamped");
    CHECK(ud_key(UD_KEY_PAGE_DOWN, 0, 1000, 369, 337) == 337, "page down");
    CHECK(ud_key(UD_KEY_PAGE_UP, 100, 1000, 369, 337) == 0, "page up");
    CHECK(ud_key(UD_KEY_END, 0, 1000, 369, 337) == 631, "end");
    CHECK(ud_key(UD_KEY_HOME, 400, 1000, 369, 337) == 0, "home");
    CHECK(ud_key(UD_KEY_END, 0, 300, 369, 337) == 0, "end when it fits");
}

static void test_texts(void) {
    wchar_t b[128];
    CHECK(ud_speed(0) == UD_SPEED_NONE && ud_speed(-1) == UD_SPEED_NONE, "none");
    CHECK(ud_speed(1) == UD_SPEED_GOOD && ud_speed(249) == UD_SPEED_GOOD, "good");
    CHECK(ud_speed(250) == UD_SPEED_FAIR && ud_speed(600) == UD_SPEED_FAIR, "fair");
    CHECK(ud_speed(601) == UD_SPEED_SLOW, "slow");
    ud_speed_text(149, b, 128);
    CHECK_W(b, L"149 ms · iyi", "speed good");
    ud_speed_text(250, b, 128);
    CHECK_W(b, L"250 ms · orta", "speed fair");
    ud_speed_text(1200, b, 128);
    CHECK_W(b, L"1200 ms · yavaş", "speed slow");
    ud_speed_text(0, b, 128);
    CHECK_W(b, L"—", "speed none");
    ud_dns_text(L"OpenDNS", 42, b, 128);
    CHECK_W(b, L"OpenDNS · 42 ms", "dns");
    ud_dns_text(L"OpenDNS", 0, b, 128);
    CHECK_W(b, L"OpenDNS", "dns no time");
    ud_dns_text(L"", 42, b, 128);
    CHECK_W(b, L"—", "dns unknown");
    ud_dns_text(NULL, 0, b, 128);
    CHECK_W(b, L"—", "dns null");
    ud_learned_text(3, 10, b, 128);
    CHECK_W(b, L"3 / 10 yöntem bu ağda denendi", "learned");
    ud_site_value(1, 148, b, 128);
    CHECK_W(b, L"148 ms", "site ok");
    ud_site_value(1, 0, b, 128);
    CHECK_W(b, L"açık", "site ok no time");
    ud_site_value(0, 0, b, 128);
    CHECK_W(b, L"engelli", "site blocked");
    ud_site_value(-1, 0, b, 128);
    CHECK_W(b, L"—", "site unknown");
    ud_site_mirror(L"discord.com", 1, 148, b, 128);
    CHECK_W(b, L"discord.com: 148 ms", "mirror ok");
    ud_site_mirror(L"roblox.com", 0, 0, b, 128);
    CHECK_W(b, L"roblox.com: engelli", "mirror blocked");
    ud_site_mirror(L"x.org", -1, 0, b, 128);
    CHECK_W(b, L"x.org: denenmedi", "mirror unknown");
    CHECK_W(ud_mode_label(1), L"Otomatik", "auto");
    CHECK_W(ud_mode_label(0), L"Elle", "manual");
    ud_mode_name(1, b, 128);
    CHECK_W(b, L"Yöntem: Otomatik, değiştir", "mode name");
    ud_mode_name(0, b, 128);
    CHECK_W(b, L"Yöntem: Elle, değiştir", "mode name manual");
    CHECK(!ud_network_known(NULL) && !ud_network_known(L"") && !ud_network_known(L"Ağ"), "unknown networks");
    CHECK(ud_network_known(L"Wi-Fi") && ud_network_known(L"Ağ 2"), "known networks");
    /* bounded output */
    ud_learned_text(3, 10, b, 6);
    CHECK(wcslen(b) == 5, "bounded %d", (int)wcslen(b));
    ud_dns_text(L"OpenDNS", 42, b, 1);
    CHECK(b[0] == 0, "n = 1");
    ud_speed_text(-2147483647 - 1, b, 128);
    CHECK_W(b, L"—", "INT_MIN");
}

static void test_fit(void) {
    wchar_t b[128];
    int brk = -1, lines;
    /* fits one line */
    CHECK(!ud_fit_middle(L"discord.com", 200, mono, NULL, b, 128), "fits");
    CHECK_W(b, L"discord.com", "fit");
    /* 40 chars = 320 px into 200: middle ellipsis of at most 25 characters */
    CHECK(ud_fit_middle(L"a-very-long-subdomain.example-company.com", 200, mono, NULL, b, 128), "shortened");
    CHECK((int)wcslen(b) * 8 <= 200 && wcschr(b, 0x2026), "ellipsis, %s", esc(b));
    CHECK(b[0] == L'a' && b[wcslen(b) - 1] == L'm', "head and tail kept: %s", esc(b));
    /* two lines */
    lines = ud_fit_two(L"TLS kaydı bölme (Superonline)", 160, mono, NULL, 0, b, 128, &brk);
    CHECK(lines == 2 && brk > 0 && b[brk] == L' ', "two lines %d brk %d", lines, brk);
    CHECK_W(b, L"TLS kaydı bölme (Superonline)", "unchanged");
    CHECK(brk * 8 <= 160 && ((int)wcslen(b) - brk - 1) * 8 <= 160, "both lines fit");
    lines = ud_fit_two(L"Kısa", 160, mono, NULL, 0, b, 128, &brk);
    CHECK(lines == 1 && brk == 0, "one line");
    /* too long for two lines, words: ends with an ellipsis */
    lines = ud_fit_two(L"bir iki üç dört beş altı yedi sekiz dokuz on", 80, mono, NULL, 0, b, 128, &brk);
    CHECK(wcschr(b, 0x2026) != NULL && lines <= 2, "word ellipsis %s", esc(b));
    /* a network name with no spaces, too long for one line: middle ellipsis */
    lines = ud_fit_two(L"Ethernet-Adapter-Connection-Number-Twelve-Long", 160, mono, NULL, 1, b, 128, &brk);
    CHECK(lines == 1 && wcschr(b, 0x2026) && (int)wcslen(b) * 8 <= 160, "nospace %s", esc(b));
    /* with spaces, too long for two: middle ellipsis, still two lines that fit */
    lines = ud_fit_two(L"Ev ağı kat iki salon yanı modem bağlantısı yedek hat bir", 120, mono, NULL, 1, b, 128,
                       &brk);
    CHECK(lines == 2 && wcschr(b, 0x2026), "middle two %s", esc(b));
    CHECK(brk * 8 <= 120 && ((int)wcslen(b) - brk - 1) * 8 <= 120, "both fit %s", esc(b));
    /* tiny buffer */
    CHECK(ud_fit_middle(L"abcdef", 1000, mono, NULL, b, 4) == 1, "truncated buffer counts as shortened");
    CHECK(wcslen(b) <= 3, "bounded");
    /* the search keeps the longest shortened form that fits (compared with
     * every form from the longest down), with few measurements, also around
     * a surrogate pair */
    {
        static const wchar_t *names[] = {
            L"a-very-long-subdomain.example-company.com", L"cok-uzun-bir-alt-alan-adi-ornek-site.com.tr",
            L"emoji-\xD83D\xDE00-in-the-middle-of-a-long-host.example.org", L"abcdefgh",
        };
        for (int i = 0; i < 4; i++) {
            for (int w = 24; w <= 400; w += 8) {
                wchar_t lin[128], c[128];
                int len = (int)wcslen(names[i]), want = 3;
                g_calls = 0;
                ud_fit_middle(names[i], w, counting, NULL, b, 128);
                CHECK(g_calls <= 12, "%d measurements for %s at %d", g_calls, esc(names[i]), w);
                if (len * 8 <= w) { CHECK_W(b, names[i], "fits whole"); continue; }
                for (int max = len - 1; max >= 3; max--) {
                    uh_middle_ellipsis(names[i], max, c, 128);
                    if ((int)wcslen(c) * 8 <= w) { want = max; break; }
                }
                uh_middle_ellipsis(names[i], want, lin, 128);
                CHECK_W(b, lin, "same as the linear search");
            }
        }
    }
}

int main(void) {
    test_layout();
    test_scroll();
    test_texts();
    test_fit();
    printf("uidetails_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
