# `tests/tray_test.c`

**Özet:** Tepsi simgesi geri çağrı ilkesini (`src/app/traypolicy.h`) sınar: gerçek ya da başka bir program tarafından sahte gönderilmiş `WM_TRAY` iletisinin yükseltilmiş uygulamaya ne yaptırabileceği.

- **Katman:** birim testi
- **Saf mı:** evet (Windows başlığı gerekmez)
- **Sınanan:** `src/app/traypolicy.h` (yalnızca başlık; ayrı kaynak dosyası yok)

## Ne sınar
Her beklenti sabit bir değerdir: simge 1800,1040-1824,1064, 4 piksel pay; kabul alanı x 1796..1827, y 1036..1067 (sağ/alt dışlayıcı).

## Durum grupları
- Fare, işaretçi simge üzerinde: tıklama/çift tıklama `TRAY_TOGGLE`, sağ tuş ve `CONTEXTMENU` işaretçide menü.
- Dört kenarın içi/dışı noktaları ve klavye çapası köşeleri.
- İşaretçi başka yerde, işaretçi konumu bilinmiyor, kabuk önde.
- Simge dikdörtgeni bilinmiyor (gizli taşma): 2.0.2 davranışı, `0,0` konumunda menü açılmaz.
- Klavye: `KEYSELECT` ve Shift+F10 çapada; kabuk klavyede değilse, çapa yoksa (sürüm 3) yok sayılır.
- Klavye menüsü hız sınırı (500 ms aralık).
- Menü açıkken, başka simge kimliği, ilgisiz olaylar yok sayılır; `tray_event_relevant`.
- `tray_decode`: sürüm 4 (olay, kimlik, negatif çapa) ve sürüm 3.
- Kapsamlı tarama: olay x durum kombinasyonlarında kuralların dışında eylem çıkmaz.
- `tray_shell_class`: `Shell_TrayWnd`, ikincil görev çubuğu, iki taşma sınıfı kabul; önek/kısmi eşleşme ret.
- Menü öğeleri (`tray_menu_items`): çalışıyor, duraklatıldı, zamanlı duraklatma, hiçbiri durumlarında sıra ve etiketler (`Aç`, `Duraklat`, `1 saat duraklat`, `Çıkış`).
- `Doğrulanamıyor` durumu ve `tray_tooltip` (ağ adı, boş değerler, 128 karakter kesmesi, sürrogat çiftin ortadan kesilmemesi, `…`).
- `test_double_click`: `tray_toggle_action` ile tıklama-çift tıklama-tıklama dizisi her pencere durumunda; pencere sonunda önde, çift tıklama gizlemez; 32 bit tick sarması dahil.

## Derleme ve çalıştırma
- Otomatik listede: `tray_test|tests/tray_test.c|-Isrc/app|-` (kaynak dosya yok, yalnızca başlık).
- Argüman almaz; sonda `N checks, M failed` yazar, hata varsa çıkış 1.

## Dikkat
Özel bir tuzak yok.
