# `src/app/uisettings.c`

**Özet:** Ayarlar sayfasının anahtar ve sürüm satırı modelini, Sitelerim ve kaldırma onayı metinlerini üreten saf C dosyası.

- **Katman:** uygulama
- **Saf mı:** evet
- **Başlık/eş dosya:** `uisettings.h`

## Ne yapar
- `us_map`: site sayısından "N site" ve "Sitelerim, N site" üretir (negatif sayı 0 sayılır); anahtar durumlarını doldurur; her anahtarın erişilebilir adı etiket + (bilinmiyorsa) ", denetleniyor"dur.
- `map_version` güncelleme durumuna göre sürüm satırını kurar:
  - `UH_UPD_CHECKING`: "Güncellemeler denetleniyor…" (meşgul);
  - `UH_UPD_BUSY`: "Güncelleniyor: {etiket}…" (meşgul);
  - `UH_UPD_OFFER`: "Yeni sürüm hazır: {etiket}", düğme "Güncelle";
  - `UH_UPD_STAGED`: "{etiket} kurulmaya hazır", düğme "Şimdi kur";
  - `UH_UPD_FAILED`: nedeni en çok `US_LABEL_MAX` (28) karakterse satır etiketi odur, değilse "Güncelleme yapılamadı"; düğme "Yeniden dene";
  - diğer: "Sürüm {x}" ve son denetim "güncel" dediyse " · güncel"; düğme "Denetle".
- Meşgulken eylem `US_VA_NONE`'dır ve erişilebilir ad ", bekleyin" ile biter; düğme odaklanır ama bir şey yapmaz. Başarısız güncellemede uzun neden yalnızca ekran okuyucu yansımasında (`ver_mirror`) kalır.
- Sitelerim: `us_ms_value` ve `us_ms_mirror` satırın değerini `uidetails.c`'deki `ud_site_value` / `ud_site_mirror` ile, silinirken "kaldırılıyor…" ile verir; hiç denenmemişse değer boştur.
- `us_click_armed`: değişim zamanı 0 ise ya da saat geri gittiyse (`now < laid_at`) ya da çift tıklama süresi geçtiyse 1.
- Kaldırma onayı: dört madde (ayarlar/öğrenilenler/günlük, açılış görevi, Program Files kopyası, WinDivert sürücü hizmeti) ve `us_un_sentence` ile hepsinin tek metni.

## Önemli işlevler ve veriler
- `us_map`, `us_sw_label`, `us_sw_caption`, `us_ms_*`, `us_click_armed`, `us_un_item`, `us_un_ok_name`, `us_un_sentence`, `us_len`.
- Sabit diziler `SW_LABEL`, `SW_CAPTION` (Banka sitelerine dokunma / Windows açılışında başlat / Otomatik güncelle).

## Bağlantılar
- **Kullandıkları:** `uisettings.h`, `uidetails.h` (`ud_site_value`, `ud_site_mirror`), `uihome.h`.
- **Kullananlar:** `src/app/ui.c`.
- **Testleri:** `tests/uisettings_test.c`.

## Dikkat
- Metinler V3-SPEC bölüm 4, 4.1, 4.2 ve 10 ile birebir tutulur; test sabitler.
- `ver_label` 48, `ver_name` 96, `ver_mirror` 200 karakterlik sabit tamponlardır; uzun metin sessizce kesilir (`sb_add` sınırı).
