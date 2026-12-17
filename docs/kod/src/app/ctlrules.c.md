# `src/app/ctlrules.c`

**Özet:** `ctlrules.h`'te tanımlanan denetleyici kurallarının saf (Win32'siz, global'siz) uygulaması; kararlar burada alınır, `app.c` yalnızca girdileri toplayıp eylemi yapar.

- **Katman:** uygulama
- **Saf mı:** evet (birim testi var)
- **Başlık/eş dosya:** `ctlrules.h`

## Ne yapar
- **Sağlık:** `ctl_health` kısmi modda eşiği (`CTL_PARTIAL_STREAK << min(rescans, 4)`: 3, 6, 12, 24, 48 denetim) ve 6 saatlik üst sınırı uygular; kısmi modda "daha iyi değil" serisini sayar. `ctl_watch_step` bir gözcü turunu işler: kısmi moddan çıkış (`RECHECK` sonra `RECOVER`), tolerans (`grace`) ve tutma (`hold`) sayaçları, sessiz yeniden kısmi giriş (`REPARTIAL`).
- **Ağ değişimi:** `ctl_net_class`, `ctl_scan_go` (komut önce, sonra başka ağ; `CTL_NET_YIELD_MAX` yield'den sonra sınırlanır), `ctl_may_record` (öğrenme izni, doğrulanacak hedef var, ağ `OTHER` değil, sınırlı değil).
- **Gözcü zamanı:** mutlak son tarih (`ctl_wd_arm`, `ctl_wd_next`, `ctl_wd_arm_step`), aralık (`ctl_watch_interval_ms`: 1-240 dk, beklemede 3 dk'ya iner, `backoff` varsa inmez), `ctl_standby_backoff` bayrağı, `ctl_attention` (dikkat turu: ilk uyan reddetme nedeni sırasıyla `PAUSED, CONFLICT, NET, START, BUSY, MANAGED, STATE, NOTHING, UNARMED, STALE, FRESH, RECENT, SOON`, hepsi geçerse `ACCEPT`).
- **Tarama kararları:** `ctl_zero_trial`, `ctl_wd_link`, `ctl_trial_record`, `ctl_scan_stop_known` (başarı skoru yarının altındaysa erken durmaz), `ctl_new_method`, `ctl_first_run`, `ctl_method_changed` (tüm koşullar gerekir; teşhis `diag == 1` olmalı), `ctl_diag_one` (DNS zehirlenmesi yalnızca sahte yanıtla; TLS bloğunda RESET ya da kontrol sitesi TLS tamamlarken en az `CTL_DIAG_GAP_MS - CTL_DIAG_GAP_SLACK_MS` arayla iki zaman aşımı).
- **Çökme:** `ctl_crash_action`: 3'e kadar otomatik modda çalışan hazır yeniden başlatılır, daha fazlasında tam tarama (otomatik) ya da vazgeç (elle).
- **Hedefler:** `ctl_split_targets`, `ctl_keep_rows`, `ctl_join_hosts`, `ctl_host_eq` (ASCII büyük/küçük harf duyarsız), `ctl_site_remove_kind` (tam eşleşme; yerleşik hedef asla silinmez).
- **Duraklatma:** `ctl_pause_cmd`, `ctl_pause_due`, `ctl_pause_wall`, `ctl_pause_left_minutes` (yukarı yuvarlar, en az 1).

## Bağlantılar
- **Kullandıkları:** `ctlrules.h`, `diag.h` (yalnızca `diag_t`/`diag_https_t` değerleri), `<string.h>`, `<stddef.h>`.
- **Kullananlar:** `app.c` (denetleyici), `config.c` (hedef listeleri).
- **Testleri:** `tests/ctlrules_test.c` (`ctlrules_test|tests/ctlrules_test.c src/app/ctlrules.c|-Isrc/app`).

## Dikkat
- Saat geri alınmasına karşı hep güvenli taraf seçilir (örn. `ctl_attention`'da `now`'dan sonraki damga "az önce" sayılır; `ctl_wait_left` geri giden saatte tüm beklemeyi verir).
- Test, `ctlrules.c`'yi `diag.c` olmadan derler: `diag.h`'ten yalnızca sabit/numaralandırma kullanıldığı için bu yeterlidir.
