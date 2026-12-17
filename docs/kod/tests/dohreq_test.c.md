# `tests/dohreq_test.c`

**Özet:** M1'in WinHTTP yarısını (`src/app/dohreq.c`) `127.0.0.1` üzerindeki düz HTTP sahte sunucusuna karşı sınayan test; ağa çıkmaz, sertifika kurmaz.

- **Katman:** birim testi
- **Saf mı:** hayır (Winsock + WinHTTP, loopback soket)
- **Başlık/eş dosya:** `dohreq.h`, `dohm.h`

## Ne yapar
Test içinde `srv_t` ile bir sahte sunucu çalışır; kipler: `SV_OK`, `SV_500`, `SV_BIG`, `SV_BIG_CHUNKED`, `SV_EXACT_CAP`, `SV_LIE`, `SV_FORGED`, `SV_CTYPE`, `SV_HOLD`, `SV_SLOW_OK`. Sunucu aldığı isteği ve her baytı kaydeder.

## Vaka grupları
- `test_request_shape`: `POST /dns-query`, `Content-Type` ve `Accept` `application/dns-message`, sabit sorgu (id 0, discord.com, A, RD, EDNS yok), çerez/yetki/vekil başlığı yok.
- `test_responses`: 200 + geçerli yanıt = ok; 500 = http; 4097 baytlık gövde (Content-Length ya da chunked) = size; tam 4096 = ok; Content-Length'in iddia ettiğinden az gönderim = malformed; engel sayfası yanıtı = forged; yanlış Content-Type tek başına sonucu değiştirmez.
- `test_deadline_cancel`, `test_cancel`: hiç yanıt vermeyen sunucu süre sonunda `timeout`; iptal sinyali milisaniyeler içinde `cancel`.
- `test_parallel`: iki paralel istek tek süre sınırını paylaşır.
- `test_abort_in_callback`: düz HTTP uç noktasında ad denetimiyle sertifika yoktur, geri çağrı isteği kapatır, sunucu SIFIR bayt alır.
- `test_https_needs_name`: denetlenecek adı olmayan HTTPS bağlantıdan önce reddedilir.
- `test_early_failure_frees`: erken hatada bağlam serbest kalır; sonda `live_drain()` ile `dohreq_test_live()` sıfır olmalıdır.

## Derleme ve çalıştırma
Otomatik listede VAR (`.github/scripts/build-tests.sh`): kaynaklar `dohreq.c dohm.c probe.c dnswire.c sysdll.c diag.c netkind.c`, bayrak `-DDOHREQ_TEST_HOOKS`, kitaplıklar `-lws2_32 -ladvapi32`. MSVC komutu dosyanın ilk satırındadır. Çıktı: `dohreq_test: N checks, M failures`; hata varsa çıkış kodu 1. Özel bağımsız değişken yok.

## Bağlantılar
- **Kullandıkları:** `src/app/dohreq.c` (test kancalarıyla), `dohm.c`, `probe.c`, `dnswire.c`, `sysdll.c`, `diag.c`, `netkind.c`.
- **Kullananlar:** yok.
- **Yakın araç:** `tests/doh_probe.c` (gerçek uç noktalar, elle).

## Dikkat
Gerçek TLS yolu burada denenmez; yalnızca düz HTTP ve geri çağrının iptali. Windows'a özgüdür, Linux ASan işinde çalışmaz.
