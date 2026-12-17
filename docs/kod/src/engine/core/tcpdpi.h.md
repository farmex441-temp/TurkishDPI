# `src/engine/core/tcpdpi.h`

**Özet:** `tcpdpi.c` arayüzü; sahte RST kuralı, parça planı türleri ve sınırları, TLS kaydı bölme ve sıra çevirisi sözleşmeleri başlık yorumlarında anlatılır.

- **Katman:** motor çekirdeği (Shroudly, MIT; TurkishDPI değişiklikleriyle)
- **Saf mı:** evet
- **Başlık/eş dosya:** `tcpdpi.c`

Kaynak: Shroudly (MIT), başlıkta belirtilir. `TurkishDPI:` ile işaretlenmiş eklemeler aşağıda ayrıca sayılır.

## Ne yapar
- Sahte RST sınıflandırıcı sabiti `TCPDPI_INJ_RST_IPID_MAX` (0x0F) ve `tcpdpi_is_injected_rst4/6`; atlama tablosu sabitleri (`TCPDPI_HOPS_CAP` 512, `TCPDPI_HOPS_TTL_MS` 120000) ve `tcpdpi_hops_*`.
- Parça üreticileri: `tcpdpi_build_segment4`, `tcpdpi_build_seqovl4`, `tcpdpi_build_fakedsplit4`, `tcpdpi_build_multisplit4`, `tcpdpi_build_tlsrec4`, `tcpdpi_build_tlsrec_pair`; `tcpdpi_seg` (2048 baytlık veri, uzunluk, `is_fake`).
- Kesme: `tcpdpi_split_points`.
- TLS kaydı bölme: `TCPDPI_TLSREC_GROWTH` = 5, `tcpdpi_tlsrec_form`, `tcpdpi_refresh_csum4`.
- Çeviri tablosu sözleşmesi: `TCPDPI_XLATE_CAP` 4096, `TCPDPI_XLATE_TTL_MS` 6 saat, `TCPDPI_XLATE_CLOSE_MS` ve `TCPDPI_XLATE_RST_MS` 60 sn, `TCPDPI_XLATE_EVICT_MS` 30 dk; tek paket iş parçacığı varsayımı.

## TurkishDPI eklemeleri (kaynakta işaretli)
- Her boyutta yük için sınırlı parça planı: `TCPDPI_SEG_MAX` 1600, `TCPDPI_WIRE_MAX` 1500, `TCPDPI_PIECE_MAX` 1200, `TCPDPI_PIECES_MAX` 64, `TCPDPI_FALLBACK_CUT` 2, `tcpdpi_piece`, `tcpdpi_piece_limit` (<= 1500 baytlık paket eski sınırı korur; daha büyüğü 1200'lük parçalara bölünür), `tcpdpi_plan_split`, `tcpdpi_plan_fakedsplit`, `tcpdpi_build_piece4/6`, `tcpdpi_build_segment6`, `tcpdpi_choose_cuts`, `tcpdpi_bad_csum`.
- Başlık yorumuna göre `tcpdpi_build_fakedsplit4`, `tcpdpi_build_multisplit4`, `tcpdpi_build_tlsrec4`, `tcpdpi_build_tlsrec_pair` motorca artık kullanılmaz; planları karşılaştırmak için referans olarak kalmıştır.
- Çeviri (2.1.0): karma dizin, ekleme yeri (`tcpdpi_xlate_split`), `tcpdpi_xlate_begin_split`, `tcpdpi_xlate_get`, `tcpdpi_xlate_map_out/in`, `tcpdpi_csum_update`, `tcpdpi_xlate_seq_hdr/ack_hdr`, `tcpdpi_xlate_fin`, `tcpdpi_xlate_flags`, `tcpdpi_xlate_refused/evicted/live`.

## Bağlantılar
- **Kullandıkları:** `stddef.h`, `stdint.h`.
- **Kullananlar:** `decide.c`, `desync.c`, `filtercase.c`, `policy.c`, testler.
- **Testleri:** `tests/core/test_tcpdpi.c`, `tests/xlate_test.c`, `tests/pieces_test.c`.

## Dikkat
- Başlıktaki yorumlar kısmen eski adlara (GoodbyeDPI/zapret terimleri, `raw_windows.c`, Linux arka ucu, "the engine's proxy") gönderme yapar; proje kuralı olarak bu motorda GoodbyeDPI kodu yoktur, yorumlar yalnızca tekniklerin adıdır.
- Giden/gelen çeviri tablosu tek iş parçacığı için kilitsizdir.
