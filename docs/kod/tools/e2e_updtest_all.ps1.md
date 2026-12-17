# `tools/e2e_updtest_all.ps1`

**Özet:** Güncelleme provasının tüm senaryolarını (`e2e_updtest.ps1` S1..S6 ve S6b) tek yükseltilmiş konsoldan, test deposundaki "latest" etiketini bekleyerek sırayla çalıştıran sarmalayıcı.

- **Katman:** geliştirme aracı (yönetici gerektirir; `-DryRun` gerektirmez)
- **Saf mı:** hayır
- **Başlık/eş dosya:** `tools/e2e_updtest.ps1`, `tools/e2e_updtest_lib.ps1`, `docs/E2E-UPDTEST.md`

Bu sayfa dosyanın tamamı okunarak yazılmadı; okunan bölümler: başlık, parametreler, kurulum, `Read-Latest`, ana döngünün çıkış ve özet bölümleri.

## Ne yapar
- Senaryoları üç evrede çalıştırır: A (latest `v2.98.0`): S1, S2; B (`v2.98.1`, bozuk yapı): S3, S4; C (`v2.98.2`): S5, S6, S6b.
- Her evreden önce `https://api.github.com/repos/farmex441-temp/TurkishDPI-updtest/releases/latest` adresine kimliksiz GET atar (genel User-Agent, `If-None-Match` ile; 304 sayılmaz) ve `tag_name` gerekli etiket olana kadar `-PollSec` (60) aralıkla en çok `-PhaseWaitMin` (20) dk bekler; bulunca `-SettleSec` (70) daha bekler ve bir kez daha okur. Hata ve hız sınırı "ulaşıldı" sayılmaz; saat başına kalan istek `-QuotaReserve` (15) altına düşerse sıfırlanmayı bekler. Zaman aşımında evreden önce durur (hiçbir şeye dokunulmamış olur).
- Beklerken hangi etiketin beklendiğini yazar (İngilizce + Türkçe) ve aynı durumu `%TEMP%\TurkishDPI-e2e-results` altında bir durum dosyasına yazar; geliştirici `gh` ile "latest"i buradan çevirir. GitHub'a hiçbir şey yazmaz.
- Her senaryoyu `Start-Process -NoNewWindow` ile kendi `powershell.exe` çocuğunda `e2e_updtest.ps1` olarak, aynı `-Releases/-Probe/-Work` ile çalıştırır. Senaryo yalnızca çıkış kodu 0 **ve** `.json` sonucunda `restore` adımı PASS ise geçmiş sayılır.

## Parametreler
`-Releases`, `-Probe`, `-Work`, `-Scenarios` (takma ad `-Only`), `-StartAt` (kaldığı yerden sürdür), `-PhaseWaitMin`, `-PollSec`, `-SettleSec`, `-QuotaReserve`, `-KeepGoing`, `-DryRun`.
- `-KeepGoing`: bir senaryo çıkış 1 ile bitip kendi `.json`'ında restore PASS ise sıra devam eder; çıkış 2 ya da doğrulanmamış restore sırayı durdurur.

## Makinede neyi değiştirir
Kendisi bir şey değiştirmez; değişiklikleri çocuk `e2e_updtest.ps1` yapar (kurulu uygulamayı durdurma, oturum açma görevini geçici silme, ini anahtarları, hazırlık klasörü; hepsi geri alınır). Kendi yazdıkları: `%TEMP%\TurkishDPI-e2e-results\updtest-all-<zaman>-<rastgele>.txt` (günlük), `-status.txt` (durum), `-summary.txt` (özet); yalnızca `CreateNew` ile açılır, çıktı klasörü bağlantıysa reddedilir.

## Ctrl+C ve çökme
Çocuk aynı konsolda çalıştığından Ctrl+C ona da gider; çocuğun `finally` bloğu makineyi geri yükler, sarmalayıcı yeni bir şey başlatmaz ve çocuğun bitmesini bekler. Konsol kapatılırsa `finally` çalışmaz; senaryonun başta yazdığı kurtarma satırı (`e2e_updtest.ps1 -RestoreFrom ...`) elle çalıştırılır.

## Çıkış kodu
0 seçilen her senaryo geçti; 1 bir senaryo başarısız (ya da `-KeepGoing` ile en az biri); 2 önkoşul, etiket zaman aşımı ya da kesinti (çalıştırılmayanlar `NOT RUN` olarak listelenir, `-StartAt` önerilir).

## Bağlantılar
- **Kullandıkları:** `tools/e2e_common.ps1`, `tools/e2e_updtest_lib.ps1`, `tools/e2e_updtest.ps1`, GitHub API (salt okuma).
- **Kullananlar:** geliştirici.
- **Testleri:** saf kararlar (`Get-TagDecision`, `Get-ScenarioOutcome`, ...) `tools/e2e_helpers_test.ps1` ile; betik için `-DryRun`.

## Dikkat
Kimliksiz GitHub API'sinin saatlik sınırı (60) uygulamanın kendi güncelleme denetimiyle paylaşılır; bu yüzden kota payı bırakılır.
