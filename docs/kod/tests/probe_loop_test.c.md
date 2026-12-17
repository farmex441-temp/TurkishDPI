# `tests/probe_loop_test.c`

**Özet:** `src/app/probe.c` dosyasının G/Ç yarısını yönetici hakkı ve dış ağ olmadan, 127.0.0.1 üzerindeki sahte DNS/TCP/HTTP sunucularla sınayan büyük birim testi.

- **Katman:** birim testi
- **Saf mı:** hayır (Winsock, iş parçacıkları, loopback soketleri; ama makineden çıkmaz)
- **Başlık/eş dosya:** `src/app/probe.c`, `dnswire.c`, `sysdll.c`, `diag.c`, `netkind.c`

## Ne yapar
- Sahte DNS sunucusu: geç yanıt, ikinci deneme, yanlış porttan yanıt, sahte (forged), çöp ve aşırı büyük yanıtlar.
- Engel sayfası öğrenme (`probe_learn_block_ips`): tüm sorgular aynı anda, tek son tarih, çağrıdan uzun yaşayan işçiler (yığın ve ad tamponları kullanılmamalı; ASan ile görülür).
- Türkçe harfli yazılmış site adları, sınır uzunluklarının çevresindeki tüm girdi boyları (`test_sweep`, `test_names`).
- İptal (`probe_cancel`): HTTPS için hiç yanıtlamayan (`TCP_HOLD`) veya hemen sıfırlayan (`TCP_RESET`) loopback sunucu, sessiz DNS, askıdaki çözücülerle öğrenme, site gerçekleri; her yarış fazı ve bitişle yarışı bin kez döngüyle; her istek bağlamı serbest bırakılmalı (`live_requests_drain`).
- Ağ türü: captive portal denetimi (tam gövde, yönlendirme izlenmez, başka gövde/durum, bozuk/aşırı büyük `Date`, yanıt yok, iptal), toplayıcının bağlantı bütçesi (1 + en çok 4, ikinci deneme yok), site gerçeklerinde hata nedeni.

## Çağrı sırası (`main`)
`test_retry_rule`, `test_https_deadline`, `test_https_cancel`, `test_cancel_latch`, `test_dns_cancel`, `test_learn_cancel`, `test_facts_cancel`, `test_facts_reason`, `test_captive`, `test_netkind_collect`, `test_netkind_dns_deadline`, `test_dns`, `test_ids`, `test_learn`, `test_names`. `sysdll_init` başarısızsa 2 ile çıkar; sonda `N checks, M failed`.

## Derleme ve çalıştırma
- Otomatik listede: `probe_loop_test`; kaynaklar yukarıdaki beş dosya, `-Isrc/app -Isrc/engine`, kitaplıklar `-lws2_32 -ladvapi32`.
- Zamanlama: hiçbir şey küçük bir pencereye bağlı değil; sahte beklemeler kısa, sınırlar ideal değerin birkaç katı. Yarış döngüsünü ASan altında çalıştırmak önerilir.

## Dikkat
Başlık yorumu en azından bir yük-altı hatasını belgeler (sahte sunucunun ikinci sorguyu kaçırması). Bu sayfa dosyanın tamamı okunarak yazılmadı (yaklaşık 70 KB); başlık, bölüm yorumları ve `main` okundu.
