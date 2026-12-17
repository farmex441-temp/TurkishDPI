# `src/app/uidetails.h`

**Özet:** "Ayrıntılar" sayfasının kaydırılan içerik geometrisini, kaydırma aritmetiğini, satır metinlerini ve uzun adların sığdırılmasını bildiren saf C başlığı.

- **Katman:** uygulama
- **Saf mı:** evet (Win32 yok, birim testi var)
- **Başlık/eş dosya:** `uidetails.c`

## Ne yapar
- Görüntü alanını (`UD_VIEW_TOP` 52 .. `UD_VIEW_BOTTOM` 421) ve içerik ölçülerini (`UD_NOTICE_H`, `UD_ROW_H`, `UD_SITE_H`, ...) sabitler.
- `ud_in_t` (bildirim sayısı, iki satırlı değerler, site sayısı) alıp `ud_layout_t` (her bildirim, bilgi satırı, ayırıcı, "Yeniden tara" ve site satırlarının içerik-y'si, toplam yükseklik) döndürür.
- Kaydırma: üst sınır, kenetleme, görünür kılma, konum göstergesi, fare tekerleği ve PgUp/PgDn/Home/End.
- Metin üreticileri: hız (`ud_speed_*`), DNS, "kaç yöntem denendi", site satırı değeri ve ekran okuyucu karşılığı, yöntem etiketi.
- Sığdırma: tek satır orta üç nokta (`ud_fit_middle`), iki satır (`ud_fit_two`), `uihome.h`'daki ölçüm işlevi (`uh_measure_fn`) ile.

## Önemli işlevler ve veriler
- `ud_layout`, `ud_max_offset`, `ud_clamp`, `ud_reveal`, `ud_thumb`, `ud_wheel`, `ud_key`: geometri ve kaydırma.
- `ud_speed(ms)`: 250 ms altı iyi, 250-600 orta, 600 üstü yavaş, `<= 0` yok (`UD_SPEED_GOOD_BELOW`, `UD_SPEED_FAIR_MAX`).
- `ud_speed_text`, `ud_dns_text`, `ud_learned_text`, `ud_site_value`, `ud_site_mirror`, `ud_mode_label`, `ud_mode_name`, `ud_network_known`.
- `ud_fit_middle`, `ud_fit_two`: sığdırma; sonuç satır sayısı ve kırılma noktası verir.
- `UD_UNKNOWN` ("—"): bilinmeyen değer; asla tahmin edilmez.

## Bağlantılar
- **Kullandıkları:** `uihome.h` (`UH_MAX_NOTICES`, `uh_measure_fn`, `uh_wrap`, `uh_middle_ellipsis`).
- **Kullananlar:** `src/app/ui.c`, `src/app/uidetails.c`, `src/app/uisettings.c`, `tests/uidetails_test.c`.
- **Testleri:** `tests/uidetails_test.c` (listede: `uidetails.c` + `uihome.c` ile derlenir).

## Dikkat
- Koordinatlar mantıksal piksel; "içerik y" görüntü alanının üstünden ölçülür, pencere y'si `UD_VIEW_TOP + y - offset`'tir.
- C kitaplığının geniş `printf`'i kullanılmaz (msvcrt/ucrt/glibc farkı); metinler elle birleştirilir.
- Sayfanın denetim yerleşimi `uictl.h`'daki girdilerle birlikte düşünülmelidir (`ID_DN_ACT*`, `ID_CHANGE`, `ID_RESCAN` içerikle birlikte kayar).
