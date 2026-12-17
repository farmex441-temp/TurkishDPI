# `tests/core/test_tcpdpi.c`

**Özet:** `src/engine/core/tcpdpi.c` paket katmanı yardımcılarını elle kurulmuş IPv4/IPv6 + TCP tamponlarıyla sınayan birim testi.

- **Katman:** birim testi (motor çekirdeği, Shroudly MIT; TurkishDPI eklemeleri başka testlerde)
- **Saf mı:** evet (soket ve yetki yok)
- **Başlık/eş dosya:** `src/engine/core/tcpdpi.h`

## Vaka grupları (`main`)
- `test_rst`: enjekte RST sınıflandırıcı (sahte eşleşir; gerçek sunucu RST'si, DF'li ve IP ID 0 olan soketsiz Linux reseti, yük taşıyan RST ve 80/443 dışı RST eşleşmez).
- `test_hops`: atlama sayısı hesabı (üç TTL bandı, ölçülemeyen durum).
- `test_seqovl`: örtüşme kadar geriye alınmış sıra numarası, uzunluk ve sağlama toplamları.
- `test_fakedsplit`: iki gerçek + bir sahte segment, sıra, sıra numaraları, TTL'ler, sağlama toplamları (`check_seg_ip`).
- `test_split`, `test_tlsrec`, `test_tlsrec_pair`: bölme ve TLS kaydı bölme kurucuları.
- `test_xlate`: tlsrec çeviri tablosu temelleri.

## Derleme ve çalıştırma
Otomatik listede: `test_tcpdpi|tests/core/test_tcpdpi.c $CORE|-Isrc/engine/core`. Ubuntu ASan/UBSan işinde de koşar. Hata varsa FAIL satırı ve hata sayısı.

## Bağlantılar
- **Kullandıkları:** `src/engine/core/tcpdpi.c`.
- **Testleri:** çeviri ayrıntıları `tests/xlate_test.c`; bütün-paket bestesi `tests/desync_test.c`, `tests/pieces_test.c`; fuzz karşılığı `tests/fuzz/fuzz_desync.c`.

## Dikkat
Dosya başlığındaki açıklama yalnız RST, hop, seqovl ve fakedsplit/fakeddisorder'dan söz eder; `main` ek olarak bölme, tlsrec ve xlate vakalarını da koşar.
