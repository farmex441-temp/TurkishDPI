# `tools/docs_map_check.py`

**Özet:** Her kaynak dosyasının `docs/kod/` altında sayfası olduğunu, sayfaların biçimini ve kaynak olmayan her dosyanın `docs/kod/BELGELER.md` içinde anıldığını denetleyen betik.

- **Katman:** geliştirme aracı
- **Saf mı:** evet (standart kütüphane; `git` çağırır)
- **Başlık/eş dosya:** `docs/kod/README.md`, `docs/kod/BELGELER.md`, `docs/kod/INDEX.md`

## Ne yapar
`python tools/docs_map_check.py [--write-index] [--missing]` depo içinde herhangi bir yerden çalışır (`git ls-files --cached --others --exclude-standard`).
- `src/`, `tests/`, `tools/`, `.github/` altındaki metin dosyaları ve `Makefile` "kod" sayılır (ikili uzantılar `.ico .png .bmp .jpg .jpeg .gif` hariç); her birinin `docs/kod/<yol>.md` sayfası olmalıdır.
- Her sayfa `# ` başlığıyla başlamalı ve boş olmayan bir `**Özet:** ...` satırı içermelidir; kaynağı olmayan sayfa hatadır (`README.md`, `INDEX.md`, `BELGELER.md` hariç).
- Kod olmayan her izlenen dosya `BELGELER.md` içinde ters tırnak arasında adıyla ya da `klasor/` biçiminde üst klasörüyle anılmalıdır (`X: not named in docs/kod/BELGELER.md`).
- `--missing`: yalnızca eksik sayfa yollarını yazar. `--write-index`: eksik sayfa yoksa `INDEX.md` dosyasını yeniden üretir (elle düzenlenmez).
- Sorun varsa çıkış 1.

## Önemli işlevler
`tracked()`, `is_code()`, `main()`.

## Bağlantılar
- **Kullananlar:** geliştiriciler ve (README'ye göre) CI.
- **Testleri:** yok.

## Dikkat
Yeni dosya eklerken aynı commit'te sayfası ya da BELGELER.md satırı eklenmelidir; ardından `--write-index` çalıştırılır.
