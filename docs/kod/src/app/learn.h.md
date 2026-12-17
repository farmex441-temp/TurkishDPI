# `src/app/learn.h`

**Özet:** Ağ başına öğrenmenin saf kısmının bildirimi ve şartnamesi: saklanan kayıt biçimi, yaşlanma, güvenilirlik skoru, hazır ayar sıralaması, ağ kimliği, ini bölümü birleştirme; ağı bulan ve ini'yi yazan Win32 kabuğu `smart.c`'dir.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (Win32/dosya G/Ç yok, karar yollarında kayan nokta yok)
- **Başlık/eş dosya:** `learn.c`; Win32 kabuğu `smart.c`

## Ne yapar
- Kayıt: ini `[net_<id>]` bölümünde `e<N> = trials,ok,ms,day,t100,o100[,fs]` (`learn_rec_t`). `t100`/`o100` yaş ağırlıklı sonuç ve başarı sayısı (1/100); `fs` hızlı başlangıç başarısının son sayıldığı gün. v2.0.2 hâlâ `"%d,%d,%d"` okuyabilir. `learn_parse` döndürür: 0 kayıt değil, 1 kayıt, 2 sonraki sürüm alanları taşıyan (yazılmaz).
- Unutma: her yeni sonuç eski ağırlıkları 0,95 ile çarpar (yaklaşık 20 sonuç belirler, `t100` en çok 2000); takvim her `LEARN_HALF_LIFE` = 14 günde yarıya indirir; tek adımda en çok `LEARN_MAX_STEP_AGE` = 61 gün yaşlandırılır.
- `learn_update`, `learn_update_fast` (günde bir kez sayar), `learn_reduce` (yöntemi değişen sağlayıcı için kaydı yaklaşık 4 etkin sonuca indirir, `LEARN_REDUCE_T100` 400), `learn_age`, `learn_fix_loaded`.
- Güvenilirlik: `learn_score_q` Wilson alt sınırı (z=1), milyonda; `learn_class` (`LEARN_CLASS_WORKED/NONE/FAILED`), `learn_known`.
- Sıralama: `learn_order` (güvenilirlik katmanları `LEARN_TIER` 0,10; katman içinde ölçülmüş hız grupları, sonra sınıfa göre dizin sırası; mevcut kullanılan ayar yalnızca %20'den fazla hızlı bir rakip yoksa önde kalır), `learn_best`, `learn_count_known`.
- Ağ bölümleri: `learn_prune_pick` (en çok `LEARN_MAX_NETWORKS` = 32 bölüm), `learn_prune_day`.
- Ağ kimliği: `learn_net_id` (`LEARN_SRC_MAC/PREV/GW/IFACE/UNKNOWN`: ağ geçidinin MAC'i; çözülemezse aynı bağlantıdaysa bir kez önceki; sonra `gw<IPv4>`; noktadan noktaya yol için bağdaştırıcı GUID'inin 48 bit FNV-1a özeti `if...`; yoksa `unknown`). Peek önbelleği: `learn_route_key_t`, `learn_peek_cache_t`, `learn_peek_get/put/drop` (TTL `LEARN_PEEK_TTL_MS` 30 sn, yalnızca MAC tabanlı yanıtlar önbelleğe alınır).
- Yardımcılar: `learn_day_from_unix`, `learn_unix_from_1601`, `learn_section_merge`, `learn_section_get`.

## Bağlantılar
- **Kullandıkları:** `<stddef.h>`, `<wchar.h>`.
- **Kullananlar:** `learn.c`, `smart.c` (Win32 kabuğu), `app.c`, `report.c`, `ui.c`, testler.
- **Testleri:** `tests/learn_test.c` (`learn_test`).

## Dikkat
Başlıktaki sayılar (0,95; yarı ömür 14 gün; 61 gün sınırı) bilinçli seçilmiş, gerekçeleri yorumlarda yazılıdır (örn. tamamen bayat bir başarısızlık kaydı "kanıt yok"a dönsün diye 60 değil 61). Değiştirirken `tests/learn_test.c` ve gerekçe yorumları birlikte güncellenmelidir.
