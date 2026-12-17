# `src/engine/core/rawscope.h`

**Özet:** `rawscope.c` arayüzü ve motorun dokunma kapsamının kuralları: yerel hedefe asla, yalnızca yakın zamanda desync edilen sunucudan gelen sahte RST düşer.

- **Katman:** motor çekirdeği (Shroudly, MIT)
- **Saf mı:** evet
- **Başlık/eş dosya:** `rawscope.c`

Kaynak: Shroudly (MIT), başlıkta belirtilir; `TurkishDPI:` işaretli değişiklik yoktur.

## Ne yapar
- Kapsam kuralı (başlık yorumu): özel/yerel/özel-amaçlı hedefe (internet kafe, ofis, yurt) sahte, kesme, seqovl, UDP sahtesi ve QUIC düşürme uygulanmaz; gelen RST yalnızca motorun kısa süre önce desync ettiği uzak adresten gelmişse düşürülür.
- Sabitler: `RAWSCOPE_TOUCH_CAP` 256, `RAWSCOPE_TOUCH_TTL_MS` 180000, `RAWSCOPE_NODECOY_CAP` 256, `RAWSCOPE_NODECOY_TTL_MS` 600000, `RAWSCOPE_FLOW_CAP` 256, `RAWSCOPE_HURT_WINDOW_MS` 5000.
- Bildirimler: `rawscope_local4/6`; dokunma tablosu (`rawscope_touch*`); sahte-yok tablosu ve sahte-zarar tespiti (`rawscope_nodecoy*`, `rawscope_decoy_sent`, `rawscope_decoy_hurt_out/in`); TLS yük sınıflayıcıları (`RAWSCOPE_TLS_OTHER/ALERT/ENC_ALERT`, `rawscope_tls_kind`, `rawscope_tls_skip`, `rawscope_tls_next_seq`); sayaçlar (`RAWSCOPE_DESYNCED` ... `RAWSCOPE_DECOY_NAMED`, `RAWSCOPE_NCOUNTERS`) ve `rawscope_stats_json` / `rawscope_stats_print`.

## Bağlantılar
- **Kullandıkları:** `stddef.h`, `stdint.h`.
- **Kullananlar:** `decide.c` (`core/tcpdpi.h` de başlığı içeri alır); ayrıca testler ve fuzz hedefi.
- **Testleri:** `tests/core/test_rawscope.c`.

## Dikkat
- Yorumlar iki "raw" arka uca (Windows ve Linux) ve `dnsgate.h`'ye gönderme yapar; bu projede yalnızca Windows motoru vardır ve `src/engine` altında `dnsgate.h` yoktur.
- Tablolar kilitsiz; tek paket iş parçacığı varsayımı.
