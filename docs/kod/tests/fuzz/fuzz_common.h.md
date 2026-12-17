# `tests/fuzz/fuzz_common.h`

**Özet:** Bütün fuzz harness'larının ortak başlığı: `LLVMFuzzerTestOneInput` bildirimi ve çökerten `FUZZ_CHECK` makrosu.

- **Katman:** fuzz
- **Saf mı:** evet (yalnız `stdio`/`stdlib`)
- **Başlık/eş dosya:** her `fuzz_*.c` ve `tests/fuzz/replay.c` tarafından kullanılır

## Ne yapar
- `int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)` bildirimi: her harness'ın tek giriş noktası.
- `FUZZ_CHECK(c)`: koşul yanlışsa `FUZZ_CHECK failed: <koşul> (<dosya>:<satır>)` yazar ve `abort()` eder. libFuzzer ve replay sürücüsü bunu çökme sayar ve girdiyi yeniden üretici olarak saklar.

## Bağlantılar
- **Kullananlar:** `fuzz_desync.c`, `fuzz_diag.c`, `fuzz_dnswire.c`, `fuzz_proto.c`, `fuzz_rawscope.c`, `fuzz_udpdpi.c` vb.; derleme satırlarında `-Itests/fuzz` (replay) ya da dosya yolu.

## Dikkat
Özel bir tuzak yok.
