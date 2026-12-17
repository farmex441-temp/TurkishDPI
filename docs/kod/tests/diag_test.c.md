# `tests/diag_test.c`

**Özet:** Site tanı sınıflandırıcısının (`src/app/diag.c`: `diag_classify`, `diag_https_class`, `diag_bypassable`) tablo tabanlı küçük birim testi.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok, yönetici hakkı gerekmez)
- **Başlık/eş dosya:** `src/app/diag.h`, `src/app/diag.c`

## Ne yapar
Üç yardımcı ile tek `main` içinde sıralı tablo çalıştırır; ayrı test işlevi yoktur.
- `expect` / `expect2`: `diag_facts_t` (sistem/temiz DNS sayıları, sahte sayısı, denenen/başarılı TCP, https sonucu, hata nedeni, sertifika bayrakları) kurup `diag_classify` sonucunu beklenen `diag_t` ile karşılaştırır.
- `cls`: bir WinHTTP hata kodu ve güvenli-hata bayrakları için `diag_https_class` sonucunu ve sertifika bayraklarını denetler.

## Vaka grupları
- 2.1 tablosu (hata nedeni bilinmeyen çağıranlar): `DIAG_OK`, `DIAG_NO_DNS`, `DIAG_IP_BLOCK`, `DIAG_DNS_POISON`, `DIAG_TLS_BLOCK`.
- 2.2 nedenli kararlar: sahte DNS + yanlış ada sertifika = `DIAG_DNS_POISON` (sertifikadan önce karar verilir); dürüst DNS + sertifika reddi = `DIAG_CERT`; TCP ölüyse sertifika yok sayılıp `DIAG_IP_BLOCK`; sıfırlama/zaman aşımı/kanal hataları `DIAG_TLS_BLOCK`'a düşer; `https_ok` eski nedeni yener.
- `diag_bypassable`: TLS_BLOCK, DNS_POISON, CERT aşılabilir; IP_BLOCK, NO_DNS, OK değil.
- WinHTTP eşlemesi: 12175 + bayrak kombinasyonları (kanal biti atılır, bilinmeyen bitler sıfırlama sayılır), 12037/12038/12045/12057/12169/12170/12179 sertifika, 12002 zaman aşımı, 12030/12157 sıfırlama, 12029 bağlantı, 12007 ad, 12152/12044/8 diğer; `cert_flags` isteğe bağlı (NULL).

## Bağlantılar
- **Kullandıkları:** `src/app/diag.c`.
- **Otomatik listede mi:** evet, `build-tests.sh` içinde `diag_test|tests/diag_test.c src/app/diag.c|-Isrc/app` (kütüphane alanı yok, varsayılan `-lws2_32`).

## Derleme ve çalıştırma
`bash .github/scripts/build-tests.sh gcc build/tests`. Argüman yok; sonunda `all passed` ya da `N failures`, hata varsa çıkış 1.

## Dikkat
Özel bir tuzak yok.
