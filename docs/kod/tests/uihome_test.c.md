# `tests/uihome_test.c`

**Özet:** Ana ekranın içerik modelini (`src/app/uihome.c`) sınar: `docs/design/V3-SPEC.md` bölüm 2.2'deki her satır için glif ve ton, başlık, alt satır, eylem yuvası, sol alt metin ve bildirimler; orta üç nokta ve dengeli satır kırma.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok; yönetici gerekmez)
- **Sınanan:** `src/app/uihome.c`, başlık `uihome.h`

## Durum grupları
- `test_rows`: şartnamedeki her durum satırı için bir durum (`row()`): glif, ton, başlık, alt satır, eylem, alt bilgi, bildirimler.
- `test_gaps`: şartnamenin bıraktığı boşluklar: ağ adı yok ({ağ} içermeyen cümleler), satırı olmayan hata kodları, 2.x bildirimleri.
- `test_priority`: bildirimlerin öncelik sırası (`UH_N_COUNT` kadar bildirimin hepsinin sırada yeri var; güncelleme bildirimleri kendi aralarında).
- `test_limits`: dokuz durum x hata kodları (0, 2, 1275, 1920, 1006) için metin uzunluk sınırları ve yasaklı sözcük denetimi (`banned`).
- `test_ellipsis`: `uh_middle_ellipsis` ağ adını ortadan kısaltır, kısa ad değişmez.
- `test_wrap`: dengeli satır kırma (karar 16.6), sabit ve orantılı genişlik ölçerlerle (`m_fixed`, `m_prop`).
- `test_fit`: `uh_fit_words` sığmayan metni kelime sınırından keser.
- `test_notice_fit`: bildirim sütunu cihaz pikseline yuvarlanarak ölçülür.
- `test_spawn_fit`: uzun "motor işlemi başlatılamadı" metni 1.0/1.25/1.5/2.0 ölçeklerinde sığar.
- `test_firstrun_offer`: `uh_firstrun_offer` (ilk taramadan sonra açılışta başlatma önerisi) koşulları.

## Derleme ve çalıştırma
- Otomatik listede: `uihome_test|tests/uihome_test.c src/app/uihome.c|-Isrc/app|-`.
- Derleme örneği (dosya başında): `gcc -Isrc/app tests/uihome_test.c src/app/uihome.c -o uihome_test`; MSVC: `cl /std:c17 /utf-8 ...`.
- Çıktıyı konsol kod sayfasından bağımsız kılmak için geniş metinler `\uXXXX` kaçışlarıyla yazdırılır (`esc`).
- Argüman almaz; sonda `uihome_test: N checks, M failures`.

## Dikkat
Metin beklentileri Türkçe arayüz metinlerine bağlıdır; arayüz metni değişirse bu test ve `docs/design/V3-SPEC.md` birlikte güncellenmelidir. Dosya büyüktür; bu sayfa grupları işlev adlarından ve başlık yorumlarından özetledi, her satır okunmadı.
