# `src/engine/core/tcpdpi.c`

**Özet:** Paket katmanı DPI-aşma yardımcıları: sahte RST sınıflandırıcı, atlama (hop) tablosu, IPv4/IPv6 TCP parça üreticileri, kesme planları ve TLS kaydı bölünce sıra numarası çevirisi.

- **Katman:** motor çekirdeği (Shroudly, MIT; TurkishDPI değişiklikleriyle)
- **Saf mı:** evet (OS paket API'si yok), birim testi var
- **Başlık/eş dosya:** `tcpdpi.h`

Kaynak: Shroudly (MIT), başlıkta belirtilir. TurkishDPI'nin kaynakta `TurkishDPI:` ile işaretlediği değişiklikler aşağıdadır.

## Ne yapar
- Sağlama toplamı: `csum_add/csum_fold`; `fill_checksums4` IPv4 başlık ve TCP toplamını yazar.
- `tcpdpi_is_injected_rst4/6`: RST bayrağı, yük yok, kaynak port 80/443; IPv4'te IP kimliği <= `TCPDPI_INJ_RST_IPID_MAX` (0x0F) ve "kimlik 0 + DF" gerçek Linux sıfırlaması sayılıp korunur; IPv6'da akış etiketi 0.
- `tcpdpi_hops_from_ttl` (TTL 64/128/255 bantlarından atlama sayısı, bant dışı 0), `tcpdpi_decoy_ttl`, 512 girdilik 2 dk ömürlü `tcpdpi_hops_put/get/reset`.
- Parça üreticileri: `tcpdpi_build_segment4/6`, `tcpdpi_build_seqovl4`, `tcpdpi_build_piece4/6`, ve eski referans uygulamalar `tcpdpi_build_fakedsplit4`, `tcpdpi_build_multisplit4`, `tcpdpi_build_tlsrec4`, `tcpdpi_build_tlsrec_pair` (motor artık planları kullanır; bunlar birim testlerinin karşılaştırma referansıdır).
- Kesme: `tcpdpi_split_points` (adın içinde ikinci düzey etiketin ortasına ve adın 1. baytına), `tcpdpi_choose_cuts` (`split_pos > 0` ise o bayttan sonra; yoksa ad içinden; TLS'te ad yoksa/çok kısaysa `TCPDPI_FALLBACK_CUT` = 2).
- Planlar: `tcpdpi_plan_split`, `tcpdpi_plan_fakedsplit` (parça listesi: `off`, `len`, `fake`, `id`; en çok `piece_max` yük baytı).
- TLS kaydı bölme: `tcpdpi_tlsrec_form` ClientHello kaydını iki kayda böler (5 bayt büyür, `TCPDPI_TLSREC_GROWTH`).
- Sıra çevirisi (`tcpdpi_xlate_*`): bölünen bağlantının sonraki giden sıra numaralarına büyümeyi ekler, gelen ACK/SACK'lerden çıkarır; `tcpdpi_csum_update` RFC 1624 ile artımlı sağlama toplamı.

## TurkishDPI değişiklikleri (kaynakta `TurkishDPI:` ile işaretli)
- `tcpdpi_bad_csum`: sahte paketin sağlama toplamı hiçbir zaman doğrulanmasın diye; doğru değer 0x0000 ya da 0xffff ise 0x5a5a (bu iki değer 1'e tümleyen aritmetikte aynıdır, tersi doğrulanırdı).
- `TCPDPI_SEG_MAX` başlığa taşındı; `tcpdpi_build_fakedsplit4` / `tcpdpi_build_multisplit4` artık planlardan türetilir (çıktı özgün üreticiyle bayt bayt aynı).
- Sınırlı parça planları (`plan_runs`, `tcpdpi_plan_split`, `tcpdpi_plan_fakedsplit`, `tcpdpi_build_piece4/6`, `tcpdpi_build_segment6`, `tcpdpi_choose_cuts`): segmentasyon yükü boşaltma (offload) yüzünden 1500 baytı aşan yükler 1200 baytlık parçalara bölünür.
- `tcpdpi_tlsrec_form`: kapasite parametreli sürüm (büyük ClientHello için).
- Çeviri tablosu baştan: 4096 girdi (`TCPDPI_XLATE_CAP`), dörtlü (dört alanlı bağlantı kimliği) üzerinde karma dizin (`g_xi`, `g_xh`, en çok 64 sonda; yoğun `g_xl[]`), 40 baytlık girdi (`xl_ent`) ve milisaniye saatinin düşük 32 biti; eklemenin yeri (`tcpdpi_xlate_split`: `start`, `ins`, `growth`, `bytes`, `len1`), `tcpdpi_xlate_begin_split`, `tcpdpi_xlate_get`, `tcpdpi_xlate_map_out/in`, `tcpdpi_xlate_seq_hdr/ack_hdr` (SACK kenarları dahil), `tcpdpi_xlate_fin`, `tcpdpi_xlate_flags` (RST sonrası 60 sn emeklilik; istemci sürerse iptal), `tcpdpi_xlate_refused/evicted/live`.
- Ömür: kapanan bağlantı girdisi (iki FIN ya da RST ve ek süre) bir sonraki `_begin`'de silinir; 6 saat sessiz girdi yalnızca yer gerekince; hâlâ doluysa en uzun sessiz (yarı kapalı olan öncelikli) ve 30 dk'dan uzun sessizse atılır; yoksa yeni bağlantı reddedilir (`g_xl_refused`).

## Bağlantılar
- **Kullandıkları:** standart C.
- **Kullananlar:** `decide.c`, `desync.c` (planlar, parça üreticileri, çeviri), `policy.c` (yalnızca `TCPDPI_INJ_RST_IPID_MAX`), `filtercase.c`.
- **Testleri:** `tests/core/test_tcpdpi.c`, `tests/xlate_test.c`, `tests/pieces_test.c`, `tests/desync_test.c`, `tests/decide_test.c` (hepsi build-tests.sh listesinde); fuzz: `tests/fuzz/fuzz_xlate.c`.

## Dikkat
- Çeviri tablosu ve atlama tablosu kilitsizdir; yalnızca paket döngüsünün tek iş parçacığından kullanılmalıdır.
- Zaman karşılaştırmaları saatin düşük 32 bitine dayanır: 24 güne kadar doğru; 49 günden uzun sessiz girdi yeniden taze görünebilir (kodda belirtilir).
- Eski referans üreticileri (`tcpdpi_build_fakedsplit4`, `..._multisplit4`, `..._tlsrec4`, `..._tlsrec_pair`) motorda kullanılmaz; silinmeden önce testlerin bunlara dayandığı unutulmamalı.
- Dosya ~1000 satırdır; bu sayfa tamamı okunarak yazıldı.
