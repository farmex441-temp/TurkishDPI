# `tests/fuzz/fuzz_updpkg.c`

**Özet:** `src/app/updpkg.c` için fuzz hedefi: güncelleyicinin indirdiği her şeyi (etiket, `SHA256SUMS.txt`, zip, inflate, PE başlığı, CRC-32) düşmanca baytlarla çalıştırır ve sonuçların değişmezlerini denetler.

- **Katman:** fuzz
- **Saf mı:** evet (`updpkg.c` saf C; Win32 yok)
- **Başlık/eş dosya:** `fuzz_common.h` (`FUZZ_CHECK`), `updpkg.h`

## Ne yapar
`LLVMFuzzerTestOneInput` girdiyi `[mod][a][b] baytlar...` diye okar; `mod % 6` hangi işlevin deneneceğini seçer, `a` ve `b` küçük parametrelerdir (ad uzunluğu, duyurulan çıktı boyutu).

- **0 etiket:** `upd_tag_parse` ve `upd_tag_ok` aynı sonucu vermeli; başarılıysa paketlenmiş sürüm `vA.B.C` metnine geri çevrildiğinde etiketle birebir aynı olmalı (baştaki sıfır ve fazlalık yok), alt 16 bit sıfır.
- **1 SHA256SUMS:** `upd_sums_find` yalnızca 0/1 döner; bulunan özet metinde 64 onaltılık hane olarak geçmeli.
- **2 zip:** `upd_zip_extract` 1/0/-1 döner; çıkan girdi en çok `UPD_MAX_ENTRY` bayt, tamamen okunabilir ve ikinci çıkarma aynı baytları vermeli.
- **3 inflate:** `upd_inflate` yalnızca akış tam duyurulan boyutta bittiğinde başarılı olmalı; aynı akış bir bayt eksik ya da fazla boyutla başarılı olmamalı.
- **4 PE:** `upd_pe_machine` / `upd_pe_file_version` sıfırdan farklı dönüyorsa görüntü `MZ` ile başlamalı; kısaltılmış kopya başka bir sürüm vermemeli, görüntünün ötesi okunmamalı (ASan denetler).
- **5 CRC-32:** `upd_crc32`, bit bit yazılmış bir başvuru gerçeklemeyle (`crc_ref`) eşit olmalı.

Güncelleyici yalnızca SHA-256'sı tutan zip'i açar, ama ayrıştırıcı yine de düşmanca sayılır; bu yüzden girdi tam boyutlu tamponda verilir (`replay.c` böyle ayırır), aşan okuma ASan'a yakalanır.

## Önemli işlevler ve veriler
- `LLVMFuzzerTestOneInput()`: yukarıdaki altı modu çalıştırır; 3 bayttan kısa girdiyi atlar.
- `crc_ref()`: başvuru CRC-32 (polinom `0xEDB88320`).

## Bağlantılar
- **Kullandıkları:** `src/app/updpkg.c`, `fuzz_common.h`.
- **Kullananlar:** `tests/fuzz/targets.txt` satırı `fuzz_updpkg` (`linux`, `max_len` 65536, pay 100); `run-linux.sh`, `run-replay.sh`, `run-windows.ps1`.
- **Tohumlar:** `make_corpus.py` bölümü "fuzz_updpkg" (etiketler, sums, stored ve deflate zip, inflate akışları, PE'ler).
- **Testleri:** birim testi `tests/updpkg_test.c` (`build-tests.sh` listesinde).

## Dikkat
Özel bir tuzak yok. İşlevlerin ayrıntıları için `src/app/updpkg.c` sayfasına bakın.
