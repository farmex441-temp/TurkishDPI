# `src/engine/engine.h`

**Özet:** Motorun dışa açılan tek yüzü: `engine_main()` ve `engine_report_stats`; başlık yorumu uygulama ile motor arasındaki stdout/stdin sözleşmesini anlatır.

- **Katman:** motor
- **Saf mı:** hayır (yalnızca bildirimler; uygulaması `engine.c`)
- **Başlık/eş dosya:** `engine.c`

## Ne yapar
- `int engine_main(int argc, char *argv[])`: motoru kendi komut satırıyla çalıştırır (`argv[0]` yok sayılır), süreç çıkış kodunu döner.
- `extern int engine_report_stats`: 1 ise `STATS ...` satırları yazılır (`--engine` kolunda uygulama 1 yapar).
- Başlık yorumu şunları belgeler: motorun yazdığı satırlar (`Filter activated`, `Error opening filter: <kod>`, `STATS`, `Large first segment`, `Length field differs`, `Translation table full`, `Reset distance`, `Engine note`, `Engine stopping`, `Engine stopped`); sayaçların işaretsiz 32 bit olduğu; döngünün stdout'a yazmayıp 16 satırlık kuyruğu bir yazıcı iş parçacığıyla bastığı; `--check-args` çıkış kodları (0 geçerli, 1 filtre fazla uzun, 2 kötü seçenek, 3 filtre reddedildi, 4 WinDivert.dll kullanılamıyor, 5 yanlış yönlendirilen paket sınıfı).
- Zarif durdurma (`--stop-on-stdin-eof`) sözleşmesi: uygulama anonim bir boru açar, yalnızca okuma ucunu miras bırakır, yazma ucunu tutar; durdurmak için yazma ucunu kapatıp işlemi bekler (uygulama 1 sn, `ENGINE_STOP_GRACE_MS`, `src/app/engine_proc.c`), olmazsa `TerminateProcess`.

## Bağlantılar
- **Kullandıkları:** yok.
- **Kullananlar:** `engine.c`, `src/app/app.c`.
- **Testleri:** birim testi yok; sözleşmenin uygulama tarafı `tests/engproc_test.c` ve `tests/statsline_test.c` ile sınanır (içerikleri bu sayfada doğrulanmadı).

## Dikkat
Başlıktaki sözleşme (satır önekleri, çıkış kodları) değişirse `src/app/engine_proc.c` ve `statsline.c` de güncellenmelidir; okuyucular bilmedikleri `STATS` alanlarını yok saymalıdır.
