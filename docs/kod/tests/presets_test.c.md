# `tests/presets_test.c`

**Özet:** `src/app/presets.h` içindeki her strateji ön ayarını, her temiz DNS sunucusuyla, motorun argüman çözücüsünden ve filtre üreticisinden geçirip filtre metnini ve paket sınıfı tüketicilerini WinDivert olmadan sınayan birim testi.

- **Katman:** birim testi (motor + uygulama ön ayarları)
- **Saf mı:** evet (WinDivert.dll gerekmez)
- **Başlık/eş dosya:** `src/app/presets.h`, `src/engine/engine_args.c`, `filtercase.c`, `decide.c`, `tests/filtereval.h`

## Ne yapar
Uygulamanın `build_args` işlevinin bir KOPYASINI tutar (`engine_proc.c`'dekiyle uyumlu tutulmalı).
`test_app_source` kopyanın sabit parçalarını uygulama kaynağında arar; değişirse test düşer
(yalnızca depo kökünden çalışırken). `{DNS}` yer tutucusu her sunucu için doldurulur, hibrit DNS ve ödeme
koruması açık/kapalı bileşimleriyle `engine_args_parse` ve `policy_build_filter` çalışır.

## Test grupları
- `test_placeholder`, `test_app_source`: yer tutucu ve kopya eşliği.
- `test_presets`: her ön ayar ayrıştırılır, filtre sığar; hangi paket sınıfının yönlendirildiği tablosu raporda yazılır.
- `test_parser`: ayrıştırıcı hataları.
- `test_addresses`: adres biçimleri (IPv6'ya IPv4 kuyruğu girilmez; 2.0.2'de hata 87).
- `test_filter_text`: `filtereval.h` ile filtre METNİ her `filtercase` paketi üzerinde değerlendirilir ve `filtercase_expected` ile uyuşmalı; değerlendiricinin kendisi, kasıtlı bozulmuş cümleleri yakaladığı gösterilerek sınanır.
- `test_consumers`: bir sınıf ancak onu tüketen bir şey varsa yönlendirilir; `decide_packet` aynı akışı tüm paketlerle ve yalnız filtrenin yönlendirdikleriyle çalıştırır, kararlar ve baytlar aynı olmalı.

## Derleme ve çalıştırma
- Otomatik listede: `presets_test`; kaynaklar `engine_args.c policy.c filtercase.c decide.c desync.c` + `$CORE`, bayraklar `-Isrc/engine -Isrc/engine/core -Isrc/app -Itests`.
- Başlık yorumunda gcc komutu vardır (`-lws2_32` ile). `--engine --check-args` (smoke.ps1) aynı satırları gerçek WinDivert filtre derleyicisinden geçirir.

## Dikkat
Bu sayfa dosyanın tamamı okunarak yazılmadı; başlık yorumları, işlev listesi ve `main` okundu.
