# `src/app/netkind.c`

**Özet:** Ağ türü sınıflandırıcısı ve sondanın kullandığı saf yardımcılar: HTTP tarih ayrıştırma, proxy/PAC yerellik denetimi, operatör eşleme, çözücü yerel mi, yerel güvenlik yazılımı adı eşleme.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet
- **Başlık/eş dosya:** `netkind.h`

## Ne yapar
- `netkind_classify`: `summarise` ile kontrol sitelerinin özetini çıkarır, sonra kuralları sırayla uygular (kuralların tam metni `netkind.h` yorumunda). Müdahale kararı "uyuşan çift" ister: farklı operatörlü iki site, aynı sıfır olmayan `issuer_id`, ikisi de güven hatası ya da yabancı kökle cevap vermiş; ortak kök `NK_ROOT_PUBLIC` olan site hiç katılmaz.
- `netkind_http_date`: RFC 7231 üç biçimini (IMF-fixdate, RFC 850, asctime) ayrıştırır; sınır dışı alan ya da 64 karakterden uzun metin için 0 döner.
- `netkind_proxy_list_local`, `netkind_pac_url_local`: proxy listesinin yerel olup olmadığını 1/0/-1 ile söyler; -1 hiçbir iddia taşımaz.
- `netkind_av_match`: küçük harfe çevirip tam sözcük eşler (`"eset"`, `"preset"` içinde eşleşmez); tablo `AV[]` (kaspersky, eset, avast, avg, bitdefender, norton, mcafee, sophos_home, drweb, gdata, trendmicro, fsecure, avira, adguard, qustodio, netnanny, comodo, panda).
- `netkind_resolver_local`: IPv4 0/8, 10/8, 127/8, 172.16/12, 192.168/16, 169.254/16 ve IPv6 karşılıkları yerel sayılır; 100.64/10 (CGNAT) yerel değildir.

## Önemli işlevler ve veriler
- `pair_candidate`, `summarise`: kural girdilerini hazırlar.
- `netkind_code`, `netkind_managed`, `netkind_allowed`, `netkind_hint`.
- `days_from_civil`, `mdays`, `digits`, `month`, `hms`, `gmt`: tarih ayrıştırıcının iç parçaları.

## Bağlantılar
- **Kullandıkları:** `netkind.h`, `diag.h`.
- **Kullananlar:** `src/app/probe.c`, `src/app/netgate.c`, `src/app/report.c`, `src/app/app.c`.
- **Testleri:** `tests/netkind_test.c` (`netkind_test|tests/netkind_test.c src/app/netkind.c`).

## Dikkat
Bu sayfa dosyanın yalnızca başlıklı kısımlarına ve işlev listesine dayanır; `netkind_classify` gövdesi ve tarih/proxy ayrıştırıcıları satır satır okunmadı, kuralların kendisi `netkind.h` yorumundan alındı. Yanlış "yönetilen" karar evde programı durdurur, kaçırılan karar yalnızca mevcut davranışı korur; bu yüzden şüpheli her durum açık bırakılır.
