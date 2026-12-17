# `src/engine/core/udpdpi.c`

**Özet:** UDP yük sınıflayıcıları (QUIC Initial, Discord ses keşfi, STUN), WinDivert UDP filtre parçası, akış başına sınırlı tablo ve IPv4+UDP sahte datagram üreticisi.

- **Katman:** motor çekirdeği (Shroudly, MIT)
- **Saf mı:** evet (Win32 yok), birim testi var
- **Başlık/eş dosya:** `udpdpi.h`

Kaynak: Shroudly (MIT), başlıkta belirtilir; `TurkishDPI:` işaretli değişiklik yoktur.

## Ne yapar
- `quic_is_initial`: uzun başlık biti (0x80) ve sürüm v1 (0x00000001), v2 (0x6b3343cf) ya da taslak (0xff0000xx); sürüm 0 (sürüm müzakeresi) hariç.
- `discord_is_ip_discovery`: tam 74 bayt, `00 01 00 46`. `stun_is_binding_request`: `00 01`, sihirli çerez `0x2112A442` 4. bayttan, mesaj uzunluğu 4'ün katı ve datagrama sığar. `udp_is_discord_voice` ikisinden biri. `discord_voice_port`: >= 50000, 3478 ya da 19302-19309.
- `udp_windivert_clause(buf, cap, quic, voice, how)`: filtrenin UDP parçası; `UDP_PREFILTER_PAYLOAD` ile yük baytı koşulları, `UDP_PREFILTER_PORTS` ile yalnızca portlar. Hiçbir özellik açık değilse "" ve 0; sığmazsa "" ve -1.
- `udp_flow_note`: 256 yuvalı tablo; bir akışın ilk `UDP_FLOW_FIRST_N` (2) datagramı `UDP_FLOW_EXPIRE_MS` (10 sn) içinde 1 döner, sonrası 0; dolunca en eski yuva atılır.
- `udp_build_decoy`: geçerli IPv4 ve UDP sağlama toplamlı, düşük TTL'li, DF bayraklı, xorshift32 gürültü yüklü sahte datagram (toplam 1500 baytı aşarsa 0).

## Bağlantılar
- **Kullandıkları:** standart C.
- **Kullananlar:** `policy.c` (`udp_windivert_clause`), `decide.c` (`quic_is_initial`, `udp_is_discord_voice`, `discord_voice_port`, `udp_flow_*`, `udp_build_decoy`).
- **Testleri:** `tests/core/test_udpdpi.c`, `tests/policy_test.c` (build-tests.sh listesinde); fuzz: `tests/fuzz/fuzz_udpdpi.c`.

## Dikkat
- Yalnızca IPv4 sahte datagram üretilir (`udp_build_decoy`); Discord ses sahtesi IPv4'tür.
- `udp_flow_note` saatin 32 bitlik farkını kullanır (taşmaya dayanıklı).
