# `src/engine/decide.h`

**Özet:** Motorun paket başına karar arayüzü: ayrıştırılmış paket görünümü (`pkt_view`), karar bağlamı (`decide_ctx`), sonuç (`decide_result`) ve `decide_packet` ile dönüş kodları (`DECIDE_*`).

- **Katman:** motor
- **Saf mı:** evet (WinDivert ve Win32 yok, birim testi var)
- **Başlık/eş dosya:** `decide.c`

## Ne yapar
- `engine.c` bir paket alır, `decide_packet` çağırır ve kararı uygular; kararın kendisi burada, birim testli yerdedir.
- Tek `pkt_view` IPv4 ve IPv6'yı kapsar: uzunluk alanı ile yakalanan uzunluk farkları (`lenmis`, `badlen`), IP başlık uzunluğu, TCP/UDP alanları.
- `decide_ctx`: yapılandırma (`raw_config cfg`, `no_decoy`, temiz DNS var mı ve portu, `dns_hybrid`, `desync_cfg dcfg`, ödeme dışlaması `exclude`, `name_listed` / `ip_learned` geri çağrıları) ve durum (`ipid`, UDP akışları `flows`, "Reset distance" not sayaçları). Sıfırlanmış bağlam geçerlidir.

## Önemli işlevler ve veriler
- Dönüş kodları `DECIDE_PASS` (aynen geri ver), `DECIDE_DROP` (sahte RST, QUIC Initial), `DECIDE_SEND` (`out->pkt[0..n)` sırayla, sonra `replaced` değilse özgün), `DECIDE_REWRITE` (yerinde değişti: sıra/ack çevirisi), `DECIDE_DNS_OUT` / `DECIDE_DNS_IN` (kararı `dns.c` verir).
- `decide_result`: `crafted`, `l4`, `kind`, `excluded` (ödeme koruması dokunmadı), `tls_plen`, `large`, `lenmis`/`ipfield`/`dport` (ölçüm notu), `recompute`, `xfull` (çeviri tablosu doluydu), `rst_note` ve mesafe alanları.
- `pkt_view_parse(v, pkt, len, v6, outbound)`: TCP ya da UDP paketini ayrıştırır; olmazsa 0 (paket değişmeden geçer). IPv6'da uzantı başlığı olan paket ayrıştırılmaz.
- `decide_reset(d)`: IP kimliği, UDP akışları ve çekirdek tabloları sıfırlar.
- `decide_packet(...)` = `decide_packet_ck(..., DECIDE_CK_TCP, ...)`; `ck` yakalanan paketin TCP sağlama bayrağını taşır. Başlıktaki uzun açıklama WinDivert 2.2.2'nin bayrağı yakalamada ve gönderimde nasıl yorumladığını anlatır.
- `decide_hops_guess(ttl)`: TTL'den atlama tahmini (64, 128, 255'e en yakın üst başlangıç).
- `decide_key6(a)`: IPv6 adresinden 32 bitlik atlama tablosu anahtarı (asla 0).
- `PKT_PAD_MAX` (46): Ethernet dolgusu taşıyabilecek en büyük yakalama.
- `DECIDE_RST_NOTES` (4): çalıştırma başına en çok "Reset distance" notu.

## Bağlantılar
- **Kullandıkları:** `core/raw_desync.h`, `core/udpdpi.h`, `desync.h`, `policy.h`.
- **Kullananlar:** `src/engine/decide.c`, `src/engine/engine.c`, `src/engine/engine_args.h`, `tests/decide_test.c`.
- **Testleri:** `tests/decide_test.c` (listede), `tests/presets_test.c` da `decide.c` ile derlenir.

## Dikkat
- Durum çekirdek tablolardadır (`tcpdpi.c`, `rawscope.c`): atlama, çevrilmiş bağlantılar, dokunulan ve sahte paketsiz sunucular.
- `DECIDE_REWRITE` sonrası paket yakalanan bayraklarla gönderilir; `recompute` doluysa sağlama bayrağı temizlenir (sürücü hesaplar).
