# `tests/updpkg_test.c`

**Özet:** Güncelleme paketi okuyucusunu (`src/app/updpkg.c`) sınar: CRC-32, inflate, `SHA256SUMS.txt` araması, zip çıkarma ve reddedilen zipler, etiket ve PE sürümü.

- **Katman:** birim testi (aynı zamanda CI'nin sürüm denetim aracı)
- **Saf mı:** evet (Win32 yok; saf C testi)
- **Başlık/eş dosya:** `tests/updpkg_vectors.h`, `src/app/updpkg.h`

## Ne yapar
Üç kipi vardır (`main`):
1. Argümansız: yerleşik vakalar.
2. `updpkg_test pkg.zip ad dosya`: `pkg.zip` içindeki `ad` girdisini çıkarır ve `dosya` ile karşılaştırır (gerçek sürüm zipleri için).
3. `updpkg_test --pe-version exe [X.Y.Z]`: exe'nin dosya sürümünü yazar; okunabiliyorsa ve (verildiyse) MAJOR.MINOR.PATCH eşitse 0 döner (yapı numarası yok sayılır, güncelleyicinin kuralı). `.github/workflows/build.yml` bunu yayın exe'lerinde çalıştırır.

## Vaka grupları
- CRC-32 (`123456789` kontrol değeri ve `TEXT`).
- `upd_inflate`: saklı, sabit Huffman, dinamik Huffman, yalnız Huffman blokları; duyurulandan büyük/küçük çıktı reddi; kesik akışlar; her bit çevirmede çökmeme (ASan izler); başlangıçtan önceye geri başvuru reddi.
- Python'un `zipfile` ile yaptığı deflate'li zip (`V_zip`): girdi çıkarma, olmayan girdi 0, bozuk veri ve kesik zip -1.
- Saklı (stored) zipler: bir klasör seviyesi kabul; derin yol, `..`, mutlak yol, ters eğik çizgi ve benzer adlar yok sayılır; bozuk CRC, sığmayan yorum uzunluğu, şifreli bayrak, bzip2 yöntemi, dosya dışına işaret eden başlık ve dev boyut reddedilir.
- `SHA256SUMS.txt` arama, etiket ayrıştırma ve PE başlıkları (makine, dosya sürümü).

## Derleme ve çalıştırma
- Otomatik listede: `updpkg_test|tests/updpkg_test.c src/app/updpkg.c|-Isrc/app -Itests`.
- Elle: `gcc -Isrc/app tests/updpkg_test.c src/app/updpkg.c -o updpkg_test`.
- Ubuntu ASan/UBSan işinde de çalışır.

## Bağlantılar
- **Kullandıkları:** `src/app/updpkg.c`, `tests/updpkg_vectors.h`.
- **Kullananlar:** CI yayın adımı `--pe-version` kipiyle.
- **Testleri:** fuzz karşılığı `tests/fuzz/fuzz_updpkg.c`.

## Dikkat
Test yürütülebilir adında "update", "install", "setup", "patch" bulunmamalıdır (bkz. `upd_swap_test`).
