# `tests/filtereval.h`

**Özet:** `policy_build_filter` ve `udp_windivert_clause` çıktısındaki WinDivert süzgeç metnini WinDivert.dll olmadan değerlendiren küçük bir test değerlendiricisi.

- **Katman:** birim testi (yardımcı başlık)
- **Saf mı:** evet (Windows'ta winsock, başka yerde `arpa/inet.h`; sürücü yok)
- **Başlık/eş dosya:** `presets_test.c` içinde `#include "filtereval.h"`

## Ne yapar
Süzgeç metnini yapay paketler (`filtercase.c`) üzerinde çalıştırır. Dilbilgisi: `expr = and {"or" and}`; `and = unary {"and" unary}`; `unary = "!" unary | "(" expr ")" | test`; `test = ad [işleç değer]` (`== != >= <= > <`); çıplak ad, sıfır olmayan/var ise doğrudur. Desteklenen adlar: `outbound inbound loopback ip ipv6 tcp udp`, `ip.Id ip.DF ip.SrcAddr`, `ipv6.SrcAddr ipv6.FlowLabel`, `tcp.SrcPort DstPort PayloadLength Payload[n] Rst Syn Ack`, `udp.SrcPort DstPort PayloadLength Payload[n]`. Değerler: ondalık, a.b.c.d, IPv6 metni.
WinDivert anlambilimi: pakette olmayan katmanın alanı ya da yük sonrası bayt testi yanlış yapar; yük uzunluğu IP uzunluk alanından gelir. Bilinmeyen ad ya da sözdizimi hatası tahmin edilmez, `-1` (hata) olur.

## Önemli işlevler ve veriler
- `fe_t`: ayrıştırma durumu (paket, uzunluk, v6/yön, katman ofsetleri, süzgeç metni, hata).
- `fe_word`, `fe_peek_kw`, `fe_field`: sözcük okuma ve alan değeri çözme.
- `fe_test`, `fe_unary`, `fe_and`, `fe_expr`: özyinelemeli ayrıştırıcı/değerlendirici.
- `filter_eval(filter, p, len, v6, outbound)`: dışa açık giriş; 1/0 ya da hata için -1.

## Bağlantılar
- **Kullandıkları:** yalnızca standart başlıklar ve soket başlıkları.
- **Kullananlar:** `tests/presets_test.c` (değerlendirme sonuçlarını `filtercase_expected` ile karşılaştırır).
- **Testleri:** kendi testi yok; `presets_test` otomatik listede. Başlık yorumuna göre `--engine --check-args` aynı vakaları WinDivert.dll ile karşılaştırarak bu değerlendiriciyi dürüst tutar.

## Dikkat
Yalnızca bu iki süzgeç üreticisinin yazdığı dili kapsar; genel WinDivert dili değildir.
