# `tests/fuzz/fuzz_dnswire.c`

**Özet:** `src/app/dnswire.c` (temiz çözücü sondalarının ve M1 DoH cevaplarının geçtiği DNS cevap denetimi) ve `src/app/dohm.c` (M1 cevap denetimi, sertifika AD denetimi) için fuzz harness'ı.

- **Katman:** fuzz
- **Saf mı:** evet
- **Hedef:** `fuzz_dnswire` (`targets.txt`: `linux`, `-max_len 8192`, pay %60, sözlük `dns.dict`)

## Girdi
`[kip] bayt...`; kip = ilk baytın alt iki biti. Gövde en çok 70000 bayt ile sınırlanır.

## Kipler ve doğrulananlar
- **0** `dnsw_check_answer(bayt, id, "discord.com")`: durum altı değerden biri; OK en az bir adres demektir ve dönen hiçbir adres sahte değil (`dnsw_bogus_ipv4`); `*naddrs` üst sınırı aşmaz; adres tamponu NULL iken de hüküm aynı. `dohm_check_response(200, bayt)` ancak id-0 denetimi OK ve girdi sınıra sığıyorsa OK.
- **1** `dnsw_read_name` 12. ofsette: -1 ya da (12, len] içinde bir ofset; ad NUL'lu, küçük harf, en çok 253 karakter.
- **2** `dohm_cert_name_ok(bayt, "dns.google")` ve `"cloudflare-dns.com"`: 0 ya da 1, ikinci çağrıda aynı (durum yok).
- **3** `dohm_name_match(bayt, "dns.google")`: eşleşme NUL ya da `[A-Za-z0-9.-*]` dışı bayt içermez; ad uzunluğunda ya da `*.` ile başlar.

## Derleme ve çalıştırma
Kaynaklar `tests/fuzz/fuzz_dnswire.c src/app/dnswire.c src/app/dohm.c`, bayrak `-Isrc/app`. CI: `fuzz.yml` `fuzz-linux` işi (libFuzzer + ASan + UBSan) ve `run-replay.sh`. Otomatik birim testi listesinde değil.

## Bağlantılar
- **Testleri:** `tests/dnswire_test.c`, `tests/m1_test.c`.

## Dikkat
`README.md` hedef tablosunda bu satır var; hedef sayısı yönünden `targets.txt` ile tutarlı.
