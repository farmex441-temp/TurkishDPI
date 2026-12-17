# `src/app/statsline.h`

**Özet:** Motorun `STATS` satırının ayrıştırıcısının arayüzü: `stats_line_parse` ve `STATS_FIELDS`.

- **Katman:** uygulama (saf)
- **Saf mı:** evet (Win32 yok)
- **Başlık/eş dosya:** `statsline.c`

## Ne yapar
- Motor (`src/engine/engine.c`) `STATS packets=N https=N http=N excluded=N dns=N maxpay=N ...` satırını yazar; uygulama ilk beş sayacı gösterir.
- `stats_line_parse(s, v)`: `s` "STATS " sonrası metindir. Tam olarak `packets=N https=N http=N excluded=N dns=N` kabul edilir; her N en az bir ondalık rakam ve en çok 4294967295, alanlar tam bir boşlukla ayrılır; `dns=N`'den sonra metin sonu ya da boşluk gelmeli, sonra herhangi bir şey olabilir (motorun ek sayaçları). Başarıda `v[0..4]` doldurulur ve 1 döner; aksi halde 0 döner ve `v` değişmez.
- `sscanf` çağrısının yerini alır; böylece scanf ailesi exe'ye bağlanmaz.

## Bağlantılar
- **Kullandıkları:** hiçbiri.
- **Kullananlar:** `src/app/engine_proc.c`.
- **Testleri:** `tests/statsline_test.c`; `tests/engproc_test.c` da `statsline.c`'yi bağlar.

## Dikkat
Özel bir tuzak yok.
