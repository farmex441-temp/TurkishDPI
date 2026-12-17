# `.github/scripts/smoke.ps1`

**Özet:** CI'daki `smoke` işinin, yayına giren zip'lerdeki exe'leri olduğu gibi (yükseltilmemiş, sürücü açmadan) deneyen PowerShell betiği.

- **Katman:** CI
- **Saf mı:** hayır
- **Başlık/eş dosya:** `tools/ui_shots.ps1` (senaryo listesi), `src/app/presets.h` (hazır ayarlar)

## Ne yapar
`smoke.ps1 -Dist <zip klasörü> -Work <geçici klasör> -Shots <ekran görüntüsü klasörü>`. `__COMPAT_LAYER=RunAsInvoker` ayarlar (manifest yönetici ister, önizleme istemez). Her çalıştırma `Invoke-Timed` ile zaman sınırlıdır; takılma işi kırar. Her mimari (`x64`, `x86`) için:
- Zip'i açar; `TurkishDPI.exe`, `WinDivert.dll`, `LICENSE`, `NOTICE`, `THIRD_PARTY_LICENSES.txt`, `WinDivert-LICENSE.txt`, `BENIOKU.txt` var mı denetler; metin dosyalarında yalnızca CRLF (çıplak LF yok) ve `BENIOKU.txt` için UTF-8 BOM arar.
- `--engine --help` çıkış kodu 0 ve `TurkishDPI engine` metni.
- Her hazır ayar satırı için `--engine --check-args <satır>`: çıkış 0 ve `Filter check: ok`. Satırlar `src/app/presets.h` içindeki `PRESETS[]` ve `DNS_SERVERS[]` düzenli ifadeyle okunarak kurulur (`{DNS}` yerine çözücü; ilk hazır ayar için her DNS sunucusu, hibrit yarış açık/kapalı; her hazır ayar için bir kez `--no-payment-exclude`). Bu, süzgecin gönderilen DLL'de derlendiğini ve motorun okuduğu sentetik paketleri doğru ayırdığını kanıtlar; DLL'i yükler ama sürücüyü açmaz.
- `tools/ui_shots.ps1` içindeki `-Scenarios` varsayılan listesi AST ile okunur; her senaryo `--ui-preview <senaryo> --shot` ile çalışır, boş olmayan geçerli bir BMP yazmalıdır. Ek sayfa çiftleri (`details`, `settings`, `site`) ve "Tanı raporu" penceresi (`--report`) de denenir.
- Görsel stiller kapalıyken (`--sim-unthemed`) anahtarların aynı görünmesi; Ayrıntılar sayfasının kaydırma/odak davranışı; Ayarlar, Sitelerim ve Kaldır onayı; Site kontrolü kısayolları; gizli/simge durumundaki pencerenin odak tutmaması; tepsi menüsü; DPI değişimi ve rapor penceresi; sıraya girmiş tıklamaların onay kutusu sonrası etkisiz kalması; tembel pencere (`--lazy`, `--realize-report`) ve tanınmayan bağımsız değişken listesinin (`--lazy --ui-preview active`) çıkış kodu 2 ile reddi. Her durum için beklenen/beklenmeyen çıktı satırları betikte yazılıdır.
- Hata `Fail` ile `::error::` olarak yazılır; sonda hata sayısı > 0 ise çıkış 1, aksi `smoke test passed`.

## Bilerek çalıştırılmayanlar
`--help` (ileti kutusu açar), `--selftest` ve gerçek bağımsız değişkenlerle `--engine` (yükseltilmiş çalıştırıcıda WinDivert sürücüsünü açardı).

## Bağlantılar
- **Kullandıkları:** `tools/ui_shots.ps1`, `src/app/presets.h`, zip içindeki exe.
- **Kullananlar:** `.github/workflows/build.yml` `smoke` işi (`./.github/scripts/smoke.ps1 -Dist dist -Work ... -Shots smoke-shots`).
- **Testleri:** kendisi testtir; yerelde doğrudan çalıştırılabilir.

## Dikkat
- Ekran görüntüsü senaryo listesi `ui_shots.ps1` varsayılanından okunur: orada yeni senaryo eklemek smoke'a otomatik girer, listeyi okuyamazsa (10'dan az) betik atar.
- `presets.h` biçimi (`PRESETS[]`, `DNS_SERVERS[]` tabloları) düzenli ifadeyle ayrıştırılır; yapısı değişirse betik "could not read the presets" hatası verir.
- Bu sayfa betiğin tüm odak/klavye durum tablolarını tek tek saymaz; üst yorumlardaki grupları özetler.
