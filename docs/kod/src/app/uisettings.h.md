# `src/app/uisettings.h`

**Özet:** "Ayarlar" sayfasının satır modelini, "Sitelerim" ve kaldırma onayı sayfalarının geometri ve metinlerini bildiren saf C başlığı.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 yok, birim testi var)
- **Başlık/eş dosya:** `uisettings.c`

## Ne yapar
- Ayarlar satırlarının sabit yerlerini verir (`US_Y_MYSITES`, `US_Y_PAY`, `US_Y_START`, `US_Y_UPD`, `US_Y_REPORT`, `US_Y_AV`, `US_Y_VER`, `US_Y_UNINSTALL`, `US_Y_EXIT`, ayırıcılar `US_DIV1..3`); her satır x 12, genişlik 376.
- `us_in_t` (site sayısı, banka koruması, otomatik başlatma -1/0/1, otomatik güncelleme, güncelleme durumu, sürüm, etiket, neden) girdisinden `us_out_t` üretir: "3 site" değeri, üç anahtarın durumu (`US_OFF`/`US_ON`/`US_CHECKING`), erişilebilir adlar, sürüm satırı etiketi ve düğmesi.
- Sitelerim: satır yerleşimi (`US_MS_ROW_Y0` 112, adım 41), boş durum ve giriş metinleri, silme düğmesi adı ve değer/ekran okuyucu metinleri.
- Kaldırma onayı: başlık, madde listesi (`US_UN_ITEMS` 4), not metni, düğme adları.

## Önemli işlevler ve veriler
- `us_map(in, out)`: Ayarlar'ın tüm değişken metinleri. Otomatik başlatma durumu henüz bilinmiyorsa (-1) anahtar `US_CHECKING` olur ve tıklanamaz.
- `us_sw_label`, `us_sw_caption`: üç anahtarın sabit etiket ve açıklaması.
- Sürüm satırı eylemleri `US_VA_*`: `CHECK` ("Denetle"), `INSTALL` ("Güncelle"/"Şimdi kur"), `RETRY` ("Yeniden dene"), `NONE` (meşgul: düğme odaklanabilir ama bir şey yapmaz).
- `us_ms_row_y`, `us_ms_add_y`, `us_ms_remove_name`, `us_ms_value`, `us_ms_mirror`.
- `us_click_armed(now, laid_at, dbl)`: bir üstteki site silinince altındaki çöp düğmesi başka siteyi gösterir; değişimden sonra bir çift tıklama süresi boyunca tıklama yok sayılır.
- `us_un_item`, `us_un_ok_name(armed)`, `us_un_sentence`: kaldırma onayı; silahlanmamış "Kaldır"ın adı ", bekleyin" ekler.
- `US_UN_NOTE`: WinDivert sürücü hizmetinin başka programlarca da kullanılabileceğini ve kaldırmanın onu sileceğini söyler.

## Bağlantılar
- **Kullandıkları:** `uihome.h` (`UH_UPD_*`), `<wchar.h>`.
- **Kullananlar:** `src/app/ui.c`, `src/app/uisettings.c`, `tests/uisettings_test.c`.
- **Testleri:** `tests/uisettings_test.c` (listede; `uisettings.c`, `uidetails.c`, `uihome.c` ile derlenir).

## Dikkat
- Konum sabitleri `uictl.h`'daki Ayarlar girdileriyle (`ID_MYSITES`, `ID_T_PAY`, ...) aynı olmak zorundadır; biri değişirse ikisi birlikte değişmelidir.
- `US_MS_MAX` (8) probe listesinin kapasitesiyle (`PROBE_MAX_HOSTS`) eşleşir.
