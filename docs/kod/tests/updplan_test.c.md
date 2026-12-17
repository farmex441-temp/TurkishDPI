# `tests/updplan_test.c`

**Özet:** Otomatik güncelleyicinin saf kararlarını (`src/app/updplan.c`) sınar: zamanlama, kurulum anı, başarısız etiket belleği, kurulum günlüğü, manifest ve WinDivert takas planı.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok; ASan altında da koşar)
- **Başlık/eş dosya:** `src/app/updplan.h`

## Ne yapar
Beklentilerin çoğu testte `updplan.h`'de yazılan kurallardan bağımsız olarak elle yazılmış tablolardır; vakalar o tablolara karşı tüm kombinasyonlarda koşar. `main` sırayla şunları çağırır.

## Vaka grupları
- `test_schedule`: her başarısızlık sayısı için bekleme süresi (`updplan_wait_s`), jitter aralığı ve uçları, saatin geri gitmesi, hiç koşmamış kontrol.
- `test_moment`: kurulum anının bütün olgu kombinasyonları (boşta/gecikmiş eşiklerin sınırları, tüm QUNS değerleri ve bilinmeyenler).
- `test_tags`, `test_fails`: başarısız etiket belleği, hata gösterimi, başarılı kontrol + başarısız indirme sonrası sayaç, açılışta onarım.
- `test_manifest`: gidiş-dönüş, bozuk dosya listesi, her bayt değişikliği/silme/kesme (çökme yok; ayrışan her şey aynı kanonik metne geri yazılır); WinDivert'li ve olmayan örnek.
- `test_swap`: WinDivert takas planı: zip içeriği x klasör durumu x gereken sürücü.
- `test_journal_format`, `test_journal_identity`, `test_journal_action`, `test_journal_steps`: kurulum günlüğü (S3) biçim 2 gidiş-dönüşü, her bayt değişikliği, bozuk günlük listesi, 2.1.0 ve sonraki biçimler; hangi exe'nin çalışacağı; onarım eylemi ve adımı her olgu kombinasyonu için.

## Derleme ve çalıştırma
- Otomatik listede: `updplan_test|tests/updplan_test.c src/app/updplan.c src/app/updpkg.c|-Isrc/app|-`.
- MSVC: dosya başındaki yorum `/Isrc/app tests/updplan_test.c src/app/updplan.c src/app/updpkg.c`.
- Ubuntu ASan/UBSan işinin `TEST_ONLY` listesinde var.
- Çıktı: `updplan_test: N checks, M failures`; hata varsa 1 döner (ilk 40 hata yazılır).

## Bağlantılar
- **Kullandıkları:** `src/app/updplan.c`, `src/app/updpkg.c`.
- **Testleri:** gerçek dosyalarla yarı: `tests/upd_swap_test.c`.

## Dikkat
Dosya ~44 KB; sayfa başlık yorumu ve işlev adlarına dayanır, tabloların her satırı okunmadı.
