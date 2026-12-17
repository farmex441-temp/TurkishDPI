# `src/engine/filtercase.h`

**Özet:** Filtre doğrulaması için yapay paket durumlarının arayüzü.

- **Katman:** motor (doğrulama yardımcısı)
- **Saf mı:** evet
- **Başlık/eş dosya:** `filtercase.c`

## Ne yapar
- `filtercase_env`: temiz çözümleyici bilgisi (`dns4`, `dns6`, adresler, portlar ana bilgisayar sırasında).
- `filtercase_info`: durum adı, `v6`, `outbound`, `from_clean` (temiz çözümleyiciden DNS cevabı).
- `filtercase_count()`, `filtercase_build(i, env, buf, cap, info)` (`cap >= 1600`, durum yoksa 0), `filtercase_expected(pkt, len, info, o)` (1 / 0 / `FILTERCASE_EITHER` = 2).
- Başlık yorumu: `--engine --check-args` her durumu `WinDivertHelperEvalFilter` ile gerçek filtre metnine karşı değerlendirir; böylece filtrenin WinDivert anlamları (yük indekslemesi, IPv4/IPv6 alanları) motorun kendi ayrıştırıcılarıyla her CI duman çalışmasında karşılaştırılır.

## Bağlantılar
- **Kullandıkları:** `policy.h`.
- **Kullananlar:** `engine.c`, `tests/presets_test.c`.
- **Testleri:** `tests/presets_test.c`.

## Dikkat
Özel bir tuzak yok.
