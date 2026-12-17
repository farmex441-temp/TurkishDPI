# `tests/core/test_proto.c`

**Özet:** `src/engine/core/proto.c` için Shroudly'den gelen birim testi: TLS ClientHello SNI ve HTTP Host ayrıştırması ile decoy ad yeniden yazımı.

- **Katman:** birim testi (motor çekirdeği, Shroudly MIT; başlıkta atıf var)
- **Saf mı:** evet
- **Başlık/eş dosya:** `src/engine/core/proto.h`

## Vaka grupları (`main` sırasıyla)
- `test_tls_sni`: `make_ch` ile elle kurulan ClientHello'dan SNI çıkarma.
- `test_tls_expected_len`: `tls_expected_len` kuralları.
- `test_http_host`, `test_http_not_xforward` (`X-Forwarded-Host` Host sayılmaz), `test_http_port_strip` (port atılır).
- `test_truncated_tls`: kesik ClientHello.
- `test_large_hello_name_later`: büyük ClientHello'da ad ilk segmentte değil, sonradan.
- `test_decoy_names`: en çok sekiz ad kaydı, büyük/küçük harf, yalnız alan adları; `proto_decoy_rename` boyu korur, adı geçerli bir ad olarak değiştirir.
Başarıda "ALL TESTS PASSED" yazar ve 0 döner; yoksa "N TEST(S) FAILED" ve 1.

## Derleme ve çalıştırma
Otomatik listede: `test_proto|tests/core/test_proto.c $CORE|-Isrc/engine/core` (`$CORE` = `proto.c tcpdpi.c udpdpi.c rawscope.c`). Ubuntu ASan/UBSan işinde de koşar.

## Bağlantılar
- **Kullandıkları:** `src/engine/core/proto.c`.
- **Testleri:** fuzz karşılığı `tests/fuzz/fuzz_proto.c`.

## Dikkat
Özel bir tuzak yok.
