# `.github/scripts/build-tests.sh`

**Özet:** Tüm birim testlerinin tek listesini (`TESTS` tablosu) tutan ve her testi verilen derleyiciyle tek klasöre derleyen betik.

- **Katman:** CI
- **Saf mı:** hayır (derleyici çağırır)
- **Başlık/eş dosya:** `tools/msvc_check.ps1` aynı tabloyu okur

## Ne yapar
`bash .github/scripts/build-tests.sh <derleyici> <çıktı-klasörü> [ek bayraklar...]` biçiminde çalışır. Her satırı `-O2 $WARN <bayraklar> <ek bayraklar> <kaynaklar> <kütüphaneler>` ile derler, çıktıyı `<outdir>/<ad><EXT>` olarak yazar ve `<outdir>/EXPECTED` dosyasına derlenmesi gereken test adlarını (satır başına bir) yazar. Çağıran, EXPECTED'deki her testi çalıştırarak hiçbirinin eksik kalmadığını denetler. Derleme hatası olsa bile tüm testler denenir, sonunda `exit 1` ile biter.

## Test satırı nasıl yazılır
`TESTS` değişkenindeki her satır: `ad|kaynaklar|bayraklar|kütüphaneler`
- `ad`: çıktı exe adı (adında `update`, `install`, `setup`, `patch` olmamalı; imzasız 32 bit exe yükseltme ister; bu yüzden `upd_swap_test` adı).
- `kaynaklar`: testin kendi `.c` dosyası ve ardından gelen kaynaklar, boşlukla ayrılmış. `$CORE` değişkeni `proto.c tcpdpi.c udpdpi.c rawscope.c` olarak açılır.
- `bayraklar`: teste özel `-I...`, `-D...` (boş olabilir).
- `kütüphaneler` (isteğe bağlı 4. sütun): yoksa ya da boşsa varsayılan `-lws2_32` (`TEST_LIBS` ile değişir); `-` hiç kütüphane yok demektir; başka değer aynen kullanılır (ör. `-ladvapi32 -lshell32 -lole32 -luuid -lws2_32`).

Yeni test eklemek = tabloya bir satır. Bu tablo birim testlerinin **tek listesidir**; başka hiçbir yerde ikinci bir liste tutulmaz.

## Ortam değişkenleri
- `WARN_FLAGS`: uyarı politikası (varsayılan `-Wall -Wextra -Werror ...`, exe'ninkiyle aynı; workflow da aynısını verir).
- `TEST_ONLY`: yalnızca bu adları derler (Linux sanitizer işi Windows başlığı içeren testleri derleyemez). Bilinmeyen ad verilirse hata verir.
- `TEST_LIBS`: kütüphane sütunu olmayan satırlar için varsayılan (Linux'ta boş verilir).
- `TEST_EXT`: çıktı soneki (varsayılan `.exe`, Linux'ta boş).

## Tabloda olmayanlar
Özel kurulum isteyenler ya da elle çalıştırılan araçlar bilerek listede yoktur: `windivert_hash_test.c` (kendi CI adımı), `probe_test.c`, `hosts_test.c`, `uia_probe.c`, `doh_probe.c`.

## Bağlantılar
- **Kullandıkları:** `tests/*.c`, `tests/core/*.c`, `src/app/*.c`, `src/engine/*.c`.
- **Kullananlar:** `build.yml` (`test`, `test-sanitizers`, `build` işleri), `tools/msvc_check.ps1` (tabloyu `TESTS="` bloğundan ve `CORE=` satırından ayrıştırır; biçimi değiştirmek onu bozar).
- **Testleri:** kendi testi yok; çıktısı CI'da çalıştırılır.

## Dikkat
- Tablo biçimi (`TESTS="` ile başlayan blok, `CORE="..."` satırı) `tools/msvc_check.ps1` tarafından düz metin olarak ayrıştırılır; yapıyı değiştirirseniz o betiği de güncelleyin.
- Sanitizer listesi `build.yml` içinde ayrıca `TEST_ONLY` ile elle yazılıdır; yeni saf test eklendiğinde oraya da eklenmelidir.
