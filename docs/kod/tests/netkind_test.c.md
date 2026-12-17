# `tests/netkind_test.c`

**Özet:** `src/app/netkind.c` içindeki ağ türü kararını (açık / captive / yönetilen müdahale / yerel AV süzgeci ...) tablo güdümlü satırlarla ve saf yardımcılarla sınayan birim testi.

- **Katman:** birim testi
- **Saf mı:** evet
- **Başlık/eş dosya:** `src/app/netkind.h`, `src/app/netkind.c`

## Ne yapar
Üstte kısa makrolar (`S_OK`, `S_CERT`, `S_CERT_AV`, `S_CERT_POISON`, `S_FAIL`, `TMO`) bir kontrol sitesinin
gözlemini (`nk_site_t`: https sonucu, sertifika bayrakları, kök türü, AV, DNS zehirlenmesi, yayıncı kimliği)
tarif eder. `row_t` bir ağın tüm gerçeklerini (captive, saat, vekil bayrakları, kontrol siteleri, `net_up`,
iki sitenin aynı operatörde olması) ve beklenen `netkind_t` ile `netkind_hint` değerini taşır.

## Test grupları
- `test_rows`: büyük tablo; her satır `netkind_classify` sonucunu (ve `netkind_hint` bitlerini, `~0u` ise denetlenmez) doğrular.
- `test_allowed`: türe göre izin verilen işler.
- `test_operator`: kontrol sitelerinin operatör gruplaması.
- `test_resolver`: çözücü (DNS) ile ilgili yardımcılar.
- `test_trust_flags`: sertifika güven bayrakları.
- `test_av`: yerel antivirüs süzgeci ayrımı.
- `test_date`: HTTP `Date` başlığından saat doğrulaması.
- `test_proxy`: vekil ayarlarının sınıflanması.

## Derleme ve çalıştırma
- Otomatik listede: `netkind_test`, kaynaklar `tests/netkind_test.c src/app/netkind.c`, `-Isrc/app`.
- Argüman yok; `CHECK(c)` başarısızlığı dosya:satır ve ifadeyle yazar, çıkış kodu hata sayısına bağlıdır.

## Bağlantılar
- **Kullandıkları:** `netkind.h` (ve onun içinden `diag.h` türleri).
- **Kullananlar:** CI test işleri. Ayrıca `netkind.c`, `report_test` ve `netgate_test` ile `probe_loop_test` bağlantılarında da derlenir.

## Dikkat
Satır sayısı çok olduğu için tablo yeni bir ağ türü eklendiğinde birlikte güncellenmelidir. Bu sayfa dosyanın tablosunun her satırı okunarak yazılmadı; başlık, makrolar ve işlev listesi okundu.
