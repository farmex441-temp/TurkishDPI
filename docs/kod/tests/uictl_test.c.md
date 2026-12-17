# `tests/uictl_test.c`

**Özet:** Pencerenin denetim listesini (`src/app/uictl.h`) pencere açmadan sınar: her kimlik listede tam bir kez, dağıtıcı tarafından tanınır, sayfaya sığar, aynı sayfada çakışmaz.

- **Katman:** birim testi
- **Saf mı:** evet (`uictl.h` yalnızca başlıktır)
- **Sınanan:** `src/app/uictl.h` (`UICTL_LIST`, `uictl_known`, `uictl_retired`, `uictl_on_page`, `uictl_focus_returns`, `uictl_press_ignored`)

## Ne sınar
"Otomatik güncelle" hatasının sınıfını yakalar: çizilmiş ve oluşturulmuş ama tıklamaları dağıtıcıdan geçmeyen bir denetim.

## Durum grupları
- Liste sayısı kimlik aralığıyla uyumlu; emekli numaralar (`ID_RETIRED_*`) sonraki kimlikleri yerinde tutar (`ID_DN_ACT0 == 223`, `ID_DT_LOG == 230`).
- `ID_BACK`..`ID_CTL_END-1` ve `ID_U3D_FIRST`..`ID_U3D_END-1` aralığındaki her kimlik bir kez; dışındakiler tanınmaz.
- Her denetim 400x520 sayfa içinde ve en az 32 px'lik vuruş alanında; aynı sayfada hiçbir iki denetim çakışmaz.
- Üç anahtar (`ID_T_START`, `ID_T_PAY`, `ID_T_UPD`) Ayarlar sayfasında anahtar türünde; geri düğmesi yalnızca itilmiş sayfalarda, dişli yalnızca ana sayfada, Sitelerim çöp düğmeleri satır başına bir (40x40, `y == 112 + 41*i`).
- B1: yıkıcı denetimlerde (`ID_UN_OK`, çöp düğmeleri) odak geri verilmez; kaldırma onayı her zaman ilk denetimde (Vazgeç) başlar.
- B4: çift tıklamanın ikinci basışı, ilk tıklama sayfayı değiştirdiyse yok sayılır (`uictl_press_ignored`); çift tıklama süresi 500 ms ile sınırlıdır (`UICTL_DBL_CAP_MS`).

## Derleme ve çalıştırma
- Otomatik listede: `uictl_test|tests/uictl_test.c|-Isrc/app|-`; MSVC satırı dosya başında.
- Argüman almaz; sonda `uictl_test: N checks, M failures`.

## Dikkat
Özel bir tuzak yok.
