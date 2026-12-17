# `src/app/learn.c`

**Özet:** Ağ başına öğrenmenin saf uygulaması: kayıt ayrıştırma/biçimlendirme, yaşlanma ve unutma, Wilson skoru, hazır ayar sıralaması, ağ kimliği üretimi, ini bölümü birleştirme.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (tamsayı aritmetiği, yaşlanma ağırlıkları sabit tablodan; her derleyicide aynı sonuç)
- **Başlık/eş dosya:** `learn.h`

## Ne yapar
- Yaşlanma: `W_TAB` bir yarı ömürlük (14 giriş) 1/65536 ağırlık tablosu, her ek yarı ömür için bir sağa kaydırma; `weight(age)` monoton azalandır. `scale` başarıları aşağı, başarısızlıkları en yakına yuvarlar (böylece sürekli başarısız bir hazır ayar küçük bir başarı payını sonsuza dek taşımaz); başarılar sonuçların en az yarısıysa "çalıştı" etiketi için 1/100 korunur.
- `learn_update`: yaşlanma ve 0,95 unutma tek adımda (`W_FORGET` = 62260), sonra yeni sonuç; `ms` başarıların yumuşatılmış süresidir (`(eski*7 + yeni*3)/10`, `LEARN_MAX_MS` 60000 ile sınırlı).
- `wilson` / `score_of`: skor `(O + 50 - sqrt(100·O·F/T + 2500)) / (T + 100)`; kareköküne `isqrt64` ile tamsayıda ulaşılır.
- `classify` / `learn_class`: `WORKED` (hâlâ ağırlığı olan başarı ve skor tabanın üstünde ya da başarısızlık payı bir sonuçtan azken), `FAILED`, `NONE`.
- `learn_order`: (1) güvenilirlik katmanı, (2) katman içinde ölçülmüş hız grupları (en hızlı ve ondan en çok %25 yavaş olanlar bir grup; grup içinde dizin sırası), (3) kalan `WORKED`/`NONE`/`FAILED` dizin sırasıyla; (4) mevcut ayar, katmandaki hiçbir rakip %20'den fazla hızlı değilse öne alınır.
- `learn_prune_pick` en eski bölümleri (korunanlar hariç) seçer; `learn_prune_day` eksik `u` değeri için v2.0.2'nin `bt=` zamanına bakar, yoksa bugünü damgalatır.
- `learn_net_id`: ayrıntıları `learn.h`'te.
- `learn_section_merge` / `learn_section_get`: `GetPrivateProfileSection` biçimindeki `k=v\0...\0\0` bloğunu anahtar büyük/küçük harf duyarsız birleştirir ya da okur.

## Bağlantılar
- **Kullandıkları:** `learn.h`, `<string.h>`, `<wchar.h>`.
- **Kullananlar:** `smart.c` (dosya G/Ç'si ve Win32 ağ bulma), `app.c`, `report.c`, `ui.c`.
- **Testleri:** `tests/learn_test.c` (`learn_test|tests/learn_test.c src/app/learn.c|-Isrc/app`; Linux'ta ASan/UBSan altında da derlenir).

## Dikkat
- Saklanan değer bozuksa ya da tanınmayan sürüm alanları içeriyorsa yeniden yazılmaz (`learn_parse` 0/2); kullanıcı el ile düzenlediğinde `t100`/`o100` tutarsızsa `trials`/`ok`'tan yeniden kurulur.
- Saat geri alınırsa `day` geriye gitmez; gelecekteki bir gün yaş 0 sayılır.
