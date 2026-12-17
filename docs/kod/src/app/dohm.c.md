# `src/app/dohm.c`

**Özet:** `dohm.h`'teki M1 karar kurallarının uygulaması; ayrıca sertifika DER'ini okuyup DNS adına uyup uymadığını söyleyen küçük bir ayrıştırıcıyı içerir.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet
- **Başlık/eş dosya:** `dohm.h`

## Ne yapar
- Karar işlevleri kısa ve tablodur: `dohm_due`, `dohm_should_contact`, `dohm_parse_time` (1-20 rakam, 64 bite sığmalı), `dohm_fold`, `dohm_outcome`, `dohm_retry_stamp`, `dohm_udp_tri`, `dohm_map_error`, `dohm_check_response`, `dohm_ctype_ok`.
- `dohm_outcome`'ta seri (`streak`) 0/1'e kırpılır; zaman aşımı yüzünden `dm` bir saat sonra yeniden "due" olacak biçimde geriye çekilir (`dohm_retry_stamp`).
- `dohm_map_error`'da WinHTTP sabitleri (`12002`, `12017`, `12037` ... `12179`) ve `WINHTTP_CALLBACK_STATUS_FLAG_*` bitleri elle yazılmıştır, Windows başlığı kullanılmaz. Reddedilen zincir tarih sorununu bastırır.
- DER okuyucu (`tlv_next`, `tlv_want`): tek baytlık etiket, en çok 4 baytlık tanımlı uzunluk, her indeks `end`'e karşı denetlenir, özyineleme yok. `dohm_cert_name_ok` `tbsCertificate` içinde sürüm, seri, imza, düzenleyen, geçerlilik, özne, açık anahtar, benzersiz kimlikler ve `[3]` uzantılarını yürür; SAN OID'i `2.5.29.17`, CN OID'i `2.5.4.3`. Yalnızca ASCII `[A-Za-z0-9.-]` karakterleri eşleşir; gömülü NUL asla eşleşmez.
- `dohm_name_match`: joker `*.` yalnızca tam olarak tek, boş olmayan etiketi eşler ve sonda en az iki etiket ister; uzunluk 253'ü aşarsa reddeder.

## Bağlantılar
- **Kullandıkları:** `dohm.h`, `dnswire.h`, `<string.h>`.
- **Kullananlar:** `dohreq.c` (`dohm_cert_name_ok`, `dohm_check_response`, `dohm_map_error`, `dohm_ctype_ok`), `m1.c`.
- **Testleri:** `tests/m1_test.c` (`m1_test|tests/m1_test.c src/app/dohm.c src/app/dnswire.c|-Isrc/app -Itests`).

## Dikkat
DER ayrıştırıcı güvenlik açısından hassastır (ağ/sertifika verisi okur): değişiklikte `tests/m1_test.c` ve fuzz hedefi (`tests/fuzz/fuzz_dnswire.c` `dohm.h`'ı da içerir) çalıştırılmalıdır.
