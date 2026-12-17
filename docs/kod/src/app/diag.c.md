# `src/app/diag.c`

**Özet:** Site tanı kararının (`diag_classify`) ve WinHTTP hata kodundan HTTPS sonuç sınıfına çevirmenin (`diag_https_class`) uygulaması; Windows başlığı içermez.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet
- **Başlık/eş dosya:** `diag.h`

## Ne yapar
- `diag_classify`: `diag.h`'taki sıraya göre tek bir `diag_t` verir (OK, NO_DNS, IP_BLOCK, DNS_POISON, CERT, TLS_BLOCK).
- `diag_bypassable`: DPI stratejisini değiştirmenin işe yarayabileceği kararlar (`DNS_POISON`, `TLS_BLOCK`, `CERT`).
- `diag_https_class(err, secure_flags, cert_flags)`: WinHTTP hata numaralarını (`12002` zaman aşımı, `12007` ad çözülemedi, `12029` bağlanamadı, `12030`/`12157`/`12175` kanal/bağlantı hataları, sertifika hataları) elle yazılmış sabitlerle `diag_https_t`'ye çevirir. Yalnızca sertifika nedenleri `DIAG_HTTPS_CERT` yapar; sertifika bitleri başka bir hatayla birlikte gelirse sertifika kararı sayılmaz. Yalnızca `SECURITY_CHANNEL_ERROR` taşıyan güvenli hata `DIAG_HTTPS_RESET` olur (enjekte edilmiş sıfırlama böyle görünür).
- `diag_code`, `diag_https_code`: günlük için kararlı kısa adlar (`ok`, `no_dns`, `dns_poison`, `tls_block`, `ip_block`, `cert` / `ok`, `cert`, `reset`, `timeout`, `connect`, `name`, `other`).

## Bağlantılar
- **Kullandıkları:** yalnızca `diag.h`.
- **Kullananlar:** `probe.c` (olgu toplama ve HTTPS sınıflama), `report.c`, `netkind.c`, `ui.c`; testler için `tests/report_test.c` ve `probe_loop_test` de derlemeye alır.
- **Testleri:** `tests/diag_test.c`; fuzz: `tests/fuzz/fuzz_diag.c`.

## Dikkat
WinHTTP numaraları sistem başlığı dahil edilmediği için kodda elle yazılıdır (`W_*` makroları); WinHTTP sabitleri değişmez ama yeni bir hata eklenecekse buraya elle eklenmelidir.
