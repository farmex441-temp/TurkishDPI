# `src/engine/exclude.c`

**Özet:** Ödeme/banka "dokunma" listesi: yerleşik alan adları, kullanıcı dosyaları ve DNS cevaplarından öğrenilen (süreli) adresler.

- **Katman:** motor
- **Saf mı:** kısmen (mantık saf ama `windows.h` ve `GetTickCount64` kullanır; saat test için değiştirilebilir)
- **Başlık/eş dosya:** `exclude.h`

## Ne yapar
- Alan adlarını 1024 yuvalı açık adresli bir kümede tutar (`excluded[]`, FNV benzeri `name_hash`); en çok `EXCL_SLOTS / 2` = 512 ad.
- `BUILTIN_EXCLUDES`: Türk bankaları, Türk ödeme/e-para kuruluşları, küresel ödeme ve 3-D Secure, büyük kripto borsaları (kabaca 140 ad).
- Yerleşik adlara yer ayrılır: `exclude_load_builtin()` çağrılana kadar kullanıcı adları `BUILTIN_COUNT` kadar yer bırakılarak sınırlanır; ödeme koruması kapalıysa `exclude_skip_builtin()` bu ayırmayı kaldırır. `_Static_assert` yerleşik listenin sığdığını denetler.
- `exclude_load_list(dosya)`: ikili kipte okur; satır sonu LF/CR/CRLF, `#` sonrası yorum, UTF-8 BOM yok sayılır, 1023 bayttan uzun ya da NUL içeren satır tümüyle atlanır. Eklenen ad sayısını döner, okuma hatasında -1.
- Eşleşme alt alan adlarını da kapsar (`exclude_check_hostname`: adı, HTTP Host için `:port` kısmı atılarak normalleştirir, sonra her üst etiketi sorgular).
- `exclude_learn_dns()`: tek soruluk, başarılı (rcode 0) bir DNS cevabında soru adı listedeyse A/AAAA kayıtlarının adreslerini 2 saat (`EXCL_TTL_MS`) süreyle öğrenir; bir cevaptan en çok 16 adres (`EXCL_MAX_PER_ANSWER`); IPv4 için 512, IPv6 için 256 yuva; dolunca en erken sona erecek kayıt değiştirilir.
- `exclude_check_ip()`: adres öğrenilmiş ve süresi dolmamışsa 1.

## Önemli işlevler ve veriler
- `exclude_add`, `exclude_load_builtin`, `exclude_skip_builtin`, `exclude_load_list`, `exclude_enabled` (liste boş değilse 1), `exclude_check_hostname`, `exclude_learn_dns`, `exclude_check_ip`.
- Test kancaları: `exclude_set_clock_for_test`, `exclude_reset_for_test`.
- `skip_name`: DNS adını (sıkıştırma işaretçisi dahil) atlar; taşmada -1.

## Bağlantılar
- **Kullandıkları:** `windows.h`, standart C.
- **Kullananlar:** `engine.c` (liste yükleme, `exclude_learn_dns`), `decide.c` işlev işaretçisi olarak (`name_listed = exclude_check_hostname`, `ip_learned = exclude_check_ip`); karar önceliğini `policy.c` `policy_excluded` verir.
- **Testleri:** `tests/exclude_test.c` (build-tests.sh listesinde, MSVC ASan ile de koşar); fuzz: `tests/fuzz/fuzz_exclude.c`.

## Dikkat
- Adres öğrenme yalnızca DNS cevabı güvenilirse çağrılmalıdır (`engine.c` bunu denetler: sahte görünen cevap öğretmez).
- IPv4 adresi `unsigned long` içinde 4 bayt olarak saklanır; bu Windows (LLP64) varsayımıdır.
- Yeni ad ekleme `exclude_add` ile `builtin = 0` olarak yapılır; dolu kümede ekleme sessizce 0 döner.
