# `src/app/log.c`

**Özet:** Uygulamanın günlük dosyasını (`TurkishDPI.log`, veri klasöründe) yazar: zaman damgalı satırlar, 1 MB'ta `.old` dosyasına döndürme.

- **Katman:** uygulama
- **Saf mı:** hayır (Win32 dosya G/Ç, `g_log` yolu)
- **Başlık/eş dosya:** bildirimler `app_int.h`

## Ne yapar
- `log_write(data, len)`: `g_log_lock` altında dosyayı `FILE_APPEND_DATA` ile açar, yazar, kapatır; boyut `LOG_MAX_BYTES` (1 MiB) üstündeyse dosyayı `.old` adına taşır (`MoveFileExW`, var olanı değiştirir). Böylece aylarca açık kalan bir örnek günlüğü sınırsız büyütmez.
- `log_line(fmt, ...)`: `YYYY-MM-DD hh:mm:ss [app] ` önekiyle en çok 1024 baytlık satır kurar, `\r\n` ekler, `log_write` çağırır. Motor satırları da `log_write` ile (öneksiz) buraya düşer.
- `log_rotate()`: başlangıçta boyut 1 MB'ı aşıyorsa aynı döndürmeyi yapar (`app.c` çağırır).

## Bağlantılar
- **Kullandıkları:** `app_int.h` (`g_log`).
- **Kullananlar:** tüm uygulama modülleri (`log_line`); `engine_proc.c` (`log_write`); `app.c` (`log_rotate`; `g_log_lock`'ı başlatır).
- **Testleri:** birim testi yok.

## Dikkat
- `g_log_lock`, arayüzün `g_lock`'ından ayrıdır: dosya G/Ç'si pencere çizimini bloke etmesin.
- Satır ~1000 karakterden uzunsa kırpılır (tampon `vsnprintf` ile sınırlıdır).
- `g_log_lock` bu dosyada tanımlanır ama `InitializeCriticalSection` çağrısı `app.c`'dedir; ondan önce `log_write` çağrılmamalıdır.
