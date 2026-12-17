# `tools/e2e_updtest.ps1`

**Özet:** Kendi kendini güncelleme yolunun, test deposundaki (`farmex441-temp/TurkishDPI-updtest`) gerçek CI yapılarıyla yükseltilmiş (yönetici) prova betiği; her çalıştırmada tek senaryo (S1..S6) yürütür ve makineyi `finally` içinde eski haline getirir.

- **Katman:** geliştirme aracı (elle çalıştırılan, yönetici gerektiren)
- **Saf mı:** hayır
- **Başlık/eş dosya:** `tools/e2e_updtest_lib.ps1`, `tools/e2e_common.ps1`, `docs/E2E-UPDTEST.md`

Bu sayfa dosyanın tamamı okunarak yazılmadı (yaklaşık 50 KB); okunan bölümler: başlık, parametreler, geri yükleme kancaları, girdi denetimi, `-DryRun` dalı, hazırlık ve `finally` bölümü. Senaryo gövdelerinin ayrıntısı özetlendi.

## Kim çalıştırır
Geliştirici elle, **yönetici PowerShell**'de (kendini yükseltmez). `-DryRun` yönetici istemez: önkoşulları ve planlanan adımları yazar, hiçbir şey durdurulmaz/başlatılmaz/indirilmez. Aralarında test deposunda hangi sürümün "latest" olduğunu geliştirici çevirir; hepsini sırayla `e2e_updtest_all.ps1` yürütür.

## Parametreler
- `-Scenario S1..S6` (zorunlu; her çalıştırmada bir senaryo), `-Releases <klasör>` (her etiket için bir alt klasör: `SHA256SUMS.txt` + `TurkishDPI-<tag>-x64.zip`; betik kendisi doğrular ve açar).
- `-From`, `-To`, `-Failed` (senaryo varsayılanlarını geçersiz kılar), `-Trigger restart|lock` (S2), `-NoRetryMin` (S3/S4, varsayılan 3 dk).
- `-Probe` (önceden derlenmiş `uia_probe.exe`; yoksa `build\uia_probe.exe`), `-Work`, `-Out`, `-RestoreFrom`, `-DryRun`, `-KeepWork`.

## Senaryolar
- **S1** tek tık: 2.1.0 -> en yeni, `AutoUpdate=0`, afiş UI Automation ile basılır; yeni exe sürüm exe'siyle bayt bayt aynı, eski exe kenara alınır ve 60 sn sonra silinir, hazırlık klasörü boş, ini ayarları ve öğrenilmiş bölümler korunur, koruma geri gelir.
- **S2** otomatik: `--tray` ile başlar, tıklama yok; kurulum bir sonraki başlangıçta (ya da `-Trigger lock` ile ekran kilidinden bir dakika sonra) olur, sessizce.
- **S3** eski kodla geri alma (bozuk yapı "latest"): yeni exe onaylamaz, 2.1.0 kendi exe'sini geri koyar, etiketi hatırlar (`UpdateFailedTag/Count/Kind`); "çok yavaş" bir kere yeniden denenir, sonra engellenir.
- **S4** aynısı yeni (3.0 tabanlı) kodla: `-From v2.98.0`, bozuk `v2.98.1`.
- **S5** 3.x -> 3.x+1, zamanlı duraklatma: "1 saat duraklat" sonra "Simdi kur"; yeni süreç `--start-paused-for N` alır ve motorsuz duraklı kalır.
- **S6** kurtarma: ini bozuk etiketi engelli hatırlar, daha yeni iyi yayın gelir; kopya hafızayı temizler ve kurar. `e2e_updtest_all.ps1` bunu bir de `-From v2.98.0` ile (S6b) çalıştırır.

## Makinede neyi değiştirir (hepsi `finally` içinde geri alınır)
- Kurulu uygulamayı durdurur (önce uygulama, sonra motor).
- **Oturum açma görevini çalışma boyunca siler** (test kopyası görevi yeniden kaydetmesin ya da Program Files'a kopyalanmasın diye); geri yükleme anlık görüntüden yeniden kurar.
- `TurkishDPI.ini` anahtarları: `AutoUpdate`, `CheckUpdates`, `UpdateLastCheck`, `UpdateFailed*`, `WatchdogMinutes` (işaretçi).
- `%ProgramData%\TurkishDPI\update` hazırlık klasörü başta boş olmalıdır (doluysa değişiklik yapmadan çıkış 2), senaryo sonunda boşaltılıp doğrulanır (aksi halde gerçek uygulama oradaki güncellemeyi kurardı).
- Test kopyaları `%ProgramData%\TurkishDPI-e2e\run-updtest-<senaryo>-<zaman>` korumalı klasöründen çalışır. Program Files kopyası, görev, ini, veri dosyaları yedeklenir; geri yükleme sonrası SAME/DIFF karşılaştırması ve kurulu uygulamanın yeniden korumaya geçtiği (90 sn) denetlenir (`installed-protecting`).
- Ağ: yalnız uygulamanın kendi güncelleme denetimi ve indirmesi, test deposuna; exe'lerin yalnızca oraya baktığı hiçbir şey durdurulmadan önce doğrulanır.

## Ne yazar
- `%TEMP%\TurkishDPI-e2e-results\e2e-updtest-<senaryo>-<zaman>-<rastgele>.txt` ve yanındaki `.json` (maskeli; `Complete-Run` yazar), run klasörü altında maskesiz `applog-UNMASKED-do-not-share.txt` ve `summary.txt`.
- Başta (konsol, sonuç dosyası, `summary.txt`) bir **kurtarma satırı** yazar: konsol kapatılır ya da PC yeniden başlarsa `finally` çalışmaz; o zaman TurkishDPI başlatılmadan yönetici PowerShell'de `-RestoreFrom "<run klasörü>"` (ya da yalnız bir run varsa `-RestoreFrom "$env:ProgramData\TurkishDPI-e2e"`) çalıştırılır.
- Çıkış kodu: 0 hepsi iyi, 1 denetim başarısız ya da geri yükleme eşleşmedi, 2 önkoşul/iptal. Adımlar: `task-roundtrip`, `prepare`, senaryo adımı, sonda restore.

## Bağlantılar
- **Kullandıkları:** `tools/e2e_common.ps1`, `tools/e2e_updtest_lib.ps1`, `uia_probe.exe`, `schtasks`, GitHub (test deposu).
- **Kullananlar:** geliştirici; `tools/e2e_updtest_all.ps1` her senaryoyu çocuk PowerShell süreci olarak çağırır.
- **Testleri:** yardımcılar `tools/e2e_helpers_test.ps1`; betik için `-DryRun`.

## Dikkat
- Başlık "UPDATE-TEST BRANCH ONLY" der; kit gerçek depoya değil test deposuna bakan, `updtest` etiketli yapılarla çalışır.
- Başlıktaki `NoRetryMin` ile aynı çalıştırma içindeki "ikinci deneme yok" izlemesi yalnızca kanıttır; 120 sn altı "test edilmedi" diye işaretlenmiştir. Kural yeniden başlatmalarla kanıtlanır.
