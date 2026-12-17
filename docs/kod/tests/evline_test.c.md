# `tests/evline_test.c`

**Özet:** "EV" olay satırı biçimleyicisini (`src/app/evline.c`) normal satırlarda tam metinle, düşmanca girdilerde ise bozulmaz özellikle sınayan test.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok)
- **Başlık/eş dosya:** `evline.h`

## Ne yapar
`well_formed()` özelliği her satır için denetler: yalnızca yazdırılabilir ASCII, `EV ` öneki, tek `=` içeren `anahtar=değer` çiftleri (anahtar `a-z 0-9 _`), en çok `EV_MAX` karakter, sonlandırılmış, boş çift veya sondaki boşluk yok, tırnak/ters bölü/`%`/sekme yok.

## Vaka grupları
- `test_exact`: `ev_begin`, `ev_int`, `ev_ints`, `ev_frac`, `ev_str` ile üretilen satırın tam metni (`EV type=trial m=3 r=1,0,1 ms=148,-1,139 sc=2/3 why=startup`).
- `test_bounds`: kontrol karakterleri, `=`, boşluk, tırnak, ASCII dışı baytlar, çok büyük değerler, çok sayıda çift, NULL; uzunluk sınırı.
- `test_random`: sabit tohumlu (`rng = 12345`) doğrusal eşleşik üreteçle rastgele girdiler; her sonuç `well_formed` olmalı.

## Derleme ve çalıştırma
Otomatik listede VAR: `tests/evline_test.c src/app/evline.c`, `-Isrc/app`. Windows başlığı kullanmadığı için sanitizer (ASan/UBSan) işinin `TEST_ONLY` listesinde de koşar. MSVC satırı dosyanın başında. Özel bağımsız değişken yok; hata sayısı 40'a kadar yazdırılır.

## Bağlantılar
- **Kullandıkları:** `src/app/evline.c`, `evline.h`.
- **Kullananlar:** yok.

## Dikkat
Özel bir tuzak yok.
