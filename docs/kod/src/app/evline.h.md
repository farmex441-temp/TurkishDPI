# `src/app/evline.h`

**Özet:** Günlükteki "EV" satırlarını (ayarlama için yapılandırılmış iz kayıtları) kuran saf biçimlendiricinin bildirimi.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (Win32 yok)
- **Başlık/eş dosya:** `evline.c`; satır biçiminin kendisi `app.h`'te belgelenir

## Ne yapar
- Garanti: satır yalnızca yazdırılabilir ASCII'dir, `EV ` ile başlar, tek boşlukla ayrılmış `anahtar=değer` çiftlerinden oluşur, en çok `EV_MAX` = 200 karakterdir ve her zaman sonlandırılır.
- Anahtar karakterleri `[a-z0-9_]` (diğerleri `_`; boş anahtar `_`), değer karakterleri `[A-Za-z0-9_.,:/+-]` (diğerleri `_`; boş değer `-`). Anahtar `EV_KEY_MAX` = 12, değer `EV_VAL_MAX` = 64 karaktere kesilir. Sığmayan çift atılır ve satırın sonuna ` cut=1` eklenir.
- API: `ev_begin`, `ev_str`, `ev_int`, `ev_ints` (en çok 16 tamsayı, virgülle), `ev_frac` (`a/b`), `ev_end`. Tür: `ev_line_t`.

## Bağlantılar
- **Kullandıkları:** `<stddef.h>`.
- **Kullananlar:** `app.c`, `m1.c`, `evline.c`, `tests/evline_test.c`.
- **Testleri:** `tests/evline_test.c` (`evline_test`).

## Dikkat
Satırlar isim, adres, ağ kimliği ya da sertifika verisi taşımaz (`app.h` kuralı); yeni bir alan eklerken bu gizlilik kuralı korunmalıdır.
