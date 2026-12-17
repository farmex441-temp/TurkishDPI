# `tests/dohcert_vectors.h`

**Özet:** `tests/m1_test.c` içindeki sertifika adı denetimi (`dohm_cert_name_ok`) için sabit, atılabilir DER sertifikalarını bayt dizisi olarak tutan test başlığı.

- **Katman:** birim testi (veri başlığı)
- **Saf mı:** evet (yalnızca sabit diziler; kod yok)
- **Başlık/eş dosya:** `m1_test.c` tarafından `#include` edilir

## Ne yapar
Kendinden imzalı, tek seferlik P-256 anahtarlarıyla OpenSSL 3.5 kullanılarak bir kez üretilmiş sertifikaları içerir (anahtarlar saklanmamıştır). Yalnızca isimler önemlidir: işlev adı karara bağlar, güveni veya tarihleri değil.

## Önemli işlevler ve veriler
Her biri `static const unsigned char CERT_*[N]` dizisidir:
- `CERT_GOOGLE`: CN `dns.google`, SAN `dns.google`, `dns.google.com`, `*.dns.google.com`, `8888.google`, IP 8.8.8.8 / 8.8.4.4.
- `CERT_CLOUDFLARE`: CN `cloudflare-dns.com`, SAN `cloudflare-dns.com`, `*.cloudflare-dns.com`, `one.one.one.one`, IP 1.1.1.1 / 1.0.0.1.
- `CERT_OTHER`: CN `dns.google` ama SAN yalnızca `example.com`, `www.example.com` (CN'ye geri düşüş yok).
- `CERT_IPONLY`: SAN yalnızca IP 8.8.8.8.
- `CERT_NOSAN`, `CERT_NOSANOTHER`: SAN yok (CN `dns.google` / `example.com`).
- `CERT_WILD`: kuraldışı joker adlar (`*.google`, `*.dns.google`, `d*.google`, `*.*.google`).
- `CERT_WILDOK`: `*.cloudflare-dns.com`.
- `CERT_NUL`: SAN içinde gömülü NUL (`dns.google\0example`; bir bayt sonradan yamalandığı için imza tutmaz, önemsizdir).
- `CERT_UPPER`: SAN `DNS.Google` (büyük/küçük harf).
- `CERT_EXPIRED`: 2019-2020 geçerli; tarihin karara karışmadığını gösterir.

## Bağlantılar
- **Kullandıkları:** yok.
- **Kullananlar:** `tests/m1_test.c`.
- **Testleri:** `m1_test` otomatik listede (`.github/scripts/build-tests.sh`); bu başlık tek başına derlenmez.

## Dikkat
Sertifikaları yeniden üretmek dizi uzunluklarını ve `m1_test.c` beklentilerini değiştirir. Başlık yorumundaki üretim komutu tam değil, özet olarak verilmiştir.
