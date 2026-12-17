# `tests/fuzz/fuzz_xlate.c`

**Özet:** `core/tcpdpi.c` içindeki tlsrec sıra/onay numarası çevirisini (`tcpdpi_xlate_seq_hdr`, `tcpdpi_xlate_ack_hdr`) düşmanca TCP seçenek baytlarıyla çalıştıran ve sonucu bağımsız bir kâhinle karşılaştıran fuzz hedefi.

- **Katman:** fuzz
- **Saf mı:** evet
- **Başlık/eş dosya:** `fuzz_common.h`, `core/tcpdpi.h`

## Ne yapar
Girdi `[h0..h5] tcp-başlığı-ve-yük...` biçimindedir: `h0` büyüme (1..`TCPDPI_TLSREC_GROWTH`), `h1..h4` ekleme noktası (`ins`) için kayıklık, `h5` bit0 = giden, bit1 = sağlama toplamı baştan doğru mu. Harness 20 baytlık sahte bir IPv4 başlığının arkasına TCP kısmını koyar, veri ofsetini 20..60 bayta sıkıştırır ve çeviriyi çalıştırır.

Denetlenenler:
- IP başlığı, yük ve TCP başlık uzunluğu değişmez.
- **Giden:** yalnızca sıra numarası (ve sağlama) değişir; yeni değer `oracle_out` ile aynı, `tcpdpi_xlate_map_out` ile de aynı.
- **Gelen:** ACK yoksa hiçbir şey değişmez; varsa başlık, `oracle_hdr`'ın özgün baytlardan kurduğuyla (onay ve her SACK kenarı `oracle_in` ile çevrilmiş, yalnızca eklenmiş baytlardan oluşan bloklar atılmış, seçenek küçülüp NOP ile doldurulmuş) sağlama dışında eşit; seçenekler yürüyüşü sonrası hâlâ geçerli, seçenek türü değişmez, SACK uzunluğu büyümez.
- Sağlama baştan doğruysa sonra da tam yeniden hesapla (`tcp_csum`) eşit, baytların hizasından bağımsız.

Kâhin işlevleri `tcpdpi.h` şartnamesinden yazılmıştır, `tcpdpi.c`'den değil.

## Önemli işlevler ve veriler
- `LLVMFuzzerTestOneInput()`: kurulum ve denetimler.
- `oracle_out()`, `oracle_in()`, `oracle_hdr()`: beklenen çeviri.
- `tcp_csum()`: IPv4/TCP sahte başlıklı tam sağlama hesabı.

## Bağlantılar
- **Kullandıkları:** `src/engine/core/tcpdpi.c`.
- **Kullananlar:** `targets.txt` satırı `fuzz_xlate` (`linux`, `max_len` 400, pay 60); üç çalıştırma betiği.
- **Tohumlar:** `make_corpus.py` bölümü "fuzz_xlate" (SACK'li ve zaman damgalı başlıklar, ACK'siz, bozuk seçenek).
- **Testleri:** birim testi `tests/xlate_test.c` (`build-tests.sh` listesinde).

## Dikkat
Özel bir tuzak yok.
