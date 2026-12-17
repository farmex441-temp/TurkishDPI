# `tests/hosts_test.c`

**Özet:** Komut satırında verilen her ana makine için sistem DNS yanıtını ve HTTPS (TCP+TLS) sonucunu yazan, elle çalıştırılan küçük araç.

- **Katman:** elle çalıştırılan araç
- **Saf mı:** hayır (Winsock, WinHTTP, gerçek ağ)
- **Başlık/eş dosya:** yok (`probe.h`, `sysdll.h`)

## Ne yapar
TurkishDPI olmadan bir kez, onunla bir kez çalıştırılıp motorun neyi değiştirdiği görülür; örneğin Discord'un web, gateway, CDN, güncelleyici ve ses ana makineleri için. Yönetici yetkisi gerekmez.
`wmain`: `sysdll_init()`, `WSAStartup`, `probe_flush_dns_cache()`; her ad için `GetAddrInfoW` (yalnızca IPv4) ile `dns <ad> <ip>` satırı; sonra `probe_https_many(h, n, 6000, r, ms)` ile `https <ad> OK|BLOCKED/fail <ms> ms` satırları. En çok 32 ana makine (`MAXH`); 6000 ms süre sınırı.

## Derleme ve çalıştırma
Otomatik listede YOKTUR. Başlık yorumundaki komut: `x86_64-w64-mingw32-gcc -O1 -municode -Isrc/app -Isrc/engine tests/hosts_test.c src/app/probe.c src/app/dnswire.c src/app/diag.c src/app/netkind.c src/app/sysdll.c -lws2_32 -o build/hosts_test.exe`. Çalıştırma: `hosts_test.exe discord.com gateway.discord.gg ...`.

## Bağlantılar
- **Kullandıkları:** `src/app/probe.c`, `src/app/dnswire.c`, `src/app/diag.c`, `src/app/netkind.c`, `src/app/sysdll.c`.
- **Kullananlar:** yok.

## Dikkat
Sonuç ağa ve o anki engele bağlıdır; geçti/kaldı kararı vermez. Başlıktaki derleme satırı 2026-12-17'de düzeltildi ve yerel llvm-mingw ile denendi (bağlama başarılı; program çalıştırılmadı).
