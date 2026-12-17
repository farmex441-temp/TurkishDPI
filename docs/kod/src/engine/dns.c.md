# `src/engine/dns.c`

**Özet:** `dns.h`'nin gerçeklemesi: açık adresli soru tablosu, yanıtın sahte olup olmadığının denetimi, hibrit yarış kararları ve NXDOMAIN bekletme tablosu.

- **Katman:** motor
- **Saf mı:** hayır (winsock/`inet_pton`, `flush_dns_cache` için `dnsapi.dll`), ama WinDivert kullanmaz
- **Başlık/eş dosya:** `dns.h`

## Ne yapar
- **Soru tablosu** (`table`, `DNS_SLOTS` 2048, açık adreslemeli, en çok `DNS_PROBES` 16 doğrusal yoklama): anahtar soran soket (adres, port) ve işlem kimliği; kayıt `DNS_TTL_MS` (6 sn) yaşar. `insert` önce bütün yoklama dizisinde aynı sorunun CANLI kaydını arar (süresi dolmuş önceki bir slotu seçmek aynı soruya ikinci kayıt verirdi), sonra boş/süresi dolmuş slotu, o da yoksa en eskiyi değiştirir.
- **Sahtelik denetimi** (`answer_forged`): ileti 12 bayttan kısa ya da rcode != 0 ise sahte; sorular ve yanıt kayıtları gezilir, `A` kaydı `bad_v4` (0/8, loopback, 224+, engel listesi; LAN adresleri yalnızca `lan_ok` iken kabul), `AAAA` kaydı `bad_v6` (::, ::1, engel listesi). Ayrışamayan ileti sahte sayılır. Yerleşik engel sayfası adresleri: `195.175.254.2` ve `2a01:358:4014:a00::3` (Türk Telekom; hibrit açılınca eklenir).
- **`dns_handle_incoming_hybrid`:** yanıtı soruyla eşler; yoksa `NOT_OURS`. Temiz çözücüden geliyorsa: soru zaten yanıtlandıysa `DROP`; bir bekletme varsa NXDOMAIN `DROP` (bekleyen geçerli), başka yanıt bekleyeni değiştirir; NXDOMAIN ise ve `hold_reserve` yer verirse `HOLD`; diğer hepsi `REWRITE`. Sorulan çözücüden geliyorsa sahtelik denetimi (çözücü yerelse LAN adresleri serbest, `resolver_is_local`) yapılır: sahte ise bekleyen yanıt hemen vadesi gelir ve `DROP`; değilse bekleyen atılır ve `PASS`. Başkasından gelen yanıt hiçbir zaman yarışı bitirmez (`PASS_OTHER` ya da `DROP`).
- **Bekletme** (`holds`, `hold_reserve`, `dns_hold_put`, `dns_hold_take_due`): bekleme penceresi çözücünün yumuşatılmış yanıt süresine (`srtt = (3 * srtt + örnek) / 4`) göre; çözücü ardışık `DNS_HOLD_SILENT` ıskadan sonra sessiz sayılır ve `DNS_HOLD_SILENT_MS` süresince bekletilmez; ardından tek deneme. Zorlanan (`forced`) çıkış ya da kapanıştaki boşaltma ıska sayılmaz.
- `dns_handle_outgoing`: yeniden gönderimi (`retx`) ayırt eder; üzerine yazılan kayıtta bekleyen yanıt varsa hemen vadesi gelir (`hold_due_now`).
- `flush_dns_cache`: `dnsapi.dll`'i System32'den yükleyip `DnsFlushResolverCache` çağırır (motor başlamadan önce sahte yanıtlanmış adları unutturmak için).

## Önemli işlevler ve veriler
- `dns_add_block_ip`, `dns_set_clean`, `dns_set_hybrid` (yerleşik adresleri seçenek sırasından bağımsız ekler), `dns_answer_is_forged`, `dns_handle_*`, `dns_hold_*`, `dns_reset_for_test`.
- Durum: `table`, `holds` (32), `resolvers` (8, en az kullanılan değiştirilir), `reserved`, `clean_*`, `block_v4/v6`.

## Bağlantılar
- **Kullandıkları:** `dns.h`, `syslib.h` (`load_system_dll`), winsock, `windows.h`.
- **Kullananlar:** `src/engine/engine.c` (`dns_outbound`, `dns_inbound`, `hold_releaser`; hepsi `dns_cs` kritik bölümü altında).
- **Testleri:** `tests/dns_test.c` (listede; `-Isrc/engine`), `tests/fuzz/fuzz_dns.c`.

## Dikkat
- Modül kilitsizdir; çağıranın `dns_cs` ile seri çağırması şarttır (`dns.h` açıkça "not thread safe" der).
- Bu sayfa dosyanın tamamı okunarak yazıldı (kaynak satır satır gezildi) ve CLAUDE.md ile çelişmez; yalnızca CLAUDE.md `dns.c`'yi "own DNS question table + hybrid race verdicts + forged-answer check" diye anar, bekletme (hold) mekanizmasını anlatmaz, kod onu içerir.
