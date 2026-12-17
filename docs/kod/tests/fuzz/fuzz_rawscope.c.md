# `tests/fuzz/fuzz_rawscope.c`

**Özet:** `src/engine/core/rawscope.c` için fuzz harness'ı: motorun dokunabileceği hedefler, dokunulan/decoy'suz tablolar ve decoy zararını belirleyen TLS uyarı sınıflandırıcı.

- **Katman:** fuzz
- **Saf mı:** evet
- **Hedef:** `fuzz_rawscope` (`targets.txt`: `linux`, `-max_len 2048`, pay %60, sözlük yok)

## Girdi
`[h0][h1][h2][h3..h6][h7..h22] yük...` (en az 23 bayt, yoksa 0 döner): h0 bit0 IPv6 (yoksa IPv4), bit1 decoy kayıtlarını da gönder; h1-h2 portlar; h3-h6 sıra numarası; h7-h22 adres.

## Doğrulananlar
- `rawscope_local4/6` belgelenmiş aralıkları izler (dosyada bağımsız `local4_ref` referansı var).
- Dokunulmuş adres dokunulmuş sayılır; başka uzunluktaki adres hiçbir zaman.
- TLS sınıflandırıcı üç türden birini verir ve 0 ya da 6 bayt atlar; ilk TLS kaydından sonraki sıra belgelendiği gibidir.
- Decoy-zarar denetimleri 0/1 verir ve yalnızca o akış için decoy kaydedilmişse.
Derleme C11 atomiklerini kullanır (MSVC: `/experimental:c11atomics`).

## Derleme ve çalıştırma
Kaynaklar `tests/fuzz/fuzz_rawscope.c src/engine/core/rawscope.c`, bayrak `-Isrc/engine`. CI: `fuzz.yml` `fuzz-linux` ve `run-replay.sh`. Otomatik birim testi listesinde değil.

## Bağlantılar
- **Testleri:** birim testi `tests/core/test_rawscope.c`.

## Dikkat
Özel bir tuzak yok.
