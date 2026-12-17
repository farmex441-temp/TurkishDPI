# `src/app/uidetails.c`

**Özet:** `uidetails.h`'daki Ayrıntılar sayfası geometrisini, kaydırma hesabını, Türkçe metinleri ve uzun ad sığdırmayı gerçekleyen saf C dosyası.

- **Katman:** uygulama
- **Saf mı:** evet
- **Başlık/eş dosya:** `uidetails.h`

## Ne yapar
- Küçük bir sınırlı geniş-dize oluşturucusu (`db_t`, `db_init`, `db_add`, `db_int`) kurar; C kitaplığının `printf`'i yoktur.
- `ud_layout`: bildirimler (bir ya da iki satırlı, aralarında `UD_NOTICE_GAP`), beş bilgi satırı (Ağ, Yöntem, Hız, DNS, Öğrenilen), ayırıcı, "Yeniden tara" başlığı ve site satırlarını yukarıdan aşağı dizer. Hiç site yoksa bir "Test sitesi yok" satırı için yer ayırır (`nsite_rows >= 1`). Bildirim sayısı 0..`UH_MAX_NOTICES`'e kırpılır.
- Kaydırma: `ud_thumb` göstergenin yüksekliğini en az `min_h`, en çok iz yüksekliği olarak verir; `ud_wheel` 120'lik çentik hesabını `*acc` birikimiyle yapar (yön değişince birikimi sıfırlar, çıktıyı +-1.000.000 px ile sınırlar); `ud_key` PgUp/PgDn/Home/End.
- Sığdırma: `ud_fit_middle` ve `ud_fit_two`, orta üç noktalı biçimler üzerinde ikili arama yapar (`middle_search`), böylece uzun ad log2(uzunluk) ölçüme mal olur. `middle = 0` ise kelime sınırında "…" ile biter (`uh_fit_words`).

## Önemli işlevler ve veriler
- `ud_layout(in, l)`: yerleşimi doldurur; `l->height` içeriğin toplam yüksekliğidir.
- `ud_reveal(off, top, bottom, ...)`: öğeyi olabildiğince az kaydırarak görünür kılar; görünümden uzun öğede üst kenarı görünüm üstüne koyar.
- `ud_speed_text(ms, ...)`: örn. "149 ms · iyi" ya da "—".
- `ud_site_value(ok, ms, ...)`: `ok > 0` ve `ms > 0` ise "148 ms", `ms` yoksa "açık", `ok == 0` "engelli", `ok < 0` "—".
- `ud_site_mirror(host, ok, ms, ...)`: ekran okuyucu metni; denenmemiş site için "denenmedi".
- `ud_network_known(name)`: ad boş değil ve `smart.c`'nin yer tutucusu "Ağ" değil.

## Bağlantılar
- **Kullandıkları:** `uidetails.h`, `uihome.h` (`uh_wrap`, `uh_fit_words`, `uh_middle_ellipsis`).
- **Kullananlar:** `src/app/ui.c` (ölçüm işlevini GDI ile verir, denetimleri taşır), `src/app/uisettings.c` (Sitelerim satırlarında `ud_site_value` ve `ud_site_mirror`'ı çağırır).
- **Testleri:** `tests/uidetails_test.c`.

## Dikkat
- Metinler `docs/design/V3-SPEC.md` bölüm 3 ve 10 ile birebir tutulur; test bunları sabitler. Metni değiştirmek testi kırar.
- `ud_fit_middle` en az 3 karakterlik biçime iner; 3 karakter bile sığmıyorsa o en kısa biçimi (taşarak) döndürür.
