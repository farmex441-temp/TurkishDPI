# `tests/probe_test.c`

**Özet:** Otomatik algılayıcının sondalarını (DNS RTT, engel sayfası IP öğrenme, yazılan ad normalleştirme, HTTPS, site teşhisi, ağ türü) gerçek ağda elle çalıştırıp yazdıran araç.

- **Katman:** elle çalıştırılan araç (birim testi değil)
- **Saf mı:** hayır (gerçek ağ kullanır; yönetici gerekmez)
- **Başlık/eş dosya:** `src/app/probe.c`, `presets.h`, `sysdll.h`

## Ne yapar
`main` önce `sysdll_init` ve `WSAStartup` yapar, sonra sırayla:
1. Her `DNS_SERVERS[i]` için üç denemenin en iyisi olarak `probe_dns_ms` (gürültüsüz RTT).
2. `probe_learn_block_ips` ile ilk temiz sunucudan engel sayfası IP'leri ve süresi.
3. `probe_normalize_host` ile yazılan adlar (URL, Türkçe harfler, IP).
4. `probe_flush_dns_cache`, sonra `probe_https_many` ile 5 siteye TCP+TLS süreleri.
5. `probe_collect_facts` + `diag_classify` ile "Test et"in site teşhisi (ok / no_dns / dns_poison / tls_block / ip_block).
6. Ağ türü toplayıcısı: kontrol siteleri ve bozuk-TLS test konakları için `netkind_classify` sonucu, ipucu ve her sitenin https/sertifika/kök/AV/operatör değerleri.

## Derleme ve çalıştırma
- Otomatik listede DEĞİL: `build-tests.sh` başlığı bunu "elle araçlar" arasında sayar (probe_test, hosts_test, uia_probe, doh_probe).
- Argüman yok; çıktı konsola yazılır. Sonuçlar ISS ve ağa bağlıdır, geçti/kaldı karşılığı yoktur.

## Dikkat
Ağ erişimi gerektirir; CI'da çalışmaz. Konsol Türkçe karakterleri yazamayabileceğinden yalnızca ASCII sonuç basılır.
