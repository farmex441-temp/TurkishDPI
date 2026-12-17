# `tests/doh_probe.c`

**Özet:** Uygulamadaki M1'in (şifreli DNS / DoH) isteklerini gerçek iki uç noktaya ve bir loopback sahtesine karşı tek tek çalıştırıp sonuçları yazdıran, elle çalıştırılan denetim aracı.

- **Katman:** elle çalıştırılan araç
- **Saf mı:** hayır (WinHTTP, Winsock, ağ trafiği)
- **Başlık/eş dosya:** yok (`dohreq.h`, `probe.h`, `sysdll.h` kullanılır)

## Ne yapar
- `docs/design/D1-SIFRELI-DNS.md` 4.7 için yazılmış; yönetici yetkisi gerekmez, hiçbir şey yazmaz veya kurmaz. Windows 7 / 8.1 kullanan bir arkadaşa çalıştırtılmak üzere düşünülmüştür.
- Uygulamanın M1'i ile aynı istekleri aynı işlevlerle (`src/app/dohreq.c`, `src/app/dohm.c`) birer birer yollar ve her işletici için şunları yazar: TLS kurulum süresi, WinHTTP'nin zinciri kabul edip etmediği, sertifikanın `SENDING_REQUEST` aşamasında okunup okunmadığı, DoH adının eşleşip eşleşmediği ve sonuç.
- Sonra loopback sahtesini çalıştırır: `127.0.0.1` üzerinde düz HTTP; bir kez ad denetimi olmadan (sunucu isteği alır), bir kez ad denetimiyle (sertifika yok, geri çağrı isteği kapatır; sunucu 0 bayt almalıdır).
- Yalnızca `1.1.1.1` ve `8.8.8.8` (443) ile "discord.com" için temas eder, M1'deki gibi.

## Önemli işlevler ve veriler
- `print_windows()`: `RtlGetVersion` ile Windows sürümünü ve x64/x86 derlemesini yazar.
- `print_result()`: bir `dohreq_result_t` sonucunu etiketle birlikte döker; "zincir kabul" değerini `reached_send` ve `DOHM_TRUST` / `DOHM_DATE` nedenlerinden çıkarır.
- `fake_t` ve `fake_run()`: loopback sahte sunucusu; kabul edilen bağlantıları ve aldığı her baytı sayar.
- `main()`: bağımsız değişkenleri ayrıştırır.

## Özel bağımsız değişkenler
- (yok): iki gerçek uç nokta, ardından sahte.
- `--fake`: yalnızca loopback sahtesi (makineden dışarı trafik çıkmaz).
- `--wrong`: ayrıca her gerçek uç noktayı DİĞER işleticinin adıyla dener; sonuç `name` (iptal) olmalıdır.
- Başka bir bağımsız değişken kullanım satırı yazıp 2 döndürür.

## Derleme ve çalıştırma
Otomatik listede (`.github/scripts/build-tests.sh`) YOKTUR; başlık yorumundaki komutla elle derlenir:
`x86_64-w64-mingw32-gcc -O2 -Isrc/app -Isrc/engine tests/doh_probe.c src/app/dohreq.c src/app/dohm.c src/app/probe.c src/app/dnswire.c src/app/sysdll.c src/app/diag.c src/app/netkind.c -lws2_32 -ladvapi32 -o doh_probe.exe`

## Bağlantılar
- **Kullandıkları:** `src/app/dohreq.c`, `src/app/dohm.c`, `src/app/probe.c`, `src/app/dnswire.c`, `src/app/sysdll.c`, `src/app/diag.c`, `src/app/netkind.c`.
- **Kullananlar:** hiçbir dosya; elle çalıştırılır.
- **Yakın test:** `tests/dohreq_test.c` aynı kodu otomatik, ağsız sınar.

## Dikkat
Gerçek ağ trafiği üretir (iki DoH uç noktası); `--fake` dışında ağa çıkış gerekir. Sonuçlar ağa ve işletim sistemine bağlıdır, geçti/kaldı kararı vermez, çıktıyı insan okur.
