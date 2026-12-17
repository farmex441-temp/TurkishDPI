# `src/app/netgate.h`

**Özet:** "Yönetilen ağ" kapısının arayüzü: ağ türü kararlarını (`netkind.h`) denetleyicinin ne yapacağına çeviren saf durum makinesi ve M1 için iki kapı işlevi.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (Win32 ve genel değişken yok; sondaları `app.c` çalıştırır ve davranır)
- **Başlık/eş dosya:** `netgate.c`

## Ne yapar
Başlık yorumu kuralları ayrıntılı anlatır. Özeti:
- Karar yalnızca bir başarısızlıktan sonra toplanır (onaylanmış kontrol sitesi hatası, ağ değişimi, site testi), yönetilen durumdayken de yeniden denetimler için; sağlıklı yolda hiç toplanmaz.
- `NET_UNKNOWN` görünür durumu değiştirmez. İlk `MANAGED_*` kararı `NG_ACT_CONFIRM` (motor durur, `NETGATE_CONFIRM_WAIT_MS` = 20 sn bekler, onay turu); yalnızca AYNI türde ikinci karar `NG_ACT_ENTER` ile yönetilen duruma sokar.
- `MANAGED_INTERCEPT` (güçlü kanıt): 30 dk'da bir yeniden denenir; yalnızca en az `NETGATE_LEAVE_MIN_OK` (2) kontrol sitesi cevap verdiği `NET_OPEN` ile çıkılır. `MANAGED_PROXY` (zayıf): 2 dk'da bir, `MANAGED_PROXY` olmayan ilk sonuçla çıkılır.
- `NET_CAPTIVE` / `NET_CLOCK`: `NG_ACT_NOTE`; arama ve kayıt yok, motor ve proxy onarımı serbest.
- Kullanıcının "Yine de çalıştır" seçimi (`netgate_override`) ağ başına her yönetilen kararı `NG_ACT_OVERRIDDEN` yapar.
- Onay aralığı (`netgate_gap`, `netgate_confirmed`): kesin "yönetilmiyor" sonuçlanan onaydan sonra 10 dk (`NETGATE_CONFIRM_GAP_MS`) içinde yeni ilk karar, motor çalışıyorsa `NG_ACT_DEFERRED` olur; motor kesilmez.
- Ağ kimliği değişince tüm durum sıfırlanır (`netgate_net`).

## Önemli işlevler ve veriler
- `netgate_t`: `net`, `phase` (`NG_IDLE`/`NG_PENDING`/`NG_MANAGED`), `kind`, `note`, `override_on`, `run`, `stop_valid`, `stop_at`.
- `netgate_result`, `netgate_gap`, `netgate_confirmed`, `netgate_allowed` (`NK_ALLOW_*` bitleri), `netgate_managed`, `netgate_recheck_ms`, `netgate_link_ok`, `netgate_cancel`, `netgate_override`, `netgate_act_code`.
- `netgate_scrub_proxy`: proxy olguları yükseltilmiş sürecin HKCU'sundan geldiği için, süreç kullanıcısı kabuk kullanıcısıyla kanıtlanmadıkça (`same_user == 1`) silinir.
- `netgate_issuer_groups`: rapor için düzenleyici gruplarını 1, 2, ... diye numaralar; karma değerler bellekten çıkmaz.
- `netgate_ok_count`: cevap veren kontrol sitesi sayısı.
- `m1_allowed`, `m1_parental`: M1 DoH temasının kapıları (aşağıda `netgate.c` sayfasında).

## Bağlantılar
- **Kullandıkları:** `netkind.h`.
- **Kullananlar:** `src/app/app.c` (kapı değerlerini `m1_in_t` ile `m1.c`'ye de o aktarır).
- **Testleri:** `tests/netgate_test.c`.

## Dikkat
`NETGATE_NET_LEN` (40) değerinin `LEARN_ID_CAP`'ten küçük olmaması gerekir; başlığa göre `app.c` bunu doğrular (doğrulanmadı).
