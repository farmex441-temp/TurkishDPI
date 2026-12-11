<div align="center">
  <img src="assets/logo.png" width="140" alt="TurkishDPI logo"/>

# TurkishDPI

**Akıllı DPI kalkanı – tek tıkla, VPN'siz, hız kaybı olmadan.**
</div>

[![Build](https://github.com/farmex441-temp/TurkishDPI/actions/workflows/build.yml/badge.svg)](https://github.com/farmex441-temp/TurkishDPI/actions/workflows/build.yml)
[![License](https://img.shields.io/badge/License-Apache%202.0-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows%207%2B-0078D6?logo=windows)](#)

**TurkishDPI**, Türkiye'deki internet servis sağlayıcılarının Derin Paket İnceleme (DPI) ve DNS engellerini **VPN'siz**, **hız kaybı olmadan** ve **tamamen otomatik** olarak aşmanızı sağlayan küçük bir Windows uygulamasıdır.

Sürüm 2.0'dan itibaren **kendi paket motorunu** kullanır: motorun IPv4 paket yolu ve yardımcıları açık kaynak [Shroudly](https://github.com/umutxyp/Shroudly) çekirdeğinden (MIT) alınmıştır; DNS yönlendirmesi, IPv6, ödeme koruması, otomatik profil seçimi ve arayüz TurkishDPI'ındır. (1.x sürümleri GoodbyeDPI tabanlı bir motor kullanıyordu; 2.0'da o koddan hiçbir şey kalmadı.)

## Öne çıkanlar

- **Kendi arayüzü:** Tek pencerelik sade uygulama ve tepsi simgesi (yeşil: aktif, mavi: taranıyor, gri: duraklatıldı / beklemede / bağlantı yok / bu ağda kapalı, turuncu "!": kısmen çalışıyor, kırmızı "x": hata). 3.0.0'da pencerede sekme yoktur: ana ekran durumu tek cümleyle söyler; Ayrıntılar, Ayarlar, Site kontrolü ve Sitelerim üstüne açılan sayfalardır; açık/koyu tema Windows'u izler (bkz. [3.0.0'da pencere](#300da-pencere)). (2.1.0'da koyu temalı, sekmeli bir pencere vardı: büyük Duraklat düğmesi, canlı durum, gecikme ve test siteleri.)
- **Akıllı motor:** Her ağı (modem/Wi-Fi) ayrı tanır ve o ağda hangi profilin ne kadar başarılı ve hızlı olduğunu **öğrenir**. Bilinen bir ağa bağlandığınızda doğru profili ilk denemede seçer; yeni bir ağda en hızlı çalışanı ölçerek bulur. ISS engeli değiştirirse eski bilgiyi yavaşça unutup yeniden öğrenir (sonuçların ağırlığı 14 günde yarıya iner; bir profil denenmişse hiçbir zaman "hiç denenmedi" sayılmaz). Birbirine yakın iki profil arasında gürültüyle sık sık değişmez: çalışan profilin yerini yalnızca belirgin biçimde (%20'den fazla) daha hızlı ya da belirgin biçimde daha güvenilir olan alır. **3.0.0'da:** güvenilirlik, deneme sayısını da hesaba katan temkinli bir puanla ölçülür (bir kez çalışmış bir profil, yirmi kez çalışmış olanın önüne geçmez); sürekli başarısız olan bir profil "çalışıyor" sayılmaktan çıkar ve uzun süre kullanılmasa da geri gelmez; bilgisayarın saati ileri atlarsa öğrenilenler bir anda silinmez; hızlı başlangıcın başarısı günde en çok bir kez sayılır, böylece her açılış aynı profili yapay olarak öne itmez.
- **Hızlı başlangıç (2.1.0):** Öğrenmenin oturduğu bilinen bir ağda (başarılı bir profil, birden çok denenmiş profil, o ağın DNS tercihi) tarama yapılmaz: öğrenilmiş profil ve DNS hemen başlatılır, tek bir bağlantı turuyla doğrulanır. DNS ölçümü ve başlangıç görevi denetimi koruma açıldıktan sonra yapılır. Doğrulama başarısız olursa her zamanki tam tarama çalışır. Yeni ağda, elle (Otomatik kapalı) seçimde ve `--selftest`'te tam tarama yapılır. Geliştiricinin hattında günlüğe süreleriyle yazılmış sekiz açılışta (altısı yayımlanmış 2.1.0, ikisi deneme derlemesi; günlük 7 Aralık 2026'da okundu) koruma ortanca 1,1 saniyede (0,9–1,3 sn) açıktı.
- **Daha erken koruma (3.0.0):** Bilinen bir ağda internet denetimi artık motorun başlamasını beklemez, motor başlarken aynı anda yapılır. Bu denetim başarısız olursa program hemen "İnternet yok" demez: motoru durdurup bağlantıyı onsuz bir kez daha dener; bağlantı varsa yöntemi her zamanki gibi başlatıp doğrular. Bilgisayarın hiç ağ bağlantısı yoksa (bağdaştırıcı kapalı) hiç bağlantı denemeden beklemeye geçer. 3.0.0'ın yerel derlemesiyle yapılan iki yönetici izinli denemede sessiz açılışta koruma 899 ve 862 ms'de açıktı (tek tek ölçümler; 2.1.0 ile düzenli bir karşılaştırma yapılmadı).
- **Anında yanıt (2.1.0):** Duraklat, çıkış, yeniden tara ve site kontrolü, taramanın ortasında bile yaklaşık bir saniye içinde yanıtlanır: sürmekte olan bağlantı testleri iptal edilir ve iptal edilen bir test hiçbir şey öğretmez. Bir düğmeye bastığınızda işlem bitene kadar pencere bekleme geri bildirimi gösterir.
- **Site testi ve onarımı:** Açılmayan bir siteyi yazın; TurkishDPI önce engelin türünü ayırır (DNS engeli, SNI/TLS engeli, IP engeli ya da sunucu kapalı, alan adı yok). DPI ile aşılabilen bir engelse o siteyi açan profili kendisi bulur ve siteyi izleme listesine ekler; aşılamıyorsa bunu açıkça söyler. 3.0.0'da sitenin güvenli bağlantısı (sertifikası) reddedildiyse bu ayrıca söylenir.
- **Sizin siteleriniz ve test siteleri (3.0.0):** Site kontrolünün eklediği siteler artık ayrı tutulur (ini'de `Sites=`). Bir yöntemin çalışıp çalışmadığına yalnızca yerleşik test siteleri (discord.com, www.roblox.com, www.wattpad.com) karar verir; sizin siteleriniz denenir ve pencerede listenin sonunda gösterilir, ama açılmamaları yöntem seçimini değiştirmez. "Açılan siteler x / n" sayısı da yalnızca yerleşik test sitelerini sayar. Böylece kapanmış ya da IP'den engellenmiş bir siteyi eklemek, koruma çalışırken programı "kısmen çalışıyor"a düşürmez. Listede test siteleriyle birlikte en çok 8 site olur. 2.1.0'da pencerede site silme düğmesi yoktur; silmek için bkz. [Ayarlar](#ayarlar). 3.0.0'da *Ayarlar → Sitelerim* sayfasında eklediğiniz her sitenin yanında bir **Kaldır** (çöp kutusu) düğmesi vardır; bkz. [3.0.0'da pencere](#300da-pencere).
- **Tanı raporu (3.0.0):** *Ayarlar → Tanı raporu → Göster*, programın bu ağda ne gördüğünü özetleyen kısa bir metin açar (sürüm, Windows sürümü, durum, ağ türü kararı ve dayandığı evet/hayır gözlemleri, bu ağdaki yöntemlerin sonuçları, ayarlar; sayılar ve süreler kaba aralıklar olarak). Metinde adres, site adı ya da kişisel bilgi yoktur: ağ adı, kullanıcı ya da bilgisayar adı ve tarih de yer almaz; metin yalnızca sayılardan ve programın içindeki sabit listelerden (ör. tanınan bir güvenlik yazılımının adı) üretilir. Program metni hiçbir yere göndermez ve diske yazmaz: **Panoya kopyala** düğmesine siz basarsanız panoya kopyalanır, ister geliştiriciye gönderirsiniz, ister göndermezsiniz.
- **Şifreli DNS ölçümü (3.1.0):** Bir ağda tarama bitip koruma çalışır durumdayken TurkishDPI, Cloudflare (1.1.1.1) ve Google'ın (8.8.8.8) şifreli DNS (DoH) hizmetine birer sorgu gönderir: ağ başına günde bir kez; zaman aşımında ya da yarıda kesilirse bir saat sonra yeniden denenir. Sorulan ad her zaman `discord.com`'dur; ziyaret ettiğiniz sitelerle ilgili hiçbir bilgi gönderilmez. Bu iki şirket bilgisayarınızın genel IP adresini, bu sabit adı ve bağlantının olağan teknik ayrıntılarını (zaman, TLS bilgileri) görür; internet sağlayıcınız 1.1.1.1 ve 8.8.8.8'e iki şifreli bağlantı kurulduğunu görür. Sonuç ("şifreli DNS bu ağda çalışıyor mu") yalnızca bilgisayarınızda, tanı raporunda durur; siz kopyalayıp göndermedikçe hiçbir yere gitmez. TurkishDPI'ın kapandığı, ağ türünü henüz denetlediği ya da sizin "Yine de çalıştır" dediğiniz ağlarda, giriş sayfası ya da saat uyarısı varken, Qustodio, Net Nanny ya da AdGuard görüldüğünde (bunlar yalnızca bu oturumda ağ türü denetimi yapıldıysa tanınır), duraklatılmışken ya da koruma çalışmıyorken, ağ kimliği bilinmiyorsa, internet yolu yoksa ve `--selftest` sırasında ölçüm yapılmaz. Kapatmak için `TurkishDPI.ini` dosyasına `DohMeasure=0` yazın (bkz. [Ayarlar](#ayarlar)). Gerçek bir hatta, uygulamanın içinden henüz denenmedi.
- **Pencereyi açınca denetim (3.1.0):** Pencereyi gösterdiğinizde (tepsi simgesinden ya da menüsünden, ikinci başlatmayla) sıradaki bekçi denetimi öne çekilir; bu ek bir denetim değil, zamanlanmış denetimin kendisidir. Duraklatılmışken, bir başlatma ya da ağ değişimi beklerken, başka bir programla çakışma sorusu açıkken, "Bu ağda kapalı" durumundayken, durum "çalışıyor", "kısmen" ya da "beklemede" değilken, son denetim 2 dakikadan yeniyse, zamanlanmış denetime 30 saniyeden az kalmışsa ya da en son öne çekilen denetimden beri bir denetim aralığı geçmediyse çekilmez; görev çubuğundan ya da Alt-Tab ile öne getirmek bunu tetiklemez. "Beklemede" durumunda denetim aralığı en çok 3 dakikadır (bkz. [Nasıl çalışır?](#nasıl-çalışır)). Gerçek bir hatta henüz denenmedi.
- **Bekçide düzeltmeler (3.1.0):** Bekçi artık her denetimde Windows'un bütün DNS önbelleğini değil, yalnızca denetlediği adları boşaltır. Denetim art arda iki kez başarısız olur ve kontrol siteleri de açılmazsa program hemen "İnternet yok" demez: pencere "Yeniden başlatılıyor…" der, motoru durdurur ve kontrol sitelerini onsuz bir kez daha dener; açılıyorlarsa yeniden tarar, açılmıyorlarsa "İnternet yok" der. Ağ türü tanısındaki DNS soruları artık 5 saniyelik süre sınırının içindedir. Gerçek bir hatta henüz denenmedi.
- **Okul ve iş yeri ağları (3.0.0):** Bağlantıları kendisi denetleyen bir ağda TurkishDPI çalışmaz, bunu söyler ve durur; ayrıntı: [Okulda ya da iş yerinde neden açılmıyor?](#okulda-ya-da-iş-yerinde-neden-açılmıyor)
- **Ödeme koruması:** 100'den fazla banka, kart, 3D Secure ve ödeme sistemi alan adının (Garanti, İş Bankası, Akbank, Ziraat, Papara, iyzico, PayTR, PayPal, Stripe, Visa, Mastercard…) trafiğine **hiç dokunulmaz**. Böylece ödeme ve 3D Secure adımları etkilenmez. Karar, bağlantıda görünen sunucu adına göre verilir; DNS cevaplarından öğrenilen bir adres, yalnızca pakette sunucu adı yoksa ya da ad bilinen bir ECH genel adıysa (`cloudflare-ech.com`) belirleyicidir. Böylece ödeme sitesiyle aynı CDN adresini paylaşan engelli bir site (eskiden 2 saate kadar) dokunulmadan kalmaz. Motoru elle çalıştırırsanız (`TurkishDPI.exe --engine --exclude dosya.txt`; dosyada her satırda bir alan adı, `#` ile başlayan kısım yorumdur; satır sonu LF, CRLF ya da CR, başta UTF-8 BOM olabilir; NUL içeren ya da çok uzun satırlar atlanır) kendi listenizi de ekleyebilirsiniz; liste yerleşik listeden sonra yüklenir; uygulamanın kendisi bu seçeneği kullanmaz.
- **Tüm siteler:** Motor, yalnızca belirli siteleri değil 80/443 portundaki tüm HTTP/HTTPS bağlantılarının ilk isteğini işler. Tüm profillerde QUIC/HTTP3 engellenir, böylece YouTube/Google gibi QUIC kullanan siteler de TCP'ye düşüp atlatmadan geçer.
- **Dar süzgeç (2.1.0):** Motor yalnızca açık olan bir özelliğin işine yarayan paketleri yakalar: ilk istek (TLS ClientHello ya da HTTP isteği), sahte görünen RST paketleri, QUIC başlangıçları ve DNS. Önerilen profil (0) sahte paket kullanmadığı için SYN-ACK ya da TLS uyarısı paketlerini hiç yakalamaz; yakalanan her paket iki bağlam geçişi demektir. Her profilin süzgeci CI'da `TurkishDPI.exe --engine --check-args <seçenekler>` ile WinDivert.dll'in kendi süzgeç derleyicisinden ve değerlendiricisinden geçirilir (sürücü açılmaz, yönetici izni gerekmez).
- **Sahte DNS filtresi:** Engel sayfasına, sinkhole'a veya geçersiz adreslere (`0.0.0.0`, loopback, çok noktaya yayın) yönlendiren sahte DNS cevapları ve ISS'nin döndürdüğü hata cevapları (NXDOMAIN, SERVFAIL, REFUSED) elenir; ilk güvenilir cevap kullanılır. Soru, kendisi yerel olan bir DNS'e (modem, VPN, bu bilgisayar) gittiyse o sunucunun verdiği özel ağ adresleri (`10.x`, `172.16–31.x`, `192.168.x`, `169.254.x`) kabul edilir; böylece modem sayfası, NAS, şirket içi adlar çalışır. Operatörün CGNAT aralığındaki (`100.64.0.0/10`) bir DNS bu istisnadan yararlanmaz. Sınırlama: ev modemi ISS'nin cevaplarını olduğu gibi ilettiğinden, bir ISS özel bir adresle sahte cevap verirse ve o adres engel listesinde (yerleşik, `--dns-block-ip` ya da ağda öğrenilen) değilse geçer; Türkiye'deki engel sayfaları genel adreslerdir.
- **VPN ve şirket içi adlar (2.1.0):** Temiz DNS'in "bu ad yok" (NXDOMAIN) cevabı, sorulan DNS sustuğu sürece hemen iletilmez, kısa bir süre (en çok 1 saniye; sorulan DNS'in ölçülen cevap süresine göre 250 ms–1000 ms) tutulur. Sorulan DNS (VPN, şirket, modem) bu sürede geçerli bir cevap verirse o cevap kazanır; böylece yalnızca o DNS'in bildiği adlar çözülür. Yalnızca NXDOMAIN tutulur. Sorulan DNS üst üste üç kez hiç cevap vermezse onun için tutma durur ve 30 saniye sonra bir kez denenir. **Yan etkiler:** (1) Var olmayan bir adı kendisi bir adresle yanıtlayan (sahte "adres bulundu" sayfası gösteren) bir ISS'te, o cevap engel listesinde değilse kazanabilir ve tarayıcı hata yerine o sayfayı gösterir. (2) Sorulan DNS hiç cevap vermiyorsa var olmayan adların hata cevabı 250 ms–1 s gecikir (üç denemeden sonra tutma durur). Tutulan cevaplar motor kapanırken hemen iletilir.
- **Canlı istatistik:** Motorun yakaladığı paket, HTTPS/HTTP/DNS işlemleri ve atlanan ödeme bağlantıları sayılır; `--selftest` bunları günlüğe yazar. 3.0.0'da sayaçlar pencerenin sayfalarında gösterilmez; *Tanı raporu*nun "Sayaçlar" bölümünde paket, https, http ve dns sayıları kaba aralıklar olarak yer alır (motorun ilk sayaç satırı gelene kadar "bilinmiyor"; atlanan ödeme bağlantıları raporda yoktur). "Paket" sayısı süzgecin motora ilettiği paketlerdir; 2.1.0'da süzgeç çok daralmıştır (yukarıya bakın), bu yüzden bu sayı 2.0.2'dekinden çok küçüktür ve sürümler arasında karşılaştırılamaz.
- **Otopilot kontrolleri (Shroudly'den):** Aynı anda çalışan başka bir DPI/VPN aracı (GoodbyeDPI, zapret, ByeDPI, Shroudly, WARP, v2rayN…) varsa uyarır; Windows proxy ayarı kapanmış bir programı gösteriyorsa (eski ByeDPI/proxy araçlarından kalan) tek tıkla onarır.
- **Otomatik güncelleme (2.1.0; tek tıkla güncelleme 2.0.1'den beri):** TurkishDPI yeni sürümü arka planda denetler (açılıştan yaklaşık 2 dakika sonra, sonra 6 saatte bir; hata olursa sessizce 1, 6, 24 saat bekler), GitHub'dan `SHA256SUMS.txt` ve zip'i indirir, zip özetini, exe'nin işlemci türünü ve sürüm numarasını (etiketle aynı ve çalışandan yeni) doğrular ve `C:\ProgramData\TurkishDPI\update\` klasörüne hazırlar; yayından kaldırılan bir sürüm hazırlıktan çıkarılır. Kurulum, siz bir şey yapmadan yalnızca uygun bir anda olur: uygulama açılırken (motor başlamadan önce) ya da ekran, ekran koruyucu veya kullanıcı değişimi yüzünden oturum 60 saniye kilitli kaldığında; hiç kilitlenmeyen bir bilgisayarda hazır paket en az 7 gündür bekliyor, 60 dakikadır klavye/fare kullanılmamış ve masaüstü ya da görev çubuğu öndeyse. Tam ekran uygulama ya da oyun, meşgul denetleyici, çakışan hizmet sorusu ve kullandığınız pencere varken kurulmaz. Pencerede "vX hazır: uygun anda kurulacak" ve **Şimdi kur →** düğmesi görünür; düğme hemen kurar. Yeni sürüm 90 saniye içinde çalıştığını bildirmezse sonlandırılır, eski dosyalar geri konur ve koruma yeniden başlar; yavaş açılış bir kez, erken çıkış ya da reddedilen paket hemen, iki başarısızlıkta o sürüm daha yenisi çıkana ya da siz **Yeniden dene →**'ye basana kadar denenmez. Hiçbir güncelleme yolu tarayıcı açmaz. İndirme ayrı bir iş parçacığında yapılır, pencereyi ve korumayı bekletmez. *Ayarlar → Otomatik güncelle* anahtarı (varsayılan açık; ini'de `AutoUpdate=0`) kapatılırsa 2.0.2 gibi çalışır: yalnızca **Güncelle →** düğmesine basınca indirir ve kurar. 2.1.0'da tepsi menüsünde *Güncellemeleri denetle*, Ayarlar sayfasında "Son denetim" satırı vardır; 3.0.0'da bunların yerine Ayarlar'daki sürüm satırının *Denetle* düğmesi vardır. 2.0.1/2.0.2 kullanıcıları 2.1.0'a bir kez **Güncelle →**'ye basarak geçer; sonrası otomatiktir. **Dürüst not:** dosyalar kod imzalı değildir; bu zincir bozuk ya da yolda değiştirilmiş indirmeyi yakalar, GitHub hesabının ele geçirilmesine karşı koruma sağlamaz; otomatik güncelleme açıkken (varsayılan) öyle bir sürüm tık beklemeden kurulurdu. "Onaylandı", yeni sürümün denetleyicisinin çalıştığı demektir, motorunun çalıştığı değil. **Güncelle** düğmesiyle 2.0.2'den 2.1.0'a geçiş yayımlanan dosyalarla denendi. 11 Aralık 2026'da güncelleme bir deneme deposunda prova edildi (yayımlanmış 2.1.0 exe'si; karşısında 3.0 kodundan derlenmiş, 2.98.x etiketli deneme sürümleri): 2.1.0 **Güncelle** düğmesiyle tek tıkla güncellendi; otomatik (tıklamasız) yol da geçti: sürüm tıklama olmadan indirildi ve doğrulandı, kullanıcı ekrandayken kurulmadı, bir sonraki açılışta motor başlamadan kuruldu. İki yolda da yeni exe sürüm dosyasıyla bayt bayt aynıydı ve koruma yeniden etkin oldu. Kendini doğrulamayan (bilerek bozuk) bir deneme sürümünde 2.1.0 90 saniye sonra eski sürüme döndü ve ikinci başarısız denemeden sonra o sürümü bir daha kurmadı; bu senaryoda dönüşten hemen sonraki exe özeti denetimi test betiğinin okuma hatası yüzünden yapılamadı (senaryonun sonundaki denetim exe'nin 2.1.0 olduğunu gösterdi; betik düzeltildi, senaryo yeniden koşmadı). Prova edilmeyenler: 3.0 kodunun güncellemeyi alan taraf olduğu yollar (3.0'dan sonraki sürüme geçiş, 3.0 koduyla geri dönüş, süreli duraklatma sırasında güncelleme, engellenen sürümden sonra toparlanma) ve gerçek 3.0.0 dosyalarına geçişin kendisi. Güncelleme yapılamazsa bkz. [Güncelleme çalışmazsa](#güncelleme-çalışmazsa).
- **Kayıt ve doğrulama:** `reproducible` CI işi aynı kaynaktan iki ayrı klasörde derlenen exe'lerin birebir aynı olup olmadığını denetler (yalnızca exe'ler; zip dosyaları aynı baytlarda olmaz). Yayın etiketi için CI, iki zip'e ve `SHA256SUMS.txt`'ye imzalı bir derleme kanıtı (GitHub attestation) üretmeyi dener; üretilirse `gh attestation verify TurkishDPI-vX.Y.Z-x64.zip --repo farmex441-temp/TurkishDPI` ile denetlenir. Dosyalar kod imzalı değildir.
- **Temiz kaldırma:** *Ayarlar → Kaldır…* başlangıç görevini, Program Files kopyasını, ayarları, günlüğü ve WinDivert sürücü hizmetini siler (indirdiğiniz `TurkishDPI.exe` ve zip'ten çıkan dosyalar kalır, onları kendiniz silebilirsiniz). Program açılmıyorsa aynısını elle yapmak için bkz. [Elle kaldırma](#elle-kaldırma). 2.1.0'da düğmenin adı *Kaldır ve temizle…* idi; 3.0.0'da *Kaldır…* ayrı bir onay sayfası açar; sayfa, WinDivert sürücü hizmetini başka programların da (ör. başka DPI araçları) kullanıyor olabileceğini söyler (bkz. [3.0.0'da pencere](#300da-pencere)).
- **Açıklanabilir kararlar:** Pencerede profil adının yanında neden seçildiği yazar (açılış, ağ değişimi, bekçi, uykudan dönüş…). Tek seferlik bir aksaklık yeniden tarama başlatmaz; aynı profil devam ediyorsa bağlantılar kesilmez. Bildirim yalnızca durum gerçekten değişince gelir.
- **Kendi kendine test:** `TurkishDPI.exe --selftest` tarar, ödeme sitelerinin dokunulmadan geçtiğini doğrular, sonucu günlüğe yazıp kapanır.

> **Not:** DPI atlatma; SNI/Host incelemesi ve DNS ile yapılan engelleri aşar. Bir sitenin **IP adresi** engellenmişse veya site Türkiye'ye kendisi hizmet vermiyorsa hiçbir DPI aracı (VPN olmadan) bunu aşamaz – TurkishDPI bu durumu site testinde size söyler.

### Uyumluluk

- **Windows 7 SP1, 8.1, 10, 11** – 64 bit (`x64` zip) ve 32 bit (`x86` zip). Windows 7'de WinDivert sürücüsünün imzası için KB4474419 (SHA-2), bağlantı testleri için KB3140245 (TLS 1.2) güncellemeleri gerekir; KB2533623 olmadan da çalışır.
- **ARM işlemcili Windows desteklenmez:** WinDivert'in ARM64 sürücüsü yoktur. Program bu durumda belirsiz bir sürücü hatası yerine bunu açıkça söyler.
- **Ekran okuyucu ve klavye (2.1.0):** Tüm düğmeler, durum bilgisi, Ayrıntılar satırları, test siteleri, site kutusu ve bildirim şeridi Ekran Okuyucusu/NVDA tarafından okunur; anahtarlar gerçek onay kutusu (açık/kapalı), sayfa sekmeleri gerçek seçenek düğmesi olarak görünür. Her şey Tab, Boşluk ve Enter ile kullanılabilir; sekmeler arasında ok tuşlarıyla geçilir; Esc pencereyi tepsiye kapatır (site kutusunda sekmeye döner). Yüksek karşıtlık temasında sistem renkleri kullanılır. Tepsi simgesine klavyeyle de ulaşılır (Windows+B, ok tuşları, Enter ya da Boşluk pencereyi açar; menü yalnızca ok tuşları ve Enter ile kullanılır, harf tuşları menüde bir şey yapmaz). Bunlar UI Automation ve birim testleriyle denendi; 2.1.0'daki son arayüz düzeltmelerinin pencereli denemesi henüz yapılmadı. 3.0.0'da sekme yoktur ve tuşlar değişir; bkz. [3.0.0'da pencere](#300da-pencere).
- **Windows 7:** Windows 7'de (iç içe iş nesnesi yoktur) uygulamanın kendisi başka bir iş nesnesinin içinde çalışıyorsa motor nadiren iş nesnesinin dışında başlatılır; bu durumda motor yalnızca kendi "stdin izleme" onayını verirse (uygulama kapanınca kendiliğinden durması bununla sağlanır) çalıştırılır, vermezse sonlandırılır ve pencere "Motor başlatılamadı (JOB)" der (aşağıdaki tabloya bakın). Windows 7/8.1 bu sürümde gerçek makinede denenmedi.
- **Discord:** Web sitesi, uygulama, ağ geçidi, CDN ve **güncelleyici** (`updates.discord.com`) engelli; TurkishDPI açıkken hepsi açılıyor (ölçüldü). Sesli görüşme sunucuları (`*.discord.media`) Türkiye'de şu an engelli değil, ses de çalışıyor.
- **Windows hizmeti:** TurkishDPI hizmet olarak değil, oturum açılınca Görev Zamanlayıcı ile başlar (tepside simgesiyle).
- **Linux/macOS:** Desteklenmez (WinDivert yalnızca Windows'ta vardır). Linux için [zapret](https://github.com/bol-van/zapret) kullanılabilir.

### Bilinen sınırlar

- IP adresinden engellenen siteler (ve Türkiye'ye hizmet vermeyen siteler) VPN olmadan açılamaz; site kontrolü bunu söyler.
- Bağlantıları kendisi denetleyen okul ve iş yeri ağlarında TurkishDPI çalışmaz ve çalışmaya çalışmaz (3.0.0'dan itibaren bunu söyleyip durur; bkz. [Okulda ya da iş yerinde neden açılmıyor?](#okulda-ya-da-iş-yerinde-neden-açılmıyor)). Bu tanı, sıkı kanıt ister: bazı kurum ağlarını tanımayabilir (o zaman 2.1.0'daki gibi davranır), nadiren de giriş sayfası olan bir ağı giriş yapılana kadar kurum ağı sanabilir. Bilgisayara kurulu, TurkishDPI'ın tanımadığı bir HTTPS filtreleme ya da ebeveyn denetimi programı, bir bağlantı kesintisinden sonra "Bu ağda kapalı" kararına yol açabilir; "Yine de çalıştır" bu ağ için bir kez sorulur ve hatırlanır.
- **3.0.0'ın yeni davranışları** geliştiricinin ev hattında (Türk Telekom) yerel derlemelerle, yönetici izniyle iki kez denendi (bkz. [3.0.0'da pencere](#300da-pencere)); gerçek bir okul, iş yeri ya da otel ağında, ağ değişiminde, yarım kalan bir güncellemede ve HTTPS taraması yapan antivirüslerle denenmedi.
- Çalışırken beklenmedik biçimde kapanan motor için bir çökme kuralı vardır; ama etkinleştirilir etkinleştirilmez ölen bir motor bu kurala girmez (bu iş 3.1.0'a alınmadı). Şifreli DNS yalnızca ölçülür: gerçek DNS çözümlemesinde DoH kullanımı 3.1.0'dan çıkarıldı.
- Bozuk bir IPv6 yolu olan bir hatta (tarayıcılar IPv4'e geçip çalışsa bile) TurkishDPI'ın bağlantı denetimleri zaman aşımına uğrayabilir ve program "İnternet yok" der (2.1.0'da da böyleydi).
- **IPv6**, bu sürümde yalnızca yapay paketlerle (birim testleri, fuzz, `--check-args`) denendi; gerçek bir IPv6 hattında denenmedi. TLS kaydı bölme yalnızca IPv4'te çalışır.
- `--selftest` satırlarındaki **paket sayısı** 2.1.0'da süzgeç daraldığı için 2.0.2'dekiyle karşılaştırılamaz.
- Hibrit DNS'in NXDOMAIN tutma davranışının yan etkileri yukarıda ("VPN ve şirket içi adlar") anlatılmıştır.
- Tarayıcı DoH kullanıyorsa ve ClientHello iki pakete bölünüyorsa ödeme koruması uygulanmayabilir (ölçülmedi).
- Dosyalar kod imzalı değildir; Windows SmartScreen uyarı gösterebilir. Güncelleme denetimleri bozuk ya da yolda değiştirilmiş indirmeyi yakalar, GitHub hesabının ele geçirilmesine karşı koruma sağlamaz.
- Windows 7/8.1 ve Türk Telekom dışındaki operatörler gerçek hatta denenmedi. ARM işlemcili Windows desteklenmez.

## Neden TurkishDPI?

| | GoodbyeDPI-Turkey | Shroudly (masaüstü) | **TurkishDPI** |
|---|---|---|---|
| Arayüz | — | Electron masaüstü uygulaması | **Kendi küçük Win32 arayüzü** |
| Ayar seçimi | — | — | **Otomatik** – 10 profili gerçek bağlantı testiyle dener |
| DNS | Sabit alternatif sunucu (Türkiye sürümü: Yandex 77.88.8.8:1253) | DoH (birçok yol) | **Otomatik** – en hızlı temiz DNS'i ölçer (Yandex / AdGuard / OpenDNS), hibrit mod |
| Öğrenme | Yok | Site başına (proxy motorunda) | **Ağ başına başarı/gecikme istatistiği** |
| Ödeme sistemleri | Muaf tutma yok (isteğe bağlı alan adı listesi yalnızca atlatmayı o alan adlarına sınırlar) | — | **Banka/ödeme alan adlarına dokunulmaz** |
| IPv6 | — | Windows paket arka ucu IPv6'ya dokunmaz | **IPv6 için de bölme ve sahte paket** (uzantı başlıkları olmadan) |
| Windows hizmeti | Hizmet olarak çalışabilir | — | Hizmet değil; oturum açılışında görev olarak başlar |
| Bozulunca | — | — | **Otomatik** – ağ değişince, uyandıktan sonra ve her 10 dk'da kontrol |
| Bellek | ölçülmedi | ölçülmedi | **Boşta:** uygulama ~16 MB bellek (7 MB'ı özel), motor ~3 MB (2 MB'ı özel); v2.0.1, 14 Kasım 2026 ölçümü (2.1.0 için ölçülmedi). 3.0.0'ın yerel derlemesi sessiz açılışta, pencere ilk kez gösterilmeden önce: 4,1 MB özel (7 Aralık 2026, tek ölçüm) |
| Boyut | ölçülmedi | ölçülmedi | **v2.0.2:** exe 1,84 MB (x64), x64 zip'i 0,39 MB (WinDivert dahil). **2.1.0:** boyut için sürüm sayfasına bakın. **3.0.0:** exe 1,28 MB (x64; ikinci ön sürüm v2.99.0-rc2'nin CI derlemesi 1.280.859 bayttı, 3.0.0'ınki birkaç bayt farklı olabilir; ilk ön sürüm rc1'de 1,54 MB'tı) |

GoodbyeDPI-Turkey ve Shroudly sütunları bu projelerin kaynak kodunun incelenmesine dayanır (14 Kasım 2026); "—" doğrulanmadı demektir, bellek ve boyut ölçülmedi.

## İndirme

[**Releases**](https://github.com/farmex441-temp/TurkishDPI/releases/latest) sayfasından:

- **`TurkishDPI-vX.Y.Z-x64.zip`** — 64-bit Windows (önerilen). Zip'i bir klasöre çıkarıp `TurkishDPI.exe`'yi çalıştırın; `WinDivert.dll` ve `WinDivert64.sys` exe ile aynı klasörde kalmalı.
- `TurkishDPI-vX.Y.Z-x86.zip` — 32-bit Windows (`WinDivert32.sys` de içindedir).
- `SHA256SUMS.txt` — iki zip'in SHA-256 özetleri.

Zip'te tek bir klasör ve içinde şu dosyalar vardır: `TurkishDPI.exe`, `WinDivert.dll`, WinDivert sürücüsü (`WinDivert64.sys`; x86 zip'inde ayrıca `WinDivert32.sys`), `LICENSE`, `NOTICE`, `THIRD_PARTY_LICENSES.txt`, `WinDivert-LICENSE.txt` ve `BENIOKU.txt`. x64 zip'inin boyutu v2.0.2'de 0,39 MB'tı (x86: 0,44 MB); 2.1.0 için boyuta sürüm sayfasından bakın.

> Exe'nin içine sürücü gömülmez, sürücü dosyaları zip'te ayrı durur: v1.0'daki tek dosyalık sürüm, içine gömülü sürücü yüzünden bazı antivirüslerce işaretleniyordu.

### İndirmeyi doğrulama

İndirdiğiniz zip'in bozulmadığını ya da yolda değiştirilmediğini şöyle denetleyebilirsiniz (dosya adını kendi indirdiğinizle değiştirin):

```bat
cd /d "%USERPROFILE%\Downloads"
certutil -hashfile TurkishDPI-v2.0.1-x64.zip SHA256
```

(İlk satır, zip'in bulunduğu klasöre geçer; zip başka bir klasördeyse oraya geçin.)

Çıkan 64 karakterlik değeri, Release sayfasındaki `SHA256SUMS.txt` içinde aynı dosya adının karşısındaki değerle karşılaştırın; harf harf aynı olmalıdır (Windows 7/8 özeti bayt çiftleri arasında boşlukla yazar; boşlukları yok sayın). Farklıysa zip'i çıkarmayın, yeniden indirin. Bu denetim indirme sırasındaki bozulmayı ve araya girmeyi yakalar; GitHub hesabının kendisinin ele geçirilmesine karşı koruma sağlamaz (dosyalar kod imzalı değildir).

## Kullanım

1. `TurkishDPI.exe`'yi çalıştırın, yönetici iznini onaylayın.
2. Saatin yanındaki simgeye yerleşir ve çalışan profili kendisi bulur (bu ağda ilk kez çalışıyorsa bir dakika kadar sürebilir; ilerleme pencerede görünür; öğrenilmiş bir ağda hızlı başlangıç kullanılır). Bu belgedeki "profil", pencerede "yöntem" diye geçer. TurkishDPI zaten çalışırken `TurkishDPI.exe`'yi yeniden başlatırsanız çalışan pencere öne gelir.
3. Pencereyi kapatınca (ya da Esc'ye basınca) uygulama saatin yanındaki simgede çalışmaya devam eder. Simgeye tıklayınca pencere açılır, sağ tıklayınca hızlı menü gelir.
4. **3.0.0'da** sekme yoktur: ana ekran durumu söyler, altta *Duraklat / Devam et* ve *Ayrıntılar*, sağ üstte *Ayarlar* vardır; ayrıntı aşağıda, [3.0.0'da pencere](#300da-pencere). **2.1.0'da** pencerenin üç sayfası vardır: **Durum** (büyük Duraklat / Devam et düğmesi, ağ ve hız), **Ayrıntılar** (kullanılan yöntem ve DNS, yöntem satırındaki *Otomatik* (elle seçimde *Elle*) düğmesiyle yöntemi elle seçme, *Yeniden tara*, test siteleri, *Site kontrolü*) ve **Ayarlar**: *Otomatik yöntem seçimi*, *Windows açılışında başlat*, *Ödeme koruması*, *Otomatik güncelle* anahtarları; *Günlüğü aç*, *Gelişmiş ayarlar* (ini dosyasını açar), *Antivirüs yardımı*, *GitHub sayfası* bağlantıları; *Kaldır ve temizle…* ve *Çıkış*. 2.1.0'da simgeye sağ tıklayınca menüde *TurkishDPI'ı aç*, *Duraklat / Devam et*, *Yeniden tara*, *Güncellemeleri denetle* ve *Çıkış* bulunur.

### 3.1.0'da ne yeni

3.1.0'ın ön sürümü **v3.1.0-rc1** 11 Aralık 2026'da yayımlandı (GitHub'da "Pre-release"); güncel sürüm hâlâ 3.0.0'dır. Ön sürümün exe'leri kendilerini 3.1.0 olarak tanıtır. Bu sürüm hiçbir gerçek sistemde çalıştırılmadı (yalnızca birim testleri, CI ve bağımsız incelemeler), bu yüzden ön sürüm olarak çıktı; otomatik güncelleme ön sürümleri önermez, denemek isteyen zip'i elle indirir. Yönetici izniyle gerçek bir sistemde çalıştırma geçerse aynı kod v3.1.0 olarak yayımlanacak; hata çıkarsa düzeltme 3.1.1 ile gelecek. 3.0.0'ın üstüne üç küçük grup ekler (ayrıntı: `docs/RELEASE-NOTES-3.1.0.md`): şifreli DNS ölçümü (yalnızca ölçüm; DNS çözümlemeniz değişmez; gizlilik ayrıntısı [Gizlilik ve güvenlik](#gizlilik-ve-güvenlik)'te), pencereyi açınca öne çekilen denetim ve "Beklemede" için kısa aralık, bekçide düzeltmeler (yalnızca denetlenen adların DNS önbelleğinden silinmesi, "İnternet yok" demeden önce motorsuz kontrol, ağ türü tanısındaki DNS soruları için süre sınırı). Yeni bir engel aşma tekniği yoktur. Birim testleri ve CI'dan geçti; gerçek bir hatta ne çalıştırıldığı sürüm notlarındaki "Ne denendi, ne denenmedi" bölümünde yazılıdır. Alttaki 3.0.0 bölümü geçmiş olarak kalır.

### 3.0.0'da pencere

3.0.0, 11 Aralık 2026 tarihinde yayımlandı. Ondan önce iki ön sürüm çıktı (GitHub'da "Pre-release"): **v2.99.0-rc1** (7 Aralık 2026) ve **v2.99.0-rc2** (8 Aralık 2026). Ön sürümlerin numarası 3.0.0'dan küçüktür, böylece asıl 3.0.0 onlardan yeni sayılır; kurulu 2.1.0 kopyaları ön sürümlere kendiliğinden güncellenmedi. 3.0.0'ın kodu rc2'nin koduyla aynıdır: ondan sonra yalnızca sürüm numarası, test araçları ve belgeler değişti. Ön sürümden 3.0.0'a güncelleme denenmedi. Ayrı bir 2.2.0 sürümü çıkmadı: bu belgede "3.0.0" diye anılan davranışların bir kısmı önce 2.2.0 için yazılmıştı. Bu bölüm 3.0.0'ı anlatır; 2.1.0'dan farklar ayrıca belirtilmiştir.

- **Ana ekran ve açılan sayfalar:** Sekme yoktur. Pencere tek bir ana ekranla açılır: durum başlığı ve cümlesi, o anda yapılabilecek bir ya da iki düğme (ör. bir sitenin açılmadığı durumda site kontrolü), varsa bir bildirim satırı; altta *Duraklat / Devam et* ve *Ayrıntılar*, sağ üstte *Ayarlar* (dişli). Diğer sayfalar ana ekranın üzerine açılır ve sol üstteki *Geri* düğmesiyle kapanır.
- **Ayrıntılar:** Tek, kaydırılabilen bir sayfa: bildirimler (her biri kendi düğmesiyle), **Yöntem** satırı ve yanındaki düğmeyle yöntemi elle seçme (menüde *Otomatik (önerilen)* ve tek tek yöntemler; 2.x'teki Ayarlar'daki *Otomatik yöntem seçimi* anahtarının yerini bu alır), DNS, *Yeniden tara*, denenen siteler, *Site kontrolü* satırı ve altta **Günlüğü aç** (günlüğü Not Defteri'nde açar).
- **Site kontrolü:** Kendi sayfasıdır (ana ekrandan, Ayrıntılar'dan, Sitelerim'deki *Site ekle…*'den, Ctrl+K ile ya da tepsi menüsünden açılır). Adresi yazıp *Kontrol et*'e basarsınız; geçersiz bir ad gönderilmeden alanın altında söylenir. Sonuç tek bir kartta görünür: açılıyor, uygun yöntem aranıyor (kaçıncı yöntemde olduğu ile), artık açılıyor (site Sitelerim'e eklenir), bu engel aşılamıyor, adres bulunamadı, çözüm bulunamadı ya da güvenli bağlantı kurulamıyor. Süren bir arama *İptal* düğmesiyle, Esc ile ya da sayfadan geri çıkarak durdurulur; o zaman arama öncesinde çalışan yöntem (ya da koruma kapalıysa kapalı durum) geri konur ve bu aramadan hiçbir şey öğrenilmez ya da kaydedilmez.
- **Ayarlar:** *Sitelerim* (eklediğiniz site sayısıyla), *Banka sitelerine dokunma* (ödeme koruması), *Windows açılışında başlat* ve *Otomatik güncelle* anahtarları, *Tanı raporu → Göster*, *Antivirüs yardımı*, sürüm satırı, *Kaldır…* ve *Çıkış*. Sürüm satırı ne olduğunu söyler (ör. "Sürüm 2.1.0 · güncel", "Yeni sürüm hazır: …", "… kurulmaya hazır") ve yanındaki düğme *Denetle*, *Güncelle*, *Şimdi kur* ya da *Yeniden dene* olur; denetim ya da kurulum sürerken düğme bir şey yapmaz. "güncel" yalnızca son tamamlanan denetim bunu söylediyse yazılır. 2.x'teki *Son denetim* satırı yalnızca ekran okuyucu metninde kalır; tepsi menüsündeki *Güncellemeleri denetle* kalktı, yerine sürüm satırındaki *Denetle* vardır.
- **Ayarlar'dan kalkanlar:** *Otomatik yöntem seçimi* (Ayrıntılar'daki Yöntem düğmesine taşındı), *Günlüğü aç* (Ayrıntılar'a taşındı), *Gelişmiş ayarlar* ve *GitHub sayfası*. 3.0.0'da pencerede ini dosyasını açan bir düğme yoktur: dosyayı (`C:\ProgramData\TurkishDPI\TurkishDPI.ini`) elle, yönetici olarak açılmış bir düzenleyiciyle açın; kurallar için bkz. [Ayarlar](#ayarlar).
- **Sitelerim:** Site kontrolünün eklediği siteler (en çok 8 satır; yerleşik test siteleri burada görünmez, silinemez) ve en altta *Site ekle…*. Her satırın sağındaki çöp kutusu düğmesi siteyi **tek tıkla, onay sormadan** kaldırır. Kaldırma bitene kadar satır yerinde kalır, soluk yazılır ve "kaldırılıyor…" der. Bir site kaldırılınca alttakiler yukarı kayar; çift tıklamanın ikinci tıklaması yanlışlıkla yukarı kayan siteyi silmesin diye, yeri değişen bir satırın düğmesi kısa bir süre (bir çift tıklama süresi) tıklamaları yok sayar.
- **Kaldır…:** Önce bir onay sayfası açılır: neyin silineceği (ayarlar, öğrenilen bilgiler ve günlük; Windows açılışında başlatma görevi; Program Files'taki kopya; WinDivert sürücü hizmeti) ve indirdiğiniz klasörün silinmeyeceği yazar; WinDivert sürücü hizmetini başka programların da (ör. başka DPI araçları) kullanıyor olabileceği, öyleyse onları yeniden başlatmanız gerekebileceği de söylenir. Odak *Vazgeç*'tedir. **Kaldır** düğmesi sayfa tam açıldıktan kısa bir süre sonra çalışır hâle gelir (o zamana kadar soluk görünür), böylece *Kaldır…*'ı açan çift tıklama ya da Enter kaldırmayı onaylayamaz. Başka bir onay kutusu çıkmaz.
- **Tepsi menüsü:** *Aç* (kalın, varsayılan), duraklatma süresi varsa soluk bir "Saat ss:dd olunca devam eder" satırı, *Duraklat* ve *1 saat duraklat* (ya da *Devam et*; ana ekranda bu düğme yoksa hiçbiri), *Bir siteyi kontrol et…* ve *Çıkış*. *Yeniden tara* ve *Güncellemeleri denetle* menüden kalktı (Ayrıntılar'da ve Ayarlar'dadır). Ana ekrandaki *Duraklat* süresizdir; süreli duraklatma yalnızca tepsiden yapılır. Simgenin ipucu "TurkishDPI · {durum} · {ağ}" biçimindedir (süreli duraklatmada ağ yerine devam saati).
- **Açık tema:** Windows uygulamalar için açık modu kullanıyorsa pencere de açık renklerle çizilir, Windows ayarı değişince kendisi değişir; yüksek karşıtlık teması her zaman önceliklidir; ayar bulunamazsa (ya da Windows 10'dan eskiyse) koyu kalır.
- **Klavye:** Tab / Shift+Tab, Boşluk ve Enter her düğmede çalışır. Esc ve Alt+Sol ok bir önceki sayfaya döner (Site kontrolü'nde Esc önce süren aramayı durdurur); ana ekranda Esc bir şey yapmaz, pencere başlıktaki kapatma düğmesiyle tepsiye kapanır. Geri tuşu (Backspace) açılan sayfalarda geri gider (site alanında yazı siler). Ctrl+K Site kontrolü'nü, Ctrl+, (virgül) Ayarlar'ı açar. Ayrıntılar'da F5 yeniden tarar; Page Up / Page Down / Home / End sayfayı kaydırır.
- **Ekran okuyucu:** Sayfalardaki yazılar ekran okuyucular için görünmez metinlere de yazılır. Bu yalnızca deneme penceresiyle (`--ui-preview`) ve birim testleriyle denetlendi; 3.0.0 penceresi Ekran Okuyucusu ya da NVDA ile denenmedi.
- **Açılamayan test siteleri ve "Doğrulanamıyor":** Test sitelerinden biri bu ağda hiç açılamıyorsa (adresine bağlanılamıyor ya da adı yok), TurkishDPI onu bu ağ için değerlendirmeden çıkarır ve aralıklarla yeniden dener; site yeniden açılınca hemen geri alır. Bu karar için motor kapalıyken yapılan iki ayrı denemenin aynı sonucu vermesi gerekir; deneme bir ağda en çok günde yaklaşık bir kez yapılır. Hiçbir test sitesi açılamıyorsa koruma çalışmaya devam eder, ama pencere ve bildirim alanı "Koruma açık" yerine **"Doğrulanamıyor"** der: yöntemin çalıştığı bu ağda denetlenemez. Bu durumda "aktif" bildirimi gösterilmez ve Windows açılışında başlatma önerisi bekletilir. Bu davranış gerçek bir hatta denenmedi.
- **Ne denendi:** 7 Aralık 2026'da geliştiricinin bilgisayarında (Windows 11, Türk Telekom, Ethernet) 3.0.0'ın yerel derlemeleriyle, yönetici izniyle, gerçek uygulama olarak iki uçtan uca deneme yapıldı; ikincisinde 14 adımın 14'ü geçti: `--selftest` x64 ve x86 (engelli hedefler 3/3, ödeme siteleri dokunulmadan), sessiz açılış (koruma 862 ms'de açık), pencere gezintisi (fare ve klavye), site kontrolü ve iptali, Sitelerim'den silme, tepsi menüsünün bütün komutları, pencereden ve tepsiden duraklat / devam et (motor gerçekten durup geri geliyor), süreli duraklatmanın menü ve ipucu metinleri, ödeme koruması ve açılışta başlat anahtarları, tanı raporu, çıkış. **11 Aralık 2026'da yayımlanmış dosyalarla** (ikinci ön sürüm v2.99.0-rc2'nin GitHub'daki zip'leri; 3.0.0'ın kodu onunla aynıdır) aynı bilgisayarda yönetici izniyle yeniden denendi: tam koşuda 18 adımın 16'sı geçti; düşen iki adım test betiğinin hatasıydı (eski sürümün kart yazılarını bekliyordu; bir düğmeye, önde başka bir program varken bastı) ve betik düzeltildikten sonra aynı gün aynı dosyalarla geçti (site kontrolü 3 koşunun 3'ünde). `--selftest` x64: geçti, 3/3, ortalama 164 ms, motor açıkken 81 ms / kapalıyken 91 ms; x86: geçti, 3/3, 111 ms, 63 / 67 ms. 1 dakikalık süreli duraklatma kendiliğinden bitti ve koruma geri geldi. Olmayan bir adres için "Adres bulunamadı", sunucusuna ulaşılamayan bir adres için "Bu engel aşılamıyor" kartı çıktı. Bellek (x64, pencere kapalı, 60 saniye boşta): uygulama 8,55 MB özel / 5 MB çalışma kümesi, motor 2,77 MB özel / 9,63 MB çalışma kümesi. Her koşudan sonra kurulu 2.1.0 değişmeden geri kondu.
- **Denenmeyenler:** yöntem araması gerektiren site kontrolü (deneme sitesi çalışan yöntemle zaten açıldı), ağ değişimi ve uykudan dönüş, ekran ölçeği değişimi, fare tekerleği ve canlı tema değişimi, 2.1.0'dan gerçek 3.0.0 dosyalarına güncelleme (yalnızca deneme deposunda prova edildi, bkz. *Otomatik güncelleme* maddesi), kaldırma (yalnızca onay sayfasından geri dönüş denendi), ekran okuyucu, IPv6, Türk Telekom dışındaki sağlayıcılar, Windows 7/8.1.

"Windows açılışında başlat" seçeneği, TurkishDPI'ı (exe, WinDivert dosyaları ve lisanslar) korumalı `C:\Program Files\TurkishDPI` klasörüne (32 bit sürüm 64 bit Windows'ta: `C:\Program Files (x86)\TurkishDPI`) kopyalar ve Görev Zamanlayıcı'ya **o kopyayı** çalıştıran yönetici yetkili bir oturum açma görevi ekler; her açılışta UAC sorusu çıkmaz. Görev hiçbir zaman zip'i çıkardığınız klasörü (ör. İndirilenler) çalıştırmaz: o klasöre başka programlar da yazabildiği için bu, onlara UAC'sız yönetici yetkisi verirdi. Yeni bir sürümü çalıştırdığınızda korumalı kopya kendiliğinden güncellenir.

### Nasıl çalışır?

1. **İnternet kontrolü** – Engelsiz sitelere (Google, Microsoft) erişim yoksa bekler, profil denemesi yapmaz. 3.0.0'da erişim yoksa program ağın türüne de bakar (yalnızca böyle bir başarısızlıktan sonra, her şey çalışırken hiç bakmaz): giriş sayfası isteyen bir ağ (otel, kafe) ya da yanlış bir bilgisayar saati pencerede ayrıca söylenir; ağ bağlantıları kendisi denetliyorsa (okul, iş yeri) TurkishDPI o ağda kapanır (bkz. [Okulda ya da iş yerinde neden açılmıyor?](#okulda-ya-da-iş-yerinde-neden-açılmıyor)). Bilinen bir ağda bu kontrol motor başlarken aynı anda yapılır.
2. **DNS seçimi** – Standart dışı portlardaki temiz DNS sunucularının (Yandex :1253, AdGuard :5353, OpenDNS :5353/:443) hepsini paralel ölçer ve sahte cevap vermeyen en hızlısını seçer. Hibrit modda her sorgu hem ağınızın DNS'ine hem bu temiz sunucuya gider; ilk güvenilir cevap kullanılır. (Gizlilik notu: bu modda DNS sorgularınız seçilen temiz DNS sağlayıcısına da gider; istemezseniz ini'de `DnsHybrid=0`.)
3. **Profil taraması** – Profilleri bu ağda öğrenilmiş başarı oranına ve hıza göre sıralar, motoru başlatır ve engelli test sitelerine (varsayılan: `discord.com`, `www.roblox.com`, `www.wattpad.com`) **gerçek TLS bağlantısı** kurar. Yeni bir ağda ilk çalışan profilden sonra iki aday daha ölçülür ve en hızlısı seçilir. Hibrit DNS açıkken tarama öncesinde (koruma kapalıyken) ağın engel sayfası adresleri öğrenilir: beş örnek siteyi ağın DNS'ine ve temiz DNS'e aynı anda sorar; bir adres yalnızca en az iki site için ağın DNS'inden geldiyse, o sitelerin en az ikisi için temiz DNS'ten de cevap alındıysa ve temiz cevapların hiçbirinde yoksa engel sayfası sayılır. Sonuç ağ başına 24 saat kullanılır. **Hızlı başlangıç:** ağ öğrenilmişse bu tarama atlanır (yukarıya bakın). 3.0.0'da bir profilin çalıştığına yalnızca yerleşik test siteleri karar verir; site kontrolüyle eklediğiniz siteler (`Sites=`) denenir ve gösterilir ama kararı değiştirmez. Hiçbir test sitesini açamayan bir deneme, ancak internetin o sırada gerçekten çalıştığı görülürse o profile başarısızlık olarak yazılır.
4. **Bekçi** – Ağ değiştiğinde, uykudan uyanınca ve belirli aralıklarla test eder. Bir test başarısız olursa 20 saniye sonra tekrar dener; ancak ikinci kez de başarısız olursa yeniden tarar. Motor çökerse yeniden başlatır. **3.1.0'da:** denetimde yalnızca denetlenen adlar DNS önbelleğinden silinir; denetim başarısızsa ve kontrol siteleri de açılmıyorsa motor durdurulup kontrol siteleri onsuz bir kez daha denenir (açılıyorlarsa yeniden tarama, açılmıyorlarsa "İnternet yok"); pencere gösterilince sıradaki denetim öne çekilir; "Beklemede" iken denetim en çok 3 dakikada bir yapılır. **Kısmen çalışırken (3.0.0):** bütün test siteleri iki ardışık denetimde (20 saniye arayla) açılırsa normal duruma döner; sonra kısa süre içinde aynı sayıda site yeniden açılmazsa sessizce (bildirim ve yeniden tarama olmadan) "kısmen" durumuna geri döner, böylece kararsız bir sitede durum sürekli gidip gelmez. Durum değişmeden uzun sürerse (en geç 6 saatte bir; aralık giderek uzar) yeniden tarar.

### Motor nasıl atlatır?

Bir web bağlantısının ilk paketinde (TLS ClientHello ya da HTTP isteği) sitenin adı açıkça yazar; ISS'nin filtresi bu adı okuyup bağlantıyı keser. Motor bu paketi yakalar ve:

- gerçek paketi **böler** ve parçaları **ters sırada** gönderir: önerilen profilde ilk parça yalnızca 2 bayttır, filtre ne sınıflandırabileceği kadar veri ne de bir TLS başlığı görür; sunucu parçaları yine doğru sırayla birleştirir;
- gereken ağlarda önce **sahte bir kopyasını** gönderir: filtreye ulaşır ama sunucuya varmadan ölür (düşük TTL, bozuk TCP sağlama toplamı, adı değiştirilmiş);
- filtrenin bağlantıyı kesmek için uydurduğu **RST paketlerini** düşürür;
- ağ kartı bölmeyi donanıma bıraktığında motora tek bir büyük ilk segment gelebilir (ör. ~1,8 KB'lık bir ClientHello); bunu en çok 1200 baytlık parçalara keser (1500 bayta kadar olan paketler 2.0.1'deki gibi gönderilir). Ad ilk segmentte yoksa ad tabanlı profiller 2. bayttan sonra keser;
- QUIC/HTTP3'ü engeller ki tarayıcı bu tekniklerin işlediği TCP'ye geçsin;
- DNS sorgularını temiz bir DNS'e de gönderir (hibrit yarış).

Banka ve ödeme bağlantılarına hiç dokunulmaz.

### Profiller

Profiller `src/app/presets.h` içindeki sırayla denenir (10 profil; ilk yedisi DNS yönlendirmeli, son üçü DNS'e dokunmayan varyantlardır). Tabloda her profilin motor argümanları (`--drop-rst 1` ve DNS hariç) gösterilmiştir; `+ DNS` temiz DNS argümanlarını (otomatik seçilir) temsil eder. Sahte paket kullanan profillerde `--fake-ttl` değeri de vardır (tabloda gösterilmiştir).

| # | Profil (arayüzdeki ad) | Motor argümanları |
|---|---|---|
| 0 | Ters bölme (önerilen) | `--desync none --split disorder --split-pos 2` + DNS |
| 1 | Ters bölme + sahte paket (TTL 5) | `--desync fake --split disorder --split-pos 2 --autottl 0 --fake-ttl 5` + DNS |
| 2 | Sahte + ters bölünmüş (ölçülen TTL) | `--desync fakeddisorder --split-pos 2 --autottl 1 --fake-ttl 5` + DNS |
| 3 | Sıralı bölme + sahte paket (TTL 5) | `--desync fake --split on --split-pos 2 --autottl 0 --fake-ttl 5` + DNS |
| 4 | TLS kaydı bölme (Superonline) | `--desync fake --split on --tlsrec 1 --autottl 1 --fake-ttl 4` + DNS |
| 5 | Ad içinden bölme + sahte paket | `--desync fake --split on --autottl 1 --fake-ttl 4` + DNS |
| 6 | Ad içinden ters bölme + sahte | `--desync fakeddisorder --autottl 1 --fake-ttl 4` + DNS |
| 7 | Ters bölme (DNS yönlendirmesiz) | profil 0'ın DNS'siz hali |
| 8 | Ters bölme + sahte (DNS yönlendirmesiz) | profil 1'in DNS'siz hali |
| 9 | TLS kaydı bölme (DNS yönlendirmesiz) | profil 4'ün DNS'siz hali |

Hepsi `--drop-rst 1` ile sahte RST'leri düşürür ve (motorun varsayılanı olarak) QUIC'i engeller.

TLS kaydı bölme profilleri (4 ve 9) akışı 5 bayt büyütür; motor bağlantı boyunca sıra ve onay numaralarını çevirir (SACK blokları dahil, sağlama toplamı artımlı güncellenir). Böyle bir bağlantıda bölünmüş ClientHello'nun yeniden gönderilen bir kopyası yeniden kurulur ve **yeni bir sahte paket olmadan** gönderilir (ilk gönderimde sahte paket vardı); gerçek bir filtrenin bu yeniden göndermeleri nasıl karşıladığı ölçülmedi. Çeviri tablosu doluysa yeni bağlantı bölünmez (günlükte tek satır) ve o bağlantıda site engelli kalabilir.

**Ölçüm (Türk Telekom hattı, her teknik 5 deneme × 4 site):** İlk isteği 2. bayttan sonra bölüp parçaları ters sırada göndermek her engelli siteyi her seferinde açtı ve gecikme eklemedi (~150 ms; motor kapalıyken engelsiz siteler ~115 ms). Bölmeyi sitenin adının içinden yapmak güvenilmezdi (roblox 1/5); ölçülen TTL'li sahte paketin ardından gerçek verinin gelmesi ~300 ms ekledi (filtre gerçek ilk parçayı düşürüyor, Windows 300 ms sonra yeniden gönderiyor); 1. bayttan sonra bölmek hiç işe yaramadı. Sahte paketli profiller, sahte paket gerektiren ağlar için yedekte durur; otomatik tarama her ağda en hızlı çalışanı seçer.

### v2.0.0 ölçümü (`--selftest`, Türk Telekom, 8 Kasım 2026)

Geliştiricinin kendi hattında yapılmış tek seferlik ölçümdür; sonuçlar ağa ve saate göre değişir. Kendi hattınızda `--selftest` ile ölçebilirsiniz (aşağıya bakın).

| | Sonuç |
|---|---|
| Engelli test siteleri (discord, roblox, wattpad) | 3/3, ~160 ms |
| Discord (site, ağ geçidi, CDN, güncelleyici) | hepsi açık, 150–165 ms |
| TurkishDPI'ın eklediği gecikme (kontrol siteleri) | x64: +6 ms, x86: −1 ms |
| Ödeme siteleri (PayPal, Garanti, iyzico) | açıldı, bağlantılara dokunulmadı |
| Var olmayan alan adı (NXDOMAIN) | 44–191 ms'de hata (beklemeden) |

### Kendi kendine test

```bat
TurkishDPI.exe --selftest
```

Yönetici izni ister. Program profilleri tarar, ödeme sitelerinin dokunulmadan geçtiğini doğrular, motorun eklediği gecikmeyi ölçer, sonucu günlüğe yazıp kapanır. Sonucu `C:\ProgramData\TurkishDPI\TurkishDPI.log` içindeki `SELFTEST` satırlarında görürsünüz; son `SELFTEST` satırı `PASS` ya da `CHECK` olur (ardından bir `exit` satırı gelebilir). `PASS` için koruma açık ya da bekleme modunda olmalı, üç ödeme sitesi açılmalı ve ödeme koruması atlanan bağlantı saymalıdır; bu yüzden `PaymentProtection=0` iken sonuç her zaman `CHECK` çıkar. TurkishDPI zaten çalışıyorsa (tepsideki simge dahil) test çalışmaz (çıkış kodu 3); önce onu kapatın. Günlük 1 MB'ı geçince eski içerik `TurkishDPI.log.old` adıyla kenara alınır ve yeni günlük sıfırdan başlar (önceki `.old` silinir).

### Ayarlar

`C:\ProgramData\TurkishDPI\TurkishDPI.ini` (klasör yalnızca Yöneticiler tarafından okunabilir; 3.0.0'da pencerede ini dosyasını açan bir düğme yoktur: dosyayı yönetici olarak açılmış bir düzenleyiciyle elle açın; 2.1.0'da *Ayarlar → Gelişmiş ayarlar* dosyayı Not Defteri'nde açardı). `[TurkishDPI]` bölümündeki anahtarların hepsi okunur; olmayanlar için gösterilen varsayılan kullanılır. `[net_…]` bölümleri ise programın öğrendiği verilerdir. Dosya yalnızca program açılırken okunur ve program çalışırken kendi anahtarlarını (otomatik mod, ödeme koruması, seçilen profil, öğrenilenler…) yeniden yazar; bu yüzden elle değiştirmeden önce TurkishDPI'ı kapatın (simge → *Çıkış*), dosyayı düzenleyin, sonra yeniden başlatın.

**Önemli:** Windows'un ini okuyucusu satır sonundaki `; açıklama` kısmını değerden ayırmaz. Açıklamayı değerin yanına yazarsanız `Targets`, `Sites` ve `Control` listesine açıklamadaki sözcükler de site olarak eklenir. Açıklamalar bu yüzden aşağıda ayrı satırlarda, `;` ile başlayarak verilmiştir; kendi dosyanızda da böyle yapın.

```ini
[TurkishDPI]
; 1 = otomatik mod, 0 = elle seçilen profil
Auto=1
; son çalışan profil (0-9, bkz. Profiller)
Preset=0
; son çalışan temiz DNS sunucusu (0-5, presets.h sırası)
Dns=0
; 1 = banka/ödeme sitelerine dokunma
PaymentProtection=1
; 1 = DNS sorgularını hem ağın DNS'ine hem temiz DNS'e gönder
DnsHybrid=1
; bekçi aralığı, dakika (1-240; dışındaki değerler bu aralığa çekilir)
WatchdogMinutes=10
; 1 = yaklaşık 6 saatte bir GitHub'da yeni sürüm kontrolü (0 = hiç denetleme)
CheckUpdates=1
; 1 = bulunan sürümü kendiliğinden indir ve uygun anda kur (Ayarlar → Otomatik güncelle); 0 = yalnızca Güncelle düğmesiyle
AutoUpdate=1
; program yazar, elle düzenlemeyin: son sürüm denetimi (Unix saniyesi) ve başarısız olan sürümün etiketi, hata sayısı, türü
UpdateLastCheck=
UpdateFailedTag=
UpdateFailedCount=
UpdateFailedKind=
; yerleşik test siteleri (bir yöntemin çalışıp çalışmadığına yalnızca bunlar karar verir);
; virgül, boşluk veya ; ile ayrılır; buradaki başka adlar (ör. 2.1.0'ın eklediği siteler)
; 3.0.0'dan itibaren sizin siteniz sayılır; hiçbir yerleşik ad yoksa üçü birden kullanılır
Targets=discord.com,www.roblox.com,www.wattpad.com
; 3.0.0: sizin siteleriniz (site kontrolünün eklediği siteler); denenir ve gösterilir,
; kararı değiştirmez; test siteleriyle birlikte en çok 8 site
Sites=
; engelsiz kontrol siteleri (internet var mı?); en çok 8 site
Control=www.google.com,www.microsoft.com
; 3.0.0, program yazar: "Windows ile başlasın mı?" önerisi yapıldı (1)
AutostartOffered=1
; 3.1.0: 1 = şifreli DNS ölçümü (ağ başına günde bir kez Cloudflare
; ve Google'a birer DoH sorgusu, ad hep discord.com; zaman aşımında ya da yarıda
; kesilirse bir saat sonra yeniden); 0 = hiç yapılmaz
DohMeasure=1

; akıllı motorun her ağ için öğrendikleri (program yazar, elle düzenlemeyin)
[net_<ağ-kimliği>]
; ağ bağdaştırıcısının adı (ör. Wi-Fi, Ethernet)
Name=Wi-Fi
; profil 0: deneme, başarı, gecikme (ms), son sonuç günü (1970'ten beri gün),
; yaşa göre ağırlıklı deneme ve başarı sayıları (yüzde birlik; 2.1.0; program yazar);
; 3.0.0'da isteğe bağlı 7. alan: hızlı başlangıç başarısının son sayıldığı gün
; (yalnızca bir kez sayıldıysa yazılır)
e0=12,11,84,20500,1200,1100,20500
; bu ağın temiz DNS tercihi
Dns=2
; ağın en son kullanıldığı gün (1970'ten beri gün); en çok 32 ağ bölümü tutulur,
; en eski kullanılmayan silinir
u=20500
; bu ağda çalıştırılan (öncelikli) profil
w=0
; engel sayfası adreslerinin son öğrenildiği zaman (1601'den beri geçen saniye; program yazar)
bt=13400000000
; bu ağın DNS'inin engelli adlara verdiği engel sayfası adresleri
b0=195.175.254.2
; 3.1.0 (program yazar): temiz UDP DNS doğru yanıt verdi mi, şifreli DNS
; (DoH) çalıştı mı (0 bilinmiyor, 1 hayır, 2 evet), son DoH ölçümünün zamanı (1601'den beri
; geçen saniye; zaman aşımından ya da yarıda kesilmeden sonra bir saat sonrası için yazılır),
; art arda zaman aşımı (0/1)
du=2
dd=2
dm=13400000000
dt=0
; 3.0.0: bu ağda "Yine de çalıştır" seçildi (yalnızca ağ, modemin donanım adresinden
; ya da bağlantının kendisinden tanındıysa yazılır; yoksa seçim yalnızca o oturumda geçerlidir)
mo=1
; 3.0.0: bu ağda ulaşılamadığı iki kez görülen yerleşik test siteleri ve yeniden
; denetim zamanları (program yazar, elle düzenlemeyin)
ur=
```

Boş bırakılan `Control` listesi yerine varsayılan liste kullanılır. `Targets` boşsa ya da yerleşik test sitelerinin (discord.com, www.roblox.com, www.wattpad.com) hiçbirini içermiyorsa üçü birden kullanılır; test siteleriyle sizin siteleriniz birlikte en çok 8 site izlenir, fazlası günlükte not edilip bırakılır (3.0.0). 2.1.0'ın `Targets=` listesine eklediği siteler 3.0.0'da sizin siteniz sayılır; dosya açılışta yeniden yazılmaz, bu yüzden 2.1.0'a geri dönülürse liste yerinde durur. Bir siteyi listenizden çıkarmak için (2.1.0'da pencerede silme düğmesi yoktur) TurkishDPI'ı kapatıp adı `Sites=`'tan ve, varsa, `Targets=`'tan silin. 3.0.0'da *Ayarlar → Sitelerim*'deki çöp kutusu düğmesi siteyi kaldırır ve dosyaya yazar; yerleşik test siteleri bu yolla kaldırılamaz. 2.1.0'dan itibaren yazdığınız alan adları açılışta denetlenir ve düzenlenir: büyük harf küçültülür, Türkçe harfli adlar punycode'a çevrilir, `https://` ya da yol/port eki atılır; geçersiz adlar (IP adresi, tek etiketli ad, kötü karakter) ve tekrarlar günlükte not edilerek bırakılır. Dosyanın kendisi site eklenene kadar değişmez.

Eski (2.0.x) `e<N>=deneme,başarı,ms` kayıtları okunur ve ilk yazışta yeni biçimle yeniden yazılır; 2.0.2'ye geri dönülürse yeni kayıtlar da okunur (ilk üç alan aynı anlamdadır).

### Komut satırı

```bat
TurkishDPI.exe                       :: tepsi uygulaması (otomatik)
TurkishDPI.exe --tray                :: sessiz başlat (Windows açılışında bu kullanılır)
TurkishDPI.exe --selftest            :: tara, ödeme korumasını doğrula, günlüğe yaz, çık
TurkishDPI.exe --help                :: kısa yardım penceresi (-h, /?)
TurkishDPI.exe --engine --help       :: yalnızca motor ve seçenekleri
TurkishDPI.exe --engine --check-args --desync none --split disorder --split-pos 2 --drop-rst 1   :: seçenekleri ve süzgeci denetler (sürücü açılmaz, yönetici izni gerekmez; WinDivert.dll yanında olmalı; çıkış kodu 0 = geçerli)
TurkishDPI.exe --engine --desync fakeddisorder --autottl 1 --resolver 208.67.222.222 --resolver-port 5353 --dns-hybrid
```

`--engine` seçenekleri (`TurkishDPI.exe --engine --help` ile de görülür): `--fake-ttl`, `--autottl`, `--drop-rst`, `--split off|on|disorder`, `--split-pos`, `--desync fake|fakedsplit|fakeddisorder|none`, `--seqovl`, `--tlsrec`, `--decoy-name`, `--udp-fake`, `--no-quic-block`, `--resolver`, `--resolver-port`, `--resolver6`, `--resolver6-port`, `--dns-hybrid`, `--dns-block-ip`, `--exclude DOSYA` (her satırda bir alan adı, `#` yorum), `--no-payment-exclude`, `--check-args` (yalnızca denetle), `--stop-on-stdin-eof` (standart girdi kapanınca düzgünce dur; uygulama motoru böyle durdurur). `--check-args` çıkış kodları: 0 geçerli, 1 süzgeç çok uzun, 2 geçersiz seçenek, 3 süzgeç reddedildi, 4 WinDivert.dll kullanılamıyor, 5 bir paket sınıfı yanlış yakalanıyor. `--ui-preview` gibi geliştirici seçenekleri `--help`'te yer almaz.

## Gizlilik ve güvenlik

**Bilgisayarınızdan neler çıkar:**
- **DNS:** Hibrit DNS açıkken (varsayılan) her DNS sorgusu hem ağınızın DNS'ine hem de seçilen temiz DNS'e (Yandex, AdGuard veya OpenDNS; en hızlısı) gider. Bu sorgular şifresizdir. İsterseniz `DnsHybrid=0` ile yalnızca temiz DNS kullanılır.
- **Bağlantı testleri:** Profil seçimi ve bekçi için test sitelerine (varsayılan discord.com, roblox.com, wattpad.com), site kontrolüyle eklediğiniz sitelere ve kontrol sitelerine (google.com, microsoft.com) yaklaşık 10 dakikada bir HTTPS bağlantısı kurulur; içerik indirilmez.
- **Ağ türü tanısı (3.0.0):** Yalnızca bir başarısızlıktan sonra (kontrol siteleri açılmadı ya da site kontrolünde bir sertifika reddedildi) ve "Bu ağda kapalı" durumundayken yeniden denetim için (30 dakikada ya da 2 dakikada bir) en çok beş bağlantı kurulur: Microsoft'un bağlantı denetim adresine (`www.msftconnecttest.com`, şifresiz HTTP; giriş sayfası ve saat için) ve üç kontrol sitesine (`www.google.com`, `www.microsoft.com`, `www.apple.com`, HTTPS); ayrıca bu üç ad için ağın DNS'ine birer soru gider. Her şey çalışırken bu tanı yapılmaz. Sertifikalara yalnızca bakılır: hiçbir sertifika kurulmaz, güvenilir sayılmaz ya da değiştirilmez, sertifika hatası olan bir bağlantıdan istek gönderilmez. Proxy ayarınız yalnızca okunur, hiç değiştirilmez; ağın otomatik proxy betiği (WPAD/PAC) indirilmez ve çalıştırılmaz. Sertifika ya da proxy adları ve adresleri günlüğe yazılmaz, saklanmaz.
- **Ulaşılabilirlik denetimi (3.0.0):** Yerleşik bir test sitesi açılmıyorsa, engel sayfası öğrenmesiyle aynı anda (ağ başına günde yaklaşık bir kez, motor zaten durmuşken) o sitenin gerçekten ulaşılamaz olup olmadığına bakılır: sitenin adı hem ağınızın DNS'ine hem temiz DNS'e sorulur (şifresiz), dönen gerçek adreslerin her birine (en çok 16) 443. kapıdan yalnızca bağlantı kurulup kapatılır; karşılaştırma için bir kontrol sitesinin adı da temiz DNS'e sorulur ve adresine bağlanılır. İstek gönderilmez, içerik indirilmez. Yalnızca yerleşik test siteleri için yapılır; kendi eklediğiniz siteler için yapılmaz.
- **Şifreli DNS ölçümü (3.1.0):** Tarama bitip koruma çalışırken, ağ başına günde en çok bir kez Cloudflare'in (`1.1.1.1`) ve Google'ın (`8.8.8.8`) şifreli DNS hizmetine birer DoH sorgusu gider; sorulan ad hep `discord.com`'dur, ziyaret ettiğiniz sitelerle ilgili bir şey gönderilmez. Bu iki şirket genel IP adresinizi ve bağlantının olağan teknik ayrıntılarını görür; sağlayıcınız iki şifreli bağlantı kurulduğunu görür. Sonuç yalnızca `TurkishDPI.ini`'de ve tanı raporunda durur. Kapatmak için `DohMeasure=0`. Geliştiriciye hiçbir şey gönderilmez.
- **Tanı raporu (3.0.0):** Yalnızca siz *Göster*'e basınca oluşturulur ve yalnızca siz **Panoya kopyala**'ya basınca panoya gider; program onu hiçbir yere göndermez ve dosyaya yazmaz.
- **Güncelleme kontrolü:** 2.1.0'dan itibaren yaklaşık 6 saatte bir GitHub API'sine sürüm sorusu gider (`CheckUpdates=0` ile kapatılır). **Otomatik güncelle** açıkken (varsayılan) yeni sürüm kendiliğinden indirilir, doğrulanır ve uygun bir anda sizden onay istemeden kurulur (ayrıntı: *Otomatik güncelleme* maddesi). Kapatmak için *Ayarlar → Otomatik güncelle* ya da ini'de `AutoUpdate=0`; bu durumda 2.0.2 gibi yalnızca siz **Güncelle →** düğmesine bastığınızda indirir ve kurar. Dosyalar kod imzalı olmadığı için, GitHub hesabı ele geçirilirse otomatik güncelleme açıkken kötü bir sürüm de kurulabilirdi; bu riski istemeyen anahtarı kapatmalıdır.
- **Güncellemenin güvenliği:** Dosyalar yalnızca HTTPS üzerinden `github.com`'dan (ve GitHub'ın indirmeleri yönlendirdiği `*.githubusercontent.com`'dan) alınır; adresler program tarafından izlenir ve her biri denetlenir; indirme süresi sınırlıdır (özet dosyası için 30 saniye, zip için 3 dakika); zip, aynı sürümdeki `SHA256SUMS.txt` ile tutmazsa ya da içindeki exe'nin dosya sürümü etiketle aynı ve çalışandan yeni değilse kurulmaz. Dosyalar kod imzalı olmadığı için bu kontrol bozuk ya da yolda değiştirilmiş bir indirmeyi yakalar, GitHub hesabının kendisini ele geçiren birine karşı koruma sağlamaz. Pakette WinDivert.dll ya da bu Windows'un sürücüsü yoksa güncelleme reddedilir; sürümde değişen WinDivert dosyaları exe ile birlikte, hep ya da hiç biçiminde değiştirilir.
- Bunların dışında hiçbir veri gönderilmez: telemetri, hesap veya analiz yoktur; geliştiriciye hiçbir şey gönderilmez.

**Yerelde ne saklanır:** `C:\ProgramData\TurkishDPI` yalnızca Yöneticiler ve SYSTEM tarafından okunabilir. Ayarlar, öğrenilen ağ bilgisi (ağ geçidi kimliği ve bağdaştırıcı adı) ve günlük burada durur. Günlük, ziyaret ettiğiniz siteleri kaydetmez.

**Yönetici yetkisiyle çalışan bir program olarak alınan önlemler:**
- WinDivert DLL'i ve sürücüleri derleme anında sabitlenen SHA-256 ile doğrulanır; başka bir dosya yüklenmez veya kopyalanmaz.
- Motor süreci doğrudan uygulamanın iş nesnesinin içinde, yalnızca kendi iki boru tutamağını miras alarak başlatılır; başlatılan dosyanın çalışan, kilitli TurkishDPI.exe olduğu doğrulanır, değilse motor çalıştırılmaz (hata IMAGE). Uygulama ölse bile boru kapanır ve iş nesnesi motoru sonlandırır.
- Sistem kitaplıkları (winhttp, iphlpapi, dnsapi, bcrypt, gdiplus; 3.0.0'da sertifika zinciri için crypt32 ve ekran okuyucu için oleacc) yalnızca System32'den yüklenir; exe'nin klasörüne bırakılan bir DLL yüklenmez.
- "Windows açılışında başlat" yalnızca yöneticiye ait `C:\Program Files\TurkishDPI` kopyasını (32 bit sürüm 64 bit Windows'ta: Program Files (x86)) çalıştırır; kopyalanamazsa görev hiç oluşturulmaz (ya da eskisi silinir).
- Veri klasörü yöneticiye aittir; başkasına ait dosya veya bağlantı (junction/symlink) bulunursa kaldırılır, kaldırılamazsa program başlamaz.
- Bağlantılar ve günlük, kullanıcının dosya ilişkilendirmeleri kullanılmadan doğrudan `explorer.exe`/`notepad.exe` ile açılır.

## Sorun giderme

- **Antivirüs:** TurkishDPI.exe sürücü taşımaz; yalnızca "Windows açılışında başlat" açıkken kendisini ve WinDivert dosyalarını Program Files'a kopyalar. Exe, yanındaki `WinDivert.dll` ve sürücü dosyalarının resmi sürümle aynı olduğunu (SHA-256) doğrulamadan onları yüklemez. Paketteki `WinDivert64.sys`, WinDivert'in resmi imzalı sürücüsüdür; bazı üreticiler (ör. Elastic, Kaspersky "not-a-virus", Lionic) **her** WinDivert sürücüsünü genel bir kuralla "WinDivert"/"RiskTool" olarak etiketler. Bu, WinDivert kullanan her araçta (zapret, Shroudly'nin gelişmiş modu…) aynıdır ve imzalı sürücü değiştirilemez. Windows Defender'ın işaretlediği şey ise WinDivert'in resmi zip arşivindeki örnek araçlardır; TurkishDPI bunları dağıtmaz. Başka bir antivirüs engellerse uygulamadaki *Ayarlar → Antivirüs yardımı* adım adım yol gösterir; TurkishDPI hiçbir zaman antivirüs ayarlarınızı kendisi değiştirmez.
- **Kaspersky:** WinDivert sürücüsünü engelleyebilir (hata 1275); gerekirse kaldırılması gerekir.
- **Çakışan hizmet:** Bilgisayarda `GoodbyeDPI` ya da `zapret` (`winws1`/`winws2`) hizmeti çalışıyorsa TurkishDPI açılışta sorar ve onayınızla hizmeti durdurup kaldırır. Çalışan başka bir DPI/VPN aracı varsa pencerede uyarı çıkar.
- Ayrıntılı kayıt: *Ayrıntılar → Günlüğü aç* (2.1.0'da: *Ayarlar → Günlüğü aç*; dosya: `C:\ProgramData\TurkishDPI\TurkishDPI.log`; 1 MB'a gelince döndürülür).
- **Yardım isterken (3.0.0):** *Ayarlar → Tanı raporu → Göster → Panoya kopyala* ile kopyaladığınız metni gönderebilirsiniz; günlük dosyası yerine bunu tercih edin (bkz. *Tanı raporu*).

### Okulda ya da iş yerinde neden açılmıyor?

*(3.0.0)*

Bazı okul ve şirket ağları, üzerlerinden geçen her güvenli bağlantıyı kendileri açıp inceler. Bunu ya bilgisayarlara kendi sertifikalarını kurarak ya da bütün trafiği kendi aracı sunucularından (proxy) geçirmeye zorlayarak yaparlar. Böyle bir ağda hiçbir yöntem engeli aşamaz ve TurkishDPI bunu denemez de.

TurkishDPI böyle bir ağı tanıdığında:

- pencerede **"Bu ağda kapalı"** yazar ve korumayı durdurur;
- bilgisayarınızda hiçbir şeyi değiştirmez: sertifika kurmaz, proxy ayarına dokunmaz;
- bu ağda yöntem aramaz ve bir şey öğrenmez;
- başka bir ağa (ör. evinize) geçtiğinizde kendiliğinden yeniden çalışır.

Karar dikkatle verilir: program önce iki kez, araya 20 saniye koyarak denetler ve ancak ikisi aynı sonucu verirse kapanır. Kapalıyken de ara ara yeniden bakar; ağ artık normal görünürse kendiliğinden açılır.

Aynı karara, bilgisayara kurulu ve TurkishDPI'ın tanımadığı bir HTTPS filtreleme ya da ebeveyn denetimi programı da yol açabilir (bir bağlantı kesintisinden sonra); pencere bu yüzden "Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir." der.

**Karar yanlışsa** (örneğin evinizin bağlantısında bu yazı çıktıysa) pencerede **Yine de çalıştır**'a basın ve soruyu onaylayın (soru, denetleyen bir okul ya da iş yeri ağında çalıştırmanın ağın kurallarına aykırı olabileceğini de söyler). Seçim bu ağ için hatırlanır (program ağı kesin tanıyamıyorsa yalnızca program kapanana kadar geçerli olur).

**Ne yapabilirsiniz?**

- Bir sitenin açılması gerekiyorsa ağın yöneticisine (okulun ya da şirketin bilgi işlem birimine) sorun.
- Başka bir bağlantı kullanın, örneğin telefonunuzun mobil verisi.
- VPN başka türden bir araçtır; birçok okul ve şirket ağının kuralları VPN'i yasaklar. Ağın kurallarına uyun.

**Rapor göndermek isterseniz:** *Ayarlar → Tanı raporu → Göster → Panoya kopyala*. Metinde adres, site adı ya da kişisel bilgi yoktur; göndermeden önce metnin tamamını pencerede okuyabilirsiniz.

İki benzer durum daha:

- **"Giriş gerekiyor":** otel, kafe ya da havalimanı ağı önce bir giriş sayfası istiyor. *Giriş sayfasını aç* düğmesiyle ya da tarayıcıda o sayfayı açıp giriş yapın; TurkishDPI ardından kendiliğinden başlar.
- **"Saat yanlış":** bilgisayarın tarihi ya da saati yanlış olduğu için güvenli bağlantılar kurulamıyor. *Saat ayarlarını aç* düğmesiyle tarih ve saati düzeltin; TurkishDPI ardından kendiliğinden başlar.

### Sürücü hataları

Motor başlayamazsa 2.1.0'da pencerede başlık "Sürücü başlatılamadı" olur (açıklama dosya sorunuysa "Dosyalar uygun değil") ve altında aşağıdaki açıklamalardan biri görünür. **3.0.0'da** ana ekranın başlığı "Sürücü yüklenemedi"dir: 2, 126, 193 ve 1006 kodlarında altında "TurkishDPI'ın ağ sürücüsü eksik ya da bozuk. Programı yeniden indirmek sorunu çözer." ve *Nasıl düzeltilir?* düğmesi, 5, 50, 577, 654, 1753 ve listede olmayan kodlarda tablodaki açıklama görünür; 1275 ve 1920'de başlık "Antivirüs engelledi", altında "Antivirüs programı TurkishDPI'ın sürücüsünü durdurdu." ve *Nasıl izin verilir?* düğmesi olur. Motor işlemi hiç başlatılamadıysa (SPAWN) başlık "Koruma başlatılamadı"dır; altında tablodaki açıklama (Windows hata numarasıyla) ve *Yeniden dene* düğmesi görünür, program da bir sonraki denetimde kendisi yeniden dener. Hata kodu bilinen kodlarda pencerede görünmez; günlükte `Error opening filter: <kod>`, `engine did not start (… err=<kod>)` ve `driver error <kod>: stopping…` satırlarında yazar. Sürücü hatalarında (87 hariç) program tek deneme yapar, başka profil denemez ve profillerin öğrenilmiş sırasını bozmaz. Tablo pencerede gördüğünüz açıklamaya göre sıralıdır.

| Pencerede görünen açıklama | Kod (`err=`) | Ne yapmalı |
|---|---|---|
| WinDivert64.sys (32 bit Windows'ta WinDivert32.sys) bulunamadı. Zip'teki tüm dosyaları exe ile aynı klasöre çıkarın; dosya varsa antivirüs karantinasına bakın. | 2 | Zip'in tamamını çıkarın, karantinayı denetleyin |
| WinDivert.dll bulunamadı. Zip'teki tüm dosyaları exe ile aynı klasöre çıkarın; dosya varsa antivirüs karantinasına bakın. | 126 | Aynısı |
| WinDivert.dll bu Windows'a uymuyor (x64/x86 zip'i karışmış olabilir). Doğru zip'i indirin. | 193 | Doğru zip'i indirin |
| Yönetici izni gerekiyor. Programı yönetici olarak çalıştırın. | 5 | Yönetici olarak çalıştırın |
| ARM işlemcili Windows desteklenmiyor: WinDivert sürücüsünün ARM64 sürümü yok. x64 veya x86 işlemcili bir bilgisayar gerekir. | 50 | Çözümü yok (desteklenmeyen işlemci) |
| Sürücü imzası doğrulanamadı. Windows güncellemelerini yükleyin. | 577 | Güncellemeleri yükleyin (Windows 7'de KB4474419) |
| Başka sürümde bir WinDivert sürücüsü yüklü (eski GoodbyeDPI/zapret?). Onları kapatıp bilgisayarı yeniden başlatın. | 654 | Diğer aracı kapatın, yeniden başlatın |
| WinDivert dosyaları beklenenler değil (değiştirilmiş ya da başka sürüm), güvenlik için yüklenmedi. Resmi zip'i yeniden indirin. | 1006 | Resmi zip'i yeniden indirin |
| Sürücü bir güvenlik yazılımı tarafından engellendi (ör. Kaspersky). | 1275 | Güvenlik yazılımını ayarlayın (*Antivirüs yardımı*) |
| Base Filtering Engine (BFE) hizmeti kapalı. Hizmetler'den açın. | 1753 | `services.msc` içinde BFE'yi başlatın |
| WinDivert dosyalarına erişilemiyor: antivirüs engellemiş ya da başka bir program kullanıyor olabilir. | 1920 | Antivirüsü ve dosyayı kullanan programı denetleyin |

Bunların yanında uygulamanın kendi güvenlik denetimleri de motoru başlatmayı reddedebilir (2.1.0). Bu durumda 2.1.0'da başlık sürücü değil genel hata başlığıdır ("Çalışamıyor"), altında "Motor başlatılamadı (JOB)", "(IMAGE)" ya da "(SPAWN)" yazar ve ardından aşağıdaki açıklama gelir. 3.0.0'da başlık "Koruma durdu"dur; JOB ve IMAGE'da altında aşağıdaki açıklama, SPAWN'da "Koruma beklenmedik biçimde kapandı." ve *Yeniden dene* düğmesi görünür. Günlükte `engine start error JOB (0x20000101)`, `IMAGE (0x20000102)` ya da `SPAWN (0x20000103)` olarak geçer; bunlar da sürücü hataları gibi tek denemedir (başka profil denenmez, öğrenilmiş sıra bozulmaz).

| Pencerede görünen açıklama | Ad (günlük) | Ne yapmalı |
|---|---|---|
| Motor güvenli biçimde başlatılamadı: Windows iş nesnesi (job) kurulamadı. Bilgisayarı yeniden başlatıp tekrar deneyin; sürerse günlük dosyasına bakın. (3.0.0'da son cümle: "sürerse TurkishDPI'ı kaldırıp yeniden indirin.") | JOB (`0x20000101`) | Yeniden başlatın; sürerse kaldırıp yeniden indirin |
| Motor başlatılmadı: başlatılan dosya çalışan TurkishDPI.exe değildi (güvenlik denetimi). TurkishDPI'ı kapatıp yeniden açın. | IMAGE (`0x20000102`) | Programı kapatıp yeniden açın; sürerse exe'yi resmi zip'ten yeniden çıkarın |
| Motor işlemi başlatılamadı (Windows hatası N). Antivirüs TurkishDPI.exe'yi engellemiş olabilir. | SPAWN (`0x20000103`) | Antivirüsü denetleyin (*Antivirüs yardımı*); N Windows'un hata numarasıdır |

Listede olmayan bir kodda pencere yine "Sürücü yüklenemedi" (2.1.0'da "Sürücü başlatılamadı") der ve altında genel bir metin gösterir: "WinDivert sürücüsü açılamadı (hata <kod>). Başka bir WinDivert aracı (GoodbyeDPI, zapret) çalışıyorsa kapatıp yeniden deneyin." Kod bu metinde yazar. (Hiçbir profil bir test sitesini açamıyor ama siteler motor olmadan açılıyorsa 2.1.0'da pencere "Engel yok", 3.0.0'da "Engel görünmüyor" der ve bekleme modunda kalır. Sürücü sorunu olmayıp profiller çalışmıyorsa 2.1.0'da başlık "Çalışamıyor", metin "Çalışan profil bulunamadı. Günlük dosyasına bakın" olur; 3.0.0'da başlık "Yöntem bulunamadı", metin "{ağ} ağında hiçbir yöntem engelli siteleri açamadı." olur ve *Yeniden dene* düğmesi görünür.)

### Güncelleme çalışmazsa

Akış: hazır paket (`C:\ProgramData\TurkishDPI\update\`, içinde `staged.txt`) uygun bir anda kurulur; kurulum sırasında motor durdurulur, exe ve (sürüm değiştirdiyse) WinDivert dosyaları ya hep birlikte ya hiç değişmeyecek biçimde yerleştirilir (işlem günlüğü `update\journal.txt`; yarım kalmışsa bir sonraki açılışta, motor başlamadan önce onarılır; yeni dosyalar korumalı erişim izniyle yazılır). 3.0.0'da onarım yalnızca işlemi başlatan ya da işlemin yerleştirdiği exe'nin ta kendisi çalışıyorsa yapılır ve yalnızca işlemin yazdığı ya da kenara aldığı dosyalara dokunur (dosya kimliği ve içerik özetiyle denetlenir); sonradan aynı klasöre çıkarılmış bir kopya, birebir aynı olsa bile, eski bir günlüğe göre dosya değiştirmez. Başka bir kopyaya ait günlük 2 gün bekletilir, sonra silinir. FAT/exFAT biçimli bir diskte (ör. bazı USB bellekler) dosya kimlikleri tutmayabilir; o zaman onarım güvenli tarafta kalır ve hiçbir şeye dokunmaz. Bu onarım gerçek bir yarım kalmış güncellemeyle denenmedi. Yeni exe `--updated-from X --ready-event 0x… --instance-mutex 0x…` bağımsız değişkenleriyle (yalnızca devredilen tutamaklarla) başlatılır ve 90 saniye içinde çalıştığını bildirmelidir; bildirmezse sonlandırılır, dosyalar geri konur ve koruma yeniden başlar (günlükte neden `update`).

- **Yeniden deneme:** yavaş açılış (zaman aşımı) 1 hata sayılır ve bir sonraki açılışta yeniden denenir; erken çıkış ya da reddedilen paket 2 hata sayılır. 2 hata alan sürüm, daha yenisi çıkana ya da pencerede **Yeniden dene →**'ye basana kadar denenmez (ini: `UpdateFailedTag`, `UpdateFailedCount`, `UpdateFailedKind`). Otomatik modda hata sessizce yeniden denenir; pencere nedeni ancak üst üste 3 hatadan sonra, bastığınız bir düğmede hemen söyler.
- **Hiçbir güncelleme yolu tarayıcı açmaz.** Her şey geri konamadığında uygulama bir ileti kutusu gösterir ve kapanır; adres yalnızca metin olarak yazılıdır, son sürümü oradan indirin.
- Nedenini günlükteki `update: …` satırları gösterir (`update: failed (…)`; indirme hatalarında `download SHA256SUMS.txt: …` ya da `download zip: …` ve `HTTP <kod>`, `error <kod>`, `took longer than N seconds`, `too many redirects`, `redirect refused`, `too large`, `out of memory`; ayrıca `bad tag`, `zip not in SHA256SUMS.txt`, `zip SHA-256 mismatch`, `broken zip`, `no exe in zip`, `exe for another CPU`, `exe version differs from the tag`, `release is not newer than this version`). Güncelleme, pakette WinDivert.dll ya da bu Windows'un sürücüsü yoksa reddedilir.
- Yeni sürüm denetleyicisi çalışıp motoru başlatamazsa güncelleme "onaylanmış" sayılır (çünkü onay denetleyicinin çalıştığını gösterir) ve günlükte `update: this version … cannot start its engine` yazar; Sürücü hataları tablosuna bakın.
- **Elle güncelleme:** Sürüm sayfasından zip'i indirip doğrulayın (yukarıdaki *İndirmeyi doğrulama* bölümü), TurkishDPI'ı kapatın (simge → *Çıkış*) ve zip'teki dosyaları eski klasöre kopyalayıp eskilerin üzerine yazın. 2.1.0'dan beri güncelleyicinin yazdığı dosyalar (her zaman exe; lisans, beni oku ve WinDivert dosyalarından yalnızca değişenler) korumalı bir izinle yazılır (kullanıcılar okuyup çalıştırabilir, yalnızca yöneticiler değiştirebilir); bu yüzden güncellenmiş bir klasörde zip'i Dosya Gezgini'yle eskilerin üzerine çıkarmak yönetici onayı ister, eski dosyaları önce silmek ise onaysız da olur. "Windows açılışında başlat" açıksa yeni exe'yi bir kez çalıştırmanız yeterlidir: Program Files kopyasını kendisi yeniler (daha yenisinin üzerine yazmaz).
- Otomatik güncellemeyi kapatmak için *Ayarlar → Otomatik güncelle* ya da ini'de `AutoUpdate=0`; sürüm denetimini tamamen kapatmak için `CheckUpdates=0`.

### Elle kaldırma

*Ayarlar → Kaldır…* (ardından onay sayfasında *Kaldır*; 2.1.0'da: *Ayarlar → Kaldır ve temizle…*) program açılıyorsa en kolay yoldur: görevi, WinDivert hizmetlerini, `C:\ProgramData\TurkishDPI` klasörünü ve Program Files kopyasını siler. Program hiç açılmıyorsa aynısını elle yapın. Aşağıdaki komutlar **Komut İstemi (cmd)** içindir, PowerShell'de çalışmaz (`rmdir /S /Q` ve `%DEĞİŞKEN%` orada farklıdır). Windows 11'deki "Terminal (Yönetici)" PowerShell açabilir: önce `cmd` yazıp Enter'a basın ya da Başlat'ta *Komut İstemi* → sağ tık → *Yönetici olarak çalıştır* deyin.

```bat
:: 1) Çalışan TurkishDPI'ı ve motor sürecini kapat. Uygulama ile motor aynı
::    exe adını taşır; motor önce kapanırsa uygulama yenisini başlatabilir,
::    bu yüzden komutu iki kez çalıştırın (ikincisi "bulunamadı" derse tamam)
taskkill /F /T /IM TurkishDPI.exe
taskkill /F /T /IM TurkishDPI.exe

:: 2) Windows açılışında başlat görevini sil
schtasks /Delete /F /TN "TurkishDPI"

:: 3) WinDivert sürücü hizmetlerini durdur ve sil (PowerShell'de "sc" başka
::    bir komuttur, bu yüzden sc.exe; olmayan hizmet için "hizmet yok"
::    hatası normaldir)
sc.exe stop WinDivert
sc.exe delete WinDivert
sc.exe stop WinDivert14
sc.exe delete WinDivert14
sc.exe stop TurkishDPI
sc.exe delete TurkishDPI

:: 4) Ayarlar ve günlük (yalnızca Yöneticiler erişebilir)
rmdir /S /Q "%ProgramData%\TurkishDPI"

:: 5) "Windows açılışında başlat" için yapılan korumalı kopya
rmdir /S /Q "%ProgramFiles%\TurkishDPI"

:: 6) 32 bit sürümü 64 bit Windows'ta kullandıysanız
rmdir /S /Q "%ProgramFiles(x86)%\TurkishDPI"
```

Notlar: "Kaldır…" (2.1.0'da "Kaldır ve temizle…") tam olarak bu üç hizmet adını (`WinDivert`, `WinDivert14`, `TurkishDPI`) durdurup siler; hangisinin gerçekten bulunduğu kuruluma bağlıdır. `WinDivert` hizmetini başka WinDivert tabanlı programlar (ör. başka DPI araçları) da kullanıyor olabilir; öyleyse kaldırmadan sonra onları yeniden başlatmanız gerekebilir. Sürücü o an kullanımdaysa `sc.exe delete` hizmeti bir sonraki yeniden başlatmada siler. 32 bit (x86) sürümün korumalı kopyası 64 bit Windows'ta `C:\Program Files (x86)\TurkishDPI` altındadır (`sys_install_dir` WOW64 işleminde Program Files (x86) klasörünü verir). İndirdiğiniz `TurkishDPI.exe` ve zip'ten çıkan dosyalar bu adımlarla silinmez, onları kendiniz silebilirsiniz.

## Derleme

```bash
# MinGW-w64 (Linux/MSYS2) veya llvm-mingw
make ARCH=x86_64      # 64-bit
make ARCH=i686        # 32-bit
# WinDivert.dll ve WinDivert64.sys exe ile aynı klasöre konur
make ARCH=x86_64 VERSION=1.9.9   # yalnızca deneme: sürüm etiketini değiştirir (güncelleme testi için; sürümlerde kullanılmaz)
bash .github/scripts/build-tests.sh gcc build/tests   # birim testleri: 3.1.0'da 40, 3.0.0'da 38 (2.1.0'da 26; yönetici izni gerekmez)
```

Fuzz testleri `tests/fuzz/` altındadır (11 hedef; 8'i Linux'ta, 3'ü Windows'ta). Yönetici izniyle çalışan uçtan uca betikler ve güvenlik kuralları `tools/README.md` içinde anlatılmıştır; MSVC ile tüm birim testlerini AddressSanitizer altında çalıştırmak için `tools\msvc_check.ps1`. Derleme zaman damgası, ortamda `SOURCE_DATE_EPOCH` varsa ondan alınır (CI'da commit zamanı); amaç, aynı kaynaktan derlenen exe'lerin birebir aynı olmasıdır (CI'daki `reproducible` işi bunu denetler; ilk kez 2.1.0 hazırlanırken çalıştı ve geçti).

Derleme için `third_party/WinDivert/include/windivert.h` başlığı depodadır; DLL ve sürücü depoda yoktur. Sürüm exe'sinde yalnızca hata ayıklama bilgisi atılır (`-Wl,-S`); sembol tablosu bilerek kalır. Yerel derlemede WinDivert dosyaları `$(WINDIVERT)` içinde yoksa Makefile uyarır ve özet gömmez; böyle bir exe yayımlanmamalıdır. GitHub Actions her `v*` etiketi için x64/x86 sürümlerini (Ubuntu üzerinde MinGW-w64 ile) derleyip Release'e yükler; WinDivert 2.2.2-A arşivi iş akışında SHA-256 ile sabitlenmiştir. Yerelde llvm-mingw ile derlenen exe ucrt'ye, CI'daki MinGW-w64 sürümü msvcrt'ye bağlanır (kod ikisinde de derlenmelidir; bkz. CLAUDE.md). Etiket `src/app/version.h` ile aynı değilse CI derlemeyi durdurur; Release önce taslak olarak oluşturulur, üç dosyası (iki zip ve `SHA256SUMS.txt`) doğrulanınca yayımlanır, yayımlanmış bir sürüm yeniden yazılmaz. CI ayrıca zip'teki exe'leri ve x64/x86 birim testlerini çalıştırır.

### WinDivert'i değiştirmek (LGPL)

WinDivert, LGPL v3 ya da GPL v2 (çift lisans) ile dağıtılır; kaynak kodu <https://github.com/basil00/WinDivert> deposundadır. Sürüm (release) derlemelerinde TurkishDPI, kendisiyle gelen `WinDivert.dll`'in ve sürücünün SHA-256 özetini derleme sırasında exe'ye gömer ve özeti tutmayan bir DLL/sürücüyü yüklemez (hata 1006). Makefile, `$(WINDIVERT)` klasöründe bu dosyalar yoksa özet gömmez (özet gömülmeden derlenen exe bu denetimi yapmaz); resmi sürümleri üreten CI ise dosyalar yoksa derlemeyi durdurur. Kendi derlediğiniz ya da değiştirdiğiniz bir WinDivert'i kullanmak için TurkishDPI'ı o klasörle yeniden derleyin:

```bash
make ARCH=x86_64 WINDIVERT=/yol/WinDivert-klasörü
```

Klasörün düzeni resmi arşivle aynı olmalıdır: `include/windivert.h` ile `x64/` (ve x86 için `x86/`) altında `WinDivert.dll` ve `WinDivert64.sys` (x86'da ayrıca `WinDivert32.sys`). Makefile özetleri bu dosyalardan hesaplar (`WINDIVERT_DLL_SHA256`, `WINDIVERT_SYS64_SHA256`, `WINDIVERT_SYS32_SHA256`).

## Lisans ve teşekkür

Apache License 2.0 — ayrıntılar için [LICENSE](LICENSE) ve [NOTICE](NOTICE).

- [umutxyp/Shroudly](https://github.com/umutxyp/Shroudly) — motor çekirdeği: `src/engine/core/` ve `engine.c`'nin IPv4 paket yolu (MIT, metni [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt))
- 1.x sürümleri [ValdikSS/GoodbyeDPI](https://github.com/ValdikSS/GoodbyeDPI) tabanlı bir motor kullanıyordu (Apache 2.0); 2.0'da o kod kaldırıldı.
- [WinDivert](https://reqrypt.org/windivert.html) 2.2.2 — basil00 (LGPL v3 ya da GPL v2, çift lisans; kaynak: <https://github.com/basil00/WinDivert>). Zip'te değiştirilmeden, imzalı haliyle gelir; bkz. yukarıdaki *WinDivert'i değiştirmek* bölümü.

Logo ve simgeler bu projeye özeldir (`tools/make_icons.py` ile üretilir).

> Bu yazılım yalnızca erişim hakkınız olan içeriklere ulaşmak içindir; kullanımından doğan sorumluluk kullanıcıya aittir.
