# `tests/desync_test.c`

**Özet:** Motorun bir ilk istek için ne gönderdiğini belirleyen `src/engine/desync.c` bileşimini, eski motor bileşiminin kopyasına karşı birebir ve büyük segmentler için parça kurallarıyla sınayan birim testi.

- **Katman:** birim testi
- **Saf mı:** evet (yönetici hakkı gerekmez)
- **Başlık/eş dosya:** `src/engine/desync.h`, `src/engine/desync.c`

## Ne yapar
Dosyanın başında "eski bileşim" (2.0.2 öncesi `engine.c` ile Shroudly yapıcılarından kopya; ör. `old_multisplit4`) referans olarak durur. Test bu referans ile `desync_compose4` çıktısını karşılaştırır.

## Vaka grupları
1. `test_identical`: tek tel paketine sığan (<= 1500 bayt) her yakalanmış paket, 2.0.2 öncesi motorla bayt bayt aynı çıktıyı verir; presetlerin kullandığı tüm kipler (`modes[]`), sahte paketli ve sahtesiz, karıştırılmış ve yeniden adlandırılmış sahte adlar, IPv4 ve IPv6, 20 ve 32 baytlık TCP başlığı.
2. `test_large`: segmentasyon boşaltmasından gelen büyük paket en çok `TCPDPI_PIECE_MAX` (1200) baytlık parçalara bölünür; her bayt bir kez görülür (`check_pieces`), teknik sırası aynı kalır, sahte paket ilk 1200 baytı taşır; IP/TCP uzunluk alanları kontrol edilir.
3. `test_nameless`: sunucu adı segmentin dışında kalan ClientHello, adsız kesim yerine 2. baytta kesim alır (sahte + [0,2) + [2,1460)); tlsrec kipinde düz kesim, `grew` olmaz.

## Bağlantılar
- **Kullandıkları:** `desync.c`, çekirdekten `tcpdpi.c`, `proto.c`; başlık `raw_desync.h`.
- **Otomatik listede mi:** evet, `build-tests.sh` içinde `desync_test` (`-Isrc/engine -Isrc/engine/core`, kütüphane `-`: yok).
- Tamamlayıcı: `tests/pieces_test.c`, `tests/decide_test.c`.

## Derleme ve çalıştırma
`bash .github/scripts/build-tests.sh gcc build/tests`; dosyada gcc ve MSVC örnek satırı var. Argüman yok; makro `CHECK(c)`, hata varsa çıkış 1, başarıda `desync_test: all N checks passed`.

## Dikkat
Referans kopya bilerek eski davranışı dondurur; `desync.c` davranışı bilerek değiştirilirse bu referans da gerekçesiyle güncellenmelidir.
