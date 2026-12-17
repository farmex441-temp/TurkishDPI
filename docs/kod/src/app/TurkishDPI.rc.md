# `src/app/TurkishDPI.rc`

**Özet:** `TurkishDPI.exe`'nin Windows kaynak betiği: manifesti, uygulama ve tepsi simgelerini ve sürüm bilgisini (VERSIONINFO) exe'ye gömer.

- **Katman:** uygulama (kaynak/derleme verisi)
- **Saf mı:** hayır (windres ile derlenen kaynak betiği)
- **Başlık/eş dosya:** `version.h` (sürüm makroları), `TurkishDPI.exe.manifest`, `res/*.ico`

## Ne yapar
- `1 24 "TurkishDPI.exe.manifest"`: manifesti RT_MANIFEST (24) olarak gömer.
- Simgeler: kimlik 1 `res/app.ico` (uygulama/pencere simgesi); tepsi simgeleri 11 `tray_active.ico`, 12 `tray_scan.ico`, 13 `tray_paused.ico`, 14 `tray_error.ico`, 15 `tray_warn.ico`. `ui.c` durumu `TRAY_ICON_*` değerine (`traypolicy.h`) çevirir ve simgeyi `MAKEINTRESOURCEW(10 + i)` ile yükler.
- `VS_VERSION_INFO`: `FILEVERSION` ve `PRODUCTVERSION` `version.h` içindeki üç sayısal makrodan (`TURKISHDPI_VER_MAJOR/MINOR/PATCH`) gelir; dize alanları (`FileVersion`, `ProductVersion`) `TURKISHDPI_VERSION_A`dır. Alanlar: şirket/ürün/iç ad `TurkishDPI`, açıklama "TurkishDPI - otomatik DPI atlatma", telif satırı Apache-2.0 ve Shroudly (umutxyp, MIT) atfı, `OriginalFilename` `TurkishDPI.exe`. Dil bloğu `041F04B0` (Türkçe, Unicode).

## Önemli işlevler ve veriler
- Sürüm makroları tek kaynaktan gelir; güncelleyici (`updpkg.c`, `update.c`) indirilen exe'nin PE dosya sürümünü etiketle karşılaştırdığı için `FILEVERSION` doğru olmak zorundadır.

## Bağlantılar
- **Kullandıkları:** `version.h`, `winver.h`, `TurkishDPI.exe.manifest`, `res/*.ico` (üretici: `tools/make_icons.py`).
- **Kullananlar:** `Makefile` (`res.o` kuralı: `windres` ile, `VER_DEFS` ve `VER_STAMP` bağımlılıklarıyla; sürüm değişince yeniden derlenir).
- **Testleri:** birim testi yok. CI'daki `updpkg_test --pe-version exe X.Y.Z` adımı yayın exe'lerinin dosya sürümünü bu kaynaktan gelen değerle doğrular.

## Dikkat
- Sürümü yükseltirken yalnız dizeleri değil üç sayısal `TURKISHDPI_VER_*` makrosunu da güncellemek gerekir (CLAUDE.md "Releasing"); bu dosya sayıları oradan okur.
- Simge kimliklerinin (11-15) ve `ui.c` içindeki kullanımının eşleşmesi gerekir; yeni durum simgesi eklenirse ikisi birlikte değişir.
