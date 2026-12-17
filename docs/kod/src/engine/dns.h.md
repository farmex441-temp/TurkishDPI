# `src/engine/dns.h`

**Özet:** DNS yönlendirmesi ve "hibrit yarış" arayüzü: giden soruları hatırlar, gelen yanıtlar için karar (`DNS_IN_*`) verir, sahte yanıtları ayıklar ve temiz çözücünün NXDOMAIN yanıtını sınırlı süre bekletme mekanizmasını sunar.

- **Katman:** motor
- **Saf mı:** hayır, ama WinDivert'siz (bayt tamponları üzerinde çalışır; winsock ve `flush_dns_cache` için Win32 başlıkları kullanır; birim testi var)
- **Başlık/eş dosya:** `dns.c`

## Ne yapar
- ISP bazı adlara engel sayfası ya da NXDOMAIN ile yanıt verir ve 53. porta giden her sorguyu yakalayabilir (Türk Telekom'da görülen; diğerleri doğrulanmadı). Motor sistemin sorusunu ayrıca standart olmayan portta çalışan temiz bir çözücüye de gönderir; hibrit kipte her soru iki yere gider ve ilk güvenilir yanıt kazanır.
- Çağıran (`engine.c`) bütün çağrıları kendi kritik bölümüyle (`dns_cs`) sıralar; modül iş parçacığı güvenli değildir. Zaman milisaniye olarak dışarıdan verilir (örn. `GetTickCount64()`). Adresler ve portlar ağ bayt sırasında, IPv4 `[0]` öğesindedir.
- `dns_handle_incoming_hybrid` karar kodları: `DNS_IN_NOT_OURS` (aynen ver), `DNS_IN_REWRITE` (temiz çözücünün ilk yanıtı: sorulan çözücüden gelmiş gibi yeniden yaz), `DNS_IN_DROP` (sahte ya da geç kalan çift), `DNS_IN_PASS` (sorulan çözücünün kendi temiz yanıtı), `DNS_IN_PASS_OTHER` (başkasından temiz görünen, güvenilmez), `DNS_IN_HOLD` (temiz çözücünün NXDOMAIN'i, sorulan çözücü henüz sessizken: yeniden yaz ve `dns_hold_put` ile beklet).

## Önemli işlevler ve veriler
- Ayar: `dns_set_hybrid`, `dns_hybrid_enabled`, `dns_set_clean(v4, v4port, v6, v6port)`, `dns_add_block_ip(ip)` (en çok `DNS_BLOCK_MAX` = 32 adres, yerleşik olan dahil; 1 eklendi/vardı, 0 ayrışmadı, -1 liste dolu), `dns_set_hold`.
- `dns_answer_is_forged(data, len)`: hata kodu, engel sayfası, özel/özel amaçlı adres ya da ayrışmayan ileti ise 1 (sahibi yerel olduğu bilinmeyen yanıt için katı denetim). Hibrit yarışta sorulan çözücünün kendi adresi yerelse (RFC 1918, 169.254, loopback, ULA, link-local; CGNAT değil) o çözücünün yanıtında RFC 1918 / 169.254 adresleri kabul edilir.
- `dns_is_dns_packet(data, len, outgoing)`.
- `dns_handle_outgoing(...)`: soruyu hatırlar. Aynı soru (aynı soket, işlem kimliği, çözücü) yarış bitmeden tekrar gelirse yeniden gönderimdir (yarış ve bekletme sürer, yanıt süresi örneği alınmaz: Karn kuralı).
- `dns_handle_incoming` (hibritsiz kip: temiz çözücünün yanıtı), `dns_handle_incoming_hybrid`, `dns_answer_matches`.
- Bekletme: yalnızca NXDOMAIN (rcode 3) bekletilir. Pencere = clamp(3 * srtt + 100, 250, 1000) ms (srtt yokken 500), sorunun tablodaki ömrünü (`DNS_TTL_MS`) aşamaz. `DNS_HOLD_SLOTS` 32, `DNS_HOLD_PKT` 2048 bayt, `DNS_HOLD_SILENT` 3 ıska sonrası çözücü sessiz sayılır, `DNS_HOLD_SILENT_MS` 30 sn sonra tek bir deneme penceresi (`DNS_HOLD_MIN_MS`) ile yeniden denenir. `dns_hold_put`, `dns_hold_take_due(now, ...)` (`UINT64_MAX`: hepsi, kapanışta), `dns_hold_next_due`, `dns_hold_counts`.
- `dns_reset_for_test`, `flush_dns_cache`.

## Bağlantılar
- **Kullandıkları:** yalnızca `<stdint.h>`.
- **Kullananlar:** `src/engine/dns.c`, `src/engine/engine.c`; `tests/dns_test.c`, `tests/fuzz/fuzz_dns.c`.
- **Testleri:** `tests/dns_test.c` (listede; Windows'ta MSVC ASan altında da koşar) ve fuzz `tests/fuzz/fuzz_dns.c`.

## Dikkat
- `DNS_IN_HOLD`'dan hemen sonra, başka çağrıdan önce `dns_hold_put` çağrılmalıdır; çağrılmazsa bir sonraki çağrı rezerve slotu serbest bırakır ve yarış, yanıt gönderilmiş gibi biter.
- Kalan risk (başlık ve kod yorumu): ev yönlendiricisi ISP'nin yanıtlarını ilettiği için, sansürcü özel bir adresle yanıt verirse engel listesinde değilse kabul edilir. Türk engel sayfaları genel adreslerdir.
