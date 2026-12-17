# `src/engine/core/rawscope.c`

**Özet:** Motorun neye dokunabileceğini ve neyi hatırladığını tutar: yerel hedefleri ayıklar, yakın zamanda "desync" edilen sunucuları, sahtenin zarar verdiği sunucuları ve sayaçları yönetir.

- **Katman:** motor çekirdeği (Shroudly, MIT)
- **Saf mı:** evet (Win32 yok), birim testi var
- **Başlık/eş dosya:** `rawscope.h`

Kaynak: Shroudly (MIT), başlıkta belirtilir; `TurkishDPI:` işaretli değişiklik yoktur.

## Ne yapar
- `rawscope_local4/6`: yerel/özel/özel-amaçlı hedefleri 1 ile işaretler (IPv4: 0/8, 10/8, 100.64/10, 127/8, 169.254/16, 172.16/12, 192.168/16, 224/4 ve üstü; IPv6: `::`, `::1`, fc00::/7, fe80::/10, ff00::/8, IPv4-eşlemeli adres IPv4 kuralıyla). Belge aralıkları listede değildir.
- Adres tabloları (IPv4, IPv4-eşlemeli IPv6 anahtarıyla tek tabloda): "yakın zamanda dokunulanlar" (`g_touch`, 256 yuva, 3 dk) ve "sahte kullanma" tablosu (`g_nodecoy`, 256 yuva, 10 dk); dolunca en eski girdi yeniden kullanılır, süresi dolan girdi okununca silinir.
- Akış tablosu (`g_flows`, 256 yuva): sahte taşıyan ilk parçanın akışı 5 sn (`RAWSCOPE_HURT_WINDOW_MS`) boyunca izlenir. "Sahte zarar verdi" belirtileri: sunucudan düz metin ölümcül TLS uyarısı (`rawscope_decoy_hurt_in`), istemciden düz metin uyarı ya da ClientHello'nun hemen ardından gelen 19 baytlık şifreli (TLS 1.3) uyarı kaydı (`rawscope_decoy_hurt_out`; araya 6 baytlık ChangeCipherSpec girebilir). Belirti sunucunun 5 sn içinde desync edildiği doğrulanırsa sunucu "sahte yok" tablosuna girer, `RAWSCOPE_DECOY_HURT` sayılır, akış unutulur.
- `rawscope_tls_kind` / `rawscope_tls_skip` / `rawscope_tls_next_seq`: yük başlangıcını sınıflar (`RAWSCOPE_TLS_ALERT` yalnızca düzey 2 ölümcül uyarı; `RAWSCOPE_TLS_ENC_ALERT`; diğer) ve ClientHello kaydından sonraki sıra numarasını verir.
- Sayaçlar `atomic_ulong` dizisi (`rawscope_count`, `rawscope_counter`, `rawscope_counters_reset`); `rawscope_stats_json` / `rawscope_stats_print` tek satır JSON üretir.

## Önemli işlevler ve veriler
- `rawscope_touch_reset`, `rawscope_touch`, `rawscope_touched`, `rawscope_touched_within`, `rawscope_nodecoy_reset/add`, `rawscope_nodecoy`, `rawscope_decoy_sent`, `rawscope_decoy_hurt_out/in`.

## Bağlantılar
- **Kullandıkları:** `stdatomic.h`, standart C.
- **Kullananlar:** `decide.c` (yerel hedef, dokunma, sahte-yok, zarar tespiti, TLS sınıflama).
- **Testleri:** `tests/core/test_rawscope.c` (build-tests.sh listesinde); fuzz: `tests/fuzz/fuzz_rawscope.c`.

## Dikkat
- Tablolar kilitsizdir: yalnızca paket döngüsünün tek iş parçacığından kullanılmalıdır (sayaçlar atomiktir).
- `rawscope_count`, `rawscope_stats_json`, `rawscope_stats_print` motor kaynaklarında çağrılmıyor (yalnızca testlerde); uygulama `STATS` satırı kendi sayaçlarını `engine.c`'den yazar.
- `rawscope_stats_json` çıktısında `grown` ve `decoy_named` alanları vardır, başlıktaki yorum bunları saymaz (yorum eksik).
