# `tests/ctlrules_test.c`

**Özet:** `src/app/ctlrules.c` içindeki denetleyici kurallarının (kısmi mod, bekçi kararı, çökme sonrası yeniden başlatma, duraklatma, site silme, ağ değişikliği vb.) saf mantık birim testi.

- **Katman:** birim testi
- **Saf mı:** evet (Win32/WinDivert yok, ağ yok, yönetici hakkı gerekmez)
- **Başlık/eş dosya:** `src/app/ctlrules.h`, `src/app/ctlrules.c`, `src/app/diag.h`

## Ne yapar
Her beklenti, `ctlrules.h` başlığında yazılan kuraldan çıkarılmıştır; adlandırılmış vakalar `docs/arastirma/ogrenme-ve-hatalar.md` 1. bölüm A'daki hata senaryolarıdır (A1-A6, A10, A11). Dosya tek bir `CHECK(cond, ...)` makrosu kullanır; başarısızlıkta ilk 40 hata `FAIL dosya:satır` olarak yazılır, sonunda `all passed (N checks)` ya da `N failures in M checks` basılır.

## Vaka grupları (`main` bu sırayla çağırır)
- 3.0.0 grubu: `test_method_changed`, `test_diag_one`, `test_diag_name_based`, `test_method_masks` (sağlayıcı yöntem değiştirdi / site tanısı); zamanlı duraklatma `test_pause_cmd`, `test_pause_due`, `test_pause_wall`, `test_pause_left`; site silme `test_remove`, `test_join`; `test_scan_stop`, `test_home_codes`.
- A1: `test_health` (kısmi mod ve bekçi kararı; küçük aralıklarda tüm kombinasyonlar, dosyadaki `health_model` referans modeline karşı), `test_watch` (kısmi moda girip çıkma).
- A2/A3/A6/A11: `test_crash`, `test_records`, `test_netchange_during_start`, `test_net_yield`.
- Bekçi zamanlaması ve 3.1.0 A4: `test_wd_deadline` (mutlak son tarih), `test_attention` (dikkat denetimi), `test_watch_interval` (bekleme aralığı), `test_yield_reset`, `test_idle_check`, `test_managed_mismatch`.
- A4/A5/A10/A11: `test_slots` (hızlı tur), `test_split` (yerleşik hedefler ile kullanıcı siteleri), `test_rows` (pencere satırları), `test_mask` (`config_save` değişen anahtarlar).

## Bağlantılar
- **Kullandıkları:** `src/app/ctlrules.c`; tür değerleri için `diag.h`.
- **Kullananlar:** yalnız CI/derleme betiği.
- **Otomatik listede mi:** evet, `.github/scripts/build-tests.sh` içinde `ctlrules_test|tests/ctlrules_test.c src/app/ctlrules.c|-Isrc/app|-` (kütüphane yok).

## Derleme ve çalıştırma
`bash .github/scripts/build-tests.sh gcc build/tests` ile (`-Wall -Wextra -Werror`) ya da dosya başındaki MSVC satırıyla: `/Isrc/app tests/ctlrules_test.c src/app/ctlrules.c`. Özel argüman yok; çıkış kodu hata varsa 1.

## Dikkat
Dosya 1700 satırı aşar; bu sayfa yapıyı ve grup başlıklarını anlatır, her vakanın ayrıntısını değil. Özel bir tuzak yok.
