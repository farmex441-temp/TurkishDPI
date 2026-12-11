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
    in->retry_due = 1;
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
    in.new_method = 1;
    row("active-new-method", &in, UH_GL_OK, UH_TONE_OK, L"Koruma açık",
        L"Sağlayıcı engelleme yöntemini değiştirdi; yeni yöntem bulundu.", 1, UH_A_SITECHECK, UH_BTN_SECONDARY,
        L"Bir site açılmıyor mu?", UH_FOOT_PAUSE);
    /* L2: every built-in target unreachable - running, but nothing verifies it;
     * the flag wins over the other active sub-lines */
    in.unverified = 1;
    in.learned_net = 1;
    row("active-unverified", &in, UH_GL_WARN, UH_TONE_WARN, L"Doğrulanamıyor",
        L"Test siteleri bu ağda açılmıyor; yöntemin çalıştığı denetlenemiyor.", 1, UH_A_SITECHECK, UH_BTN_SECONDARY,
        L"Bir site açılmıyor mu?", UH_FOOT_PAUSE);
    in.unverified = 0;
    in.learned_net = 0;
    in.state = UH_ST_PARTIAL;   /* only the active state reads the flag */
    {
        uh_out_t a, b;
        uh_map(&in, &a);
        in.unverified = 1;
        uh_map(&in, &b);
        CHECK(a.glyph == b.glyph && !wcscmp(a.head, b.head) && !wcscmp(a.sub, b.sub), "unverified: partial unchanged");
    }
    in.state = UH_ST_ACTIVE;
    in.unverified = 0;
    in.new_method = 0;
    in.learned_net = 1;
    row("active learned", &in, UH_GL_OK, UH_TONE_OK, L"Koruma açık", L"Bu ağ için öğrenilen yöntem kullanıldı.", 1,
        UH_A_SITECHECK, UH_BTN_SECONDARY, L"Bir site açılmıyor mu?", UH_FOOT_PAUSE);

    base(&in, UH_ST_PARTIAL);
    row("partial", &in, UH_GL_WARN, UH_TONE_WARN, L"Kısmen çalışıyor",
        L"Ev Wi-Fi ağında bazı engelli siteler hâlâ açılmıyor.", 1, UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene",
        UH_FOOT_PAUSE);

    base(&in, UH_ST_SCANNING);
    in.phase = UH_PH_SCAN;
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
    /* "k / n" only during a trial: a step left over in another busy phase
     * (a restart, a site search, a check after the scan) is never shown */
    {
        static const int ph[] = { UH_PH_NONE, UH_PH_CHECK, UH_PH_RESTART, UH_PH_SITE, UH_PH_START };
        for (size_t i = 0; i < sizeof(ph) / sizeof(ph[0]); i++) {
            in.phase = ph[i];
            in.scan_pos = 3;
            in.still_trying = 0;
            row("busy phase with a stale step", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Bağlantı denetleniyor",
                L"Birkaç saniye sürer.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
            in.still_trying = 1;   /* "Hâlâ deneniyor…" works in every non-trial phase */
            row("busy phase, long wait", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Hâlâ deneniyor…",
                L"Bu ağ yavaş yanıt veriyor; biraz daha sürebilir.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
        }
        in.phase = UH_PH_SCAN;
        in.still_trying = 1;   /* a real step wins over the long wait */
        row("scanning while still trying", &in, UH_GL_BUSY, UH_TONE_BUSY, L"Yöntem aranıyor",
            L"Ev Wi-Fi ağı için uygun yöntem deneniyor: 3 / 10.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
    }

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
    in.first_run = 1;
    in.phase = UH_PH_SCAN;
    in.scan_pos = 2;
    in.scan_total = 10;
    row("first-run", &in, UH_GL_BUSY, UH_TONE_BUSY, L"İlk kurulum",
        L"Bu ağ için en iyi yöntem aranıyor. Bir dakika sürebilir.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
    in.scan_pos = 0;
    in.phase = UH_PH_CHECK;
    in.still_trying = 1;   /* the first run's own sentence stays */
    row("first-run, no step yet", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"İlk kurulum",
        L"Bu ağ için en iyi yöntem aranıyor. Bir dakika sürebilir.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
    /* the latch alone decides (g_ui.first_run): nothing about learned counts */
    in.first_run = 0;
    in.still_trying = 0;
    row("not a first run", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Bağlantı denetleniyor", L"Birkaç saniye sürer.",
        0, 0, 0, NULL, UH_FOOT_PAUSE);
    in.state = UH_ST_STARTING;   /* a start is never the first run's search */
    in.first_run = 1;
    row("starting with the latch", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Bağlantı denetleniyor",
        L"Birkaç saniye sürer.", 0, 0, 0, NULL, UH_FOOT_PAUSE);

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
    in.pause_at = L"14:30";
    row("paused-1h", &in, UH_GL_PAUSED, UH_TONE_IDLE, L"Duraklatıldı",
        L"Saat 14:30 olunca kendiliğinden devam eder.", 1, UH_A_RESUME, UH_BTN_PRIMARY, L"Devam et", UH_FOOT_RESUME);
    uh_map(&in, &o);
    {
        uh_out_t o2;
        in.pause_at = L"";   /* untimed again: another sub-line (a text swap) */
        uh_map(&in, &o2);
        CHECK(o.sub_id != o2.sub_id && o.head_id == o2.head_id, "paused-1h: own sub-line id");
    }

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
        L"Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir.", 1, UH_A_NETGATE,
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
    {   /* every code class (decision 16.21) */
        static const long dl[] = { 2, 126, 193, 1006 }, av[] = { 1275, 1920 };
        static const long tx[] = { 5, 577, 654, 1753, 50, 87, 31, 1058, 123456 };
        char nm[64];
        for (size_t i = 0; i < sizeof(dl) / sizeof(dl[0]); i++) {
            in.driver_err = dl[i];
            snprintf(nm, sizeof(nm), "driver %ld: download row", dl[i]);
            CHECK(uh_driver_row(dl[i]) == UH_DRV_DOWNLOAD, "%s: class", nm);
            row(nm, &in, UH_GL_ERROR, UH_TONE_ERROR, L"Sürücü yüklenemedi",
                L"TurkishDPI'ın ağ sürücüsü eksik ya da bozuk. Programı yeniden indirmek sorunu çözer.", 1,
                UH_A_DRIVER_HELP, UH_BTN_PRIMARY, L"Nasıl düzeltilir?", UH_FOOT_NONE);
        }
        for (size_t i = 0; i < sizeof(av) / sizeof(av[0]); i++) {
            in.driver_err = av[i];
            snprintf(nm, sizeof(nm), "driver %ld: antivirus row", av[i]);
            CHECK(uh_driver_row(av[i]) == UH_DRV_AV, "%s: class", nm);
            row(nm, &in, UH_GL_ERROR, UH_TONE_ERROR, L"Antivirüs engelledi",
                L"Antivirüs programı TurkishDPI'ın sürücüsünü durdurdu.", 1, UH_A_AV_HELP, UH_BTN_PRIMARY,
                L"Nasıl izin verilir?", UH_FOOT_NONE);
        }
        in.detail = L"Yönetici izni gerekiyor. Programı yönetici olarak çalıştırın. (hata 5)";
        for (size_t i = 0; i < sizeof(tx) / sizeof(tx[0]); i++) {
            in.driver_err = tx[i];
            snprintf(nm, sizeof(nm), "driver %ld: the controller's text, no download offer", tx[i]);
            CHECK(uh_driver_row(tx[i]) == UH_DRV_TEXT, "%s: class", nm);
            row(nm, &in, UH_GL_ERROR, UH_TONE_ERROR, L"Sürücü yüklenemedi",
                L"Yönetici izni gerekiyor. Programı yönetici olarak çalıştırın. (hata 5)", 0, 0, 0, NULL,
                UH_FOOT_NONE);
        }
        CHECK(uh_driver_row(0) == UH_DRV_NONE, "no driver error");
        in.detail = NULL;
        in.driver_err = 577;
        row("driver 577 without a text", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Sürücü yüklenemedi",
            L"TurkishDPI'ın ağ sürücüsü başlatılamadı.", 0, 0, 0, NULL, UH_FOOT_NONE);
    }

    base(&in, UH_ST_ERROR);
    row("error-engine", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Koruma durdu", L"Koruma beklenmedik biçimde kapandı.", 1,
        UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene", UH_FOOT_PAUSE);
    in.retry_due = 0;   /* "Motor sürekli kapanıyor", "Başlatılamadı" after three refusals */
    row("error-engine, nothing scheduled: no pause toggle", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Koruma durdu",
        L"Koruma beklenmedik biçimde kapandı.", 1, UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene", UH_FOOT_NONE);
    in.retry_due = 1;
    /* error-engine-start (decision 16.29): the process could not be created */
    in.app_err = 1;
    in.detail = L"Motor işlemi başlatılamadı (Windows hatası 225). Antivirüs TurkishDPI.exe'yi engellemiş olabilir.";
    row("error-engine-start (retry scheduled)", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Koruma başlatılamadı",
        L"Motor işlemi başlatılamadı (Windows hatası 225). Antivirüs TurkishDPI.exe'yi engellemiş olabilir.", 1,
        UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene", UH_FOOT_PAUSE);
    in.retry_due = 0;
    row("error-engine-start (nothing scheduled: no pause toggle)", &in, UH_GL_ERROR, UH_TONE_ERROR,
        L"Koruma başlatılamadı",
        L"Motor işlemi başlatılamadı (Windows hatası 225). Antivirüs TurkishDPI.exe'yi engellemiş olabilir.", 1,
        UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene", UH_FOOT_NONE);
    in.retry_due = 1;
    in.detail = NULL;
    row("error-engine-start without a text", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Koruma başlatılamadı",
        L"Motor işlemi başlatılamadı.", 1, UH_A_RETRY, UH_BTN_PRIMARY, L"Yeniden dene", UH_FOOT_PAUSE);
    in.driver_err = 1275;   /* a driver error wins (engine_fatal never sets both) */
    row("driver error over app_err 1", &in, UH_GL_ERROR, UH_TONE_ERROR, L"Antivirüs engelledi",
        L"Antivirüs programı TurkishDPI'ın sürücüsünü durdurdu.", 1, UH_A_AV_HELP, UH_BTN_PRIMARY,
        L"Nasıl izin verilir?", UH_FOOT_NONE);
    in.driver_err = 0;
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
    in.conflict_box = 1;
    row("conflict", &in, UH_GL_QUESTION, UH_TONE_WARN, L"Çakışan program var",
        L"zapret de aynı işi yapıyor; ikisi birlikte çalışamaz.", 1, UH_A_CONFLICT, UH_BTN_SECONDARY,
        L"Soruyu göster", UH_FOOT_NONE);
    in.conflict_name = L"WinDivertSvc";   /* a long name: the button does not change */
    row("conflict, long name", &in, UH_GL_QUESTION, UH_TONE_WARN, L"Çakışan program var",
        L"WinDivertSvc de aynı işi yapıyor; ikisi birlikte çalışamaz.", 1, UH_A_CONFLICT, UH_BTN_SECONDARY,
        L"Soruyu göster", UH_FOOT_NONE);
    in.conflict_name = NULL;              /* the controller does not name it */
    row("conflict, unnamed", &in, UH_GL_QUESTION, UH_TONE_WARN, L"Çakışan program var",
        L"Başka bir program da aynı işi yapıyor; ikisi birlikte çalışamaz.", 1, UH_A_CONFLICT, UH_BTN_SECONDARY,
        L"Soruyu göster", UH_FOOT_NONE);
    in.conflict_box = 0;                  /* no box open: no button */
    row("conflict, no box", &in, UH_GL_QUESTION, UH_TONE_WARN, L"Çakışan program var",
        L"Başka bir program da aynı işi yapıyor; ikisi birlikte çalışamaz.", 0, 0, 0, NULL, UH_FOOT_NONE);
    in.conflict = 0;                      /* a start without the question: busy */
    row("starting, no conflict", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Bağlantı denetleniyor",
        L"Birkaç saniye sürer.", 0, 0, 0, NULL, UH_FOOT_PAUSE);
    in.state = UH_ST_SCANNING;            /* the flag belongs to the start only */
    in.conflict = 1;
    row("scanning with a stale conflict flag", &in, UH_GL_BUSY_IND, UH_TONE_BUSY, L"Bağlantı denetleniyor",
        L"Birkaç saniye sürer.", 0, 0, 0, NULL, UH_FOOT_PAUSE);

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

    /* notices-several: payment-off never hides another notice */
    base(&in, UH_ST_ACTIVE);
    in.payment_off = 1;
    in.firstrun_offer = 1;
    in.updated_ver = L"3.0.0";
    uh_map(&in, &o);
    CHECK(o.nnotice == 3 && o.notice[0].id == UH_N_FIRSTRUN && o.notice[1].id == UH_N_UPDATED &&
          o.notice[2].id == UH_N_PAYOFF, "notices-several: order");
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
    in.phase = UH_PH_SCAN;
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
    CHECK(o.nnotice == 3 && o.notice[0].id == UH_N_UPD && o.notice[1].id == UH_N_PROXY &&
          o.notice[2].id == UH_N_RIVAL, "2.x notices: order (the update first)");
    CHECK_W(o.notice[1].text, L"Proxy ayarı bozuk.", "proxy");
    CHECK(o.notice[1].action == UH_NA_PROXY, "proxy: repair");
    CHECK_W(o.notice[2].text, L"GoodbyeDPI çalışıyor; birini kapatın.", "rival");
    CHECK(o.notice[2].action == UH_NA_NONE, "rival: nothing to press");
    CHECK_W(o.notice[0].text, L"Yeni sürüm hazır: v3.0.1", "update offer");
    CHECK_W(o.notice[0].action_label, L"Güncelle", "update offer action");
    CHECK_W(o.more, L"2 bildirim daha ›", "2.x notices link");
    in.state = UH_ST_MANAGED;   /* never repaired on a managed network */
    uh_map(&in, &o);
    CHECK(o.notice[1].action == UH_NA_NONE, "proxy on a managed network: no repair");
    CHECK_W(o.notice[1].text, L"Bu ağda proxy ayarına dokunulmuyor.", "proxy, managed");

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
    CHECK(o.nnotice == 2 && o.notice[0].id == UH_N_UPD && o.notice[1].id == UH_N_PAYOFF &&
          o.notice[0].tone == UH_NT_WARN && o.notice[0].action == UH_NA_UPD_RETRY, "update failed: warn, retry");
    CHECK_W(o.more, L"1 bildirim daha ›", "one more");
}

/* Decision 16.18: one notice on home, by a fixed priority. Every pair of
 * notices in both orders of setting, and payment-off with each other one. */
static void set_notice(uh_in_t *in, int id) {
    switch (id) {
    case UH_N_UPD:      in->upd = UH_UPD_BUSY; in->upd_tag = L"v3.0.1"; break;
    case UH_N_PROXY:    in->proxy_broken = 1; break;
    case UH_N_RIVAL:    in->rival = L"zapret"; break;
    case UH_N_FIRSTRUN: in->firstrun_offer = 1; break;
    case UH_N_UPDATED:  in->updated_ver = L"3.0.0"; break;
    case UH_N_PAYOFF:   in->payment_off = 1; break;
    }
}

/* V3-SPEC's notice order, written out (not the enum's order): update,
 * proxy repair, rival tool, first run, "updated", payment off */
static const int NOTICE_ORDER[UH_N_COUNT] = { UH_N_UPD, UH_N_PROXY, UH_N_RIVAL, UH_N_FIRSTRUN, UH_N_UPDATED,
                                              UH_N_PAYOFF };

static int notice_rank(int id) {
    for (int i = 0; i < UH_N_COUNT; i++)
        if (NOTICE_ORDER[i] == id) return i;
    return -1;
}

static void test_priority(void) {
    static const int upd[] = { UH_UPD_OFFER, UH_UPD_BUSY, UH_UPD_CHECKING, UH_UPD_FAILED, UH_UPD_STAGED };
    for (int i = 0; i < UH_N_COUNT; i++) CHECK(notice_rank(i) >= 0, "notice %d has a place in the order", i);
    for (int a = 0; a < UH_N_COUNT; a++)
        for (int b = 0; b < UH_N_COUNT; b++) {
            uh_in_t in;
            uh_out_t o;
            if (a == b) continue;
            base(&in, UH_ST_ACTIVE);
            set_notice(&in, a);
            set_notice(&in, b);
            uh_map(&in, &o);
            CHECK(o.nnotice == 2, "pair %d/%d: %d notices", a, b, o.nnotice);
            {
                int first = notice_rank(a) < notice_rank(b) ? a : b, second = first == a ? b : a;
                CHECK(o.notice[0].id == first && o.notice[1].id == second, "pair %d/%d: home shows %d", a, b,
                      o.notice[0].id);
            }
            CHECK_W(o.more, L"1 bildirim daha ›", "pair link");
        }
    for (int b = 0; b < UH_N_COUNT; b++) {   /* payment-off is never the one shown next to another */
        uh_in_t in;
        uh_out_t o;
        if (b == UH_N_PAYOFF) continue;
        base(&in, UH_ST_PAUSED);
        set_notice(&in, UH_N_PAYOFF);
        set_notice(&in, b);
        uh_map(&in, &o);
        CHECK(o.notice[0].id == b && o.notice[o.nnotice - 1].id == UH_N_PAYOFF, "payment-off + %d: shown %d", b,
              o.notice[0].id);
    }
    for (size_t u = 0; u < sizeof(upd) / sizeof(upd[0]); u++) {   /* every update step comes first */
        uh_in_t in;
        uh_out_t o;
        base(&in, UH_ST_ACTIVE);
        for (int b = 0; b < UH_N_COUNT; b++) set_notice(&in, b);
        in.upd = upd[u];
        in.upd_why = L"v3.0.1 kurulamadı";
        uh_map(&in, &o);
        CHECK(o.nnotice == UH_N_COUNT && o.notice[0].id == UH_N_UPD, "update step %d first", upd[u]);
        for (int i = 0; i < o.nnotice; i++)
            CHECK(o.notice[i].id == NOTICE_ORDER[i], "all six: place %d holds %d", i, o.notice[i].id);
        CHECK_W(o.more, L"5 bildirim daha ›", "all six link");
        if (upd[u] == UH_UPD_FAILED) CHECK_W(o.notice[0].text, L"v3.0.1 kurulamadı", "rolled back text");
    }
}

/* every home text against the limits of V3-SPEC section 10 and the banned words */
static int wl(const wchar_t *s) { return (int)wcslen(s); }

static int banned(const wchar_t *s) {
    static const wchar_t *const w[] = { L"DNS", L"SNI", L"TLS", L"TCP", L"IP", L"DPI", L"paket", L"profil" };
    for (size_t i = 0; i < sizeof(w) / sizeof(w[0]); i++) {
        size_t n = wcslen(w[i]);
        for (const wchar_t *p = s; *p; p++) {
            int before = p == s || p[-1] == L' ' || p[-1] == L'(';
            if (!before || wcsncmp(p, w[i], n)) continue;   /* a match means p[n] is inside the string */
            if (p[n] == 0 || p[n] == L' ' || p[n] == L'.' || p[n] == L',' || p[n] == L';') return 1;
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
            in.new_method = v % 3 == 1;
            in.learned_net = v % 3 == 2;
            in.net_note = v % 3;
            in.still_trying = v & 1;
            in.first_run = v & 2 ? 1 : 0;
            in.phase = v & 4 ? UH_PH_SCAN : UH_PH_RESTART;
            in.pause_at = v & 8 ? L"23:59" : NULL;
            in.conflict_box = v & 1;
            in.scan_pos = v & 4 ? 10 : 0;
            in.scan_total = 10;
            in.driver_err = errs[v % 5];
            in.no_method = v & 8 ? 1 : 0;
            in.conflict = v & 16 ? 1 : 0;
            in.conflict_name = L"zapret";
            in.unverified = v % 5 == 3;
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
        in.proxy_broken = 1;
        in.upd = UH_UPD_STAGED;
        in.upd_tag = L"v10.20.30";
        uh_map(&in, &o);
        for (int i = 0; i < o.nnotice; i++) {
            int lim = o.notice[i].action_label[0] ? 34 : 40;
            CHECK(wl(o.notice[i].text) <= lim, "notice over %d: %s", lim, esc(o.notice[i].text));
            CHECK(wl(o.notice[i].action_label) <= 12, "notice action over 12: %s", esc(o.notice[i].action_label));
            CHECK(!banned(o.notice[i].text), "banned word in a notice: %s", esc(o.notice[i].text));
        }
        CHECK(wl(o.more) <= 24, "link over 24");
    }
    {   /* update.c ui_blocked's two lines with the longest tag (V3-SPEC 10) */
        static const wchar_t *const why[] = { L"v12.10.11 kurulamadı", L"v12.10.11 dosyası eksik" };
        for (int i = 0; i < 2; i++) {
            uh_in_t in;
            uh_out_t o;
            base(&in, UH_ST_ACTIVE);
            in.upd = UH_UPD_FAILED;
            in.upd_tag = L"v12.10.11";
            in.upd_why = why[i];
            uh_map(&in, &o);
            CHECK(o.nnotice >= 1 && o.notice[0].id == UH_N_UPD, "update failure shown");
            CHECK_W(o.notice[0].text, why[i], "update failure text");
            CHECK(wl(o.notice[0].text) <= 34 && !banned(o.notice[0].text), "update failure line: %s",
                  esc(o.notice[0].text));
        }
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
    /* never half of a surrogate pair (G-clef U+1D11E = D834 DD1E) */
    {
        /* head of 12 would end on the high half at index 11: it ends before it */
        const wchar_t s1[] = { 'a','b','c','d','e','f','g','h','i','j','k',0xD834,0xDD1E,'n','o','p','q','r','s',
                               't','u','v','w','x','y','z', 0 };
        /* the tail of 11 would start on the low half at len - 11: it starts after it */
        const wchar_t s2[] = { 'a','b','c','d','e','f','g','h','i','j','k','l','m','n',0xD834,0xDD1E,'q','r','s',
                               't','u','v','w','x','y','z', 0 };
        uh_middle_ellipsis(s1, 24, b, 64);
        for (int i = 0; b[i]; i++) {
            int hi = b[i] >= 0xD800 && b[i] <= 0xDBFF, lo = b[i] >= 0xDC00 && b[i] <= 0xDFFF;
            if (hi) CHECK(b[i + 1] >= 0xDC00 && b[i + 1] <= 0xDFFF, "head: lone high surrogate at %d", i);
            if (lo) CHECK(i > 0 && b[i - 1] >= 0xD800 && b[i - 1] <= 0xDBFF, "head: lone low surrogate at %d", i);
        }
        CHECK(b[11] == 0x2026 && (int)wcslen(b) == 23, "head: one character shorter (%d)", (int)wcslen(b));
        uh_middle_ellipsis(s2, 24, b, 64);
        for (int i = 0; b[i]; i++) {
            int hi = b[i] >= 0xD800 && b[i] <= 0xDBFF, lo = b[i] >= 0xDC00 && b[i] <= 0xDFFF;
            if (hi) CHECK(b[i + 1] >= 0xDC00 && b[i + 1] <= 0xDFFF, "tail: lone high surrogate at %d", i);
            if (lo) CHECK(i > 0 && b[i - 1] >= 0xD800 && b[i - 1] <= 0xDBFF, "tail: lone low surrogate at %d", i);
        }
        CHECK(b[12] == 0x2026 && (int)wcslen(b) == 23, "tail: one character shorter (%d)", (int)wcslen(b));
        /* a whole pair in the middle stays whole on either side */
        uh_middle_ellipsis(L"abØ34Ý1Ecd", 24, b, 64);
        CHECK_W(b, L"abØ34Ý1Ecd", "short name with a pair unchanged");
    }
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
    t = L"Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir.";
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
    if (n >= 2) CHECK(t[brk[0]] == L' ' && t[brk[0] + 1] != L' ' && brk[0] > 1, "double spaces: break before a word");
    /* U3g: a break in a run of spaces is its last space - no line begins with
     * a space; the run's other spaces end the line before (and count in it) */
    t = L"aaaa  bbbb";
    n = uh_wrap(t, 6 * 7, m_fixed, &w7, brk, 2);
    CHECK(n == 2 && brk[0] == 5, "double space: break at its second space: %d / %d", n, n > 1 ? brk[0] : -1);
    t = L"aaaa   bbbb";
    n = uh_wrap(t, 7 * 7, m_fixed, &w7, brk, 2);
    CHECK(n == 2 && brk[0] == 6, "triple space: break at its last space: %d / %d", n, n > 1 ? brk[0] : -1);
    /* the run's spaces count: line 1 "aaaa  " is 6 wide - at 5 it does not fit */
    t = L"aaaa   bbbb";
    n = uh_wrap(t, 5 * 7, m_fixed, &w7, brk, 1);
    CHECK(n == 2 && brk[0] == 6, "nothing fits: still the one break: %d", n);
    {
        static const wchar_t *const runs[] = {
            L"Bir  site   açılmıyor  mu?  Kontrol  et", L"  önde boşluk  ve  sonda  ", L"a  b  c  d  e  f  g",
            L"Yönetici izni gerekiyor.  Programı yönetici olarak    çalıştırın.",
        };
        for (int r = 0; r < 4; r++)
            for (int w = 3; w <= 30; w++)
                for (int mb = 1; mb <= 2; mb++) {
                    int len = (int)wcslen(runs[r]);
                    n = uh_wrap(runs[r], w * 7, m_fixed, &w7, brk, mb);
                    CHECK(n >= 1 && n <= mb + 1, "runs %d w=%d: %d lines", r, w, n);
                    for (int i = 0; i + 1 < n; i++) {
                        int b = brk[i], from = i ? brk[i - 1] + 1 : 0;
                        CHECK(b > from && b < len - 1 && runs[r][b] == L' ' && runs[r][b + 1] != L' ',
                              "runs %d w=%d mb=%d: break %d at %d starts a word", r, w, mb, i, b);
                    }
                    if (n > 1) {
                        /* a split that is reported fitting fits as drawn: s[start..brk) */
                        wchar_t out[128];
                        if (uh_fit_words(runs[r], w * 7, m_fixed, &w7, mb, out, 128) == 0) {
                            int start = 0;
                            for (int i = 0; i < n; i++) {
                                int end = i < n - 1 ? brk[i] : len;
                                CHECK((end - start) * 7 <= w * 7, "runs %d w=%d: line %d fits", r, w, i);
                                start = end + 1;
                            }
                        }
                    }
                }
    }
}

/* G9: a controller text too long for the sub-line ends at a word with "…" */
static void test_fit(void) {
    int w7 = 7;
    wchar_t out[200];
    const wchar_t *t = L"Yönetici izni gerekiyor. Programı yönetici olarak çalıştırın.";
    CHECK(uh_fit_words(t, 40 * 7, m_fixed, &w7, 2, out, 200) == 0, "fits: unchanged");
    CHECK_W(out, t, "fits: same text");
    /* 3 lines of 10 characters: cut at a word, never inside one */
    CHECK(uh_fit_words(t, 10 * 7, m_fixed, &w7, 2, out, 200) == 1, "too long: shortened");
    {
        int len = (int)wcslen(out), brk[2], n;
        CHECK(len > 1 && out[len - 1] == 0x2026, "ends with the ellipsis: %s", esc(out));
        CHECK(len < 2 || out[len - 2] != L' ', "no space before the ellipsis");
        /* the text before "…" is a whole-word prefix of t */
        CHECK(!wcsncmp(out, t, (size_t)(len - 1)) && (t[len - 1] == L' ' || t[len - 1] == L'.' ||
              t[len - 1] == L','), "cut at a word boundary: %s", esc(out));
        n = uh_wrap(out, 10 * 7, m_fixed, &w7, brk, 2);
        CHECK(n <= 3, "shortened text in three lines: %d", n);
    }
    /* trailing punctuation of the last kept word goes: "a, b" -> "a…" */
    CHECK(uh_fit_words(L"aaaa, bbbbbbbbbbbbbbbbbbb", 6 * 7, m_fixed, &w7, 0, out, 200) == 1, "comma: shortened");
    CHECK_W(out, L"aaaa\x2026", "comma dropped before the ellipsis");
    /* one long word: its own ellipsis (it overflows, nothing better exists) */
    CHECK(uh_fit_words(L"bircokuzunkelime ve", 5 * 7, m_fixed, &w7, 0, out, 200) == 1, "long word");
    CHECK_W(out, L"bircokuzunkelime\x2026", "long word kept whole");
    /* the output buffer is too small for the text: shortened at a word */
    CHECK(uh_fit_words(L"aaa bbb ccc ddd", 100 * 7, m_fixed, &w7, 2, out, 9) == 1, "small buffer");
    CHECK_W(out, L"aaa bbb\x2026", "small buffer: whole words");
    CHECK(uh_fit_words(NULL, 100, m_fixed, &w7, 2, out, 200) == 0 && out[0] == 0, "NULL");
    /* U3g: a first word longer than out is cut by n - never between the two
     * halves of a surrogate pair (U+1F600 here) */
    CHECK(uh_fit_words(L"ab\xD83D\xDE00" L"cd ef", 2 * 7, m_fixed, &w7, 0, out, 5) == 1, "surrogate: shortened");
    CHECK_W(out, L"ab\x2026", "surrogate: the pair is not split");
    CHECK(uh_fit_words(L"ab\xD83D\xDE00" L"cd ef", 2 * 7, m_fixed, &w7, 0, out, 6) == 1, "surrogate: room for it");
    CHECK_W(out, L"ab\xD83D\xDE00\x2026", "surrogate: the whole pair kept");
    /* double spaces: a text that fits stays as it is (wrap and fit agree) */
    CHECK(uh_fit_words(L"aaaa  bbbb", 6 * 7, m_fixed, &w7, 1, out, 200) == 0, "double space fits in two lines");
    /* tiny buffers: nothing is written past out[n - 1] (sentinels) */
    {
        wchar_t tiny[4];
        for (int n = 0; n <= 2; n++) {
            const wchar_t *texts[] = { L"aaa bbb ccc", L"bircokuzunkelime", L"a" };
            for (int k = 0; k < 3; k++) {
                int r;
                tiny[0] = tiny[1] = tiny[2] = tiny[3] = L'#';
                r = uh_fit_words(texts[k], 100 * 7, m_fixed, &w7, 2, tiny, n);
                CHECK(tiny[n] == L'#' && tiny[3] == L'#', "n=%d text %d: nothing past the buffer", n, k);
                if (n == 0) CHECK(r == 0 && tiny[0] == L'#', "n=0 text %d: untouched", k);
                if (n >= 1) {
                    int z = 0;
                    for (int i = 0; i < n; i++) if (!tiny[i]) z = 1;
                    CHECK(z, "n=%d text %d: terminated inside the buffer", n, k);
                }
            }
        }
        tiny[0] = tiny[1] = tiny[2] = tiny[3] = L'#';
        CHECK(uh_fit_words(L"aaa bbb", 100 * 7, m_fixed, &w7, 2, tiny, 1) == 1 && tiny[0] == 0 && tiny[1] == L'#',
              "n=1: empty, out[1] untouched");
        tiny[0] = tiny[1] = tiny[2] = tiny[3] = L'#';
        CHECK(uh_fit_words(L"aaa bbb", 100 * 7, m_fixed, &w7, 2, tiny, 2) == 1 && tiny[0] == 0x2026 &&
              tiny[1] == 0 && tiny[2] == L'#', "n=2: the ellipsis alone");
        tiny[0] = tiny[1] = tiny[2] = tiny[3] = L'#';
        CHECK(uh_fit_words(L"a", 100 * 7, m_fixed, &w7, 2, tiny, 2) == 0 && tiny[0] == L'a' && tiny[1] == 0,
              "n=2: one character fits");
    }
}

/* U3f: a notice's text in its column at 100 / 125 / 150 / 200 % (decision
 * 16.26). The font scales with the window: a text measures m_prop * scale,
 * rounded up (GDI's widths are whole device px). */
static float g_m_scale = 1.0f;

static int m_scaled(void *ctx, const wchar_t *s, int len) {
    float w = (float)m_prop(ctx, s, len) * g_m_scale;
    int i = (int)w;
    return (float)i < w ? i + 1 : i;
}

static void notice_case(const wchar_t *t, int x, int w, int want_lines, int want_cut) {
    static const float scales[] = { 1.0f, 1.25f, 1.5f, 2.0f };
    for (int k = 0; k < 4; k++) {
        wchar_t out[UH_TEXT], ln[3][200];
        int brk = -1, n, maxw, cut, len;
        int b2[2];
        g_m_scale = scales[k];
        maxw = uh_notice_maxw(x, w, scales[k]);
        n = uh_notice_fit(t, maxw, m_scaled, NULL, out, UH_TEXT, &brk);
        len = (int)wcslen(out);
        cut = wcscmp(out, t) != 0;
        CHECK(n == want_lines, "notice %s at %.2f: %d lines, want %d", esc(t), scales[k], n, want_lines);
        CHECK(cut == want_cut, "notice %s at %.2f: shortened %d, want %d (%s)", esc(t), scales[k], cut, want_cut,
              esc(out));
        CHECK(n == 1 ? brk == 0 : brk > 0 && brk < len && out[brk] == L' ', "notice %s at %.2f: break %d", esc(t),
              scales[k], brk);
        b2[0] = brk;
        lines_of(out, n, b2, ln);
        for (int l = 0; l < n; l++)
            CHECK(m_scaled(NULL, ln[l], (int)wcslen(ln[l])) <= maxw, "notice %s at %.2f: line %d is %d px over %d",
                  esc(t), scales[k], l, m_scaled(NULL, ln[l], (int)wcslen(ln[l])), maxw);
        if (cut) {
            /* ended at a word: a whole-word prefix of t, then "…" */
            CHECK(len > 1 && out[len - 1] == 0x2026 && !wcsncmp(out, t, (size_t)(len - 1)) &&
                  (t[len - 1] == L' ' || t[len - 1] == L',' || t[len - 1] == L';' || t[len - 1] == L':'),
                  "notice %s at %.2f: cut at a word (%s)", esc(t), scales[k], esc(out));
        }
    }
    g_m_scale = 1.0f;
}

/* decision 16.29: the longest realistic SPAWN text (a five-digit Windows
 * error) fits home's sub-line (352 logical px, three lines) uncut at every
 * scale, with m_prop as the stand-in for the body font */
static void test_spawn_fit(void) {
    static const float scales[] = { 1.0f, 1.25f, 1.5f, 2.0f };
    static const wchar_t *const t =
        L"Motor işlemi başlatılamadı (Windows hatası 12345). Antivirüs TurkishDPI.exe'yi engellemiş olabilir.";
    for (int k = 0; k < 4; k++) {
        wchar_t out[UH_TEXT];
        int maxw, brk[2], n;
        g_m_scale = scales[k];
        maxw = (int)(352.0f * scales[k]);
        CHECK(uh_fit_words(t, maxw, m_scaled, NULL, 2, out, UH_TEXT) == 0 && !wcscmp(out, t),
              "spawn text at %.2f: shortened (%s)", scales[k], esc(out));
        n = uh_wrap(t, maxw, m_scaled, NULL, brk, 2);
        CHECK(n >= 2 && n <= 3, "spawn text at %.2f: %d lines", scales[k], n);
    }
    g_m_scale = 1.0f;
}

static void test_notice_fit(void) {
    int brk = 7, w7 = 7;
    wchar_t out[UH_TEXT];
    /* the column is measured in device px the way rc() rounds its edges:
     * 66..241 at 125 % is 83..301 = 218 px, 216 for the text */
    CHECK(uh_notice_maxw(66, 175, 1.25f) == 216, "maxw 125 %%: %d", uh_notice_maxw(66, 175, 1.25f));
    CHECK(uh_notice_maxw(66, 175, 1.0f) == 173, "maxw 100 %%: %d", uh_notice_maxw(66, 175, 1.0f));
    CHECK(uh_notice_maxw(66, 175, 1.5f) == 261, "maxw 150 %%: %d", uh_notice_maxw(66, 175, 1.5f));
    CHECK(uh_notice_maxw(66, 175, 2.0f) == 348, "maxw 200 %%: %d", uh_notice_maxw(66, 175, 2.0f));
    CHECK(uh_notice_maxw(10, 0, 1.0f) == 1, "maxw never below 1");
    /* exactly the width: one line; one px more: two */
    CHECK(uh_notice_fit(L"aaaa bbbb", 9 * 7, m_fixed, &w7, out, UH_TEXT, &brk) == 1 && brk == 0,
          "exact fit: one line");
    CHECK(uh_notice_fit(L"aaaa bbbb", 9 * 7 - 1, m_fixed, &w7, out, UH_TEXT, &brk) == 2 && brk == 4,
          "one px short: two lines at the space (%d)", brk);
    CHECK_W(out, L"aaaa bbbb", "two lines: the text unchanged");

    /* home: "Güncellemeler denetlenemedi" (m_prop 173) beside "Yeniden dene"
     * - the column 66..242 holds it on one line at every scale */
    notice_case(L"Güncellemeler denetlenemedi", 66, 176, 1, 0);
    /* a column 10 px too narrow: two lines at every scale, nothing cut */
    notice_case(L"Güncellemeler denetlenemedi", 66, 150, 2, 0);
    /* the longest update text (update.c) beside "Yeniden dene": two lines */
    notice_case(L"v12.10.11 açılamadı; sonraki açılışta denenecek", 66, 176, 2, 0);
    /* the rival notice without an action (column 66..364) */
    notice_case(L"Cloudflare WARP çalışıyor; birini kapatın.", 66, 298, 1, 0);
    /* more than two lines' worth: ends at a word with "…" */
    notice_case(L"Bu çok uzun bir bildirim metnidir ve iki satıra hiçbir ölçekte sığmaz, bu yüzden kısaltılır.", 66,
                150, 2, 1);
    /* NULL and tiny buffers */
    CHECK(uh_notice_fit(NULL, 100, m_fixed, &w7, out, UH_TEXT, &brk) == 1 && out[0] == 0 && brk == 0, "NULL");
    brk = 5;
    CHECK(uh_notice_fit(L"aaa", 100, m_fixed, &w7, out, 0, &brk) == 1 && brk == 0, "n = 0");
}

/* L2: the first-run offer waits for a state that verified something */
static void test_firstrun_offer(void) {
    CHECK(uh_firstrun_offer(1, 0, 0, UH_ST_ACTIVE, 0, 0) == 1, "offer: first scan, active, verified, autostart off");
    CHECK(uh_firstrun_offer(1, 0, 0, UH_ST_ACTIVE, 1, 0) == 0, "offer: not while unverified");
    CHECK(uh_firstrun_offer(0, 0, 0, UH_ST_ACTIVE, 0, 0) == 0, "offer: no first scan this session");
    CHECK(uh_firstrun_offer(1, 1, 0, UH_ST_ACTIVE, 0, 0) == 0, "offer: dismissed");
    CHECK(uh_firstrun_offer(1, 0, 1, UH_ST_ACTIVE, 0, 0) == 0, "offer: answered once (ini)");
    CHECK(uh_firstrun_offer(1, 0, 0, UH_ST_ACTIVE, 0, 1) == 0, "offer: autostart on");
    CHECK(uh_firstrun_offer(1, 0, 0, UH_ST_ACTIVE, 0, -1) == 0, "offer: autostart unknown");
    {
        static const int other[] = { UH_ST_STARTING, UH_ST_SCANNING, UH_ST_PARTIAL, UH_ST_STANDBY, UH_ST_PAUSED,
                                     UH_ST_OFFLINE, UH_ST_ERROR, UH_ST_MANAGED };
        for (size_t k = 0; k < sizeof(other) / sizeof(other[0]); k++)
            CHECK(uh_firstrun_offer(1, 0, 0, other[k], 0, 0) == 0, "offer: state %d", other[k]);
    }
    /* the sequence: a first scan ends unverified (no offer), a later check
     * verifies (the offer appears) */
    CHECK(!uh_firstrun_offer(1, 0, 0, UH_ST_ACTIVE, 1, 0) && uh_firstrun_offer(1, 0, 0, UH_ST_ACTIVE, 0, 0),
          "offer: after unverified, once verified");
}

int main(void) {
    test_firstrun_offer();
    test_rows();
    test_gaps();
    test_limits();
    test_ellipsis();
    test_wrap();
    test_priority();
    test_fit();
    test_notice_fit();
    test_spawn_fit();
    printf("uihome_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
