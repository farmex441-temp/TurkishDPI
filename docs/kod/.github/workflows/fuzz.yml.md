# `.github/workflows/fuzz.yml`

**Özet:** Düşmanca bayt işleyen ayrıştırıcıları kısa, sınırlı libFuzzer çalışmalarıyla (Linux clang ASan+UBSan, Windows MSVC ASan) deneyen iş akışı.

- **Katman:** CI
- **Saf mı:** hayır
- **Başlık/eş dosya:** `tests/fuzz/` (README, `targets.txt`, betikler), `tests/fuzz/dict/*.dict`

## Ne yapar
- Tetikleyiciler: `main` push, `pull_request`, `workflow_dispatch` (girdi `seconds`, varsayılan 60). Aynı dalda eski çalışma iptal edilir; izin `contents: read`.
- `fuzz-linux` (ubuntu-24.04, 20 dk): clang-18 ve `libclang-rt-18-dev` kurar; önce `tests/fuzz/run-replay.sh` ile tohum derlemini libFuzzer'sız (gcc, ASan+UBSan) yeniden oynatır; sonra `CC=clang-18 bash tests/fuzz/run-linux.sh "$SECONDS_PER_TARGET"` çalıştırır. Saf kodu hedefler: proto, udpdpi, desync/tcpdpi, rawscope, updpkg, diag, tlsrec başlık çevirisi, dnswire.
- `fuzz-windows` (windows-2025, 15 dk): `dns.c` ve `exclude.c` `<windows.h>`/`<winsock2.h>` içerdiğinden olduğu gibi MSVC ile derlenip `tests/fuzz/run-windows.ps1 -Mode fuzz` ile MSVC libFuzzer + ASan altında çalışır.
- Süre hedefe `targets.txt` içindeki `share` yüzdesi kadar bölünür; betik süreyi 10..180 sn aralığına sıkıştırır (iş zaman aşımını aşmasın).
- Çökme ya da bozulan değişmez (`FUZZ_CHECK`) işi kırar; `if: failure()` ile `build/fuzz-*/artifacts/**` ve `*.log` dosyaları 30 gün saklanan artefakt olarak yüklenir.

## Bağlantılar
- **Kullandıkları:** `tests/fuzz/run-linux.sh`, `run-replay.sh`, `run-windows.ps1`, `targets.txt`.
- **Kullananlar:** GitHub Actions; `release` işi buna bağlı değildir.

## Dikkat
- Üçüncü taraf eylemler `build.yml` gibi tam SHA ile sabitlenmiştir; güncellerken SHA değiştirilmelidir.
- Yeni fuzz hedefi `targets.txt`'e eklenir; iş akışı değişmez. Bu sayfa `tests/fuzz` betiklerinin gövdelerini anlatmaz.
