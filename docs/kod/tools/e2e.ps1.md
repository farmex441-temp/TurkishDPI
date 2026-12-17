# `tools/e2e.ps1`

**Özet:** 2.x sürümleri için, gerçek makinede ve yönetici hakkıyla çalışan uçtan uca yayın denetimi: adımları PASS/FAIL/SKIP olarak günlük kanıtıyla raporlar ve makineyi eski haline getirir.

- **Katman:** geliştirme aracı (yükseltilmiş, elle çalıştırılan)
- **Saf mı:** hayır
- **Başlık/eş dosya:** `e2e_common.ps1` (dot-source), önceden derlenmiş `uia_probe.exe` (`tests/uia_probe.c`)

## Kim çalıştırır
Geliştirici, elle, **yükseltilmiş** (yönetici) PowerShell 5.1+ içinde. Betik kendini yükseltmez; yönetici değilse "must run in an elevated (Administrator) PowerShell" yazıp 2 ile çıkar (`-DryRun` yalnızca uyarır). CI çalıştırmaz. Not: pencere adımları 2.x sekme sayfalarını gezer, 3.0 penceresine uymaz; orada `e2e_v30.ps1` kullanılır (`tools/README.md`).

## Parametreler
`-Dist` (içinde `x64\` ve/veya `x86\` paket klasörleri olan klasör; verilmezse `<depo>\build\dist`; her paket `TurkishDPI.exe`, `WinDivert.dll`, `WinDivert64.sys` içermeli), `-Arch` (varsayılan `x64,x86`; uygulama adımları ilkini kullanır), `-Probe` (hazır `uia_probe.exe`; verilmezse `build\uia_probe.exe`), `-Work` (korumalı çalışma klasörü, varsayılan `%ProgramData%\TurkishDPI-e2e`), `-Out` (sonuç dosyası; varsayılan `%TEMP%\TurkishDPI-e2e-results` altında yeni, rastgele adlı dosya + aynı adlı `.json`), `-Only` / `-Skip` (adım seçimi), `-Urls` (motor adımının açtığı adresler; varsayılan 3 engelli + 2 açık site), `-DryRun`, `-KeepWork`, `-RestoreFrom <klasör>`.

## Adımlar
`task-roundtrip` (hiçbir şey durdurulmadan önce oturum açılış görevi XML'inden geçici adla yeniden kurulabiliyor mu), `selftest-x64`, `selftest-x86` (`--selftest`: çıkış 0, `SELFTEST PASS`, engelli hedefler açılır, ödeme siteleri dışarıda), `engine` (motor tek başına, ön ayar 0 argümanları günlükten; `Filter activated`, bilinen adresler açılır), `app-start`, `ui-pages` (UI Automation ile üç sayfa, tepsi simgesi), `second-start`, `second-tray`, `pause-resume`, `settings-paused`, `autostart`, `exit`, `no-driver`. Bir adımın başarısız olması diğerlerini durdurmaz; `prepare` adımı (her zaman) kurulu uygulamayı durdurur.

## Makinede ne değiştirir (hepsi `finally` içinde geri alınır)
- Çalışan kurulu TurkishDPI'ı durdurur (önce uygulama, sonra motoru) ve aday yapıları çalışma klasöründeki kopyalardan çalıştırır.
- Aday, kurulu kopyadan yeniyse uygulama kendi başına `Program Files` kopyasını değiştirebilir ve oturum açılış görevini yeniden kaydedebilir (`autostart_migrate`). Bu yüzden başta `Program Files\TurkishDPI` (x86 aday için `Program Files (x86)`) dosyaları, görev (dışa aktarılmış XML) ve veri klasöründeki ini yedeklenir; sonda geri konur, çalışan uygulama önceki biçimde (görev ya da komut satırı) yeniden başlatılır.
- `autostart` adımı "Windows açılışında başlat" anahtarını iki kez çevirir (görev oluşur/silinir, `Program Files` kopyasına işaret etmesi denetlenir).
- `settings-paused` adımı kendi uygulamasını başlatmadan önce ini'ye `PaymentProtection=0` yazar (korumayı kapatmak onay kutusu açtığı için) ve adım bitince değeri geri koyar; tüm ini sonda yedekten geri yüklenir.
- `no-driver` adımı `WinDivert64.sys`'siz bir kopya başlatır; "bilinen sorun" gereği bu, oturum açılış görevini silebilir, sonda geri konur.
- Antivirüs ayarlarına dokunmaz; yalnızca kendi oluşturduğu çalışma klasörünü siler.

## Sonuçlar
Sonuç metni ve `.json` (adlar, durum, süre, kanıt satırları, günlük alıntıları). İni içeriği yazılmaz; `[net_<id>]` bölüm adları ve MAC adresleri maskelenir. Çalışma klasörü (yedekler, aday kopyaları, bildirim) yalnızca yönetici erişimli korumalı klasördür; sorun varsa ya da `-KeepWork` ile korunur, `-RestoreFrom` ile bitirilir.
Çıkış kodları: 0 her şey iyi; 1 bir adım başarısız ya da geri yükleme tutmadı; 2 önkoşul eksik, yönetici değil, başka bir TurkishDPI süreci çalışıyor, hazırlık başarısız ya da hiç adım çalışmadı.

## Bağlantılar
- **Kullandıkları:** `e2e_common.ps1`, `uia_probe.exe`, `schtasks`/Görev Zamanlayıcı, uygulama günlüğü.
- **Kullananlar:** geliştirici; `tools/README.md` anlatır.
- **Testleri:** yardımcıları `e2e_helpers_test.ps1` sınar.

## Dikkat
Başka bir TurkishDPI uygulaması ya da motoru (kendisinin olmayan) çalışırken başlamaz. Yalnızca `Program Files` exe'si ya da çalışma klasöründeki exe'ler durdurulur; `--ui-preview` pencerelerine dokunulmaz.
