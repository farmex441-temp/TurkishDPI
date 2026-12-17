# `.github/workflows/codeql.yml`

**Özet:** C kaynakları için CodeQL `security-extended` çözümlemesini Windows'ta MSVC ile elle derleyerek çalıştıran ve bulguları GitHub Code scanning'e yükleyen iş akışı.

- **Katman:** CI
- **Saf mı:** hayır
- **Başlık/eş dosya:** `.github/codeql/codeql-config.yml`

## Ne yapar
- Tetikleyiciler: `main` dalına push, `pull_request`, haftalık zamanlama (`23 4 * * 3`, yeni sorgular için) ve `workflow_dispatch`. Aynı dalda eski çalışma iptal edilir.
- Tek iş `analyze` (windows-2025, 45 dk sınır; `security-events: write` yalnızca bu işte): `github/codeql-action/init` ile `c-cpp`, `build-mode: manual`, `queries: security-extended`, `config-file: ./.github/codeql/codeql-config.yml`.
- Derleme adımı `vswhere` ile Visual Studio'yu bulur, `vcvars64.bat` çalıştırır ve `cl /c` ile `src\app\*.c`, `src\engine\*.c`, `src\engine\core\*.c` dosyalarını yalnızca derler (bağlama yok; WinDivert DLL/sürücü gerekmez, yalnızca başlık). Bayraklar: `/std:c17 /experimental:c11atomics /utf-8`, `_WIN32_WINNT=0x0601`, `WINDIVERTEXPORT=extern`, `ssize_t=intptr_t`.
- `analyze` adımı sonuçları `/language:c-cpp` kategorisiyle yükler.

## Neden MSVC
Yayın exe'leri Ubuntu'da MinGW ile çapraz derlenir; CodeQL'in o derleyici izlemesi belgelenmemiş. `cl.exe` en iyi desteklenen derleyicidir ve kaynaklar zaten MSVC ile derlenir.

## Bağlantılar
- **Kullandıkları:** `.github/codeql/codeql-config.yml`, `src/`.
- **Kullananlar:** GitHub Actions.
- **Testleri:** yok; bulgu olsa bile iş yalnızca derleme ya da analiz kırılırsa başarısız olur.

## Dikkat
- `paths-ignore` yoktur: derlenen diller için yol süzgeçleri geçerli değildir; yalnızca `src/` derlendiği için yalnızca o çözümlenir. `tests/` ve `third_party/` kapsam dışıdır.
- Yeni bir kaynak klasörü eklenirse `cl` komut satırındaki joker listesine de eklenmelidir, yoksa çözümlenmez.
