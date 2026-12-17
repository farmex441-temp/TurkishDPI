# `tests/fuzz/fuzz_desync.c`

**Özet:** `desync.c` (+ `core/tcpdpi.c`, `core/proto.c`) için fuzz harness'ı: yakalanan bir IPv4/IPv6+TCP ilk isteğinden motorun kurduğu paketlerin değişmezlerini her girdi için doğrular.

- **Katman:** fuzz
- **Saf mı:** evet (Win32/WinDivert yok)
- **Hedef:** `fuzz_desync` (`targets.txt`: `linux`, `-max_len 66000`, pay 100, sözlük `tls_http.dict`)

## Girdi
`[h0..h10] paket...`: h0 bölme (mod 3), h1 desync kipi (mod 3), h2 `split_pos`, h3-h4 seqovl, h5 seqovl deseni, h6 sahte desen, h7 bayraklar (bit0 tlsrec, bit1 decoy, bit2 büyütme geri çağrısı onaylar, bit3 decoy adları kaydet), h8 decoy TTL (0 -> 1), h9-h10 ilk IP id. Paket ise başlık uzunlukları motordaki gibi paketten okunan tam bir segmenttir (en az bir yük baytı, `proto_inspect` ClientHello ya da HTTP der, TCP).

## Doğrulananlar (`FUZZ_CHECK`)
- Dönüş değeri `o->replaced`'a eşit, en çok `DESYNC_OUT_MAX` paket, her biri 1..`TCPDPI_SEG_MAX` bayt, tutarlı IP uzunluğu, aynı TCP başlık uzunluğu ve portlar; hiçbir paket tamponunu aşmaz.
- Değiştirilmeyen, yalnız decoy'lardan oluşur.
- Decoy'lar decoy TTL ve geçersiz TCP sağlama toplamı taşır; gerçek parçalar özgün TTL ve geçerli IP/TCP toplamları taşır.
- Büyük paket en çok `TCPDPI_PIECE_MAX` yük baytlık parçalara bölünür.
- Gerçek parçaların yükü girdi yükünü tam bir kez verir (seqovl örtüşmesi ve TLS kaydı büyümesi hesaba katılır; büyüyen kayıtta tam 5 bayt eklenir).
- Bir bestedeki IPv4 paketlerinin IP id'leri farklıdır.

## Derleme ve çalıştırma
- Kaynaklar: `tests/fuzz/fuzz_desync.c src/engine/desync.c src/engine/core/tcpdpi.c src/engine/core/proto.c`, bayrak `-Isrc/engine -Isrc/engine/core`.
- CI: `.github/workflows/fuzz.yml` `fuzz-linux` işi (`run-linux.sh`, clang-18 libFuzzer + ASan + UBSan, hedef başına en çok 60 sn) ve önce `run-replay.sh` (gcc + ASan/UBSan, `replay.c`). Tohumlar `make_corpus.py` ile üretilir.
- Elle: README'deki `replay` örneği.
- Otomatik birim testi listesinde değildir.

## Bağlantılar
- **Testleri:** aynı kodun birim testleri `tests/desync_test.c`, `tests/pieces_test.c`, `tests/core/test_tcpdpi.c`.

## Dikkat
Harness'ın ön koşulları `engine.c`'nin çağrı ön koşullarıdır; bunların dışındaki girdiler motorda zaten oluşmaz.
