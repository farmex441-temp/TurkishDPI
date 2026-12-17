# `tests/fuzz/README.md`

**Özet:** Fuzz harness'larının (düşman bayt işleyen ayrıştırıcıların) amacını, hedef tablosunu, nasıl çalıştırıldığını ve CI'deki yerini anlatan klasör kılavuzu.

- **Katman:** fuzz (belge)
- **Saf mı:** yok (Markdown)

## İçerik
- Hedef tablosu: her `fuzz_*` harness'ı hangi kodu çağırır ve hangi değişmezleri `FUZZ_CHECK` ile doğrular (`proto`, `udpdpi`, `desync`, `rawscope`, `updpkg`, `diag`, `dns`, `exclude`, `exclude_list`, `xlate`, `dnswire`).
- `targets.txt` tek listedir (kaynaklar, bayraklar, nerede koşacağı, `-max_len`, zaman payı, sözlük). `dns.c` ve `exclude.c` Windows başlıklarını içerdiğinden MSVC ile Windows'ta fuzz'lanır; diğerleri Ubuntu'da clang ile.
- Çalıştırma: tohum derlemi `python3 tests/fuzz/make_corpus.py build/corpus`; Linux `run-linux.sh`, libFuzzer'sız `run-replay.sh`; Windows `run-windows.ps1 -Mode fuzz|replay`; libFuzzer'sız yeniden üretim için `replay.c` ile elle derleme örneği.
- Notlar: `fuzz_dns` MODEL girdisinden önce `dns_reset_for_test` çağırır; `fuzz_exclude_list` çalışma klasörüne geçici dosya yazar; yeni hedef eklemek için `fuzz_x.c`, `targets.txt` satırı ve `make_corpus.py` tohumları.
- CI: `.github/workflows/fuzz.yml`.

## Dikkat
- Giriş cümlesi "Eleven targets (ten harnesses)" der: `targets.txt` 11 satırdır, `fuzz_exclude` ve `fuzz_exclude_list` aynı kaynaktır, yani 10 harness dosyası vardır (`fuzz_common.h` hariç).
- README'nin CI paragrafı `fuzz-linux` için "8 targets" der; `targets.txt`'te `linux` olarak işaretli satırlar `proto, udpdpi, desync, rawscope, updpkg, diag, xlate, dnswire`: 8, tutarlı. `windows` için üç satır (`dns, exclude, exclude_list`) var.
- Bu sayfa yalnız README'nin ne dediğini özetler; sayısal iddialar `targets.txt` ile karşılaştırıldı.
