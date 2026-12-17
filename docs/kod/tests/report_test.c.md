# `tests/report_test.c`

**Özet:** `src/app/report.c` içindeki tanı raporu üreticisini ve anonimlik denetimini (`report_selfcheck`) sınayan birim testi.

- **Katman:** birim testi
- **Saf mı:** evet
- **Başlık/eş dosya:** `src/app/report.h`, `report.c`; ayrıca `netkind.h`, `diag.h`, `learn.h` türleri

## Ne yapar
Sabit tohumlu (time ve rand yok) bir üreteçle rastgele `report_in_t` girdileri kurar; `report_build` çıktısını sınırlar, altın metin ve kimlik sızıntısı açısından denetler.

## Test grupları
- `test_rescan_counts`: yeniden tarama sayımı; yalnızca bekçi, ağ değişimi ve kullanıcı taramaları sayılır, devam eden tarama iki kez sayılmaz.
- `test_selfcheck_cases`: `report_selfcheck` (NULL ve geçersiz baytlar hata; Türkçe harfler UTF-8 olarak kabul).
- `test_basic`: gerçekçi girdinin bölümleri.
- `test_golden`: `fill_realistic` girdisi için beklenen çıktı.
- `test_caps`: `REPORT_MAX` ve alan sınırları.
- `test_random`: çok sayıda rastgele girdi.
- `test_hostile_string`: tanımlayıcı dizeler her hizada çıktıda aranır; bulunmamalı.

## Derleme ve çalıştırma
- Otomatik listede: `report_test`; kaynaklar `tests/report_test.c src/app/report.c src/app/netkind.c src/app/diag.c`, `-Isrc/app`. Argüman yok; çıkış kodu hata varlığına bağlı.

## Dikkat
Bu sayfa dosyanın tamamı okunarak yazılmadı; başlık, işlev listesi ve `main` okundu.
