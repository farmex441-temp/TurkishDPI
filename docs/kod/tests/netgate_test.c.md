# `tests/netgate_test.c`

**Özet:** `src/app/netgate.c` içindeki "yönetilen ağ kapısı" durum makinesini adlandırılmış senaryolarla sınayan birim testi.

- **Katman:** birim testi
- **Saf mı:** evet (Win32 yok, yönetici hakkı gerekmez)
- **Başlık/eş dosya:** `src/app/netgate.h`, `src/app/netgate.c`

## Ne yapar
Ağ türü kararının (`NET_MANAGED_INTERCEPT`, `NET_OPEN`, `NET_CAPTIVE` ...) uygulamayı
nasıl durdurup serbest bıraktığını sınar. Her senaryo `netgate_reset` + `netgate_net`
ile taze bir `netgate_t` kurar (`fresh`), sonra `netgate_result`, `netgate_allowed`,
`netgate_managed`, `netgate_recheck_ms` çağrılarının sonuçlarını `CHECK` ile doğrular.

## Durum grupları (`main` sırasıyla)
- `school_intercept`: okul ağı; iki uyumlu koşu gerekir (ilk koşu `NG_ACT_CONFIRM`, ikincisi `NG_ACT_ENTER`), yönetilen durumda hiçbir şey serbest değil, 30 dk yeniden kontrol; yalnızca `NET_OPEN` ve iki kontrol sitesi açıkken çıkış (`NG_ACT_LEAVE`).
- `home_odd_once`: ev hattında tek seferlik tuhaf karar durumu değiştirmez.
- `proxy_state`: vekil durumunun daha hızlı yeniden kontrolü ve erken çıkışı.
- `notes`: captive portal / saat notları.
- `override_and_netchange`: kullanıcının üstüne yazması ve ağ değişimi.
- `scrub`: omuz üstü yükseltme için vekil temizliği.
- `confirmation_gap`: onay aralığı (S5: ağ başına 10 dk'da bir motor durdurma); `first` ve `confirm` yardımcıları `app.c` içindeki `netkind_run` kaydını taklit eder.
- `codes`, `m1_gate`, `m1_parental_vendor`, `issuer_groups`: kod metinleri; M1 kapısı ve ebeveyn denetimi (`m1_parental`, yalnızca `NET_INTERCEPT_LOCAL_AV` ve satıcı varken); `netgate_issuer_groups` yayıncı gruplaması.

## Derleme ve çalıştırma
- Otomatik listede: `.github/scripts/build-tests.sh` içinde `netgate_test`, kaynaklar `tests/netgate_test.c src/app/netgate.c src/app/netkind.c`, bayrak `-Isrc/app`.
- Başlık yorumundaki MSVC satırı aynı kaynakları verir. Özel argüman yok; sonunda `N checks, M failures` yazar, hata varsa çıkış kodu 1.

## Bağlantılar
- **Kullandıkları:** `netgate.c`, `netkind.c` (tür sabitleri).
- **Kullananlar:** CI'daki tüm test işleri (`build-tests.sh` aracılığıyla).

## Dikkat
`CHECK` yalnızca ilk 40 başarısızlığı ayrıntılı yazar.
