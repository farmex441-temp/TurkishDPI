# `tests/startplan_test.c`

**Özet:** `src/app/startplan.c` içindeki denetleyicinin başlatma kararlarını (tam tarama mı hızlı başlatma mı), doğrulama kararını ve ertelenmiş DNS yeniden başlatmasını girdi kombinasyonlarının tamamı üzerinde sınar.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok, yönetici gerekmez)
- **Sınanan:** `src/app/startplan.c`, başlık `startplan.h`

## Ne sınar
Bağımsız yazılmış bir beklenti tablosuna (dosya başındaki şartname yorumu) karşı:
- `startplan_decide`: tam tarama, ilk uyan nedenle seçilir: `manual_mode`, `selftest`, `no_learned_preset`, `still_learning`, `no_dns_choice`, `same_as_running`; aksi halde `known_network` ile hızlı başlatma (`relearn` yalnızca hibrit DNS + bayat engel IP'si varsa).
- `startplan_verdict`: `VERIFY_OK`, `VERIFY_LINK_SUSPECT`, `VERIFY_PRESET_FAILED` kararı.
- `startplan_dns_restart`: ertelenen DNS yeniden başlatmasının gerekip gerekmediği.
- Kontrol sonucunun yeniden kullanımı (tick değerleri sınırlarda: 0, 9999/10000/10001, 32 bit sarma noktaları).

## Durum grupları
- `check_decide`: 10 iç içe döngüyle girdilerin her kombinasyonu (sınır değerleri dahil: aralık dışı `best`, `stored_dns`, `learned` -1..PRESETS); beklenti işlevin içinde bağımsız yeniden hesaplanır.
- Okunur adlı birkaç durum: `learned == 2` yeter, `learned == 1` keşfe gider.
- `verdict`: `n`, `s`, `cn`, `co` küçük aralıkları.
- `dns_restart`: `o`, `nw`, `run`, `fp` her kombinasyon.
- Kontrol sonucu yeniden kullanım: sınır tick değerleri.

## Derleme ve çalıştırma
- Otomatik listede (`.github/scripts/build-tests.sh`): `startplan_test|tests/startplan_test.c src/app/startplan.c|-Isrc/app|-`.
- MSVC satırı dosyanın ilk satırında: `/Isrc/app tests/startplan_test.c src/app/startplan.c`.
- Argüman almaz; hata olursa `FAIL ...` satırı yazar (ilk 20), sonuçta çıkış kodu hata sayısına bağlıdır.

## Dikkat
`PRESETS` 10 ve `DNSES` 6 testin kendi sabitleridir; gerçek `presets.h` boyutlarına bağlı değildir. Özel bir tuzak yok.
