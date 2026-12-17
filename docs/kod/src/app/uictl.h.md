# `src/app/uictl.h`

**Özet:** Pencerenin bütün denetimlerini (kimlik, sayfa, tür, konum, boyut) tek bir `UICTL_LIST` tablosunda toplayan, saf C başlığı; tıklama dağıtıcısı ve denetim tablosu bundan üretilir.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 yok, birim testi var)
- **Başlık/eş dosya:** yalnızca başlık (`src/app/ui.c` kullanır)

## Ne yapar
- Sayfaları sıralar: `PG_HOME` kök sayfadır; `PG_DETAILS` (Ayrıntılar), `PG_SETTINGS` (Ayarlar), `PG_SITE` (Site kontrolü), `PG_MYSITES` (Sitelerim) ve `PG_UNINSTALL` (kaldırma onayı) üstüne itilir. Geri düğmesi `PG_PUSHED` ile ana sayfa dışındaki her sayfaya konur.
- Denetim türlerini sayar (`K_ICON`, `K_PRIMARY`, `K_SECONDARY`, `K_TOGGLE`, `K_NAV`, `K_MENU`, ...).
- Kimlikleri iki bloka böler: `ID_BACK`=200'den `ID_CTL_END`'e kadar ve 400'den başlayan `ID_U3D_FIRST` bloğu (Ayarlar satırları, Sitelerim, kaldırma onayı).
- `UICTL_LIST(X)` makrosu `X(id, sayfa, tür, x, y, w, h)` satırlarıdır; koordinatlar 400x520 pencerede mantıksal pikseldir.
- Çalışma anında `ui.c` bazı denetimleri taşır/boyutlandırır (örn. `ID_ACTION` bir ya da iki düğmeyle, Ayrıntılar'daki kaydırılan içerik); tablodaki girdi "ad" yer değerdir.

## Önemli işlevler ve veriler
- `uictl_known(id)`: id pencerenin bir denetimiyse 1; `WM_COMMAND` ve Enter dağıtıcısının kullandığı TEK sınamadır (tablodan `switch` üretir).
- `uictl_retired(id)`: Ayarlar'dan kalkan dört numara (`ID_RETIRED_211/215/216/218`); numara boş kalır, denetim yoktur, böylece sonraki kimlikler (`--focus` / `--press` ofsetleri, smoke `CLICK<id>` senaryoları) kaymaz.
- `uictl_on_page(cp, p)`: bir denetimin sayfası `p`'ye uyuyor mu (`PG_ALL`, `PG_PUSHED` dahil).
- `uictl_focus_returns(p, id)`: sayfaya geri dönüldüğünde odak eski denetime verilir mi; kaldırma onayında ve yıkıcı denetimlerde (`ID_UN_OK`, Sitelerim çöp düğmeleri) hayır.
- `uictl_press_ignored(...)`: sayfa değişiminden önceki tıklamanın çift/üçlü tıklama devamı olan basışı yok sayar; bekleme `UICTL_DBL_CAP_MS` (500 ms) ile sınırlıdır.
- `UICTL_MS_ROWS` (8): Sitelerim'de en fazla 8 site satırı.

## Bağlantılar
- **Kullandıkları:** hiçbir şey (yalnızca `inline` işlevler ve makrolar).
- **Kullananlar:** `src/app/ui.c`, `tests/uia_probe.c`, `tests/uictl_test.c`, `tests/uisettings_test.c`.
- **Testleri:** `tests/uictl_test.c` (`build-tests.sh` listesinde): her denetim dağıtılıyor mu, kimlikler benzersiz mi, hepsi 400x520 sayfanın içinde mi, aynı sayfada çakışma var mı.

## Dikkat
- Başlığın yazılma nedeni: elle yazılmış bir kimlik aralığının ("id >= ID_TAB0 && id <= ID_EXIT") sonuna eklenen bir anahtar çiziliyor ama tıklaması, Space/Enter ve UIA Invoke yok sayılıyordu. Yeni denetim yalnızca `UICTL_LIST`'e eklenmelidir.
- Eski kimlik numaralarını silmek ya da yeniden numaralamak odak/tıklama senaryolarını bozar; yeni kimlikler sona eklenir (başlıktaki "appended" notları).
- `ID_BACK` Site kontrolü sayfasında çalışma anında "İptal"in arkasına taşınır (ui.c); tablodaki sıra Tab sırasının tam hali değildir.
