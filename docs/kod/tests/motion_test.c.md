# `tests/motion_test.c`

**Özet:** Arayüzün hareket saatini (`src/app/motion.c`) ve üretilmiş `src/app/ui_tokens.h` içindeki renk makrosunu sınayan, libm kullanmayan birim testi.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok)
- **Başlık/eş dosya:** `motion.h`, `ui_tokens.h` (betikle üretilir)

## Ne yapar
Bağımsız bir referans kullanır: `ref_bezier` eğrinin parametresini 200000 küçük adımla gezip x'e en yakın y'yi alır (Newton yok, `motion.c` ile ortak kod yok).

## Vaka grupları
- `test_curves`: `MOTION_LINEAR`, `MOTION_OUT`, `MOTION_IN_OUT`; f(0)=0, f(1)=1, aralık dışı değerlerin sıkıştırılması, tekdüzelik ve [0,1] içinde kalma, referansla uyum.
- `test_slots`: `motion_start`, `motion_value`, `motion_done`; taze (sıfır) yuva durağandır; başlangıç zamanı 2^32 ms'yi aşar (32 bit taşma yok); 199. ms henüz bitmemiş.
- `test_many`: `motion_any_running` (boş yuvalar dahil) ve `motion_finish_all`.
- `test_colour`: `motion_lerp_rgb` (uçlar tam, kanal sızması yok, sıkıştırma) ve `TOK_COLORREF` (0xRRGGBB -> 0x00BBGGRR), `TOK_COLOR_DARK_BG_BASE == 0x101114`, `TOK_COLOR_LIGHT_BG_BASE == 0xF6F7F9`.
- `test_cycle`: `motion_cycle` döngü oranı (çeyrek, sarma, başlangıçtan önce, dönem 0) ve 30 fps sınırı.

## Derleme ve çalıştırma
Otomatik listede VAR: `tests/motion_test.c src/app/motion.c`, `-Isrc/app`; sanitizer işinin `TEST_ONLY` listesinde de koşar. Elle: `gcc -Isrc/app tests/motion_test.c src/app/motion.c -o motion_test` ya da `cl /std:c17 /Isrc\app tests\motion_test.c src\app\motion.c`. Çıktı: `motion_test: N checks, M failures`; hata varsa çıkış 1.

## Bağlantılar
- **Kullandıkları:** `src/app/motion.c`, `src/app/ui_tokens.h` (`tools/gen_ui_tokens.py` üretir; CI `--check` ile denetler).
- **Kullananlar:** yok.

## Dikkat
Renk değerleri üretilmiş başlığa bağlıdır; tasarım belirteçleri değişirse `test_colour` içindeki sabitler güncellenmelidir.
