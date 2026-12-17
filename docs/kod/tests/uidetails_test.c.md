# `tests/uidetails_test.c`

**Özet:** "Ayrıntılar" sayfasının içerik geometrisini, kaydırma aritmetiğini ve metinlerini (`src/app/uidetails.c`) sınar (`docs/design/V3-SPEC.md` bölüm 3 ve 10).

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok; yönetici gerekmez)
- **Sınanan:** `src/app/uidetails.c`, ayrıca `src/app/uihome.c` ile bağlanır

## Durum grupları
- `test_layout`: sayfa içeriğinin yerleşimi (`ud_in_t` -> `ud_layout_t`).
- `test_scroll`: `ud_max_offset` (sığıyorsa 0), ofset sınırlama, görünüme getirme, konum göstergesi, yüksek çözünürlüklü tekerlek delta'ları ve sayfa tuşları.
- `test_texts`: hız sınıfları (`ud_speed`: yok / iyi ...), ayrıntı metinleri.
- `test_fit`: `ud_fit_middle` ile alan adını sığdırma: tek satıra sığar, sığmazsa orta kısaltma / satır kırma. Ölçer olarak her karakteri 8 piksel sayan `mono` ve çağrı sayan `counting` kullanılır.

## Derleme ve çalıştırma
- Otomatik listede: `uidetails_test|tests/uidetails_test.c src/app/uidetails.c src/app/uihome.c|-Isrc/app|-`.
- Dosya başındaki `gcc -Isrc/app tests/uidetails_test.c src/app/uidetails.c src/app/uihome.c -o uidetails_test` ya da `cl /std:c17 /utf-8 ...`.
- Metinler `\uXXXX` kaçışlarıyla yazdırılır; argüman almaz; sonda `uidetails_test: N checks, M failures`.

## Dikkat
Özel bir tuzak yok. Bu sayfa her satır okunarak değil, başlık yorumu ve test işlevleri üzerinden yazıldı.
