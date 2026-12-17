# `tools/e2e_v30_lib.ps1`

**Özet:** `e2e_v30.ps1` tarafından nokta-kaynaklanan, sistem durumuna dokunmayan saf yardımcılar (yayın klasörü denetimi, zip açma, sahiplik ve kaldırma kararları).

- **Katman:** geliştirme aracı
- **Saf mı:** evet (yönetici gerekmez, ağ yok, sistem durumu değişmez)
- **Başlık/eş dosya:** `tools/e2e_v30.ps1`

## Ne yapar
`-Published <klasör>` kipi için GitHub yayınının dosyalarını (`TurkishDPI-<tag>-x64.zip`, `-x86.zip`, `SHA256SUMS.txt`) doğrular ve geri yükleme/kaldırma adımlarının kararlarını saf işlevlere ayırır. Adları `e2e_updtest_lib.ps1`'inkilerden bilerek farklıdır (ikisi birlikte yüklenebilir).

## Önemli işlevler
- `Read-PubSums`: `SHA256SUMS.txt` metnini ad -> büyük harf hex tablosuna çevirir; okunamayan satır ve aynı ada iki farklı toplam sorun sayılır.
- `Get-PubTagVersion`, `ConvertTo-Ver3`: `v3.0.0` / `v3.0.0-rc2` ve dosya sürümü dizgelerini `X.Y.Z`ye indirger (sonek yok sayılır; dördüncü parça yalnız 0 olabilir).
- `Find-PublishedSet`: klasörde tam bir etiketin iki zip'i ve toplamlar dosyası olmalı; toplamlar eşleşmeli.
- `Expand-PubZip`: her girdi `<üst klasör>/<düz ad>` olmalı (yol hilesi yok).
- `Get-PubNeed`, `Test-PubPackage`: mimarinin gerektirdiği WinDivert dosyaları; exe dosya sürümü etikete eşit olmalı; her `WinDivert*` dosyası `-WinDivertDir` altındaki sabitlenmiş kopyayla bayt bayt aynı olmalı.
- `Get-OwnerProblems`, `Select-OwnerFixes`: kurulu uygulama yeniden başlamadan önce veri klasörü girdilerinin sahibi (Administrators/SYSTEM) denetlenir; uygulamanın `sys_secure_dir` işlevi sahibi başkası olanları sileceği için sorunlar önceden bildirilir. Yalnız kitin kendi yazdığı yollar düzeltilebilir.
- `Get-UnFolderDecision`: kaldırma sonrası klasör için `skip` / `create` / `keep` / `refuse` kararı.
- `Select-PendingUnder`: `PendingFileRenameOperations` değerinden verilen klasörlerdeki girdileri çıkarır.
- `Format-PubFiles`: sonuç dosyası için "<arch> <ad> sha256 <hex>" satırları.

## Bağlantılar
- **Kullandıkları:** yalnız PowerShell/.NET.
- **Kullananlar:** `tools/e2e_v30.ps1`.
- **Testleri:** `tools/e2e_helpers_test.ps1` (README'ye göre).

## Dikkat
Özel bir tuzak yok; ASCII kaynak ve PowerShell 5.1 uyumu korunmalıdır.
