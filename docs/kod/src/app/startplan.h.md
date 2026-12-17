# `src/app/startplan.h`

**Özet:** Denetleyicinin başlatma kararlarının saf arayüzü: hızlı başlangıç, doğrulama sonucu, kesintiye uğrayan başlangıcın bitirilmesi, ön ayar yerleşme kuralı ve komut satırının ne anlama geldiği.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (Win32 yok; `app.c` girdileri toplar ve davranır)
- **Başlık/eş dosya:** `startplan.c`

## Ne yapar
- `startplan_decide` (`startplan_in_t` → `startplan_t`): tanınan ağda tam taramaya gerek var mı. Hızlı başlangıç yalnızca otomatik kipte, `--selftest` değilken, başarıyla kaydedilmiş bir ön ayar ve birden fazla tarihçeli ön ayar ve ağın kendi saklı DNS seçimi varken yapılır. Hibrit DNS açık ve engel adresleri bayatsa önce yeniden öğrenme (`relearn`) istenir.
- `startplan_verdict` (`verify_t`): tek doğrulama turunun sonucu: `VERIFY_OK`, `VERIFY_PRESET_FAILED`, `VERIFY_LINK_SUSPECT`.
- `startplan_dns_restart`: hızlı başlangıçtan sonra ertelenmiş DNS ölçümünün motoru yeniden başlatması gerekir mi; yalnızca seçim gerçekten değişmişse.
- `startplan_ctl_reuse`: son kontrol sitesi sonucunun yeniden kullanımı (aynı motor, taze, saat taşmasına dayanıklı).
- `startplan_next_ticket`: komut kuyruğu bileti; 0 "düşürüldü" anlamına geldiği için atlanır.
- `startplan_finish` (`finish_t`): kesintiye uğrayan başlangıcı nasıl bitirir: tam tarama, hızlı başlangıç (yalnızca otomatik kip) ya da aynı ön ayarın yeniden başlatılması.
- `startplan_restart_kept`, `startplan_settle` (`settle_t`): bir ön ayarın kontrolünün ne duyurabileceği tek kural: duyur, bağlantıyı denetle, çevrimdışı, ya da tam taramaya dön. Kısmi sonuç için kurallar başlık yorumunda tablo halinde.
- `startplan_args` (`startargs_t`): `TurkishDPI.exe`'nin komut satırı. Geçerli biçimler: yok, `--tray`, `--engine ...`, `--help`/`-h`/`/?`, `--ui-preview ...`, `--selftest` (yalnız), ve devir seçenekleri (`--start-paused`, `--start-paused-for [N]`, `--updated-from X.Y.Z`, `--ready-event 0x<H>`, `--instance-mutex 0x<H>`). Tanınmayan seçenek, ayrıştırılamayan değer ya da yanlış yerdeki seçenek `STARTARGS_REFUSE`: uygulama hiç başlamaz (pencere, motor, veri klasörü, mesaj kutusu yok).

## Bağlantılar
- **Kullandıkları:** hiçbiri.
- **Kullananlar:** `src/app/app.c` (`main` ve denetleyici).
- **Testleri:** `tests/startplan_test.c`.

## Dikkat
`STARTPLAN_PAUSE_MAX_MIN` (1440) `HANDOVER_PAUSE_MAX_MIN` ile aynı olmalıdır; başlığa göre `app.c` bunu denetler (bu sayfada doğrulanmadı).
