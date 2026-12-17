# `tests/fuzz/dict/dns.dict`

**Özet:** DNS iletisi parçalarını (bayraklar, türler, etiketler, sahte yanıt adresleri) içeren libFuzzer sözlüğü.

- **Katman:** fuzz
- **Saf mı:** evet (yalnızca veri)
- **Başlık/eş dosya:** `tests/fuzz/targets.txt`

## Ne yapar
libFuzzer'a `-dict=` ile verilen jeton listesi (`ad="\xHH..."`). İçerik: yanıt/sorgu bayrakları (`\x81\x80`, `\x01\x00`), tür/sınıf çiftleri (A, AAAA), sıkıştırma işaretçisi `\xc0\x0c`, `rdlength` değerleri, NXDOMAIN rcode, `discord.com` ve `fuzz.example.com` etiketleri, ISS engel sayfası adresi (`195.175.254.2`), LAN adresi (`192.168.1.20`) ve loopback.

## Bağlantılar
- **Kullananlar:** `tests/fuzz/targets.txt` içinde `dns.dict` sütunu olan hedefler: `fuzz_dns`, `fuzz_exclude`, `fuzz_dnswire`; `run-linux.sh` ve `run-windows.ps1` `-dict=` seçeneğini kurar.

## Dikkat
libFuzzer yalnızca `\\`, `\"` ve `\xHH` kaçışlarını tanır. Hedef eklerken `targets.txt`'in son sütununa dosya adı yazılır.
