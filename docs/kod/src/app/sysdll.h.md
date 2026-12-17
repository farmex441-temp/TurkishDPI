# `src/app/sysdll.h`

**Özet:** WinHTTP, IP Helper ve crypt32 işlevlerinin yalnızca System32'den, çalışma anında çözülmüş işaretçilerinin arayüzü; ad yönlendirmeleri (`#define`) ile mevcut kod değişmeden bunları kullanır.

- **Katman:** uygulama
- **Saf mı:** hayır (Win32 yükleme)
- **Başlık/eş dosya:** `sysdll.c`

## Ne yapar
- Neden: `winhttp.dll` ve `iphlpapi.dll` KnownDLL değildir; statik içe aktarılsalar Windows önce exe'nin klasörüne bakar, o klasör çoğu zaman kullanıcının yazabildiği yerdir (Downloads'a açılmış zip) ve süreç yükseltilmiş çalışır. Bu yüzden bağlanmaz.
- `sysdll_init()`: süreç DLL arama yolunu System32'ye kısıtlar, kitaplıkları yükler; hepsi bulunduysa 1 döner; birden çok çağrılabilir.
- `sysdll_crypt32()`: `crypt32.dll`'yi ilk kullanımda ayrı yükler (yalnızca ağ türü probu kullanır, hatası uygulamayı durdurmamalı); `sd_Cert*` işaretçileri o zamana dek NULL'dır. Önce `sysdll_init` çağrılmalı.
- `sysdll_winhttp_tls(session)`: Windows 7/8.0'da WinHTTP varsayılanı yalnızca TLS 1.0 sunar; bu oturum için TLS 1.1/1.2 açar. 8.1 ve sonrasında işlem yok.
- Bildirimler: her işlev için `sd_<Ad>_t` türü ve `extern sd_<Ad>` işaretçisi. `SYSDLL_NO_REDIRECT` tanımlı değilse `WinHttpOpen` vb. adları `sd_...` işaretçilerine yönlendirilir (`NotifyAddrChange`, `GetBestRoute2`, `ResolveIpNetEntry2`, `GetIfEntry2` dahil).
- İsteğe bağlı işaretçi: `sd_WinHttpGetIEProxyConfigForCurrentUser` (NULL olabilir, `sysdll_init` sonucuna dahil değil). crypt32 ve isteğe bağlı işaretçiler yönlendirilmez; çağıranlar `sd_` adını kullanıp NULL denetler.

## Bağlantılar
- **Kullandıkları:** `winsock2.h`, `windows.h`, `winhttp.h`, `wincrypt.h`, `iphlpapi.h`, `netioapi.h`.
- **Kullananlar:** `probe.c`, `smart.c`, `app.c`, `dohreq.c` ve diğerleri; "Check imports" CI adımı bu kurala uyulduğunu denetler.
- **Testleri:** ayrı bir testi yok; `tests/probe_loop_test.c` ve `tests/dohreq_test.c` `sysdll.c`'yi bağlar.

## Dikkat
Bu başlıktan sonra dahil edilen kodda winhttp adlarının `sd_` işaretçilerine yönlendirildiği unutulmamalı: işaretçi yüklenmemişse (`sysdll_init` 0 döndüyse) çağrı çöker; çağıranlar önce `sysdll_init`'in sonucuna bakmalıdır.
