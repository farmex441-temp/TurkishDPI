# `tests/fuzz/run-linux.sh`

**Özet:** `targets.txt` içinde "linux" işaretli hedefleri clang (libFuzzer + ASan + UBSan) ile derleyip her birini sınırlı süre fuzz'layan betik; CI işi `fuzz-linux` kullanır.

- **Katman:** fuzz (CI / elle)
- **Saf mı:** hayır (derleyici ve dosya sistemi kullanır)
- **Başlık/eş dosya:** `targets.txt`, `make_corpus.py`

## Ne yapar
Kullanım: `bash tests/fuzz/run-linux.sh [hedef-başına-saniye]` (varsayılan 60, 10..180'e sıkıştırılır; sayı olmayan değer 60 olur). Ortam: `CC` (varsayılan `clang`), `ONLY` ("fuzz_desync fuzz_proto" gibi boşlukla ayrılmış ad listesi).

Akış: tohum derlemini `build/fuzz-linux/corpus` altına üretir; `targets.txt` satırlarını (`ad|kaynaklar|bayraklar|nerede|maxlen|pay|sözlük`) okur, yalnızca `linux` olanları alır; `-fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined` ile derler; süreyi `SECS * pay / 100` (en az 5 sn) alır; çalışma derlemini `build/fuzz-linux/work/<hedef>`'e yazar, çökme dosyaları `build/fuzz-linux/artifacts/`'e düşer, günlük `build/fuzz-linux/<hedef>.log`. Bir hedef derlenemez ya da libFuzzer sıfırdan farklı çıkarsa betik 1 ile biter (ihlal edilmiş `FUZZ_CHECK` de çökme sayılır); hiç hedef çalışmazsa da 1.

## Makinede değişen şey
Yalnızca deponun `build/fuzz-linux/` klasörüne yazar; yükseltilmiş hak gerekmez, kurulu TurkishDPI'a dokunmaz.

## Bağlantılar
- **Kullandıkları:** `targets.txt`, `make_corpus.py`, `fuzz_common.h`, hedef kaynaklar.
- **Kullananlar:** `.github/workflows/fuzz.yml` (iş `fuzz-linux`, `CC=clang-18`).
- **Testleri:** ayrı testi yok.

## Dikkat
Süre sınırı, elle çalıştırmanın iş zaman aşımını aşmaması için 180 sn'dir. `dns.c` ve `exclude.c` hedefleri (`windows`) burada çalışmaz; onlar için `run-windows.ps1`.
