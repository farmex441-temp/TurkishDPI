# `src/engine/syslib.h`

**Özet:** Bir DLL'i yalnızca System32'den (ya da mutlak yoldan) yükleyen iki satır-içi işlev; Windows 7'de KB2533623 olmasa da çalışır.

- **Katman:** motor (ortak yardımcı; uygulama da kullanır)
- **Saf mı:** hayır (`LoadLibraryExW`)
- **Başlık/eş dosya:** yok (yalnızca başlık)

## Ne yapar
- `load_dll_path(yol)`: mutlak yolu `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32` ile yükler; bayraklar tanınmıyorsa (`ERROR_INVALID_PARAMETER`, güncellenmemiş Windows 7) `LOAD_WITH_ALTERED_SEARCH_PATH` ile aynı mutlak yolu yükler.
- `load_system_dll(ad)`: `LOAD_LIBRARY_SEARCH_SYSTEM32` ile dener; bayrak reddedilirse `GetSystemDirectoryW` ile mutlak System32 yolu kurup yükler (çıplak ad hiçbir zaman aranmaz, böylece exe klasörü ve geçerli dizin taranmaz).
- Eksik bayrak sabitleri (`LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR`, `LOAD_LIBRARY_SEARCH_SYSTEM32`) burada tanımlanır.

## Bağlantılar
- **Kullandıkları:** `windows.h`, `wchar.h`.
- **Kullananlar:** `windivert_dyn.c`, `dns.c`, `src/app/dohreq.c`, `probe.c`, `sysdll.c`, `system.c`, `ui.c`.
- **Testleri:** birim testi yok; CI'nin "Check imports" adımı ve çalışma zamanı yüklemeleri üzerinden dolaylı.

## Dikkat
- Çıplak ad ile `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` doğrudan çağrılmamalı; proje kuralı bu başlığı kullanmaktır.
- Mutlak yol uzunluğu `MAX_PATH` ile sınırlıdır; sığmazsa `NULL` döner.
