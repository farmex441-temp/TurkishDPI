# `src/engine/policy.c`

**Özet:** WinDivert filtre metnini açık özelliklerden kuran ve ödeme-dışlama önceliğini belirleyen saf karar dosyası.

- **Katman:** motor
- **Saf mı:** evet (WinDivert/Win32 yok), birim testi var
- **Başlık/eş dosya:** `policy.h`

## Ne yapar
- `policy_build_filter(f, cap, o)` filtreyi sınırlı bir metin arabelleğine (`textbuf`: sığmayan ekleme "taştı" işaretler, metin son geçerli haliyle kalır) ekleyerek kurar; sığmazsa -1, yoksa uzunluğu döner. Parçalar:
  - Giden web: ClientHello (443 ve 80; `exact` kipte yük baytlarıyla `22 ... 1`), istemcinin TLS uyarısı (yalnızca sahte paket kullanılıyorsa), HTTP istek satırları (`HTTP_EXACT`: `GET `, `POST `, `PUT `, `PATCH `, `HEAD `, `TRACE `, `DELETE `, `OPTIONS ` baytları); `tlsrec` açıksa her IPv4 443 parçası.
  - QUIC Initial (ve Discord sesi) için `udp_windivert_clause` (`core/udpdpi.c`).
  - DNS: giden port 53; melez ya da çözümleyicisiz modda gelen kaynak port 53; temiz çözümleyicinin tam `IP:port` kaynağı.
  - Gelen: `tlsrec` için 443'ten her IPv4 parçası, sahte RST (`exact` kipte yük yok, IPv4 için `ip.Id <= TCPDPI_INJ_RST_IPID_MAX` ve "kimlik 0 + DF" hariç, IPv6 için akış etiketi 0), SYN-ACK (autottl ve sahte paket/UDP sahtesi), TLS uyarısı.
- `exact = 0` ve `no_decoy = 0` 2.0.2 filtresini üretir (testte metni korunur).
- `policy_excluded(...)`: görünür ad listedeyse 1; ad varsa ve ECH genel adı (`cloudflare-ech.com`) değilse adın kararı kesindir (adresten dışlanmaz); ad yoksa ya da ECH genel adıysa DNS'ten öğrenilmiş adres karar verir. `enabled = 0` ise hep 0.
- `policy_ech_public_name()`: büyük/küçük harfsiz tam eşleşme, sondaki nokta atılır.

## Önemli işlevler ve veriler
- `policy_build_filter`, `policy_excluded`, `policy_ech_public_name`, `HTTP_EXACT`, `ech_public_names[]`.
- `POLICY_FILTER_CAP` = 4096 (`policy.h`); en uzun filtrenin sığdığı `tests/policy_test.c` ile denetlenir.

## Bağlantılar
- **Kullandıkları:** `core/udpdpi.h`, `core/tcpdpi.h` (yalnızca `TCPDPI_INJ_RST_IPID_MAX`).
- **Kullananlar:** `engine.c` (filtre), `engine_args.c` (seçenekleri doldurur), `decide.c` (`policy_excluded`), `filtercase.c`.
- **Testleri:** `tests/policy_test.c`, `tests/presets_test.c`, `tests/decide_test.c`.

## Dikkat
- Filtrede yük baytları tek tek (`tcp.Payload[0] == ...`) yazılır; amaç her WinDivert 2.x'te aynı indekslemedir.
- Filtreyi genişletmek her yakalanan paketi süreçler arası bağlam değiştirmeye mal eder (proje kılavuzu da uyarır); `filtercase.c` ile uyumlu tutulmalıdır.
