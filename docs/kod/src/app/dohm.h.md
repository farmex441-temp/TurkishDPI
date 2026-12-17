# `src/app/dohm.h`

**Özet:** M1'in (şifreli DNS ölçümü) saf karar kuralları için bildirim: 24 saat kuralı, iletişim kapısı, sonuç katlama, WinHTTP hatasını nedene çevirme, yanıt doğrulama ve sertifika ad denetimi.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (Win32, G/Ç ve global yok)
- **Başlık/eş dosya:** `dohm.c`; WinHTTP yarısı `dohreq.c`, uygulama yapıştırıcısı `m1.c`

## Ne yapar
M1, ağ başına yalnızca tanı raporu için iki değer kaydeder: `udp_clean_ok` (bir temiz UDP çözücü doğru yanıt verdi mi) ve `doh_ok` (günde en çok bir kez, `discord.com` için Cloudflare `https://1.1.1.1/dns-query` ya da Google `https://8.8.8.8/dns-query` DoH POST'u geçerli yanıt verdi mi). Üç durumlu değerler: `DOHM_TRI_UNKNOWN/NO/YES`.
- Sabitler: `DOHM_QNAME` `discord.com`, `DOHM_BODY_CAP` 4096, `DOHM_DEADLINE_MS` 3000 (iki istek birlikte), `DOHM_INTERVAL_S` 24 saat, `DOHM_RETRY_S` 1 saat.
- `dohm_why_t`: bir temasın neden öyle bittiği (`DOHM_OK`, `CONNECT`, `TIMEOUT`, `TRUST`, `NAME`, `DATE`, `HTTP`, `SIZE`, `MALFORMED`, `FORGED`, `CANCEL`, `LOCAL`); `dohm_why_code` günlük adlarını verir.

## Önemli işlevler ve veriler
- `dohm_due(now_s, have, last_s)`: saklı zaman yoksa, gelecekteyse (saat geri alındı) ya da 24 saat geçtiyse 1.
- `dohm_should_contact(dohm_gate_t*)`: yedi koşulun hepsi gerekir (`enabled` = ini `DohMeasure`, `gate_ok`, `!parental`, `net_known`, `route`, `due`, `can_store`).
- `dohm_fold`, `dohm_outcome` (`dohm_outcome_t`: `store`, `doh`, `dm_s`, `streak`): iptal -> kayıt yok ama bir saat sonrası için `dm`; bir taraf OK -> YES; `LOCAL` -> UNKNOWN; yalnızca zaman aşımı -> ilk seferde UNKNOWN + bir saat sonra yeniden, art arda ikincide NO; kesin hata -> NO.
- `dohm_retry_stamp`, `dohm_parse_time`, `dohm_udp_tri`.
- `dohm_map_error(err, secflags)`: WinHTTP hatası -> neden (sertifika sorunları `TRUST`, tarih sorunu `DATE`, `12002` `TIMEOUT`, `12017` `CANCEL`, geri kalan `CONNECT`).
- `dohm_check_response(status, body, len)`: sıra durum (200 değilse `HTTP`), boyut (`> 4096` ise `SIZE`), sonra `dnsw_check_answer`.
- `dohm_ctype_ok`: yalnızca bilgi amaçlı `application/dns-message` denetimi.
- `dohm_cert_name_ok(der, len, want)` ve `dohm_name_match`: DER'i ileri yönlü, özyinelemesiz okuyan sertifika **ad** denetimi (SAN `dNSName` karar verir; joker yalnızca en soldaki tam etiket ve en az iki etiket kalmalı; SAN uzantısı yoksa tek CN; iki SAN uzantısı asla eşleşmez).

## Bağlantılar
- **Kullandıkları:** `dnswire.h` (`dnsw_check_answer`), `<stddef.h>`.
- **Kullananlar:** `dohm.c`, `dohreq.h`/`dohreq.c`, `m1.c`, `tests/m1_test.c`, `tests/fuzz/fuzz_dnswire.c`.
- **Testleri:** `tests/m1_test.c` (`m1_test`).

## Dikkat
Güven zinciri ve tarih denetimi WinHTTP'ye aittir ve gevşetilmez; yalnızca ad denetimi (IP değişmezine bağlanıldığı için) burada, bu işlevle yapılır.
