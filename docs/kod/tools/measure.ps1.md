# `tools/measure.ps1`

**Özet:** Gerçek uygulamadan iyileştirme planının hedef tablosundaki sayıları (başlangıç süresi, duraklat/çıkış yanıtı, bağlantı başına paket, selftest) ölçen, iki sürümü karşılaştırabilen yükseltilmiş PowerShell aracı.

- **Katman:** elle çalıştırılan araç
- **Saf mı:** hayır (uygulamayı durdurur/başlatır; yönetici gerekir)
- **Başlık/eş dosya:** `tools/e2e_common.ps1` (noktalı kaynak), `tests/uia_probe.c`

## Ne yapar
`.\tools\measure.ps1 [-Exe ...] [-Runs 5] [-Warmup 1] [-Only/-Skip ...] [-Out ...] [-CompareWith eski.json] [-DryRun]`. Parçalar: `task-roundtrip`, `startup`, `pause`, `exit`, `packets`, `selftest`.
- `startup`: "starting" günlük satırından ilk `decision: preset` satırına süre (günlük saniyesi ve duvar milisaniyesi), ortanca.
- `pause` / `exit`: UI Automation ile düğmeye basıp `paused` / `exit: window hidden, stopping` günlük satırına kadar süre.
- `packets`: motor yalnız başına hazır ayar 0 ile başlatılır, bilinen URL'ler açılır, STATS sayaçları karşılaştırılır (diğer ağ programları kapalı olmalı).
- `selftest`: `--selftest` ortalama süre ve motor gecikme satırları.
Çıktı bir metin dosyası ve aynı adlı `.json`; `-CompareWith` farkları yazar. Çıkış 0 tamam, 1 bir parça başarısız ya da geri yükleme tutmadı, 2 önkoşul eksik.

## Güvenlik ve geri yükleme
Önkoşul: yükseltilmiş PowerShell, uygulama bu ağda en az bir kez çalışmış olmalı, önceden derlenmiş `uia_probe.exe` (betik derleme yapmaz). Çalışma klasörü (`-Work`, varsayılan `%ProgramData%\TurkishDPI-e2e`) korumalı DACL ile oluşturulur; Program Files kopyası, ini ve görev XML'i hash'lenerek yedeklenir ve hash doğrulanarak geri konur. Yarıda kesilirse klasör kalır; `-RestoreFrom <klasör>` ile bitirilir. Yalnızca Program Files exe'sini ya da çalışma klasöründeki exe'yi çalıştıran TurkishDPI işlemleri durdurulur. Antivirüs ayarlarına dokunmaz.

## Bağlantılar
- **Kullandıkları:** `tools/e2e_common.ps1`, `build\uia_probe.exe`.
- **Kullananlar:** elle; `-DryRun` hiçbir şeyi durdurmadan önkoşulları gösterir.

## Dikkat
- Bu sayfa dosyanın yalnızca başlık yorumu ve ilk bölümleri okunarak yazıldı (betik uzundur; parça gövdeleri okunmadı).
- Başka bilgisayar işi yokken çalıştırın: STATS makinenin tüm yönlendirilen paketlerini sayar.
