# `tests/handover_test.c`

**Özet:** Yeni kurulan sürüme devri (`src/app/handover.c`) yer tutucu çocuk süreçlerle sınayan test; pencere, yükseltme veya başka bir şey gerekmez.

- **Katman:** birim testi
- **Saf mı:** hayır (Win32 süreç, olay, tutamaç)
- **Başlık/eş dosya:** `handover.h`

## Ne yapar
Test exe'si kendini "yeni sürüm" olarak `--child <kip>` ile başlatır (`child()`); ebeveyn `main()` devir akışını yürütür.

## Vaka grupları
- Çocuk onaylar: ebeveyn onayı görür (eski sürüm çıkardı).
- Çocuk hiç onaylamaz (`never`): sınır içinde yanıt yok, çocuk sonlandırılır.
- Çocuk erken çıkar (`exit`): "exited" görülür, onay sayılmaz.
- Çocuk kilitlenen dosyadan başka bir dosyayı çalıştırır: asla devam ettirilmez.
- Yalnızca hazır olayı miras kalır (miras alınabilir `decoy` kalmaz); çocuk miras bayrağını hemen düşürür.
- Çocuğun değer doğrulaması: yalnızca kendi tablosundaki bir Event kabul; 0, hizasız, çok büyük, kapatılmış, mutex ve dosya reddedilir (`handover_adopt`).
- Bağımsız değişken ayrıştırma (`handover_parse`): `--tray`, `--start-paused`, `--start-paused-for N`, `--updated-from`, `--ready-event`, `--instance-mutex`; bozuk sürüm metni, `0x` öneksiz/hizasız değer, 8 haneden uzun onaltılık, sıfır değer, aşırı uzun sürüm metni, eski güncelleyicinin yalın başlatması.
- 3.0.0 zamanlı duraklatma: `handover_parse_minutes` (1-1440 geçerli; 0, 1441, işaretli, boşluklu, sayı dışı ve taşan değerler geçersiz); geçersiz N düz duraklatmaya düşer, `--tray` korunur.

## Derleme ve çalıştırma
Otomatik listede VAR: `tests/handover_test.c src/app/handover.c`, `-Isrc/app`. MSVC satırı dosyanın başında. Çocuk rolü için `--child <kip>` iç bağımsız değişkeni vardır; elle kullanılmaz. Hatalar `FAIL: <açıklama>` olarak yazılır.

## Bağlantılar
- **Kullandıkları:** `src/app/handover.c`.
- **Kullananlar:** yok.

## Dikkat
Sayfa dosyanın tamamı okunarak yazılmadı; başlık, bağımsız değişken ve ilk doğrulama bölümleri okundu, çocuk-süreç vakalarının ayrıntısı başlık yorumundan alındı.
