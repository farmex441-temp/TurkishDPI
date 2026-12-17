# `src/app/sysdll.c`

**Özet:** `winhttp.dll`, `iphlpapi.dll` ve `crypt32.dll`'yi yalnızca System32'den yükleyip işlev işaretçilerini çözer; süreç DLL arama yolunu System32'ye kısıtlar.

- **Katman:** uygulama
- **Saf mı:** hayır
- **Başlık/eş dosya:** `sysdll.h`

## Ne yapar
- `sysdll_init`: `InitOnceExecuteOnce` ile bir kez `load_all` çalıştırır. `load_all`: önce `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)` (Windows 8+ ve KB2533623'lü Windows 7'de var; yoksa atlanır), sonra `load_system_dll` (`syslib.h`) ile `winhttp.dll` ve `iphlpapi.dll`; biri yoksa `g_ok` 0 kalır. WinHTTP, `NotifyAddrChange`, `GetBestRoute2`, `ResolveIpNetEntry2`, `GetIfEntry2` zorunludur; `WinHttpGetIEProxyConfigForCurrentUser` isteğe bağlıdır.
- `sysdll_crypt32`: ayrı `InitOnce` ile `crypt32.dll`'yi yükler (süreç ömrü boyunca bellekte kalır) ve yedi `Cert*` işlevini çözer; `g_crypt_ok` hepsi varsa 1.
- `sysdll_winhttp_tls`: `VerifyVersionInfoW` ile Windows 8.1'den eski olup olmadığına bakar (manifest 8.1'i listelediği için cevap yamalanmaz); eskiyse `WINHTTP_OPTION_SECURE_PROTOCOLS` = TLS 1.1 + 1.2 (`0x200 | 0x800`) ayarlar; Windows 7'de KB3140245 gerekir.

## Önemli işlevler ve veriler
- `g_ok`, `g_crypt_ok`, `g_once`, `g_crypt_once` (iç); dışa açık `sd_*` işaretçileri.

## Bağlantılar
- **Kullandıkları:** `syslib.h` (`load_system_dll`), `sysdll.h`.
- **Kullananlar:** `probe.c`, `smart.c`, `dohreq.c`, `app.c` ve `sd_*` kullanan her dosya.
- **Testleri:** ayrı testi yok; `tests/probe_loop_test.c` ve `tests/dohreq_test.c` bu dosyayı bağlar.

## Dikkat
- Çıplak `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` kullanılmamalı: yamasız Windows 7 bayrağı 87 hatasıyla reddeder; `load_system_dll` bunu aşar.
- `load_all` başarısızsa `sd_*` işaretçileri NULL kalır; `CLAUDE.md` yalnızca winhttp ve iphlpapi'yi sayar, kod ayrıca `crypt32.dll`'yi de yükler.
