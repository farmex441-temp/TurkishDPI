# `src/app/dohreq.c`

**Özet:** M1'in iki DoH POST isteğini WinHTTP ile gönderir: sertifika adını gönderimden önce denetler, yanıtı 4096+1 bayta kadar okur, tek bir son tarih ve iptal sinyaliyle sınırlar.

- **Katman:** uygulama
- **Saf mı:** hayır (WinHTTP, `sysdll`, `probe` iptal olayı)
- **Başlık/eş dosya:** `dohreq.h`

## Ne yapar
- `post_until` (statik): `https://<IP>/dns-query` adresine `Content-Type`/`Accept: application/dns-message` ile `dnsw_build_query`'nin sabit sorgusunu (id 0, A, RD) POST eder. Genel bir kullanıcı ajanı kullanılır (TurkishDPI adı geçmez); proxy yok, yönlendirme yok, çerez yok, `AUTOLOGON_SECURITY_LEVEL_HIGH`, keep-alive kapalı, Windows 7/8.0'da `sysdll_winhttp_tls`.
- `status_cb`: `SENDING_REQUEST` anında sunucu sertifikasını (`WINHTTP_OPTION_SERVER_CERT_CONTEXT`) okur, `dohm_cert_name_ok` ile `cert_name`'e karşı denetler; uymazsa (ya da sertifika okunamazsa) istek tutacağı hemen kapatılır ve sorgu hiç gönderilmez (`DOHM_NAME`, okunamayan sertifika için `DOHM_LOCAL`). Ayrıca `SECURE_FAILURE` bitlerini toplar, tamamlanma olaylarını `state`'e yansıtır.
- Bellek yönetimi: bağlam (`dctx_t`) yığında değil heap'te, referans sayımlı (biri çalışan iş parçacığı, biri WinHTTP'nin `HANDLE_CLOSING` ile bıraktığı). İstek tutacağını `InterlockedExchangePointer` ile alan kapatır: tam bir kez kapanır.
- `wait_state`/`wait_read`: son tarih ve `probe_cancel_event()` birlikte beklenir; kilitleyen WinHTTP çağrısı yoktur.
- Gönderimden önceki her hata `DOHM_LOCAL` sayılır (ağ trafiği oluşmadı); gönderimden sonrası `dohm_map_error`'dan geçer; son tarih ile iptal çakışırsa `DOHM_CANCEL`.
- `dohreq_measure`: her uç için bir iş parçacığı (başlatılamazsa aynı son tarihle sırayla), hepsi bitene kadar bekler.

## Bağlantılar
- **Kullandıkları:** `dohm.h` (kararlar), `dnswire.h` (sorgu), `probe.h` (`probe_cancel_event`, `probe_cancelled`, `PROBE_CANCELLED`), `sysdll.h` (`sysdll_init`, `sysdll_crypt32`, `sd_CertFreeCertificateContext`, `sysdll_winhttp_tls`), `syslib.h`.
- **Kullananlar:** `m1.c`; `tests/dohreq_test.c`, `tests/doh_probe.c`.
- **Testleri:** `tests/dohreq_test.c` (yalnızca 127.0.0.1 üzerinde düz HTTP sunucusuyla; TLS, sertifika ya da ağ gerekmez); elle araç: `tests/doh_probe.c`.

## Dikkat
- HTTPS isteği `cert_name` olmadan asla yapılmaz (`DOHM_TRUST`).
- Düz HTTP ve `cert_name != NULL` birleşiminde denetim çalışır ve başarısız olur: sahte sunucuda "iptal gönderimi durdurur" göstermek için bilinçlidir.
- `sd_CertFreeCertificateContext` ve crypt32, `sysdll` üzerinden çalışma zamanında çözülür (statik içe aktarma kuralı).
