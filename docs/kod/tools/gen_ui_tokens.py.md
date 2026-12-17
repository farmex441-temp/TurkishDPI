# `tools/gen_ui_tokens.py`

**Özet:** `docs/design/tokens.json` tasarım jetonlarından `src/app/ui_tokens.h` başlığını üreten (ya da güncelliğini denetleyen) saf Python betiği.

- **Katman:** geliştirme aracı (CI de çalıştırır)
- **Saf mı:** evet (üçüncü taraf paket yok, Win32 yok)
- **Başlık/eş dosya:** girdi `docs/design/tokens.json`, çıktı `src/app/ui_tokens.h`

## Ne yapar
- JSON'u okur (aynı anahtar iki kez geçerse hata; `json.load` normalde son değeri sessizce alırdı) ve her jetonu `#define TOK_<AD>` satırına çevirir: ad büyük harfe çevrilir, `.` ve `-` `_` olur (`color.dark.text.secondary` -> `TOK_COLOR_DARK_TEXT_SECONDARY`).
- Değerler: `"#rrggbb"` -> `0xRRGGBBU` (web sırası), tamsayı -> tamsayı sabiti, kesirli -> `double` sabiti (üstel gösterim reddedilir); bool ve başka türler hata.
- Jeton adı küçük harf/rakam/`.`/`-` olmalı ve C adı yalnızca `[A-Z0-9_]`; iki ad aynı C adına düşerse hata. Çıktı ada göre sıralı, LF satır sonlu ve belirleyicidir; başa `TOK_COLORREF()` makrosu (0xRRGGBB -> Win32 COLORREF 0x00BBGGRR) eklenir.

## Kullanım
- `python -I tools/gen_ui_tokens.py`: başlığı yeniden yazar (geçici dosya + `os.replace`).
- `--check`: üretilecek metin dosyayla bayt bayt aynı değilse çıkış 1 ("is stale"), değilse 0.
- `--tokens <json>`, `--out <başlık>`: varsayılanları geçersiz kılar. Yanlış kullanımda çıkış 2; jeton hatalarında stderr'e yazıp çıkış 1.

## Bağlantılar
- **Kullananlar:** `.github/workflows/build.yml` (`python3 -I tools/gen_ui_tokens.py --check`); geliştirici jeton değişince elle.
- **Testleri:** ayrı birim testi yok; `--check` CI'da bayatlığı yakalar. Eşleniği `tools/tokens_check.py` (CLAUDE.md'ye göre).

## Dikkat
`src/app/ui_tokens.h` üretilmiş dosyadır; elle düzenlenmez, `tokens.json` değiştirilip betik çalıştırılır.
