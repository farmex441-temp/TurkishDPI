# `src/engine/desync.h`

**Özet:** Bir giden ilk isteğin (TLS ClientHello ya da HTTP isteği) için gönderilecek bitmiş paket listesini (sahte paket, kesme, fakedsplit/fakeddisorder, sıra örtüşmesi, TLS kayıt bölme) oluşturan saf arayüz.

- **Katman:** motor
- **Saf mı:** evet (WinDivert ve Win32 yok, birim testi ve fuzz hedefi var)
- **Başlık/eş dosya:** `desync.c`

## Ne yapar
- `desync_cfg`: `split` (`RAW_SPLIT_*`), `desync_mode` (`RAW_DESYNC_*`), `split_pos` (>0: ad içinden değil bu baytın ardından kes), `seqovl` ve desenleri, `tlsrec`.
- `desync_out`: `pkt[DESYNC_OUT_MAX][TCPDPI_SEG_MAX]` (sağlama toplamları içinde bitmiş paketler), uzunluklar, `fake` işaretleri, `n`, `replaced` (1: özgünün yerine geçer; 0: özgün bunlardan sonra geçirilir), `grew` (TLS kayıt bölme akışı büyüttü), `big` (yakalanan paket tek tel paketinden büyük) ve iki karalama alanı.
- 2.0.2 sözleşmesi: tek tel paketine (<= `TCPDPI_WIRE_MAX`) sığan yakalama, 2.0.2 öncesi motorun gönderdiği paketlerin aynısını verir. Daha büyük (segmentasyon boşaltmasından gelen) yakalama en çok `TCPDPI_PIECE_MAX` yük baytlık parçalar halinde gönderilir ve sahte paket ilk `TCPDPI_PIECE_MAX` baytı taşır.

## Önemli işlevler ve veriler
- `desync_compose4(o, c, pkt, len, ihl, tcphl, pi, decoy, decoy_ttl, ipid, grow, grow_ctx)`: IPv4. `o->replaced` döner. `grow` TLS kayıt bölme kurulduktan sonra bağlantının sonraki sıra numaralarının çevirisini kaydeder; 0 dönerse bölme geri çekilir (hiçbiri gönderilmez, diğer tekniklere düşülür).
- `desync_compose6(o, c, pkt, len, tcphl, pi, decoy, decoy_hop)`: IPv6 (yalnızca sabit başlık): sahte paket ve kesme; örtüşme ve kayıt bölme yok.
- `desync_real_count(o)`: sahte olmayan paket sayısı.
- `DESYNC_OUT_MAX` = `TCPDPI_PIECES_MAX + 2` (parçalar + sahte paket + örtüşme).
- `desync_grow_fn`: `int (*)(void *ctx)`; 1 devam, 0 vazgeç.

## Bağlantılar
- **Kullandıkları:** `core/tcpdpi.h`, `core/proto.h`.
- **Kullananlar:** `src/engine/decide.h`, `src/engine/desync.c`, `src/engine/engine.c`, `tests/desync_test.c`, `tests/fuzz/fuzz_desync.c`.
- **Testleri:** `tests/desync_test.c` (listede), fuzz `tests/fuzz/fuzz_desync.c`.

## Dikkat
- `desync_out` çok büyüktür (`pkt` dizisi ve 65535 + `TCPDPI_TLSREC_GROWTH` baytlık `grown`): yığına koymak yerine kalıcı bellekte tutulması gerekir.
- Tarihçe: 2.0.2 öncesi büyük paketler 1500 baytlık MTU'dan büyük parçalar halinde desync ediliyordu; yalnızca `TCPDPI_SEG_MAX` üstünde özgün aynen gidiyordu (başlık yorumu).
