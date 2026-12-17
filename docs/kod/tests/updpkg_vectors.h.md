# `tests/updpkg_vectors.h`

**Özet:** `updpkg_test.c` için Python'un `zlib`/`zipfile` modülleriyle üretilmiş sabit bayt dizileri (ham DEFLATE akışları ve deflate'li bir zip).

- **Katman:** birim testi verisi (yalnızca başlık)
- **Saf mı:** evet (yalnız `static const unsigned char` dizileri)
- **Başlık/eş dosya:** `tests/updpkg_test.c` tarafından `#include` edilir

## Ne yapar
- Dosya başındaki yoruma göre `TEXT` verisinin ham DEFLATE akışlarını içerir: seviye 0 (saklı bloklar, `V_lvl0`), sabit Huffman (`V_fixed`, "hello hello hello world"), dinamik Huffman (`V_dyn`), yalnız Huffman (`V_huff`).
- `V_zip`: `TEXT` ve küçük bir `NOTICE` içeren deflate'li zip.
- `TEXT` ise `updpkg_test.c` içinde üretilir (24 baytlık bir cümle yirmi kez + 0..255 baytları).

## Bağlantılar
- **Kullananlar:** `tests/updpkg_test.c` (derleme satırında `-Itests`).
- **Testleri:** kendi başına test değildir.

## Dikkat
Elle düzenlenmez; değişecekse Python ile yeniden üretilip `updpkg_test.c`'deki CRC beklentileriyle birlikte güncellenmelidir.
