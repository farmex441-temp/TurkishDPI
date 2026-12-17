# `src/app/uihome.h`

**Özet:** Ana ekranın ne göstereceğini (başlık, alt satır, durum simgesi, eylem düğmeleri, alt şerit, bildirimler) denetleyici durumundan türeten `uh_map` arayüzünü ve ortak satır kırma/sığdırma işlevlerini bildirir.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 yok, birim testi var)
- **Başlık/eş dosya:** `uihome.c`

## Ne yapar
- `uh_in_t`: `ui.c`'nin `g_ui`'den kopyaladığı girdi (durum `UH_ST_*`, ağ notu, ağ adı, faz, tarama adımı, ilk çalıştırma, sürücü/uygulama hatası, çakışma, bildirim bayrakları, güncelleme adımı).
- `uh_out_t`: çıktı (simge `UH_GL_*`, ton `UH_TONE_*`, ilerleme, başlık/alt satır kimlikleri, 0-2 eylem düğmesi, alt şerit `UH_FOOT_*`, bildirim listesi, "n bildirim daha ›" metni).
- Sıralamalar `app.h`'deki `state_kind_t` ve `PH_*` ile aynı sayılardır; `ui.c` derleme zamanında karşılaştırır.
- Bildirim sırası (karar 16.18): güncelleme, proxy onarımı, rakip araç, tek seferlik olanlar, en sonda "banka siteleri korunmuyor".
- Satır kırma (V3-SPEC bölüm 1, karar 16.6): `uh_wrap`, `uh_fit_words`, `uh_notice_maxw`, `uh_notice_fit`.

## Önemli işlevler ve veriler
- `uh_map(in, out)`: durum başına bir satır V3-SPEC 2.2 tablosunu uygular.
- `uh_firstrun_offer(...)`: "Windows ile başlasın mı?" önerisi yalnızca bu oturumda ilk tarama görüldüyse, kapatılmadı/yanıtlanmadıysa, otomatik başlatma kapalıysa (0), durum aktifse ve doğrulanamayan durum değilse doğrudur.
- `uh_driver_row(err)`: WinDivert hatasını satıra çevirir: 2, 126, 193, 1006 indirme yardımı; 1275, 1920 antivirüs yardımı; diğerleri denetleyicinin kendi metni, düğmesiz.
- `uh_middle_ellipsis(in, max, out, n)`: uzun ağ adının ortasını "…" ile değiştirir; vekil çiftini ortasından kesmez.
- `uh_wrap(s, maxw, measure, ctx, brk, maxbrk)`: ortaya en yakın boşlukta kırar; son satırda tek kelime bırakmamaya çalışır; en çok `maxbrk` kırma.

## Bağlantılar
- **Kullandıkları:** yalnızca `<wchar.h>`.
- **Kullananlar:** `src/app/ui.c`, `src/app/uihome.c`, `src/app/uidetails.h`, `src/app/uisettings.h`, `src/app/uisite.c`, `tests/uihome_test.c`.
- **Testleri:** `tests/uihome_test.c` (spec tablosunun her satırı için bir durum; listede `uihome.c` ile derlenir).

## Dikkat
- Denetleyici durumu eklenirse hem buradaki `UH_ST_*` hem `app.h`'deki liste aynı sırada büyütülmelidir.
- Gösterim kararı yalnızca burada verilir; `ui.c` metin seçmez.
