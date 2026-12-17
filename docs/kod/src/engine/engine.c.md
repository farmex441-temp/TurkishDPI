# `src/engine/engine.c`

**Özet:** Paket motorunun ana dosyası: `TurkishDPI.exe --engine ...` çalışınca WinDivert'i açar, paket döngüsünü yürütür, kararları (`decide.c`) uygular ve uygulamaya durum satırları yazar.

- **Katman:** motor
- **Saf mı:** hayır (Win32, WinDivert, stdout borusu)
- **Başlık/eş dosya:** `engine.h`

## Ne yapar
- `engine_main()` komut satırını `engine_args_parse()` ile çözer, DNS ve ödeme-dışlama listelerini hazırlar (`dns_set_hybrid`, `dns_add_block_ip`, `exclude_load_builtin` / `exclude_skip_builtin`, `exclude_load_list`, `dns_set_clean`), karar bağlamını kurar (`engine_args_decide`, `dctx.name_listed = exclude_check_hostname`, `dctx.ip_learned = exclude_check_ip`, `decide_reset`).
- Filtre metnini `policy_build_filter()` ile üretir (sığmazsa `Error opening filter: ERROR_BUFFER_OVERFLOW`), `WinDivertOpen` ile açar, `Filter activated` yazar.
- `run_loop()` her paketi `decide_packet_ck()` ile sınıflandırır ve sonucu uygular: `DECIDE_DROP` (düşür), `DECIDE_DNS_OUT` / `DECIDE_DNS_IN` (DNS yönlendirme ve melez yarış), `DECIDE_REWRITE` (çevrilmiş paket, sağlama toplamı yeniden hesaplanır), `DECIDE_SEND` (`dout` içindeki üretilmiş parçaları gönder; `replaced` değilse özgün paketi de geçir), diğerlerinde paketi aynen geçirir.
- Sayaçları (`stats`) ve notları tutar; döngü bitince bekleyen DNS cevaplarını bırakır, notları boşaltır, son `STATS` satırını yazar.

## Önemli işlevler ve veriler
- `engine_main()`: giriş noktası; çıkış kodları: 0 normal, 1 hata/filtre açılamadı/kuyruk boşalmadı, 2 geçersiz seçenek (`--exclude` dosyası okunamazsa da 2). `--check-args` ise yalnızca `check_filter()` çalışır, sürücü hiç açılmaz.
- `check_filter()`: filtreyi WinDivert.dll'in derleyicisiyle (`WinDivertHelperCompileFilter`) derler, `filtercase.c`'nin yapay paketlerini `WinDivertHelperEvalFilter` ile sınar. Çıkış: 0 geçerli, 3 filtre reddedildi, 4 DLL kullanılamıyor, 5 yanlış yönlendirilen paket sınıfı (filtre uzunluğu aşımı için 1 `engine_main` içinde).
- `run_loop()`: tek iş parçacıklı döngü; `WinDivertRecv` hatası `ERROR_NO_DATA` ise (kapatıldı) 0 döner, 100 ardışık hata olunca 1 döner.
- `dns_outbound()` / `dns_inbound()`: sorgu istemcinin sorduğu çözümleyiciden temiz çözümleyiciye çevrilir; melez modda cevap "sorulan çözümleyiciden gelmiş gibi" yeniden yazılır; yalnızca güvenilen ve sahte görünmeyen cevaplardan `exclude_learn_dns()` öğrenir.
- `hold_releaser` iş parçacığı ve `hold_send_due` / `hold_release_all`: melez yarışta tutulan (temiz) NXDOMAIN cevaplarını süresi dolunca ya da çıkışta bırakır; hepsi `dns_cs` kritik bölümü altında.
- `note()` / `note_flush()` / `note_writer`: döngünün stdout'a asla doğrudan yazmaması için 16 satırlık kuyruk (`NOTE_LINES`, `NOTE_LEN` 160); kuyruk dolarsa satır düşer ve sayılır (`Engine note: N note lines dropped (output stalled)`).
- `stats_print()`: 12 sayaçlı `STATS packets= https= http= excluded= dns= maxpay= in= dropped= lenmis= held= heldsent= xfull=` satırı (işaretsiz 32 bit, `%lu`); `stats_reporter` her 2 sn'de bir, yalnızca değişmişse yazar; `engine_report_stats` yalnızca `--engine` kolunda 1 yapılır (`src/app/app.c`).
- `stdin_watch` / `start_stdin_watch()`: `--stop-on-stdin-eof` ile stdin borusu kapanınca `Engine stopping: stdin closed`, `WinDivertShutdown(RECV)`, kuyruğu boşaltma (en çok 5 sn, olmazsa `ExitProcess(1)`). `Engine: stdin watch active` satırı `Filter activated` satırından önce yazılır.
- `note_large`, `note_lenmis`, `note_rst`: `Large first segment`, `Length field differs`, `Reset distance` günlük satırları (sınırlı sayıda).

## Bağlantılar
- **Kullandıkları:** `engine_args.c`, `policy.c`, `decide.c`, `desync.c`, `dns.c`, `exclude.c`, `filtercase.c`, `core/proto.h`, `windivert_dyn.c` (WinDivert çağrıları), `version.h`.
- **Kullananlar:** `src/app/app.c` (`--engine` kolu `engine_main` çağırır, `engine_report_stats = 1` yapar); çıktıyı uygulamada `src/app/engine_proc.c` / `statsline.c` okur.
- **Testleri:** doğrudan birim testi yok (WinDivert gerekir). Kararlar `tests/decide_test.c`, `tests/desync_test.c`, filtre ve ön ayarlar `tests/presets_test.c`, `tests/policy_test.c` ile; `--check-args` CI duman (smoke) adımında koşar.

## Dikkat
- Döngü tek iş parçacıklıdır (`dout` ve `pkt` statiktir). `dns.c`'ye yalnızca `dns_cs` altında girilir.
- Çıktı satırlarının önekleri (`TurkishDPI engine`, `Filter activated`, `Error opening filter:`, `STATS `) uygulamanın protokolüdür; not satırları bu öneklerle başlamaz.
- Engine, TerminateProcess ile öldürülürse tutulan NXDOMAIN cevapları kaybolur (kodda belirtilmiş; istemciler yeniden sorar).
- Dosya başlığında Shroudly (MIT) lisans notu bulunur; paket arka ucu onun `raw_windows.c` dosyasından uyarlanmıştır.
