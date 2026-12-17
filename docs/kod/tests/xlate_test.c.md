# `tests/xlate_test.c`

**Özet:** TLS kayıt bölmesinin (tlsrec) sıra numarası çevirisini (`tcpdpi_xlate_*`) bir bağlantının kapanışı, dört'lü yeniden kullanımı, SACK ve sağlama toplamı güncellemesi boyunca bağımsız bir modele karşı sınar.

- **Katman:** birim testi (motor çekirdeği üstünde)
- **Saf mı:** evet
- **Başlık/eş dosya:** `src/engine/core/tcpdpi.h`

## Vaka grupları
`main` önce `test_model`, sonra elle yazılmış FIN/RST/dolu tablo vakalarını, sonra diğerlerini koşar:
- `test_model`: çeviri tablosu, tablonun hash dizininden önceki doğrusal taramalı bir referans modeline (`ref_begin`, `ref_out`, `ref_in`, `ref_fin`, `ref_end`) karşı; aynı bulunan girdiler, aynı cevaplar, aynı tahliye kuralı (kapanmış bağlantılar boşalır, `TCPDPI_XLATE_TTL_MS`, `TCPDPI_XLATE_EVICT_MS`, yarı kapalı önce), `TCPDPI_XLATE_CAP` dolunca ret.
- FIN akışı: ilk FIN sonrası her şey kaydırılır, FIN'in ACK'ı geri çevrilir, iki FIN'den sonra `TCPDPI_XLATE_CLOSE_MS` sonra yuva geri alınır; RST ya da yeni SYN girdiyi temizler; ortadan silinen girdiden sonra diğerleri hâlâ bulunur.
- `test_csum`: artımlı sağlama toplamı tam yeniden hesaplamayla aynı (rastgele paketler).
- `test_map`: sıra/ACK eşlemeleri (eklenen baytların içindeki ACK, eklenme noktasına eşlenir).
- `test_sack`: SACK bloklarının çevirisi, yalnız eklenen baytları tutan blokların düşmesi, seçeneğin küçülüp NOP ile doldurulması.
- `test_lifetime`: girdi ömrü.

## Derleme ve çalıştırma
- Otomatik listede: `xlate_test|tests/xlate_test.c src/engine/core/tcpdpi.c|-Isrc/engine/core`.
- Ubuntu ASan/UBSan işinde de koşar. Çıktı "all passed" ya da hata sayısı.

## Bağlantılar
- **Kullandıkları:** `src/engine/core/tcpdpi.c`.
- **Testleri:** fuzz karşılığı `tests/fuzz/fuzz_xlate.c` (bu sayfa grubunun dışında); çekirdek testi `tests/core/test_tcpdpi.c`.

## Dikkat
`tcpdpi.c` Shroudly'den alınmış, TurkishDPI'nin `tcpdpi_xlate_fin` ve `fins`/`dead_at` eklemelerini taşır; bu test o eklemelerin asıl sınavıdır.
