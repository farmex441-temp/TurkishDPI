# `tools/ui_shots.ps1`

**Özet:** Yönetici hakkı gerektirmeden `TurkishDPI.exe --ui-preview` ile senaryo x sayfa x ölçek ekran görüntüleri üretip PNG'ye çeviren geliştirme aracı.

- **Katman:** elle çalıştırılan araç
- **Saf mı:** hayır (exe'yi çalıştırır, Python çağırır)
- **Başlık/eş dosya:** `tools/bmp_to_png.py`, `.github/scripts/smoke.ps1`

## Ne yapar
`powershell -ExecutionPolicy Bypass -File tools\ui_shots.ps1 -Out docs\design\screenshots\after`. Varsayılan exe `build\x86_64\TurkishDPI.exe`. `__COMPAT_LAYER=RunAsInvoker` ile çalışır. Her iş için `--ui-preview <senaryo> --scale K --page P --shot <bmp>` çağırır, çıkış kodu 0 değilse uyarı verir, BMP'yi `python -I tools\bmp_to_png.py` ile PNG yapar. Çıktı adı: `<senaryo>[-<sayfa>][-bayraklar]@<yüzde>.png`.

Parametreler:
- `-Scenarios` (uzun varsayılan liste: etkin, kısmi, tarama, hata, bildirim, Ayarlar, Sitelerim vb.), `-Pages` (`home` varsayılan; `status`, `details`, `settings`, `site`, `mysites`, `uninstall`), `-Scales` (1, 1.25, 1.5, 2), `-FullScaleScenarios` (tüm ölçeklerde alınacak olanlar).
- `-SiteScenarios`: her `site-*` senaryosu için Site kontrolü sayfası; `-ReportScenarios`: yalnızca "Tanı raporu" penceresi (`--report`).
- `-HighContrast black|white|system` (`--hc`), `-Unthemed` (`--sim-unthemed`), `-Scroll N|end` (`--scroll`), `-Lazy` (`--lazy`); her biri çıktı adına son ek ekler.

## Bağlantılar
- **Kullandıkları:** `--ui-preview` geliştirici modu (`src/app/ui.c` ve sayfa dosyaları), `tools/bmp_to_png.py`.
- **Kullananlar:** `smoke.ps1` bu dosyanın `-Scenarios` varsayılan listesini ayrıştırıp her senaryoyu CI'da dener; üretilen görüntüler `docs/design/screenshots/` altına gider.

## Dikkat
- Senaryo listesi tek yerde tutulur (burada); `smoke.ps1` buradan okur, bu yüzden parametre bloğunun biçimini (dize sabitleri) bozmayın.
- `-Out` varsayılanı depodaki bir klasördür; PNG dosyaları elle üretilir (CI bunları depoya yazmaz, yalnızca BMP artefaktı yükler).
