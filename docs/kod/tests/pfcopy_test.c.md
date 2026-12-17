# `tests/pfcopy_test.c`

**Özet:** Oturum açma görevinin korumalı Program Files kopyasıyla ilgili `src/app/system.c` mantığını (görev planı, kopya bütünlüğü, görev komutu, eski `.new` temizliği) gerçek dosyalarla, yükseltmesiz sınayan birim testi.

- **Katman:** birim testi
- **Saf mı:** hayır (gerçek dosya ve görev XML'i kullanır; `%ProgramFiles%` gerçek klasörüne hiç dokunmaz)
- **Başlık/eş dosya:** `src/app/system.c` (doğrudan `#include "system.c"` ile içeri alınır, `UPD_TEST` kancalarıyla)

## Ne yapar
`system.c`'yi kaynak olarak içine alır ve bağlandığı her şeyi taklitle (stub) değiştirir:
`probe_tcp_connect_ms`, `sysdll_winhttp_tls`, `sd_WinHttp*` işaretçileri, `upd_test_hook`, `sha256_mem`,
`windivert_file_pinned`. "Sabitli" dosya, içinde `PIN:<adı>` yazan dosyadır. Sahiplik denetimi
`installed_owner_ok` kancasıyla `g_owner_ok` anahtarına bağlanmıştır (testin yarattığı dosyalar kullanıcıya aittir).

## Test grupları (`g_case` adları)
- `plan`: `sys_autostart_plan` kararı (kopya yapıldı / yapılamadı, tam kopya ve sürüm, 1.x asla korunmaz, "bilinemiyor" yalnızca görev korumalı kopyayı çalıştırıyorsa `AS_PLAN_KEEP`).
- `task command`: `sys_task_command_kind`; görev XML'inden komutun korumalı kopya olup olmadığı. `mutate_check` ile bağımsız kaba denetim yapılır: bozulmuş (mutasyon) belgelerde `PROTECTED` sonucu yalnızca belge kurallara uyuyorsa çıkabilir. Ayrıca `autostart_register`'ın yazdığı XML ve (varsa) bu makinenin gerçek görevi salt okunur sorgulanır.
- Kopya bütünlüğü (`installed_set_ok`) dosya sistemi senaryoları, `pfcopy_test.dir` içinde: `complete`, gereken sürücü eksik/yabancı, DLL eksik/yabancı/klasör, başka sürücü var, pinsiz derleme, exe eksik / sürümsüz / ikinci adlı, sahip Administrators/SYSTEM değil, başka süreç dosyayı açık tutuyor ("bilinemiyor", -1), yabancı DLL ve tutulan sürücü, `newer copy` (yeni kopyada yalnızca yapı).
- `stale .new`: yalnızca bilinen ada ait `<ad>.new` silinir (`remove_stale_new`).

## Derleme ve çalıştırma
- Otomatik listede: `pfcopy_test`; kaynaklar `tests/pfcopy_test.c src/app/updpkg.c src/app/updplan.c`, bayraklar `-DUPD_TEST -Isrc/app -Isrc/engine -Itests`, kitaplıklar `-ladvapi32 -lshell32 -lole32 -luuid -lws2_32`.
- Çalışma klasörünün altında `pfcopy_test.dir` oluşturur; yol `MAX_PATH - 40`tan uzunsa 2 ile çıkar.
- Yönetici hakkı gerekmez.

## Dikkat
Adında "update/install/setup/patch" geçmez (bkz. proje kuralı); bu yüzden `pfcopy_test` adı seçilmiştir. Bu sayfa dosyanın tamamı okunarak yazılmadı; başlık, taklitler, grup adları (`g_case`) ve `main` başı okundu.
