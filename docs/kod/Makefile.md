# `Makefile`

**Özet:** MinGW-w64 (GCC) ya da llvm-mingw ile `TurkishDPI.exe` dosyasını derleyen, WinDivert DLL ve sürücü SHA-256 sabitlerini derlemeye gömen ve bağlama sonrası sembol tablosunu kırpıp doğrulayan tek yapı dosyası.

- **Katman:** geliştirme aracı (yapı)
- **Saf mı:** hayır (derleyici ve kabuk araçlarını çağırır)
- **Başlık/eş dosya:** `tools/symtrim_check.py`, `.github/workflows/build.yml`

## Ne yapar
- `src/app/*.c`, `src/engine/*.c` ve `src/engine/core/*.c` dosyalarını `$(OUT)/obj/` altına derler, `src/app/TurkishDPI.rc` dosyasını `windres` ile kaynak nesnesine çevirir, hepsini statik bağlar.
- Pencere kodu (`ui`, `uihome`, `uisite`, `uisettings`, `uidetails`, `motion`) boyut için `-Os` ile, geri kalanı `-O2` ile derlenir.
- Bağlama sonrası `objcopy` ile `.text$*`, `.xdata$*`, `.pdata$*` bölüm sembollerini siler; `python -I tools/symtrim_check.py` sonucun bağlanmış exe'den yalnızca bu semboller kadar farklı olduğunu doğrular, doğrulama geçerse `TurkishDPI.exe` olarak taşır.
- exe WinDivert'i içermez; imzalı DLL ve sürücü zip'te yanında gelir (bkz. `build.yml`).

## Hedefler
- `all` (varsayılan): `$(OUT)/TurkishDPI.exe`.
- `clean`: `rm -rf build`.
- `FORCE` sahte hedefi: sabit damgalarını (`wdpin.stamp`, `version.stamp`) her çalışmada yeniden değerlendirir; damga yalnızca içerik değişince yazılır.

## Değişkenler
- `ARCH` (`x86_64` varsayılan, `i686`): derleyici öneki `CPREFIX` (`$(ARCH)-w64-mingw32-`) buradan çıkar; `CC`, `WINDRES`, `OBJCOPY` onunla birleşir.
- `OUT` (varsayılan `build/$(ARCH)`): çıktı klasörü.
- `WINDIVERT` (varsayılan `third_party/WinDivert`): WinDivert klasörü; `include/`, `x64/`, `x86/` düzeni beklenir.
- `VERSION=X.Y.Z`: yalnızca komut satırından verilirse geçerli; `TURKISHDPI_VER_*` makrolarını ve `TURKISHDPI_VERSION_TOKEN` değerini yeniden tanımlar (güncelleme testi için, `tools/e2e_update.ps1`). Üç sayı, her biri 0 ya da başında sıfırsız, en çok 65535 olmalıdır; aksi `$(error ...)`. Sürümler asla bununla çıkmaz.
- `MAP=<dosya>`: bağlayıcı haritası yazar (CI yükler).
- `PYTHON`: `python3` yoksa `python`; sembol kontrolü için.
- `REQUIRE_WINDIVERT_HASH=1` (CI): DLL ya da sürücü bulunamazsa uyarı yerine yapı hatası.
- Sabitler: `WINDIVERT_DLL_SHA256`, `WINDIVERT_SYS64_SHA256`, `WINDIVERT_SYS32_SHA256`. Verilmezse ilgili dosyadan `sha256sum` ile hesaplanır ve `-DWINDIVERT_..._SHA256="..."` olarak derlemeye girer; `src/engine/windivert_dyn.c` başka bir DLL/sürücüyü reddeder. `WINDIVERT_SYS32_SHA256` yalnızca `i686` için zorunludur (x64 paketinde `WinDivert32.sys` yoktur).
- Üç sabit `$(OUT)/obj/wdpin.stamp` dosyasında tutulur; `windivert_dyn.o` bu damgaya bağlıdır, yani bir sabit değişince o nesne yeniden derlenir (zip'te dosya tarihleri korunduğu için tarih yetmez).

## Bağlantılar
- **Kullandıkları:** `src/app/version.h`, `src/app/TurkishDPI.rc`, `src/app/TurkishDPI.exe.manifest`, `src/app/res/*.ico`, `tools/symtrim_check.py`.
- **Kullananlar:** `.github/workflows/build.yml` (`build` ve `reproducible` işleri), yerel geliştirme.
- **Testleri:** `make` birim testi derlemez; testler `.github/scripts/build-tests.sh` ile derlenir.

## Dikkat
- `-fdata-sections` bilerek yoktur: GNU ld ile sıfırlanmış büyük statikleri `.bss` yerine dosyadaki `.data` bölümüne koyar (yaklaşık 0,9 MB).
- Bağlama `-Wl,-S` kullanır (yalnızca DWARF); asla `-s`: sembol tablosu antivirüs sezgileri için bilerek kalır.
- Tekrarlanabilir exe: PE zaman damgası `SOURCE_DATE_EPOCH` değerinden gelir (CI commit zamanını verir); bilerek sıfır değildir.
- winhttp, iphlpapi, gdiplus, dnsapi, bcrypt bilerek bağlanmaz (`src/app/sysdll.c` System32'den yükler); `LIBS` listesine eklemek CI'daki içe aktarma izin listesini kırar.
- `VERSION` sihirli bir değişkendir: ortam değişkeni sayılmaz, yalnızca komut satırı.
