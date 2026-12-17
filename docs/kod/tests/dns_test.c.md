# `tests/dns_test.c`

**Özet:** `src/engine/dns.c` içindeki sahte DNS cevabı tespitini ve hibrit DNS yarışını (ISS çözücüsü ile temiz çözücü), temiz NXDOMAIN'in bekletilmesini ve soru tablosunu sınayan birim testi.

- **Katman:** birim testi
- **Saf mı:** kısmen: gerçek ağ ve sürücü kullanmaz, ama winsock (`WSAStartup`, `inet_pton`) gerekir; yönetici hakkı gerekmez
- **Başlık/eş dosya:** `src/engine/dns.h`, `src/engine/dns.c`

## Ne yapar
`build` ve `build2` ile `discord.com` sorulu bellek içi cevap iletileri üretir; zamanı elle verilen sayaç `T` (milisaniye) yönetir. `main` önce basit sahtelik vakalarını, sonra aşağıdaki grupları çalıştırır. Makro `EXPECT(cond, what)`; hata `FAIL: ...`, sonda `all passed` ya da `N failures`.

## Vaka grupları
- `main` içinde: BTK blok sayfası, loopback, NXDOMAIN, IPv6 blok adresi, bozuk sıkıştırma işaretçisi, `dns_add_block_ip` ayrıştırma. Sonra hibrit yarış (192.168.1.10:5000 sorgu, 192.168.1.1:53 ISS, temiz çözücü 94.140.14.140:5353): 1) ISS temiz cevap geçer, geç kopya düşer; 2) sahte ISS cevabı düşer, temiz cevap ISS gibi yeniden yazılır (`DNS_IN_REWRITE`); 2b) üçüncü taraf cevabı güvenilmez (`DNS_IN_PASS_OTHER`); 2c) ISS NXDOMAIN bekletilir; 3) yanlış işlem kimliği; 4a-4k) yerel çözücünün LAN adresleri (CGNAT hariç, port kontrolü, aralık sınırları, karışık cevap); 5) IPv6 ULA/link-local.
- `test_hold`, `test_hold_rules`: temiz (olumsuz) cevabın bekletilmesi; yalnız NXDOMAIN tutulur, NODATA/SERVFAIL/REFUSED/FORMERR/NOTIMP hemen iletilir (A, AAAA, HTTPS soruları); her vaka kendi soket portunu kullanır.
- `test_block_list`: `--dns-block-ip` listesi doluysa sessizce atmak yerine bunu bildirir.
- `test_retx_slot`: yeniden gönderilen soru, araya giren süresi dolmuş girdiye değil kendi canlı girdisine bulunur (2.2.0 düzeltmesi); `test_slot`, `dns.c`'nin FNV-1a yuva karmasını (2048 yuva) yineler.

## Bağlantılar
- **Kullandıkları:** `src/engine/dns.c`, winsock.
- **Otomatik listede mi:** evet, `build-tests.sh` içinde `dns_test|tests/dns_test.c src/engine/dns.c|-Isrc/engine` (varsayılan `-lws2_32`). CI ayrıca MSVC ASan altında çalıştırır.

## Derleme ve çalıştırma
`bash .github/scripts/build-tests.sh gcc build/tests` (Windows gerektirir). Argüman yok; hata varsa çıkış 1.

## Dikkat
Test, `dns.c`'nin yuva karmasının bir kopyasına dayanır; `dns.c` karmayı değiştirirse `test_slot` da güncellenmelidir.
