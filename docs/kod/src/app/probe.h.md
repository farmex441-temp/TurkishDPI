# `src/app/probe.h`

**Özet:** Bağlantı sondalarının genel arayüzü: HTTPS/DNS/TCP sondaları, iptal sinyali, engel sayfası öğrenme, site teşhisi için olgu toplama, ulaşılabilirlik testi ve ağ türü olguları.

- **Katman:** uygulama
- **Saf mı:** hayır (Win32/WinHTTP/Winsock; `probe_retry_worth` ve normalleştirme gibi küçük kısımlar saftır)
- **Başlık/eş dosya:** `probe.c`

## Ne yapar
- **İptal:** süreç çapında tek manuel-sıfırlamalı olay: `probe_cancel`, `probe_cancel_reset`, `probe_cancelled`, `probe_cancel_latch` (çıkışta kalıcı, sonra hiçbir sıfırlama etkili olmaz), `probe_cancel_event`. Bekleyen her sonda birkaç ms içinde `PROBE_CANCELLED` (-100) döner; bu "cevap alınamadı"dır, "başarısız" değildir, çağıran kaydetmemeli ve durum değiştirmemelidir. İptal edilemeyenler: `probe_tcp_connect_ms`, `probe_normalize_host`, `probe_flush_dns_cache`, `probe_flush_dns_names`.
- `probe_https_many`: paralel HTTPS erişim testi, tüm tur için tek son tarih; ikinci deneme yalnızca hızlı başarısızlıktan sonra (`probe_retry_worth`, en az `PROBE_RETRY_MIN_LEFT_MS` = 1500 ms kalmışsa). `probe_https`, `probe_https_class` (neden başarısız olduğunu da verir).
- `probe_dns`, `probe_dns_ms`, `probe_dns_ms_nx` (NXDOMAIN/NODATA ayırımı).
- `probe_learn_block_ips` / `probe_learn_block_ips_ex`: ağın çözücüsünün verdiği engel sayfası IPv4 adreslerini öğrenir; testte çözücüler değiştirilebilir (`probe_resolvers_t`).
- `probe_collect_facts`: `diag_classify` için bir siteye ait olgular.
- `probe_reach_many`: yerleşik hedeflerin erişilebilirlik testi (`reach.h`); motor durdurulmuş olmalı; `PROBE_REACH_NOT_RUN` (-2).
- `probe_collect_netkind`: yalnızca bir başarısızlıktan sonra çalışmalı; en çok 5 bağlantı (captive için 1 HTTP GET + kontrol sitesi başına bir HTTPS HEAD) ve site başına bir DNS sorgusu; hepsi tek son tarih altında. `PROBE_NETKIND_EXTRA_CTL` = `www.apple.com` müdahale için gereken üçüncü siteyi sağlar. `probe_captive` yalnızca captive kontrolü.
- `probe_normalize_host`: kullanıcının yazdığı metni DNS/WinHTTP'nin kabul ettiği ASCII (punycode) ada çevirir.
- Yalnızca testlere yönelik kancalar: `probe_test_id_source`, `probe_test_live_requests`, `probe_test_https_port`, `probe_test_sysdns`, `probe_test_unlatch`, `probe_test_captive_target`.

## Bağlantılar
- **Kullandıkları:** `diag.h`, `netkind.h`; `struct reach_facts` yalnızca ileri bildirim (ui.c'nin kendi `reach_t` türü yüzünden `reach.h` dahil edilmez).
- **Kullananlar:** `src/app/probe.c`, `src/app/app.c`, `src/app/selftest.c`, `src/app/dohreq.c`, `src/app/system.c` (proxy kontrolü), testler.
- **Testleri:** `tests/probe_loop_test.c`, `tests/dohreq_test.c`; elle: `tests/probe_test.c`.

## Dikkat
`probe_collect_netkind` hiç ayar değiştirmez, proxy kullanmaz ya da algılamaz, yönlendirme izlemez, çerez ya da Windows kimlik bilgisi göndermez, sertifika hatasını yok saymaz; proxy adresi, PAC URL'si ve sertifika adı saklanmaz/günlüklenmez (yalnızca `nk_root_t`/satıcı indeksi ve bellekte kalan 64 bit düzenleyici karması).
