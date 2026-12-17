# `tools/e2e_helpers_test.ps1`

**Özet:** `e2e_common.ps1` (ve ona bağlı `e2e_v30_lib.ps1`, `e2e_updtest_lib.ps1`) yardımcılarını yönetici hakkı olmadan, geçici klasörde sınayan birim tarzı PowerShell betiği.

- **Katman:** geliştirme aracı (test)
- **Saf mı:** hayır (geçici dosyalar, gerçek Görev Zamanlayıcı ile geçici bir görev, süreç sorguları)
- **Başlık/eş dosya:** `e2e_common.ps1`

## Kim, nasıl çalıştırır
Geliştirici elle, yükseltilmeden: `powershell -NoProfile -ExecutionPolicy Bypass -File tools\e2e_helpers_test.ps1`. Parametre: `-Tools` (varsayılan betiğin klasörü). Yardımcılar değiştirildikten sonra çalıştırılması öngörülür. Çıktı satırları `ok ...` / `FAIL ...`; en az bir FAIL varsa çıkış 1. CI'de çağrıldığına dair bir iz bu dosyada yok (doğrulanmadı).

## Neyi sınar
Her denetim `Is` işleviyle yazdırılır. Bölümler:
- `Restore-File`: özet kopyadan ÖNCE denetlenir, geçici ad + yeniden adlandırma; kurcalanmış yedek reddedilir, hedefe dokunulmaz, `.tmp` artığı kalmaz.
- Günlük okuma: `Get-LogMark` / `Get-LogSince` bir dönüşüm (rotation) boyunca, yeni dosya işaretten uzun olsa da baştan okunur; NTFS tünellemesi.
- Görev XML'i: `Get-TaskNormSha` yalnızca `Date`/`URI` farkını yok sayar; ayrıştırılamayan XML `$null` verir; görev alanı denetimleri (`Get-TaskFieldResults`) ve gerçek bir geçici görevle yeniden oluşturma zinciri.
- Süreç sahipliği yola göre (`Test-OurProc`), `-Out` ve adım adı doğrulaması, korumalı klasör tespiti (düz geçici klasör ve bağlantı noktası reddedilir), `-Work` konum kuralı, indirme URL koruması (`Get-LatestRelease`).
- Betiklerde parametre adlarıyla çakışan betik-kapsamı değişkeni olmaması; tek elemanlı sonuçlar (PowerShell 5.1'de `.Count` tuzağı); "NOT TESTED" kanıtının sayılması; maskeleme.
- `e2e_v30_lib.ps1` "-Published" kipi (sahte sürüm klasörü, zip'ler, kötü niyetli girdi adları), `e2e_updtest_lib.ps1` (varsa; yoksa "not present" notu), pencere arama (yalnızca sınıfla; masaüstü gerekir).

## Makinede değişen şey
`%TEMP%` altında `e2e-unit-<rastgele>` klasörü oluşturur; gerçek Görev Zamanlayıcıda kısa süreli, benzersiz adlı bir görev kurup siler (N3 bölümü); gerçek `TurkishDPI` görevini yalnızca okur (varsa kendi alanlarını denetler). Kurulu uygulamayı durdurmaz ya da değiştirmez.

## Bağlantılar
- **Kullandıkları:** `e2e_common.ps1` (dot-source), `e2e_v30_lib.ps1`, isteğe bağlı `e2e_updtest_lib.ps1`, `e2e_v30.ps1`/`e2e_updtest*.ps1` (metin taraması).
- **Kullananlar:** geliştirici.

## Dikkat
Betik büyüktür; bu sayfa dosyanın başı ve bölüm başlıkları okunarak yazıldı, her denetimin gövdesi okunmadı.
