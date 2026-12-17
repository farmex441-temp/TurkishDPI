# `src/app/uisite.h`

**Özet:** "Site kontrolü" sayfasının denetleyici sonuç kodlarını (`SR_*`), tek sonuç kartının modelini ve kullanıcının yazdığı adresin denetimini bildiren saf C başlığı.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 yok, birim testi var)
- **Başlık/eş dosya:** `uisite.c`

## Ne yapar
- `SR_*` sıralaması: denetleyicinin site testi sonuçları (`SR_CHECKING`, `SR_SEARCHING`, `SR_OK`, `SR_FIXED*`, `SR_BLOCKED`, `SR_NO_ADDRESS`, `SR_NOT_FOUND`, `SR_CERT`, `SR_CANCELLED`, `SR_CONFLICT`, ...). `app.h` bu başlığı içerir, `app.c` her sonuç satırıyla kodu yazar. Yeni kod yalnızca sona eklenir.
- `US_V_*`: `diag.h`'deki `diag_t` sırasıyla tanı kararı (`g_ui.site_verdict` = diag_t + 1, 0 yok).
- Kartın türü `US_K_*` (spec'in altısı), simgesi `US_GL_*`, tonu `US_TONE_*`.
- `usite_in_t` -> `usite_out_t`: başlık, cümle, ilerleme, "İptal", meşgul, "Başka bir siteyi deneyebilirsiniz.", alan hatası ve erişilebilir açıklama (teknik karar).
- Girdi denetimi: `us_check_input` ile `US_IN_OK/IDN/EMPTY/BAD/LONG`.

## Önemli işlevler ve veriler
- `usite_map(in, out)`: bir sonuç kodu için kartı verir (V3-SPEC bölüm 5, karar 16.25).
- `us_check_input(typed, host, cap)`: denetleyicinin `probe_normalize_host` kurallarını yansıtır (boşluk kırpma, şema, kullanıcı@, :port, yol, sorgu, sondaki nokta, en az iki etiket, harf/rakam/`-`, son etiket sayı değil). Denetleyicinin kabul ettiğini genişletmez.
- `us_check_normalized(r, ok, ascii_len, cap)`: IDN (punycode) dönüşümünden sonra uzunluk ve geçerlilik denetimi.
- `us_input_error(r)`, `us_check_name(busy)` (meşgulken ", bekleyin").
- Sabitler: `US_SITE_MAX` 17 (başlıkta site adı en çok bu kadar karakter), `US_INPUT_MAX` 1000.

## Bağlantılar
- **Kullandıkları:** `<wchar.h>`; uygulama tarafında `uisite.c` aracılığıyla `uihome.h` ve `dnswire.h`.
- **Kullananlar:** `src/app/app.h`, `src/app/uisite.c`, `tests/uisite_test.c`; ui.c kart modelini bu yoldan alır.
- **Testleri:** `tests/uisite_test.c` (her kod için bir durum; listede `uisite.c`, `uihome.c`, `dnswire.c` ile derlenir).

## Dikkat
- UI denetleyicinin sonuç METNİNE (`g_ui.site_result`) bakarak durum bulmaz; yalnızca kod ve karar kullanılır.
- `SR_*` sayıları bir yere kaydedilmez ama sıra korunmalıdır.
