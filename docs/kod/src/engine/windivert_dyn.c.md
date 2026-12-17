# `src/engine/windivert_dyn.c`

**Özet:** WinDivert.dll'i çalışma zamanında, yalnızca exe klasöründen ve derleme zamanında sabitlenen SHA-256 değerleriyle doğrulayarak yükler; `windivert.h` işlevlerini ileten ince saplamalar sunar.

- **Katman:** motor (hem motor hem uygulama bağlar)
- **Saf mı:** hayır
- **Başlık/eş dosya:** `windivert.h` (üçüncü taraf, yalnızca başlık); `-DWINDIVERTEXPORT=extern` ile derlenir (Makefile)

## Ne yapar
- İlk kullanımda `InitOnceExecuteOnce` ile `wd_load()` çalışır: ARM64 ana makine reddedilir (`ERROR_NOT_SUPPORTED`); exe yolu kısaltılmışsa yükleme yapılmaz; sabitleme (pin) derlenmişse bu sistemin kullanacağı sürücü (`WinDivert64.sys`, x86 derlemede WOW64 değilse `WinDivert32.sys`) yazma ve silmeye kapalı bir tutamakla doğrulanıp süreç boyunca açık tutulur (eksikse `ERROR_FILE_NOT_FOUND`, uyuşmazsa `ERROR_FILE_INVALID`, başka açma hatası `ERROR_CANT_ACCESS_FILE`); sonra `WinDivert.dll` aynı biçimde doğrulanıp `load_dll_path` ile yüklenir ve doğrulama tutamağı kapatılır.
- Sabitler: `WINDIVERT_DLL_SHA256`, `WINDIVERT_SYS64_SHA256`, `WINDIVERT_SYS32_SHA256` (Makefile hesaplar, CI `REQUIRE_WINDIVERT_HASH=1` ile zorunlu kılar). Hiçbiri tanımlı değilse doğrulama yoktur.
- Çözülen işlevler: `WinDivertOpen/Recv/Send/Shutdown/Close`, `HelperParsePacket`, `HelperCalcChecksums` (zorunlu) ve `HelperCompileFilter`, `HelperEvalFilter` (`--check-args` için; eksikse `ERROR_PROC_NOT_FOUND`).
- SHA-256 `bcrypt.dll` üzerinden (`sha256_run`, System32'den).

## Önemli işlevler ve veriler
- `sha256_mem(veri, uzunluk, çıktı)`: bellek SHA-256; `src/app/system.c` güncelleme paketlerini doğrulamak için de kullanır.
- `windivert_file_pinned(ad)`: bu dosya adı için sabitleme derlenmiş mi.
- `windivert_handle_ok(f, ad)`: açık dosyanın özeti sabitlemeyle aynı mı (sabitleme yoksa 1); dosya işaretçisi başa döndürülür. `system.c` Program Files kopyasında kopyalanan tutamakta bu denetimi yapar.
- `windivert_arm64_host()`: `IsWow64Process2` ile yerel makine ARM64 mü.
- `WinDivertOpen`: yükleme başarısızsa `SetLastError(wd.err)` ile `INVALID_HANDLE_VALUE` döner; uygulama bu kodları metne çevirir (2: sürücü yok, 1006: dosyalar beklenen değil, 1920: kilitli/karantinada, 50: ARM64).

## Bağlantılar
- **Kullandıkları:** `syslib.h`, `windivert.h`, bcrypt.dll (System32).
- **Kullananlar:** `engine.c` (WinDivert çağrıları), `src/app/system.c` (`sha256_mem`, `windivert_*`).
- **Testleri:** `tests/windivert_hash_test.c` (build-tests.sh listesinde değil; kendi CI adımı, sahte bir DLL ile sabitleme davranışını sınar, sürücüye dokunmaz).

## Dikkat
- Güvenlik: exe klasörü kullanıcı yazabilir olabilir; bu yüzden özet, yazma/silme paylaşımı kapalı tutamakta hesaplanır ve DLL eşlenene dek açık tutulur.
- `wd` yapısı tek seferlik başlatılır; yükleme hatası kalıcıdır (aynı süreçte yeniden denenmez).
- Sürücü sabitlemesi derlenmişse sürücü dosyası zorunludur (eksikse hata).
