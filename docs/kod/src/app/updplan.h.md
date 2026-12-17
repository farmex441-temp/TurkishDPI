# `src/app/updplan.h`

**Özet:** Otomatik güncelleyicinin bütün kararlarını ve dosya biçimlerini (zamanlama, kurulum anı, kurulum günlüğü, hazırlama bildirimi, WinDivert değiştirme planı, hatalı sürüm hafızası) saf C olarak bildirir.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 yok; `update.c` ve `system.c` olguları toplar, burası yanıtlar)
- **Başlık/eş dosya:** `updplan.c`

## Ne yapar
- **Paket dosyaları:** `UPDPLAN_ITEMS` (9 öğe): 0 exe, 1 `WinDivert.dll`, 2 `WinDivert64.sys`, 3 `WinDivert32.sys`, 4.. lisans/okuBeni metinleri. `updplan_item_index(ad)` büyük/küçük harfe duyarsız arar.
- **Zamanlama:** ilk kontrol `UPDPLAN_FIRST_DELAY_S` (2 dk), aralık 6 saat, ardışık hata başına bekleme 1 saat -> 6 saat -> 24 saat; her bekleme +-1/12 sapma. `updplan_wait_s`, `updplan_next_check` (hiç denenmediyse ya da saat geri gittiyse hemen).
- **Kurulum anı:** `updplan_facts_t` -> `updplan_moment`: `UPDPLAN_INSTALL` ya da bir bekleme nedeni. Sıra: çakışma sorusu açıksa bekle; kullanıcı tıkladıysa kur; otomatik kapalıysa bekle; bu çalıştırmada vazgeçildiyse sonraki açılış; denetleyici meşgulse bekle; oturum "yok" (kilitli) ise 60 sn kesintisiz sonra kur; tam ekran/oyun/sunum bekle; kendi pencerem kullanımdaysa orada "Şimdi kur" sun; hazırlanalı bir hafta ve bir saat girdisizlik ve Windows bildirim kabul ediyor ve ön plan masaüstü ise kur; yoksa bekle.
- **Hata gösterimi:** `updplan_show_failure` ve `updplan_fails_after` (kontrol/indirme/doğrulama/hazırlama hatası bir artış; "iş bitti" 0'lar; üst sınır 1000).
- **Açılışta onarım:** `updplan_repair_at_start(started_by_update, selftest)`: yalnızca normal açılışta.
- **Kurulum günlüğü** (`journal.txt`): biçim 2 sıralı satırlar (`tag`, `from`, `dir`, `exe`, `self`, `new`, `wd` 0-3, `exeaside`), biçim 1 (2.1.0) yalnızca tag/dir/exe için okunur ve eyleme alınmaz; N>2 başlıklı günlük "sonraki sürümün" sayılır. Ayrıştırma (`updplan_journal_parse`) ve satır yazıcıları (`updplan_journal_head/wd/exeaside`).
- **Günlük eylemi:** `updplan_journal_action(updplan_jfacts_t)`: aynı yer + çalışan exe günlükteki `self` ve sürüm `from` ise `UPDPLAN_JA_ROLLBACK`; exe `new` ve sürüm `tag` ise `UPDPLAN_JA_COMPLETE`; 2.1.0 günlüğü ve okunamayan günlük `DROP`; başka her şey `UPDPLAN_JOURNAL_KEEP_S` (2 gün) yaşından küçükken `KEEP`, sonra `DROP`.
- **WinDivert dosyası adımı:** `updplan_journal_wd_step(action, added, at_name, aside)`: ROLLBACK'te eklenen dosya yan tarafa taşınır (`ASIDE`, doğrudan silinmez), değiştirilen geri konur (`RESTORE`/`PUT_BACK`), meşgulse `RETRY`, başka bir şey varsa `LEAVE`; COMPLETE'te eksik `CREATE`.
- **Hatalı sürüm hafızası:** `updplan_strike`, `updplan_tag_allowed`, `updplan_failed_cleared`; `UPDPLAN_STRIKES` = 2.
- **Hazırlanmış sürüm tutma:** `updplan_keep_staged(check, latest, staged)`.
- **Hazırlama bildirimi** (manifest): `TurkishDPI staged update 1` ... `file <ad> <boyut> <sha256>` ... `end`; ayrıştırma, yazma, eşitlik.
- **Takas planı:** `updplan_swap_plan(in_zip, folder, needed_sys, action)`: pakette `WinDivert.dll` ya da bu sistemin sürücüsü yoksa 0 (reddedilir); pakette olmayan dosya olduğu gibi kalır.

## Bağlantılar
- **Kullandıkları:** `<stddef.h>`, `<stdint.h>`; gerçeklemede `updpkg.h`.
- **Kullananlar:** `src/app/app.c`, `src/app/system.c`, `src/app/update.c`, `src/app/updplan.c`, `tests/updplan_test.c`.
- **Testleri:** `tests/updplan_test.c` (listede; `updplan.c` + `updpkg.c`).

## Dikkat
- Onarım yalnızca günlüğün ait olduğu exe için çalışır (aynı klasör ve ad, çalışan dosya günlükteki `self` ya da `new` ile birim numarası + dosya kimliği + SHA-256 olarak eşleşmeli); sonradan çıkarılan bayt-bayt aynı kopya yeni dosya kimliği taşıdığı için eşleşmez.
- Günlüğün biçimini değiştirmek eski exe'lerin günlüğü okumasını etkiler; sürüm numarası başlıkta tutulur.
