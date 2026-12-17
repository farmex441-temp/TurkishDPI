# `tests/fuzz/run-replay.sh`

**Özet:** "linux" hedeflerini libFuzzer'sız, `replay.c` sürücüsü ve sade gcc (ASan + UBSan) ile derleyip üretilmiş tohum derlemi üzerinde çalıştıran betik.

- **Katman:** fuzz (CI / elle)
- **Saf mı:** hayır
- **Başlık/eş dosya:** `targets.txt`, `replay.c`, `make_corpus.py`

## Ne yapar
`bash tests/fuzz/run-replay.sh` (ortam `CC`, varsayılan `gcc`). Tohumları `build/fuzz-replay/corpus` altına üretir, `targets.txt`'teki `linux` satırlarını `-fsanitize=address,undefined -fno-sanitize-recover=undefined` ile `tests/fuzz/replay.c` ile birlikte derler ve her ikiliyi kendi tohum klasörü üzerinde çalıştırır. Amaç: harness'ların ve replay sürücüsünün sıradan derleyiciyle derlendiğini ve tohumların geçtiğini kanıtlamak. Derleme ya da tohum hatasında 1, hiçbir hedef derlenmezse 1 döner.

## Makinede değişen şey
Yalnızca `build/fuzz-replay/` altına yazar; yükseltilmiş hak gerekmez.

## Bağlantılar
- **Kullandıkları:** `targets.txt`, `replay.c`, `make_corpus.py`.
- **Kullananlar:** `.github/workflows/fuzz.yml` (iş `fuzz-linux`, fuzz adımından önce).
- **Testleri:** ayrı testi yok.

## Dikkat
`windows` işaretli hedefler (`fuzz_dns`, `fuzz_exclude`, `fuzz_exclude_list`) burada atlanır; replay'leri `run-windows.ps1 -Mode replay` ile yapılır.
