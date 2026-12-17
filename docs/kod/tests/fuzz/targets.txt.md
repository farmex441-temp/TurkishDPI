# `tests/fuzz/targets.txt`

**Özet:** Tüm fuzz hedeflerinin tek listesi: her satır bir harness'ın adını, kaynaklarını, bayraklarını, nerede fuzz'landığını, azami girdi boyunu, süre payını ve sözlüğünü verir.

- **Katman:** fuzz (veri dosyası)
- **Saf mı:** evet (metin)

## Ne yapar
Biçim: `ad|kaynaklar|bayraklar|nerede|max_len|pay|sözlük` (`#` ile başlayan ve boş satırlar atlanır). `nerede`: `linux` (Ubuntu, clang libFuzzer) ya da `windows` (MSVC; kaynak `<windows.h>`/`<winsock2.h>` içeriyor). `pay` hedef başına süre bütçesinin yüzdesidir; `sözlük` isteğe bağlı olarak `tests/fuzz/dict/` altındaki dosyadır.

Şu an on bir satır (on harness; `fuzz_exclude` ve `fuzz_exclude_list` aynı kaynaktır, ikincisi `-DEXCLUDE_LOADER` ile):
- `linux`: `fuzz_proto`, `fuzz_udpdpi`, `fuzz_desync`, `fuzz_rawscope`, `fuzz_updpkg`, `fuzz_diag`, `fuzz_xlate`, `fuzz_dnswire`.
- `windows`: `fuzz_dns`, `fuzz_exclude`, `fuzz_exclude_list`.

## Bağlantılar
- **Kullananlar:** `run-linux.sh`, `run-replay.sh` (satırları `read` ile ayırır), `run-windows.ps1` (`Split('|')`).
- **Tohumlar:** `make_corpus.py` aynı hedef adlarıyla klasör açar; yeni hedef eklenince orada da tohum yazılmalıdır.

## Dikkat
Satırdaki alan sırası üç betiğin ayrıştırmasına gömülüdür; sütun eklemek hepsini etkiler. `fuzz_dnswire` kaynağı olarak `src/app/dnswire.c` ve `src/app/dohm.c` listelenir.
