# `src/engine/core/udpdpi.h`

**Özet:** `udpdpi.c` arayüzü: QUIC/Discord/STUN sınıflayıcıları, çekirdek ön süzgeç sabitleri, akış tablosu ve sahte UDP datagram üreticisi.

- **Katman:** motor çekirdeği (Shroudly, MIT)
- **Saf mı:** evet
- **Başlık/eş dosya:** `udpdpi.c`

Kaynak: Shroudly (MIT), başlıkta belirtilir; `TurkishDPI:` işaretli değişiklik yoktur.

## Ne yapar
- Bildirimler: `quic_is_initial`, `discord_is_ip_discovery`, `stun_is_binding_request`, `udp_is_discord_voice`, `discord_voice_port`, `udp_windivert_clause`, `udp_flow_init`, `udp_flow_note`, `udp_build_decoy`.
- Ön süzgeç gerekçesi (başlık yorumu): döngü yalnızca üç tür datagramla ilgilenir (443'te QUIC uzun başlık, ses keşfi isteği, STUN bağlama isteği); çağrının kendisi (RTP, DTLS, SRTP, QUIC kısa başlık) çekirdekte kalır ki kullanıcı sesinde boşluk olmasın. Çekirdek testi yalnızca ön süzgeçtir, karar sınıflayıcılardadır.
- Sabitler: `UDP_DISCOVERY_LEN` 74, `UDP_FLOW_MAX` 256, `UDP_FLOW_EXPIRE_MS` 10000, `UDP_FLOW_FIRST_N` 2, `UDP_PREFILTER_PORTS`/`UDP_PREFILTER_PAYLOAD`. `UDP_PORTS_IPT`, `UDP_PORTS_NFT`, `UDP_U32_*`, `UDP_NFT_*` Linux (iptables/nft) süzgeç dizeleridir; bu Windows motorunda kullanılmaz.
- `udp_flow_entry` / `udp_flow_table`: akış 5'lisi (adresler ve portlar ağ sırasında), ilk görülme zamanı, sayaç.

## Bağlantılar
- **Kullandıkları:** `stddef.h`, `stdint.h`.
- **Kullananlar:** `policy.c`, `decide.c`/`decide.h`.
- **Testleri:** `tests/core/test_udpdpi.c`.

## Dikkat
Özel bir tuzak yok.
