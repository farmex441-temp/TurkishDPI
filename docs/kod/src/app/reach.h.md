# `src/app/reach.h`

**Özet:** Ulaşılamayan yerleşik hedeflerin (3.0.0) saf kural kümesi: bir hedefin "ulaşılamaz" sayılması için gereken kanıt, durum makinesi, puanlama ve ini'de saklama biçimi.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet (Win32, saat ve dosya G/Ç yok; zamanı çağıran verir)
- **Başlık/eş dosya:** `reach.c`

## Ne yapar
- Amaç: hiçbir yöntemin açamadığı bir yerleşik hedef (IP düzeyinde engel ya da ölü sunucu) tüm yöntemleri "başarısız" gösterip denetleyiciyi kısmi modda tutmasın. Kanıt yalnızca IP kararıdır; "ad yok" (NXDOMAIN) kanıt değildir, çünkü ISS'in sahte NXDOMAIN'i yüzünden hedef gizlenebilir.
- Test (`probe_reach_many`) motor DURDURULMUŞKEN, yalnızca son 60 sn içinde kendi sondalarımızdan biri o siteye bağlanmadıysa çalışır (`REACH_QUIET_MS`).
- Karar (`reach_classify`, `REACH_V_*`): `OPEN`, `IP`, `NAME` (yalnızca bilgi, hedefi asla ulaşılamaza itmez), `NONE`.
- IP kararı en az `REACH_PAIR_MIN_S` (10 dk) arayla iki kez çıkmalı, ikisi arasında en çok `REACH_PAIR_MAX_S` (7 gün) olmalı; sonra hedef `REACH_OUT`. OUT sabit bir dışlama değil: 1 sa, 6 sa, 24 sa sonra, ardından 3 günde bir yeniden denenir (`reach_delay`); bir tur hedefi açarsa (`reach_seen`) hemen yeniden sayılır.
- OUT hedef yöntemi ne yükseltir ne düşürür (`reach_score`): tüm yerleşik hedefler OUT ise "doğrulanacak şey yok" (`required = 0`) ve çağıran hiçbir yöntem için kayıt yapmaz.
- Saat geri giderse (`hw` yüksek su işareti): en çok `REACH_BEHIND_MAX_S` (1 gün) geride ise `hw` sayılır, daha fazlaysa durum unutulur (hedef yeniden sayılır).
- Ağ başına `[net_<id>]` içinde `ur=` anahtarı: `host,durum,tür,şüpheli,ilk,beri,sonraki,yeniden_denetim[;...]`; yalnızca varsayılan durumda olmayan yerleşik hedefler yazılır, hepsi varsayılansa anahtar silinir. `hw` yazılmaz, okurken yeniden kurulur.

## Önemli işlevler ve veriler
- `reach_t`, `reach_facts_t` (probun doldurduğu olgular; `probe.h` yalnızca etiketini bilir).
- `reach_init`, `reach_classify`, `reach_seen`, `reach_verdict`, `reach_due`, `reach_quiet`, `reach_delay`, `reach_counts`, `reach_score`, `reach_format_list`, `reach_parse_list`, `reach_ev_code`, `reach_v_code`, `reach_kind_code`.
- `REACH_EV_*` günlük olayları; `REACH_MAX` = 8, `REACH_TEXT_CAP`.

## Bağlantılar
- **Kullandıkları:** yalnızca `<stddef.h>`, `<wchar.h>`.
- **Kullananlar:** `src/app/app.c`, `src/app/probe.c`; `probe.h` yalnızca `struct reach_facts` ileri bildirimi ile.
- **Testleri:** `tests/reach_test.c`.

## Dikkat
- Yalnızca yerleşik hedefler izlenir; kullanıcının "Sitelerim" listesi asla karar vermez.
- Okuyamayan bir `ur=` girdisi atılır (hedef sayılır; güvenli yön). Eski 3.0.0 yapılarının yazdığı `REACH_K_NAME` girdisi geçersiz sayılır.
- Test `app.c` tarafından yalnızca blok sayfası öğrenmesinin yanında ve hedefin testi vadesi gelmişse çalıştırılır; iki uyuşan kararın en az iki tarama alması bu yüzden bir alt sınırdır, takvim değildir.
