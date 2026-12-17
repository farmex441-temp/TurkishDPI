# `tests/engproc_test.c`

**Özet:** `src/app/engine_proc.c` içindeki motor süreci denetimini (başlatma, durdurma, iş nesnesi, tutamaç listesi, imaj denetimi, iptal, düzgün durdurma) gerçek süreçlerle sınayan test.

- **Katman:** birim testi (süreç düzeyinde)
- **Saf mı:** hayır (Win32 süreç/iş nesnesi); yükseltme, sürücü ve ağ gerekmez
- **Başlık/eş dosya:** test, kodu `#include "../src/app/engine_proc.c"` ile doğrudan içine alır

## Ne yapar
Motor çocuğu testin kendi exe'sidir: `<exe> --engine --stop-on-stdin-eof ARGS` ile başlatılınca `ENGPROC_MODE` ortam değişkenine göre motoru taklit eder. Kipler: `ok` (onay satırları, stdin EOF'unda `Engine stopping: stdin closed`, son `STATS`, `Engine stopped`, çıkış 0), `noeof`, `hang`, `fail` (`Error opening filter: 2`, çıkış 1), `slowstart` (500 ms gecikme), `crash` (çıkış 0xC0000005), `note` (`--stop-on-stdin-eof ignored` notu), `liar` (onaylar sonra stdin'i yok sayar).
Windows 7 / dış iş nesnesi yolları ve başlatma yedekleri, Win32 çağrılarına takılan kancalarla (`t_no_job_list`, `t_assign_fail_count`, `t_fake_in_job`, `t_bad_image`, `t_no_breakaway`, `t_final_fail`, ...) zorlanır. Her çocuk `ENGPROC_MARKER` dosyasına "<pid> <kip>" yazar (hiç devam ettirilmemesi gereken çocuk yakalanır); `ENGPROC_PROBE`, ebeveynin miras alınabilir olayını adlandırır: sinyal verebilen çocuk olmaması gereken tutamacı miras almıştır.

## Vaka grupları (main sırasıyla)
`case_basic`, `case_born_in_job`, `case_block_ips`, `case_legacy`, `case_assign_fails`, `case_win7`, `case_unconfirmed_inside`, `case_paths`, `case_bad_image`, `case_engine_error`, `case_crash`, `case_noeof`, `case_cancel`, altı kez `case_app_killed` (uygulama başlatma sırasında / çalışırken öldürülür; iş nesnesi içinde ve dışında; `liar` kipi) ve son olarak `case_cycles` (başlat/durdur döngüsü).

## Derleme ve çalıştırma
Otomatik listede VAR: `tests/engproc_test.c src/app/statsline.c`, `-Isrc/app -Isrc/engine`, `-ladvapi32`. İş akışındaki yorum, bu testin `probe_loop_test` ve `pfcopy_test` gibi Windows işinde de çalıştığını gösterir.
- `engproc_test`: tüm vakalar, 200 döngü.
- `engproc_test --cycles N`: N döngü (elle çalıştırma için örn. 1000; CI kısa varsayılanı çalıştırır).
- `engproc_test --sub MODE [outside]`: (iç kullanım) bir motoru başlatıp uyuyan "uygulama"; ebeveyn tarafından öldürülür; testin kill-on-close iş nesnesinde çalışır.
- `engproc_test --engine ...`: çocuk rolü.
Çalışma klasörü: geçerli klasör altında `engproc_test.dir` (sonunda silinir).

## Bağlantılar
- **Kullandıkları:** `src/app/engine_proc.c` (içe alınır), `src/app/statsline.c`, `src/engine/engine.h` sözleşmesi.
- **Kullananlar:** yok.

## Dikkat
Sayfa dosyanın tamamı okunarak yazılmadı; başlık yorumu, kancalar, `main` ve vaka listesi okundu.
