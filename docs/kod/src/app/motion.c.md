# `src/app/motion.c`

**Özet:** Arayüz animasyonlarının saf hesabı: cubic-bezier yumuşatma, ilerleme/değer hesabı, renk karışımı ve kare numarası; libm kullanmaz.

- **Katman:** uygulama (saf yardımcı)
- **Saf mı:** evet
- **Başlık/eş dosya:** `motion.h`

## Ne yapar
- `motion_bezier`: x'e karşılık gelen t'yi önce Newton yöntemiyle (en çok 8 adım), yakınsamazsa ikiye bölme ile (64 adım) bulur, sonra y eğrisini değerlendirir. x1, x2 0..1 aralığında olmalı.
- `motion_ease`: sınırları 0..1'e kırpar; `MOTION_OUT` ve `MOTION_IN_OUT` için `ui_tokens.h` içindeki `TOK_MOTION_CURVE_*` sabitlerini kullanır.
- `motion_start`: `instant`, süre <= 0 ya da `from == to` ise `running` 0 kalır.
- `motion_progress`/`motion_value`: bitince tam `to` döner; başlangıçtan önceki saat 0 ilerleme verir.
- `motion_lerp_rgb`: üç kanalı ayrı ayrı karıştırır, t = 0 ve t = 1'de tam girdiyi döndürür.

## Önemli işlevler ve veriler
- `clamp01`: NaN'ı da 0 yapar.
- `motion_settle`: süresi dolmuş yuvayı dinlenmiş işaretler, hâlâ koşuyorsa 1 döner.
- `motion_any_running`: zamanlayıcının devam edip etmeyeceğini söyler.

## Bağlantılar
- **Kullandıkları:** `motion.h`, `ui_tokens.h`.
- **Kullananlar:** `src/app/ui.c`.
- **Testleri:** `tests/motion_test.c` (`motion_test|tests/motion_test.c src/app/motion.c`).

## Dikkat
`motion_set` yuvayı dinlenmeye alır; `motion_value` bundan sonra `to` döner. Özel bir tuzak yok.
