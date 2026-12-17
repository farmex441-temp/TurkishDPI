# `src/app/report.c`

**Özet:** Tanı raporunun gövdesini sabit tablolar ve kovalarla kurar, çıktıyı anonimlik filtresinden (`report_selfcheck`) geçirir; geçmezse sabit yedek rapor verir.

- **Katman:** uygulama (saf mantık, GCC/clang/MSVC'de derlenir)
- **Saf mı:** evet
- **Başlık/eş dosya:** `report.h`

## Ne yapar
- `build_body` raporu bölüm bölüm basar: "Sistem", "Durum", "Ağ türü" ve devamı. Basılan her şey sabit bir sözcük, bizim tablo adımız ya da önce kırpılmış bir sayıdır; hiçbir girdi baytı metin olarak çıktıya ulaşmaz.
- Tablolar: `T_ARCH`, `T_STATE`, `T_MODE`, `T_CAPTIVE`, `T_CLOCK`, `T_ROOT`, `T_CLASS`, `T_RESULT`, `T_OUTCOME`, `T_TRI`, `DRIVER_CODES` (listede olmayan sürücü hata kodu `"diger"` olur).
- Kova yardımcıları: `count_bucket`, `speed_bucket`, `age_bucket`, `few_bucket`, `rescan_bucket`, `watch_bucket`, `traffic_bucket`, `hops_bucket`; `pick` ve `clampl` tablo ve aralık dışını `"?"`/kırpma ile ele alır.
- `report_selfcheck`: satır satır bayt izni (`[A-Za-z0-9 ._+<>()=,:%?-]`, CR LF ve başlıklardaki on iki Türkçe harf), `\` ve `@`, `://`, sayı grupları, MAC/IPv6 parçası, uzun rakam dizisi, sunucu adı biçimi, "tuhaf" sembol (8+ karakterli onaltılık vb.), kontrol karakteri, azami satır uzunluğu (`REPORT_LINE_MAX` = 78).
- `report_build`: önce `full[REPORT_MAX]`'e basar; taşma ya da filtre başarısızlığı varsa `build_fallback` ("rapor üretilemedi"); `cap` küçükse son tam CR LF'de keser ve "(rapor burada kesildi)" satırı ekler.
- `report_rescan_counts`: `origin` ve `continued` ile hangi taramanın sayılacağı.

## Bağlantılar
- **Kullandıkları:** `report.h`, `netkind.h` (`netkind_code`), `diag.h`, `learn.h` (`LEARN_CLASS_*`), `presets.h` (DNS çözücü sayısı için).
- **Kullananlar:** `src/app/app.c` (`report_in_t`'yi doldurur), `src/app/ui.c` (kopyalama düğmesi).
- **Testleri:** `tests/report_test.c` (`report_test|tests/report_test.c src/app/report.c src/app/netkind.c src/app/diag.c`).

## Dikkat
- Bu sayfa dosyanın tamamı okunarak yazılmadı; şu bölümler okundu: başlık, tablolar, `build_body`'nin ilk bölümleri ("Sistem", "Durum"), `report_build`. Filtre alt işlevlerinin gövdeleri (`has_number_chain`, `has_mac_or_v6`, `has_odd_token` ...) ve `build_body`'nin geri kalanı okunmadı.
- `report_in_t`'ye metin alanı eklemek anonimlik teminatını bozar; filtre buna güvenmemeli.
- Sürüm ve "windows:" satırlarında dördüncü bir nokta grubu eklemek raporun tamamını yedek metne düşürür.
