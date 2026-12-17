# `src/app/updpkg.h`

**Özet:** Güncelleme paketini okuyan saf C arayüzü: `SHA256SUMS.txt` araması, zip çıkarma (stored/deflate, CRC-32 denetimli), sürüm etiketi ayrıştırma ve PE dosya sürümü okuma.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 çağrısı yok, birim testi ve fuzz hedefi var)
- **Başlık/eş dosya:** `updpkg.c`

## Ne yapar
Paket zip'i SHA-256'sı `SHA256SUMS.txt` ile eşleştikten sonra açılır, ama ayrıştırıcı yine de düşmanca girdi gibi davranır: her ofset ve uzunluk sınır denetimlidir, bozuk dosya reddedilir.

## Önemli işlevler ve veriler
- `UPD_MAX_ENTRY` (32 MiB): pakette en büyük kabul edilen dosya.
- `upd_crc32(p, n)`: zip CRC-32.
- `upd_inflate(in, in_len, out, out_len)`: ham DEFLATE; yalnızca akış tam `out_len` baytta bitiyorsa 0.
- `upd_tag_parse(tag, &ver)`: katı "vMAJOR.MINOR.PATCH" (küçük `v`, üç sayısal bölüm, 1-5 hane, baştan sıfır yok, her biri <= 65535; "-rc1" gibi ön sürüm etiketleri reddedilir). `ver` = MAJOR<<48 | MINOR<<32 | PATCH<<16 (yapı numarası 0 olan Windows dosya sürümü). `upd_tag_ok(tag)`: URL yoluna konması güvenli etiket mi.
- `upd_sums_find(txt, n, name, digest)`: sha256sum biçimindeki "<64 hex>  <ad>" (ya da "*<ad>") satırını bulur.
- `upd_zip_extract(zip, n, name, &out, &out_len)`: son yol parçası `name` olan ve zip'in kökünde ya da tek klasör içinde duran girdiyi çıkarır. 1 + malloc'lu tampon (çağıran `free` eder), 0 girdi yok, -1 bozuk/belirsiz (iki eşleşme)/şifreli/başka sıkıştırma/çok büyük/CRC hatalı.
- `upd_pe_machine(p, n)`: PE `Machine` alanı (0x8664 x64, 0x14c x86), PE değilse 0.
- `upd_pe_file_version(p, n)`: VERSIONINFO kaynağından `VS_FIXEDFILEINFO` dosya sürümü; yoksa ya da bozuksa 0. Kaynak dizinini yürür; `0xFEEF04BD` imzasını taramaz (exe'nin kendi kodunda anlık değer olarak da geçer).

## Bağlantılar
- **Kullandıkları:** `<stddef.h>`, `<stdint.h>`.
- **Kullananlar:** `src/app/system.c`, `src/app/updpkg.c`, `src/app/updplan.c`, `tests/updpkg_test.c`, `tests/updplan_test.c`, `tests/fuzz/fuzz_updpkg.c`.
- **Testleri:** `tests/updpkg_test.c` (listede; vektörler `tests/updpkg_vectors.h`; elle: `updpkg_test pkg.zip name file`, `--pe-version exe X.Y.Z`), fuzz `tests/fuzz/fuzz_updpkg.c`.

## Dikkat
Dönen tampon sahipliği çağırana geçer (`upd_zip_extract`). Ayrıntı için `updpkg.c` sayfasına bakın.
