# `tools/e2e_updtest_lib.ps1`

**Özet:** Güncelleme provasının (`e2e_updtest.ps1`, `e2e_updtest_all.ps1`) saf yardımcıları: senaryo tablosu, yayın klasörü denetimi, zip açma, exe'nin güncelleme adresi ve `releases/latest` yanıtı kararları.

- **Katman:** geliştirme aracı
- **Saf mı:** evet (yönetici gerekmez, sistem durumu yok)
- **Başlık/eş dosya:** `tools/e2e_updtest.ps1`, `tools/e2e_updtest_all.ps1`

Başlık yorumuna göre "UPDATE-TEST BRANCH ONLY (updtest/v3.0): ürüne birleştirilmez" diye işaretlidir; depo test deposu `farmex441-temp/TurkishDPI-updtest` (`$script:UpdtestRepo`), gerçek depo `$script:RealRepo`.

## Önemli işlevler ve veriler
- `Get-UpdtestPlan`: S1..S6 için başlangıç kopyası (`From`), test deposunda "latest" olması gereken etiket (`To`), bozuk yapı mı (`Broken`), hatırlanan başarısız etiket (`Failed`), `AutoUpdate` değeri ve dakika bütçesi. Sürümler: v2.1.0 (yayınlanmış kod), v2.98.0 iyi, v2.98.1 bozuk, v2.98.2 iyi.
- `Get-ScenarioSteps`: `-DryRun`un yazdırdığı adım listesi (gerçek çalıştırma aynı sırayı izler).
- `ConvertFrom-Tag`, `Read-SumsText`, `Test-ReleaseDir`: etiket ve `SHA256SUMS.txt` denetimi.
- `Expand-ReleaseZip`: yol hilesiz açma; her girdi `<klasör>/<ad>`, büyük/küçük harf duyarlı eşleşme (Türkçe kültürde noktasız i sorunu için).
- `Get-ExeRepoFacts`: exe içinde (ASCII ve UTF-16LE) test deposu, gerçek depo (sonu `-updtest` olmayan) ve bozuk-yapı işaretinin geçişleri; hiçbir şey durdurulmadan önce exe'nin yalnız test deposuna baktığı doğrulanır.
- `Get-NetSections`: ini metnindeki `[net_...]` bölümleri.
- `Get-UpdtestSequence`, `Select-UpdtestRuns`: sıra S1, S2, S3, S4, S5, S6, S6b (= S6 `-From v2.98.0`), A/B/C evreleri; `-Scenarios` ve `-StartAt` seçimi.
- `ConvertFrom-LatestAnswer`, `Get-TagDecision`, `Get-PollDelay`, `Get-FlipLine`: `releases/latest` yanıtı (304 = değişmedi), `reached/other/retry/low-quota` kararı, API kotası ve sonraki yoklama gecikmesi, "latest çevrilebilir mi" satırı.
- `Get-ScenarioOutcome`, `Test-KeepGoing`: çocuk sürecin çıkış kodu ve `.json` sonucundan `pass` / `refused` / `fail`; `-KeepGoing` yalnız restore adımı PASS olan başarısız denetimden sonra sürer.
- `Format-TempPath`: `%TEMP%\...` gösterimi.

## Bağlantılar
- **Kullananlar:** `tools/e2e_updtest.ps1`, `tools/e2e_updtest_all.ps1`.
- **Testleri:** `tools/e2e_helpers_test.ps1` (başlık yorumuna göre).

## Dikkat
Özel bir tuzak yok. Senaryo tablosu `tools/e2e_updtest.ps1` ve `docs/E2E-UPDTEST.md` ile birlikte güncellenmelidir.
