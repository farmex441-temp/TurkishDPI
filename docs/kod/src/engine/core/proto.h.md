# `src/engine/core/proto.h`

**Özet:** `proto.c` arayüzü: ilk yükü inceleme ve sahte ad işlevleri.

- **Katman:** motor çekirdeği (Shroudly, MIT)
- **Saf mı:** evet
- **Başlık/eş dosya:** `proto.c`

Kaynak: Shroudly (MIT), başlıkta belirtilir; `TurkishDPI:` işaretli değişiklik yoktur.

## Ne yapar
- `proto_kind` (`PROTO_UNKNOWN`, `PROTO_TLS`, `PROTO_HTTP`) ve `proto_info`: `kind`, `host_off` / `host_len` (TLS'te SNI, HTTP'de Host değeri; yoksa -1), `http_hdr_off`, `tls_record_total`, `host[256]`.
- `tls_expected_len`, `proto_inspect`, `http_is_request`.
- Sahte adlar: `PROTO_DECOY_NAMES` = 8; `proto_decoy_name_add` (0 eklendi, -1 geçersiz/dolu), `proto_decoy_names_reset`, `proto_decoy_name_count`, `proto_decoy_rename` (ad değişimi + TLS uzunluklarının yeniden yazımı; sonuç uzunluğu ya da 0), `proto_decoy_fill` (uzunluğu koruyan).
- Başlık yorumu amacı anlatır: yalnızca kendi listesindeki adlara izin veren (beyaz liste) ağlarda karıştırılmış ad da engellenir; orada sahte pakette ağın izin verdiği bir ad taşınmalıdır. Sahte paket yine sunucuya ulaşmaz (düşük TTL, bozuk sağlama toplamı).

## Bağlantılar
- **Kullandıkları:** `stddef.h`, `stdint.h`.
- **Kullananlar:** `decide.c`, `desync.c`, `engine.c`, `engine_args.c`, `filtercase.c`.
- **Testleri:** `tests/core/test_proto.c`.

## Dikkat
Özel bir tuzak yok.
