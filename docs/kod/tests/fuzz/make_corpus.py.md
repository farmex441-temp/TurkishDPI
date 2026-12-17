# `tests/fuzz/make_corpus.py`

**Özet:** Fuzz harness'larının tohum (seed) derlemini tek seferde, deterministik olarak üreten Python betiği; depoya ikili tohum konmaz.

- **Katman:** fuzz (geliştirme/CI aracı)
- **Saf mı:** evet (yalnızca standart kitaplık; ağ ve dosya dışı yan etki yok)
- **Başlık/eş dosya:** `tests/dohcert_vectors.h` (okur)

## Ne yapar
`python3 tests/fuzz/make_corpus.py <çıktı-klasörü>` komutu `<çıktı>/<hedef>/seed-NNN.bin` dosyalarını yazar. Tohumlar birim testlerinin kullandığı biçimlerden kurulur (`desync_test.c` ClientHello/paket, `dns_test.c` DNS iletileri, `updpkg_test.c` PE ve zip) ki ilginç yollara hemen ulaşılsın. Rastgelelik sabit tohumlu (`random.Random(20261115)`), yani çıktı her seferinde aynı.

Hedefler: `fuzz_proto`, `fuzz_udpdpi`, `fuzz_desync` (IPv4/IPv6, 32 baytlık TCP başlığı, 64000 baytlık ClientHello, ön ayar kipleri), `fuzz_dns`, `fuzz_exclude` (aynı tohumlar `fuzz_exclude_list` için de yazılır), `fuzz_updpkg`, `fuzz_diag`, `fuzz_rawscope`, `fuzz_xlate`, `fuzz_dnswire`. `fuzz_dnswire` için `tests/dohcert_vectors.h` içindeki 11 gerçek sertifikayı okur; sayı 11 değilse hata mesajı basıp 1 ile çıkar.

## Önemli işlevler ve veriler
- `make_hello()`, `http_req()`: ClientHello ve HTTP isteği üretir.
- `ip4_tcp()`, `ip6_tcp()`: TCP paketi sarmalar.
- `dns_question()`, `dns_answer()`: DNS iletileri.
- `make_pe()`, `make_zip()`: güncelleme paketi tohumları.
- `dohcert_vectors()`: başlık dosyasındaki `CERT_*` dizilerini bayta çevirir.
- `write()`: bir hedefin tohumlarını yazar. `main()`: hepsini üretir, toplam dosya sayısını basar; argüman yoksa belge metnini basıp 2 döner.

## Bağlantılar
- **Kullandıkları:** `tests/dohcert_vectors.h`.
- **Kullananlar:** `run-linux.sh`, `run-replay.sh`, `run-windows.ps1` (çıktı sırasıyla `build/fuzz-linux/corpus`, `build/fuzz-replay/corpus`, `build/fuzz-win/corpus`).
- **Testleri:** ayrı testi yok; üretilen tohumlar replay ile geçmelidir.

## Dikkat
Tohum biçimleri harness'ların girdi başlıklarına bağlıdır (ör. `fuzz_updpkg` için `[mod][a][b]`); bir harness'ın başlık biçimi değişirse bu betiğin ilgili bölümü de güncellenmelidir.
