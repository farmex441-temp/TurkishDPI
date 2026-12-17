# `src/app/evline.c`

**Özet:** "EV" günlük satırlarının biçimlendiricisi: anahtar/değerleri temizleyerek ekler, uzunluk sınırını aşan çiftleri atıp sonuna ` cut=1` koyar.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet
- **Başlık/eş dosya:** `evline.h`

## Ne yapar
- `ev_begin`: tamponu `EV` ile başlatır ve `type=<tür>` çiftini ekler.
- `ev_str`: çifti önce ayrı bir geçici tamponda temizler (`key_ok`/`val_ok` dışındaki karakterler `_`, boş değer `-`), sonra yalnızca ` cut=1` payı da kalacak biçimde sığıyorsa ekler; sığmıyorsa `cut` bayrağını kurar ve sonraki çiftlerin hepsini atar.
- `ev_int`, `ev_ints` (toplam uzunluk `EV_VAL_MAX`'ı aşarsa kalan sayılar bırakılır), `ev_frac`: `ev_str` üzerinden çalışır.
- `ev_end`: `cut` kurulmuşsa ` cut=1` ekler (bir kez) ve satırı döndürür.

## Bağlantılar
- **Kullandıkları:** `evline.h`, `<stdio.h>`, `<string.h>`.
- **Kullananlar:** `app.c` (EV satırlarını üretir), `m1.c` (`type=dohm`).
- **Testleri:** `tests/evline_test.c` (düşmanca girdilerle; `evline_test|tests/evline_test.c src/app/evline.c|-Isrc/app`).

## Dikkat
`ev_begin` `memcpy(e->buf, "EV", 3)` ile başlar (NUL dahil); `ev_line_t` her kullanımdan önce `ev_begin` ile başlatılmalıdır.
