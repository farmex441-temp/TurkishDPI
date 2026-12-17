# `tests/uisite_test.c`

**Özet:** "Site kontrolü" sonuç kartını (`src/app/uisite.c`) her denetleyici kodu için, şartname sınırlarıyla ve kullanıcının yazdığı girdinin denetimiyle sınar.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok; yönetici gerekmez)
- **Sınanan:** `src/app/uisite.c` (+ `uihome.c`, `dnswire.c`)
- **Şartname:** `docs/design/V3-SPEC.md` bölüm 5, karar 16.25, bölüm 10

## Durum grupları
- `test_rows`: her denetleyici kodu için kart (`row()`): tür, glif, ton, başlık, metin, iptal düğmesi.
- `test_progress`: ilerleme metni (`Uygun yöntem aranıyor… 1 / 10`).
- `test_verdict`: teknik karar (`ok`, `no_dns`, ...) yalnızca erişilebilir açıklamada yer alır, görünen metinde değil.
- `test_limits`: başlık en çok 32 karakter (17 karakterlik siteyle), cümle en çok 90, yasak sözcük yok, `{site}`'a bitişik ek yok.
- `test_input`: `in_case` ile yazılanın çözümü: boşluk/büyük harf kırpılır; `https://`, kullanıcı:parola@, yol, sorgu, port ve sondaki nokta atılır (`US_IN_OK` + sade ana bilgisayar adı); boş/yalnız boşluk/`NULL` `US_IN_EMPTY`; noktasız ad, IP, IPv6, boşluklu, `-` ile başlayan/biten, `..` içeren `US_IN_BAD`; Türkçe harfli ad `US_IN_IDN`; çok uzun ad `US_IN_LONG` (`US_INPUT_MAX` sınırı).
- `test_check_name`: `us_check_name` düğme adı ("Kontrol et" / "Kontrol et, bekleyin"); meşgul ad görünen metinle başlar.

## Derleme ve çalıştırma
- Otomatik listede: `uisite_test|tests/uisite_test.c src/app/uisite.c src/app/uihome.c src/app/dnswire.c|-Isrc/app|-`.
- Dosya başında `gcc`/`cl /std:c17 /utf-8` örnekleri; argüman almaz; sonda `uisite_test: N checks, M failures`.

## Dikkat
`dnswire.c` ile bağlanması giriş denetiminin oradan işlev kullanmasından olabilir (doğrulanmadı; yalnızca derleme satırından çıkarıldı).
