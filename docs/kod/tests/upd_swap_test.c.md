# `tests/upd_swap_test.c`

**Özet:** Güncellemenin dosya kuran yarısını (`upd_install_files`, commit ve geri alma, `src/app/system.c`) gerçek dosyalar üzerinde, yükseltilmeden ve ağsız sınar.

- **Katman:** birim testi (gerçek dosya sistemi; Windows'a özgü)
- **Saf mı:** hayır (Win32 dosya işlemleri kullanır; `system.c` doğrudan `#include` edilir)
- **Başlık/eş dosya:** `testroot.h` (test klasörünü oluşturma), `src/app/system.c`

## Ne yapar
- `system.c` dosyasını `#include "system.c"` ile içine alır (`-DUPD_TEST` kancalarıyla) ve `system.c`'nin bağlandığı WinHTTP/probe işlevlerinin boş taklitlerini tanımlar.
- Çalıştığı klasörün altında `upd_swap_test` adlı yeni bir klasör açar, işi bitince siler; kurulu bir kopyaya dokunmaz.
- Sahte `TurkishDPI.exe` çalışan exe rolünü oynar ve `lock_self_exe` gibi kilitlenir (okuma, yalnız okumayı paylaş). Yanında `WinDivert.dll` ve `WinDivert64.sys` durur; test 64 bit Windows ister, değilse 2 ile çıkar.
- Riskli anlarda bir kanca (hook) aynı kullanıcının başka sürecini oynar: ad işgal eder, yeni dosyayı tutar ya da değiştirir, eski dosyayı tutar, klasörü yeniden adlandırır.

## Vaka grupları
- Saf yardımcılar: `path_join`/`wfmt` tam sığma sınırı; `upd_leftover` artık-dosya desenleri (`.old`, `.upd-new`, WinDivert dosyaları; eşleşen ve eşleşmeyen adlar).
- Başarı (WinDivert aynı / değişmiş / eklenmiş), `commit` (metin dosyaları ancak o zaman değişir) ve geri alma (her dosya bayt bayt eski, eski exe yeniden kilitli).
- Paketten WinDivert dosyası eksik: reddedilir.
- WinDivert ve exe adımlarının her birinde enjekte edilen hata: ya hepsi ya hiçbiri.
- Kullanımdaki WinDivert dosyası: değişiklik yok, "busy".
- Yetkisiz kullanıcının yeni yerleştirilen dosyaları yazamaması (`unpriv_token`), kullanıcının kurulu dosyaları silmesi.
- Yeni exe'nin tutulması (silme paylaşımlı / paylaşımsız), çalışan exe'nin kilit açıkken tutulması, geri almada tutulan yeni exe.
- Görüntü olarak eşlenmiş dosya: yazılamaz/silinemez ama yeniden adlandırılabilir; temizlik eşliyken dokunmaz, sonra siler.

## Derleme ve çalıştırma
- Otomatik listede: `.github/scripts/build-tests.sh` içinde `upd_swap_test|tests/upd_swap_test.c src/app/updpkg.c src/app/updplan.c|-DUPD_TEST -Isrc/app -Isrc/engine -Itests|-ladvapi32 -lshell32 -lole32 -luuid -lws2_32`.
- Elle: `gcc -DUPD_TEST -Isrc/app -Isrc/engine -Itests tests/upd_swap_test.c src/app/updpkg.c src/app/updplan.c -ladvapi32 -lshell32 -lole32 -luuid -lws2_32 -o upd_swap_test`; dosya başındaki yorumda MSVC satırı da var.
- Windows başlıkları gerektirdiği için Ubuntu sanitizer işinin `TEST_ONLY` listesinde yoktur.

## Bağlantılar
- **Kullandıkları:** `src/app/system.c`, `updpkg.c`, `updplan.c`, `tests/testroot.h`.
- **Testleri:** kendisi test; aynı alanın saf yarısı `tests/updplan_test.c`, paket okuyucusu `tests/updpkg_test.c`.

## Dikkat
- Test adında "update", "install", "setup", "patch" geçmemelidir (manifestsiz 32 bit exe yükseltme ister); bu yüzden adı `upd_swap_test`.
- Dosya çok uzundur (~43 KB); bu sayfa başlık yorumu, yardımcı işlevler ve `main` içindeki bölüm başlıklarına dayanır, her vakanın satır satır okunmasına değil.
