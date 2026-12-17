# `src/app/system.h`

**Özet:** `system.c` dosyasının dışa açtığı işlevlerin ve sabitlerin bildirimidir: rakip araç denetimi, vekil onarımı, güncelleme denetimi, güvenli klasör, Program Files kopyası, oturum açma görevi planı ve iki aşamalı güncelleme.

- **Katman:** uygulama
- **Saf mı:** hayır (bildirim; `system.c` Win32 kullanır). İçindeki iki işlev (`sys_task_command_kind`, `sys_autostart_plan`) saf mantıktır.
- **Başlık/eş dosya:** `system.c`

## Ne yapar
Başlık yalnızca bildirim ve sözleşme açıklamaları taşır; davranış `docs/kod/src/app/system.c.md` sayfasında anlatılır. Açıklamalar önemlidir, çünkü dönüş değerlerinin anlamı burada yazılıdır.

## Önemli işlevler ve veriler
- `sys_find_rival`, `sys_proxy_broken`, `sys_proxy_repair`, `sys_check_update` (1 daha yeni, 0 güncel, -1 denetim başarısız), `sys_uninstall`.
- `sys_secure_dir(dir, users_read)`, `sys_set_default_owner()`, `sys_install_dir()`, `sys_install_copy()` (`existing`/`existing_ver` ile mevcut korumalı kopyanın hükmünü de geri verir).
- `AS_TASK_*` (`NONE`, `PROTECTED`, `ELSEWHERE`, `UNREADABLE`) ve `sys_task_command_kind()`: mevcut görevin neyi çalıştırdığı.
- `AS_PLAN_*` (`NONE`, `REGISTER`, `REGISTER_EXISTING`, `DELETE`, `KEEP`) ve `sys_autostart_plan()`: kopya sonrası görevle ne yapılacağı (saf).
- Güncelleme aşama 1 (güncelleme iş parçacığı): `sys_update_stage()`, `sys_update_staged()`, `sys_update_unstage()`, `sys_update_stage_stop()`.
- Güncelleme aşama 2 (denetleyici, motor durmuşken): `sys_update_install_staged()` (1 / 0 + `*busy` / -1 reddedildi / -2 klasör doğrulanmadı), `sys_update_txn_lock()`, `sys_update_commit()`, `sys_update_rollback()`, `sys_update_recover()`.
- Başlangıç onarımı ve temizlik: `sys_update_repair()` (0..4, -1), `sys_update_cleanup_in()`, `sys_update_cleanup()`, `sys_uninstall_install_dir()`.
- `upd_txn_t`: opak işlem türü (tanımı `system.c`'de).

## Bağlantılar
- **Kullandıkları:** `<stddef.h>`, `<wchar.h>`; sözleşmede `updplan.h` anılır.
- **Kullananlar:** `app.c`, `autostart.c`, `update.c`, `engine_proc.c`, ayrıca güncelleme/kopya testleri.
- **Testleri:** `system.c` sayfasına bakın.

## Dikkat
- `sys_update_install_staged` dönüşünde `-2` ise `*self_exe` geçersizdir ve klasör doğrulanmamıştır: o dosya adı altındakini başlatmak yasaktır, önce `sys_update_recover` denenir.
- `sys_update_repair` yalnızca çalışan exe'nin kendi günlüğü için dosya değiştirir; `app.c`'nin çalışan exe kilidini (`lock_self_exe`) tuttuğuna dayanır.
