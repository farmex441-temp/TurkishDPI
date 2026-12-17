# `tests/learn_test.c`

**Özet:** Ağ başına öğrenmeyi (`src/app/learn.c`): saklanan kayıtlar, yaşlanma, ön ayar sıralaması, ağ bölümleri ve ağ kimliğini kapsamlı biçimde sınayan en büyük birim testlerinden biri.

- **Katman:** birim testi
- **Saf mı:** evet (Windows başlığı yok; Linux'ta ASan/UBSan altında da derlenir)
- **Başlık/eş dosya:** `learn.h`

## Ne yapar
Puanlar tamsayı olarak (`learn_score_q`, `LEARN_SCORE_ONE`) karşılaştırılır; hiçbir yerde kayan noktalı eşitlik yoktur. Yardımcılar: `rec()` ile kayıt kurar, `sane()` ile kaydın değişmezlerini denetler (deneme/başarı/ms/gün sınırları, `o100 <= t100`, `fast_day`), `score_ok()`, Newton ile libm'siz `sqrt_ref()` ve Wilson alt sınırı (z=1) çift duyarlıklı referansı; sabit tohumlu xorshift üreteci (`rnd`, `chance`). Tarih sabittir (`TODAY` 20406).

## Vaka grupları
- Saklanan değer: `test_parse_compat` (v2.0.2 uyumu), `test_parse_old_lines`, `test_parse_damaged`, `test_parse_fuzz`.
- Yaşlanma ve unutma: `test_ageing_basic`, `test_ageing_longrun`, `test_ageing_change`, `test_forgetting`, `test_clock`, `test_day`, `test_reduce`.
- Sıralama: `test_score_table`, `test_order_rules`, `test_order_speed`, `test_known`, `test_incumbent`, `test_incumbent_noise`, `test_order_fuzz`, `test_fast`, `test_dead_preset`.
- Sağlamlık: `test_robust`.
- Ağ ve bölümler: `test_net_id`, `test_section`, `test_prune`, `test_peek_cache`.
- `test_reduce` bilerek sonda ve kendi üretecini kullanır: diğer testlerin rastgele dizileri değişmez.

## Derleme ve çalıştırma
Otomatik listede VAR: `tests/learn_test.c src/app/learn.c`, `-Isrc/app`; sanitizer işinin `TEST_ONLY` listesinde de koşar. Elle: `gcc -O2 -Wall -Wextra -Isrc/app tests/learn_test.c src/app/learn.c -o build/learn_test`. MSVC satırı ilk satırda. Çıktı: `learn_test: all N checks passed`, hata varsa `N of M checks FAILED` ve çıkış 1. Özel bağımsız değişken yok.

## Bağlantılar
- **Kullandıkları:** `src/app/learn.c`, `learn.h`.
- **Kullananlar:** yok.

## Dikkat
Sayfa dosyanın tamamı okunarak yazılmadı (yaklaşık 78 KB); başlık, yardımcılar, işlev listesi ve `main` okundu.
