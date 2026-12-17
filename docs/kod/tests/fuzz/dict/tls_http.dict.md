# `tests/fuzz/dict/tls_http.dict`

**Özet:** TLS ClientHello ve HTTP istek parçalarını içeren libFuzzer sözlüğü.

- **Katman:** fuzz
- **Saf mı:** evet (yalnızca veri)
- **Başlık/eş dosya:** `tests/fuzz/targets.txt`

## Ne yapar
libFuzzer jeton listesi: TLS kayıt başlıkları (`\x16\x03\x01`, `\x16\x03\x03`), ClientHello türü, SNI uzantı ve ana makine baytları, uyarı ve ChangeCipherSpec kayıtları, `GET / HTTP/1.1`, `POST `, `Host: ` ve çift CRLF dizileri, `.com` ve `discord.com` adları. CR LF `\x0d\x0a` olarak yazılmıştır.

## Bağlantılar
- **Kullananlar:** `tests/fuzz/targets.txt` içinde `tls_http.dict` sütunu olan hedefler (örn. `fuzz_proto`, `fuzz_desync`).

## Dikkat
libFuzzer yalnızca `\\`, `\"` ve `\xHH` kaçışlarını bilir; bu yüzden CR LF onaltılık yazılır.
