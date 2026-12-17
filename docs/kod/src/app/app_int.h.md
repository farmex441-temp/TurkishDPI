# `src/app/app_int.h`

**Özet:** Uygulamanın kendi modüllerinin (app.c, log.c, config.c, engine_proc.c, autostart.c, update.c, selftest.c) paylaştığı bildirimler; arayüz sözleşmesi olan `app.h` değildir.

- **Katman:** uygulama
- **Saf mı:** hayır (`windows.h`, `app.h` içerir)
- **Başlık/eş dosya:** `app.h` ile birlikte okunur; tanımlar ilgili `.c` dosyalarındadır

## Ne yapar
Modül başına bölümlere ayrılmış `extern` değişken ve işlev bildirimleridir.
- **app.c süreç durumu:** `g_dir`, `g_exe`, `g_self_exe`, `g_mutex`, `g_job`, `g_cmd_event`, `g_net_event`, `g_resume_event`, `g_quit_event`, `g_quitting`, `g_dns`, `g_running_preset`, `g_watchdog_min`, `g_dns_hybrid`.
- **Durum güncelleme:** `set_state`, `set_targets_ui`, `targets_ui_keep`, `notify`, `targets_score`, `targets_last_raw`, `stop_controller`, `app_controller_idle`, `post_cmd_if_idle`, `app_pause_minutes_left` vb.
- **log.c:** `g_log_lock`, `log_write`, `log_line`, `log_rotate`.
- **config.c:** `g_targets` (yerleşik kontrol hedefleri), `g_sites` (kullanıcının siteleri), `g_control`, `ini_int`, `ini_str`, `ini_set_str`, `config_load`, `config_save`, `config_autostart_offered`, `targets_add`, `targets_remove` ve `TARGETS_RM_*` kodları.
- **engine_proc.c:** `g_engine`, `g_running_args`, `g_engine_active`, `g_engine_err`, `engine_start`/`engine_stop`/`engine_alive`/`engine_wait_handle`, `engine_set_cancel_event`, `engine_spawn_lock`/`engine_spawn_unlock`, `ENGINE_START_*`, `ENGINE_ERR_*`, `windivert_error_text`.
- **autostart.c:** `run_hidden`, `autostart_query`, `autostart_migrate`.
- **update.c:** `update_thread`, `update_init`, `update_at_start`, `update_command`, `update_check_request`, `update_start_thread`, `update_shutdown`, `update_repair_at_start`, `update_setting_changed`, `update_started_by_handover`.
- **selftest.c:** `g_selftest`, `selftest_finish`.

## Önemli işlevler ve veriler
- `block_ips_get(out, known)`: bu ağın öğrenilmiş engel-sayfası adreslerini (en çok 8) verir. Yalnızca denetleyici iş parçacığından çağrılmalıdır (kilitsiz statikler; ini'den yeniden yükleyebilir). Probe iş parçacıkları kopya alır.
- `ENGINE_START_OK` = 1, `ENGINE_START_FAILED` = 0, `ENGINE_START_CANCELLED` = -1: -1 sıfırdan farklıdır, bu yüzden `== ENGINE_START_OK` ile sınanmalıdır.
- `ENGINE_ERR_JOB/IMAGE/SPAWN`: uygulamanın kendi motor başlatma hata kodları (bit 29, Windows kodlarıyla çakışmaz).
- `engine_spawn_lock()`: motorun boru uçları kalıtılabilirken başka bir `CreateProcess(bInheritHandles=TRUE)` yapılacaksa tutulmalıdır.

## Bağlantılar
- **Kullandıkları:** `app.h`.
- **Kullananlar:** `app.c`, `autostart.c`, `config.c`, `engine_proc.c`, `log.c`, `m1.c`, `selftest.c`, `update.c`.
- **Testleri:** yok (bildirim dosyası).

## Dikkat
- `g_lock` ile `g_log_lock` ayrıdır: dosya G/Ç'si arayüz kilidini bloke etmesin diye günlük kendi kilidini kullanır.
- `config.c` kuralı: `g_ntargets >= 1`, `g_ntargets <= PROBE_MAX_HOSTS - 2`, `g_ntargets + g_nsites <= PROBE_MAX_HOSTS`.
