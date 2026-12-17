# `src/engine/desync.c`

**Özet:** `desync.h`'nin gerçeklemesi: bir ilk istek için teknik sırasını (TLS kayıt bölme, sahte paket, fakedsplit, sıra örtüşmesi, düz kesme) uygulayıp bitmiş paket listesini kurar.

- **Katman:** motor
- **Saf mı:** evet
- **Başlık/eş dosya:** `desync.h`

## Ne yapar
Teknik sırası ve IPv4 yolu Shroudly'nin paket arka ucunu izler (MIT); eskiden `engine.c`'deydi.

`desync_compose4` sırayla dener:
1. **TLS kayıt bölme** (`c->tlsrec`, TLS ve ad bulunmuş `host_off >= 1`): kesme noktası ad içinde seçilir (`tcpdpi_split_points`), `tcpdpi_tlsrec_form` iki kayıt üretir, `tcpdpi_plan_split` ile iki parça planlanır. Büyük yakalamada ya da tam iki parça olunca parçalar kurulur, `grow` geri çağrısı çeviriyi kaydeder ve (varsa) sahte paket başa konur; olmazsa buradan hiçbir şey kalmaz (`o->n = 0`) ve diğer tekniklere geçilir.
2. **Sahte paket yok** (`!decoy`): bölme ve mod kapalıysa 0, aksi halde `cut4` ile düz kesme (ters sıra: `RAW_SPLIT_DISORDER` ya da fakeddisorder).
3. **fakedsplit / fakeddisorder:** kesme noktası `split_pos`, yoksa ad başlangıcı, yoksa 2 (yük 2 bayttan kısaysa 1); `tcpdpi_plan_fakedsplit` ile parçalar ve sahte parçalar. Büyük olmayan yakalamada tam 3 segment ya da hiçbiri ("as before").
4. **Normal sahte paket** (`decoy4`): adı değiştirilmiş ya da bozulmuş yükle; ardından `seqovl > 0` ise tek örtüşen segment (büyük yakalamada ilk `TCPDPI_PIECE_MAX` bayt, geri kalan sırayla parçalar), sonunda `split` açıksa kesme.

`decoy_payload`: `proto_decoy_rename` ile başka ad; olmazsa özgün yükü kopyalayıp adı (ya da ad yoksa yükün son 2/3'ünü) `0x5a` ile XOR'lar. Büyük yakalamada yükün yalnızca ilk `TCPDPI_PIECE_MAX` baytı kullanılır.

`desync_compose6`: sahte paket (`tcpdpi_build_segment6`, hop limit verilen) ve ardından kesme; tüm parçalar gönderimden ÖNCE kurulur, biri kurulamazsa sahte paket gider özgün geçer. `c->split != RAW_SPLIT_OFF || c->desync_mode != RAW_DESYNC_FAKE` ise keser.

## Önemli işlevler ve veriler
- `desync_compose4`, `desync_compose6`, `desync_real_count`.
- İç: `decoy_payload`, `out_drop`, `decoy4`, `pieces4`, `cut4`.

## Bağlantılar
- **Kullandıkları:** `desync.h`, `core/raw_desync.h`, `core/tcpdpi.h` (parça planlama ve segment kurucuları), `core/proto.h`.
- **Kullananlar:** `src/engine/decide.c` (hem IPv4 hem IPv6), `tests/desync_test.c`, `tests/fuzz/fuzz_desync.c`.
- **Testleri:** `tests/desync_test.c` (listede: `desync.c`, `core/tcpdpi.c`, `core/proto.c` ile derlenir).

## Dikkat
- 2.0.2 öncesiyle bayt bayt aynılık, `decoy4` ve `cut4` içindeki IP kimliği kullanım sırasına bağlıdır (sahte paket yalnızca yükü varsa kimlik alır, `*ipid` sırayla artar); sırayı değiştirmek çıktıyı değiştirir.
- Bu sayfa kodun özeti; çekirdek (`tcpdpi.c`) işlevlerinin ayrıntıları orada.
