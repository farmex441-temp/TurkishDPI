# `src/engine/core/raw_desync.h`

**Özet:** Paket katmanı ayarlarının tek yapısı (`raw_config`), varsayılanları ve sahte pakette ad taşımak için ayrılan yer hesabı.

- **Katman:** motor çekirdeği (Shroudly, MIT)
- **Saf mı:** evet (yalnızca tanımlar ve satır-içi işlevler)
- **Başlık/eş dosya:** yok (yalnızca başlık)

Kaynak: Shroudly (MIT), başlıkta belirtilir; `TurkishDPI:` işaretli değişiklik yoktur. Yorumlar hâlâ Shroudly'nin Electron arayüzünü anar (`main.c`, `advanced-mode.js`); bu projede komut satırını `engine_args.c` çözer.

## Ne yapar
- `raw_config` alanları: `fake_ttl`, `drop_rst`, `autottl` (+ `autottl_margin`, `autottl_min`), `seqovl`, `split` (`RAW_SPLIT_OFF|ON|DISORDER`), `desync_mode` (`RAW_DESYNC_FAKE|FAKEDSPLIT|FAKEDDISORDER`), `seqovl_pattern`, `fake_pattern`, `quic_block`, `udp_fake`, `fake_repeats`, `dns_gate`, `tlsrec`, `keep_driver`.
- `raw_config_defaults(c, fake_ttl)`: sahte TTL (<= 0 ise 4), RST düşür açık, autottl açık (marj 1, alt sınır 1), seqovl 0, kesme açık (`RAW_SPLIT_ON`), sahte mod `RAW_DESYNC_FAKE`, desen baytları 0, QUIC engeli açık, `udp_fake` açık (`engine_args.c` sonra 0 yapar), `fake_repeats` 6, `dns_gate` 0, `tlsrec` 0. `keep_driver` doldurulmaz (çağıran `memset` ile sıfırlar).
- `decoy_room(plen, iphl, tcphl)`: başka ad taşıyan sahte paket için yük payı: gerçek parça zaten büyükse onun kadarı, değilse en çok 1200 bayt.

## Bağlantılar
- **Kullandıkları:** `stdint.h`.
- **Kullananlar:** `engine_args.h` (dolayısıyla `engine_args.c`), `decide.h`, `desync.c`; testler `tests/desync_test.c`, `tests/fuzz/fuzz_desync.c`.
- **Testleri:** birim testi yok; kullanan testler üzerinden (`tests/presets_test.c`, `tests/decide_test.c`).

## Dikkat
`dns_gate` ve `keep_driver` alanlarına `src/` altında başka hiçbir yerde başvurulmuyor (Shroudly'den kalan alanlar).
