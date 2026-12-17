# `src/app/updplan.c`

**Özet:** `updplan.h`'daki güncelleme kararlarının, günlük ve hazırlama bildirimi ayrıştırıcılarının ve WinDivert takas planının gerçeklemesi.

- **Katman:** uygulama
- **Saf mı:** evet
- **Başlık/eş dosya:** `updplan.h`

## Ne yapar
- `UPDPLAN_ITEMS` tablosunu ve `updplan_item_index`'i tanımlar.
- `updplan_wait_s`: temel süre (hata sayısına göre 6 saat, 1 saat, 6 saat, 24 saat) ve `base/12` kadar sapma; `rnd % (2*j+1)` ile `[base-j, base+j]`. `updplan_next_check` geçmişte kalmış zamanı `now`'a çeker.
- `updplan_moment` karar zinciri `updplan.h` sayfasındaki sıradadır; `updplan_moment_name` günlük için kısa İngilizce adlar verir ("waiting: ...").
- Günlük ayrıştırma: `updplan_journal_parse` önce başlığı okur; `jparse_v2` satır sırasını katı uygular (`jkey`, `jfid`, `jstr`, `jaside_of`, `jname_ok`); bilinmeyen/tekrarlı/sırasız satır, kötü onaltılık, çok uzun alan, eksik son satır sonu ya da NUL bayt günlüğü kullanılamaz yapar. `jparse_v1` yalnızca tag/dir/exe okur.
- Günlük yazma (`updplan_journal_head/wd/exeaside`): değerleri doğrular, sığmazsa ya da geçersizse 0 döner.
- `updplan_journal_exe_is`: çalışan exe'nin `self`/`new` ile eşleşmesi; hem ikisiyle eşleşen ya da yalnızca kimliği eşleşip özeti eşleşmeyen `OTHER` sayılır.
- `updplan_journal_action` ve `updplan_journal_wd_step`: eylem tabloları (ayrıntı `updplan.h` sayfasında).
- Hazırlama bildirimi: `updplan_manifest_parse` / `_write` / `_equal` (`UPDPLAN_MANIFEST_MAX` 2048; `"\r\n"` kabul edilmez; exe bulunmak zorundadır; boyut 1..`UPD_MAX_ENTRY`).
- `updplan_swap_plan`: WinDivert öğelerinden her biri için paketteki ve klasördeki duruma göre `NONE/KEEP/REPLACE/ADD`.

## Önemli işlevler ve veriler
- Dışa açık işlevler `updplan.h`'dadır; içeride `hexval`, `next_line`, `fid_eq`.

## Bağlantılar
- **Kullandıkları:** `updplan.h`, `updpkg.h` (`UPD_MAX_ENTRY`, etiket denetimi), `<stdio.h>`, `<string.h>`.
- **Kullananlar:** `src/app/app.c` (`updplan_repair_at_start`), `src/app/system.c`, `src/app/update.c`; testlerde `upd_swap_test`, `upd_stage_test`, `pfcopy_test` ile birlikte derlenir.
- **Testleri:** `tests/updplan_test.c` (`.github/scripts/build-tests.sh` listesinde).

## Dikkat
- Biçim ayrıntılarında tek bir fazladan boşluk bile günlüğü geçersiz yapar; bu bilerek katıdır (kurtarma yalnızca emin olduğu dosyalara dokunur).
- Dosya adı alanları 800 bayt (`UPDPLAN_JOURNAL_STR`) ve günlüğün tamamı 4096 bayt (`UPDPLAN_JOURNAL_MAX`) ile sınırlıdır.
- Bu dosya tamamı satır satır okunarak değil, başlık, karar işlevleri ve işlev listesi üzerinden yazıldı: günlük ayrıştırıcıların iç ayrıntıları (`jparse_v2` vb.) başlık açıklamasından aktarıldı, satır satır doğrulanmadı.
