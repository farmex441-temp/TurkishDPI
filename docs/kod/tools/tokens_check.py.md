# `tools/tokens_check.py`

**Özet:** `docs/design/tokens.json` dosyasındaki tasarım jetonlarının adlarını, değer türlerini ve her iki tema için WCAG 2.x karşıtlık oranlarını denetler.

- **Katman:** geliştirme aracı
- **Saf mı:** evet (standart kütüphane)
- **Başlık/eş dosya:** `docs/design/tokens.json`, `tools/gen_ui_tokens.py`

## Ne yapar
`python -I tools/tokens_check.py [tokens.json]` (varsayılan `docs/design/tokens.json`); hata varsa çıkış 1, aksi 0.
- Jeton adı `^[a-z0-9./-]+$` olmalı; değer sayı ya da `#rrggbb`; yinelenen anahtar hatadır (`load` bunu yakalar).
- `dark` ve `light` temaları aynı renk adlarını tanımlamalıdır.
- Karşıtlık çiftleri (`add()` ile `PAIRS` listesine yazılı), `docs/design/V3-SPEC.md` kurallarıdır: metin >= 4,5:1 (her yüzey ve uyarı rengi üzerinde); vurgu/bağlantı metni, durum renkleri, birincil ve tehlike düğmesi etiketleri >= 4,5; düğme gövdesi, denetim kenarlığı, odak halkası, anahtar yolu ve topuzu, durum simgeleri >= 3:1; meşgul halkanın yolu >= 2:1. Yüksek karşıtlık kipi jeton dosyasında yoktur (sistem renkleri).
- Her kural için en düşük oran ve toplam denetlenen çift sayısı yazılır.

## Önemli işlevler
- `lin()`, `lum()`, `ratio()`: göreli parlaklık ve karşıtlık oranı.
- `load()`: JSON'u yinelenen anahtarları yakalayan bir kancayla okur.
- `main()`: kuralları yürütür.

## Bağlantılar
- **Kullananlar:** `build.yml` `test-sanitizers` işi (`python3 -I tools/tokens_check.py`, ardından `tools/gen_ui_tokens.py --check`).
- **Testleri:** kendisi denetimdir.

## Dikkat
Yeni bir renk jetonu eklerken hangi yüzeylerin üzerine geleceğine göre `PAIRS` kurallarına da girmelidir; aksi halde oranı denetlenmez.
