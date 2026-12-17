# `src/app/app.h`

**Özet:** Denetleyici (controller) iş parçacığı ile arayüz (UI) arasındaki sözleşme: ortak `g_ui` durumu, komutlar, bilet (ticket) sistemi ve pencere iletileri.

- **Katman:** uygulama
- **Saf mı:** hayır (`windows.h` ve `probe.h`/`uisite.h` kullanır; yalnızca bildirim dosyası)
- **Başlık/eş dosya:** tanımlar `app.c` (denetleyici, durum, çıkış, `post_cmd`), `autostart.c`, `update.c`, `ui.c`, `smart.c` içindedir

## Ne yapar
- Pencere iletilerini tanımlar: `WM_TRAY`, `WM_STATUS`, `WM_UPDATE_DONE` (güncelleme sonrası, `UPD_DONE_*` ile), `WM_REPORT` (tanı raporu hazır) ve ikinci başlatmanın çalışan pencereyi öne getirmek için gönderdiği kayıtlı ileti `TURKISHDPI_SHOW_MSG`. Bu sonuncusu bilerek UIPI izin listesine eklenmez.
- `state_kind_t` durumlarını sayar (`ST_STARTING` ... `ST_ERROR`, sonradan eklenen `ST_MANAGED`; günlükteki sayılar bozulmasın diye sona eklenmiştir).
- Günlükteki "EV" satırlarının biçimini (trial, fast, watch, site, netkind, pause, dohm, reach, method türleri) uzun bir yorumda belgeler. Satırları `evline.c` üretir.
- Denetleyiciye giden komutları (`CMD_RESCAN`, `CMD_SELECT`, `CMD_PAUSE`, `CMD_PAUSE_FOR`, `CMD_TESTSITE`, `CMD_UPDATE`, `CMD_REPORT`, `CMD_SITE_CANCEL` vb.) ve argüman sabitlerini (`UPD_CHECK_*`, `UPD_CMD_*`, `UPD_UI_*`) tanımlar.
- `ui_state_t` yapısını tanımlar: pencerenin çizdiği her şey (durum metni, hedef satırları, sayaçlar, güncelleme bilgisi, bildirimler, kod olarak durum alanları `why`, `phase`, `site_code` vb.).
- Neden kodları: `why_t` (`WHY_*`), `PH_*` evreleri, `NOTE_*`, `REACH_UI_*`.

## Önemli işlevler ve veriler
- `g_ui`, `g_lock`: paylaşılan durum ve onu koruyan kritik bölüm. `g_ui` yalnızca `g_lock` altında okunur/yazılır.
- `post_cmd(cmd, arg)`, `post_site_test(host)`, `post_site_remove(host)`: komutu kuyruğa koyar, **bilet** döndürür (0 = düşürüldü). Biletler 1'den başlar, taşınca 0 değil 1'e döner. `g_ui.cmd_done` bileti `(int)(cmd_done - t) >= 0` ile karşılaştırılır.
- `app_report_take()`: `CMD_REPORT` sonrası üretilen metni (UTF-16, `HeapAlloc`) bir kez verir; çağıran `HeapFree` ile serbest bırakır.
- `autostart_enabled()` (1 var, 0 yok, -1 bilinmiyor), `autostart_set()`, `app_exit()`, `app_open_url()`, `app_open_file()`, `app_update_done()` vb. uygulama düzeyi işlevleri.
- `ui.c` bölümü: `ui_init`, `ui_show`, `ui_refresh`, `ui_set_unattended`, `ui_set_lazy`, `ui_window_in_use` ...
- `smart.c` bölümü: `smart_order`, `smart_record`, `smart_record_fast`, `smart_known`, `smart_network_peek`, `smart_rec` ... (ağ başına öğrenme).

## Bağlantılar
- **Kullandıkları:** `probe.h` (`PROBE_MAX_HOSTS`), `uisite.h`.
- **Kullananlar:** `app_int.h` (içerir), `app.c`, `ui.c` ve diğer arayüz/denetleyici dosyaları.
- **Testleri:** doğrudan testi yok (yalnızca bildirimler); arayüzü `--ui-preview` ile denenir.

## Dikkat
- `g_lock` altında süreç bekleme, dosya G/Ç veya mesaj kutusu yapılmaz (CLAUDE.md kuralı); `ui_refresh()` çoğu yazıdan sonra çağrılır.
- `g_ui.cmd_done` bilet kuralı: komutlar kuyruk sırasıyla işlenir; yarıda kesilen bir site testi bitene kadar `cmd_done` onun biletinin gerisinde kalır.
- Başlıktaki bazı yorumlar "3.0.0 work in progress, not wired to the UI yet" der (örn. `CMD_PAUSE_FOR`, `reach[]`); bu ifadeler eskimiş olabilir, kodda başka yerlerde bu alanlar kullanılıyor - doğrulanmadı.
