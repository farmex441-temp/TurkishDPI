/*
 * Unit test for src/app/uisite.c: the "Site kontrolü" result card for every
 * controller code (docs/design/V3-SPEC.md section 5, decision 16.25), the
 * limits of section 10 (title <= 32 with a 17-character site, sentence <= 90,
 * no banned word, no suffix glued to {site}), the technical verdict only in
 * the accessible description, and the check of what the user typed.
 * Pure C, no Win32.
 *
 *   gcc -Isrc/app tests/uisite_test.c src/app/uisite.c src/app/uihome.c src/app/dnswire.c -o uisite_test
 *   cl /std:c17 /utf-8 /Isrc\app tests\uisite_test.c src\app\uisite.c src\app\uihome.c src\app\dnswire.c
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "uisite.h"

static int fails, checks;

/* wide text as ASCII with \uXXXX escapes (the console's code page does not matter) */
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

static int wl(const wchar_t *s) { return (int)wcslen(s); }

static int banned(const wchar_t *s) {
    static const wchar_t *const w[] = { L"DNS", L"SNI", L"TLS", L"TCP", L"IP", L"DPI", L"paket", L"profil" };
    for (size_t i = 0; i < sizeof(w) / sizeof(w[0]); i++) {
        size_t n = wcslen(w[i]);
        for (size_t p = 0; s[p]; p++) {
            int before = p == 0 || s[p - 1] == L' ' || s[p - 1] == L'(';
            if (!before || wcsncmp(s + p, w[i], n)) continue;   /* a match means s[p+n] is inside the string */
            if (s[p + n] == 0 || s[p + n] == L' ' || s[p + n] == L'.' || s[p + n] == L',' || s[p + n] == L';')
                return 1;
        }
    }
    return 0;
}

static void map(int code, int verdict, int pos, int total, const wchar_t *site, usite_out_t *o) {
    usite_in_t in;
    memset(&in, 0, sizeof(in));
    in.code = code;
    in.verdict = verdict;
    in.pos = pos;
    in.total = total;
    in.site = site;
    usite_map(&in, o);
}

/* one outcome: kind, look, title, sentence, buttons */
static void row(int code, int kind, int glyph, int tone, const wchar_t *title, const wchar_t *text, int cancel,
                int next) {
    usite_out_t o;
    map(code, 0, 0, 0, L"discord.com", &o);
    CHECK(o.kind == kind, "code %d: kind %d, want %d", code, o.kind, kind);
    if (kind != US_K_NONE) {
        CHECK(o.glyph == glyph && o.tone == tone, "code %d: glyph %d tone %d, want %d %d", code, o.glyph, o.tone,
              glyph, tone);
        CHECK_W(o.title, title, "title");
        CHECK_W(o.text, text, "sentence");
    } else {
        CHECK(!o.title[0] && !o.text[0], "code %d: no card but texts", code);
    }
    CHECK(o.cancel == cancel && o.busy == cancel, "code %d: cancel %d busy %d, want %d", code, o.cancel, o.busy,
          cancel);
    CHECK(o.next == next, "code %d: next %d, want %d", code, o.next, next);
    CHECK(o.id == code, "code %d: id %d", code, o.id);
    CHECK(!o.desc[0], "code %d: description without a verdict: %s", code, esc(o.desc));
}

static void test_rows(void) {
    row(SR_NONE, US_K_NONE, 0, 0, L"", L"", 0, 0);
    row(SR_CHECKING, US_K_SEARCHING, US_GL_REFRESH, US_TONE_BUSY, L"discord.com deneniyor",
        L"Site açılıyor mu, bakılıyor…", 1, 0);
    row(SR_SEARCHING, US_K_SEARCHING, US_GL_REFRESH, US_TONE_BUSY, L"Engel bulundu", L"Uygun yöntem aranıyor…", 1,
        0);
    row(SR_HELD, US_K_SEARCHING, US_GL_REFRESH, US_TONE_BUSY, L"Kontrol bekliyor",
        L"Başka bir işlem bitince yeniden denenecek.", 1, 0);
    row(SR_OK, US_K_OK, US_GL_CHECK, US_TONE_OK, L"discord.com açılıyor", L"Bu site şu an engelli değil.", 0, 0);
    row(SR_FIXED, US_K_FIXED, US_GL_CHECK, US_TONE_OK, L"discord.com artık açılıyor",
        L"Yöntem değişti; site Sitelerim listesine eklendi.", 0, 0);
    row(SR_FIXED_KNOWN, US_K_FIXED, US_GL_CHECK, US_TONE_OK, L"discord.com artık açılıyor",
        L"Yöntem değişti; site zaten listede.", 0, 0);
    row(SR_FIXED_FULL, US_K_FIXED, US_GL_CHECK, US_TONE_OK, L"discord.com artık açılıyor",
        L"Yöntem değişti. Sitelerim listesi dolu olduğu için site eklenmedi.", 0, 0);
    row(SR_FIXED_UNSAVED, US_K_FIXED, US_GL_CHECK, US_TONE_OK, L"discord.com artık açılıyor",
        L"Yöntem değişti; site listeye kaydedilemedi.", 0, 0);
    row(SR_BLOCKED, US_K_BLOCKED, US_GL_CROSS, US_TONE_ERROR, L"Bu engel aşılamıyor",
        L"Sağlayıcı bu sitenin sunucusuna giden yolu kapatmış. TurkishDPI bu tür engeli aşamaz.", 0, 1);
    row(SR_NO_ADDRESS, US_K_NO_ADDRESS, US_GL_BANG, US_TONE_WARN, L"Adres bulunamadı",
        L"Böyle bir site yok ya da adres yanlış yazılmış.", 0, 0);
    row(SR_NOT_FOUND, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"Çözüm bulunamadı",
        L"Denenen yöntemlerin hiçbiri bu siteyi açamadı.", 0, 0);
    row(SR_CERT, US_K_BLOCKED, US_GL_CROSS, US_TONE_ERROR, L"Güvenli bağlantı kurulamıyor",
        L"Ağ ya da sağlayıcı bu siteyle bağlantının arasına giriyor olabilir.", 0, 1);
    row(SR_NO_SEARCH, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"Bu ağda yöntem aranmıyor",
        L"Site açılmıyor; bu ağın türü yöntem denemeye uygun değil.", 0, 0);
    row(SR_MANUAL, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"Seçili yöntem açamıyor",
        L"Uygun yöntemi otomatik seçim arar; Ayrıntılar sayfasından açabilirsiniz.", 0, 0);
    row(SR_NO_NET, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"İnternet bağlantısı yok",
        L"Site denenemedi; bağlantı gelince yeniden deneyin.", 0, 0);
    row(SR_OFFLINE, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"Bağlantı kesildi",
        L"Arama yarıda kaldı; bağlantı gelince yeniden deneyin.", 0, 0);
    row(SR_GATED, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"Bu ağda kapalı",
        L"Bu ağ ya da bilgisayardaki bir program bağlantıları denetliyor olabilir; site denenemedi.", 0, 0);
    row(SR_DRIVER, US_K_BLOCKED, US_GL_CROSS, US_TONE_ERROR, L"Koruma başlatılamadı",
        L"Site denenemedi. Ne yapılacağı ana ekranda yazıyor.", 0, 0);
    row(SR_INTERRUPTED, US_K_NONE, 0, 0, L"", L"", 0, 0);
    row(SR_CANCELLED, US_K_NONE, 0, 0, L"", L"", 0, 0);
    row(SR_PAUSED_OK, US_K_OK, US_GL_CHECK, US_TONE_OK, L"discord.com açılıyor",
        L"Koruma duraklatılmışken TurkishDPI olmadan denendi.", 0, 0);
    row(SR_PAUSED_FAIL, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"discord.com açılmadı",
        L"Koruma duraklatıldı. Devam ettirip yeniden deneyin.", 0, 0);
    row(SR_MANAGED_OK, US_K_OK, US_GL_CHECK, US_TONE_OK, L"discord.com açılıyor",
        L"TurkishDPI bu ağda kapalı; site onsuz denendi.", 0, 0);
    row(SR_MANAGED_FAIL, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"discord.com açılmadı",
        L"TurkishDPI bu ağda kapalı; site onsuz açılmıyor.", 0, 0);
    row(SR_CONFLICT, US_K_NOT_FOUND, US_GL_BANG, US_TONE_WARN, L"Kontrol yapılamadı",
        L"Önce çakışan program sorusunu yanıtlayın.", 0, 0);
    {
        usite_out_t o;
        map(SR_INVALID, 0, 0, 0, L"x", &o);
        CHECK(o.kind == US_K_NONE && o.field_error == 1, "invalid: the field's error line, no card");
        map(SR_COUNT + 5, 3, 0, 0, L"x", &o);
        CHECK(o.kind == US_K_NONE && !o.desc[0], "an unknown code shows nothing");
        map(-1, 0, 0, 0, NULL, &o);
        CHECK(o.kind == US_K_NONE, "a negative code shows nothing");
    }
}

/* the search: pos / total and the bar */
static void test_progress(void) {
    usite_out_t o;
    map(SR_SEARCHING, 3, 1, 10, L"discord.com", &o);
    CHECK_W(o.text, L"Uygun yöntem aranıyor… 1 / 10", "1 of 10");
    CHECK(o.progress && o.pos == 1 && o.total == 10, "bar 1/10");
    map(SR_SEARCHING, 3, 9, 10, L"discord.com", &o);
    CHECK_W(o.text, L"Uygun yöntem aranıyor… 9 / 10", "9 of 10");
    CHECK(o.progress && o.pos == 9 && o.total == 10, "bar 9/10");
    map(SR_SEARCHING, 3, 14, 10, L"discord.com", &o);
    CHECK(o.pos == 10 && o.total == 10, "pos clamped to total");
    CHECK_W(o.text, L"Uygun yöntem aranıyor… 10 / 10", "clamped text");
    map(SR_SEARCHING, 3, 0, 10, L"discord.com", &o);
    CHECK(!o.progress && !wcscmp(o.text, L"Uygun yöntem aranıyor…"), "no step yet: no bar, no numbers");
    map(SR_SEARCHING, 3, 2, 0, L"discord.com", &o);
    CHECK(!o.progress, "no total: no bar");
    map(SR_SEARCHING, 3, -4, -1, L"discord.com", &o);
    CHECK(!o.progress && o.pos == 0 && o.total == 0, "negative numbers: no bar");
    /* a new step keeps the card's identity (no replace motion) */
    {
        usite_out_t a, b;
        map(SR_SEARCHING, 3, 1, 10, L"discord.com", &a);
        map(SR_SEARCHING, 3, 2, 10, L"discord.com", &b);
        CHECK(a.id == b.id, "a step keeps the id");
        map(SR_FIXED, 3, 0, 0, L"discord.com", &b);
        CHECK(a.id != b.id, "the result replaces the card");
    }
}

/* the technical verdict is only in the description */
static void test_verdict(void) {
    static const struct { int v; const wchar_t *d; } V[] = {
        { 1 + US_V_OK, L"Teknik ayrıntı: ok" },
        { 1 + US_V_NO_DNS, L"Teknik ayrıntı: no_dns" },
        { 1 + US_V_DNS_POISON, L"Teknik ayrıntı: dns_poison" },
        { 1 + US_V_TLS_BLOCK, L"Teknik ayrıntı: tls_block" },
        { 1 + US_V_IP_BLOCK, L"Teknik ayrıntı: ip_block" },
        { 1 + US_V_CERT, L"Teknik ayrıntı: cert" },
    };
    usite_out_t o;
    for (size_t i = 0; i < sizeof(V) / sizeof(V[0]); i++) {
        map(SR_NOT_FOUND, V[i].v, 0, 0, L"discord.com", &o);
        CHECK_W(o.desc, V[i].d, "description");
        CHECK(!wcsstr(o.title, L"_") && !wcsstr(o.text, L"_") && !wcsstr(o.text, L"block"),
              "verdict leaked into the visible text");
    }
    map(SR_NOT_FOUND, 0, 0, 0, L"discord.com", &o);
    CHECK(!o.desc[0], "no verdict: no description");
    map(SR_NOT_FOUND, 99, 0, 0, L"discord.com", &o);
    CHECK(!o.desc[0], "unknown verdict: no description");
    map(SR_CANCELLED, 1 + US_V_TLS_BLOCK, 0, 0, L"discord.com", &o);
    CHECK(!o.desc[0], "no card: no description");
}

/* {site}: middle ellipsis, no glued suffix, limits of section 10 */
static void test_limits(void) {
    static const wchar_t *const sites[] = {
        L"discord.com", L"a.co", L"", NULL, L"cok-uzun-bir-alt-alan.ornek-site-adi.com.tr",
        L"wwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwww.com",
        L"çiçek.com.tr" };
    for (int code = 0; code < SR_COUNT; code++)
        for (size_t s = 0; s < sizeof(sites) / sizeof(sites[0]); s++) {
            usite_out_t o;
            map(code, 1 + US_V_DNS_POISON, 3, 10, sites[s], &o);
            CHECK(wl(o.title) <= 32, "code %d: title over 32: %s", code, esc(o.title));
            CHECK(wl(o.text) <= 90, "code %d: sentence over 90 (%d): %s", code, wl(o.text), esc(o.text));
            CHECK(!banned(o.title) && !banned(o.text), "code %d: banned word: %s / %s", code, esc(o.title),
                  esc(o.text));
            if (o.kind != US_K_NONE) CHECK(o.title[0] && o.text[0], "code %d: a card without text", code);
        }
    {
        usite_out_t o;
        map(SR_OK, 0, 0, 0, L"cok-uzun-bir-alt-alan.ornek-site-adi.com.tr", &o);
        CHECK(wcsstr(o.title, L"…") != NULL, "long name shortened: %s", esc(o.title));
        CHECK(wcslen(o.title) == 17 + wcslen(L" açılıyor"), "17 characters of name: %s", esc(o.title));
        CHECK(!wcsncmp(o.title, L"cok-uzun", 8), "the start is kept: %s", esc(o.title));
        map(SR_OK, 0, 0, 0, L"discord.com", &o);
        CHECK(!wcsstr(o.title, L"…"), "short name whole");
        map(SR_OK, 0, 0, 0, NULL, &o);
        CHECK_W(o.title, L"Site açılıyor", "no name");
        /* a narrower title (ui.c shrinks site_max until the title fits) */
        {
            usite_in_t in;
            memset(&in, 0, sizeof(in));
            in.code = SR_FIXED;
            in.site = L"cok-uzun-bir-alt-alan.ornek-site-adi.com.tr";
            in.site_max = 9;
            usite_map(&in, &o);
            CHECK(wcslen(o.title) == 9 + wcslen(L" artık açılıyor"), "site_max 9: %s", esc(o.title));
        }
    }
    /* fixed texts of the page */
    CHECK(wl(US_PROMPT) <= 60 && !banned(US_PROMPT) && !banned(US_HINT) && !banned(US_NEXT), "page texts");
    CHECK(wl(US_HINT) <= 90 && wl(US_NEXT) <= 90, "page sentences");
}

/* what the user typed */
static void in_case(const wchar_t *typed, int want, const wchar_t *host) {
    wchar_t h[256];
    int r = us_check_input(typed, h, 256);
    CHECK(r == want, "input \"%s\": %d, want %d", esc(typed), r, want);
    if (r == want && host) CHECK_W(h, host, "host");
    if (r != US_IN_OK && r != US_IN_IDN) CHECK(!h[0], "input \"%s\": host not empty", esc(typed));
}

static void test_input(void) {
    static wchar_t big[US_INPUT_MAX + 20], name[300];
    in_case(L"discord.com", US_IN_OK, L"discord.com");
    in_case(L"  Discord.COM  ", US_IN_OK, L"discord.com");
    in_case(L"https://www.Discord.com:443/app?x=1#y", US_IN_OK, L"www.discord.com");
    in_case(L"http://user:pw@roblox.com/", US_IN_OK, L"roblox.com");
    in_case(L"//wattpad.com/story", US_IN_OK, L"wattpad.com");
    in_case(L"wikipedia.org.", US_IN_OK, L"wikipedia.org");
    in_case(L"a-b.c_d.example.com", US_IN_OK, L"a-b.c_d.example.com");
    in_case(L"", US_IN_EMPTY, NULL);
    in_case(L"   \t ", US_IN_EMPTY, NULL);
    in_case(L"\x3000", US_IN_EMPTY, NULL);
    in_case(NULL, US_IN_EMPTY, NULL);
    in_case(L"discord", US_IN_BAD, NULL);
    in_case(L"192.168.1.1", US_IN_BAD, NULL);
    in_case(L"1.2.3.4:80", US_IN_BAD, NULL);
    in_case(L"[::1]", US_IN_BAD, NULL);
    in_case(L"http://", US_IN_BAD, NULL);
    in_case(L"disc ord.com", US_IN_BAD, NULL);
    in_case(L"-bad.com", US_IN_BAD, NULL);
    in_case(L"bad-.com", US_IN_BAD, NULL);
    in_case(L"a..com", US_IN_BAD, NULL);
    in_case(L"çiçek.com.tr", US_IN_IDN, L"çiçek.com.tr");
    in_case(L"https://İstanbul.example/x", US_IN_IDN, L"İstanbul.example");
    /* 253 is the longest name; 254 is too long */
    for (int i = 0; i < 300; i++) name[i] = 0;
    for (int i = 0; i < 253; i++) name[i] = (i % 50 == 49) ? L'.' : L'a';
    name[252] = L'a';
    {
        wchar_t h[300];
        CHECK(us_check_input(name, h, 300) == US_IN_OK, "253 characters are a name");
        CHECK(us_check_input(name, h, 100) == US_IN_LONG, "a name that does not fit the buffer is too long");
        CHECK(!h[0], "refused: host empty");
    }
    /* the controller's cap (UI_HOST_CAP 128: 127 characters), both sides */
    {
        wchar_t n2[200], h[200];
        for (int len = 125; len <= 130; len++) {
            for (int i = 0; i < len; i++) n2[i] = (i % 40 == 39) ? L'.' : L'b';
            n2[len - 1] = L'b';
            n2[len] = 0;
            int r = us_check_input(n2, h, 128);
            CHECK(r == (len <= 127 ? US_IN_OK : US_IN_LONG), "ASCII name of %d at cap 128: %d", len, r);
            CHECK(us_check_normalized(r, 1, len, 128) == (len <= 127 ? US_IN_OK : US_IN_LONG), "normalized %d", len);
        }
        /* an IDN: its typed form fits, its punycode form may not */
        for (int len = 126; len <= 129; len++) {
            for (int i = 0; i < len; i++) n2[i] = (i % 40 == 39) ? L'.' : (i % 40 == 0 ? L'ç' : L'c');
            n2[len - 1] = L'c';
            n2[len] = 0;
            int r = us_check_input(n2, h, 128);
            CHECK(r == (len <= 127 ? US_IN_IDN : US_IN_LONG), "IDN of %d at cap 128: %d", len, r);
        }
        CHECK(us_check_normalized(US_IN_IDN, 1, 127, 128) == US_IN_IDN, "IDN whose punycode is 127: sent");
        CHECK(us_check_normalized(US_IN_IDN, 1, 128, 128) == US_IN_LONG, "IDN whose punycode is 128: too long");
        CHECK(us_check_normalized(US_IN_IDN, 1, 253, 128) == US_IN_LONG, "IDN whose punycode is 253: too long");
        CHECK(us_check_normalized(US_IN_IDN, 0, -1, 128) == US_IN_BAD, "IDN the conversion refuses");
        CHECK(us_check_normalized(US_IN_OK, 0, -1, 128) == US_IN_BAD, "name the conversion refuses");
        CHECK(us_check_normalized(US_IN_EMPTY, 1, 3, 128) == US_IN_EMPTY, "other results pass through");
        CHECK(us_check_normalized(US_IN_LONG, 1, 3, 128) == US_IN_LONG, "other results pass through (long)");
    }
    name[253] = L'a';
    in_case(name, US_IN_LONG, NULL);
    /* a field full of text, and more */
    for (int i = 0; i < US_INPUT_MAX; i++) big[i] = L'a';
    big[US_INPUT_MAX] = 0;
    in_case(big, US_IN_LONG, NULL);
    big[0] = L'h'; big[1] = L't'; big[2] = L't'; big[3] = L'p'; big[4] = L':'; big[5] = L'/'; big[6] = L'/';
    big[7] = L'x'; big[8] = L'.'; big[9] = L'c'; big[10] = L'o'; big[11] = L'm'; big[12] = L'/';
    in_case(big, US_IN_OK, L"x.com");     /* a long path behind a short name is fine */
    big[US_INPUT_MAX] = L'a';
    big[US_INPUT_MAX + 1] = 0;
    in_case(big, US_IN_LONG, NULL);       /* more than the field holds */
    CHECK_W(us_input_error(US_IN_EMPTY), L"Bir site adresi yazın, örnek: discord.com", "empty");
    CHECK_W(us_input_error(US_IN_BAD), L"Bu bir site adresi değil, örnek: discord.com", "bad");
    CHECK_W(us_input_error(US_IN_LONG), L"Adres çok uzun.", "long");
    CHECK(!us_input_error(US_IN_OK)[0] && !us_input_error(US_IN_IDN)[0], "no error line for a name");
    for (int r = US_IN_EMPTY; r <= US_IN_LONG; r++)
        CHECK(wl(us_input_error(r)) <= 60 && !banned(us_input_error(r)), "error line %d", r);
}

/* U3f: "Kontrol et" is named for what it does now - while a test runs it is
 * inert, and its name says to wait instead of offering the verb */
static void test_check_name(void) {
    CHECK_W(us_check_name(0), L"Kontrol et", "check button, idle");
    CHECK_W(us_check_name(1), L"Kontrol et, bekleyin", "check button, busy");
    CHECK(!wcsncmp(us_check_name(1), US_CHECK, wcslen(US_CHECK)), "busy name starts with the visible text");
    CHECK(!banned(us_check_name(0)) && !banned(us_check_name(1)), "check button names");
}

int main(void) {
    test_rows();
    test_progress();
    test_verdict();
    test_limits();
    test_input();
    test_check_name();
    printf("uisite_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
