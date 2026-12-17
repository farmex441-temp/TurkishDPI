# `tests/fuzz/run-windows.ps1`

**Özet:** Fuzz hedeflerini MSVC (AddressSanitizer) ile derleyip ya tohum derlemini yeniden oynatan ya da libFuzzer ile sınırlı süre fuzz'layan PowerShell betiği.

- **Katman:** fuzz (CI / elle)
- **Saf mı:** hayır
- **Başlık/eş dosya:** `targets.txt`, `replay.c`, `make_corpus.py`

## Ne yapar
Parametreler:
- `-Mode replay|fuzz` (varsayılan `replay`): `replay` her hedefi `replay.c` ile derleyip tohumlar üzerinde çalıştırır; `fuzz` `/fsanitize=fuzzer` ile derler.
- `-Seconds` (varsayılan 60, 10..180'e sıkıştırılır).
- `-Where windows|all` (varsayılan `windows`): fuzz kipinde yalnızca tablodaki `windows` hedefleri ya da hepsi.
- `-Only` hedef adları (virgülle ayrılmış tek dize de kabul edilir), `-Corpus` hazır tohum klasörü (verilmezse Python ile `make_corpus.py` çalıştırılır; Python 3 bulunamazsa hata).

Visual Studio `vswhere` ile bulunur, her hedef için `vcvars64.bat` çağıran küçük `.cmd` dosyaları yazılıp `cl` ve sonra ikili çalıştırılır (ASan çalışma kitaplığı PATH üzerinden bulunsun diye çalıştırma da VS ortamında). Çıktı `build/fuzz-win/` altındadır (günlükler, `artifacts/` çökme dosyaları). Çıkış 0: hiçbir hedef çökmedi/ihlal olmadı; aksi halde `RESULT: N target(s) failed` ve 1.

## Makinede değişen şey
Yalnızca deponun `build/fuzz-win/` klasörüne yazar; yükseltilmiş hak gerekmez, kurulu TurkishDPI'a dokunmaz. Visual Studio'da ASan ve "fuzzer" bileşenleri gerekir.

## Bağlantılar
- **Kullandıkları:** `targets.txt`, `replay.c`, `make_corpus.py`.
- **Kullananlar:** `.github/workflows/fuzz.yml` (iş `fuzz-windows`, `-Mode fuzz`).
- **Testleri:** ayrı testi yok.

## Dikkat
`dns.c` ve `exclude.c` `<windows.h>`/`<winsock2.h>` içerdiğinden yalnızca burada fuzz'lanır. Derleme bayrakları `/std:c17 /experimental:c11atomics /Dssize_t=intptr_t` gibi MSVC'ye özgüdür.
