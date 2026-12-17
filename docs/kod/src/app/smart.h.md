# `src/app/smart.h`

**Özet:** `app.h`'deki `smart_*` işlevlerine eklenen günlük ve denetleyici işlevleri: ağ kimliğinin kaynağı, budama sayısı, kazanan ön ayar ve kayıt azaltma.

- **Katman:** uygulama
- **Saf mı:** hayır (uygulaması ini ve ağ kullanır)
- **Başlık/eş dosya:** `smart.c`

## Ne yapar
- `smart_network_source()`: geçerli ağ kimliğinin nasıl bulunduğu: `"mac"`, `"prev"`, `"gw"`, `"iface"`, `"unknown"` (sabit metin).
- `smart_pruned()`: son budamanın sildiği `[net_*]` bölümü sayısı; 0 yok, -1 henüz çalışmadı. Budama `smart_network_changed` içinde, ilk çağrıda ve bölümü olmayan bir ağa katılınca çalışır.
- `smart_set_winner(preset)`: denetleyicinin bu ağda çalıştırmaya karar verdiği ön ayar; sıralamanın görevlisidir (`learn_order`), başka bir ön ayar %20'den fazla hızlı ya da belirgin daha güvenilir olmadıkça ilk sırayı korur. Ağ başına `w=<N>` olarak yalnızca değişince yazılır; `smart_record` görevliyi asla değiştirmez.
- `smart_reduce(preset, &t_before, &t_after)`: 3.0.0, bu ağdaki bir ön ayarın kaydını yaklaşık 4 etkin sonuca indirir (`learn_reduce`; karar `app.c`'de `ctl_method_changed`); 1 indirildi ve yazıldı, 0 zaten o kadar hafif.

## Bağlantılar
- **Kullandıkları:** hiçbiri (başlık yalnızca bildirimdir).
- **Kullananlar:** `src/app/app.c`.
- **Testleri:** birim testi yok; karar mantığı `learn.c` içinde (`tests/learn_test.c`).

## Dikkat
Görevli (incumbent) yalnızca denetleyiciden gelir; keşfedilen ya da elle seçilmiş bir ön ayar çalışsa bile görevli olmaz.
