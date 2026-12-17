# `tests/decide_test.c`

**Özet:** Motorun paket başına kararını (`src/engine/decide.c`) sentetik IPv4/IPv6 paketlerle sınayan birim testi; WinDivert ve ağ gerekmez.

- **Katman:** birim testi
- **Saf mı:** evet (yönetici hakkı gerekmez)
- **Başlık/eş dosya:** `src/engine/decide.h`, `src/engine/decide.c`

## Ne yapar
Dosya, `spec` yapısıyla (IPv6 mı, yön, protokol, bayraklar, portlar, TTL, DF/MF, akış/seq/ack, uzak adres, bağlantı katmanı dolgusu) paketler üretir ve `decide.c`'nin döndürdüğünü denetler. İlk istek için gönderilenin birebir `desync.c` bileşimi olduğu doğrulanır (o bileşimin kendi vektörleri `desync_test` ve `pieces_test` içindedir). Sabit adresler: yerel/uzak/LAN IPv4 ve IPv6. Makro `CHECK(c)`; hata `FAIL dosya:satır ifade` yazar, sonunda `decide_test: all N checks passed`.

## Vaka grupları (`main` sırası)
- `test_compose_wiring`: yapılandırmalar (presetlerin motor seçenekleri) ve ilk istek bileşiminin bağlanması.
- `test_resets`: sahte RST'ler; `test_hops`: atlama uzaklığı ve sahte paket TTL'si.
- `test_exclusion_local`: ödeme dışlaması, yerel hedefler, istek olmayan paketler.
- `test_udp`: QUIC, DNS devri, Discord ses sahte paketleri.
- `test_tlsrec`, `test_tlsrec_deep`, `test_tlsrec_review`: tlsrec sıra numarası çevirisi (IPv4); yeniden iletimler, FIN yeniden gönderimleri.
- `test_hurt`: sahte paketin zarar verdiğini izleme, IPv4/IPv6 eşdeğerliği.
- `test_guards`: bozuk/tuhaf paketler, parçalar ve dolgulu paketler.
- `test_large`: büyük ilk segmentler ve IP uzunluk alanı.
- `test_untouched`: motorun hiç değiştirmediği sunucu (RST geçer, uyarı sahteyi kapatmaz).
- `test_udp_fragments`, `test_tlsrec_hurt`, `test_rst_note`: 2.2.0 motor düzeltmeleri (IPv4 UDP parçası DNS yoluna girmez, ilk QUIC Initial parçası hâlâ düşer, IPv6 parça başlıklı paket işlenmez).

## Bağlantılar
- **Kullandıkları:** `decide.c`, `desync.c`, `policy.c`, çekirdekten `tcpdpi.c`, `proto.c`, `udpdpi.c`, `rawscope.c`.
- **Otomatik listede mi:** evet, `build-tests.sh` içinde `decide_test` (kaynaklar: `decide.c desync.c policy.c $CORE`, bayraklar `-Isrc/engine -Isrc/engine/core`, kütüphane alanı boş yani varsayılan `-lws2_32`).

## Derleme ve çalıştırma
`bash .github/scripts/build-tests.sh gcc build/tests`; dosyadaki örnek gcc ve MSVC satırları aynı kaynakları sayar. Argüman almaz; hata varsa çıkış 1.

## Dikkat
Dosya 1300 satırdan uzundur; bu sayfa grupları özetler. Dosyadaki gcc örnek satırı `rawscope.c`/`udpdpi.c` dışında `$CORE` ile aynı kümeyi kullanır; liste ile örnek satırın tam eşit olduğu doğrulanmadı.
