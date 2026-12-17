# `tools/e2e_update.ps1`

**Özet:** Gerçek tek tıkla güncellemeyi, otomatik güncellemeyi ve geri almayı denetleyen yükseltilmiş betik: eski etiketli bir yapı kendini yayımlanmış son sürüme günceller.

- **Katman:** geliştirme aracı (yükseltilmiş, elle çalıştırılan)
- **Saf mı:** hayır
- **Başlık/eş dosya:** `e2e_common.ps1`, `uia_probe.exe`

## Kim çalıştırır
Geliştirici, elle, **yönetici** PowerShell 5.1+ içinde; kendini yükseltmez, değilse 2 ile çıkar. İnternet (github.com) gerekir: uygulamanın kendisi sürümü indirir. CI çalıştırmaz. Ayrıntılı kit anlatımı: `docs/E2E-UPDTEST.md` (test deposuna karşı prova), `docs/E2E-V30.md`.

## Parametreler
`-Build` (eski etiketli yapı klasörü: `make VERSION=1.9.9` + WinDivert dosyaları; etiket son sürümden ESKİ olmalı), `-Release` (yayımlanmış paketin açılmış klasörü) ya da `-Fetch` (son sürümü indirip `SHA256SUMS.txt` ile doğrular), `-Arch x64|x86` (yalnızca `-Fetch` zip'i için), `-Installed` + `-OldPackage` (kurulu `Program Files` kopyasının eski sürümle değiştirilip güncellenmesi; yalnızca x64), `-NewBuild` (9.9.9 etiketli yapı; hazırlanmış güncelleme adımları için), `-IdleWaitMin` (varsayılan 20), `-Probe`, `-Work`, `-Out`, `-Only`, `-Skip`, `-DryRun`, `-KeepWork`, `-RestoreFrom`.

## Adımlar
`task-roundtrip`; `update-relabelled` (düğmeye basılır; eski işlem çıkar, aynı yoldan yenisi çalışır, exe yayımlanan exe ile bayt bayt aynı ve sürümü doğru, metinler eşleşir, `.old`/`.upd-new` artıkları sonraki başlangıçta silinir, görev değişmez, `Program Files` kopyası düşürülmez, koruma etkin); `update-failure` (exe silme paylaşımı olmadan açık tutulur: uygulama çalışmaya devam eder, "Güncelleme yapılamadı" bandı, `update: failed (...)` günlüğü, exe değişmez); `update-installed` (`-Installed` ile); `switch-autoupdate` (UI Automation ile "Otomatik güncelle" anahtarı, ini `AutoUpdate` 1 -> 0 -> 1); `update-auto` (kimse tıklamaz: indirir, doğrular, hazırlar, kullanıcı varken bekler; sonra betik **iş istasyonunu kilitler** — `LockWorkStation`, sonra yeniden oturum açmak gerekir — ve yaklaşık bir dakika sonra kurulum olur, yeni süreç `--tray` ile pencere açmaz); `update-staged-start`, `update-windivert` (`-NewBuild` ister); `update-rollback` (yeni sürüm başlangıcını onaylamazsa kendi dosyalarını geri koyar, etiketi engeller: `UpdateFailedTag`, `UpdateFailedCount=2`).

## Makinede ne değiştirir
`e2e.ps1` ile aynı düzen (hepsi `finally` içinde geri alınır): kurulu uygulamayı durdurur, kopyaları `-Work` altındaki korumalı çalışma klasöründen çalıştırır, `Program Files` dosyalarını, oturum açılış görevini (XML) ve veri klasöründeki ini'yi yedekleyip sonda geri koyar, çalışan uygulamayı yeniden başlatır. Güncellenen kopya çalışma klasöründeki bir test kopyasıdır (sonda silinir). `-Installed` ile `Program Files` exe'si gerçekten `-OldPackage` ile değiştirilir ve yedekten geri konur. `-Fetch` github.com'dan zip indirir (URL yalnızca GitHub). `update-auto` ekranı kilitler. Antivirüs ayarlarına dokunmaz.

## Sonuçlar
`e2e.ps1` gibi: `-Out` metni ve `.json` (günlük alıntıları, kimlikler maskeli). Çıkış 0 / 1 / 2 aynı anlamda.

## Bağlantılar
- **Kullandıkları:** `e2e_common.ps1` (`Get-LatestRelease`, `Copy-Package`, `Invoke-TaskRoundtrip`, `Complete-Run`...), `uia_probe.exe`.
- **Kullananlar:** geliştirici.
- **Testleri:** `e2e_helpers_test.ps1` yardımcıları sınar; bu betiğin son çalıştırması CLAUDE.md "Status" bölümüne bakın (README: "No run recorded yet").

## Dikkat
Betiğin üst notu, yayımlanmış sürüm 2.1.0'dan eskiyse (örn. 2.0.2) güncellemenin başlangıcı onaylayamayacağını ve senaryoların geri almayı denetleyeceğini söyler. Dosya büyüktür; bu sayfa başlık notu, parametreler ve adım başlıkları okunarak yazıldı, adım gövdelerinin tamamı okunmadı.
