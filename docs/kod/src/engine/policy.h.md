# `src/engine/policy.h`

**Özet:** Filtre metni kurucusu ve ödeme-dışlama önceliğinin arayüzü.

- **Katman:** motor
- **Saf mı:** evet
- **Başlık/eş dosya:** `policy.c`

## Ne yapar
- `POLICY_FILTER_CAP` = 4096: motorun filtre arabelleği.
- `policy_filter_opts`: `tlsrec`, `quic_block`, `udp_fake`, `drop_rst`, `autottl`, `alert_watch`, `dns4`, `dns6`, `dns_hybrid`, `exclude`, DNS adres metinleri ve portları (ana bilgisayar sırası), `no_decoy` (sahte paket yok: TLS uyarısı okunmaz, SYN-ACK yalnızca UDP sahtesi için) ve `exact` (ayrıştırıcıların kabul ettiği şeylerle eşleş: yalnızca ClientHello kayıtları, yalnızca HTTP istek satırları, yalnızca sahte sayılabilecek RST'ler). İkisi 0 ise 2.0.2 filtresi çıkar.
- `policy_build_filter(f, cap, o)`: uzunluk ya da -1 (sığmadı; `f` kullanılmamalı); `cap` aşılmaz.
- `policy_excluded(enabled, name, name_len, daddr, v6, name_listed, policy_ip_fn)`: ödeme koruması kararı; açıklaması başlıkta: görünür ad listedeyse dışla; öğrenilmiş adres tek başına başka bir siteyi adlandıran bağlantıyı dışlamaz (paylaşılan CDN/anycast adresi), yalnızca adsız ya da ECH genel adlı parçada belirleyicidir. GREASE ECH varlığı sinyal sayılmaz.
- `policy_ech_public_name()`.

## Bağlantılar
- **Kullandıkları:** `stddef.h`.
- **Kullananlar:** `engine.c`, `engine_args.c/.h`, `decide.c`, `filtercase.c/.h`.
- **Testleri:** `tests/policy_test.c`.

## Dikkat
Özel bir tuzak yok.
