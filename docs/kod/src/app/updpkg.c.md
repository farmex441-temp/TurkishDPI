# `src/app/updpkg.c`

**Özet:** `updpkg.h`'nin gerçeklemesi: kendi yazılmış inflate, CRC-32, zip merkez dizini okuyucusu, sürüm etiketi ayrıştırıcı ve PE sürüm okuyucu.

- **Katman:** uygulama
- **Saf mı:** evet
- **Başlık/eş dosya:** `updpkg.h`

## Ne yapar
- **CRC-32:** tablo ilk çağrıda kurulur (`0xEDB88320`). Not: tablo `static` ve kilitsizdir; ilk çağrı iki iş parçacığından aynı anda yapılırsa yarış olabilir (kodda bir koruma yok).
- **Inflate:** Mark Adler'in "puff" çözücüsünün yapısını izler (kanonik Huffman, aynı geçerlilik kuralları), `longjmp` yerine açık sınır denetimleriyle yazılmıştır (`getbits`, `stored`, `decode`, `construct`, `codes`, `fixed`, `dynamic`). Çıktı tam `out_len` baytta bitmezse hata.
- **`upd_tag_parse`:** basamak biriktirici `unsigned long` hiçbir girdide 99999'u aşmaz, taşma yoktur.
- **`upd_sums_find`:** ad eşleşmesi tam olmalıdır.
- **`upd_zip_extract`:** bitiş merkez dizini kaydını son 22 bayt + en çok 64 KB yorum içinde arar (yorum uzunluğu dosya sonuna tam oturmalı), çok diskli zip'i reddeder, merkez dizin içindeki her girdinin uzunlukları denetlenir. `name_matches` yalnızca kökteki ya da bir klasördeki girdiyi kabul eder (`..` ve boş klasör adı reddedilir). İki aday ya da şifreli (bit 0) girdi -1. Yalnızca yöntem 0 (stored) ve 8 (deflate) kabul edilir; boyutlar `UPD_MAX_ENTRY`'yi aşamaz; yerel başlık imzası ve veri aralığı merkez dizinden önce bitmelidir; en son CRC doğrulanır.
- **PE okuyucular:** `upd_pe_machine`, `upd_pe_file_version` bölüm tablosu ve kaynak dizini (RT_VERSION, ilk ad, ilk dil) üzerinde RVA -> dosya ofseti çevirerek ilerler (`rva_to_off`, `res_entry`).

## Önemli işlevler ve veriler
- Dışa açık olanlar `updpkg.h`'dekilerdir. İçeride `rd16`/`rd32` küçük-endian okuyucular, `huff_t` Huffman tablosu, `inf_t` çözücü durumudur.

## Bağlantılar
- **Kullandıkları:** `<stdlib.h>`, `<string.h>`, `updpkg.h`.
- **Kullananlar:** `src/app/system.c` (indirilen paketin açılması ve PE sürüm denetimi), `tests/upd_swap_test.c`, `tests/upd_stage_test.c`, `tests/pfcopy_test.c` (hepsiyle birlikte derlenir).
- **Testleri:** `tests/updpkg_test.c` (Python `zlib` ile üretilmiş vektörler), `tests/updplan_test.c`, fuzz `tests/fuzz/fuzz_updpkg.c`.

## Dikkat
- CI `release` işi çıkan exe'lerin sürümünü bu ayrıştırıcıyla denetler (`updpkg_test --pe-version`).
- Zip yalnızca SHA-256 eşleştikten sonra açılmalıdır; ayrıştırıcı bunu kendisi denetlemez.
- Windows PowerShell 5.1'in `Compress-Archive` çıktısı ters eğik çizgili adlar yazar; böyle zip'ler bu okuyucuda eşleşmez (CLAUDE.md).
