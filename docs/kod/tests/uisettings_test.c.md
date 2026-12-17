# `tests/uisettings_test.c`

**Özet:** Ayarlar sayfasının satır modelini (otomatik başlatma, güncelleme, ödeme koruması), Sitelerim sayfasının geometri ve metinlerini, ikinci tıklama kuralını ve kaldırma onayı metinlerini (`src/app/uisettings.c`) sınar.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok; yönetici gerekmez)
- **Sınanan:** `src/app/uisettings.c` (+ `uidetails.c`, `uihome.c`); `uictl.h` ve `version.h` dahil edilir
- **Şartname:** `docs/design/V3-SPEC.md` bölüm 4, 10 ve karar 16.24

## Durum grupları
- `test_rows`: her anahtarın her durumu; sürüm dizisi hem gerçek `TURKISHDPI_VERSION_W` hem `12.10.11`, etiket `v2.0.2` ve `v12.10.11` ile (çok basamaklı sürümler).
- `test_geometry`: Ayarlar satırları gruplar arası ayırıcılarla birbirini izler (`US_Y_MYSITES + US_NAV_H == US_Y_PAY` gibi) ve denetim listesiyle (`uictl.h`) uyumludur.
- `test_mysites`: giriş ve boş-durum metinleri, satır metinleri; uzunluk sınırları (`MAXLEN`).
- `test_uninstall`: kaldırma onayının başlık, ana metin ve düğme metinleri.
- Her dizge bölüm 10 sınırlarına (`LIM_INTRO`, `LIM_LABEL` vb.) karşı denetlenir (`limits`).

## Derleme ve çalıştırma
- Otomatik listede: `uisettings_test|tests/uisettings_test.c src/app/uisettings.c src/app/uidetails.c src/app/uihome.c|-Isrc/app|-`.
- Dosya başındaki `gcc ... -o uisettings_test` / `cl /std:c17 /utf-8 ...` satırları; argüman almaz; sonda `uisettings_test: N checks, M failures`.

## Dikkat
`version.h`'ye bağlı olduğu için sürüm numarası değişince sürüme bağlı beklentiler kendiliğinden izler; sabit metin beklentileri elle güncellenir.
