# `src/app/dnswire.c`

**Özet:** DNS tel biçimi ve site adı işlemlerinin uygulaması: sorgu kurma, sıkıştırılmış isim okuma, yanıt doğrulama, sahte adres tanıma, engel sayfası öğrenme kararı, yazılan adı ayıklama.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet
- **Başlık/eş dosya:** `dnswire.h`

## Ne yapar
- `dnsw_build_query`: etiketleri `[A-Za-z0-9_-]` ile sınırlar, etiket 1-63 bayt; `cap < 512` ya da uygunsuz ad için 0 döner. Sorgu `id` ve `RD` ile, A/IN.
- `dnsw_skip_name` ve `dnsw_read_name`: ileri/kendi kendine gösteren işaretçi, ayrılmış etiket türü, mesaj dışına taşan etiket ve 255 baytı aşan ad hatadır. `dnsw_read_name` küçük harfe çevirir.
- `dnsw_check_answer`: önce başlık (`id`, QR, opcode, soru sayısı 1), sonra soru adı/tür/sınıf eşleşmesi; ancak **bizim sorumuza** ait yanıt hata kodu bildirebilir (yoksa görmezden gelinir). Cevap bölümü baştan sona çözülür; herhangi bir sahte A kaydı `DNSW_FORGED` yapar; A kaydı yoksa `DNSW_NO_A`.
- `dnsw_bogus_ipv4`: sabit bir tablo (`195.175.254.2` ve `193.192.98.43` engel sayfaları) ve özel/loopback/multicast aralıkları.
- `dnsw_pick_block_ips`: bir adres, ağın çözücüsünden en az iki sitede göründüyse, bu sitelerden en az ikisi için temiz çözücünün kullanılabilir yanıtı varsa ve hiçbir temiz yanıtta geçmiyorsa engel sayfası sayılır; temiz sorgusu başarısız olan site ne onaylar ne veto eder.
- `dnsw_host_extract`: boşluk benzeri karakterleri (U+00A0, U+3000, U+200B, U+FEFF dahil) kırpar; U+3002, U+FF0E, U+FF61 nokta sayılır.
- `dnsw_host_check_ascii`: yerinde küçük harfe çevirir; son etiket rakamla başlıyorsa reddeder.

## Bağlantılar
- **Kullandıkları:** `dnswire.h`, `<string.h>`.
- **Kullananlar:** `probe.c` (DNS ölçümü), `dohm.c` (`dohm_check_response`), `dohreq.c` (`dnsw_build_query`), `ui.c`, `uisite.c`.
- **Testleri:** `tests/dnswire_test.c`, `tests/fuzz/fuzz_dnswire.c`; `probe_loop_test`, `m1_test`, `uisite_test`, `dohreq_test` de bu dosyayı derler.

## Dikkat
- `dnsw_check_answer` ad karşılaştırmasını düz C dizgisi olarak yapar; içinde `.` ya da NUL bulunan bir etiket iki etiketten ayırt edilemez (kodda bilinçli not edilmiş).
- Engel sayfası adresleri Türk Telekom için 2026'da görülmüş; yorumda "diğerleri doğrulanmadı" yazar.
