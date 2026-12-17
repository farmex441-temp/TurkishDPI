# `src/app/statsline.c`

**Özet:** `STATS` satırı ayrıştırıcısı: beş sabit anahtarı sırayla, katı biçimde okur.

- **Katman:** uygulama (saf)
- **Saf mı:** evet
- **Başlık/eş dosya:** `statsline.h`

## Ne yapar
- `stats_line_parse` `packets=`, `https=`, `http=`, `excluded=`, `dns=` anahtarlarını bu sırayla, ilk alandan sonra tam bir boşlukla ayrılmış olarak arar; her sayıyı 64 bit birikimle okur ve 32 bit sınırını aşarsa reddeder; rakamsız alanı reddeder.
- Son alandan sonra metin bitmeli ya da bir boşluk gelmeli; sonrası yok sayılır.
- Sonuçlar önce yerel `out`'a yazılır, yalnızca tam başarıda `v`'ye kopyalanır (başarısızlıkta çağıranın dizisi değişmez).

## Bağlantılar
- **Kullandıkları:** `statsline.h`, `<string.h>`.
- **Kullananlar:** `src/app/engine_proc.c`.
- **Testleri:** `tests/statsline_test.c` (`statsline_test|tests/statsline_test.c src/app/statsline.c`), ayrıca `tests/engproc_test.c`.

## Dikkat
Özel bir tuzak yok.
