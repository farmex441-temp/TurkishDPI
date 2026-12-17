# `src/app/dohreq.h`

**Özet:** M1'in iki DoH isteğinin (WinHTTP yarısı) bildirimi: uç nokta tanımı, sonuç yapısı ve bir ya da iki isteği tek bir son tarihle paralel çalıştıran işlevler.

- **Katman:** uygulama
- **Saf mı:** hayır (`windows.h`, WinHTTP)
- **Başlık/eş dosya:** `dohreq.c`; kararlar `dohm.h`

## Ne yapar
- `dohreq_ep_t`: `host` (IP değişmezi, örn. `1.1.1.1`), `port` (0 = 443/80), `secure` (1 = HTTPS; 0 yalnızca loopback sahte sunucu ve testler için), `cert_name` (sertifikanın taşıması gereken ad; HTTPS için zorunlu).
- `DOHREQ_EP[2]`: iki M1 ucu, sırayla Cloudflare (`1.1.1.1`, `cloudflare-dns.com`) ve Google (`8.8.8.8`, `dns.google`).
- `dohreq_result_t`: `why`, `tls_ms`, `total_ms`, `reached_send`, `cert_read`, `name_ok`, `aborted`, `err`, `secflags`, `status`, `ctype_ok`, `body_len`.
- `dohreq_post(ep, total_ms, out)`: tek POST; `out` her zaman doldurulur. `sysdll_init` kendisi çağrılır (yüklenemezse `why = local`).
- `dohreq_measure(ep, n, total_ms, out)`: en çok 2 istek paralel, tek son tarih; iptal sinyali gelirse `PROBE_CANCELLED` döner (hiçbir şey kaydedilmemeli). Döndüğünde başlattığı tüm iş parçacıkları bitmiştir.
- `dohreq_test_live()` ve (`-DDOHREQ_TEST_HOOKS` ile) `dohreq_test_fail_secflags()`: yalnızca testler için.

## Bağlantılar
- **Kullandıkları:** `dohm.h`, `windows.h`.
- **Kullananlar:** `dohreq.c`, `m1.c` (`dohreq_measure` çağırır), `tests/dohreq_test.c`, `tests/doh_probe.c`.
- **Testleri:** `tests/dohreq_test.c` (`dohreq_test`, `-DDOHREQ_TEST_HOOKS` ile derlenir).

## Dikkat
Başlıktaki tasarım yorumuna göre istek, `probe.c`'nin `req_run`'ı gibi yapılır: System32'den WinHTTP, asenkron, proxy yok, yönlendirme yok, çerez yok, keep-alive kapalı. Yalnızca `SECURITY_FLAG_IGNORE_CERT_CN_INVALID` ayarlanır; ad denetimini `dohm_cert_name_ok` yapar.
