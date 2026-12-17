# `src/engine/filtercase.c`

**Özet:** Motorun WinDivert filtresinin doğruluğunu sınamak için her paket sınıfından yapay paketler üretir ve verilen seçeneklerde filtrenin o paketi yakalayıp yakalamaması gerektiğini söyler.

- **Katman:** motor (doğrulama yardımcısı)
- **Saf mı:** evet (WinDivert/Win32 yok), birim testi var
- **Başlık/eş dosya:** `filtercase.h`

## Ne yapar
- `CASES[]` tablosu (her biri IPv4 ve IPv6 olarak üretilir; `filtercase_count()` = 2 x durum sayısı) şu sınıfları kapsar: 443'e giden TLS (ClientHello, ClientKeyExchange, uyarı, uygulama verisi, SYN, ACK), 80'e giden her HTTP yöntemi ve yakın-kaçırmalar (`GET`, `POST`, `PUT`, `HEAD`, `DELETE`, `OPTIONS`, `PATCH`, `TRACE`; kısa/yanlış yazılmış örnekler), 80'deki ClientHello, IPv4 parçaları, 443/80'den gelen SYN-ACK, TLS uyarısı, RST (sahte: küçük IP kimliği / sıfır akış etiketi; gerçek: büyük kimlik, DF+kimlik 0, yük taşıyan), yanlış IP uzunluk alanları (`IPLEN_*`), başka sunucu, UDP: QUIC Initial/kısa başlık, DNS sorgu/cevap, temiz çözümleyici cevabı, Discord ses keşfi ve STUN.
- `filtercase_build(i, env, buf, cap, info)`: durum `i`'yi baştan sona (IP + TCP/UDP başlığı + yük) kurar; temiz çözümleyici cevabı için `env`'de o ailenin çözümleyicisi yoksa 0 döner. `cap >= 1600` gerekir.
- `filtercase_expected(pkt, len, info, o)`: motorun gerçekten okuduğu şeye göre (`proto_inspect`, `tcpdpi_is_injected_rst4/6`, UDP yük koşulları) 1, 0 ya da `FILTERCASE_EITHER` döner. `FILTERCASE_EITHER`: motorun görse de görmese de paketi aynen geçirdiği durumlar (IPv4 parçaları, IP uzunluk alanı başlıkların altında ya da yakalamanın ötesinde); karşılaştırılmaz.

## Önemli işlevler ve veriler
- `filtercase_count`, `filtercase_build`, `filtercase_expected`.
- `hello()`: `example.com` adlı kısa bir ClientHello kurar. `payload()`: `PAY_*` türüne göre yük üretir.

## Bağlantılar
- **Kullandıkları:** `policy.h` (`policy_filter_opts`), `core/proto.h` (`proto_inspect`), `core/tcpdpi.h` (RST sınıflandırıcıları).
- **Kullananlar:** `engine.c` (`--check-args`, `check_filter()`: gerçek WinDivert.dll ile filtreyi değerlendirir), `tests/presets_test.c`.
- **Testleri:** `tests/presets_test.c` (DLL'siz; durumların kendisini denetler, build-tests.sh listesinde). DLL'li değerlendirme CI duman adımındaki `--engine --check-args` çalışmasıdır.

## Dikkat
- Filtre veya ayrıştırıcı kuralı (`policy.c`, `proto.c`, `tcpdpi.c`) değişirse buradaki beklentiler de güncellenmelidir; aksi halde `--check-args` çıkış kodu 5 verir.
- Durum adları `info->name` içinde 48 baytla sınırlıdır (sonuna ` (v4)` / ` (v6)` eklenir).
