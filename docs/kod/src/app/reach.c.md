# `src/app/reach.c`

**Özet:** `reach.h` kurallarının saf uygulaması: sınıflandırma, durum geçişleri, vade hesabı, puanlama ve `ur=` metninin yazılıp okunması.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (Win32 yok, saat yok, kayan nokta yok)
- **Başlık/eş dosya:** `reach.h`

## Ne yapar
- `sane` (iç): elle doldurulmuş ya da dosyadan okunmuş her durumu tutarlı yapar; zamanları `0..REACH_TIME_MAX`'a kırpar; geçersiz bir durum (örneğin `PENDING` olup `REACH_K_IP` olmayan, `OUT` olup `since`/`next` olmayan) varsayılana döner, yani hedef sayılır. `hw` en az `first`, `since` ve son yeniden denetim zamanı kadar olur.
- `reach_classify`, `reach_seen`, `reach_verdict`, `reach_due`, `reach_quiet`, `reach_delay`, `reach_counts`, `reach_score`: kurallar `reach.h`'de sırasıyla anlatılmıştır.
- `reach_format_list` ve `reach_parse_list`: `ur=` metni; yazarken yalnızca düz `[a-z0-9.-]` adları yazılır, okurken büyük/küçük harfe duyarsız eşleşir, sekizinci sayıdan sonraki alanlar yok sayılır.

## Önemli işlevler ve veriler
- `FIELDS` = 7: yazılan sayı alanı (sekizinci `hw` yalnızca okunur).
- `clamp_t`, `is_default`.

## Bağlantılar
- **Kullandıkları:** `reach.h`, `<string.h>`.
- **Kullananlar:** `src/app/app.c` (kararları uygular, metni ini'ye yazar).
- **Testleri:** `tests/reach_test.c` (`reach_test|tests/reach_test.c src/app/reach.c`).

## Dikkat
Bu sayfa `reach.c` dosyasının yalnızca ilk bölümünü (başlık, `sane`'in büyük kısmı) okuyarak ve `reach.h` sözleşmesine dayanarak yazıldı; geçiş ve biçimleme işlevlerinin gövdeleri satır satır okunmadı.
