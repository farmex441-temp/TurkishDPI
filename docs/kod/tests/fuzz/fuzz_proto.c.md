# `tests/fuzz/fuzz_proto.c`

**Özet:** `src/engine/core/proto.c` için fuzz harness'ı: bir TCP bağlantısının ilk istemci yükünü (TLS ClientHello / HTTP isteği) ayrıştırma ve decoy ad yeniden yazımı.

- **Katman:** fuzz
- **Saf mı:** evet
- **Hedef:** `fuzz_proto` (`targets.txt`: `linux`, `-max_len 4096`, pay %100, sözlük `tls_http.dict`)

## Girdi
`[flags][a][b][c][d] yük...`: `flags` bit 0-2 kayıtlı decoy ad sayısı (0..7, sabit 7 adlı bir listeden); bit 3 ise `a,b` (host_off) ve `c,d` (host_len) sayılarını `proto_inspect`'in söylediği yerine arayüze "keyfi" verir.

## Doğrulananlar
- `proto_inspect` tamponun dışına işaret etmez; host adı küçük harf ve sınırlı; HTTP hükmü `http_is_request` ile uyumlu.
- `proto_decoy_rename` `cap`/`limit` içinde kalır, yalnız ad alanını (ve uzunluk alanlarını aynı farkla) değiştirir.
- `proto_decoy_fill` tampon uzunluğunu ve adın çevresindeki baytları korur.

## Derleme ve çalıştırma
Kaynaklar `tests/fuzz/fuzz_proto.c src/engine/core/proto.c`, bayrak `-Isrc/engine`. CI: `fuzz.yml` `fuzz-linux` işi ve `run-replay.sh`. Otomatik birim testi listesinde değil.

## Bağlantılar
- **Testleri:** birim testi `tests/core/test_proto.c`.

## Dikkat
Özel bir tuzak yok.
