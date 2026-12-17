# `tests/fuzz/fuzz_udpdpi.c`

**Özet:** `src/engine/core/udpdpi.c` için fuzz harness'ı: UDP sınıflandırıcıları (QUIC Initial, Discord IP keşfi, STUN), WinDivert UDP cümlesi, akış tablosu ve IPv4+UDP decoy kurucu.

- **Katman:** fuzz
- **Saf mı:** evet
- **Hedef:** `fuzz_udpdpi` (`targets.txt`: `linux`, `-max_len 2048`, pay %80, sözlük yok)

## Girdi
`[h0..h13] yük...`: h0 bit0 QUIC, bit1 ses, bit2 yük ön süzgeci (cümle); h1 cümle sınırı; h2-h3 hedef port; h4-h5 `payload_len`; h6-h7 `cap`; h8 TTL; h9-h12 rastgele tohum; h13 akış tablosu işlem sayısı (yükün ilk baytları bunları sürer). Dosyada yerel bir sağlama toplamı doğrulayıcı (`sum16`, `fold`) var.

## Doğrulananlar
- Her sınıflandırıcının "evet"i belgelenen biçime uyar ve `len` ötesini okumaz.
- Cümle tamponuna sığar ya da sığmadığını söyler.
- Decoy `cap`'in ötesine yazmaz; geçerli IPv4 ve UDP sağlama toplamı taşır.
- Akış tablosu bir akışın yalnız ilk `UDP_FLOW_FIRST_N` datagramını geçirir.

## Derleme ve çalıştırma
Kaynaklar `tests/fuzz/fuzz_udpdpi.c src/engine/core/udpdpi.c`, bayrak `-Isrc/engine`. CI: `fuzz.yml` `fuzz-linux` ve `run-replay.sh`. Otomatik birim testi listesinde değil.

## Bağlantılar
- **Testleri:** birim testi `tests/core/test_udpdpi.c`.

## Dikkat
Özel bir tuzak yok.
