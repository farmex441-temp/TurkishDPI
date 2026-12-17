# `.github/workflows/static-analysis.yml`

**Özet:** `src/` üzerinde cppcheck çalıştıran iş akışı: yalnızca `error` önem derecesi işi kırar, stil/performans/taşınabilirlik bulguları kırmayan ikinci adımda listelenir.

- **Katman:** CI
- **Saf mı:** hayır
- **Başlık/eş dosya:** `.github/cppcheck-suppressions.txt`

## Ne yapar
- Tetikleyiciler: `main` push, `pull_request`, `workflow_dispatch`. Tek iş `cppcheck` (ubuntu-24.04, 15 dk); izin `contents: read`.
- Adım "cppcheck (errors fail the job)": `--std=c11 --platform=win64 --library=windows`, `-D_WIN32 -D_WIN64 -DWINDIVERTEXPORT=extern -D_WIN32_WINNT=0x0601 -DWINVER=0x0601`, `-I src/engine -I src/app -I third_party/WinDivert/include`, `--inline-suppr`, `--suppressions-list=.github/cppcheck-suppressions.txt`, `--error-exitcode=1`. Yalnızca varsayılan `error` derecesi açıktır (sınır aşımı, null kullanımı, ilklenmemiş değişken vb.).
- Adım "informational": `--enable=warning,portability,performance` ile aynı komut; çıktı `cppcheck-info.txt` dosyasına yazılır, `|| true` ile asla kırmaz ve ilk 150 satır iş özetine konur.
- CodeQL ayrı dosyadadır (`codeql.yml`).

## Bağlantılar
- **Kullandıkları:** `.github/cppcheck-suppressions.txt`, `src/`.
- **Kullananlar:** GitHub Actions.

## Dikkat
- Bastırma yalnızca gözden geçirilmiş yanlış pozitif için ve sebebiyle eklenir; gerçek bulguyu susturmak için asla. Satır içi bastırma `// cppcheck-suppress <id>` yazılabilir.
- Tek bir yapılandırma (`-D...`) denenir; başka koşullu derleme kolları görülmez.
