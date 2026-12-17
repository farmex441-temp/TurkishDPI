# `tests/policy_test.c`

**Özet:** Motorun saf kararlarını (`src/engine/policy.c`): WinDivert filtre metnini ve ödeme dışlaması önceliğini, eski üreticiyle karşılaştırarak sınayan birim testi.

- **Katman:** birim testi (motor)
- **Saf mı:** evet
- **Başlık/eş dosya:** `src/engine/policy.h`, `policy.c`

## Ne yapar
- `old_build_filter`: 2.0.2 öncesi `build_filter` kopyası (global'ler parametre, geniş tampon). `policy_build_filter` çıktısı her seçenek bileşimi için bununla aynı olmalıdır.
- En uzun filtre `POLICY_FILTER_CAP` içine sığar; çok küçük tampon `-1` verir ve taşırmaz.

## Test grupları
- `test_filter`: seçenek bileşimleri ve sığma/taşma denetimi.
- `test_consumers` (2.1.0): filtrenin tüketicilerden kurulması.
- `test_exclusion`: ödeme dışlama önceliği; pakette görünen ad karar verir, öğrenilmiş adres yalnızca ad yokken (`policy_excluded`).

## Derleme ve çalıştırma
- Otomatik listede: `policy_test`; kaynaklar `tests/policy_test.c src/engine/policy.c src/engine/core/udpdpi.c`, `-Isrc/engine -Isrc/engine/core`.
- Argüman yok; yönetici ve WinDivert gerekmez.

## Bağlantılar
- **Kullandıkları:** `policy.h`, `udpdpi.h` (`udp_windivert_clause`).
- **Kullananlar:** CI test işleri.

## Dikkat
Başlık yorumu yalnızca ilk iki grubu sayar; `test_consumers` 2.1.0 sonrası eklenmiştir.
