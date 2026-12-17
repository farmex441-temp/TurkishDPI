# `src/app/diag.h`

**Özet:** Bir site neden açılmıyor sorusunun platformdan bağımsız bildirimi: probe'ların topladığı olgular (`diag_facts_t`), karar türleri (`diag_t`) ve HTTPS sonuç sınıfları (`diag_https_t`).

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (sistem çağrısı yok, birim testi var)
- **Başlık/eş dosya:** `diag.c`

## Ne yapar
- `diag_facts_t`: `sys_n`/`sys_bogus` (ağın kendi çözücüsünün A kayıtları ve bunlardan sahte/engel sayfası olanlar), `clean_n` (temiz çözücü), `tcp_tried`/`tcp_ok` (443'e TCP denemeleri), `https_ok`, ve 2.2.0'da eklenen `https_fail` (`diag_https_t`) ile `cert_flags` (`DIAG_CERT_*`).
- `diag_t`: `DIAG_OK`, `DIAG_NO_DNS`, `DIAG_DNS_POISON`, `DIAG_TLS_BLOCK`, `DIAG_IP_BLOCK`, `DIAG_CERT`.
- `diag_https_t`: `DIAG_HTTPS_OK/CERT/RESET/TIMEOUT/CONNECT/NAME/OTHER`.
- `DIAG_CERT_*` bitleri WinHTTP'nin `WINHTTP_CALLBACK_STATUS_FLAG_*` değerleriyle aynıdır (tablo kayması olmasın diye).
- Karar sırası (ilk eşleşen kazanır): HTTPS açık -> `OK`; hiçbir çözücü yanıt vermedi -> `NO_DNS`; gerçek adreslere TCP denendi, hiçbiri almadı -> `IP_BLOCK`; ağın çözücüsü yalan söylüyor -> `DNS_POISON`; sertifika reddi -> `CERT`; geri kalan -> `TLS_BLOCK`. DNS zehirlenmesi sertifika kontrolünden **önce** karara bağlanır.

## Önemli işlevler ve veriler
- `diag_classify`, `diag_bypassable` (yalnızca `DNS_POISON`, `TLS_BLOCK`, `CERT` için 1), `diag_code`, `diag_https_class`, `diag_https_code`.

## Bağlantılar
- **Kullandıkları:** yok.
- **Kullananlar:** `probe.h`/`probe.c` (olguları toplar), `netkind.h`, `report.c`, `ui.c`, `ctlrules.c`, `tests/diag_test.c`, `tests/fuzz/fuzz_diag.c`.
- **Testleri:** `tests/diag_test.c` (`diag_test`), `tests/fuzz/fuzz_diag.c`.

## Dikkat
Özel bir tuzak yok; sertifika bit değerleri WinHTTP ile eşleşmek zorundadır.
