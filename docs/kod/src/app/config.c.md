# `src/app/config.c`

**Özet:** `TurkishDPI.ini` içindeki `[TurkishDPI]` bölümünü okur/yazar ve hedef ile kontrol site listelerini (yerleşik hedefler, kullanıcının siteleri, kontrol siteleri) yönetir.

- **Katman:** uygulama
- **Saf mı:** hayır (`GetPrivateProfile*`, `g_ini`, günlük); saf kısımlar `ctlrules.c`'de
- **Başlık/eş dosya:** bildirimler `app_int.h`

## Ne yapar
- `config_load()`: `Auto`, `Preset`, `Dns`, `PaymentProtection`, `DnsHybrid`, `WatchdogMinutes` (1-240 aralığına kırpılır), `AutoUpdate`, `AutostartOffered` ayarlarını okur; global değişkenleri (`g_auto`, `g_preset`, `g_dns`, `g_payment_protect`, `g_dns_hybrid`, `g_watchdog_min`, `g_auto_update`) ve `g_ui` alanlarını doldurur; `Control=` listesini yükler (boşsa `www.google.com,www.microsoft.com`); sonra `targets_reload` çağırır.
- `config_save()`: yalnızca değişen (ya da ini'de henüz bulunmayan) anahtarları yazar (`ctl_changed_mask`); başarısız yazma bir sonraki sefer yeniden denenir.
- Hedefler iki türdür: **yerleşik** (`discord.com`, `www.roblox.com`, `www.wattpad.com`; ini'de `Targets=` ile adlanır; bir hazırın çalışıp çalışmadığını yalnızca bunlar belirler) ve **kullanıcı siteleri** (`Sites=` artı `Targets=` içindeki diğer adlar; gösterilir, ölçülür, karar vermez). Ayrım kuralı `ctl_split_targets`'ta.
- `load_hosts` (statik): listeyi `probe_normalize_host` ile normalleştirir; geçersiz, yinelenen ve sığmayan girdileri günlüğe yazarak atar.
- `targets_add(host)`: siteyi `Sites=`'a ekler (1: eklendi ya da zaten izleniyor, 0: yer yok/kaydedilemedi).
- `targets_remove(host, removed, cap)`: yalnızca kullanıcı sitesini siler (`TARGETS_RM_DONE/ABSENT/BUILTIN/FAILED`); önce `Targets=` (varsa), sonra `Sites=` yazılır.
- `config_autostart_offered()`: ilk çalıştırma "Windows ile başlasın mı?" teklifinin cevaplandığını `AutostartOffered=1` olarak kaydeder. Anahtar yoksa ve ini'de bir `[net_*]` bölümü varsa (3.0.0 öncesi kurulum) "teklif edilmiş" sayılır.
- `ini_int`, `ini_str`, `ini_set_str`: bölüm adı sabit `TurkishDPI`.

## Bağlantılar
- **Kullandıkları:** `ctlrules.h` (`ctl_split_targets`, `ctl_join_hosts`, `ctl_host_find`, `ctl_site_remove_kind`, `ctl_changed_mask`), `probe.h` (`probe_normalize_host`), `presets.h`, `app_int.h`.
- **Kullananlar:** `app.c` (`config_load`, `config_save`, `targets_add`, `targets_remove`), `smart.c`, diğer modüller `ini_*` ile.
- **Testleri:** dosyanın kendi testi yok; kural parçaları `tests/ctlrules_test.c` ile sınanır.

## Dikkat
- Listeler en çok `LIST_CAP` = 512 karakterdir; `ctl_join_hosts` sığmazsa 0 döner ve kısaltılmış liste **asla** kaydedilmez.
- Ini yalnızca site eklenince/silinince yazılır; `Targets=` olduğu gibi bırakılır (2.1.0 sürümü geri yüklenirse kendi listesini bulsun diye), yalnızca silinen site oradan da çıkarılır.
- `g_t_raw`, `g_sites_buf` vb. kilitsiz statiklerdir: yalnızca denetleyici iş parçacığı (ve başlangıç) çağırır.
