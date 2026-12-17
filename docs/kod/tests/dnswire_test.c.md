# `tests/dnswire_test.c`

**Özet:** Ağdan gelen DNS baytlarının ayrıştırılmasını, blok sayfası öğrenme kararını ve kullanıcının yazdığı sunucu adının çıkarılmasını (`src/app/dnswire.c`) sınayan birim testi.

- **Katman:** birim testi
- **Saf mı:** evet (saf C; Linux'ta `-fsanitize=address,undefined` ile de derlenir)
- **Başlık/eş dosya:** `src/app/dnswire.h`, `src/app/dnswire.c`

## Ne yapar
`msg_t` ile küçük bir cevap kurucu (`put8`, `put16`, `put_name`, `header`, `rr_a`, `good`) kurar, bozuk ve yalancı iletilerle `dnswire.c` işlevlerini dener. Makro `CHECK(c)`; hata `FAIL dosya:satır`, sonda `N checks, M failed`.

## Vaka grupları (`main` sırası)
- `test_good`, `test_truncation`: iyi cevap; kesilmiş ileti.
- `test_names`, `test_lies`, `test_mismatch`: ad sıkıştırma, başlıkta yalan söyleyen sayılar, soru/cevap uyuşmazlığı.
- `test_records`, `test_many`, `test_build`: kayıt türleri, çok kayıt, ileti kurma.
- `test_learn`: blok sayfası kararı (adres öğrenme; yardımcı `ip(a,b,c,d)`).
- `test_host_extract`, `test_host_check`: yazılan sunucu adı (`dnsw_host_extract`, geniş karakter girdisi, `expect_host`) ve denetimi.

## Bağlantılar
- **Kullandıkları:** `src/app/dnswire.c`.
- **Otomatik listede mi:** evet, `build-tests.sh` içinde `dnswire_test|tests/dnswire_test.c src/app/dnswire.c|-Isrc/app|-` (kütüphane yok).
- Başka testler `dnswire.c`'yi de bağlar: `probe_loop_test`, `uisite_test`, `m1_test`, `dohreq_test`.

## Derleme ve çalıştırma
`bash .github/scripts/build-tests.sh gcc build/tests`; dosya başındaki MSVC satırı `/Isrc/app tests/dnswire_test.c src/app/dnswire.c`. Argüman yok; hata varsa çıkış 1.

## Dikkat
Özel bir tuzak yok.
