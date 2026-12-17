# `src/engine/engine_args.h`

**Özet:** Motor komut satırı çözümleyicisinin arayüzü: `engine_args` yapısı ve dört işlev.

- **Katman:** motor
- **Saf mı:** evet (başlık; gerçeklemesi saf)
- **Başlık/eş dosya:** `engine_args.c`

## Ne yapar
`engine_args` yapısı çözülmüş komut satırını tutar: `raw_config cfg`, `no_decoy`, `split_pos`, IPv4/IPv6 temiz çözümleyici (`dns4`, `dns6`, adresler ağ sırasında, portlar ağ sırasında, filtre için `dns4_text` / `dns6_text`), `dns_hybrid`, `payment`, `help`, `check_only`, `stop_on_eof`, `--exclude` dosya listesi (`xfiles`, `nxfiles`), `--dns-block-ip` listesi (`block_ips`, `nblock`) ve ilk geçersiz seçenek (`bad`).

## Önemli işlevler ve veriler
- `engine_args_parse()`: 0 geçerli, 1 yardım, 2 hatalı seçenek; `slots` işaretçi dizisi `2 * argc` elemanlı olmalıdır.
- `engine_args_filter(a, exclude_on, o)`: `policy_filter_opts` üretir.
- `engine_args_decide(a, exclude_on, d)`: `decide_ctx` yapılandırmasını üretir.
- `engine_args_hybrid(a)`: melez yarış açık mı.

## Bağlantılar
- **Kullandıkları:** `core/raw_desync.h`, `policy.h`, `decide.h`.
- **Kullananlar:** `engine.c`, `tests/presets_test.c`.
- **Testleri:** `tests/presets_test.c`.

## Dikkat
`xfiles` ve `block_ips` işaretçileri `argv` içine bakar; `engine.c` bunları kullandıktan sonra `NULL` yapar.
