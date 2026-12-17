# `src/app/update.c`

**Özet:** Otomatik güncellemenin Win32 tarafı: GitHub'ı zamanlanmış denetleyen güncelleme iş parçacığı, indirilen sürümün hazırlanması (stage), kurulumun denetleyici iş parçacığında yapılması, yeni sürüme devir ve başarısızlıkta geri alma.

- **Katman:** uygulama
- **Saf mı:** hayır (Win32, iş parçacığı, ini, günlük)
- **Başlık/eş dosya:** bildirimleri `app_int.h`'de; kararlar `updplan.c`, dosya işleri `system.c`, devir `handover.c`

## Ne yapar
Dosya başlığındaki iki kip:
- **Otomatik** (`g_auto_update`, varsayılan): 6 saatte bir (sapma ve hata sonrası geri çekilmeyle) kontrol, indirme, doğrulama ve `g_stage_dir` altında hazırlama; kurulum bir sonraki açılışta motor başlamadan önce, ekran kilitli kalınca ya da "Şimdi kur" ile.
- **Tek tık** (kapalı): aynı kontrol, ana ekranda "Güncelle" bandı; tıklayınca indir + doğrula + hazırla, sonra kur.

Akış:
1. `update_thread`: açılıştan 20 sn sonra eski dosya artıklarını temizler (`sys_update_cleanup_in`), önceki çalıştırmadan hazırlanmış sürüm varsa gösterir, koruma karar verene kadar en çok 10 dk bekler (`wait_protection_decided`; kontrol motoru geciktirmez), sonra `updplan_next_check` ile zamanlar. İstek bitleri `REQ_CHECK`, `REQ_DOWNLOAD`, `REQ_SETTING`.
2. `check_and_stage(user, install_after)`: `sys_check_update` -> sonuca göre `fails_note` (`updplan_fails_after`), hazırlanmış sürümün tutulup tutulmayacağı (`updplan_keep_staged`), önceki hatalı etiket (`updplan_failed_cleared`, `updplan_tag_allowed`), tek tık kipinde teklif, değilse `sys_update_stage`.
3. `consider_install` (hazırlanmış güncelleme varken 15 sn'de bir): `updplan_facts_t` doldurur (`SHQueryUserNotificationState`, `GetLastInputInfo`, ön plan penceresi sınıfı Progman/WorkerW/Shell_TrayWnd) ve `updplan_moment` `UPDPLAN_INSTALL` derse denetleyiciye `CMD_UPDATE` yollar (`post_cmd_if_idle`).
4. `install_now` (denetleyici iş parçacığı): motoru durdurur, `sys_update_install_staged` ile dosyaları (günlüklü işlemle) değiştirir, `hand_over` ile yeni exe'yi `--updated-from` ile başlatır ve onayını `HANDOVER_WAIT_MS` (90 sn) bekler.
5. Onaylandı: işlem işlenir (`sys_update_commit`), hazırlama silinir, eski süreç çıkar. Onaylanmadı ya da çıktı: yeni süreç öldürülür, eski dosyalar geri konur (`sys_update_rollback`), etikete "strike" yazılır (`UpdateFailedTag/Count/Kind`), tepsi simgesi ve koruma geri gelir. Geri alınamazsa `broken()` son çare olarak doğrulanmış hazırlanmış exe'yi dener; o da olmazsa `UPD_DONE_BROKEN` ile kullanıcıya düz metin söylenir (tarayıcı açılmaz).

## Önemli işlevler ve veriler
- `update_init`, `update_start_thread`, `update_shutdown(wait_ms)`: yaşam döngüsü.
- `update_check_request(how)`, `update_setting_changed()`: arayüzden gelen istekler.
- `update_command(arg)`: denetleyici `CMD_UPDATE` işleyicisi (`UPD_CMD_USER`, `UPD_CMD_AUTO`, `UPD_CMD_STAGED`). Hazırlanmış sürüm yoksa tek tık kipinde önce indirme isteği verir.
- `update_repair_at_start()`: yarım kalmış kurulum işlemini onarır (`sys_update_repair`); `update_at_start(quiet)`: hazırlanmış güncellemeyi motor başlamadan kurar.
- `update_started_by_handover(from, confirmed)`: yeni sürümün kendi tarafı; `g_ui.updated_from`'ı doldurur.
- `app_update_done(how, show)`: UI iş parçacığında `WM_UPDATE_DONE`: `UPD_DONE_EXIT` çıkış, `UPD_DONE_RESTORE` geri yükleme, `UPD_DONE_BROKEN` hata kutusu ve çıkış kodu 1.
- Durum değişkenleri: `g_staged_tick`, `g_fails`, `g_next_start_only` (bu çalıştırmada vazgeçildi: bir dosya kullanımdaydı ya da yeni sürüm bir kez yavaş kaldı; sonraki açılış ya da tıklama kurar).

## Bağlantılar
- **Kullandıkları:** `app_int.h`, `system.h` (`sys_check_update`, `sys_update_*`), `version.h`, `updplan.h`, `handover.h`; dolaylı olarak `updpkg.c`.
- **Kullananlar:** `src/app/app.c` (`update_command`, `update_repair_at_start`, `update_at_start` çağrılır; açılışta `updplan_repair_at_start` kararına bağlı), UI iş parçacığı `app_update_done` için.
- **Testleri:** doğrudan birim testi yok (Win32 ve gerçek süreç gerektirir). Karar mantığı `tests/updplan_test.c`, kurulum yarısı `tests/upd_swap_test.c`, `tests/upd_stage_test.c`, `tests/pfcopy_test.c` ile; uçtan uca `tools/e2e_update.ps1` (elle, yükseltilmiş).

## Dikkat
- Kilit kuralı: `g_lock` altında yalnızca `g_ui` alanları yazılır; indirme ve dosya işleri kilit dışındadır.
- Devir sırasında tek örnek mutex'i hiç bırakılmaz; çocuk süreç miras alır (`--instance-mutex`), arada başka örnek başlayamaz. `engine_spawn_lock` ile çocuk dışında kalıtılabilir başka tutamaç kalmaz.
- Otomatik kurulum oyunu/sunumu/tam ekran uygulamayı kesmemelidir: yalnızca açılışta, ekran kilitli kalınca ya da bir haftalık gecikme + bir saatlik girdisizlik + masaüstü ön planda ise kurar (`updplan.h`).
- Başarısız etiket belleği ve strike sayısı ini'de tutulur; yeni sürüm hafızayı siler, tıklama yeniden dener.
- `CLAUDE.md`'deki "One-click update (2.0.1)" anlatımı (`update_install`, `sys_update_install`, `upd_fetch`) bu dosyadaki hazırlama + günlüklü işlem + devir modeliyle uyuşmaz; kod bu sayfada anlatılandır (`CLAUDE.md` eski kalmış görünüyor).
