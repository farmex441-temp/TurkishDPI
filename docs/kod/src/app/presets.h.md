# `src/app/presets.h`

**Özet:** Motor için strateji ön ayarları (`PRESETS`) ve temiz DNS sunucuları (`DNS_SERVERS`) tablosu; yalnızca `static const` veri.

- **Katman:** uygulama
- **Saf mı:** evet (yalnızca veri)
- **Başlık/eş dosya:** yok

## Ne yapar
- `preset_t` (`name`, `args`): menüde ve pencerede gösterilen ad ile motor komut satırı; `args` içinde `{DNS}` yer tutucusu çalışma anında otomatik algılayıcının seçtiği temiz çözücü argümanlarıyla (ve hibrit yarışla) değiştirilir.
- On ön ayar vardır, sıra önemlidir: yeni ağda otomatik algılayıcı yukarıdan aşağıya dener, bu yüzden en yaygın çalışan ve en hafif olanlar başta. 0: "Ters bölme (önerilen)" (`--desync none --split disorder --split-pos 2 --drop-rst 1 {DNS}`); 1-3 sahte paketli/ters bölünmüşlü TTL 5 değişkenleri; 4 TLS kaydı bölme (Superonline); 5-6 ad içinden bölmeler; 7-9 "DNS yönlendirmesiz" üçlü (`{DNS}` yok).
- Dosya yorumuna göre ilk ön ayar Türk Telekom hattında 2026-11-08'de ölçüldü: ilk isteği 2. bayttan kesip parçaları ters sırada göndermek engelli siteleri her seferinde ek gecikmesiz açtı; ad içinden kesme güvenilir değildi, bayt 1'den kesme hiç çalışmadı.
- `dns_server_t` (`v4`, `v6`, `port`, `name`) ve `DNS_SERVERS`: Yandex 1253, AdGuard 5353, OpenDNS 5353 ve 443 (standart olmayan portlar; 53 numaralı port ISS tarafından yakalanabilir diye). `name` "Ayrıntılar" sayfasında gösterilir.

## Önemli işlevler ve veriler
- `PRESETS`, `PRESET_COUNT`, `DNS_SERVERS`, `DNS_SERVER_COUNT`.
- Öğrenilen istatistik anahtarları `e<N>` ön ayar indeksine bağlıdır: sıra değişirse ağ başına öğrenilen kayıtlar geçersiz olur (bkz. `smart.c`).

## Bağlantılar
- **Kullandıkları:** hiçbiri (kendi içinde `wchar_t` kullanır; `wchar.h` çağıranın dahil etmesine bırakılmış).
- **Kullananlar:** `src/app/app.c`, `config.c`, `engine_proc.c`, `learn.c`/`learn.h`, `report.c`/`report.h`, `smart.c`, `ui.c`, `src/engine/engine_args.h`.
- **Testleri:** `tests/presets_test.c` (ön ayar argümanlarını motor ayrıştırıcısıyla sınar); `tests/probe_test.c` elle çalışan araç olarak tabloyu kullanır.

## Dikkat
- Başlıkta `static const` tablolar olduğu için her dahil eden dosya kendi kopyasını taşır.
- Ön ayarların sırası ve sayısı öğrenme verisinin anlamını belirler; `report_method_t.index` 0..63 aralığını varsayar.
