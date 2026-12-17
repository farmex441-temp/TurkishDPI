# `.github/workflows/build.yml`

**Özet:** Ana CI iş akışı: birim testleri, derleme (x64/x86), paketleme, smoke testi, tekrarlanabilirlik denetimi ve `v*` etiketlerinde taslak sürüm oluşturup doğrulayarak yayımlayan ve kanıt belgesi üreten release hattı.

- **Katman:** CI
- **Saf mı:** hayır
- **Başlık/eş dosya:** `Makefile`, `.github/scripts/build-tests.sh`, `.github/scripts/smoke.ps1`

## Tetikleyiciler
`push` (yalnızca `main` dalı ve `v*` etiketleri), `pull_request`, `workflow_dispatch`. Varsayılan izin `contents: read`; yalnızca `release` ve `attest` işleri daha fazlasını alır. Aynı dal/PR'de yeni push eskisini iptal eder; **etiket çalışması asla iptal edilmez** (etiketler yeniden itilmez).

## Sabitlenmiş girdiler
- WinDivert 2.2.2-A: `WINDIVERT_URL` ve `WINDIVERT_SHA256` (SHA-256 ile doğrulanmadan açılmaz; indirme birkaç kez denenir). Derleme bu arşivdeki DLL/sürücü hash'lerini exe'ye gömer (`REQUIRE_WINDIVERT_HASH=1`).
- Üçüncü taraf eylemler tam commit SHA'sı ile sabitlenmiştir (açıklamadaki etiket yalnızca insan içindir).
- `WARN_FLAGS` tek uyarı politikasıdır, `build-tests.sh` ile exe aynısını kullanır. `SYMTRIM_REQUIRE=1`: `tools/symtrim_check.py` silinecek sembol bulamazsa hata verir.

## İşler ve neyi kanıtladıkları
- `test` (windows-2025, yerel gcc): `build-tests.sh` tablosundaki her test derlenir ve çalıştırılır; ayrıca "WinDivert.dll pinning test" (herhangi bir zararsız DLL: kendi hash'iyle yüklenir, farklı hash'le 1006 ile reddedilir; sürücüye dokunulmaz).
- `test-asan-windows` (MSVC AddressSanitizer): `dns_test`, `exclude_test` ve `tools/msvc_check.ps1` ile yalnızca Windows'a ait `probe_loop_test`, `engproc_test`, `pfcopy_test`.
- `test-sanitizers` (Ubuntu): `tools/tokens_check.py` ve `tools/gen_ui_tokens.py --check` (tasarım jetonları ve üretilmiş başlık eşit mi), sonra `tools/docs_map_check.py` (her kaynak dosyasının `docs/kod/` sayfası var mı; eksikse iş kırmızı olur); ardından Windows başlığı içermeyen testler ASan/UBSan altında (`TEST_ONLY` listesi elle yazılıdır).
- `build` (`needs`: yukarıdaki üçü): etiket = `version.h` denetimi (`TURKISHDPI_VERSION_A` ve üç sayısal makro etiketle aynı olmalı; etiketin `-sonek` kısmı yok sayılır); `SOURCE_DATE_EPOCH` = commit zamanı; MinGW kurulumu; WinDivert indirme; x86_64 ve i686 derleme; bölüm boyutları; `.data` içinde sıfır dolgu denetimi (yalnızca uyarı, asla başarısızlık); içe aktarma izin listesi ve `DllCharacteristics` (ASLR, DEP, `.reloc`) denetimi; paketleme; `updpkg_test` ile güncelleyicinin okuyucusunun zip'i ve exe sürümünü okuyabildiği denetimi; testlerin çapraz derlemesi (`-static`); `TurkishDPI` ve `TurkishDPI-tests` artefaktları.
- `smoke` (windows-2025): çapraz derlenmiş testler zaman sınırıyla çalışır; sonra `smoke.ps1` gerçek zip'lerdeki exe'leri dener.
- `reproducible`: aynı commit iki farklı klasörde, 3 saniye arayla derlenir; exe'ler bayt bayt aynı olmalı. Bilerek `release` işinin `needs` listesinde değildir (kendi sebebiyle kırılan bir denetim bir etiketin sürümünü engellememeli).
- `release` ve `attest`: aşağıda.

## `v*` etiketinde `release` işi
Yalnızca `push` olayında ve `refs/tags/v*` için çalışır ("Re-run" ya da `workflow_dispatch` bir sürüme asla dokunmaz). Adımlar:
1. Aynı etiketle zaten yayımlanmış bir sürüm varsa durur ("yeni sürüm yayımlayın"); 404 normal, taslak (draft) sayılır.
2. Artefaktı indirir ve sürümü **taslak** olarak oluşturur (`draft: true`); etikette `-` varsa `prerelease: true`. Taslak, `releases/latest` ve tek tıkla güncelleyici tarafından görünmez.
3. Taslağı doğrular: `SHA256SUMS.txt` ile dosyalar uyuşur; taslakta **tam olarak üç** yüklenmiş varlık vardır (`TurkishDPI-<etiket>-x64.zip`, `-x86.zip`, `SHA256SUMS.txt`); boyut ve (API veriyorsa) sha256 özeti eşleşir; `prerelease` bayrağı etiketle uyumludur.
4. Ancak sonra yayımlar (`draft=false`); `make_latest` normal etiket için `true`, ön sürüm için `false`.
`attest` işi (`needs: release`): yayımlanmış `SHA256SUMS.txt` ile artefaktı karşılaştırır, tam üç dosya olduğunu denetler, sonra `actions/attest-build-provenance` ile derleme kanıtı üretir (`id-token: write` yalnızca bu işte). Bu iş kırılsa yayımlanmış sürüm değişmez.

## Paketleme
Zip içeriği: `TurkishDPI.exe`, `WinDivert.dll`, `WinDivert*.sys`, `LICENSE`, `NOTICE`, `THIRD_PARTY_LICENSES.txt`, `WinDivert-LICENSE.txt`, `docs/BENIOKU.txt`. Metin dosyaları CRLF, `BENIOKU.txt` UTF-8 BOM alır. WinDivert'in örnek araçları asla pakete girmez.

## Dikkat
- Hafifçe değiştirilmemesi gerekenler: etiket = `version.h` denetimi (uyumsuzlukta exe kendi sürümünü sonsuza dek "eski" görüp güncelleme döngüsüne girerdi); WinDivert SHA-256 sabiti ve `REQUIRE_WINDIVERT_HASH=1`; içe aktarma izin listesi; taslak-doğrula-yayımla sırası; "yayımlanmış sürüme dokunma" kuralı; `release` işinin yalnızca etiket `push` olayında çalışması; etiket çalışmasının iptal edilmemesi.
- Etiketler asla silinmez ya da yeniden itilmez; yeni sürüm yayımlanır.
- `test-sanitizers` içindeki `TEST_ONLY` listesi elle bakımlıdır; yeni saf test eklendiğinde buraya da eklenmelidir.
- Yerel clang ile CI'daki GCC/MSVC farkları yalnızca CI'da görünür (bkz. `CLAUDE.md`).
- Bu sayfa dosyanın tamamı satır satır okunarak yazılmadı; iş tanımları, sürüm/taslak adımları ve denetim adımları okundu; `reproducible` ve paketleme betik gövdeleri özetlendi.
