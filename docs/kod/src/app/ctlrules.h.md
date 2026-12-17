# `src/app/ctlrules.h`

**Özet:** Denetleyicinin saf karar kuralları için bildirimler ve sabitler: sağlık denetimi, gözcü (watchdog) zamanlaması, kısmi mod, ağ değişimi, duraklatma süreölçeri, motor çökmesi, hedef listeleri; ayrıntılı tasarım yorumları burada.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 yok, global yok; `<wchar.h>` dışında yalnızca kendi türleri)
- **Başlık/eş dosya:** `ctlrules.c`

## Ne yapar
Başlık, `app.c`'in toplayıp uyguladığı kararların sözleşmesini yorumlarla anlatır. Gruplar:
- **Sağlık / kısmi mod:** `ctl_health` (`CTL_HEALTH_OK/FAIL/FULL/STALE`), `ctl_watch_step` (`ctl_watch_t` durumu; `CTL_W_OK/FAIL/STALE/RECHECK/RECOVER/REPARTIAL`), `ctl_watch_reset`, `ctl_watch_net`, `ctl_watch_running`. Sabitler: `CTL_PARTIAL_STREAK` 3, `CTL_PARTIAL_MAX_S` 6 saat, `CTL_RECOVER_GRACE`/`CTL_RECOVER_HOLD` 6.
- **Doğrulanmış başarısızlık kaydı:** `ctl_record_confirmed_fail`.
- **Ağ değişimi sırasında başlangıç:** `ctl_net_class` (`CTL_NET_NONE/SAME/OTHER`), `ctl_scan_go` (`CTL_GO`, `CTL_YIELD_CMD`, `CTL_YIELD_NET`), `ctl_may_record`, `ctl_net_bounded`, `ctl_net_yields_reset`; `CTL_NET_YIELD_MAX` 2.
- **Gözcünün mutlak son tarihi (3.0.0 K4):** `ctl_wd_arm`, `ctl_wd_is_kept`, `ctl_wd_kept_shift`, `ctl_wd_arm_step`, `ctl_wd_next`, `ctl_wd_left`.
- **Gözcü aralığı ve bekleme modu:** `ctl_watch_interval_ms` (beklemede en çok 3 dk), `ctl_standby_backoff` (`CTL_SB_*`).
- **Dikkat denetimi (3.1.0 A4):** pencere gösterilince bir sonraki turu öne çeker; `ctl_attention` ve reddetme nedenleri `CTL_ATTN_*`, `ctl_wait_left`.
- **Karar durumu:** `ctl_idle_check` (`CTL_CHK_*`), `ctl_managed_mismatch`.
- **Tarama denemeleri:** `ctl_zero_trial`, `ctl_wd_link`, `ctl_trial_record`, `ctl_scan_stop_known`, `ctl_new_method`, `ctl_scan_prev`, `ctl_first_run`.
- **"Sağlayıcı yöntemi değiştirdi":** `ctl_method_changed`, `ctl_diag_one`, `ctl_diag_name_based`, `ctl_fail_mask`, `ctl_open_mask`, `ctl_diag_t`.
- **Motor çökmesi:** `ctl_crash_action` (`CTL_CRASH_*`). **Hızlı başlangıç:** `ctl_fast_slots`.
- **Hedef listeleri:** `ctl_split_targets` (`ctl_split_t`), `CTL_HOST_CAP` 128, `ctl_keep_rows`, `ctl_changed_mask`, `ctl_host_eq`, `ctl_host_find`, `ctl_site_remove_kind` (`CTL_RM_*`), `ctl_join_hosts`.
- **Zamanlı duraklatma (3.0.0):** `ctl_pause_t`, `ctl_pause_minutes_ok` (1-1440), `ctl_pause_cmd` (`CTL_PCMD_*`), `ctl_pause_due` (`CTL_PDUE_*`), `ctl_pause_wall`, `ctl_pause_wall_keep`, `ctl_pause_left_minutes`. Süre ölçer monoton saatle (`GetTickCount64`) tutulur; kalıcı değildir.

## Bağlantılar
- **Kullandıkları:** `<wchar.h>`; `ctlrules.c` ayrıca `diag.h`'ın `diag_t` değerlerini kullanır.
- **Kullananlar:** `app.c`, `config.c`, `ctlrules.c`, `tests/ctlrules_test.c`.
- **Testleri:** `tests/ctlrules_test.c` (`build-tests.sh` listesinde `ctlrules_test`).

## Dikkat
- Bu başlık davranışın asıl şartnamesidir: her işlevin yorumu giriş/çıkış anlamlarını yazar; değiştirirken `app.c`'deki çağıranlar ve test birlikte güncellenmelidir.
- `app.h` ile `CTL_HOST_CAP` = `UI_HOST_CAP` eşitliği ve `handover.h`'deki `HANDOVER_PAUSE_MAX_MIN` = `CTL_PAUSE_MAX_MINUTES` eşitliği `app.c` tarafından denetlenir.
