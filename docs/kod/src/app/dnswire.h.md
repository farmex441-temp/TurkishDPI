# `src/app/dnswire.h`

**Özet:** Ağdan gelen DNS baytlarını ve kullanıcının yazdığı site adlarını işleyen saf C işlevlerinin bildirimi.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (soket/Win32 yok, birim ve fuzz testi var)
- **Başlık/eş dosya:** `dnswire.c`

## Ne yapar
- Sorgu üretimi: `dnsw_build_query` (A kaydı, `RD` bayrağı, EDNS yok).
- İsim ayrıştırma: `dnsw_skip_name`, `dnsw_read_name` (yalnızca geriye sıkıştırma işaretçileri, en çok 16 atlama).
- Sahte adres kararı: `dnsw_bogus_ipv4` (0/8, 10/8, 127/8, 169.254/16, 172.16/12, 192.168/16, 224/4 ve üstü, ayrıca bilinen engel sayfası adresleri).
- Yanıt doğrulama: `dnsw_check_answer` -> `dnsw_status_t` (`DNSW_OK`, `MALFORMED`, `MISMATCH`, `RCODE`, `FORGED`, `NO_A`).
- Engel sayfası öğrenme kararı: `dnsw_pick_block_ips` (en çok 8 kanarya site, 16 aday adres).
- Yazılmış site adları (UTF-16): `dnsw_host_extract` (şema, kullanıcı bilgisi, port, yol, sorgu, parça ve sondaki noktaları atar; IPv6 değişmezini reddeder), `dnsw_host_check_ascii` (en az iki etiket, etiket 1-63, toplam <= 253, IPv4 değişmezi biçimlerini reddeder).
- Sabitler: `DNSW_MAX_NAME` 253, `DNSW_LEARN_ADDRS` 16.

## Bağlantılar
- **Kullandıkları:** `<stddef.h>`, `<stdint.h>`.
- **Kullananlar:** `dnswire.c`, `dohm.c`, `dohreq.c`, `probe.c`, `ui.c`, `uisite.c`, testler.
- **Testleri:** `tests/dnswire_test.c` (`dnswire_test`), `tests/fuzz/fuzz_dnswire.c`.

## Dikkat
Başlık yorumu bu modülün amacını açıkça söyler: ağdan gelen baytlar yalnızca burada çözülür ki sanitizer altında test edilebilsin.
