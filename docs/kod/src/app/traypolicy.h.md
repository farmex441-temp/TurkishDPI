# `src/app/traypolicy.h`

**Özet:** Bildirim alanı (tepsi) simgesinin `WM_TRAY` geri çağrısına ne yapılacağına, tepsi menüsünün öğelerine, simge seçimine ve ipucu metnine karar veren, Win32 çağrısı içermeyen yalnızca-başlık modeldir.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 yok, yalnızca `<wchar.h>`; tüm işlevler `static`, birim testi var)
- **Başlık/eş dosya:** yalnızca başlık; `ui.c` olguları toplar, bu dosya karar verir

## Ne yapar
- `ui.c` bir `WM_TRAY` iletisi aldığında gerekli olguları (simgenin dikdörtgeni, imleç konumu, çapa noktası, menü açık mı, kabuk klavyeyi tutuyor mu, zaman) `tray_input_t` içine doldurur; bu dosya bir karar sabiti döndürür.
- Tehdit modeli dosya başında yazılıdır: pencere yönetici yetkisindeki bir sürece aittir, `WM_TRAY` UIPI'dan geçen iki iletiden biridir; kullanıcının herhangi bir programı iletiyi sahte gönderebilir. Buradaki denetimler "dikkatsiz/başıboş ileti" hijyenidir ve hız sınırıdır, gerçek kimlik doğrulaması değildir. Asıl güvence: pencereyi ya da menüyü göstermek, kullanıcının kendi arayüzümüzde bilinçli girdisi olmadan hiçbir eyleme yol açmaz (menüde harf tuşları yutulur, açılışta öğe seçili gelmez, pencere "güvenli" denetime odaklanır; bunlar `ui.c`'nin işidir).
- Kurallar: fare olaylarında imleç simgenin üstünde olmalı (kabuk simgenin yerini söyleyemiyorsa olay 2.0.2'deki gibi kabul edilir); klavye olaylarında (`NIN_KEYSELECT`, klavyeden `WM_CONTEXTMENU`) çapa noktası simgenin üstünde olmalı ve kabuğun bildirim alanı penceresi ön planda olmalı; menü açıkken hiçbir olay işlenmez; iki klavye menüsü arası en az `TRAY_KEY_GAP_MS`.
- Menü modeli, simge seçimi ve ipucu metni de burada hesaplanır; Türkçe etiketler (`Aç`, `Duraklat`, `Devam et`, `1 saat duraklat`, `Bir siteyi kontrol et…`, `Çıkış`) bu dosyadadır.

## Önemli işlevler ve veriler
- `tray_decode()`: sürüm 4 (`NOTIFYICON_VERSION_4`) ya da 3 biçimindeki `wParam`/`lParam` değerlerini olay, simge kimliği ve çapa noktasına ayırır.
- `tray_event_relevant()`: yalnızca eyleme yol açabilecek olaylar için `true`; `ui.c` pahalı olguları (Explorer'a çağrı) yalnızca bunlar için toplar, fare hareketleri için toplamaz.
- `tray_decide()`: `TRAY_IGNORE`, `TRAY_TOGGLE`, `TRAY_SHOW`, `TRAY_MENU_AT_CURSOR`, `TRAY_MENU_AT_ANCHOR` döndürür. Simge kimliği 1 değilse ya da menü açıksa yok sayar.
- `tray_mouse_ok()`, `tray_keyboard_ok()`, `tray_in_rect()`: simge dikdörtgeni `TRAY_RECT_SLACK` (4 px) payıyla denetlenir; sağ/alt kenar dışlayıcıdır.
- `tray_toggle_action()`: `TRAY_TOGGLE` sonrası ne olacağı (`TRAY_ACT_NONE/SHOW/HIDE`). Çift tıklama `WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_LBUTTONUP` olarak geldiği için `WM_LBUTTONDBLCLK` yalnızca gösterir; öndeki pencerede `WM_LBUTTONUP`, tepsinin yaptığı son gösterimden `dbl_ms` içindeyse bir şey yapmaz, değilse gizler. Zamanlar `GetTickCount()` değeridir, çıkarma taşmaya dayanıklıdır.
- `tray_shell_class()`: klavye gezinmesinde odağı tutan kabuk pencere sınıfları (`Shell_TrayWnd`, `Shell_SecondaryTrayWnd`, `NotifyIconOverflowWindow`, `TopLevelWindowForOverflowXamlIsland`).
- `tray_menu_items()`: menü öğelerini (`tray_item_t`, en çok `TRAY_MENU_MAX`) doldurur. "Duraklat"/"1 saat duraklat" yalnızca ana sayfanın alt çubuğu "duraklat" sunuyorsa (`TRAY_FOOT_PAUSE`), "Devam et" ve gri bilgi satırı ("Saat ss:dd olunca devam eder") `TRAY_FOOT_RESUME` iken görünür.
- `tray_icon_pick()`: durum simgesi "tamam" iken doğrulanamıyorsa uyarı simgesine (`TRAY_ICON_WARN`) çevirir.
- `tray_tooltip()`: "TurkishDPI · {durum} · {ağ}" ya da zamanlı duraklatmada "… · Saat ss:dd olunca devam eder"; uzun ağ adı `…` ile kesilir, vekil çiftin yarısı bırakılmaz.
- `tray_cat()`, `tray_item_add()`: C kitaplığı kullanmayan sınırlı birleştirme yardımcıları.

## Bağlantılar
- **Kullandıkları:** yalnızca `<wchar.h>`.
- **Kullananlar:** `src/app/ui.c` (olguları toplar, kararı uygular; `TRAY_FOOT_*` numaralarının `uihome.h`'deki `UH_FOOT_*` ile aynı olduğunu derleme zamanında denetler).
- **Testleri:** `tests/tray_test.c` (`.github/scripts/build-tests.sh` listesinde, yönetici yetkisi gerekmez).

## Dikkat
- Klavye "Enter/Space" yalnızca pencereyi gösterir, asla gizlemez: bazı Windows sürümlerinde bir Enter için `NIN_KEYSELECT` iki kez gelir.
- Bu dosyanın verdiği güvence sınırlıdır (başlıktaki tehdit modeli): sahte bir ileti pencereyi ya da menüyü kullanıcının önünde açabilir; kural, bunun bir eyleme dönüşmemesidir.
- `tray_item_t::label` `TRAY_LABEL` (48) karakterdir; etiket uzunsa sessizce kesilir.
