# `src/app/autostart.c`

**Özet:** "Windows ile başlat": Program Files'taki korumalı kopyayı çalıştıran, XML ile tanımlı bir Görev Zamanlayıcı oturum açma görevini kaydeder, sorgular ve siler; `schtasks.exe`'yi gizli çalıştıran yardımcıları da içerir.

- **Katman:** uygulama
- **Saf mı:** hayır (Win32, `schtasks.exe`)
- **Başlık/eş dosya:** bildirimleri `app_int.h` (`run_hidden`, `autostart_query`, `autostart_migrate`) ve `app.h` (`autostart_enabled`, `autostart_set`)

## Ne yapar
- `run_hidden(exe, args)`: programı her zaman System32'den, gizli pencerede çalıştırır, en çok 15 sn bekler, çıkış kodunu döndürür. `bInheritHandles` bilerek FALSE'tur (motorun stdout borusunu tutup kapanmasını engellemek için).
- `run_hidden_output` (statik): aynısı, ama çıktıyı kendi borusuna toplar; yalnızca o borunun yazma ucunu handle listesiyle kalıtır (`engine_spawn_lock` altında). Zaman aşımında `STILL_ACTIVE` döner.
- `autostart_task_kind` (statik): `schtasks /Query /XML` çıktısını `sys_task_command_kind` ile çözüp görevin korumalı kopyayı mı, başka bir yeri mi çalıştırdığına bakar.
- `autostart_query()`: görev var mı diye sorar, önbelleği (`g_autostart_cache`) ve `g_ui.autostart` alanını günceller, `ui_refresh()` çağırır. Denetleyici iş parçacığında çalışır; arayüz yalnızca önbelleği okur.
- `autostart_register` (statik): `sys_install_copy` ile Program Files kopyasını hazırlar, `sys_autostart_plan` kararına göre görevi kaydeder (`AS_PLAN_REGISTER`, `..._REGISTER_EXISTING`, `..._KEEP`, `..._DELETE`), kullanıcı hesabını belirteç SID'inden (`LookupAccountSidW`, en çok 3 deneme) çözer, UTF-16 XML'i (BOM'lu) veri klasörüne yazar, **kapatır**, sonra `schtasks /Create /F /XML` çalıştırır ve dosyayı siler.
- `autostart_set(on)`: arayüzün/komutun girişi (`autostart_register(on, 0)`).
- `autostart_migrate()`: görev varsa her başlatmada yeniden kaydeder (kopya aynıysa ucuz).

## Önemli işlevler ve veriler
- Görev XML'i: oturum açma tetikleyicisi 10 sn gecikmeli, `RunLevel` `HighestAvailable`, pilde durdurma ve 72 saat sınırı kapalı, `ExecutionTimeLimit` `PT0S`, argüman `--tray`.
- Başarısız yeniden kayıtta eski görev silinir ve "Windows ile başlat kapatıldı" balonu çıkar: yazılabilir bir klasöre işaret eden yükseltilmiş görev bırakılmaz.

## Bağlantılar
- **Kullandıkları:** `system.h` (`sys_install_copy`, `sys_autostart_plan`, `sys_task_command_kind`), `app_int.h`, `schtasks.exe`.
- **Kullananlar:** `app.c` (`autostart_query_early`, `autostart_migrate`, `CMD_AUTOSTART` işleme; kaldırma sırasında `run_hidden` ile görevi siler).
- **Testleri:** birim testi yok; `tools/uia_e2e.ps1` yükseltilmiş uçtan uca denetimde açma/kapama ve görevi sınar.

## Dikkat
- XML dosyası `schtasks` çalışmadan önce kapatılmalıdır: `schtasks` dosyayı `FILE_SHARE_WRITE` olmadan açar; açık yazma handle'ı çıkış kodu 1 verir (v1.2.0 hatası).
- Hesap adı ortam değişkenlerinden değil belirteç SID'inden alınır (kullanıcı programları ortamı değiştirebilir).
- `autostart_query` ve kayıt işlemleri `schtasks` yüzünden saniyeler sürebilir: yalnızca denetleyici iş parçacığında çağrılır.
- CLAUDE.md'deki bilinen sorun bu dosyayla ilgilidir: Program Files kopyası kopyalanamazsa ve plan `AS_PLAN_DELETE` ise görev silinir.
