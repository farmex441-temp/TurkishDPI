# `tests/pieces_test.c`

**Özet:** Her boyuttaki yükü sınırlı parçalara kesen `tcpdpi` işlevlerini ve adı ilk segmentte olmayan ClientHello için kesim seçimini, 2.0.2 öncesi referans üreticilerle bayt bayt karşılaştırarak sınayan birim testi.

- **Katman:** birim testi (motor çekirdeği)
- **Saf mı:** evet (WinDivert yok; saf bayt tamponları)
- **Başlık/eş dosya:** `src/engine/core/tcpdpi.c`, `proto.c`

## Ne yapar
Sınanan işlevler: `tcpdpi_plan_split`, `tcpdpi_plan_fakedsplit`, `tcpdpi_build_piece4/6`,
`tcpdpi_tlsrec_form`, `tcpdpi_choose_cuts`. Testte 2.0.2 öncesi `old_multisplit4` ve `old_fakedsplit4`
referans üreticileri (Shroudly, MIT) tutulur; sığan yükler için çıktının bayt bayt aynı olduğunu kanıtlar.
Yardımcılar: `mk_hdr4/6` (IPv4/IPv6 başlık), `sum16` toplamları, `rd16/rd32/wr16`.

## Test grupları
- `check_plan` + `test_sizes`: farklı boyutlarda parça planı değişmezleri.
- `test_identical`: sığan yükte eski ve yeni çıktı özdeş.
- `test_faked_large`: büyük yükte sahte (decoy) + gerçek parçalar.
- `test_truncated_hello`: kesik ClientHello.
- `test_tlsrec_large`: büyük yükte TLS kayıt bölme.
- `test_multiples`: parça boyutunun katları olan sınır durumları.
- `test_bad_csum`: bozuk sağlama toplamı.

## Derleme ve çalıştırma
- Otomatik listede: `pieces_test`; kaynaklar `tests/pieces_test.c src/engine/core/tcpdpi.c src/engine/core/proto.c`, `-Isrc/engine/core`.
- Başlık yorumunda gcc ve MSVC komutu vardır. Argüman yok; hatada `FAIL dosya:satır` ve çıkış kodu sıfırdan farklı.

## Bağlantılar
- **Kullandıkları:** `tcpdpi.h`, `proto.h`.
- **Kullananlar:** CI test işleri. Motor değişikliklerinde ASan/UBSan altında da çalıştırılır (proje kılavuzu).

## Dikkat
Referans üreticiler üretim koduna ait değildir; yalnızca karşılaştırma içindir.
