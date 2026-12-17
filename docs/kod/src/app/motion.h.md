# `src/app/motion.h`

**Özet:** Arayüzün hareket saatinin arayüzü: yumuşatma eğrileri, animasyon yuvası `motion_t` ve zamanı dışarıdan alan yardımcılar.

- **Katman:** uygulama (saf yardımcı)
- **Saf mı:** evet (Win32 yok, `tests/motion_test.c` ile pencere olmadan denenir)
- **Başlık/eş dosya:** `motion.c`

## Ne yapar
- Zamanı çağıran verir: tek yönlü artan, 64 bit milisaniye (`motion_ms_t`; `ui.c` `QueryPerformanceCounter` kullanır), 49 günde taşma yok.
- Eğriler: `MOTION_LINEAR`, `MOTION_OUT` (cubic-bezier 0.22, 1, 0.36, 1), `MOTION_IN_OUT` (0.65, 0, 0.35, 1). Son kare tam bitiş değerine oturur.
- Azaltılmış hareket ya da gizli pencerede `instant` ile animasyon hemen bitmiş sayılır.
- "Solma" alfa değil, düz arka plana doğru renk karışımıdır (`motion_lerp_rgb`).

## Önemli işlevler ve veriler
- `motion_t`: `start`, `duration`, `curve`, `from`, `to`, `running`.
- `motion_start`, `motion_set`, `motion_progress`, `motion_value`, `motion_done`, `motion_settle`, `motion_finish`, `motion_finish_all`, `motion_any_running`.
- `motion_ease`, `motion_bezier`: eğri değerlendirmesi.
- `motion_cycle`: belirsiz çark gibi dönen animasyonun [0,1) evresi; `motion_frame`: sınırlı kare hızında kare numarası, yalnızca değişince yeniden çizmek için.

## Bağlantılar
- **Kullandıkları:** başlık hiçbir şeye dayanmaz; `motion.c`, `ui_tokens.h` sabitlerini kullanır.
- **Kullananlar:** `src/app/ui.c`.
- **Testleri:** `tests/motion_test.c` (otomatik listede).

## Dikkat
Başlık yorumu tasarım kuralını `docs/design/V3-SPEC.md` bölüm 8'e bağlar; o belge bu sayfada okunmadı. Saat geriye giderse ilk kare tutulur (`motion_progress` 0 döner).
