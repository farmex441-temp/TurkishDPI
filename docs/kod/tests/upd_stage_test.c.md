# `tests/upd_stage_test.c`

**Özet:** Güncelleyicinin sahneleme, kurma, günlük (journal), geri alma ve kurtarma mantığını (`src/app/system.c`, `updplan.c`, `updpkg.c`) gerçek dosyalarla sınar; yükseltme ve ağ gerekmez.

- **Katman:** birim testi (dosya sistemi gerçek)
- **Saf mı:** hayır (Win32; `system.c` doğrudan `#include` edilir)
- **Sınanan:** `src/app/system.c` (`UPD_TEST` kancalarıyla), `updpkg.c`, `updplan.c`; ortak klasör için `tests/testroot.h`

## Nasıl çalışır
- `system.c` testin içine alınır; bağlandığı şeyler yer tutucularla değiştirilir (WinHTTP işlevleri, `probe_tcp_connect_ms`, WinDivert sabitleme denetimleri, `upd_test_hook`). SHA-256 Windows CryptoAPI'den gelir (uygulama bcrypt kullanır). Sahne klasörü güvenliği (`sys_secure_dir` yönetici ister) `stub_secure` ile değiştirilir (`stage_secure`).
- Paketin exe'si en küçük bir PE görüntüsüdür (`make_pe`, sürüm kaynağıyla); böylece gerçek paket denetimleri (CPU, sürüm == etiket, daha yeni) çalışır.
- Çalışma klasörü `test_root_make` ile açılır (Türkçe harfli, boşluklu yol).
- "Bu sürüm" 2.0.0 sayılır; sahneyi bekleyen "meşgul dosya" bekleme bütçesi 300 ms'ye kısaltılır.

## Durum grupları (`g_case` adlarıyla)
- Hiçbir şey sahnelenmemiş; sahneleme ve bulma (bellekten ve "yeniden başlatma" sonrası yalnızca diskteki bildirimden); sahnede bir bayt değişti / dosya eksik / dosya eklendi / bildirim bellekteki kopyanın altında değişti / artık daha yeni değil / exe sürümü etikete uymuyor / sahne klasörü bir dosya: hepsinde "sahnelenmiş sayılmaz" ve klasör boşaltılır (sonra yeniden indirilir).
- Sahneden kurulum; kurulumdan önce sahnede dosya değişti: hiçbir şey kurulmaz.
- Değişim sırasında öldürme (swap sonrası yeni sürüm, sırasında eski sürüm başlar), başka klasör için günlük, eski günlük, sahne yazımı yabancı günlüğü temizler, sığmayan değerli günlük atılır (kesilmez).
- S3: aynı eski sürümün taze kopyası aynı klasörde; üzerine açılan kopyada kenara alınan dosyalar; günlük exe'yi, dosyalarını ve taşınanları adlandırır; 2.1.0 günlüğü atılır, hiçbir şeye dokunulmaz.
- F1: yeniden deneme, temizlik, yeniden deneme (eski DLL geri gelir); okunamayan/başka klasörü adlandıran günlük. F2: geri alma eklenen sürücüyü kenara taşır. Onay ve geri alma günlüğü kapatır.
- Durdurma sonrası sahne yazımı yok.
- Kurtarma: exe adı boş; ad üzerinde "kapmış" dosya (squatter); ad silme paylaşımı olmadan tutuluyor: imkânsız bildirilir, tutulan dosyaya dokunulmaz.

## Derleme ve çalıştırma
- Otomatik listede: `upd_stage_test|tests/upd_stage_test.c src/app/updpkg.c src/app/updplan.c|-DUPD_TEST -Isrc/app -Isrc/engine -Itests|-ladvapi32 -lshell32 -lole32 -luuid -lws2_32`.
- MSVC satırı dosyanın ilk satırında; GCC örneği başlık yorumunda.
- Argüman almaz; sonda `upd_stage_test: N checks, M failures`; test klasörü açılamazsa çıkış 2.

## Dikkat
- Adında "update/install/setup/patch" geçmemelidir (bildirimsiz 32 bit exe yükseltme ister); bu yüzden `upd_` öneki kullanılır.
- Bu sayfa dosyanın tamamı okunarak yazılmadı; `main` başı, `g_case` listesi ve başlık yorumu okundu. Her alt durumun ayrıntısı doğrulanmadı.
