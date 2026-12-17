# `src/engine/decide.c`

**Özet:** Motorun paket başına kararı: paketi ayrıştırır, yönüne ve protokolüne göre sahte paket, kesme, TLS kayıt bölme, sahte RST düşürme, QUIC/Discord ses ve DNS devrini seçer.

- **Katman:** motor
- **Saf mı:** evet (WinDivert/Win32 yok)
- **Başlık/eş dosya:** `decide.h`

## Ne yapar
Kurallar (sahte paket, kesme, TLS kayıt bölme ve sıra çevirisi, sıfırlama düşürme, atlama mesafesine göre TTL, sahte paket zarar izleme, QUIC/Discord ses) Shroudly'nin paket arka ucundan uyarlanmıştır (MIT; başlıkta lisans metni var). TurkishDPI'ya ait olanlar: IPv4 ve IPv6 için tek görünüm, IPv6 kuralları, DNS devri, ödeme dışlaması.

- `pkt_view_parse`: IP uzunluk alanını yakalamayla karşılaştırır. Eşitse normal; küçük ve yakalama <= 46 bayt ise bağlantı katmanı dolgusu (görünüm alanda biter); küçük ve büyük yakalama ise büyük gönderim (TSO/LSO) segmenti sayılır (alan bayat ya da 0 olabilir, YAKALAMANIN TAMAMI segmenttir, alana göre kesilmez); alan yakalamadan büyükse ya da başlıkların altındaysa `badlen`.
- `decide_packet_ck` sırası: ayrıştır; UDP ise `decide_udp`; IPv4 TCP parçası (`frag`) asla değiştirilmez; yönlü TCP için büyük gönderim kuralı (`recompute`); `badlen` ise yalnızca TLS kayıt bölme çevirisi uygulanır (`decide_tcp_badlen`); gelen ise `decide_tcp_in`, giden ise `decide_tcp_out`.
- `decide_udp`: IPv4 parçası için DNS yolu yok, yalnızca ilk parça QUIC Initial ise ya da hibrit yarışta gelen DNS yanıtıysa düşer (parçalı yanıt yargılanamaz), diğer parçalar geçer. Port 53 giden `DECIDE_DNS_OUT`; port 53 ya da temiz çözücü portundan gelen `DECIDE_DNS_IN`; QUIC Initial düşer (tarayıcı TCP'ye döner); IPv4 Discord ses akışı ilk paketlerinde sahte datagramlar alır (`udp_decoys4`).
- `decide_tcp_in`: `drop_rst` açıksa ve RST "enjekte" sınıflanıp sunucuya daha önce dokunulmuşsa düşer ve atlama farkı notu üretir (`rst_note`, en çok 4 kez, yalnız mesafeler, adres yok); SYN-ACK'ten atlama mesafesi öğrenilir (`autottl`); 443'ten gelen TLS uyarısı sahte paket zararını işaretler (SYN-ACK mesafesiyle uyuşuyorsa); `tlsrec` açıkken gelen ack/SACK çevrilir, FIN/RST bayrakları çeviri tablosuna işlenir.
- `decide_tcp_out`: önce sahte paket zarar izleme, sonra kayıtlı bölünmüş bağlantının bütün veri segmentleri büyütülmüş biçimde gider (`resend4`); yeniden gönderilen parçalar yeniden kurulur. Sonra veri yoksa ya da SYN/FIN/RST varsa geçer; `proto_inspect`; bilinmeyen protokol ve yerel hedef geçer; ödeme dışlaması (`policy_excluded`) paketi geçirir ve `excluded` işaretler; aksi halde hedefe dokunulur (`rawscope_touch`), sahte paket TTL'si belirlenir ve `desync_compose6` / `desync_compose4` çağrılır. TLS kayıt bölme yalnızca 443'te uygulanır; 80'e giden ClientHello için `tlsrec` kapatılıp diğer teknikler kullanılır.

## Önemli işlevler ve veriler
- `pkt_view_parse`, `decide_packet`, `decide_packet_ck`, `decide_reset`, `decide_hops_guess`, `decide_key6`.
- İç: `xlate_in4`, `xlate_out4`, `resend4`, `grow4` (çeviriyi kaydeder; tablo doluysa böler), `rst_note`, `decoy_ttl` (`autottl` ve öğrenilmiş atlama varsa ona göre, yoksa `fake_ttl`).
- `TCP_CTL(flags)`: SYN/FIN/RST bayraklı veri segmentleri (TCP Fast Open vb.) asla değiştirilmez.

## Bağlantılar
- **Kullandıkları:** `decide.h`, `core/proto.h`, `core/tcpdpi.h`, `core/rawscope.h`, `desync.h`, `policy.h`.
- **Kullananlar:** `src/engine/engine.c`.
- **Testleri:** `tests/decide_test.c`; `tests/presets_test.c` ve `desync_test` ile birlikte derlenir.

## Dikkat
- Büyük gönderim segmentlerinin motora gerçekte ulaşıp ulaşmadığı ölçülmedi diye kodda yazılıdır ("Whether such packets reach the engine at all is not measured yet"); yol birim testlidir.
- Sağlama toplamı: yakalamada TCP bayrağı 0 ise sürücü yeniden hesaplar; 1 ise artımlı güncelleme (RFC 1624). Büyük gönderim segmentinde bayrak 1 olsa da alan yalnızca NIC için sahte başlık tohumu olabileceğinden bayrak temizlenir.
- Aynı dörtlüye yeni SYN gelince eski çeviri silinir.
