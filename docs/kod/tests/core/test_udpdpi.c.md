# `tests/core/test_udpdpi.c`

**Özet:** `src/engine/core/udpdpi.c` için birim testi: QUIC Initial, Discord IP keşfi ve STUN sınıflandırıcıları, port yardımcıları, akış tablosu, IPv4+UDP decoy kurucu ve WinDivert ön süzgeç cümleleri.

- **Katman:** birim testi (motor çekirdeği, Shroudly MIT)
- **Saf mı:** evet
- **Başlık/eş dosya:** `src/engine/core/udpdpi.h`

## Vaka grupları (`main`)
- `test_quic`: QUIC v1 uzun başlık ve diğer sürümler/biçimler.
- `test_discord`: Discord IP keşfi paketi.
- `test_stun`: STUN Binding isteği.
- `test_ports`: port yardımcıları.
- `test_flow`: akış tablosu.
- `test_builder`: decoy datagram kurucu; bağımsız `verify_csum` ile IPv4 ve UDP sağlama toplamları doğrulanır.
- `test_prefilters`: çekirdek ön süzgeç (WinDivert cümlesi) kurulumu.
Başarısızlıkta `FAIL dosya:satır` yazılır.

## Derleme ve çalıştırma
Otomatik listede: `test_udpdpi|tests/core/test_udpdpi.c $CORE|-Isrc/engine/core`. Ubuntu ASan/UBSan işinde de koşar.

## Bağlantılar
- **Kullandıkları:** `src/engine/core/udpdpi.c`.
- **Testleri:** fuzz karşılığı `tests/fuzz/fuzz_udpdpi.c`; `tests/policy_test.c` de `udpdpi.c`'yi bağlar.

## Dikkat
Özel bir tuzak yok.
