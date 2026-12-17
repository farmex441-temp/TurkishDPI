# `tools/e2e_common.ps1`

**Özet:** Yükseltilmiş uçtan uca betiklerin (`e2e.ps1`, `e2e_update.ps1`, `measure.ps1`; `e2e_v30.ps1` ve test kitleri de) ortak yardımcı kitaplığı: süreç/günlük/UI okuma, korumalı çalışma klasörü, yedek alma ve doğrulamalı geri yükleme, adım ve sonuç yönetimi.

- **Katman:** geliştirme aracı (kitaplık; çalıştırılmaz, dot-source edilir)
- **Saf mı:** hayır (süreçleri durdurur, dosya/görev yazar)
- **Başlık/eş dosya:** çağıranlar `$Probe`/`$RunRoot` gibi betik değişkenlerini ayarlar; `$script:KitScript` geri yükleme komutunu yazdırmak için çağıranın yolunu tutar

## Ne yapar
Yalnızca ASCII kaynaktır (Türkçe arayüz sözcükleri `\uXXXX` ile yazılıp `Tr()` ile çevrilir).

- **Sabitler:** `Program Files\TurkishDPI` yolu bilinen klasörlerden (ortam değişkeninden değil; aynı kullanıcı `HKCU\Environment` ile değiştirebilir) hesaplanır; x86 aday için `Program Files (x86)` ayrıca; veri klasörü, günlük, ini, pencere sınıfı `TurkishDPI_main`, görev adı `TurkishDPI`.
- **Süreçler:** TurkishDPI süreçleri YOLA göre tanınır (`Test-OurProc`: kurulu exe ya da çalışma klasöründeki exe); yalnızca bunlar durdurulur (`Stop-AllApp`: önce uygulama, sonra motor). `Get-ForeignTdpi`/`Assert-NoForeignProcs` kendisinin olmayan süreçleri bulur ve betik başlamayı reddeder.
- **Pencere/UI:** `Find-MainWindow`, `Ensure-WindowReady`, `Press`/`Get-UiDump` (hazır `uia_probe.exe` ile), `Close-AppByUi`, `Start-AppAndWait`.
- **Günlük:** `Get-LogMark`/`Get-LogSince`/`Wait-Log` günlüğü paylaşımlı tutamaçla, dönüşüm (rotation) boyunca okur.
- **Korumalı klasör:** `New-ProtectedDir`/`Test-ProtectedDir` (SYSTEM + Administrators, sahibi Administrators, kalıtım yok); `Test-WorkLocation` `-Work` konum kuralı; `Resolve-OutFile`/`New-ResultFile` sonuç dosyası (CreateNew).
- **Yedek ve geri yükleme:** `Save-State` (Program Files dosyaları + SHA-256, görev XML'i, ini, çalışan uygulamalar), `Save-Manifest`/`Read-Manifest`, `Restore-State` (süreçleri durdurur, her dosyayı özeti doğrulayıp geçici ada kopyalayıp yeniden adlandırarak geri koyar, görevi `schtasks /Create /XML` zinciriyle yeniden kurar ve normalleştirilmiş XML ile karşılaştırır, ini'yi geri koyar, uygulamayı yeniden başlatır), `Invoke-TaskRoundtrip` (hiçbir şey durmadan önce geçici adlı görevle deneme), `Invoke-RestoreFromFolder` (`-RestoreFrom`).
- **Adım çerçevesi:** `Invoke-Step`, `Ev`, `Chk`, `Skip-Step`, `NotTested`, `Write-Summary` (metin + JSON), `Complete-Run` (geri yükle, özet yaz, sorun varsa çalışma klasörünü sakla; çıkış 0/1/2).
- **Diğer:** `Get-LatestRelease` (yalnızca GitHub URL'leri, `SHA256SUMS.txt` ile doğrulanır), `Copy-Package`, `Copy-Probe`, `Remove-RunFolder` (bağlantı izlemeyen silme), `Hide-Sensitive` (adres ve kullanıcı yolu maskeleme), `Invoke-Selftest`, `Start-EngineAlone`, `New-StagedUpdate`.

## Bağlantılar
- **Kullananlar:** `tools/e2e.ps1`, `tools/e2e_update.ps1`, `tools/measure.ps1`, `tools/e2e_v30.ps1`, `e2e_v30_lib.ps1`, `e2e_updtest*.ps1`; `e2e_helpers_test.ps1` sınar.
- **Kullandıkları:** `uia_probe.exe`, `schtasks`, `icacls`, `Get-CimInstance Win32_Process`, GitHub API.

## Dikkat
Dosya çok büyüktür (yaklaşık 1500+ satır); bu sayfa başlık notu ve işlev listesi üzerinden, `Save-State`, `Restore-State`, `Invoke-Step`, `Write-Summary`, `Complete-Run`, `Get-LatestRelease` gövdeleri okunarak yazıldı, tüm işlevlerin gövdesi okunmadı. Betik-kapsamı değişken adları çağıran betiklerin parametreleriyle çakışmamalıdır (`$script:ProbeExe` bu yüzden `-Probe`'dan ayrı adlandırılmıştır; `e2e_helpers_test.ps1` bunu denetler).
