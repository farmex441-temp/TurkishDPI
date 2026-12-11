## TurkishDPI 3.1.0

Yayım tarihi: [[DATE-310]]. Bu sürüm 3.0.0'ın üstüne küçük bir ekleme ve birkaç düzeltme getirir; yeni bir engel aşma tekniği ya da yeni bir pencere içermez.

**İndirme:** aşağıdaki `TurkishDPI-v3.1.0-x64.zip` (64 bit Windows, önerilen) ya da `TurkishDPI-v3.1.0-x86.zip` (32 bit). Zip'in tamamını bir klasöre çıkarın ve `TurkishDPI.exe`'yi çalıştırın. Dosyalar kod imzalı değildir; Windows SmartScreen uyarı gösterebilir. İndirmenizi `SHA256SUMS.txt` ile doğrulayabilirsiniz (`certutil -hashfile <zip> SHA256`).

**3.0.0 kullanıyorsanız:** otomatik güncelleme açıksa (varsayılan) 3.0.0 yeni sürümü kendisi indirir ve uygun bir anda kurar; kapalıysa pencerede **Güncelle →** düğmesine basın. Ayarlarınız ve öğrenilen bilgiler korunur.

[[VERIFY-UPDATE-310: result of the real update from 3.0.0]]

### Kullanıcıya görünen değişiklikler

**Şifreli DNS ölçümü (yeni; gizlilik açısından bilmeniz gereken tek şey)**

Bu sürümle program, şifreli DNS'in (DoH) bu ağda çalışıp çalışmadığını **ölçer**. Ölçtüğü şeyi kullanmaz: DNS çözümlemeniz yine eskisi gibi çalışır, şifreli DNS'e geçmez. Sonuç yalnızca tanı raporunda görünür; ileride şifreli DNS desteği gerekip gerekmediğine karar vermek için bir veri olarak ayrıldı.

- **Ne zaman:** tarama bitip koruma çalışır durumdayken, ağ başına günde en çok bir kez (zaman aşımında ya da yarıda kesilirse bir saat sonra yeniden). Taramanın ortasında yapılmaz; koruma açılışını geciktirmez.
- **Kime:** Cloudflare (`1.1.1.1`) ve Google'ın (`8.8.8.8`) şifreli DNS hizmetine birer sorgu. Sorulan ad her zaman `discord.com`'dur; ziyaret ettiğiniz sitelerle ilgili hiçbir bilgi gönderilmez.
- **Kim ne görür:** bu iki şirket bilgisayarınızın genel IP adresini, bu sabit adı ve bağlantının olağan teknik ayrıntılarını (zaman, TLS bilgileri) görür; internet sağlayıcınız 1.1.1.1 ve 8.8.8.8'e iki şifreli bağlantı kurulduğunu görür.
- **Ne saklanır:** yalnızca bilgisayarınızda, `TurkishDPI.ini` dosyasında (o ağın bölümünde: `du=` temiz bir UDP DNS doğru yanıt verdi mi, `dd=` şifreli DNS bu ağda çalıştı mı, `dm=` son ölçümün zamanı, `dt=` art arda zaman aşımı sayısı) ve tanı raporunda: şifreli DNS bu ağda çalıştı mı, temiz bir UDP DNS doğru yanıt verdi mi. Alınan cevabın kendisi saklanmaz. Günlükte yalnızca kod ve sayılar vardır. Rapor siz **Panoya kopyala**'ya basmadıkça hiçbir yere gitmez.
- **Ne zaman yapılmaz:** TurkishDPI'ın kapandığı, ağ türünü henüz denetlediği ya da sizin "Yine de çalıştır" dediğiniz ağlarda, giriş sayfası ya da saat uyarısı varken, Qustodio, Net Nanny ya da AdGuard görüldüğünde (bunlar yalnızca bu oturumda ağ türü denetimi yapıldıysa tanınır), duraklatılmışken ya da koruma çalışmıyorken (bu durumlarda ölçüm beklemede kalır), ağ kimliği bilinmiyorsa, internet yolu yoksa, ağ bilgisinin kaydedilmesine izin verilmeyen ağlarda ve `--selftest` sırasında.
- **Kapatmak:** programı kapatın, `C:\ProgramData\TurkishDPI\TurkishDPI.ini` dosyasının `[TurkishDPI]` bölümüne `DohMeasure=0` yazın, programı yeniden açın. Bu durumda şifreli DNS için hiçbir bağlantı kurulmaz.
- **Proje sözü değişmedi:** telemetri, hesap ya da analiz yoktur; geliştiriciye hiçbir şey gönderilmez. Yukarıdaki iki sorgu yalnızca adı geçen iki hizmete gider, sonuç yalnızca sizin bilgisayarınızda kalır.

**Pencereyi açınca denetim (yeni)**

Pencereyi gösterdiğinizde (tepsi simgesinden ya da tepsi menüsünden, ikinci başlatmayla), sıradaki bekçi denetimi beklenenden erken yapılır; böylece baktığınızda gördüğünüz durum eskimiş olmaz. Bu ek bir denetim değildir: zamanlanmış denetimin kendisi öne çekilir, günlük denetim sayısı değişmez. Şu durumlarda çekilmez: duraklatılmışken; bir başlatma ya da ağ değişimi bekliyorken; başka bir programla çakışma sorusu açıkken; ağ "Bu ağda kapalı" durumundayken; program internet yokken, taramada ya da hata durumundayken (yani durum "çalışıyor", "kısmen" ya da "beklemede" değilken); son denetim 2 dakikadan yeniyse; zamanlanmış denetime 30 saniyeden az kalmışsa; ya da en son öne çekilen denetimin bitişinden beri bir denetim aralığı geçmediyse (pencere hep açık olsa da denetim sayısı artmaz). Görev çubuğundan ya da Alt-Tab ile pencereyi öne getirmek bunu tetiklemez; tepsi simgesine tıklayıp simge durumundaki pencereyi açmak ise tetikler.

**Beklemede daha sık denetim (yeni)**

Hiçbir yöntem test sitelerini açamazken (program "Beklemede" iken) denetim aralığı en çok 3 dakikadır (ayarınız daha kısaysa o). Beklemede başlayan bir yeniden tarama yine beklemede biterse sonraki denetimler ayarlı aralığın tamamını kullanır; böylece 3 dakikada bir tam tarama döngüsü olmaz.

**Bekçide düzeltmeler**

- **DNS önbelleği:** bekçi artık her denetimde Windows'un bütün DNS önbelleğini boşaltmaz (varsayılan aralıkta günde yaklaşık 144 kez boşaltıyordu); yalnızca denetlenen adları boşaltır. Windows'un bu işlemi sunmadığı ya da bir adın boşaltılamadığı durumda o tur için eskisi gibi bütün önbellek boşaltılır. Tarama ve ilk başlatma sırasındaki denetim yine bütün önbelleği boşaltır.
- **"İnternet yok" demeden önce motorsuz kontrol:** bekçinin denetimi art arda iki kez başarısız olursa ve kontrol siteleri de açılmıyorsa program artık hemen "İnternet yok" demez: pencere "Yeniden başlatılıyor…" der, motoru durdurur ve kontrol sitelerini motor olmadan bir kez daha dener. Açılıyorlarsa bağlantıyı motorun bozduğu anlaşılır ve yeniden tarama yapılır (durdurulan yöntem taramaya "önceki yöntem" olarak bildirilir, böylece "sağlayıcı yöntemini değiştirmiş" notu ve öğrenme eskisi gibi çalışır); açılmıyorlarsa durum "İnternet yok" olur.
- **Ağ türü tanısında DNS soruları:** kontrol sitelerinin adları için ağın DNS'ine sorulan sorular artık birbirini beklemeden, aynı 5 saniyelik süre sınırı içinde sorulur; hiç cevap vermeyen bir DNS tanıyı onlarca saniye uzatmaz.

### Değişmeyenler

Pencere, motor ve profiller, ödeme koruması, güncelleme ve kaldırma yolu, öğrenme kuralları 3.0.0 ile aynıdır. Telemetri yoktur. Ağ türü tanısı, okul ve iş yeri ağlarında durma ve tanı raporu 3.0.0'daki gibidir (rapora iki alan eklendi: şifreli DNS ölçümünün iki sonucu).

### Teknik değişiklikler

- Şifreli DNS ölçümü: `dohm.c` (saf kurallar), `dohreq.c` (WinHTTP ile iki istek; sertifika zinciri ve süreler hiçbir zaman gevşetilmez, sertifikadaki ad DoH adıyla eşleşmezse istek gönderilmeden kapatılır), `m1.c` (denetleyiciye bağlantı). Günlükte `EV type=dohm` satırı (yalnızca kod ve sayı).
- Denetleyici kuralları `ctlrules.c`'de saf kalır (öne çekme, bekleme aralığı, bekçinin bağlantı kararı); DNS cevap ayrıştırıcısı `dnswire.c`'de.
- 40 birim testi (3.0.0'da 38), 11 fuzz hedefi (3.0.0'da 10).

### Ne denendi, ne denenmedi

**Denendi:**
- 3.1.0'daki değişiklikler birim testleriyle ve CI ile denetlendi: saf kurallar (`ctlrules_test`, `probe_loop_test`, `m1_test`, `dohreq_test` ve diğerleri; 40 test, x64 ve x86), her paket birleşmeden önce ikinci bir mühendisçe bağımsız incelendi. Şifreli DNS ölçümünün iki isteği ayrıca gerçek uç noktalara karşı, yönetici izni olmadan, ayrı bir deneme aracıyla (`tests/doh_probe.c`) denendi.
- Bekçide yapılan değişiklikler (DNS önbelleği, motorsuz kontrol, "Yeniden başlatılıyor…") ikinci bir inceleyiciden geçti, ancak bu metin yazılırken gerçek bir hatta çalıştırılmamıştı.

[[VERIFY-310: result of the elevated run of the 3.1.0 build]]

**Denenmeyenler (bu sürüm için hiç denenmedi, yukarıdaki satır doldurulana kadar):**
- Uygulamanın içinden şifreli DNS ölçümünün gerçek bir hatta yapılması; pencereyi açınca öne çekilen denetimin ve bekleme aralığının gerçek zamanlaması; bekçinin motorsuz kontrol yolu.
- Windows 7/8.1 (şifreli DNS ölçümünün sertifika yolu orada denenmedi; o durumda sonuç "bilinmiyor" kalır), IPv6, Türk Telekom dışındaki sağlayıcılar, gerçek bir okul, iş yeri ya da otel ağı.
- 3.0.0'ın denenmeyenleri de geçerlidir (bkz. `docs/RELEASE-NOTES-3.0.0.md`).

### Bilinen sınırlamalar

- Çalışırken beklenmedik biçimde kapanan motor için bir çökme kuralı vardır (10 dakika içinde art arda kapanmalar sayılır). Ama etkinleştirilir etkinleştirilmez ölen bir motor bu kurala girmez; böyle bir motor tekrar tekrar başlatılabilir ve başlatma kayıtları yalnızca mevcut kurallara göre tutulur. Bu iş 3.1.0'a alınmadı.
- Şifreli DNS yalnızca ölçülür. Gerçek DNS çözümlemesinde DoH kullanımı 3.1.0'dan çıkarıldı; ölçüm sonuçları ileride buna ihtiyaç olup olmadığını göstermek içindir.
- Pencereyi görev çubuğundan ya da Alt-Tab ile öne almak denetimi öne çekmez (yalnızca tepsiden ya da ikinci başlatmayla açmak çeker).
- Bozuk bir IPv6 yolu olan hatta, tarayıcılar çalışsa bile bağlantı denetimleri zaman aşımına uğrayıp "İnternet yok" diyebilir (2.1.0'dan beri böyle).
- Bilgisayara kurulu, TurkishDPI'ın tanımadığı bir HTTPS filtreleme ya da ebeveyn denetimi programı, bir bağlantı kesintisinden sonra "Bu ağda kapalı" kararına yol açabilir.
- IP adresinden engellenen siteler VPN olmadan açılamaz; site kontrolü bunu söyler.
- Ağın kimliği başka ağlarla paylaşılıyorsa "Yine de çalıştır" seçimi diske yazılmaz, yalnızca program açık kaldığı sürece hatırlanır; ama onay penceresi yine de "Bu seçim bu ağ için hatırlanır" der. Bu cümle düzeltilmedi (3.1.0'a alınmadı).
- Dosyalar kod imzalı değildir. Güncelleme denetimleri bozuk ya da yolda değiştirilmiş indirmeyi yakalar; GitHub hesabının kendisinin ele geçirilmesine karşı koruma sağlamaz.
- WinDivert sürücüsü bazı antivirüslerde "WinDivert/RiskTool" olarak işaretlenir; bu, WinDivert kullanan her araçta görülen bir yanlış alarmdır.
- ARM işlemcili Windows desteklenmez. Windows hizmeti olarak değil, oturum açılışında görev olarak çalışır.
