# `src/app/engine_proc.c`

**Özet:** Motor alt sürecini (`TurkishDPI.exe --engine ...`) yönetir: komut satırını hazır ayardan kurar, kilitli exe'nin doğrulanmış imgesini iş nesnesi (job) içinde başlatır, stdout'unu okur, zarifçe durdurur ve sürücü hatası için pencere metnini üretir.

- **Katman:** uygulama
- **Saf mı:** hayır (Win32 süreç/boru/iş nesnesi)
- **Başlık/eş dosya:** bildirimler `app_int.h`; hazır ayarlar `presets.h`; STATS ayrıştırma `statsline.h`

## Ne yapar
- `build_args`: `PRESETS[preset].args` içindeki `{DNS}` yer tutucusunu `--resolver`, `--resolver-port`, `--resolver6`, `--resolver6-port` ile (hibrit DNS açıksa `--dns-hybrid` ve öğrenilmiş `--dns-block-ip` değerleriyle) değiştirir; ödeme koruması kapalıysa `--no-payment-exclude` ekler. `tests/presets_test.c` bu genişletmenin bir kopyasını taşır: ikisi birlikte değiştirilmelidir.
- `engine_start(preset, dns)`: aynı argümanlarla zaten çalışan motor varsa dokunmaz. Değilse eskisini durdurur, iş nesnesini hazırlar (`job_ready`: `KILL_ON_JOB_CLOSE`, `DIE_ON_UNHANDLED_EXCEPTION`, kopma izni yok), kilitli exe'nin yolunu bulur (`self_exe_paths`, en çok 3 yol), iki borusunu (stdin/stdout) yaratır; yalnızca bu iki uç `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` ile kalıtılır, `CREATE_SUSPENDED` ile başlatır, başlatılan imgenin kilitli exe olduğunu hacim+dosya kimliğiyle doğrular (`image_is_self`), okuyucu iş parçacığını başlatıp sürece devam ettirir ve `Filter activated` için en çok 10 sn bekler (iptal olayı ve süreç çıkışı da beklenir).
- `spawn_in_job`: Windows 10+'da iş nesnesi içinde doğrudan oluşturur; olmazsa askıda oluşturup atar; uygulamanın kendi işi araya girerse kopma dener; yalnızca Windows 8 öncesinde iç içe iş yoksa motoru iş dışında çalıştırır (`SPAWN_OUTSIDE`) ve bu durumda `Engine: stdin watch active` onayı gerekir.
- `engine_reader`: stdout'u satır satır okur; `STATS ` satırlarını günlüğe yazmadan `g_ui.st_*` alanlarına işler (yalnızca en yeni motor nesli için), `Engine: stdin watch active`, `Filter activated`, `Error opening filter: N`, `Reset distance: blocker_hops=... server_hops=...` satırlarını yorumlar. Bir satırlık uzun çıktı bölünür, hiçbir şey atılmaz.
- `engine_stop` (`engine_stop_ex`): stdin'i kapatır (motor dosya sonunu görünce durur), `ENGINE_STOP_GRACE_MS` = 1000 ms bekler, sonra sonlandırır; okuyucuyu en çok 2 sn bekler.
- `engine_alive`, `engine_wait_handle` (çoğaltılmış tutacak), `engine_reset_distance`, `engine_set_cancel_event`, `engine_spawn_lock/unlock`.
- `windivert_error_text(e)`: `2`, `126`, `1920`, `5`, `577`, `654`, `1275`, `1753`, `193`, `1006`, `50` ve uygulamanın kendi `ENGINE_ERR_*` kodları için Türkçe pencere metni; bilinmeyen kodlar için kodu içeren genel metin.

## Bağlantılar
- **Kullandıkları:** `app_int.h`, `presets.h`, `statsline.h`; `g_job`, `g_self_exe`, `g_dir`, `g_lock`, `g_ui`; `block_ips_get` (`app.c`).
- **Kullananlar:** `app.c` (denetleyici), `selftest.c` ve güncelleme akışı (motoru durdurma).
- **Testleri:** birim testi yok (Win32 süreç kodu); `--selftest` ve yükseltilmiş uçtan uca denemelerle sınanır. `tests/presets_test.c` argüman genişletmesinin kopyasını sınar.

## Dikkat
- Motor oluşturulurken uygulama borusunu tutan başka bir `CreateProcess` olmamalı: kalıtılabilir pencere `engine_spawn_lock` ile korunur (bkz. `autostart.c`'deki `run_hidden`).
- Her başlatma yeni bir "nesil" (`g_engine_gen`) alır; geride kalmış bir okuyucu artık paylaşılan durumu değiştirmez.
- Bilinen dar pencere (kodda yazılı): motor askıda oluşturulduktan sonra, devam ettirilmeden önce uygulama ölürse askıdaki motor yeniden başlatmaya kadar kalabilir.
- `build_args` `block_ips_get` çağırdığı için yalnızca denetleyici iş parçacığında çalışmalıdır.
