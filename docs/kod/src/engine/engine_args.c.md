# `src/engine/engine_args.c`

**Özet:** Motorun komut satırı çözümleyicisi; seçeneklerden ham yapılandırmayı, WinDivert filtre seçeneklerini ve karar bağlamını üretir.

- **Katman:** motor
- **Saf mı:** evet (WinDivert yok; yalnızca `inet_pton`), birim testi var
- **Başlık/eş dosya:** `engine_args.h`

## Ne yapar
- `engine_args_parse()` `argv[1..]` dizisini gezer; ilk bilinmeyen/geçersiz seçeneği `a->bad` alanına yazıp durur. Dönüş: 0 geçerli, 1 `-h`/`--help`, 2 hatalı.
- Varsayılanlar: `raw_config_defaults(&cfg, 4)` sonra `udp_fake = 0`, `payment = 1`, DNS portları 53.
- Tanınan seçenekler: `--fake-ttl` (1..255), `--autottl`, `--drop-rst`, `--split off|on|disorder`, `--desync fake|fakedsplit|fakeddisorder|none` (`none` = yalnızca kesme, sahte yok), `--split-pos` (1..1000), `--seqovl` (0..1000), `--tlsrec`, `--decoy-name`, `--udp-fake`, `--no-quic-block`, `--resolver`, `--resolver-port`, `--resolver6`, `--resolver6-port`, `--dns-hybrid`, `--dns-block-ip`, `--exclude`, `--no-payment-exclude`, `--check-args`, `--stop-on-stdin-eof`, `-h`/`--help`.
- Çözümleyici adresleri filtreye kullanıcının yazdığı metinle değil, ayrıştırılmış baytlardan yeniden yazılarak girer (`addr4_text`: noktalı dörtlü; `addr6_text`: `::` kullanmayan sekiz onaltılık grup), böylece WinDivert'in reddettiği biçimler (örn. `::ffff:1.2.3.4`) filtreye sızmaz.

## Önemli işlevler ve veriler
- `engine_args_parse(a, argc, argv, slots)`: `slots`, `2 * argc` işaretçilik yer olmalı; yarısı `--exclude` dosyalarına, yarısı `--dns-block-ip` adreslerine gider. Tek global etkisi `proto_decoy_name_add` (sahte ad listesi).
- `engine_args_filter()`: `policy_filter_opts` doldurur (`exact = 1`, `alert_watch = 1`, `no_decoy`, DNS adres metinleri ve portları, `exclude`).
- `engine_args_decide()`: `decide_ctx` yapılandırmasını (`cfg`, `dcfg.split_pos`, `seqovl`, `tlsrec`, DNS bayrakları) doldurur; durum tablolarını çağıran sıfırlar.
- `engine_args_hybrid()`: `--dns-hybrid` yalnızca bir temiz çözümleyici varsa anlamlıdır.

## Bağlantılar
- **Kullandıkları:** `core/raw_desync.h`, `core/proto.h` (`proto_decoy_name_add`), `policy.h`, `decide.h`.
- **Kullananlar:** `engine.c`.
- **Testleri:** `tests/presets_test.c` (her ön ayarın satırını çözer, filtreyi kurar; `.github/scripts/build-tests.sh` listesinde).

## Dikkat
- `--exclude` dosyasının okunabilirliği burada değil, `engine.c`'de (ayrıştırma bittikten sonra) denetlenir.
- Seçenek değerleri `atoi` ile okunur; sayı olmayan bir değer 0 olur (`--autottl`, `--drop-rst` gibi açma/kapama seçeneklerinde 0 = kapalı).
- `--decoy-name` listesi süreç geneli bir globaldir; çözümleme iki kez çağrılırsa liste birikir (en çok `PROTO_DECOY_NAMES`).
