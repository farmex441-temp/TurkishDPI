# `src/engine/exclude.h`

**Özet:** Ödeme/banka "dokunma" listesinin arayüzü (`exclude.c`).

- **Katman:** motor
- **Saf mı:** hayır (gerçeklemesi Win32 saatine dayanır; test kancasıyla değiştirilebilir)
- **Başlık/eş dosya:** `exclude.c`

## Ne yapar
Bildirilen işlevler: `exclude_add(host)`, `exclude_load_builtin()`, `exclude_skip_builtin()` (yerleşik liste yüklenmeyecekse kullanıcı adlarının ayrılmış yeri kullanabilmesi için), `exclude_load_list(dosya)` (eklenen sayı, hata -1), `exclude_enabled()`, `exclude_check_hostname(host, uzunluk)`, `exclude_learn_dns(veri, uzunluk)` (SNI ilk TCP parçasında değilse bile bağlantıyı ele vermek için DNS cevaplarından adres öğrenir), `exclude_check_ip(adres, is_ipv6)` (ağ bayt sırası).
Yalnızca testlerin çağıracağı kancalar: `exclude_set_clock_for_test`, `exclude_reset_for_test`.

## Bağlantılar
- **Kullandıkları:** `stddef.h`.
- **Kullananlar:** `engine.c`, `decide.c`, `policy.c` (işlev işaretçi türleri üzerinden), testler ve fuzz hedefi.
- **Testleri:** `tests/exclude_test.c`.

## Dikkat
Test kancaları üretim kodunda çağrılmamalıdır.
