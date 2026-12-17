# `src/app/TurkishDPI.exe.manifest`

**Özet:** `TurkishDPI.exe` içine gömülen uygulama bildirimi (manifest): yönetici yetkisi ister, Windows 7-11 uyumluluğunu bildirir, ekranı DPI duyarlı yapar ve Common Controls 6 kullanır.

- **Katman:** uygulama (kaynak/derleme verisi)
- **Saf mı:** hayır (XML; kodu yok)
- **Başlık/eş dosya:** `TurkishDPI.rc` (`1 24 "TurkishDPI.exe.manifest"` satırıyla exe'ye gömer)

## Ne yapar
- `requestedExecutionLevel level="requireAdministrator"` (`uiAccess="false"`): exe her açılışta UAC yükseltmesi ister. WinDivert sürücüsü ve motor için gerekli; motor alt süreci (`--engine`) de aynı exe olduğundan aynı manifesti taşır.
- `compatibility` bölümü dört `supportedOS` kimliği bildirir (Windows 7, 8, 8.1, 10/11 kimlikleri). Böylece Windows uyumluluk katmanı exe'yi eski sürüm gibi göstermez.
- `dpiAware` = `true/pm` ve `dpiAwareness` = `PerMonitorV2`: pencere her monitörün DPI'ında kendisi çizilir, Windows bulanık büyütme yapmaz; `ui.c` `WM_DPICHANGED` ve `GetDpiForWindow` ile ölçeklemeyi kendisi yönetir.
- `Microsoft.Windows.Common-Controls` 6.0.0.0 bağımlılığı: düğmeler ve diğer denetimler görsel stilli (v6) gelir; arayüzdeki sahip-çizimli BUTTON denetimleri buna dayanır.
- `assemblyIdentity` adı `TurkishDPI`, sürümü `1.0.0.0` (uygulama sürümüyle ilgisi yok; sürüm `version.h` ve `.rc` içindeki VERSIONINFO'dadır).

## Önemli işlevler ve veriler
Kod yok. Önemli olan tek şey yükseltme düzeyi: `--ui-preview` geliştirici aracı bunu `__COMPAT_LAYER=RunAsInvoker` ile atlayarak yönetici olmadan çalışır (CLAUDE.md'ye göre).

## Bağlantılar
- **Kullandıkları:** yok.
- **Kullananlar:** `TurkishDPI.rc` (kaynak olarak gömer); `Makefile` içindeki `res.o` kuralı bu dosyaya da bağlıdır, bildirim değişince kaynak yeniden derlenir.
- **Testleri:** birim testi yok; exe'nin gerçekten yönetici istediği elle (UAC istemi) görülür.

## Dikkat
- Bildirimi `requireAdministrator`dan düşürmek uygulamayı bozar (sürücü açılmaz); güvenlik modeli de (yönetici-sahipli veri klasörü) yükseltilmiş çalışmaya dayanır.
- Adı `update`, `install`, `setup`, `patch` içeren, bildirimsiz 32 bit exe'lerin yükseltme istemesi kuralı yalnızca test exe'leri içindir; bu dosya gerçek exe'yi bildirimli yapar.
