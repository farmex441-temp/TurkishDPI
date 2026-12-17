# `tools/README.md`

**Özet:** `tools/` klasöründeki bakımı yapılan geliştirici araçlarının (özellikle yükseltilmiş uçtan uca betikleri) tablosu, güvenlik kuralları ve girdilerin nasıl hazırlanacağı.

- **Katman:** geliştirme aracı (belge)
- **Saf mı:** evet (metin; İngilizce yazılmıştır)

## Ne yapar
- Betik tablosu: `e2e.ps1`, `e2e_update.ps1`, `e2e_v30.ps1`, `measure.ps1`, `msvc_check.ps1`, `e2e_common.ps1`, `e2e_helpers_test.ps1`, `ui_shots.ps1`, `make_icons.py`, `bmp_to_png.py`; her biri için yönetici hakkı gerekip gerekmediği ve ne yaptığı.
- "Safety of the elevated scripts" bölümü: betikler yükseltilmemişse çalışmayı reddeder ve kendilerini yükseltmez; başka bir TurkishDPI uygulaması/motoru çalışıyorsa başlamazlar; `-DryRun` hiçbir şeyi durdurmaz; yedekler `-Work` (varsayılan `%ProgramData%\TurkishDPI-e2e`) altında korumalı bir çalıştırma klasöründe tutulur; anlık görüntü doğrulanmadan hiçbir şey durdurulmaz (eksikse çıkış 2); `finally` bloğu her şeyi geri koyar; sorun olursa klasör korunur ve `-RestoreFrom <klasör>` ile bitirilir; çıkış kodları 0 / 1 / 2.
- "Preparing the inputs": `make ARCH=... OUT=...`, `make VERSION=1.9.9` ile eski etiketli yapı, `uia_probe.exe`'nin elle derlenmesi (betikler hiçbir şey derlemez), `-Dist` klasör düzeni.

## Bağlantılar
- **Anlattığı dosyalar:** `tools/e2e.ps1`, `tools/e2e_update.ps1`, `tools/e2e_common.ps1`, `tools/e2e_helpers_test.ps1`, `tools/bmp_to_png.py` ve diğer araçlar.
- **Ayrıntılı kit belgeleri:** `docs/E2E-V30.md`, `docs/E2E-UPDTEST.md`.

## Dikkat
Tabloda `e2e.ps1` için "window steps walk the 2.x tab pages" yazar (3.0 penceresine uymaz; orada `e2e_v30.ps1`). `uia_e2e.ps1`'nin `e2e.ps1` içine katıldığı not edilmiştir; bu dosya artık klasörde yoktur. Bu sayfa README'nin özetidir; ayrıntı için README'nin kendisini okuyun.
