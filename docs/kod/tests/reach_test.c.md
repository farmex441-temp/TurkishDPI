# `tests/reach_test.c`

**Özet:** `src/app/reach.c` (3.0.0: ulaşılamayan yerleşik hedeflerin gizlenmesi/yeniden denenmesi) için saf, saatsiz birim testi.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 ve saat yok; tüm zamanlar parametre)
- **Başlık/eş dosya:** `src/app/reach.h`, `reach.c`

## Test grupları
- `test_classify`: tek testin hükmü; "böyle bir ad yok" yalnızca kontrol adı aynı turda çözülmüşse, IP engeli yalnızca bağlantı kanıtlanmışsa; sahte NXDOMAIN hedefi asla gizlemez (S2).
- `test_pair`: çift kuralı; en az 600 sn arayla iki IP hükmü (599/600 sınırı), 7 gün sınırı.
- `test_flapping`: gelgit yapan hükümler birikmez.
- `test_schedule`: yeniden kontrol takvimi (1 sa, 6 sa, 24 sa, sonra 3 günde bir; her sınır).
- `test_back`: açılan hedef hemen yeniden sayılır.
- `test_clock`: saat geri giderse en çok bir gün duraklama, fazlası durumu unutturur.
- `test_quiet`: 60 sn kuralı (59 999 / 60 000 ms).
- `test_score`: bir yöntemin açabildiği hedef asla gizlenmez; boş gerekli küme; hiçbiri açık değilse 0.
- `test_store`: saklanan metin (gidiş-dönüş, düşmanca girdi, doyma, yalnızca verilen adlar yazılır).
- `test_codes`: kod adları.

## Derleme ve çalıştırma
- Otomatik listede: `reach_test`, kaynaklar `tests/reach_test.c src/app/reach.c`, `-Isrc/app`. Argüman yok; `main` `test_codes` ile biter.

## Bağlantılar
- **Kullandıkları:** `reach.h`.
- **Kullananlar:** CI test işleri.

## Dikkat
Özel bir tuzak yok.
