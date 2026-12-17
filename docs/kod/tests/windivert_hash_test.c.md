# `tests/windivert_hash_test.c`

**Özet:** `src/engine/windivert_dyn.c` içindeki WinDivert.dll/sürücü SHA-256 sabitlemesini, gerçek sürücüye dokunmadan sınayan küçük program.

- **Katman:** elle/CI'ye özel çalışan test (otomatik listede değil)
- **Saf mı:** hayır (`WinDivertOpen` çağırır, Windows)
- **Başlık/eş dosya:** `src/engine/windivert_dyn.c`, `third_party/WinDivert/include/windivert.h`

## Ne yapar
`main`, `WinDivertOpen("false", WINDIVERT_LAYER_NETWORK, 0, 0)` çağırır; dönüşte `GetLastError()` değerini argümanla verilen beklenen kodla karşılaştırır (`windivert_hash_test.exe <hata kodu>`). Eşitse "all passed" yazar, değilse FAIL ve 1.

Yöntem (dosya başı yorum): zararsız bir DLL, `WinDivert.dll` adıyla yanına konur (CI `System32\version.dll` kopyalar) ve `-DWINDIVERT_DLL_SHA256=...` ile derlenir:
- hash kopyanınkiyle aynı: DLL yüklenir ama WinDivert dışa aktarımları yoktur, hata 126;
- başka hash: DLL hiç yüklenmez, hata 1006.

## Çalışma (CI)
`.github/workflows/build.yml` içindeki "WinDivert.dll pinning test" adımı, `build-tests.sh` listesi dışında kendi derlemesini yapar (`-DWINDIVERTEXPORT=extern -Ithird_party/WinDivert/include -Isrc/engine`, kaynak `tests/windivert_hash_test.c src/engine/windivert_dyn.c`):
- DLL hash'i doğru: beklenen 126; yanlış: 1006.
- Sürücü sabitlemesi (`-DWINDIVERT_SYS64_SHA256`): `WinDivert64.sys` yerine aynı sahte DLL; doğru hash 126, yanlış hash 1006.
- Sabitlenmiş sürücü dosyası yoksa: 2.

## Bağlantılar
- **Kullandıkları:** `windivert_dyn.c`.
- **Kullananlar:** yalnız CI adımı.

## Dikkat
Sürücü hiçbir zaman yüklenmez; yönetici hakkı gerekmez. Bu yüzden `build-tests.sh` başlığı onu "özel kurulum gerektiren" testler arasında sayar.
