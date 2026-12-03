## TurkishDPI 2.1.0

Bu sürüm hız ve sağlamlık sürümüdür: bilinen ağda çok daha hızlı başlangıç, duraklat/çıkış gibi komutlara anında yanıt, VPN ve şirket içi adların hibrit DNS ile de çözülmesi, klavye ve ekran okuyucu desteğinin güçlenmesi, daha dar bir paket süzgeci, TLS kaydı bölme profillerinin yeniden yazılması ve çok daha geniş bir test altyapısı. Yeni bir engel aşma tekniği içermez.

**İndirme:** aşağıdaki `TurkishDPI-v2.1.0-x64.zip` (64 bit Windows, önerilen) ya da `TurkishDPI-v2.1.0-x86.zip` (32 bit). Zip'in tamamını bir klasöre çıkarın ve `TurkishDPI.exe`'yi çalıştırın. Dosyalar kod imzalı değildir; Windows SmartScreen "Windows bilgisayarınızı korudu" uyarısı gösterebilir. Bu durumda *Ek bilgi* → *Yine de çalıştır* deyin. İndirmenizi `SHA256SUMS.txt` ile doğrulayabilirsiniz (`certutil -hashfile <zip> SHA256`). Dosya boyutları için sürüm sayfasına bakın.

**2.0.1 veya 2.0.2 kullanıyorsanız:** pencerede "Yeni sürüm hazır" yazar; **Güncelle →** düğmesi yeni sürümü indirip kendini değiştirir. Ayarlarınız ve öğrenilen bilgiler korunur.

**Otomatik güncelleme (yeni, varsayılan açık).** TurkishDPI yeni sürümü arka planda denetler, indirir, doğrular (zip özeti, işlemci türü, sürüm numarası) ve `C:\ProgramData\TurkishDPI\update\` klasörüne hazırlar; kurulumu yalnızca uygun bir anda yapar: uygulama açılırken, ekran bir dakika kilitli kaldığında ya da (hiç kilitlenmeyen bilgisayarlarda) paket 7 günden eskiyse ve bir saattir klavye/fare kullanılmamışsa. Oyun veya tam ekran uygulama varken kurmaz. Pencerede "vX hazır: uygun anda kurulacak" ve **Şimdi kur →** görünür. Yeni sürüm 90 saniye içinde çalıştığını bildirmezse eski sürüm geri konur; iki başarısız denemeden sonra o sürüm denenmez. Hiçbir güncelleme yolu tarayıcı açmaz. *Ayarlar → Otomatik güncelle* anahtarı (ini: `AutoUpdate=0`) kapatılırsa 2.0.2 gibi çalışır. **Dürüst not:** dosyalar kod imzalı değildir; bu zincir bozuk ya da değiştirilmiş indirmeyi yakalar, GitHub hesabının ele geçirilmesine karşı koruma sağlamaz, otomatik güncelleme açıkken öyle bir sürüm tık beklemeden kurulurdu. 2.0.1/2.0.2 kullanıcıları 2.1.0'a bir kez **Güncelle →**'ye basarak geçer.

### Kullanıcıya görünen değişiklikler

- **Hızlı başlangıç.** Öğrenmenin oturduğu bir ağda (başarılı bir profil, birden çok denenmiş profil, o ağın DNS tercihi) tarama yapılmaz: öğrenilmiş profil ve DNS hemen başlar, tek bir bağlantı turuyla doğrulanır. DNS ölçümü ve başlangıç görevi denetimi koruma açıldıktan sonra yapılır. Doğrulama başarısız olursa tam tarama çalışır. Başlangıç süresi 2.1.0 için henüz ölçülmedi.
- **Anında yanıt.** Duraklat, çıkış, yeniden tara, yöntem seçimi ve site kontrolü taramanın ortasında bile yaklaşık bir saniyede yanıtlanır; süren bağlantı testleri iptal edilir ve iptal edilen test hiçbir şey öğretmez. Bastığınız düğme işlem bitene kadar bekleme geri bildirimi gösterir. Yarıda kalan bir site kontrolü ilgili komuttan sonra yeniden yapılır.
- **Duraklatılmışken site kontrolü** motor çalıştırılmadan yapılır ve korumayı açmaz. Elle seçim (Otomatik kapalı) yöntemi korur: tarama yalnızca onu yeniden denetler.
- **VPN, şirket ve modem adları.** Hibrit DNS açıkken temiz DNS'in "bu ad yok" (NXDOMAIN) cevabı, sorulan DNS sustuğu sürece 250–1000 ms tutulur; sorulan DNS (VPN, şirket, modem) bu sürede geçerli cevap verirse o kazanır.
- **Klavye ve ekran okuyucu.** Anahtarlar gerçek onay kutusu, sekmeler gerçek seçenek düğmesi olarak görünür; bildirim şeridinin metni okunur ve değişince duyurulur; Esc pencereyi tepsiye kapatır; yüksek karşıtlık temasında sistem renkleri kullanılır; tepsi simgesine klavyeyle ulaşılır (menüde harf tuşları bir şey yapmaz).
- **Pencere** çalışma alanına sığar (ekran küçülür ya da görev çubuğu büyürse yeniden yerleşir) ve gösterdiği şey değişmediğinde hiç çizim ya da tepsi çağrısı yapmaz.
- **Bildirim şeridi önceliği:** güncelleme sürüyor > bozuk proxy > çakışan araç > güncelleme yapılamadı > yeni sürüm hazır; diğerleri "+N" olarak sayılır. Basılacak bir şeyi olmayan şerit devre dışıdır.
- **Sessiz başlangıçta (`--tray`) çakışan hizmet sorusu** artık denetleyiciyi ya da pencereyi kilitlemez; soru yanıtlanana kadar koruma başlamaz (pencere "Çakışan hizmet bulundu" yazar).
- **Hata gösterimi:** uygulamanın kendi motor başlatma denetimleri (JOB, IMAGE, SPAWN) pencerede ve günlükte adıyla görünür (bkz. README, Sürücü hataları).
- **Windows açılışında başlat:** korumalı Program Files kopyası doğrulanabiliyorsa, bu exe'nin kendi kopyası oluşturulamasa bile (ör. sürücü dosyası eksik bir klasörden başlatılınca) görev silinmez; 2.0.2'deki bu hata giderildi.
- **Paket sayısı** pencerede ve günlükte süzgecin motora ilettiği paketlerdir; süzgeç daraldığı için 2.0.2'deki sayılarla karşılaştırılamaz.
- **Site adları** (kutuya yazdığınız ve ini'deki `Targets`/`Control`) Türkçe harfli ve büyük harfli yazılabilir; açılışta küçük harfe ve punycode'a çevrilir, geçersizler günlükte not edilerek bırakılır.

### Teknik değişiklikler

**Motor**
- Süzgeç artık "yalnızca bir özelliğin tükettiği paketleri yakala" kuralıyla kurulur (`policy.c`): TLS ClientHello (443 ve 80), tam HTTP yöntem koşulu olan HTTP isteği, yalnızca sınıflandırıcının sahte diyebileceği RST'ler, QUIC başlangıçları ve DNS. SYN-ACK yalnızca bir sahte paketin TTL'i için, TLS uyarıları yalnızca sahte paket varken yakalanır. Önerilen profil (0) bu yüzden yalnızca ilk istekleri, sahte görünen RST'leri, QUIC başlangıçlarını ve DNS'i görür.
- Her paketin kararı saf ve birim testli bir çekirdekte verilir (`decide.c`); IPv4 ve IPv6 aynı görünümü kullanır. IP uzunluk alanı yakalanan uzunlukla karşılaştırılır: en çok 46 baytlık yakalamalarda bağlantı katmanı dolgusu kesilir, büyük yakalamalarda büyük gönderim (large-send) segmenti bütün olarak kullanılır, alan tutarsızsa TCP paketi değiştirilmeden geçirilir; IPv4 parçaları değiştirilmez; TLS kaydı bölme yalnızca 443'te uygulanır; sahte pakete tepki olarak gelen TLS uyarısı yalnızca sunucunun SYN-ACK'ine yakın (en çok 1 sekme farkla) bir sekme sayısından geldiyse sayılır (IPv6 eskiden her uyarıyı alıyordu).
- `--engine --check-args`: seçenekleri ayrıştırır, süzgeci WinDivert.dll'in derleyicisiyle derler ve her paket sınıfını WinDivert.dll'in değerlendiricisiyle sınar; sürücü açılmaz, yönetici izni gerekmez. CI her profil için çalıştırır.
- `--stop-on-stdin-eof`: uygulama motorun standart girdisini tutar; kapatınca motor alıp kuyruktaki paketleri işler, son `STATS` satırını ve `Engine stopped` yazar, 0 ile çıkar (en çok 1 saniye beklenir, sonra sonlandırılır). `Engine: stdin watch active`, `Engine stopping`, `Engine stopped` satırları günlükte görünür.
- `STATS` satırı genişledi: `packets https http excluded dns maxpay in dropped lenmis held heldsent xfull`. Uygulama yalnızca ilk beşini okur; yeni alanlar yalnızca sona eklenir. Yeni `Length field differs` notu ilk 5 uyumsuzluğu günlüğe yazar.
- Motor süreci doğrudan uygulamanın iş nesnesinin içinde, açık tutamak listesiyle (yalnızca kendi iki boru ucu) oluşturulur; başlatılan görüntünün çalışan kilitli exe olduğu doğrulanır; iş nesnesi dışında çalışma yalnızca iş nesnesi listesini desteklemeyen, iç içe iş nesnesi bulunmayan sistemlerde (Windows 7) ve motor `stdin` izlemesini onaylarsa mümkündür. Uygulamanın kendi hata kodları (JOB, IMAGE, SPAWN) Windows kodlarıyla çakışmaz.

**DNS (hibrit)**
- Temiz çözücünün NXDOMAIN'i `clamp(3*srtt+100, 250, 1000)` ms tutulur (en çok 32 cevap); sorulan çözücünün sahte olmayan cevabı kazanır, sahte cevabı (engel sayfası, hata kodu, bogon) tutulan cevabı hemen serbest bırakır. Üst üste üç cevapsız tutma sonunda o çözücü "sessiz" sayılır ve tutma durur; çözücü, temiz çözücünün NXDOMAIN dediği bir soruya cevap verirse ya da son kaçırmadan 30 saniye sonra (tek 250 ms deneme) yeniden başlar. Yalnızca NXDOMAIN tutulur. Motor kapanırken tutulan her cevap iletilir.
- `dns_add_block_ip` dönüş değerleri (1 eklendi/var, 0 geçersiz, −1 liste dolu); yerleşik engel sayfası adresi önce eklenir; tam liste bildirilir ama motoru durdurmaz.

**TLS kaydı bölme (profil 4 ve 9)**
- Çeviri tablosu karma dizinli (4096 giriş); sıra numaraları öteleme, onay ve SACK kenarları bölünmüş segmentin içindeki yere göre geri çevrilir, sağlama toplamı WinDivert'in bayrak kurallarına uygun biçimde artımlı güncellenir, yeniden gönderilen parçalar yeniden kurulur. Giriş, iki FIN ya da RST'den 60 saniye sonra serbest kalır (istemcinin yok saydığı bir RST girişi tutar); sessiz girişler yalnızca yer gerektiğinde geri alınır; tablo doluysa 30 dakikadan uzun süredir sessiz olan bir giriş çıkarılır, olmazsa yeni bağlantı bölünmez (`xfull`, günlükte tek satır).

**Öğrenme**
- Kayıt biçimi `e<N>=deneme,başarı,ms,gün,t100,o100`; sonuçlar yaşa göre ağırlıklanır (yarı ömür 14 gün), "hiç denendi / hiç çalıştı" bayrakları eskimeyle kaybolmaz. Sıra: güvenilirlik katmanları, katman içinde hız grupları, sonra el ayarlı sıra; çalışan profil (`w=`) yalnızca belirgin biçimde (>%20) daha hızlı ya da açıkça daha güvenilir bir profil tarafından geçilir. Çalışan profili yalnızca denetleyici adlandırır.
- Ağ kimliği: ağ geçidinin MAC adresi (IPv4 ARP ya da IPv6 komşu); aynı bağlantıda tek bir başarısız aramada son kimlik; MAC yoksa `gw<ip>`; noktadan noktaya varsayılan rotada (PPPoE, VPN) bağdaştırıcı kimliğinden `if<özet>`; yoksa `unknown`. `u=` son kullanım günü; en çok 32 `[net_*]` bölümü tutulur. Yalnızca değişen anahtarlar yazılır. 2.0.x kayıtları okunur ve yeniden yazılır; 2.0.2'ye dönüşte yeni kayıtlar da okunur.

**Yoklama (probe)**
- Eşzamansız WinHTTP istekleri iptal edilebilir; tur başına tek süre sınırı vardır, yeniden deneme yalnızca hızlı bir başarısızlıktan sonra ve bir tam deneme sığıyorsa yapılır. Her DNS denemesinin kendi işlem kimliği vardır.
- Engel sayfası öğrenme beş örnek site için paralel çalışır (tek 6 saniyelik süre sınırı); bir adres yalnızca en az iki site için ağın DNS'inden geldiyse, o sitelerin en az ikisi için temiz cevap alındıysa ve temiz cevapların hiçbirinde yoksa engel sayfasıdır. İptal edilirse hiçbir şey saklanmaz.
- Ağdan gelen DNS baytlarını ayrıştıran kod saf modüldedir (`dnswire.c`) ve testlidir.

**Denetleyici ve uygulama**
- `app.c` bölündü (`log.c`, `config.c`, `engine_proc.c`, `autostart.c`, `update.c`, `selftest.c`); davranış değişmedi. Saf modüller: `startplan.c` (başlangıç kararları), `learn.c` (öğrenme), `dnswire.c`, `traypolicy.h`.
- Komutlar bilet döndürür (`post_cmd` / `post_site_test`); arayüz bilet bitene kadar bekleme gösterir.
- Günlükte yeni satırlar: `fast start: …`, `start: <aşama> t=<ms>`, `cmd: <komut> served after N ms`, `engine start error …`.
- `autostart_enabled()` üç durumludur (var / yok / henüz bilinmiyor).

**Güncelleme**
- Kontrol: açılıştaki ilk karardan 2 dakika sonra, sonra 6 saatte bir (±30 dakika); hatalar sessizce 1 / 6 / 24 saat bekletir. İndirme ve doğrulama güncelleme iş parçacığında yapılır, denetleyiciyi tutmaz. Hazırlanan dosyalar yönetici erişimli `update\` klasöründe, `staged.txt` bildirimiyle durur ve kurulmadan önce yeniden doğrulanır; yayından çekilen bir sürüm hazırlıktan çıkarılır (`updplan.c`).
- Kurulum anı (`updplan_moment`): açılışta motor başlamadan önce; oturum 60 saniyedir "yok" ise (kilit, ekran koruyucu, kullanıcı değişimi); yedek: hazır ≥ 7 gün ve ≥ 60 dakika girdi yok ve Windows bildirim kabul ediyor ve ön planda masaüstü/görev çubuğu (ya da hiçbir şey) var. Tam ekran uygulama, meşgul denetleyici, çakışan hizmet sorusu ve kullanımdaki pencere varken kurulmaz.
- Kurulum: motor durdurulur; exe ve (sürüm değiştirdiyse) WinDivert dosyaları hep ya da hiç biçiminde, geri alma ile değiştirilir; işlem günlüğü `update\journal.txt` bir sonraki açılışta onarılır; yeni dosyalar korumalı erişim izniyle yazılır.
- Devir (`handover.c`): yeni exe `--updated-from X --ready-event 0x.. --instance-mutex 0x..` ile (yalnızca devredilen tutamaklarla) başlatılır ve 90 saniye içinde onay vermelidir; vermezse sonlandırılır, dosyalar geri konur, koruma yeniden başlar (neden `update`). Hata sayacı: zaman aşımı 1 (bir sonraki açılışta yeniden denenir), erken çıkış / reddedilen paket 2; 2 hata o sürümü daha yenisi çıkana ya da tıklamaya kadar engeller.
- Arayüz: dördüncü anahtar "Otomatik güncelle", yeni bildirim şeritleri, tepsi menüsünde "Güncellemeleri denetle", "Son denetim" satırı. İni: `AutoUpdate`, `CheckUpdates`, `UpdateLastCheck`, `UpdateFailedTag`, `UpdateFailedCount`, `UpdateFailedKind`.
- Tek tıkla güncellemenin indirme/doğrulama kuralları (30 sn / 3 dk süre sınırı, yönlendirme denetimi, sürüm kuralı) 2.0.2'dekiyle aynıdır.

**Derleme, test ve CI**
- 26 birim testi (2.0.2'de 13), hepsi x64 ve x86'da; Linux ASan/UBSan ve MSVC ASan altında Windows'a özgü olanlar (dns, exclude, probe_loop, engproc, pfcopy) çalıştırılır; `tools/msvc_check.ps1` aynısını yerelde yapar.
- Fuzz: 10 hedef (`tests/fuzz/`), Linux'ta clang libFuzzer ve Windows'ta MSVC libFuzzer; CodeQL (`security-extended`), cppcheck (hata düzeyi başarısız eder).
- `reproducible` işi: aynı commit iki ayrı klasörde ve 3 saniye arayla iki kez derlenir, exe'ler birebir aynı olmalıdır (PE zaman damgası `SOURCE_DATE_EPOCH` = commit zamanı; sürümü etiketin yayınını engellemez). `attest` işi: yayın yayımlandıktan sonra iki zip ve `SHA256SUMS.txt` için GitHub derleme kanıtı üretir. `-fdata-sections` kaldırıldı (exe'de ~0,9 MB sıfır dolu veri vardı).
- `make VERSION=X.Y.Z` yalnızca deneme için exe'yi başka sürüm etiketiyle derler. `tools/e2e.ps1`, `e2e_update.ps1`, `measure.ps1` yönetici izniyle gerçek makinede çalışan, her şeyi geri koyan betiklerdir (`tools/README.md`); eski `uia_e2e.ps1` onlara katıldı.

### Test

Bu belge yazılırken yapılmış olanlar (gerçek hatta yönetici izniyle yapılan denemeler hariç):

- 26 birim testi x64 ve x86'da geçti; Linux ASan/UBSan ve MSVC ASan altında çalışanlar da geçti.
- Her paket, yazandan farklı bağımsız bir ajan tarafından (bir kısmı iki ya da üç kez) incelendi; bulgular düzeltildi.
- Yeni motor çekirdeği, 2.0.2 motoruyla farklılık testine sokuldu: bildirilmemiş fark yok.
- TLS kaydı bölme yolu, kayıp ve sıra bozulması içeren uçtan uca bir modelle denendi: başarısızlık yok. Uzun farklılık taraması ertelendi.
- Yoklama kodu, 40.000 düşmanca eşzamansız WinHTTP turuyla (yarısı ASan altında) denendi.
- Hibrit DNS modeli, TLS kaydı başlık çevirisi ve diğer ayrıştırıcılar fuzz harness'leriyle denendi.

Yönetici izniyle, geliştiricinin makinesinde (Windows 11, Türk Telekom, Ethernet; 3 Aralık 2026), birleştirilmiş dalın sabitlenmiş WinDivert dosyalarıyla yapılmış yerel x64 derlemesiyle:

- `--selftest` geçti: engelli hedefler 3/3, ortalama 176 ms; ödeme bağlantıları dokunulmadan geçti (`excluded=3`); denetim sitelerinde gecikme motorla 84 ms, motorsuz 88 ms. Motor iş nesnesinin içinde oluşturuldu, `stdin` izlemesi etkindi, durdurma 0 çıkış koduyla bitti. Bu deneme tam tarama yolunu kullanır (karar 2,2 saniyede); hızlı başlangıç yolu ölçülmedi.
- `tools/e2e.ps1` ile başlangıç görevinin kurulup kaldırılması geçti.
- Bu derleme, CI'ın ilk koşusundaki düzeltmelerden ve güncelleme kodunun ikinci incelemesindeki üç düzeltmeden önceki commit'tendir; o düzeltmelerden sonra yalnızca birim testleri (x64, x86, MSVC ASan) ve CI çalıştı.
- Yayımlanan dosyalarla (3 Aralık 2026, aynı makine): yayımlanan x64 exe'nin `--selftest`'i geçti (3/3, ortalama 144 ms, `excluded=3`, gecikme motorla 81 ms, motorsuz 85 ms). Kurulu 2.0.2 kendi **Güncelle** düğmesiyle yaklaşık 2 saniyede 2.1.0'a geçti: exe yayımlanan dosyayla birebir aynı, metinler yenilendi, başlangıç görevi yerinde; yeni sürüm hızlı başlangıcı kullandı (motor 0,6 saniyede açıldı, karar 1,1 saniyede verildi) ve engelli site açıldı. Tek ölçümdür, bir ölçüm dizisi değildir.
- Yapılmayanlar: x86 `--selftest`, `e2e.ps1`'in diğer adımları (`selftest-x64` adımı betikteki bir hata yüzünden atlandı; hata yayından sonra düzeltildi), `e2e_update.ps1`, `measure.ps1`. 2.1.0 için ölçülmüş başlangıç süresi, bellek ya da 2.0.2 ile karşılaştırma yoktur.

### Bilinen sınırlamalar / doğrulanmayanlar

- **Otomatik güncelleme akışı** gerçek bir sistemde hiç çalıştırılmadan yayımlandı (yalnızca birim testleri ve yapay süreçlerle denendi: kurulum anı kararları, hazırlama/bildirim dosyası, işlem günlüğü ve geri alma, devir). "Onaylandı", yeni sürümün denetleyicisinin çalıştığı demektir; motorunun çalıştığı anlamına gelmez. Otomatik güncelleme açıkken kod imzası olmayan bir sürüm tık beklemeden kurulur; kapatmak için `AutoUpdate=0`.
- **Yalnızca sahte girdilerle sınananlar:** IPv6 (yapay paketler, fuzz, `--check-args`; gerçek IPv6 hattında denenmedi), 1500 baytı aşan büyük ilk segmentler (gerçek hatta görülmedi, 2.0.2'deki ölçümde en büyük 1412 bayttı), tlsrec'in kayıplı/sırası bozuk hatlardaki davranışı (model ve birim testleri), `Length field differs` durumu (gerçek bir çalışmada ne sıklıkla görüldüğü bilinmiyor).
- **Pencereli denemesi yapılmayanlar:** anahtar ve sekme tıklamalarının gönderilmesine (modal kutu açılırken denetimin boş bölgesi sorunu) ilişkin son düzeltme yalnızca derleme ve kod incelemesiyle doğrulandı; pencereli denemeleri ertelendi.
- **CI iş akışları** (fuzz, CodeQL, cppcheck, reproducible) ilk kez bu sürümde çalıştı. İlk koşu GCC'ye özgü uyarılar, bir fuzz sözlüğü satırı, cppcheck bastırma dosyasının biçimi ve yönetici olarak koşan bir test yüzünden başarısız oldu; düzeltildikten sonra geçti (`reproducible` dahil: iki derleme birebir aynı). Gerekçesiyle kapatılanlar: CodeQL'in iki sorgusu (`cpp/path-injection`, `cpp/world-writable-file-creation`: yönetici olarak çalışan programın kendi komut satırı ve Windows'ta olmayan dosya kipleri; `.github/codeql/codeql-config.yml`) ve cppcheck'in bir dosyadaki bellek sızıntısı bildirimi (bellek okuyucu iş parçacığına devredilir; `.github/cppcheck-suppressions.txt`). Kapatılan bir sorgu, ileride aynı türden gerçek bir hatayı da gizler. `attest` işi yalnızca yayından sonra çalışır.
- **İlk açılışta sıra değişebilir:** 2.0.2'de öğrenilmiş ağlarda `w=` (çalışan profil) yoktur; 2.1.0 bu ağlarda çalışan profil olmadan sıralar. İki profilden biri belirgin biçimde daha hızlıysa ilk açılışta sıra değişebilir (sonra çalışan profil sabit kalır).
- **Hibrit DNS yan etkisi:** var olmayan adı kendisi bir adresle yanıtlayan bir ISS'te, o adres engel listesinde değilse sorulan DNS'in cevabı kazanır ve tarayıcı hata yerine ISS'in sayfasını gösterebilir; sorulan DNS hiç cevap vermiyorsa var olmayan adların hata cevabı 250 ms–1 s gecikir. `DnsHybrid=0` bunu kapatır (ama bu durumda ağın DNS'i hiç sorulmaz).
- **TLS kaydı bölme profillerinde yeniden gönderme:** bölünmüş ClientHello'nun yeniden gönderilen kopyası yeniden kurulur ve yeni bir sahte paket olmadan gönderilir; gerçek bir filtrenin bunu nasıl karşıladığı ölçülmedi (Superonline için tasarlanan bu profiller diğer hatlarda denenmedi).
- **`packets` sayacı** 2.0.2 ile karşılaştırılamaz (yukarıya bakın).
- IP adresinden engellenen siteler (ve Türkiye'ye hizmet vermeyen siteler) VPN olmadan açılamaz; site kontrolü bunu söyler.
- Ev modemi, ISS'nin DNS cevaplarını olduğu gibi ilettiği için, bir ISS özel bir adresle sahte cevap verirse ve o adres engel listesinde değilse cevap geçer.
- Tarayıcı DoH kullanıyorsa ve ClientHello iki pakete bölünüyorsa ödeme koruması uygulanmayabilir (ölçülmedi).
- Dosyalar kod imzalı değildir. Güncelleme denetimleri bozuk ya da yolda değiştirilmiş indirmeyi yakalar; GitHub hesabının kendisinin ele geçirilmesine karşı koruma sağlamaz.
- ARM işlemcili Windows desteklenmez (WinDivert'in ARM64 sürücüsü yoktur). Windows hizmeti olarak değil, oturum açılışında görev olarak çalışır.
- WinDivert sürücüsü bazı antivirüslerde "WinDivert/RiskTool" olarak işaretlenir; bu, WinDivert kullanan her araçta görülen bir yanlış alarmdır.
- Windows 7/8.1 ve Türk Telekom dışındaki operatörler bu sürümde denenmedi.
