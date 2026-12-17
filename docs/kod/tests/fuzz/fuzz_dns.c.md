# `tests/fuzz/fuzz_dns.c`

**Özet:** `src/engine/dns.c` için fuzz harness'ı: DNS mesaj denetimleri ve hibrit yarış; ham bayt kipi ile, `dns.h`'deki "Holding" kurallarından yazılmış bağımsız bir modele karşı kip.

- **Katman:** fuzz
- **Saf mı:** hayır (`dns.c` winsock/`<windows.h>` içerir; Windows'ta gerçek başlıklarla derlenir)
- **Hedef:** `fuzz_dns` (`targets.txt`: `windows`, `-max_len 2048`, pay %100, sözlük `dns.dict`)

## İki kip (ilk baytın bit 7'si)
- **RAW** (`raw_input`): `[h0..h13] soru cevap...` (soru h13 bayt). h0 bitleri hibrit, IPv6, cevaba sorunun işlem kimliğini ver, sorulan çözücü temiz çözücü, engel sayfası adresi ekle; h1-h4 yerel adres, h5-h6 yerel port, h7-h10 çözücü adresi, h12 üç göndericinin cevap sırası. Tutma (holding) kapalı. Doğrulanan: sınır dışı okuma yok; hükümler `dns_answer_is_forged` / `dns_is_dns_packet` ile tutarlı (temiz çözücünün ilk cevabı REWRITE, sonrakiler DROP, sorulan çözücününki sahte değilse PASS, başkaları DROP/PASS_OTHER, izlenmeyen NOT_OURS). Bu kip modülün kendi "sahte" yüklemine karşı denetler, bağımsız gerçeğe karşı değil.
- **MODEL** (`model_input`): harness her mesajı kendisi kurar (`build_answer`: NXDOMAIN, NODATA, hata rcode'ları, genel/LAN/engel sayfası/bogon adresler) ve "sahte" olup olmadığını belgelenmiş kurallardan bilir. Girdi: h0 bit0 IPv6, bit1 tutma açık; ardından en çok 64 olay `[op | slot<<3][param]` (sorma, temiz çözücü cevabı, sorulan çözücü cevabı, saat ilerletme, üçüncü taraf cevabı). Her olaydan sonra vadesi gelenler motor gibi alınır (`dns_hold_take_due`). Model hükümleri ve hangi tutulmuş cevabın ne zaman çıktığını tahmin eder: ne zaman tutulmalı/tutulmamalı, tutma penceresi (srtt EWMA, Karn), sessizlik kuralı (3 ıskalama, yalnız NXDOMAIN sorusuna cevapla sıfırlanır, son ıskalamadan 30 sn sonra 250 ms yoklama), zorla ve zamanlı bırakma, vade sırası, her biri tam bir kez.

## Notlar
- `dns_reset_for_test` her MODEL girdisinden önce çağrılır; RAW girdileri tabloyu paylaşır (sahte saat girdi başına 100 sn ilerler). Önceki RAW girdilerine bağlı bir çökme tüm derlem klasörünü yeniden oynatarak üretilir.
- Dosya ~22 KB; bu sayfa başlık yorumu ve işlev adlarına dayanır, modelin her dalı okunmadı.

## Derleme ve çalıştırma
Kaynaklar `tests/fuzz/fuzz_dns.c src/engine/dns.c`, bayrak `-Isrc/engine`. CI'de yalnız `fuzz.yml` `fuzz-windows` işinde (MSVC libFuzzer + ASan; `run-windows.ps1 -Mode fuzz`, hedef başına 60 sn). Otomatik birim testi listesinde değil.

## Bağlantılar
- **Testleri:** birim testi `tests/dns_test.c`; tohumlar `make_corpus.py`.

## Dikkat
`dns_answer_is_forged` QR bitine bakmaz (soru "sahte değil"); bütün çağıranlar önce `dns_is_dns_packet` ile ayırır. Harness bunun etrafında yazılmıştır (README de belirtir).
