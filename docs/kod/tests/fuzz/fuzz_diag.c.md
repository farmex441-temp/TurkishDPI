# `tests/fuzz/fuzz_diag.c`

**Özet:** `src/app/diag.c` site tanı hükmünü (`diag_classify`) her olgu bileşimi için sınayan fuzz harness'ı.

- **Katman:** fuzz
- **Saf mı:** evet
- **Hedef:** `fuzz_diag` (`targets.txt`: `linux`, `-max_len 64`, pay %25, sözlük yok)

## Girdi
Altı işaretli 16 bit olgu (little endian; eksik baytlar 0): `sys_n`, `sys_bogus`, `clean_n`, `tcp_tried`, `tcp_ok`, `https_ok`. Gerçek sondalar saçma değer üretmez ama sınıflandırıcı toplamdır, bu yüzden her bileşim akla yatkın bir hüküm vermelidir.

## Doğrulananlar
- Hüküm beş değerden biri (`DIAG_OK`, `DIAG_NO_DNS`, `DIAG_DNS_POISON`, `DIAG_TLS_BLOCK`, `DIAG_IP_BLOCK`); aynı olgularla ikinci çağrı aynı sonucu verir.
- `DIAG_OK` ancak ve ancak `https_ok` doluysa.
- "DNS yok" kimsenin cevap vermemesi demektir; IP engeli bağlantı denenip hiçbirinin başarmaması demektir.
- Yalnız DNS zehirlemesi ve TLS engeli aşılabilirdir; her hükmün kendine ait kararlı kod dizgesi vardır.

## Derleme ve çalıştırma
Kaynaklar `tests/fuzz/fuzz_diag.c src/app/diag.c`, bayrak `-Isrc/app`. CI'de `fuzz.yml` `fuzz-linux` işinde libFuzzer ile ve `run-replay.sh` ile; otomatik birim testi listesinde değil.

## Bağlantılar
- **Testleri:** birim testi `tests/diag_test.c`.

## Dikkat
Özel bir tuzak yok.
