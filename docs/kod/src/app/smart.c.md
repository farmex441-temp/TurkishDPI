# `src/app/smart.c`

**Özet:** Uyarlanır strateji seçiminin ("akıllı motor") Win32 kabuğu: ağı kimliklendirir, ağ başına öğrenme kaydını `[net_<id>]` ini bölümüne okuyup yazar ve eski ağ bölümlerini budar.

- **Katman:** uygulama
- **Saf mı:** hayır (ini dosyası, `iphlpapi` çağrıları, genel durum); kararların hepsi saf `learn.c`'dedir
- **Başlık/eş dosya:** `smart.h` ve `app.h`'deki `smart_*` bildirimleri

## Ne yapar
- Ağ kimliği varsayılan ağ geçidinin MAC adresidir (yedekler `learn.h`/`learn_net_id` içinde: `mac`, `prev`, `gw`, `iface`, `unknown`). `smart_network_changed` ağı yeniden okur, `g_net_id`/`g_net_name` ve `g_ui.network`'ü günceller, bölümü yükler ve gerekirse eski biçimli kayıtları onarır.
- Bölüm anahtarları: her ön ayar için `e<N>` = `trials,ok,ms,day,t100,o100[,fs]` (biçim ve yaşlandırma `learn.c`'de), `Name` (bağdaştırıcı adı), `Dns` (seçilen temiz DNS), `u` (son kullanım günü, budama için), `w` (ön ayar görevlisi); `bt` ve `b0..b7` `app.c`'nindir.
- Ini'yi korumak için: bir anahtar yalnızca metni gerçekten değişirse yazılır (`queue_if`); birden çok değişiklik tek `WritePrivateProfileSection` ile gider (`write_keys`, yazmadan hemen önce bölümü yeniden okuyup birleştirir); bu sürümün ayrıştıramadığı değere dokunulmaz.
- Eski kimlik bulunamayan ağlar (PPPoE/VPN bağdaştırıcısı, yalnızca IPv6 yönlendirici) v2.0'da `unknown` idi: ilk karşılaşmada `net_unknown` içeriği yeni bölüme bir kez kopyalanır.
- `prune`: ilk çağrıda ve bölümü olmayan bir ağa katılınca; yeni ağ dahil `LEARN_MAX_NETWORKS` sınırına göre bölüm siler, `u` damgalar; çalıştırma başına en çok `PRUNE_WRITES` (128) yazma, çünkü her yazma tüm dosyayı yeniden yazar.
- `smart_network_peek`: yan etkisiz sorgu (kimliğin ne olacağını söyler); MAC için yalnızca tabloyu okur, 30 sn'ye kadar önbellek (`learn_peek_cache_t`).

## Önemli işlevler ve veriler
- `smart_order`, `smart_record`, `smart_record_fast` (gün başına en çok bir hızlı başlangıç başarısı), `smart_reduce`, `smart_set_winner`, `smart_known`, `smart_learned_count`, `smart_best`, `smart_score`, `smart_rec`, `smart_get_dns`, `smart_set_dns`, `smart_network_id`, `smart_network_name`, `smart_network_source`, `smart_pruned`.
- `gateway_mac_table`/`gateway_mac`: komşu önbelleğindeki giriş yalnızca o anda doğrulanmışsa (Reachable) ya da kalıcıysa (Permanent) kullanılır; eski (Stale/Delay/Probe) giriş bir önceki ağın yönlendiricisi olabileceğinden kullanılmaz; yoksa etkin çözümleme.
- `connection_stamp`: yerel adresin oluşturulma zamanı, bir bağlantıyı ötekinden ayırır; `iphlp_fn` ile `GetUnicastIpAddressEntry` çalışma anında alınır.
- `g_winner`: ön ayar görevlisi; saklanan `w=` kaydında hiç deneme yoksa yok sayılır.

## Bağlantılar
- **Kullandıkları:** `sysdll.h`, `app.h`, `presets.h`, `learn.h`, `smart.h`, `iphlpapi` (netioapi).
- **Kullananlar:** `src/app/app.c` (denetleyici iş parçacığı).
- **Testleri:** `smart.c` için birim testi yok; öğrenme kararları `tests/learn_test.c` ile sınanır (`learn.c`).

## Dikkat
- Bütün `smart_*` işlevleri denetleyici iş parçacığında çalışır; `g_lock` yalnızca `g_ui`'ya yazarken alınır (`set_learned`, ağ adı), dosya G/Ç'si kilit tutulurken yapılmaz.
- `smart_network_peek` kendi `g_memo` kopyasıyla çalışır; gerçek `g_memo` yalnızca kimliklendirmeye aittir.
- Bu sayfa dosyanın tamamı okunarak yazılmadı: `detect_route`, `route_key`, `gateway_mac_table` ve `gateway_mac` gövdeleri okunmadı.
