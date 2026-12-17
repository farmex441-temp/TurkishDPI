# `src/app/netkind.h`

**Özet:** "Bu hangi tür ağ?" kararının saf arayüzü: olgu yapıları, `netkind_t` kararları, izinler ve probun kullandığı yardımcı ayrıştırıcılar.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (sistem çağrısı yok)
- **Başlık/eş dosya:** `netkind.c`

## Ne yapar
- Olguları `probe_collect_netkind` (`probe.c`) toplar: captive portal kontrolü (`nk_captive_t`), saat farkı (`nk_clock_t`, azami 24 saat), kullanıcının proxy ayarları (yalnızca okunur), ağın trafik taşıyıp taşımadığı (`net_up`), her kontrol sitesi için HTTPS sonucu, sertifika hata bayrakları, kök türü (`nk_root_t`), yaprak sertifikanın düzenleyici karması (`issuer_id`, yalnızca bellekte) ve operatör numarası.
- `netkind_classify` tek karar üretir (`netkind_t`): `NET_UNKNOWN`, `NET_OPEN`, `NET_CAPTIVE`, `NET_CLOCK`, `NET_INTERCEPT_LOCAL_AV`, `NET_MANAGED_INTERCEPT`, `NET_MANAGED_PROXY`. Kurallar ilk eşleşme kazanır ve başlık yorumunda sıralıdır (captive, saat, yönetilen müdahale için uyuşan çift, yerel filtre, yönetilen proxy, açık, bilinmiyor).
- Yönetilen kararlar yalnızca güçlü kanıta dayanır; şüpheli her durumda "açık bırak" (fail open) yönünde karar verilir.
- `netkind_allowed`: izin bitleri `NK_ALLOW_ENGINE`, `NK_ALLOW_SEARCH`, `NK_ALLOW_LEARN`, `NK_ALLOW_PROXY_REPAIR`, `NK_ALLOW_ALL`. `netkind_hint`: yalnızca rapor için ipuçları (`NK_HINT_*`).

## Önemli işlevler ve veriler
- Yardımcılar: `netkind_av_match`/`netkind_av_name`/`netkind_av_count` (yerel güvenlik/filtre yazılımı satıcı tablosu), `netkind_http_date`, `netkind_clock`, `netkind_proxy_list_local`, `netkind_pac_url_local`, `netkind_same_operator`, `netkind_resolver_local`.
- `NETKIND_MAX_CTL` = 4; `NETKIND_MIN_CTL_INTERCEPT` = 3 (müdahaleye karar için gereken kontrol sitesi).

## Bağlantılar
- **Kullandıkları:** `diag.h`.
- **Kullananlar:** `probe.c`, `netgate.c`/`netgate.h`, `report.c`, `app.c`.
- **Testleri:** `tests/netkind_test.c`; ayrıca `report_test`, `netgate_test` ve probe testleri `netkind.c`'yi bağlar.

## Dikkat
Başlıktaki tasarım gönderimi `docs/GELISTIRME-PLANI-V3.md` 2.4'tür; bu sayfada okunmadı. Birçok satıcı adı kurumsal ağ geçitlerini de adlandırır; böyle bir ağ geçidi "yerel yazılım" okunur, yani yönetilmiyor sayılır (başlıkta belirtilmiş sınır).
