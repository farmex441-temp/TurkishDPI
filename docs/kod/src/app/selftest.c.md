# `src/app/selftest.c`

**Özet:** `--selftest` bitiş adımı: ilk taramadan sonra hedefleri, ödeme geçişini ve motorun eklediği gecikmeyi denetler, `SELFTEST` satırlarını günlüğe yazıp çıkar.

- **Katman:** uygulama
- **Saf mı:** hayır (kilit, günlük, sondalar, motor durdurma)
- **Başlık/eş dosya:** bildirimleri `app_int.h` içinde (`g_selftest`, `selftest_finish`); kendi `.h` dosyası yok

## Ne yapar
- `g_selftest` bayrağını tanımlar (`--selftest`: tara, doğrula, günlüğe yaz, çık).
- `selftest_finish` (denetleyici ilk taramayı bitirince `app.c` çağırır):
  1. 1,5 sn bekler, `targets_score` ile yerleşik hedefleri ölçer; `targets_last_raw` ile gerçekten kaç sayılan hedefin açıldığını (`raw`, `counting`, `all`) alır. Ulaşılamaz sayılan bir hedef PASS yapmaz ve açılmış bir ulaşılamaz hedef sayılan birinin başarısızlığının yerini tutmaz.
  2. `g_ui.st_excluded` sayacını okur, DNS önbelleğini boşaltır, üç ödeme sitesini (`www.paypal.com`, `www.garantibbva.com.tr`, `www.iyzico.com`) 8 sn'lik bir turda dener, 3,5 sn motorun sayaç bildirmesini bekler, sayacı yeniden okur.
  3. `SELFTEST state=... targets=raw/counting ...`, `SELFTEST payment ...`, `SELFTEST stats ...` satırlarını yazar.
  4. Kontrol sitelerinde motorlu ve motorsuz (motor durdurulur, 500 ms) üçer tur en iyi ortalama TCP+TLS kurulum süresini ölçer ve `SELFTEST latency ...` satırını yazar.
  5. `PASS` için: durum `ST_ACTIVE` ya da `ST_STANDBY`, en az bir sayılan hedef, hepsi açık (`raw >= counting`), üç ödeme sitesi açık ve `excluded` sayacı artmış; aksi halde `CHECK`. Sonra `app_exit()`.

## Bağlantılar
- **Kullandıkları:** `app_int.h` ve onun getirdikleri (`g_ui`, `g_lock`, `log_line`, `engine_stop`, `engine_alive`, `targets_score`, `targets_last_raw`, `g_control`), `probe.h` işlevleri.
- **Kullananlar:** `src/app/app.c`.
- **Testleri:** birim testi yok; yönetici hakkıyla gerçek çalıştırma: `TurkishDPI.exe --selftest` ve `tools/uia_e2e.ps1`.

## Dikkat
- Sekiz saniyelik ödeme ve beklemeler yüzünden `--selftest` kısa değildir (en az birkaç saniye + üç gecikme turu).
- Başka bir örnek çalışıyorsa `--selftest` 3 koduyla çıkar; bu karar `app.c`'dedir (`g_selftest` iken 3 döner), bu dosyada değildir.
