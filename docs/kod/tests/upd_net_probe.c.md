# `tests/upd_net_probe.c`

**Özet:** Güncelleyicinin 1. aşamasını GitHub'daki YAYINLANMIŞ sürüme karşı elle denemek için araç: son sürümü sorar, indirir, doğrular, sahneler, sahte bir uygulama klasörüne kurar, geri alır, tekrar kurar ve onaylar.

- **Katman:** elle çalıştırılan araç (ağ gerektirir)
- **Saf mı:** hayır
- **Otomatik listede:** hayır (`build-tests.sh`'de yok; ağ ister)

## Ne yapar
Yükseltme gerekmez, gerçek hiçbir yere kurulum yapmaz. Çalışma klasörü altında `upd_net_probe\update` ve `upd_net_probe\app` oluşturur.
1. `sys_check_update` ile son etiketi bulur (argüman verilmezse); sürüm güncelse etiket olarak bu sürümün etiketi kullanılır.
2. `sys_update_stage`: `SHA256SUMS.txt` ve paket indirilir, doğrulanır, sahneye açılır; `sys_update_staged` ile sahne okunur, bellek unutulup (`stage_mem_set(NULL)`) yalnızca diskteki bildirimle yeniden denenir.
3. "app" klasörüne eski içerikli sahte `TurkishDPI.exe`, `WinDivert.dll`, `WinDivert64.sys` konur; iki tur: `sys_update_install_staged`, ilk turda `sys_update_rollback` ve `sys_update_cleanup`, ikinci turda `sys_update_commit`.
4. Kurulan exe sahnedekiyle bayt bayt (SHA-256) karşılaştırılır, PE sürümü yazılır.
Toplam: 1 API isteği + 2 indirme.

## Derleme ve çalıştırma
Dosya başındaki satır: `x86_64-w64-mingw32-gcc -DUPD_TEST -Isrc/app -Isrc/engine -Itests tests/upd_net_probe.c src/app/updpkg.c src/app/updplan.c src/app/sysdll.c -ladvapi32 -lshell32 -lole32 -luuid -lws2_32 -o upd_net_probe.exe`. Çalıştırma: `upd_net_probe.exe [etiket]`. Çıkış 0 yalnızca `upd_net_probe: ok` ise.

## Dikkat
- `system.c` doğrudan `#include` edilir (`UPD_TEST` kancalarıyla); sürücü sabitleme, TCP bağlantı ve `upd_test_hook` yerine kod içi yer tutucular vardır; SHA-256 Windows CryptoAPI'den gelir. Sahne klasörü güvenliği (`stage_secure`) sahte `stub_secure` ile değiştirilir.
- "Bu sürüm" 1.0.0 sayılır (`installed_this_ver`), bu yüzden her sürüm yeni görünür.
- Adında "update/install/setup/patch" yok (`upd_` önekli ad CLAUDE.md kuralına uygun).
