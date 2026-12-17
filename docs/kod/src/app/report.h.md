# `src/app/report.h`

**Özet:** Tanı raporunun ("Raporu kopyala") arayüzü: yalnızca sayı, bayrak, sıralama ve sabit tablo indeksi taşıyan `report_in_t`, `report_build`, `report_selfcheck` ve yeniden tarama sayma kuralı.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (Win32 yok)
- **Başlık/eş dosya:** `report.c`

## Ne yapar
- Başka bir ağdaki (okul, başka ISS) bir arkadaşın kopyalayıp geliştiriciye gönderebileceği metni üretir. Bütün tasarımın tek teminatı: metin kişiyi, makineyi ya da ağı tanımlayamaz.
- Bunu sağlayan şey `report_in_t`'nin serbest metin alanı OLMAMASIDIR: yalnızca sayı, bayrak, enum ve sabit tablolara indeks vardır; her tamsayı basılmadan önce kırpılır, tablo dışı enum `"?"` olur, sayımlar ve süreler kova olarak basılır. `report_selfcheck` yalnızca derinlemesine savunmadır (adres, yol, posta, sunucu adı, kimlik benzeri metni ve uzun rakam/hex dizilerini reddeden sezgisel filtre).
- Çağıran sözleşmesi: önce yapıyı `memset` ile sıfırla, sonra bilinenleri doldur; her enum benzeri alanda 0 "bilinmiyor/yok"tur. "değer + 1" saklanan alanlar başlıkta işaretlidir.
- Bölümler: sistem (sürüm, mimari, Windows sürümü), durum, ağ türü ve kontrol siteleri (düzenleyici grubu numarası, karma yok), DNS (hibrit, çözücü indeksi, engel adresi sayısı kovası, M1 `udp_clean_ok`/`doh_ok`), yöntemler, yerleşik hedefler, kullanıcı siteleri (yalnızca sayı), son site testi (adı yok), motor (sürücü hata kodu yalnızca sabit listedeyse), ayarlar, göreli yaşlar, motorun STATS sayaçları (yalnızca sözcük kovası olarak; ödeme geçiş sayacı bilerek yok), `unverified`.
- `report_build` en az `REPORT_MAX` (4096) arabellekle tüm raporu sığdırır; daha küçükse tam satırdan keser ve kesildiğini söyleyen satır ekler; çıktı `report_selfcheck`'ten geçmezse sabit yedek rapor döner. Aynı girdi aynı metni verir.
- `report_rescan_counts`: hangi taramaların `rescans_1h` sayılacağı (watchdog, ağ değişimi/uyanma, kullanıcının "Yeniden tara"sı); başlangıç taraması, devam ettirme, ayar/site testi geri dönüşleri ve kesilen taramanın devamı sayılmaz.

## Önemli işlevler ve veriler
- `report_site_t`, `report_method_t`, `report_target_t`, `report_in_t`; `REPORT_STATE_*`, `REPORT_MODE_*`, `REPORT_TRI_*`, `REPORT_RES_*`, `REPORT_OUT_*`.
- `report_selfcheck` ret kodları 1..11 (satır başına sıra: 8, 3, 2, 9, sonra 4, 5, 6, 7, 10, 11).

## Bağlantılar
- **Kullandıkları:** yalnızca `<stddef.h>`.
- **Kullananlar:** `src/app/report.c`, `src/app/app.c`, `src/app/ui.c`.
- **Testleri:** `tests/report_test.c`.

## Dikkat
Yapıya ASLA `char` dizisi ya da işaretçi eklenmemeli; anonimlik bu kurala dayanır. Sürüm ve "windows:" satırları dışında üç noktalı sayı grubuna izin yoktur (dördüncüsü, örneğin UBR, tüm raporları yedeğe düşürür).
