# `src/app/startplan.c`

**Özet:** `startplan.h` karar işlevlerinin uygulaması; komut satırı ayrıştırıcısı (`startplan_args`) ve hızlı başlangıç/yerleşme kuralları.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet
- **Başlık/eş dosya:** `startplan.h`

## Ne yapar
- `startplan_decide`: `out->why` her çıkışta kısa günlük kodu taşır: `manual_mode`, `selftest`, `no_learned_preset`, `still_learning`, `no_dns_choice`, `same_as_running`, `known_network`. Ağ değişimi sonrası çağrıldığında, çalışan şey zaten `best` ve saklı DNS ise aynısı yeniden başlatılmaz (`same_as_running`), `relearn` istenmedikçe.
- `startplan_verdict`, `startplan_dns_restart`, `startplan_ctl_reuse`, `startplan_next_ticket`, `startplan_finish`, `startplan_restart_kept`, `startplan_settle`: `startplan.h` yorumundaki tablolara göre.
- `startplan_args`: yardımcılar `sa_eq`, `sa_version` (X.Y.Z, 1..15 karakter), `sa_handle` (`0x` + 1..8 onaltılık, sıfır değil, 4'ün katı), `sa_minutes` (1..1440, en çok 4 rakam), `sa_opt` (`-` ya da `/` ile başlar). `--engine` ve `--ui-preview` yalnızca `argv[1]` ise sayılır; `--help` ve `--selftest` ilk seçenekse; sözcükler (seçenek olmayanlar) yok sayılır, çünkü oturum açma görevinin komutu tırnaksızdır ve bölünmüş gelebilir.

## Bağlantılar
- **Kullandıkları:** `startplan.h`.
- **Kullananlar:** `src/app/app.c`.
- **Testleri:** `tests/startplan_test.c` (`startplan_test|tests/startplan_test.c src/app/startplan.c`).

## Dikkat
`startplan_args` içinde `--start-paused-for`'dan sonraki sözcüğün seçenek olup olmadığı `argv[i+1][0] != '-'` ile bakılır, oysa seçenek tanımı (`sa_opt`) `/` ile başlayanı da seçenek sayar; yani `--start-paused-for /x` ifadesinde `/x` süre sanılıp reddedilir. Sonuç güvenli yöndedir (`STARTARGS_REFUSE`), ama başlık yorumuyla küçük bir tutarsızlıktır. Bu sayfa dosyanın tamamı okunarak yazılmadı: `startplan_verdict` ile `startplan_settle` arasındaki gövdeler okunmadı, onların açıklaması `startplan.h` yorumuna dayanır.
