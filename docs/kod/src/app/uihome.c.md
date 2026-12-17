# `src/app/uihome.c`

**Özet:** Ana ekranın metin ve düğme kararlarını (durum -> başlık, alt satır, simge, eylemler, bildirimler) ile ortak satır kırma işlevlerini gerçekleyen saf C dosyası.

- **Katman:** uygulama
- **Saf mı:** evet
- **Başlık/eş dosya:** `uihome.h`

## Ne yapar
- `uh_map` büyük bir `switch` ile her `UH_ST_*` durumunu çözer: aktif (doğrulanamıyor, yeni yöntem, bu ağdan öğrenilen, normal), kısmi, tarama/başlatma (çakışma sorusu, ilk kurulum, adım i / n, "hâlâ deneniyor", bağlantı denetleniyor), bekleme, duraklatıldı (zamanlı/zamansız), çevrimdışı (giriş gerekiyor, saat yanlış, internet yok), yönetilen ağ ve hata.
- Hata satırları `map_error`'da: antivirüs, sürücü (indirme yardımı ya da düz metin), motor durdu (`app_err == 2`), motor başlatılamadı (`app_err == 1`, yeniden dene), yöntem bulunamadı, beklenmedik kapanma.
- `map_notices` bildirimleri sırayla ekler (en çok `UH_MAX_NOTICES`); birden fazlaysa "n bildirim daha ›" ve ekran okuyucu adı üretir.
- Metinler V3-SPEC bölüm 10'dan birebirdir; spec'te olmayan boşluklar kodda "not in the spec" diye işaretlidir (ağ adı yokken cümleler, 2.x bildirimleri).
- Satır kırma (`uh_wrap`): tek satıra sığıyorsa dokunmaz; iki satırda yarı yarıya en yakın bölmeyi seçer, son satırda en az iki kelime kalan bölmeyi tercih eder; olmazsa üç satıra çıkar; hiçbiri sığmazsa en dar geniş satırı veren bölmeyi seçer. Kırma noktası boşluk dizisinin SON boşluğudur, satır boşlukla başlamaz.

## Önemli işlevler ve veriler
- `uh_map`, `uh_driver_row`, `uh_firstrun_offer`, `uh_middle_ellipsis`, `uh_wrap`, `uh_fit_words`, `uh_notice_maxw`, `uh_notice_fit`.
- `UH_NET_MAX` (24): ağ adı bu kadar karakterde ortasından kısaltılır.
- `uh_fit_words`: sığmayan metni kelime sınırında "…" ile bitirir; ilk kelime bile sığmazsa o kelimeyi "…" ile taşırarak tutar, çıktı tamponu yetmezse kelimeyi `n - 2` karaktere keser.
- `uh_notice_fit`: önce `uh_fit_words`, sonra `uh_wrap` ile en çok iki satır.
- `uh_notice_maxw(x, w, scale)`: ui.c'nin `rc()` yuvarlamasına uygun piksel genişliği, iki piksel payla; en az 1.

## Bağlantılar
- **Kullandıkları:** `uihome.h`, `<string.h>`.
- **Kullananlar:** `src/app/ui.c`; `uh_wrap`, `uh_fit_words`, `uh_middle_ellipsis` `uidetails.c` içinde, `uh_middle_ellipsis` `uisite.c` içinde de çağrılır.
- **Testleri:** `tests/uihome_test.c` (`.github/scripts/build-tests.sh` listesinde).

## Dikkat
- Geniş `printf` kullanılmaz; küçük `sb_t` oluşturucusu kullanılır (msvcrt/ucrt/glibc farkları).
- `uh_wrap` en çok 64 boşluk konumuna bakar.
- Bir metni değiştirmek `tests/uihome_test.c` ve `docs/design/V3-SPEC.md` ile birlikte yapılmalıdır.
