# `src/app/ui_tokens.h`

**Özet:** `docs/design/tokens.json` dosyasından üretilen, arayüzün renk, ölçü, tipografi ve hareket sabitlerini `TOK_*` makroları olarak tutan oluşturulmuş başlık.

- **Katman:** uygulama (üretilmiş dosya)
- **Saf mı:** evet (Win32 başlığı gerekmez, yalnızca `#define` içerir)
- **Başlık/eş dosya:** yok; üreticisi `tools/gen_ui_tokens.py`

## Ne yapar
- Dosyanın başı "GENERATED FILE - do not edit" der: elle düzenlenmez, kaynak `docs/design/tokens.json`'dır.
- Renkler `0xRRGGBB` (web sırası) olarak verilir. Win32 `COLORREF` (`0x00BBGGRR`) ister; çevirmek için `TOK_COLORREF(rgb)` makrosu kullanılır.
- Ölçüler 96 DPI'daki mantıksal piksel, hareket süreleri milisaniyedir.
- Makro adı, token adından türer; her satırın sonundaki yorum özgün token adını verir (örn. `color.dark.accent`).

## Önemli işlevler ve veriler
- `TOK_COLORREF(rgb)`: tek işlev gibi davranan makro; RGB'yi `COLORREF` sırasına çevirir.
- `TOK_COLOR_DARK_*` / `TOK_COLOR_LIGHT_*`: koyu ve açık temanın renkleri (`ACCENT`, `BG_*`, `BORDER_*`, `BUTTON_*`, `STATUS_*`, `TEXT_*`, `TINT_*`, `SWITCH_*`, `FOCUS`, `BRAND_*`).
- `TOK_SIZE_*`: pencere (`TOK_SIZE_WINDOW_WIDTH` 400, `TOK_SIZE_WINDOW_HEIGHT` 520), uygulama çubuğu, düğme, satır, anahtar, ikon, odak halkası ölçüleri.
- `TOK_SPACE_*`, `TOK_RADIUS_*`: aralık ve köşe yarıçapı ölçeği.
- `TOK_TYPE_*`: `DISPLAY`, `TITLE`, `BODY`, `BODY_STRONG`, `CAPTION` için punto, satır yüksekliği ve ağırlık.
- `TOK_MOTION_DURATION_*`, `TOK_MOTION_CURVE_*`, `TOK_MOTION_DISTANCE_SWITCH`, `TOK_MOTION_FPS_SPIN_CAP`: animasyon süreleri, Bézier eğrisi noktaları, anahtar kayma uzaklığı, dönen göstergenin kare sınırı.

## Bağlantılar
- **Kullandıkları:** hiçbir şey (yalnızca önişlemci).
- **Kullananlar:** `src/app/ui.c`, `src/app/motion.c`, `tests/motion_test.c`.
- **Üreteci:** `tools/gen_ui_tokens.py` (`python -I tools/gen_ui_tokens.py` yazar; `--check` dosya eskiyse 1 ile çıkar). CI'daki `build.yml` bu `--check` adımını çalıştırır.
- **Testleri:** ayrı birim testi yok; güncelliği `--check` denetler, kullanıcılarından `tests/motion_test.c` dolaylı olarak sabitleri kullanır.

## Dikkat
- Elle değiştirmeyin: bir sonraki üretimde silinir ve CI `--check` adımı başarısız olur. Değişiklik `docs/design/tokens.json` içinde yapılıp betik yeniden çalıştırılır.
- Makro değerleri işaretsiz sabit (`U` son eki) ya da ondalık sayıdır (`0.65`); türü gerektiren yerde dönüştürme çağıran tarafın işidir.
