# `tests/exclude_test.c`

**Özet:** Ödeme/banka "dokunma" listesini (`src/engine/exclude.c`): ana makine adı eşleştirici, DNS yanıtlarından öğrenilen adresler, öğrenilen adres tabloları ve `--exclude` dosya yükleyicisini sınayan test.

- **Katman:** birim testi
- **Saf mı:** kısmen (winsock gerekir; `process.h` ve `_getpid` kullanır)
- **Başlık/eş dosya:** `exclude.h`

## Ne yapar
Koda verilen her tampon, tam istenen baytların yığın kopyasıdır; böylece sonunu aşan her okuma AddressSanitizer'da yakalanır. DNS mesajları `msg_t` ve `p8/p16/p32`, `hdr`, `name` yardımcılarıyla elle kurulur. Saat `exclude_set_clock_for_test(fake_clock)` ile sahteleştirilir; liste dosyası `exclude_test_list_<pid>.tmp` olarak oluşturulup silinir.

## Vaka grupları
Sayaçlar `cases[]` içinde gruplanır (`G_HOST`, `G_LEARN`, `G_CAP`, `G_LIST`, `G_EXP`):
- `test_hostname`: `exclude_check_hostname` eşleştiricisi (uzunluk verilmiş, sonlandırıcısız tampon).
- `test_learn`: DNS yanıtından adres öğrenme.
- `test_list`: `--exclude` dosyası yükleme.
- `test_capacity`: öğrenilen tablonun doluluk davranışı.
- `test_expiry`: öğrenilen adreslerin süresinin dolması.
- `test_builtin_first`: yerleşik listenin dosyadan önce yüklenmesi ve her zaman sığması (örn. `paypal.com`).

## Derleme ve çalıştırma
Otomatik listede VAR: `tests/exclude_test.c src/engine/exclude.c`, `-Isrc/engine`. CI bunu ayrıca MSVC ASan altında çalıştırır (`test-asan-windows` işi; `cl /std:c17 /fsanitize=address ...`); Linux sanitizer işinin listesinde değildir. Çıktı: `cases: hostname=.. learn=.. capacity=.. list=.. expiry=..` ve `all passed` ya da hata sayısı; çıkış kodu hata varsa 1. Özel bağımsız değişken yok.

## Bağlantılar
- **Kullandıkları:** `src/engine/exclude.c`, `exclude.h`.
- **Kullananlar:** yok.

## Dikkat
Sayfa dosyanın tamamı okunarak yazılmadı (yaklaşık 41 KB); başlık, yardımcılar, işlev listesi ve `main` okundu.
