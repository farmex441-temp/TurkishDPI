## TurkishDPI 3.0.0

Yayım tarihi: 11 Aralık 2026. Bu sürümün kodu, 8 Aralık 2026'da yayımlanan ikinci ön sürümle (v2.99.0-rc2) aynıdır; ondan sonra yalnızca sürüm numarası, test araçları ve belgeler değişti. Ondan önce iki ön sürüm çıktı: v2.99.0-rc1 (7 Aralık 2026) ve v2.99.0-rc2 (8 Aralık 2026).

Bu sürüm yeni bir pencere ve daha temkinli bir denetleyici getirir: tek bakışta durum gösteren ana ekran, ayrı Site kontrolü ve Sitelerim sayfaları, süreli duraklatma, okul ve iş yeri ağlarını tanıyıp orada durma, kimliksiz bir tanı raporu ve öğrenmede bir dizi düzeltme. Yeni bir engel aşma tekniği içermez.

Ayrı bir 2.2.0 sürümü çıkmadı: 2.2.0 için yazılan değişiklikler (okul/iş ağı tanısı, tanı raporu, öğrenme ve denetleyici düzeltmeleri, daha erken koruma) bu sürümün içindedir.

**İndirme:** aşağıdaki `TurkishDPI-v3.0.0-x64.zip` (64 bit Windows, önerilen) ya da `TurkishDPI-v3.0.0-x86.zip` (32 bit). Zip'in tamamını bir klasöre çıkarın ve `TurkishDPI.exe`'yi çalıştırın. Dosyalar kod imzalı değildir; Windows SmartScreen uyarı gösterebilir. İndirmenizi `SHA256SUMS.txt` ile doğrulayabilirsiniz (`certutil -hashfile <zip> SHA256`). Dosya boyutları: ikinci ön sürümün CI derlemesinde x64 exe 1.280.859 bayt, x86 exe 1.364.293 bayt, x64 zip 579.834 bayt, x86 zip 650.480 bayt idi; 3.0.0'ın dosyaları birkaç bayt farklı olabilir (kesin değerler sürüm sayfasında). Karşılaştırma için: 2.1.0'ın x64 exe'si 1.158.531 bayttı.

**2.1.0 kullanıyorsanız:** otomatik güncelleme açıksa (varsayılan) 2.1.0 yeni sürümü kendisi indirir ve uygun bir anda kurar; kapalıysa pencerede **Güncelle →** düğmesine basın. Ayarlarınız ve öğrenilen bilgiler korunur; 2.1.0'ın site kontrolüyle eklediği siteler "Sitelerim"e geçer.

**Güncellemenin provası:** 11 Aralık 2026'da güncelleme bir deneme deposunda prova edildi (yayımlanmış 2.1.0 exe'si; karşısında 3.0 kodundan derlenmiş, 2.98.x etiketli deneme sürümleri): 2.1.0 **Güncelle** düğmesiyle tek tıkla güncellendi; otomatik (tıklamasız) yol da geçti: sürüm tıklama olmadan indirildi ve doğrulandı, kullanıcı ekrandayken kurulmadı, bir sonraki açılışta motor başlamadan kuruldu. İki yolda da yeni exe sürüm dosyasıyla bayt bayt aynıydı ve koruma yeniden etkin oldu. Kendini doğrulamayan (bilerek bozuk) bir deneme sürümünde 2.1.0 90 saniye sonra eski sürüme döndü ve ikinci başarısız denemeden sonra o sürümü bir daha kurmadı; bu senaryoda dönüşten hemen sonraki exe özeti denetimi test betiğinin okuma hatası yüzünden yapılamadı (senaryonun sonundaki denetim exe'nin 2.1.0 olduğunu gösterdi; betik düzeltildi, senaryo yeniden koşmadı). Prova edilmeyenler: 3.0 kodunun güncellemeyi alan taraf olduğu yollar (3.0'dan sonraki sürüme geçiş, 3.0 koduyla geri dönüş, süreli duraklatma sırasında güncelleme, engellenen sürümden sonra toparlanma) ve gerçek 3.0.0 dosyalarına geçişin kendisi.

**Ön sürüm (v2.99.0-rc1 ya da v2.99.0-rc2) kullanıyorsanız:** ön sürüm 3.0.0'ı daha yeni sayar ve ona güncellenir (numarası bu yüzden 2.99.0'dır); bu geçiş denenmedi.

### Kullanıcıya görünen değişiklikler

**Yeni pencere**
- Sekme yoktur. Ana ekran durumu bir başlık ve bir cümleyle söyler ("Koruma açık", "Kısmen çalışıyor", "Duraklatıldı", "İnternet yok", "Bu ağda kapalı", "Sürücü yüklenemedi"…), o anda yapılabilecek bir ya da iki düğme ve varsa bir bildirim gösterir; altta *Duraklat / Devam et* ve *Ayrıntılar*, sağ üstte *Ayarlar* vardır. Diğer sayfalar üstüne açılır, *Geri* ile kapanır.
- **Ayrıntılar** kaydırılan tek sayfadır: bildirimler, yöntem seçimi (*Otomatik (önerilen)* ya da tek bir yöntem), DNS, *Yeniden tara*, denenen siteler, *Site kontrolü* ve *Günlüğü aç*.
- **Site kontrolü** kendi sayfasıdır (Ctrl+K ya da tepsi menüsü de açar): engelin türünü söyler (DNS, SNI/TLS, IP, ad yok, sertifika), aşılabiliyorsa yöntemi kendisi bulur. Süren arama *İptal*, Esc ya da geri ile durur; o zaman önceki durum geri konur ve aramadan hiçbir şey kaydedilmez.
- **Sitelerim:** site kontrolünün eklediği siteler ayrı tutulur ve çöp kutusu düğmesiyle silinebilir. Bir yöntemin çalışıp çalışmadığına yalnızca yerleşik test siteleri karar verir; sizin siteleriniz denenir ve gösterilir ama kararı değiştirmez.
- **Ayarlar:** Sitelerim, *Banka sitelerine dokunma* (ödeme koruması), *Windows açılışında başlat*, *Otomatik güncelle*, *Tanı raporu*, *Antivirüs yardımı*, sürüm satırı (*Denetle* / *Güncelle* / *Şimdi kur* / *Yeniden dene*), *Kaldır…* ve *Çıkış*. Pencerede ini dosyasını açan düğme artık yoktur.
- **Kaldır…** önce bir onay sayfası açar: neyin silineceği, indirdiğiniz klasörün kalacağı ve WinDivert sürücü hizmetini başka programların da (ör. başka DPI araçları) kullanıyor olabileceği yazar; odak *Vazgeç*'tedir, *Kaldır* kısa bir süre sonra etkinleşir.
- **Tepsi menüsü:** *Aç*, *Duraklat* ve **1 saat duraklat** (ya da *Devam et*), *Bir siteyi kontrol et…*, *Çıkış*; süreli duraklatmada devam saati menüde ve simgenin ipucunda yazar. *Yeniden tara* ve *Güncellemeleri denetle* menüden kalktı (Ayrıntılar'da ve Ayarlar'dadır).
- **Klavye ve görünüm:** Tab, Boşluk, Enter; Esc ve Alt+Sol bir önceki sayfaya döner; Ctrl+K Site kontrolü, Ctrl+, Ayarlar; Ayrıntılar'da F5 yeniden tarar. Açık tema Windows ayarını izler; yüksek karşıtlık her zaman önceliklidir; sade geçiş animasyonları. Sayfalardaki yazılar ekran okuyucular için görünmez metinlere de yazılır.
- **Sessiz açılış:** Windows açılışında (`--tray`) pencerenin içeriği ilk gösterime kadar kurulmaz.
- Tepsi simgesi ve rapor penceresi ekran ölçeği (DPI) değişimini izler.

**Davranış**
- **Daha erken koruma:** bilinen ağda internet denetimi motorla aynı anda yapılır; bağdaştırıcı kapalıysa hiç bağlantı denenmeden beklenir.
- **Okul ve iş yeri ağları:** bağlantıları kendisi denetleyen bir ağda TurkishDPI bunu söyler ve durur ("Bu ağda kapalı"); bilgisayarda hiçbir şeyi değiştirmez (sertifika kurmaz, proxy ayarına dokunmaz). Karar iki ayrı denetimin aynı sonucu vermesini ister; yanlışsa *Yine de çalıştır* bu ağ için bir kez sorulur ve hatırlanır. Giriş sayfası isteyen ağ ("Giriş gerekiyor") ve yanlış bilgisayar saati ("Saat yanlış") ayrıca söylenir.
- **Açılamayan test siteleri:** bir test sitesi bu ağda hiç açılamıyorsa (adresine bağlanılamıyor ya da adı yok) değerlendirmeden çıkarılır ve aralıklarla yeniden denenir; hiçbiri açılamıyorsa pencere "Koruma açık" yerine "Doğrulanamıyor" der.
- **Öğrenme:** güvenilirlik deneme sayısını da hesaba katan temkinli bir puanla ölçülür; sürekli başarısız olan yöntem geri gelmez; saat ileri atlarsa öğrenilenler silinmez; hızlı başlangıcın başarısı günde en çok bir kez sayılır; bağlantı yokken ve ağ değişirken kayıt yazılmaz.
- **Tanı raporu:** *Ayarlar → Tanı raporu → Göster*; adres, site adı ya da kişisel bilgi içermeyen kısa bir özet. Program onu hiçbir yere göndermez; yalnızca siz **Panoya kopyala**'ya basarsanız panoya gider.
- **Güncelleme günlüğü:** yarım kalan bir güncellemenin onarımı yalnızca işlemin kendi dosyalarına dokunur (dosya kimliği ve içerik özetiyle denetlenir).
- Denetleyicide çok sayıda düzeltme: başlatma sırasında ağ değişimi, boşta denetim, kısmi kipten çıkış, izleme zamanlayıcısı, site kontrolünün komutlarla kesilmesi.

**İlk ön sürümden (v2.99.0-rc1) sonra yapılanlar** (7-8 Aralık 2026; v2.99.0-rc2 ile yayımlandı)
- "Filter activated" deyip hemen kapanan bir motor artık başlatılamamış sayılmaz; kapanışı olağan çökme yolundan geçer (önceden yönteme yanlışlıkla başarısızlık yazılabiliyordu; ön sürümün CI turunda zamanlamaya bağlı düşen test buydu).
- Nöbetçinin "İnternet yok" kararı da ağ türü tanısını çalıştırır; böylece sonradan denetlemeye başlayan bir ağda "Bu ağda kapalı", giriş sayfası ve saat açıklamaları görünür.
- "Bu ağda kapalı" metinleri, aynı kararın bilgisayardaki bir güvenlik/filtre programından da gelebileceğini söyler; *Yine de çalıştır* sorusu orada çalıştırmanın ne demek olduğunu açıklar.
- Tanı raporu: "IPv6 yolu" (yalnızca yerel bir yol sorgusu, ağa bir şey gönderilmez) ve sahte DNS alanı dolduruldu; hiç ölçülmeyen sağlayıcı ve gecikme satırları kaldırıldı; 0 sekme uzaklıktaki sahte RST "yakın" sayılır.
- Kaldırma sayfası WinDivert sürücü hizmetinin paylaşıldığını söyler.
- Pencerede beş düzeltme (hata avında bulundu, önizleme kipinde yeniden üretildi): kaldırma onay sayfasına geri dönüldüğünde odak hep *Vazgeç*'tedir (önceden *Kaldır*'da kalabiliyordu); sayfayı değiştiren bir çift ya da üçlü tıklamanın sonraki basışları yeni sayfada bir şey açmaz; basılı tutulan Esc ve Alt+Sol yalnızca bir sayfa geri gider; onay kutusu açıkken gelen tanı raporu kutu kapanınca açılır; kutu açılmadan önce yapılmış bir tıklama kutunun içinde çalışmaz (ödeme koruması anahtarına iki hızlı tıklama artık tek soru sorar). Gerçek uygulamada, gerçek fare, tuş tekrarı, dokunmatik ekran ya da ekran okuyucuyla denenmedi.
- Motor işlemi hiç başlatılamadığında (ör. antivirüs exe'yi engellediğinde) ana ekran artık "Koruma başlatılamadı" der, altında Windows hata numarasını ve antivirüs ipucunu gösterir, *Yeniden dene* düğmesi sunar (önceden yalnızca "Koruma durdu / Koruma beklenmedik biçimde kapandı." yazıyordu, neden görünmüyordu). Önizleme kipinde ve birim testlerinde denendi; gerçek bir engellemede denenmedi.
- Exe küçüldü: CI'ın derlediği x64 exe v2.99.0-rc1'de 1.542.136 bayttı, bu değişikliklerden sonra 1.280.859 bayt (ikinci ön sürümün CI derlemesi; 3.0.0'da birkaç bayt farklı olabilir; v2.1.0: 1.158.531; x86: 1.364.293). Üç değişiklik: simge tablosundan yalnızca işlev başına üretilen bölüm adları (`.text$…`, `.xdata$…`, `.pdata$…`) siliniyor - işlev ve değişken adlarının hepsi yerinde kalıyor, derleme bunu kendisi denetliyor; pencere kodu `-Os` ile derleniyor; motorun durum satırı `sscanf` yerine küçük bir ayrıştırıcıyla okunuyor (bozuk satırlara karşı daha katı). Gizleme, paketleme ya da simge tablosunun tümünü silme yok.

### Teknik değişiklikler

- Motor: yinelenen DNS sorusu kendi kaydını korur; parçalanmış IPv4 UDP yanıtları DNS yoluna girmez; TLS kaydı bölmede sahte paket denetimi; `STATS` sayaçları işaretsiz; RST'yi uyduran engelleyicinin uzaklığı için not satırı.
- Ağ türü tanısı (`netkind`, `netgate`): yalnızca bir başarısızlıktan sonra en çok beş bağlantı (Microsoft'un bağlantı denetim adresi ve üç kontrol sitesi) ve bu üç ad için ağın DNS'ine birer soru; sertifikalara yalnızca bakılır; proxy ayarı yalnızca okunur, otomatik proxy betiği indirilmez ve çalıştırılmaz.
- Günlükte yapılandırılmış `EV` satırları (yalnızca kod ve sayı; site adı, adres, ağ kimliği yok).
- Yeni pencere `docs/design/V3-SPEC.md`'ye göre, saf ve birim testli sayfa modelleriyle (`uihome`, `uidetails`, `uisettings`, `uisite`, `traypolicy`); renk ve ölçüler `docs/design/tokens.json`'dan üretilir.
- Komut satırı seçenekleri açılışın en başında denetlenir; tanınmayan bir seçenekle program başlamaz.
- Sistem kitaplıkları yine yalnızca System32'den yüklenir (yeni: sertifika zinciri için crypt32, ekran okuyucu için oleacc).
- 38 birim testi (2.1.0'da 26), 10 fuzz hedefi.

### Ne denendi, ne denenmedi

**Yönetici izniyle, gerçek uygulama olarak** (7 Aralık 2026, geliştiricinin bilgisayarı: Windows 11, Türk Telekom, Ethernet; bu sürümün kaynak kodunun 2.0.99 etiketli yerel derlemeleri, kurulu 2.1.0 her koşudan sonra eksiksiz geri kondu). İki uçtan uca koşu yapıldı; ilkinde test takımının iki kusuru bulundu, ikincisinde 14 adımın 14'ü geçti:
- `--selftest` x64 ve x86: engelli test siteleri 3/3, ödeme siteleri dokunulmadan geçti, motorun eklediği gecikme -6 / +2 ms.
- Sessiz açılış: koruma 862 ms'de açık; pencere ilk gösterilmeden önce 4,1 MB özel bellek.
- Pencere gezintisi (fare ve klavye), iki site kontrolü ve iptali, Sitelerim'den silme, tepsi menüsünün bütün komutları, pencereden ve tepsiden duraklat / devam et (motor gerçekten durup hızlı yoldan geri geliyor), süreli duraklatmanın menü ve ipucu metinleri, ödeme koruması ve açılışta başlat anahtarları, tanı raporu, çıkış.
- rc1'den sonra birleşen düzeltmeler bu koşulardan sonradır: birim testleri ve inceleme ile denetlendi, yönetici izniyle çalıştırılmadı.

**Ön sürüm v2.99.0-rc1'in yayımlanan dosyalarında** (7 Aralık 2026): iki zip `SHA256SUMS.txt` ile uyuşuyor; içlerindeki WinDivert dosyaları sabitlenen 2.2.2-A dosyalarıyla bayt bayt aynı; iki exe'nin dosya sürümü 2.99.0 ve önizleme kipinde çiziliyor; CI'ın bütün işleri geçti (bir test bir kez zamanlamaya bağlı düştü, nedeni sonra düzeltildi); yerel Windows Defender taraması (2026-12-07 imzaları, gerçek zamanlı koruma açık) tehdit bulmadı. rc1'in yayımlanan dosyaları yönetici izniyle çalıştırılmadı.

**Kod üzerinde** (7 Aralık 2026 gecesi): 2.1.0'dan beri değişen her şey için dört bağımsız hata avı (denetleyici; pencere; güncelleme/sistem; motor/DNS/ağ türü), her bulgu ikinci bir mühendisçe denetlendi. Güncelleme avı 2.1.0 → 3.0.0 devrinde bir uyumsuzluk bulmadı (devrin çekirdeği 2.1.0 ile aynı; yeni seçenek denetimi 2.1.0'ın yazdığı her komut satırını kabul ediyor).

**Yayımlanmış dosyalarla** (11 Aralık 2026; ikinci ön sürüm v2.99.0-rc2'nin GitHub'daki zip'leri, 3.0.0'ın kodu onunla aynıdır; aynı bilgisayar, yönetici izniyle, gerçek uygulama olarak):
- Tam koşuda 18 adımın 16'sı geçti (428 denetim). Düşen iki adım test betiğinin hatasıydı: betik eski sürümün kart yazılarını bekliyordu ve bir düğmeye, önde başka bir program varken basmıştı. Betik düzeltildikten sonra aynı gün aynı dosyalarla geçtiler (site kontrolü 3 koşunun 3'ünde).
- `--selftest` x64: geçti, engelli hedefler 3/3, ortalama 164 ms, ödeme siteleri dokunulmadan (excluded=3), motor açıkken 81 ms / kapalıyken 91 ms. x86: geçti, 3/3, 111 ms, 63 / 67 ms.
- Sessiz açılış, pencere gezintisi, duraklat / devam et, ayarlar, tanı raporu, çıkış, 32 bit pencere. 1 dakikalık süreli duraklatma kendiliğinden bitti ve motor geri geldi.
- Site kontrolü: olmayan bir adres için "Adres bulunamadı", sunucusuna ulaşılamayan bir adres için "Bu engel aşılamıyor" kartı çıktı (ikisinde de yöntem araması yapılmadı, olması gerektiği gibi); Sitelerim'den silme çalıştı.
- Bellek (x64, pencere kapalı, 60 saniye boşta): uygulama 8,55 MB özel / 5 MB çalışma kümesi; motor 2,77 MB özel / 9,63 MB çalışma kümesi.
- Her koşudan sonra kurulu 2.1.0 değişmeden geri kondu.

**Yukarıdaki koşularda ve ön sürüm dosyalarında denenmeyenler:**
- Ağ değişimi (Wi-Fi değiştirme, uykudan dönüş), gerçek bir okul, iş yeri ya da otel ağı, HTTPS taraması yapan antivirüsler.
- Yöntem araması gerektiren site kontrolü (deneme sitesi çalışan yöntemle zaten açıldı), ekran ölçeği değişimi, fare tekerleği ve canlı tema değişimi.
- 2.1.0'dan ve ön sürümden gerçek 3.0.0 dosyalarına güncelleme (güncelleme yalnızca deneme deposunda prova edildi, yukarıdaki *Güncellemenin provası*); 3.0 kodunun güncellemeyi aldığı yollar (sonraki sürüme geçiş, geri dönüş, duraklatma sırasında güncelleme, toparlanma); kaldırma (yalnızca onay sayfasından geri dönüş denendi).
- IPv6 hattı, Türk Telekom dışındaki sağlayıcılar, Windows 7/8.1, ekran okuyucu (Ekran Okuyucusu/NVDA).

### Bilinen sınırlamalar

- Bilgisayara kurulu, TurkishDPI'ın tanımadığı bir HTTPS filtreleme ya da ebeveyn denetimi programı, bir bağlantı kesintisinden sonra "Bu ağda kapalı" kararına yol açabilir; *Yine de çalıştır* bu ağ için bir kez sorulur ve hatırlanır.
- Bekçi her denetimden önce Windows'un bütün DNS önbelleğini boşaltır (varsayılan 10 dakikalık aralıkta günde yaklaşık 144 kez); bunun 3.1.0'da değişmesi planlanıyor.
- Bozuk bir IPv6 yolu olan hatta, tarayıcılar çalışsa bile TurkishDPI'ın bağlantı denetimleri zaman aşımına uğrayıp "İnternet yok" diyebilir (2.1.0'da da böyleydi).
- Ağ türü tanısındaki DNS soruları 5 saniyelik süre sınırının dışındadır: hiç cevap vermeyen bir DNS tanıyı onlarca saniye uzatabilir (bir komut onu keser).
- IP adresinden engellenen siteler (ve Türkiye'ye hizmet vermeyen siteler) VPN olmadan açılamaz; site kontrolü bunu söyler.
- Tarayıcı DoH kullanıyorsa ve ClientHello iki pakete bölünüyorsa ödeme koruması uygulanmayabilir (ölçülmedi).
- Dosyalar kod imzalı değildir. Güncelleme denetimleri bozuk ya da yolda değiştirilmiş indirmeyi yakalar; GitHub hesabının kendisinin ele geçirilmesine karşı koruma sağlamaz; otomatik güncelleme açıkken öyle bir sürüm tık beklemeden kurulurdu.
- WinDivert sürücüsü bazı antivirüslerde "WinDivert/RiskTool" olarak işaretlenir; bu, WinDivert kullanan her araçta görülen bir yanlış alarmdır.
- ARM işlemcili Windows desteklenmez (WinDivert'in ARM64 sürücüsü yoktur). Windows hizmeti olarak değil, oturum açılışında görev olarak çalışır.
- Windows 7/8.1 ve Türk Telekom dışındaki sağlayıcılar bu sürümde denenmedi.
