# `tests/uia_probe.c`

**Özet:** TurkishDPI penceresini yerel UI Automation ile (Narrator/NVDA'nın kullandığı API) gezen, ekran okuyucunun ne aldığını yazdıran ve e2e betikleri için pencereyi/tepsi simgesini/menüyü sürebilen elle çalıştırılan araç.

- **Katman:** elle çalıştırılan araç
- **Saf mı:** hayır (COM, UI Automation, `SendInput`)
- **Otomatik listede:** hayır; uygulamayla aynı bütünlük düzeyinde (yükseltilmiş) çalıştırılır
- **Kullananlar:** `tools/uia_e2e.ps1`, `tools/e2e_v30.ps1`

## Komutlar
- `dump`: görünür sayfadaki her öğe. `invoke <önek> [button]`: ilk eşleşeni bas/aç-kapa/seç. `focus`: klavye odağındaki öğe. `tray`: kabuğun simgemizi gösterdiği yer. `listen <ms>`: odak, özellik ve bildirim olayları.
- e2e ekleri: `invoke-id`, `setfocus-id`, `text-id` (ad, yardım, tam değer; tanılama raporu kutusu), `wait`, `wait-id`, `gone-id`, `setvalue-id` (ValuePattern, geri okuma eşit olmalı), `keys K,K,...` (gerçek tuş vuruşları; `TAB`, `ENTER`, `SPACE`, `ESC`, `CTRLK`, `PGDN`, `T=metin` vb.).
- Tepsi: `trayclick left|right|double` (simgenin ortasına gerçek fare tıklaması), `traytip`, `trayflyout close|state`.
- Menü: `menu dump|state|invoke <önek>|key <önek>|close`; `menu key` menünün kendisinden `MF_HILITE` okuyarak Aşağı ok + Enter basar.
- `windows` (`--pid` ister): işlemin üst düzey pencereleri.

## Seçenekler
`--class <ad>` (varsayılan önce `TurkishDPI_main`, sonra önizleme penceresi; gerçek uygulamaya dokunmamak için `TurkishDPI_preview`), `--pid <n>`, `--verbose`, `--key-delay <ms>` (300), `--expect-focus <id>`, `--allow-uninstall <pid>`, `--tsv`.

## Güvenlik kuralları
- Kaldırma onayının "Kaldır" düğmesi (otomasyon kimliği 412, `ID_UN_OK`) hiçbir zaman basılmaz/seçilmez; `keys` odak onda iken ENTER/SPACE'i reddeder (çıkış 10). Tek istisna: `--allow-uninstall <pid>` (`--pid`e eşit) ve exe'nin `\TurkishDPI-e2e\run-` klasöründe olması.
- `keys`: pencere (sınıf + pid) her tuştan hemen önce ve sonra önde olmalı (9, 12); ENTER/SPACE yalnızca `--expect-focus` kimliği odaktayken (11).
- `trayclick`: işaretçi "TurkishDPI..." adlı tüm düğmelerden geçer, tam bir tanesi kalmalı ve `Shell_NotifyIconGetRect` merkezi içermeli; aksi halde tıklanmaz (13).

## Çıkış kodları
0 tamam, 2 kullanım/UIA yok, 3 pencere yok, 4 öğe yok, 5 desen çağrısı başarısız, 6 desen yok, 7 tepsi simgesi/ipucu yok, 8 zaman aşımı, 9-13 önde değil/reddedildi/odak yanlış/ön plan değişti/simge doğrulanamadı.

## Derleme
`x86_64-w64-mingw32-gcc -O1 -Wall -Wextra -Werror -municode tests/uia_probe.c -lole32 -loleaut32 -luuid -o build/uia_probe.exe`

## Dikkat
Dosya çok büyüktür (~65 KB). Bu sayfa başlık yorumundan, `wmain` ve komut dağıtıcısından yazıldı; yardımcı işlevlerin (tepsi doğrulama, menü okuma) gövdeleri okunmadı.
