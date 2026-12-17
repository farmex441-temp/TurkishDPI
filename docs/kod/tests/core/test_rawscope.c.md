# `tests/core/test_rawscope.c`

**Özet:** `src/engine/core/rawscope.c` için birim testi: motorun hangi hedeflere dokunabileceği, dokunulan/decoy'suz tablolar, TLS kayıt sınıflandırıcı ve decoy'un el sıkışmaya zarar verdiğinin işaretleri.

- **Katman:** birim testi (motor çekirdeği, Shroudly MIT)
- **Saf mı:** evet (soket yok, ASan altında koşar)
- **Başlık/eş dosya:** `src/engine/core/rawscope.h`

## Vaka grupları
- `test_scope4` / `test_scope6`: yerel/özel/özel amaçlı IPv4 aralıklarının her kenarı ve yanındaki genel adresler (dokümantasyon aralıkları yerel değildir), IPv6 aralıkları ve IPv4-eşlemeli adresler.
- `test_touched`, `test_touched_within`: yakın zamanda desync edilmiş adresler tablosu (hiç desync edilmemiş sunucudan gelen RST geçer, süre dolumu, tazeleme, dolu tablo en eskiyi yeniden kullanır, IPv4/IPv6 ayrı).
- `test_nodecoy_table`: decoy'suz tablo ve süre dolumu.
- `test_tls_kind`: TLS kayıt sınıflandırıcı.
- `test_decoy_hurt`, `test_decoy_hurt_more`: decoy'un zarar verdiği işaretler ve sayılmaması gerekenler (sağlıklı akışta geç `close_notify`, başka akış, çok geç).
- `test_stats`: `raw_stats` satırı.

## Derleme ve çalıştırma
Otomatik listede: `test_rawscope|tests/core/test_rawscope.c $CORE|-Isrc/engine/core`. Ubuntu ASan/UBSan işinde de koşar. Hata sayısı ve kontrol sayısı tutulur (`CHECK`).

## Bağlantılar
- **Kullandıkları:** `src/engine/core/rawscope.c`.
- **Testleri:** fuzz karşılığı `tests/fuzz/fuzz_rawscope.c`.

## Dikkat
Dosya ~26 KB; sayfa başlık yorumu ve işlev adlarına dayanır.
