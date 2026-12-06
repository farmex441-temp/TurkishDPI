/*
 * Unit test for src/app/uihome.c: what the home screen shows for every row of
 * docs/design/V3-SPEC.md section 2.2 (one case per row: glyph and tone,
 * headline, sub-line, action slot, footer-left, notices), the gaps the spec
 * leaves (no network name, error codes without a row, the 2.x notices), the
 * middle ellipsis of {ağ} and the balanced line break (decision 16.6).
 * Pure C, no Win32.
 *
 *   gcc -Isrc/app tests/uihome_test.c src/app/uihome.c -o uihome_test
 *   cl /std:c17 /utf-8 /Isrc\app tests\uihome_test.c src\app\uihome.c
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "uihome.h"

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

static void base(uh_in_t *in, int state) {
    memset(in, 0, sizeof(*in));
    in->state = state;
    in->network = L"Ev Wi-Fi";
    in->learned = 3;
}

/* one row of the table */
static void row(const char *name, const uh_in_t *in, int glyph, int tone, const wchar_t *head, const wchar_t *sub,
                int nact, int a0, int k0, const wchar_t *l0, int footer) {
    uh_out_t o;
    uh_map(in, &o);
    CHECK(o.glyph == glyph, "%s: glyph %d, want %d", name, o.glyph, glyph);
    CHECK(o.tone == tone, "%s: tone %d, want %d", name, o.tone, tone);
    CHECK_W(o.head, head, name);
    CHECK_W(o.sub, sub, name);
    CHECK(o.nact == nact, "%s: %d actions, want %d", name, o.nact, nact);
    if (nact > 0 && o.nact > 0) {
        CHECK(o.act[0] == a0 && o.act_kind[0] == k0, "%s: action %d/%d, want %d/%d", name, o.act[0], o.act_kind[0],
              a0, k0);
        CHECK_W(o.act_label[0], l0, name);
    }
    CHECK(o.footer == footer, "%s: footer %d, want %d", name, o.footer, footer);
    CHECK(o.nnotice == 0 && !o.more[0], "%s: %d notices without any input", name, o.nnotice);
}

static void test_rows(void) {
    uh_in_t in;
    uh_out_t o;

    base(&in, UH_ST_ACTIVE);
    row("active", &in, UH_GL_OK, UH_TONE_OK, L"Koruma açık", L"Ev Wi-Fi ağında engelli siteler açılıyor.", 1,
        UH_A_SITECHECK, UH_BTN_SECONDARY, L"Bir site açılmıyor mu?", UH_FOOT_PAUSE);
    in.why = UH_WHY_NEWMETHOD;
    row("active-new-method", &in, UH_GL_OK, UH_TONE_OK, L"Koruma açık",
        L"Sağlayıcı engelleme yöntemini değiştirdi; yeni yöntem bulundu.", 1, UH_A_SITECHECK, UH_BTN_SECONDARY,
        L"Bir site açılmıyor mu?", UH_FOOT_PAUSE);
    in.why = UH_WHY_LEARNED;
    row("active learned", &in, UH_GL_OK, UH_TONE_OK, L"Koruma açık", L"Bu ağ için öğrenilen yöntem kullanıldı.", 1,
        UH_A_SITECHECK, UH_BTN_SECONDARY, L"Bir site açılmıyor mu?", UH_FOOT_PAUSE);

    base(&in, UH_ST_PARTIAL);
    row("partial", &in, UH_GL_WARN, UH_TONE_WARN, L"Kısmen çalışıyor",
        L"Ev Wi-Fi ağında bazı engelli siteler hâlâ açılmıyor.", 1, UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene",
        UH_FOOT_PAUSE);

    base(&in, UH_ST_SCANNING);
    in.scan_pos = 3;
    in.scan_total = 10;
    row("scanning", &in, UH_GL_BUSY, UH_TONE_BUSY, L"Yöntem aranıyor",
        L"Ev Wi-Fi ağı için uygun yöntem deneniyor: 3 / 10.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
    uh_map(&in, &o);
    CHECK(o.progress_num == 3 && o.progress_den == 10, "scanning: progress %d/%d", o.progress_num, o.progress_den);
    in.scan_pos = 12;   /* a position past the end is shown as the end */
    uh_map(&in, &o);
    CHECK_W(o.sub, L"Ev Wi-Fi ağı için uygun yöntem deneniyor: 10 / 10.", "scanning past the end");
    CHECK(o.progress_num == 10, "scanning past the end: progress %d", o.progress_num);

    base(&in, UH_ST_SCANNING);
    row("scanning-indeterminate", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Bağlantı denetleniyor", L"Birkaç saniye sürer.",
        0, 0, 0, NULL, UH_FOOT_PAUSE);
    base(&in, UH_ST_STARTING);
    row("starting (indeterminate)", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Bağlantı denetleniyor",
        L"Birkaç saniye sürer.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
    in.still_trying = 1;
    row("scanning-long", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Hâlâ deneniyor…",
        L"Bu ağ yavaş yanıt veriyor; biraz daha sürebilir.", 0, 0, 0, NULL, UH_FOOT_PAUSE);

    base(&in, UH_ST_SCANNING);
    in.learned = 0;
    in.scan_pos = 2;
    in.scan_total = 10;
    row("first-run", &in, UH_GL_BUSY, UH_TONE_BUSY, L"İlk kurulum",
        L"Bu ağ için en iyi yöntem aranıyor. Bir dakika sürebilir.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
    in.scan_pos = 0;
    in.still_trying = 1;   /* the first run's own sentence stays */
    row("first-run, no step yet", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"İlk kurulum",
        L"Bu ağ için en iyi yöntem aranıyor. Bir dakika sürebilir.", 0, 0, 0, NULL, UH_FOOT_PAUSE);

    base(&in, UH_ST_ACTIVE);
    in.firstrun_offer = 1;
    uh_map(&in, &o);
    CHECK_W(o.head, L"Koruma açık", "first-run-done");
    CHECK(o.nnotice == 1 && o.notice[0].id == UH_N_FIRSTRUN && o.notice[0].tone == UH_NT_INFO &&
          o.notice[0].action == UH_NA_AUTOSTART && o.notice[0].closable, "first-run-done: notice");
    CHECK_W(o.notice[0].text, L"Windows ile başlasın mı?", "first-run-done text");
    CHECK_W(o.notice[0].action_label, L"Evet", "first-run-done action");
    CHECK(!o.more[0], "first-run-done: no link with one notice");

    base(&in, UH_ST_STANDBY);
    row("standby", &in, UH_GL_IDLE, UH_TONE_IDLE, L"Engel görünmüyor",
        L"Ev Wi-Fi ağında siteler TurkishDPI olmadan da açılıyor.", 1, UH_A_SITECHECK, UH_BTN_SECONDARY,
        L"Bir site açılmıyor mu?", UH_FOOT_PAUSE);

    base(&in, UH_ST_PAUSED);
    row("paused", &in, UH_GL_PAUSED, UH_TONE_IDLE, L"Duraklatıldı", L"Engelli siteler şu an açılmıyor.", 1,
        UH_A_RESUME, UH_BTN_PRIMARY, L"Devam et", UH_FOOT_RESUME);

    base(&in, UH_ST_OFFLINE);
    row("offline", &in, UH_GL_OFFLINE, UH_TONE_IDLE, L"İnternet yok",
        L"Bağlantı gelince TurkishDPI kendiliğinden başlar.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
    in.net_note = UH_NOTE_CAPTIVE;
    row("captive", &in, UH_GL_CAPTIVE, UH_TONE_WARN, L"Giriş gerekiyor", L"Bu ağa önce giriş yapmanız gerekiyor.", 1,
        UH_A_CAPTIVE, UH_BTN_PRIMARY, L"Giriş sayfasını aç", UH_FOOT_PAUSE);
    in.net_note = UH_NOTE_CLOCK;
    row("clock-wrong", &in, UH_GL_CLOCK, UH_TONE_WARN, L"Saat yanlış",
        L"Bilgisayarın saati yanlış; bu yüzden güvenli siteler açılmıyor.", 1, UH_A_CLOCK, UH_BTN_PRIMARY,
        L"Saat ayarlarını aç", UH_FOOT_PAUSE);

    base(&in, UH_ST_MANAGED);
    row("managed-network", &in, UH_GL_MANAGED, UH_TONE_WARN, L"Bu ağda kapalı",
        L"Okul ya da kurum ağı bağlantıları denetliyor olabilir. TurkishDPI bu ağda kapalı kalır.", 1, UH_A_NETGATE,
        UH_BTN_SECONDARY, L"Yine de çalıştır", UH_FOOT_NONE);

    base(&in, UH_ST_ERROR);
    in.driver_err = 2;
    row("error-driver", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Sürücü yüklenemedi",
        L"TurkishDPI'ın ağ sürücüsü eksik ya da bozuk. Programı yeniden indirmek sorunu çözer.", 1, UH_A_DRIVER_HELP,
        UH_BTN_PRIMARY, L"Nasıl düzeltilir?", UH_FOOT_NONE);
    in.driver_err = 1006;
    row("error-driver (altered file)", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Sürücü yüklenemedi",
        L"TurkishDPI'ın ağ sürücüsü eksik ya da bozuk. Programı yeniden indirmek sorunu çözer.", 1, UH_A_DRIVER_HELP,
        UH_BTN_PRIMARY, L"Nasıl düzeltilir?", UH_FOOT_NONE);
    in.driver_err = 1275;
    row("error-antivirus", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Antivirüs engelledi",
        L"Antivirüs programı TurkishDPI'ın sürücüsünü durdurdu.", 1, UH_A_AV_HELP, UH_BTN_PRIMARY,
        L"Nasıl izin verilir?", UH_FOOT_NONE);
    in.driver_err = 1920;
    row("error-antivirus (quarantined)", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Antivirüs engelledi",
        L"Antivirüs programı TurkishDPI'ın sürücüsünü durdurdu.", 1, UH_A_AV_HELP, UH_BTN_PRIMARY,
        L"Nasıl izin verilir?", UH_FOOT_NONE);
    in.driver_err = 654;
    in.detail = L"Başka bir WinDivert sürücüsü yüklü. Windows'u yeniden başlatın.";
    row("error-driver 654 (no row: the controller's text, no button)", &in, UH_GL_ERROR, UH_TONE_ERROR,
        L"Sürücü yüklenemedi", L"Başka bir WinDivert sürücüsü yüklü. Windows'u yeniden başlatın.", 0, 0, 0, NULL,
        UH_FOOT_NONE);

    base(&in, UH_ST_ERROR);
    row("error-engine", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Koruma durdu", L"Koruma beklenmedik biçimde kapandı.", 1,
        UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene", UH_FOOT_PAUSE);
    in.app_err = 1;
    row("error-engine (start failed, retry helps)", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Koruma durdu",
        L"Koruma beklenmedik biçimde kapandı.", 1, UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene", UH_FOOT_PAUSE);
    in.app_err = 2;
    in.detail = L"TurkishDPI'ı kapatıp yeniden açın.";
    row("error-engine (restart needed: no button)", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Koruma durdu",
        L"TurkishDPI'ı kapatıp yeniden açın.", 0, 0, 0, NULL, UH_FOOT_NONE);

    base(&in, UH_ST_ERROR);
    in.no_method = 1;
    row("error-no-method", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Yöntem bulunamadı",
        L"Ev Wi-Fi ağında hiçbir yöntem engelli siteleri açamadı.", 1, UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene",
        UH_FOOT_NONE);

    base(&in, UH_ST_STARTING);
    in.conflict = 1;
    in.conflict_name = L"zapret";
    row("conflict", &in, UH_GL_QUESTION, UH_TONE_WARN, L"Çakışan program var",
        L"zapret de aynı işi yapıyor; ikisi birlikte çalışamaz.", 2, UH_A_CONFLICT, UH_BTN_PRIMARY,
        L"zapret programını durdur", UH_FOOT_NONE);
    uh_map(&in, &o);
    CHECK(o.act[1] == UH_A_EXIT && o.act_kind[1] == UH_BTN_SECONDARY, "conflict: second button");
    CHECK_W(o.act_label[1], L"Çıkış", "conflict: exit");
    in.conflict_name = L"WinDivertSvc";   /* 12 > 9 characters */
    uh_map(&in, &o);
    CHECK_W(o.act_label[0], L"Diğer programı durdur", "conflict, long name");
    CHECK_W(o.sub, L"WinDivertSvc de aynı işi yapıyor; ikisi birlikte çalışamaz.", "conflict, long name sub");
    in.conflict_name = L"123456789";      /* exactly 9 */
    uh_map(&in, &o);
    CHECK_W(o.act_label[0], L"123456789 programını durdur", "conflict, 9 characters");
    in.conflict_name = NULL;              /* the controller does not name it */
    row("conflict, unnamed", &in, UH_GL_QUESTION, UH_TONE_WARN, L"Çakışan program var",
        L"Başka bir program da aynı işi yapıyor; ikisi birlikte çalışamaz.", 2, UH_A_CONFLICT, UH_BTN_PRIMARY,
        L"Diğer programı durdur", UH_FOOT_NONE);

    /* updated (one-time) over the state's own row */
    base(&in, UH_ST_ACTIVE);
    in.updated_ver = L"3.0.0";
    uh_map(&in, &o);
    CHECK(o.nnotice == 1 && o.notice[0].id == UH_N_UPDATED && o.notice[0].closable &&
          o.notice[0].action == UH_NA_NONE && o.notice[0].tone == UH_NT_INFO, "updated: notice");
    CHECK_W(o.notice[0].text, L"Sürüm 3.0.0 yüklendi", "updated text");
    CHECK_W(o.notice[0].action_label, L"", "updated: no action");
    CHECK(o.glyph == UH_GL_OK && o.nact == 1, "updated: the state's row is unchanged");

    /* payment-off over paused */
    base(&in, UH_ST_PAUSED);
    in.payment_off = 1;
    uh_map(&in, &o);
    CHECK(o.nnotice == 1 && o.notice[0].id == UH_N_PAYOFF && o.notice[0].tone == UH_NT_WARN &&
          o.notice[0].action == UH_NA_PAYMENT && !o.notice[0].closable, "payment-off: notice");
    CHECK_W(o.notice[0].text, L"Banka siteleri korunmuyor.", "payment-off text");
    CHECK_W(o.notice[0].action_label, L"Aç", "payment-off action");
    CHECK(o.footer == UH_FOOT_RESUME, "payment-off: the state's footer");

    /* notices-several: highest severity first, the rest counted */
    base(&in, UH_ST_ACTIVE);
    in.payment_off = 1;
    in.firstrun_offer = 1;
    in.updated_ver = L"3.0.0";
    uh_map(&in, &o);
    CHECK(o.nnotice == 3 && o.notice[0].id == UH_N_PAYOFF && o.notice[1].id == UH_N_FIRSTRUN &&
          o.notice[2].id == UH_N_UPDATED, "notices-several: order");
    CHECK_W(o.more, L"2 bildirim daha ›", "notices-several link");
    CHECK_W(o.more_name, L"2 bildirim daha", "notices-several link name");
}

static void test_gaps(void) {
    uh_in_t in;
    uh_out_t o;
    /* no network name yet: sentences without {ağ} */
    base(&in, UH_ST_ACTIVE);
    in.network = L"";
    uh_map(&in, &o);
    CHECK_W(o.sub, L"Engelli siteler açılıyor.", "active, no name");
    in.state = UH_ST_PARTIAL;
    uh_map(&in, &o);
    CHECK_W(o.sub, L"Bazı engelli siteler hâlâ açılmıyor.", "partial, no name");
    in.state = UH_ST_STANDBY;
    uh_map(&in, &o);
    CHECK_W(o.sub, L"Siteler TurkishDPI olmadan da açılıyor.", "standby, no name");
    in.state = UH_ST_SCANNING;
    in.scan_pos = 1;
    in.scan_total = 9;
    in.network = NULL;
    uh_map(&in, &o);
    CHECK_W(o.sub, L"Uygun yöntem deneniyor: 1 / 9.", "scanning, no name");
    in.state = UH_ST_ERROR;
    in.no_method = 1;
    uh_map(&in, &o);
    CHECK_W(o.sub, L"Hiçbir yöntem engelli siteleri açamadı.", "no-method, no name");

    /* {ağ} longer than 24 characters: middle ellipsis; no suffix glued */
    base(&in, UH_ST_ACTIVE);
    in.network = L"Kafe Misafir Ağı Bina B Kat 2";   /* 29 */
    uh_map(&in, &o);
    CHECK_W(o.sub, L"Kafe Misafir…ina B Kat 2 ağında engelli siteler açılıyor.", "long network name");

    /* the 2.x notices */
    base(&in, UH_ST_ACTIVE);
    in.proxy_broken = 1;
    in.rival = L"GoodbyeDPI";
    in.upd = UH_UPD_OFFER;
    in.upd_tag = L"v3.0.1";
    uh_map(&in, &o);
    CHECK(o.nnotice == 3 && o.notice[0].id == UH_N_PROXY && o.notice[1].id == UH_N_RIVAL &&
          o.notice[2].id == UH_N_UPD, "2.x notices: order (warnings before the update)");
    CHECK_W(o.notice[0].text, L"Proxy ayarı bozuk.", "proxy");
    CHECK(o.notice[0].action == UH_NA_PROXY, "proxy: repair");
    CHECK_W(o.notice[1].text, L"GoodbyeDPI çalışıyor; birini kapatın.", "rival");
    CHECK(o.notice[1].action == UH_NA_NONE, "rival: nothing to press");
    CHECK_W(o.notice[2].text, L"Yeni sürüm hazır: v3.0.1", "update offer");
    CHECK_W(o.notice[2].action_label, L"Güncelle", "update offer action");
    CHECK_W(o.more, L"2 bildirim daha ›", "2.x notices link");
    in.state = UH_ST_MANAGED;   /* never repaired on a managed network */
    uh_map(&in, &o);
    CHECK(o.notice[0].action == UH_NA_NONE, "proxy on a managed network: no repair");
    CHECK_W(o.notice[0].text, L"Bu ağda proxy ayarına dokunulmuyor.", "proxy, managed");

    base(&in, UH_ST_ACTIVE);
    in.upd_tag = L"v3.0.1";
    in.upd = UH_UPD_BUSY;
    uh_map(&in, &o);
    CHECK_W(o.notice[0].text, L"Güncelleniyor: v3.0.1…", "update busy");
    CHECK(o.notice[0].action == UH_NA_NONE, "update busy: nothing to press");
    in.upd = UH_UPD_CHECKING;
    uh_map(&in, &o);
    CHECK_W(o.notice[0].text, L"Güncellemeler denetleniyor…", "update checking");
    in.upd = UH_UPD_STAGED;
    uh_map(&in, &o);
    CHECK_W(o.notice[0].text, L"v3.0.1 kurulmaya hazır.", "update staged");
    CHECK_W(o.notice[0].action_label, L"Şimdi kur", "update staged action");
    in.upd = UH_UPD_FAILED;
    in.upd_why = L"Güncelleme indirilemedi";
    in.payment_off = 1;
    uh_map(&in, &o);
    CHECK(o.nnotice == 2 && o.notice[0].id == UH_N_PAYOFF && o.notice[1].id == UH_N_UPD &&
          o.notice[1].tone == UH_NT_WARN && o.notice[1].action == UH_NA_UPD_RETRY, "update failed: warn, retry");
    CHECK_W(o.more, L"1 bildirim daha ›", "one more");
}

/* every home text against the limits of V3-SPEC section 10 and the banned words */
static int wl(const wchar_t *s) { return (int)wcslen(s); }

static int banned(const wchar_t *s) {
    static const wchar_t *const w[] = { L"DNS", L"SNI", L"TLS", L"TCP", L"IP", L"DPI", L"paket", L"profil" };
    for (size_t i = 0; i < sizeof(w) / sizeof(w[0]); i++) {
        size_t n = wcslen(w[i]);
        for (const wchar_t *p = s; *p; p++) {
            int before = p == s || p[-1] == L' ' || p[-1] == L'(';
            int after = p[n] == 0 || p[n] == L' ' || p[n] == L'.' || p[n] == L',' || p[n] == L';';
            if (before && after && !wcsncmp(p, w[i], n)) return 1;
        }
    }
    return 0;
}

static void test_limits(void) {
    static const int states[] = { UH_ST_STARTING, UH_ST_SCANNING, UH_ST_ACTIVE, UH_ST_PARTIAL, UH_ST_STANDBY,
                                  UH_ST_PAUSED, UH_ST_OFFLINE, UH_ST_ERROR, UH_ST_MANAGED };
    static const long errs[] = { 0, 2, 1275, 1920, 1006 };
    for (size_t s = 0; s < sizeof(states) / sizeof(states[0]); s++)
        for (int v = 0; v < 24; v++) {
            uh_in_t in;
            uh_out_t o;
            base(&in, states[s]);
            in.network = L"123456789012345678901234";   /* the longest {ağ} (24) */
            in.why = v % 3;
            in.net_note = v % 3;
            in.still_trying = v & 1;
            in.learned = v & 2 ? 0 : 3;
            in.scan_pos = v & 4 ? 10 : 0;
            in.scan_total = 10;
            in.driver_err = errs[v % 5];
            in.no_method = v & 8 ? 1 : 0;
            in.conflict = v & 16 ? 1 : 0;
            in.conflict_name = L"zapret";
            uh_map(&in, &o);
            CHECK(wl(o.head) <= 22, "headline over 22: %s", esc(o.head));
            CHECK(wl(o.sub) <= 90, "sub-line over 90 (%d): %s", wl(o.sub), esc(o.sub));
            CHECK(!banned(o.head) && !banned(o.sub), "banned word: %s / %s", esc(o.head), esc(o.sub));
            for (int a = 0; a < o.nact; a++) CHECK(wl(o.act_label[a]) <= 28, "button over 28: %s", esc(o.act_label[a]));
        }
    {
        uh_in_t in;
        uh_out_t o;
        base(&in, UH_ST_ACTIVE);
        in.payment_off = 1;
        in.firstrun_offer = 1;
        in.updated_ver = L"10.20.30";
        uh_map(&in, &o);
        for (int i = 0; i < o.nnotice; i++) {
            int lim = o.notice[i].action_label[0] ? 34 : 40;
            CHECK(wl(o.notice[i].text) <= lim, "notice over %d: %s", lim, esc(o.notice[i].text));
            CHECK(wl(o.notice[i].action_label) <= 12, "notice action over 12: %s", esc(o.notice[i].action_label));
            CHECK(!banned(o.notice[i].text), "banned word in a notice: %s", esc(o.notice[i].text));
        }
        CHECK(wl(o.more) <= 24, "link over 24");
    }
}

static void test_ellipsis(void) {
    wchar_t b[64];
    uh_middle_ellipsis(L"Ev Wi-Fi", 24, b, 64);
    CHECK_W(b, L"Ev Wi-Fi", "short name unchanged");
    uh_middle_ellipsis(L"123456789012345678901234", 24, b, 64);
    CHECK_W(b, L"123456789012345678901234", "exactly 24 unchanged");
    uh_middle_ellipsis(L"1234567890123456789012345", 24, b, 64);
    CHECK_W(b, L"123456789012…56789012345", "25 -> 24 with the ellipsis");
    CHECK(wcslen(b) == 24, "ellipsised length %d", (int)wcslen(b));
    uh_middle_ellipsis(L"abcdefghij", 5, b, 4);   /* the output buffer is the limit */
    CHECK(wcslen(b) == 3, "small buffer: %d", (int)wcslen(b));
    uh_middle_ellipsis(NULL, 24, b, 64);
    CHECK(b[0] == 0, "NULL in");
}

/* ---------- line breaking ---------- */
/* fixed width per character */
static int m_fixed(void *ctx, const wchar_t *s, int len) {
    (void)s;
    return len * *(int *)ctx;
}

/* proportional-ish: narrow i/l/ı/., wide m/w/M/W, the rest 7 */
static int m_prop(void *ctx, const wchar_t *s, int len) {
    int w = 0;
    (void)ctx;
    for (int i = 0; i < len; i++) {
        wchar_t c = s[i];
        if (c == L'i' || c == L'l' || c == L'\x131' || c == L'.' || c == L' ' || c == L'\'') w += 3;
        else if (c == L'm' || c == L'w' || c == L'M' || c == L'W') w += 11;
        else w += 7;
    }
    return w;
}

/* the lines a break list makes */
static void lines_of(const wchar_t *s, int n, const int *brk, wchar_t out[3][200]) {
    int start = 0, len = (int)wcslen(s);
    for (int l = 0; l < 3; l++) out[l][0] = 0;
    for (int l = 0; l < n; l++) {
        int end = l < n - 1 ? brk[l] : len, k = 0;
        for (int i = start; i < end && k < 199; i++) out[l][k++] = s[i];
        out[l][k] = 0;
        start = end + 1;
    }
}

static int words(const wchar_t *s) {
    int n = 0, in = 0;
    for (; *s; s++) {
        if (*s == L' ') in = 0;
        else if (!in) { in = 1; n++; }
    }
    return n;
}

static void test_wrap(void) {
    int w7 = 7, brk[2], n;
    wchar_t ln[3][200];
    const wchar_t *t;

    /* fits: one line, also when the width is exactly the text's */
    t = L"Birkaç saniye sürer.";
    n = uh_wrap(t, 20 * 7, m_fixed, &w7, brk, 2);
    CHECK(n == 1, "exact fit: %d lines", n);
    n = uh_wrap(t, 20 * 7 - 1, m_fixed, &w7, brk, 2);
    CHECK(n == 2, "one pixel short: %d lines", n);
    lines_of(t, n, brk, ln);
    CHECK_W(ln[0], L"Birkaç", "short text, line 1");          /* the middle would leave */
    CHECK_W(ln[1], L"saniye sürer.", "short text, line 2");   /* "sürer." alone below */

    /* Turkish sentence: balanced halves, never a lone word below */
    t = L"Okul ya da kurum ağı bağlantıları denetliyor olabilir. TurkishDPI bu ağda kapalı kalır.";
    n = uh_wrap(t, 352, m_prop, NULL, brk, 2);
    CHECK(n == 2, "managed: %d lines", n);
    lines_of(t, n, brk, ln);
    CHECK(m_prop(NULL, ln[0], (int)wcslen(ln[0])) <= 352 && m_prop(NULL, ln[1], (int)wcslen(ln[1])) <= 352,
          "managed: lines fit");
    {
        int a = m_prop(NULL, ln[0], (int)wcslen(ln[0])), b = m_prop(NULL, ln[1], (int)wcslen(ln[1]));
        int d = a > b ? a - b : b - a;
        /* no other break is more even */
        int len = (int)wcslen(t);
        for (int i = 1; i < len - 1; i++) {
            if (t[i] != L' ') continue;
            {
                int x = m_prop(NULL, t, i), y = m_prop(NULL, t + i + 1, len - i - 1), dd = x > y ? x - y : y - x;
                if (x <= 352 && y <= 352 && words(t + i + 1) >= 2) CHECK(d <= dd, "managed: break at %d is more even", i);
            }
        }
        CHECK(words(ln[1]) >= 2, "managed: lone word below");
    }

    /* the nearest-middle break would leave one word: a balanced break with
     * two words below is taken instead */
    t = L"AAAAAAAAAA BB CCCCCCCCCCC";   /* the middle (10+2 | 11) leaves one word */
    n = uh_wrap(t, 14 * 7, m_fixed, &w7, brk, 2);
    lines_of(t, n, brk, ln);
    CHECK(n == 2 && !wcscmp(ln[0], L"AAAAAAAAAA") && !wcscmp(ln[1], L"BB CCCCCCCCCCC"),
          "lone word avoided: %d lines, \"%s\" / \"%s\"", n, esc(ln[0]), esc(ln[1]));
    /* only a lone word fits below: taken (the alternative does not fit) */
    t = L"aaaa bbbb cccc dddddddddddddddd";
    n = uh_wrap(t, 20 * 7, m_fixed, &w7, brk, 2);
    lines_of(t, n, brk, ln);
    CHECK(n == 2 && !wcscmp(ln[1], L"dddddddddddddddd"), "lone word unavoidable: %d", n);

    /* two words only: the lone word is unavoidable */
    t = L"aaaaaaaaaa bbbbbbbbbb";
    n = uh_wrap(t, 12 * 7, m_fixed, &w7, brk, 2);
    lines_of(t, n, brk, ln);
    CHECK(n == 2 && !wcscmp(ln[0], L"aaaaaaaaaa") && !wcscmp(ln[1], L"bbbbbbbbbb"), "two words");

    /* no space: one (overflowing) line */
    t = L"bir-cok-uzun-alt-alan-adi.ornek-site.com.tr";
    n = uh_wrap(t, 100, m_fixed, &w7, brk, 2);
    CHECK(n == 1, "no space: %d lines", n);

    /* a long word: it gets its own line, the rest is balanced */
    t = L"Adres bir-cok-uzun-alt-alan-adi.ornek-site.com.tr bulunamadı.";
    n = uh_wrap(t, 46 * 7, m_fixed, &w7, brk, 2);
    lines_of(t, n, brk, ln);
    CHECK(n == 3 || n == 2, "long word: %d lines", n);
    for (int l = 0; l < n; l++) CHECK(wcslen(ln[l]) * 7 <= 46 * 7, "long word: line %d over", l);

    /* three lines when two do not fit; the last keeps two words */
    t = L"Bu ağ yavaş yanıt veriyor; biraz daha sürebilir ve bir dakika kadar bekleyebilirsiniz.";
    n = uh_wrap(t, 32 * 7, m_fixed, &w7, brk, 2);
    lines_of(t, n, brk, ln);
    CHECK(n == 3, "three lines: %d", n);
    for (int l = 0; l < n; l++) CHECK(wcslen(ln[l]) <= 32, "three lines: line %d is %d chars", l, (int)wcslen(ln[l]));
    CHECK(words(ln[2]) >= 2, "three lines: lone word below");
    /* only one break allowed: two lines, best effort */
    n = uh_wrap(t, 32 * 7, m_fixed, &w7, brk, 1);
    CHECK(n == 2, "one break allowed: %d", n);
    /* nothing fits in three lines: still at most three, never more */
    n = uh_wrap(t, 10 * 7, m_fixed, &w7, brk, 2);
    CHECK(n >= 1 && n <= 3, "too narrow: %d lines", n);

    /* empty and single word */
    CHECK(uh_wrap(L"", 10, m_fixed, &w7, brk, 2) == 1, "empty");
    CHECK(uh_wrap(L"kelime", 10, m_fixed, &w7, brk, 2) == 1, "one word");
    /* double spaces and a leading space are no break candidates of their own */
    t = L" aaaa  bbbb cccc";
    n = uh_wrap(t, 9 * 7, m_fixed, &w7, brk, 2);
    CHECK(n >= 2 && n <= 3, "double spaces: %d", n);
    if (n >= 2) CHECK(t[brk[0]] == L' ' && t[brk[0] - 1] != L' ', "double spaces: break after a word");
}

int main(void) {
    test_rows();
    test_gaps();
    test_limits();
    test_ellipsis();
    test_wrap();
    printf("uihome_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
