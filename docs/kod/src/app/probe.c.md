# `src/app/probe.c`

**Özet:** Otomatik algılayıcının bütün ağ sondalarının uygulaması: WinHTTP ile gerçek TLS+HTTP HEAD, kendi DNS istemcisi, engel sayfası öğrenme, site teşhisi olguları, ulaşılabilirlik testi ve ağ türü olguları.

- **Katman:** uygulama
- **Saf mı:** hayır (WinHTTP, Winsock, DnsQuery, crypt32; sistem DLL'leri `sysdll.c` ile çalışma anında yüklenir)
- **Başlık/eş dosya:** `probe.h`

## Ne yapar
- **İptal:** `g_cancel_ev` (manuel sıfırlamalı olay), `g_cancel_latched`. `probe_cancel_latch` önce bayrağı sonra olayı kurar, `probe_cancel_reset` temizledikten sonra bayrağı yeniden denetler; böylece çıkışla yarışan sıfırlama sinyali geri koyar.
- **HTTPS (`req_run`, `https_once`, `https_thread`, `probe_https_many`):** WinHTTP asenkron kipte; tutamakları açan iş parçacığı onları tek başına kapatır. `req_ctx_t` yığın üzerinde, referans sayımlıdır (iş parçacığı + WinHTTP, `HANDLE_CLOSING` son geri çağrıdır). Rapor edilen gecikme TCP+TLS kurulum süresidir (DNS ve sunucunun sayfa süresi dışarıda). Proxy yok, yönlendirme izlenmez, çerez/kimlik yok, keep-alive kapalı.
- **Yeniden deneme:** `probe_retry_worth` zaman aşımı ya da iptalden sonra denemez; hızlı başarısızlıktan sonra yalnızca tam bir deneme sığıyorsa.
- **DNS (`dns_ms_core`, `probe_dns_ms`, `probe_dns_ms_nx`):** her deneme kendi kimliğiyle (en çok `DNS_MAX_TRIES` = 2); cevap, taşıdığı kimliğin denemesine atfedilir; bağlı soket başka adresten gelen paketleri düşürür; yanıt "kullanılamaz ama gerçek" (NXDOMAIN, sahte adres) denemeyi bitirir. Kimlik `RtlGenRandom`, olmazsa sayaç.
- **Engel sayfası öğrenme:** `LEARN_CANARIES` = 5 kanarya adı (`discord.com`, `www.wattpad.com`, `www.roblox.com`, `pastebin.com`, `imgur.com`), her biri için bir iş parçacığı, hepsi `LEARN_DEADLINE_MS` = 6000 ms altında; geç kalan işçi terk edilir, iş yığında referans sayımlıdır ve çağıranın yığınına dokunmaz. Sonuç `dnsw_pick_block_ips` ile seçilir.
- **Site teşhisi (`probe_collect_facts`):** ağ ve temiz çözücü cevapları, gerçek adreslerden ikisine TCP 443, arka planda tam HTTPS isteği; başarısızlık `diag_https_class` ile sınıflanır.
- **Erişilebilirlik (`reach_worker`, `probe_reach_many`):** hedef başına iş parçacığı, bütçe aşılırsa `stop` olayı kurulur ve işler beklenir; `finished` olmayan hedef uygulanmaz.
- **Ağ türü (`probe_collect_netkind`, `nk_job`, `read_proxy`, `chain_root`, `roots_load`):** proxy ayarları yalnızca okunur ve bellekte sıfırlanır (`SecureZeroMemory`); köken Microsoft kök listesine (HKLM) göre sınıflanır; DNS sorgusu isim başına bir iş parçacığı, önce TCP sonra UDP. `net_up` yalnızca yapılandırılmış çözücülerin hiçbiri yerel değilken (`dns_servers_beyond_lan`) DNS cevabıyla ya da HTTP/sertifika cevabıyla kurulur.
- `probe_normalize_host`, `probe_flush_dns_cache`, `probe_flush_dns_names` (dnsapi'de ad başına dışa aktarım yoksa tüm önbelleği boşaltır).

## Bağlantılar
- **Kullandıkları:** `syslib.h`, `sysdll.h`, `probe.h`, `reach.h`, `dnswire.h`, `netkind.h`, `diag.h`.
- **Kullananlar:** `src/app/app.c`, `selftest.c`, `dohreq.c`, `system.c` ve test yürütücüleri.
- **Testleri:** `tests/probe_loop_test.c` (sahte DNS/TCP sunucularıyla, yönetici izni olmadan) ve `tests/dohreq_test.c` (`-DDOHREQ_TEST_HOOKS`); elle: `tests/probe_test.c`.

## Dikkat
- Bu sayfa dosyanın tamamı okunarak yazılmadı; şu bölümler okundu: başlık ve iptal, HTTPS bağlamı ve `probe_https_many`, DNS çekirdeğinin giriş yorumu, engel sayfası öğrenme, `probe_collect_facts` ve `reach_worker` başlangıcı, `read_proxy` ve `probe_collect_netkind`. Kök sınıflama (`chain_root`), `probe_normalize_host` ve `tcp_connect` gövdeleri okunmadı.
- Başarı için `ms >= 0` (en az 1 ms) döner; `-1` başarısız, `PROBE_CANCELLED` ise hiç sonuç değildir.
- Tüm işçiler yığındaki iş yapılarına yazar; iptal ve son tarih yolları bunun için çağıranın beklemesine dayanır (`probe_https_many` her işçiyi `INFINITE` bekler ve işçiler kendi son tarihlerinde biter).
