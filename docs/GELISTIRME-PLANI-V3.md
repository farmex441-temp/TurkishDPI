# TurkishDPI geliştirme planı: v2.2.0, v3.0.0, v3.1.0

Tarih: 2026-12-06. Başlangıç noktası: yayımlanmış v2.1.0 (`main` = `bcde852`). Çalışma dalı: `dev/v3`.

Durum: **taslak 2** (dört eleştirmen ajanın tartışmasından sonra düzeltildi; neyin değiştiği bölüm 9'da). Son güncelleme: 2026-12-07 gece. Sonradan verilen kararlar bölüm 1'in sonunda, bölüm 8'de ve bölüm 10'da; eski metin bu kararlarla çeliştiği yerde işaretlendi.

Bu plan beş isteğe dayanıyor: (1) program hızlansın, gerekirse Rust'a geçilsin; (2) arayüz Figma ile baştan, daha sade, sade animasyonlu ve profesyonel tasarlansın; (3) programın "yapay zekâsı" insanların internetini daha iyi öğrensin; (4) hatalar düzelsin; (5) okul internetinde açılmayan siteler için araştırma yapılsın ve mümkün olan sağlansın.

Dört araştırma raporu `docs/arastirma/` altında: `rust-gecisi.md`, `okul-aglari.md`, `ogrenme-ve-hatalar.md`, `arayuz-yonu.md`. Bu belge onların ve tartışmanın özetidir. Raporlarla bu plan çelişirse plan geçerlidir (raporlardaki bazı öneriler tartışmada reddedildi).

## 1. Özet

- **Rust programı hızlandırmaz.** Ölçülen gecikmeler ağ turları, sürücü ve işlem başlatmadır; paket başına maliyet ölçüm gürültüsünün içinde (motor açık/kapalı 81/85 ms). Dört eleştirmenin dördü de baştan yazımı reddetti.
- **Hız işleri önce ölçülecek.** İlk taslaktaki üç hız fikrinden ikisi kodla çelişti (bölüm 2.2). Kesin olan: kullanıcının hissettiği beklemeler bilinen ağdaki açılış değil (zaten yarım saniye), ilk tarama ve site kontrolü. Oradaki süreyi zaman aşımları belirliyor.
- **Rust: küçük bir pilot, ağdan gelen baytları okuyan kodda** (DNS ayrıştırıcı). Kazancı hız değil bellek güvenliği. Derleyiciyi kurmak için iznin gerekiyor; izin gelmeden başlamaz.
- **Arayüz baştan tasarlanacak, aynı teknolojiyle çizilecek.** Mevcut arayüz bağımsız değerlendirmede 40 üzerinden 23 aldı. Yeni tasarım: sekmeler yerine tek ana ekran, kırmızı yalnız hata için, açık tema, kısa geçişler. Tasarım Figma'da yapılır; renk/ölçü/süre değerleri depodaki tek bir dosyadan koda üretilir.
- **Öğrenme sistemi:** önce hataları ve yanlı kayıtları düzelt, sonra teşhisi karara sok ve kullanıcının kendi sitelerini ayrı izle. İlk taslaktaki üç tasarım (sıralama formülü, "yöntem değişti" kuralı, ulaşılamaz hedef kuralı) tartışmada hatalı bulundu ve düzeltildi.
- **On beş hata bulundu;** ikisi kullanıcıyı doğrudan etkiliyor (kısmi kip çıkmaz sokak; kalıcı açılmayan bir site bütün öğrenmeyi bozuyor). Bunlar v2.2.0 için düzeltildi; ayrı bir 2.2.0 çıkmayacağı için v3.0.0 ile çıkacak.
- **Okul ağları için dürüst sonuç:** devlet okullarında filtre merkezî ve şifreli bağlantıyı kendi sertifikasıyla denetliyor; bunu hiçbir paket yöntemi aşamaz. Program bu ağı tanıyacak, açıkça söyleyecek ve orada **duracak** (bölüm 2.4). Engel ulusal engelse okulda da evdeki gibi çalışacak.
- **Sürümler (ilk plan):** v2.2.0 (hatalar + ağ teşhisi + tanı raporu), v3.0.0 (yeni arayüz + Sitelerim + teşhisin karara girmesi), v3.1.0 (şifreli DNS, pasif sinyal, sağlayıcı ön bilgisi, yöntem listesi, Rust pilotu).
- **Sürümler (7 Aralık 2026'dan beri geçerli):** ayrı bir v2.2.0 çıkmayacak; 2.1.0'dan doğrudan 3.0.0'a geçilir ve 2.2.0 için yazılanlar 3.0.0'ın içindedir. 3.0.0'ın ön sürümleri v2.99.0-rc1 (7 Aralık 2026) ve v2.99.0-rc2 (8 Aralık 2026) yayımlandı; 3.0.0 11 Aralık 2026 tarihinde yayımlandı (kodu rc2 ile aynı). v3.1.0 daraltıldı (tasarım belgelerinin bölüm 0'ı): şifreli DNS yalnızca ölçüm (M1), öğrenmede yalnızca A4, bir de `ctl.c` + değişmez testleri (C1, 3.0.0'dan buraya alındı); pasif sinyal, sağlayıcı ön bilgisi, yöntem listesi ve DoH bacağı kanıt gelene kadar ertelendi; Rust pilotu iznine bağlı.
- **v3.1.0 (ön sürümü v3.1.0-rc1 11 Aralık 2026'da yayımlandı; son sürüm değil):** yukarıdaki satırın v3.1.0 cümlesi yayımdan önce yazılmıştır. Hiçbir 3.1.0 yapısı gerçek bir sistemde çalıştırılmadığı için ön sürüm olarak çıktı; 3.0.0 güncel sürüm olarak kaldı. Yönetici izniyle bir gerçek çalıştırma geçerse aynı kod v3.1.0 olur. Yapılanlar: M1 (şifreli DNS yalnızca ölçüm), A4 ve 3.0.0'ın hata avından ertelenen küçük bekçi işleri ("küçük paket"). Yapılmayanlar: `ctl.c` + değişmez testleri (C1) ve çökme sayacı işi; DoH bacağı; pasif sinyal, sağlayıcı ön bilgisi, yöntem listesi (ertelendi). Rust pilotu iznine bağlı.

## 2. Kararlar ve gerekçeleri

Soru sorup beklemedim; her karar geri alınabilir tarafta. İtirazın varsa söyle, plan değişir.

### 2.1 Rust

| Seçenek | İş | Risk | Kullanıcının göreceği |
|---|---|---|---|
| A: her şeyi Rust'ta yeniden yazmak | 35–50 iş paketi (tahmin) | Çok yüksek: gerçek hatta doğrulanmış her davranış yeniden kanıtlanmalı; aylarca sürüm yok | Uzun süre hiçbir şey |
| B: parça parça (önce saf ayrıştırıcılar) | 25–40 paket, birkaç sürüme yayılır; her adımda durulabilir | Orta | Hiçbir şey değişmez |
| C: C'de kalmak | — | Düşük | — |

Karar: **C, yanında B'nin ilk adımı pilot olarak. A yapılmayacak.**

Baştan yazımın en güçlü savunması (eleştirmen dürüstçe kurdu): bütün kodu ajanlar yazıyor ve C'deki kurallar yorum satırlarında yaşıyor; Windows 7/8.1 hiç doğrulanmadı; antivirüs itibarı zaten her sürümde dosya özetiyle sıfırlanıyor; sen de kabul edilebilir dedin. Yine de hayır, çünkü:
- Hız hedeflerinin hiçbiri Rust istemiyor.
- On bir sürümde gerçek hatta doğrulanmış davranış (bayt bayt aynı paketler, güncelleyici işlemleri, klasör güvenliği kuralları) yeniden kanıtlanmak zorunda kalır.
- Rust'ın resmî Windows hedefleri Windows 10 ve üstünü istiyor.
- Rust'ın standart kitaplığı `bcryptprimitives.dll` içe aktarır; bu dosya bu makinede "KnownDLLs" listesinde değil. Yönetici yetkili bir exe için "exe klasöründen DLL yükleme" açığı olur; çözümü var ama ek kural ister.
- Kodun 14.500 satırı Win32 çağrısı; Rust'ta da `unsafe` olur.

Pilot (paket R1, v3.1.0): `dnswire` (uygulamanın DNS yanıt ayrıştırıcısı, 347 satır) Rust'ta `no_std` yazılır, C exe'ye statik kitaplık olarak bağlanır. İlk taslakta güncelleme paketi okuyucuyu seçmiştim; iki eleştirmen bunu çürüttü: o kod yalnızca SHA-256'sı doğrulanmış dosyayı okuyor, kazanç sıfıra yakın. Düşman girdi ağdan gelen DNS yanıtıdır.

Kabul: C ile bayt bayt aynı sonuç (mevcut testler + fuzz veri kümesi), içe aktarma tablosu değişmez, x64 ve x86 derlenir, çalışma zamanı bağımlılığı sıfır, exe büyümesi 60 KB'ın altında. Başarısızsa C sürümü kalır.

Ön koşul: bu makinede Rust derleyicisi yok. Kurmak indirme demek; **iznin gerekiyor.**

### 2.2 Hız

İlk taslaktaki üç fikrin tartışmadaki sonu:

| Fikir | Sonuç | Neden |
|---|---|---|
| Baştaki bağlantı kontrolünü kaldırıp motoru hemen başlatmak | **Değişti** | O kontrol, bağlantı yokken ~5 sn'de "çevrimdışı" demeyi sağlıyor. Kaldırılırsa Wi-Fi henüz gelmemiş açılışta (en sık durum) motor boşuna başlar ve süre ~10 sn'ye çıkar. Yeni hâli: kontrol **motorla aynı anda** yapılır; Windows "bağlantı yok" diyorsa motor hiç başlamaz |
| Duraklat/çıkış beklemelerini olay tabanlı yapmak | **Düştü** | Zaten olay tabanlı (`wait_or_cancel`, `probe.c:85`). "Yaklaşık 1 sn" bir üst sınırdı, ölçüm değildi. Olası gerçek neden: motorun 1 sn'lik düzgün kapanma süresi (`engine_proc.c:36`) |
| Profil değişiminde motoru yeniden başlatmamak | **Düştü** | Süzgeç metni profile bağlı (`policy.c:83`); tek tutamaçla yapılamaz. Yeni bir komut ayrıştırıcısı da yönetici yetkili motora yeni saldırı yüzeyi ekler |

Geçerli plan:

| # | İş | Sürüm |
|---|---|---|
| H0 | **Ölç.** Senin makinendeki günlükte 3 Aralık'tan beri her açılışın `start:` ve `cmd: … served after` satırları var. Bir kez yönetici izniyle (salt okuma) bu satırlar alınır: açılış süresi nereye gidiyor, komutlar kaç ms'de karşılanıyor, kaç örnek var. 567 ms bugün tek ölçüm | **Yapıldı** (7 Aralık 2026; sonuçlar bölüm 10) |
| H1 | Bilinen ağda bağlantı kontrolü motorun başlatılmasıyla **aynı anda** yapılır; önce Windows'un kendi bağlantı bilgisine bakılır (ağ trafiği yok) | 2.2.0 |
| H2 | Kullanıcının hissettiği beklemeler: ilk tarama ve site kontrolü. Başarısız bir profil bugün 5–6 sn zaman aşımı bekliyor (`app.c:266`, `1372`); on profil = bir dakikaya yakın. Ölçümden sonra: zaman aşımını aynı turda ölçülen kontrol sitesi süresine göre kısalt | Açık: H0 verisi var, EV satırı henüz az (8); 3.0.0'a girmedi |
| H5 | `--tray` ile başlarken pencere ve GDI+ ilk gösterime kadar kurulmasın | 3.0.0 (yeni arayüzle) |
| H6 | Tam taramada birkaç profili aynı turda denemek | Yapılmıyor; H2 ölçümü yetersiz kalırsa yeniden bakılır |

### 2.3 Arayüz

- **Yerleşim:** tek ana ekran + geri tuşlu alt sayfalar (Ayrıntılar, Ayarlar, Site kontrolü). Ana ekranda tek soru ("Korunuyor muyum?"), tek durum, tek eylem yuvası.
- **Ana ekran sadeleşiyor** (eleştirmen ilk taslağın 6 banttan 8'e çıktığını gösterdi): ağ adı alt satıra katılır ("Ev Wi-Fi ağında engelli siteler açılıyor."), hız sayısı ana ekrandan kalkar, "Ayrıntılar" alt satırda "Duraklat"ın karşısına geçer.
- **Duraklat yerinde durur:** alttaki düğme "Duraklat" ↔ "Devam et" olarak aynı yerde değişir. Tepsi menüsüne "1 saat duraklat" eklenir (oyun ya da banka için duraklatıp unutanlar için).
- **Yeni durum: "Bu ağda çalışmıyor"** (kurum ağı; bölüm 2.4). Saat yanlışsa birincil düğme "Saat ayarlarını aç", giriş sayfası varsa "Giriş sayfasını aç".
- **Renk:** kırmızı yalnız marka simgesi ve hata. Birincil düğme nötr. Açık tema Windows ayarını izler.
- **Dil:** ana ekran, site kontrolü ve bildirimlerde DNS/SNI/TLS/TCP/IP/DPI/"paket"/"profil" yok ("profil" → "yöntem"). "İzleme listesi" yerine "Sitelerim". Değişkene ek getirilmez ("Sürüm 2.2.0 yüklendi").
- **Öğrenme görünür olur:** alt satırda dürüst anlar: "Bu ağ için öğrenilen yöntem kullanıldı.", "Sağlayıcı engelleme yöntemini değiştirdi; yeni yöntem bulundu."
- **Hareket:** 100–300 ms geçişler, yalnız solma (4 piksellik kaymalar GDI'da basamak basamak görünür, çıkarıldı). Sayfa geçişi 8 piksel kayma + solma kalıyor. Koruma açılınca halka tamamlanır, sonra onay işareti belirir (~300 ms): tek "oldu" anı. Uzun süren aramada donmuş halka yerine metin değişir ("Hâlâ deneniyor…"). "Animasyonları göster" kapalıysa hepsi anında; pencere gizliyken zamanlayıcı yok.
- **Teknoloji:** C + Win32 + GDI + GDI+ kalıyor. Ölçüm (aynı makine): GDI 2 MB özel bellek; Direct2D donanım 57 MB; Direct2D yazılım 7 MB.
- **Figma ve tek kaynak:** tasarım "TurkishDPI v3 UI" dosyasında (https://www.figma.com/design/egLE8rp74Z64lN1VhLkXXg). Değerlerin tek kaynağı depodaki `docs/design/tokens.json`; Figma değişkenleri ondan kurulur, `src/app/ui_tokens.h` ondan üretilir, karşıtlık denetleyicisi onu okur. Üreteç yalnız `[a-z0-9./-]` adlarını ve sayı ya da `#rrggbb` değerlerini kabul eder; derleme sırasında ağdan hiçbir şey çekilmez; CI başlığı yeniden üretip farkına bakar.
- **Beceriler:** `impeccable`, `make-interfaces-feel-better`, `transitions-dev`, `transitions-polish`, `figma:figma-use`, `figma-generate-library`, `figma-generate-design`.
- **Beceri araması hakkında dürüst not:** katalogda arama yaptım, yeni bir tasarım becerisi çıkmadı (iki arama boş döndü). Dışarıdaki `skills` komut satırı aracını çalıştırma isteğim izin sistemi tarafından reddedildi; tekrar denemedim. Kurulu olanlar bu iş için yeterli.
- Pencere boyutu: 400×520 ile 400×460 Figma'da yan yana denenir.

Bilinen sınır: Figma yazıyı GDI'dan farklı çizer. Son söz `--ui-preview` ekran görüntüsüdür.

### 2.4 Okul ve kurum ağları

Araştırmanın bulduğu (kaynaklar `okul-aglari.md` içinde):

| Ağ | Nasıl filtreliyor | TurkishDPI ne yapabilir |
|---|---|---|
| Devlet okulu (MEB) | Merkezî, kategoriye göre. Cihaza "MEB sertifikası" kurulması isteniyor; bu, şifreli bağlantının araya girilerek denetlendiği anlamına geliyor (resmî metin bunu söylemiyor; güçlü çıkarım). Sertifika kurulu değilse **bütün** şifreli siteler hata verir | Hiçbir paket yöntemi işe yaramaz |
| Üniversite (ULAKNET/eduroam) | Kullanım politikası, kişiye bağlı oturum, 5651 kaydı; çoğunlukla güvenlik duvarı | Engel sağlayıcıdan geliyorsa mevcut yöntemler; duvarın kendi filtresinde çoğunlukla işe yaramaz |
| KYK yurdu | DNS yönlendirme; VPN protokolleri engelli (kullanıcı raporu) | Şifreli DNS (kullanıcı raporu) |
| Özel okul, kafe | Çoğunlukla UTM cihazı ya da DNS filtresi; SMS'li giriş sayfası | Giriş sayfasını fark et; engel ulusal ise mevcut yöntemler |

**Çizgi (karar):**
1. Engelin nedeni ulusal/sağlayıcı engeliyse, okulda da evdeki gibi çalışır.
2. **Kurum ağı kararı** yalnız güçlü kanıtla verilir:
   - kontrol sitelerinin sertifika zinciri, Microsoft kök programında olmayan ve bilinen bir antivirüs üreticisine ait olmayan bir kökte bitiyor (ev antivirüslerinin HTTPS taraması bununla karıştırılmaz);
   - ya da sistemde proxy ayarı var **ve** doğrudan bağlantı başarısız.
3. Kurum ağı kararında: **motor durur**, arama yapılmaz, hiçbir şey kaydedilmez, şifreli DNS o ağda devreye girmez. Ana ekran "Bu ağda çalışmıyor" der. Gerekçe (iki eleştirmen ayrı ayrı istedi): düşük TTL'li sahte paketler ve ters sıralı parçalar olağan dışı trafiktir; kişiye bağlı kayıt tutulan bir ağda bunu öğrencinin adına yazdırmak ona zarar verir.
4. Zayıf işaretler (engelleyicinin yakınlığı, Firefox'un kanarya adı, 53 dışı kapıların kapalı olması) v2.2.0'da yalnız ölçülür ve tanı raporuna girer; karar değiştirmez. Evde yanlış "kurum ağı" demek programın asıl işini bozar; veri gelmeden kural konmaz.
5. **Yapılmayacaklar:** tünel/VPN/Tor, kendi sunucu, ağın sertifikasına ya da cihaz yönetimine dokunmak, kök sertifika kurmak, güvenlik duvarı imzalarından kaçmak, az bilinen DNS uçlarına sırayla geçmek, "okul filtresini aşar" diye tanıtmak.

Bilinen istisna (dürüstlük): program bugün bozuk kullanıcı proxy ayarını onarabiliyor (`sys_proxy_repair`). Proxy ağı kararında bu onarım yapılmaz.

Açık soru: BTK "Güvenli İnternet" aile profili abone (çoğu zaman ebeveyn) tarafından seçiliyor. Bugünkü hibrit DNS onu da etkisiz kılıyor olabilir; nasıl filtrelediği doğrulanmadı. Bölüm 8'de.

Arkadaşların için pratik sonuç:
- Okulun hattı sıradan bir sağlayıcı hattıysa: v2.2.0 ile siteler evdeki gibi açılır.
- MEB ağı, sertifika kurulu değil: tarayıcıda her site sertifika hatası verir. Program "Bu ağda çalışmıyor" der ve durur. Bu, programın değil ağın koşulu.
- Okul kendi filtresini kullanıyor: program aşmaz.
- Hangisi olduğunu bugün bilmiyoruz. **Tanı raporu** (paket F1) bunun için: arkadaşın "Raporu kopyala"ya basar, kimliksiz bir metin çıkar, sana yollar.

### 2.5 "Yapay zekâ": öğrenme sistemi

Bu bir istatistik ve karar sistemi; sinir ağı ya da dil modeli değil ve olmayacak. On seçenek ve günde birkaç sonuçla bir model ölçülebilir kazanç getirmez; açıklanabilirliği ve küçük ayak izini bozar. Rastgele keşif de yok: her keşif bağlantı koparır. Dört eleştirmenden ikisi bunu ayrıca inceledi ve doğru buldu. README "kendi kendine öğrenir" diyecek, "yapay zekâ" demeyecek.

Kullanıcının hissedecekleri: "Kısmen aktif"te takılı kalmamak; kendi sitelerinin ayrı izlenmesi; açılmayan bir sitenin neden açılmadığını tek cümleyle görmek.

Yapılacaklar ve tartışmada düzeltilenler:

1. **Sıralama: Wilson alt sınırı.** İlk taslaktaki formül hatalıydı: hiç denenmemiş profili (0,50) bir kez çalışmış profilin (0,33) önüne koyuyordu. Doğrusu (yüzde birlik sayaçlarla, tam sayı): `pay = O + 50 − karekök(100·O·F/T + 2500)`, `puan = pay / (T + 100)`. Sonuç: 0/0 → 0; 1/1 → 0,50; 4/4 → 0,80; 15/16 → 0,85; 20/20 → 0,95. Denenmemiş profiller sıralamayla değil yalnız keşif kuralıyla öne gelir. Hız iki kez sayılmaz.
2. **Unutma tek mekanizma artı takvim:** her yeni sonuç eskileri 0,95 ile çarpar (yaklaşık 20 etkili deneme) + 14 günlük yarılanma. 20 deneme sınırı kalkar (gereksizleşiyor).
3. **Yanlı kayıtlar kalkar:** hızlı başlangıç günde en çok bir başarı yazar; bağlantı yokken ve ağ değişirken kayıt yazılmaz; gün asla geri gitmez.
4. **"Sağlayıcı yöntem değiştirdi" kuralı (v3.0.0):** ilk taslaktaki kural sıradan bir site kesintisinde tetiklenirdi. Yeni kural: aynı taramada mevcut yöntem yine başarısız **ve** başka bir yöntem aynı hedefleri açıyor **ve** başarısız hedeflerin teşhisi "ad tabanlı engel". O zaman yalnız mevcut yöntemin kaydı yaklaşık 4 etkili denemeye indirilir.
5. **Ulaşılamaz hedefler (v3.0.0):** ilk taslaktaki "IP engelli hedef 7 gün sayılmaz" kuralı, bir yöntemle açılabilecek siteleri gizleyebilirdi. Yeni kural:
   - IP engeli testi motor durmuşken ve o siteye son 60 sn'de bağlantı kurulmamışken yapılır; iki çözücünün bütün adresleri denenir;
   - aynı karar en az 10 dakika arayla iki kez çıkmalı;
   - "ad yok" kararı yalnız aynı turda temiz çözücü bir kontrol adını çözebiliyorsa;
   - sabit 7 gün yerine ucuz yeniden denetim: 1 saat, 6 saat, 24 saat, sonra 3 günde bir;
   - zorunlu hedef kümesi hiç boş kalmaz: kalırsa "doğrulanacak bir şey yok" denir, hiçbir şey kaydedilmez;
   - yalnız-DNS kipi teşhisle seçilmez; sıradan bir aday olarak denenir.
6. **Sitelerim (v2.2.0'da kural, v3.0.0'da arayüz):** yerleşik kontrol siteleri bir yöntemin çalışıp çalışmadığını belirler; kullanıcının yazdığı siteler ayrı izlenir, gösterilir, silinebilir ve "kazanan yöntem" ölçütünü tek başına kilitleyemez.
7. **Kanıt altyapısı.** İlk taslaktaki "sağlayıcı kurallı benzetim, eskiyle yeniyi karşılaştırır" fikri döngüseldi: kuralları biz yazarsak kendi varsayımlarımızı ölçeriz. Yerine:
   - **v2.2.0:** günlüğe her deneme/kontrol için tek satırlık yapılandırılmış kayıt (`EV …`: tür, yöntem, hedef başına sonuç ve süre, kontrol sonucu, neden). Ad yerine sıra numarası. Gerçek izler böyle birikir.
   - **v3.0.0 (7 Aralık 2026 kararıyla v3.1.0 dalında, C1):** denetleyicinin karar döngüleri değiştirilmeden `ctl.c`'ye taşınır; bütün yan etkiler bir işlem tablosundan geçer. Testler aynı üretim kodunu sahte bir dünyaya bağlar ve **değişmezleri** rastgele olay dizileriyle sınar: bağlantı yokken kayıt yok; ağ değişirken kayıt yok; günde en çok N motor yeniden başlatma; hedefler açılınca kısmi kipten çıkılır; gün geri gitmez; zorunlu küme boş kalmaz.
   - Sonra gerçek izlerin yeniden oynatılması. Sınırı: yalnız gerçekten denenmiş yöntemler yargılanabilir.
8. **v3.1.0'a ertelenenler** (tartışma kazançlarını şüpheli buldu):
   - Pasif sinyal: oran ölçüsü düştü (motor her bağlantıyı böldüğü ve engelsiz siteler zaten açıldığı için sağlayıcı değişimini göremez). Kalan hâli: yalnız kullanıcının kendi siteleri için, motorun ikinci bir **salt dinleme** tutamacıyla (gecikme eklemez, paket düşüremez). Motor ad özeti değil sıra numarası bildirir. Pasif tetik yalnız bir etkin kontrol planlar (10 dakikada en çok bir), öğrenmeye yazmaz.
   - Sağlayıcı ön bilgisi: yalnız ilk denemenin sırasını belirler; tek ağ tek oy.
   - Yöntem araması: koordinat araması yerine gözden geçirilmiş, sıralı, 15–25 adaylık sabit liste; yalnız bütün profiller başarısızsa, teşhis "uzaktaki ad tabanlı engel" diyorsa ve ağ kurum ağı değilse; kazanan iki kez doğrulanır.

Gizlilik: gezinti geçmişi diske yazılmaz, günlüğe girmez, hiçbir yere gönderilmez. `EV` satırlarında site adı yok.

### 2.6 Şifreli DNS (v3.1.0)

- İstemci uygulamada çalışır; motor yalnız "izlenen sorguya yanıt koy" adımını yapar.
- **Kendiliğinden yalnız şu durumda açılır:** hibrit DNS o ağda sağlayıcı zehirlemesini ya da 53. kapının ele geçirildiğini kanıtlamışsa ve ağ kurum ağı değilse. İlk taslaktaki "kanarya adı filtre diyorsa açma" kuralı düştü: o adı ağın kendi çözücüsü yanıtlar, yani her sağlayıcı tek yanıtla herkes için kapatabilirdi.
- Sabit, büyük çözücü listesi (adres + TLS adı gömülü). Başarısızlık görünür olur ("şifreli DNS kullanılamıyor"); sessizce düz DNS'e düşülmez.
- Her yanıt sahte yanıt denetiminden geçer. Ödeme koruması öğrenmesi yalnız zincir kök programındaki bir kökte bitiyorsa.
- Yeni ayrıştırıcı ilk günden fuzz edilir. Kod yazılmadan önce ayrı tasarım incelemesi (paket D1).

### 2.7 Sürümleme

- **v2.2.0 (küçük ve hızlı; ayrı sürüm olarak çıkmayacak, v3.0.0'ın içinde):** doğrulanmış hatalar, sıralama düzeltmesi, ağ türü teşhisi ve kurum ağında durma, tanı raporu, `EV` günlük satırları, güncelleme günlüğü düzeltmesi, metin düzeltmeleri ("profil" → "yöntem", günlük dosyasına yönlendiren hata metni), H1.
- **v3.0.0:** yeni arayüz, Sitelerim sayfası, teşhisin karara girmesi, H5 (ve v2.2.0'ın bütün işleri). `ctl.c` + değişmez testleri v3.1.0'a kaydı; H2 açık.
- **v3.1.0 (daraltıldı; ön sürümü v3.1.0-rc1 11 Aralık 2026'da yayımlandı):** yapılanlar: M1 (şifreli DNS için yalnızca ölçüm), A4, küçük paket (bekçi yalnızca denetlenen adları DNS önbelleğinden siler; "İnternet yok" demeden önce motorsuz kontrol ve "Yeniden başlatılıyor…"; ağ türü tanısındaki DNS sorguları sürenin içinde). Yapılmayanlar: C1 (`ctl.c` + değişmez testleri) ve onunla bağlı "hemen ölen motor çökme kuralına girsin" işi (yedek liste 1. madde); DoH bacağı (şifreli DNS'in gerçek çözümlemede kullanılması). Pasif sinyal, sağlayıcı ön bilgisi, yöntem listesi ertelendi; Rust pilotu iznine bağlı.

İlk taslak her şeyi 3.0.0'a koymuştu; iki eleştirmen yeni arayüzün en riskli yeniden düzenlemeye rehin kaldığını gösterdi.

## 3. Ölçülebilir hedefler

| Ölçü | Bugün (v2.1.0) | Hedef | Nasıl ölçülecek | Sürüm |
|---|---|---|---|---|
| Bilinen ağda motor hazır | 567 ms (tek ölçüm). H0: motor ortanca 552 ms (348–598), koruma ortanca 1094 ms (899–1328); n=8, en az 10 açılış hedefinin altında | H0'dan sonra belirlenecek; kötüleşmez | Günlükteki `start:` satırları, en az 10 açılış | 3.0.0 |
| Bağlantı yokken "çevrimdışı" kararı | ~5 sn | Kötüleşmez | Aynı | 2.2.0 |
| Kısmi kipten kendiliğinden çıkış | Yok (hata) | Var | Saf işlev birim testi | 2.2.0 |
| Bağlantı kopukken yazılan başarısızlık | Var (hata) | 0 | Birim testi (2.2.0 işi), değişmez testi (C1, 3.1.0) | 3.0.0 / 3.1.0 |
| Sertifika hatasında profil araması | Var | Yok | `diag` birim testleri | 2.2.0 |
| İlk tarama, en kötü durum (hiçbir profil çalışmıyor) | Hesapla ~50 sn (10 × 5 sn); ölçülmedi. H0: bir profil denemesi ortanca 5 sn, en çok 32 sn (n=100, eski sürümler dahil) | Önce ölç, sonra hedef | `EV` satırları | H2 ile |
| Site kontrolü, en kötü durum | Hesapla ~60 sn (10 × 6 sn); ölçülmedi | Önce ölç, sonra hedef | `EV` satırları | 3.0.0 |
| Çıkış süresi | Ölçülmedi | Önce ölç | Dışarıdan (işlemin bitişi), betikle | 2.2.0 ölçüm |
| Motorun eklediği gecikme | 0–6 ms | Kötüleşmez | `--selftest` | hepsi |
| Karşıtlık (WCAG) | Elle | Bütün renk çiftleri otomatik denetimden geçer | `tokens.json` denetleyicisi | 3.0.0 |
| Taşan yazı / çakışan denetim | Ölçülmüyor | 0 | `--ui-preview` raporu; tam matris %100 koyu ve açık, diğer ölçeklerde örnekleme | 3.0.0 |
| Ekran okuyucu: adsız odaklanabilir öğe | 0 | 0 | `uia_probe` dökümü, gerçek uygulamada | 3.0.0 |
| Boşta bellek | 16 MB / 7 MB özel | ≤ 18 MB / ≤ 8 MB | Ölçüm betiği, gerçek uygulama | 3.0.0. Tek ölçüm (7 Aralık, yerel derleme, sessiz açılış): karardan sonra 18 MB / 5,7 MB özel |
| Exe boyutu (x64) | 1.158.531 bayt | ≤ +150 KB | CI | 3.0.0. v2.99.0-rc1'in CI exe'si 1.542.136 bayttı (+383.605; dökümü 2026-12-08 gecesi çıkarıldı: %58 kod, %27 simge tablosu). Boyut paketinden sonra (dev/v30 838ca8a, CI) **1.280.859 bayt (+122.328): hedef tutuyor**; x86 1.364.293 |

Kapı olmayan yol göstericiler: arayüzün bağımsız ajan puanı (23/40'tan yukarı; tekrarlanabilir değil, bu yüzden kapı değil) ve iki üç gerçek arkadaşla beş dakikalık deneme ("bir site açılmıyor, ne yaparsın?"). İkincisini ancak sen yapabilirsin.

Ölçülemeyeceği için çıkarılanlar: "yeni engelin 30 sn'de fark edilmesi" (istek üzerine sağlayıcı engeli yaratılamaz; v3.1.0'da bekleme kipinde ölçülmesi düşünülmüştü, daraltılmış v3.1.0'da yok), "arkadaş raporlarından boşuna arama sayısı".

## 4. Hatalar

"Doğrulandı": bulguyu ilgili satırlarda kendim ya da ikinci bir eleştirmen okudu mu.

| # | Hata | Etki | Doğrulandı | Sürüm |
|---|---|---|---|---|
| A1 | Kısmi kip çıkmaz sokak: hiçbir profil çalışmazsa eşik 0 olur, nöbetçi hep "sağlıklı" der; hedefler sonradan açılsa da "Kısmen aktif" kalır (`app.c:1154`, `1188`) | Yüksek | Evet (iki kez) | 2.2.0 |
| A5 | Site testiyle öğrenilen site her ağ için kalıcı zorunlu hedef; silinemiyor. Site kapanırsa hiçbir profil "kazanan" olamaz, her tarama 10 profili gezer, hepsine başarısızlık yazılır (`config.c:146`, `app.c:1377`) | Yüksek | Evet (iki kez) | 2.2.0 |
| A3 | Tarama sırasında bağlantı koparsa sonraki bütün profiller başarısız kaydedilir (`app.c:1083`) | Orta | Evet (eleştirmen) | 2.2.0 |
| A2 | Motor çökmesinden sonraki yeniden başlatma elle başlatma yolundan geçiyor; tek kötü kontrol kısmi kipe sokuyor (`app.c:2358`) | Orta | Evet (eleştirmen) | 2.2.0 |
| A4 | 8 hedef varken hızlı başlangıç turunda kontrol sitelerine yer kalmıyor (`app.c:1622`) | Orta; H1'in ön koşulu | Evet (iki kez) | 2.2.0 |
| A6, A7 | Ağ değişimi sırasında nöbetçi ya da site testi sonucu eski ağın bölümüne yazılıyor | Düşük–orta | Rapor | 2.2.0 |
| A8 | Saat geri alınıp düzeltilince öğrenilen geçmiş neredeyse sıfırlanıyor (`learn.c:155`, `184`) | Orta | Evet | 2.2.0 |
| A9 | Eski hata metni kalıyor; yanlış başlık, "Yeniden dene" kayboluyor | Dar | Rapor | 2.2.0 |
| A10 | Site öğrenilince penceredeki sonuçlar siliniyor (`config.c:170`) | Küçük | Evet | 2.2.0 |
| A11 | Çift sayılan başarısızlık, her hızlı başlangıçta yazılan başarı, gereksiz ini yazımı | Küçük | Rapor | 2.2.0 |
| B1 | Yinelenen DNS sorusu ikinci tablo girdisi alabiliyor; tutulan NXDOMAIN gerçek yanıttan sonra teslim ediliyor | Orta (VPN/şirket adları) | Rapor (ajan testle gösterdi) | 2.2.0 |
| B2 | Parçalanmış IPv4 UDP DNS yanıtının ilk parçası DNS yoluna giriyor (`decide.c:440`, parça koruması 454'te) | Düşük (büyük yanıtlar nadir) | Evet | 2.2.0 |
| B3 | TLS kaydı profillerinde "sahte paket zarar verdi" denetimi çalışmıyor | Düşük | Rapor | 2.2.0 |
| B4 | STATS sayaçları 32 bit işaretli | Görsel; yalnız TLS kaydı profillerinde günler içinde | Rapor | 2.2.0 |
| N1 | Sertifika hatası "TLS engeli" sayılıyor; proxy'li ağda her şey "engelli"; araya giren ağda kullanıcı "İnternet yok" görüyor (`diag.c:19`, `probe.c:242`, `app.c:944`) | Okul/kurum ağında yanlış davranış | Evet | 2.2.0 |
| S3 | Güncelleme günlüğü başka bir klasörde 14 güne kadar işlenebiliyor; aynı eski sürümün taze açılmış kopyasında sürücü dosyalarını silebilir (`system.c:2862`) | Nadir, kötü sonuçlu | Evet (eleştirmen) | 2.2.0 |

Kural: her düzeltmenin kararı saf bir işleve konur ve önce başarısız olan birim testi yazılır (`startplan.c` düzeni). `app.c` içinde sınanamayan akış değişiklikleri için günlük senaryosu yazılır. Gösterilemeyen bulgu düşer.

Motor düzeltmeleri (B1–B4) ayrı pakettir; inceleme risk bulursa v3.0.0'a kayar, sürümü bekletmez.

Doğrulanmamış yedi şüphe `ogrenme-ve-hatalar.md` bölüm C'de; ilgili paketlerin "önce doğrula" listesinde.

Devredenler: Pi-hole / `0.0.0.0` kararı; temiz çözücüye ulaşılamazken var olmayan adların yanıtsız kalması. (Sürücü dosyası eksik kopyanın açılış görevini silmesi 2.1.0'da düzeltildi.)

## 5. Çalışma düzeni

- **Ben (Fable):** paketleri ve kabul ölçütlerini yazarım, ajanların iddialarını kodda doğrularım, birleştiririm, ölçerim. Proje kodunu ben yazmam.
- **Opus ajanları:** motor, denetleyici, güvenlik, öğrenme, arayüz çekirdeği. **Sonnet ajanları:** testler, betikler, mekanik işler, belgeler.
- Her paket kendi dalında ve kendi çalışma kopyasında; iki ajan aynı dosyaya aynı anda dokunmaz.
- Önce test, sonra düzeltme. x64 ve x86 uyarısız; bütün birim testleri geçer.
- Yazan ajandan farklı bir Opus ajanı bağımsız inceler; bulguları ben doğrularım.
- GoodbyeDPI'dan kod, seçenek adı ya da bayt tablosu yok. Shroudly kodu alınırsa MIT atfı.
- Antivirüs ayarına dokunma, paketleme/gizleme yok; sembol tablosu duruyor.
- Yeni sistem DLL'leri (crypt32, wlanapi gibi) yalnız `load_system_dll` ile; statik içe aktarma yok.

Senin onayını isteyen adımlar: yönetici izinli ölçüm ve testler (UAC), VirusTotal taraması (sayfa CAPTCHA istiyor, onu ben çözemem), yayın. Oyun oynarken yönetici izinli iş başlatmayacağım.

## 6. İş paketleri

### v2.2.0, dalga 1 (paralel; dosyalar ayrık)

| Paket | Model | Dosyalar | İçerik | Kabul |
|---|---|---|---|---|
| **K1** Denetleyici hataları | Opus | `app.c`, `config.c`, `startplan.c/.h`, `engine_proc.c` (1 satır), `tests/startplan_test.c` | A1–A7, A9–A11 (öğrenme çağrıları hariç). A5: yerleşik hedefler ile kullanıcının siteleri ayrılır; "kazanan" ölçütünü yalnız yerleşikler belirler; kullanıcının siteleri izlenir ve gösterilir. A4: tura her zaman en az 2 kontrol sitesi girer | Her karar saf işlevde ve testli; mevcut testler geçer |
| **K2** Öğrenme | Opus | `learn.c/.h`, `smart.c`, `tests/learn_test.c` | A8; Wilson alt sınırı (bölüm 2.5 madde 1); tek unutma çarpanı; "günde en çok bir hızlı başlangıç başarısı" için API | Tablo testleri (0/0, 1/1, 4/4, 15/16, 20/20 değerleri); eski ini kayıtları aynen okunur |
| **K3** Motor hataları + uzaklık notu | Opus | `dns.c`, `decide.c`, `engine.c`, `core/rawscope` (gerekirse), testler | B1–B4. Ek: düşürülen sahte RST için "engelleyici kaç atlama uzakta, sunucu kaç atlama uzakta" not satırı (adres ve ad yok; çalışma başına en çok birkaç satır) | Hata testleri; 1500 bayta kadar paketlerde 2.1.0 ile bayt bayt aynı çıktı |
| **N1** Ağ türü teşhisi | Opus | `diag.c/.h`, `probe.c/.h`, `sysdll.c/.h`, testler | Yeni olgular: giriş sayfası (Microsoft'un düz HTTP denetim adresi), saat sapması, proxy ayarı (yalnız okuma; **otomatik algılama/PAC çalıştırılmaz**), sertifika hatası ayrı olgu, zincirin kökü (kök programı / bilinen antivirüs / yabancı). Karar sırası: önce DNS zehirlenmesi (engel sayfasının sertifikası da uyuşmaz), sonra diğerleri. Sertifika hatasını yok sayan bağlantı istek göndermez ve başarı sayılmaz | Karar tablosu testleri; hiçbir ayar değişmez; en çok 5 ek bağlantı, yalnız başarısızlıktan sonra; içe aktarma tablosu değişmez |
| **S3** Güncelleme günlüğü | Opus | `updplan.c/.h`, `system.c` (günlük okuma/yazma), testler | Günlük exe'nin dosya kimliğine bağlanır (birim seri no + dosya kimliği); bir dosya yalnız içeriği işlemin yazdığı dosyayla aynıysa silinir/değiştirilir; pencere 14 günden 2 güne iner | Mevcut güncelleme testleri + yeni durumlar (taze açılmış aynı sürüm kopyası) |
| **UF** Figma tasarımı | Tasarım ajanı + ben | `docs/design/tokens.json`, Figma dosyası, `docs/design/V3-*.md` | Değişkenler (koyu, açık, yüksek karşıtlık), simgeler, bileşenler, ana ekran × bütün durumlar ("Bu ağda çalışmıyor" dahil), alt sayfalar, tepsi, hareket çizelgesi, metin tablosu | Karşıtlık tablosu; ikinci bir ajanın `impeccable` eleştirisi |

### v2.2.0, dalga 2 (dalga 1 birleştikten sonra)

| Paket | Model | Dosyalar | İçerik |
|---|---|---|---|
| **P1** Başlangıç ve teşhisin bağlanması | Opus | `app.c` (`start_prelude`, `fast_start`, site testi), `ui.c` (metinler, yeni durum), `uictl.h` | H1; N1 kararları başlangıçta ve site testinde; kurum ağı kapısı (motor durur, kayıt yok, proxy onarımı yok); K2 API'sinin bağlanması; `EV` günlük satırları; "profil" → "yöntem" ve hata metinleri |
| **F1** Tanı raporu | Sonnet | yeni `report.c/.h`, `tests/report_test.c`; düğme P1'den sonra | Yapılandırılmış beyaz listeden üretilir (günlük ayıklanmaz). İçerir: sürüm ve mimari; Windows ana sürümü; ağ türü kararı ve evet/hayır olguları; antivirüs üreticisi (yalnız sabit listeden ad); sağlayıcı etiketi (gömülü tablodan); yerleşik kontrol siteleri için yöntem başına sonuç ve el sıkışmanın bitişi; gecikme aralıkları; engelleyici uzaklığı (yakın/uzak). **İçermez:** hiçbir IP, MAC, ağ adı, site adı (kullanıcının siteleri dahil), kullanıcı/bilgisayar adı, yol, ağ kimliği, mutlak zaman, sertifika sahibinin adı. Kullanıcı kopyalamadan önce metnin tamamını görür |
| **V22** Sürüm | Ben | `version.h`, sürüm notları, README ("Okulda neden açılmıyor?"), CLAUDE.md | **Yapılmayacak** (7 Aralık 2026: ayrı 2.2.0 yok); belgeler V30'a katıldı |

### v3.0.0

| Paket | İçerik |
|---|---|
| **U3a** Arayüz altyapısı | `tokens.json` → `ui_tokens.h` üreteci, açık tema, canlandırma saati, önbellekli katman, önizlemede taşma/çakışma raporu |
| **U3b–U3e** | Ana ekran + gezinme; Ayrıntılar; Ayarlar + Sitelerim (silme) + "dokunulmayacak siteler"; Site kontrolü sayfası; tepsi menüsü ve "1 saat duraklat" |
| **C1** `ctl.c` | Karar döngüleri değiştirilmeden taşınır; yan etkiler işlem tablosundan; değişmez testleri. **v3.1.0 dalına taşındı** (7 Aralık 2026); **3.1.0'da yapılmadı** (sahibinin kararı: sürümden çıkarıldı; saf kurallar `ctlrules.c`'de kalmaya devam ediyor) |
| **L2** Teşhis → karar | Bölüm 2.5 madde 4 ve 5 |
| **H2, H5** | Tarama zaman aşımları (ölçümden sonra; açık); tembel pencere kurulumu (yapıldı) |
| **V30** Sürüm | Yapıldı: ön sürümler v2.99.0-rc1 (7 Aralık 2026) ve v2.99.0-rc2 (8 Aralık 2026) yayımlandı; 3.0.0 11 Aralık 2026 tarihinde yayımlandı (rc2'nin kodu + `version.h` 3.0.0); sürüm notları `docs/RELEASE-NOTES-3.0.0.md` |

### v3.1.0

İlk plan: D1 (şifreli DNS tasarımı) → D2; pasif sinyal (salt dinleme tutamacı); sağlayıcı ön bilgisi; yöntem listesi (G1 kimlik/geçerlilik aracıyla); R1 Rust pilotu (iznine bağlı).

**Sonuç:** 3.1.0'ın ön sürümü v3.1.0-rc1 11 Aralık 2026'da yayımlandı (gerçek sistemde çalıştırılmadığı için normal sürüm değil). Yapılanlar: **M1**, **A4**, küçük paket (bekçinin adlara özel DNS boşaltması, motorsuz kontrol, ağ türü DNS sorgularının süre sınırı). Yapılmayanlar: **C1** ve çökme sayacı işi (3.0.0 hata avından ertelenen "etkinleşir etkinleşmez ölen motor çökme kuralına girsin", C1 ile birlikte), DoH bacağı (yalnızca ölçüm yayımlandı), pasif sinyal, sağlayıcı ön bilgisi, yöntem listesi, IPv6 hızlı geri dönüş, "Bu seçim bu ağ için hatırlanır" cümlesi, kök başına "Yine de çalıştır" belleği.

Geçerli kapsam (eleştiriden ve 7 Aralık kararlarından sonra, yayımdan önceki hâli): **M1** (şifreli DNS yalnızca ölçülür, DoH bacağı kanıt gelene kadar yok; `docs/design/D1-SIFRELI-DNS.md` bölüm 0), **A4** (D3 tasarımının bölüm 0'ı, `dev/v31` dalında), **C1**, 3.0.0'ın hata avından ertelenenler (bölüm 10). Pasif sinyal, sağlayıcı ön bilgisi ve yöntem listesi ertelendi; R1 iznine bağlı.

### Yapılmayacaklar

- Rust'ta baştan yazım; Rust arayüz kitaplıkları; Direct2D donanım çizimi; Mica ve özel pencere çerçevesi.
- Tünel, VPN, Tor, kendi sunucu; ağ sertifikasına dokunma; kurum ağında herhangi bir aşma denemesi.
- Sinir ağı / dil modeli; rastgele keşif; kendi kurallarımızla "kanıt" üreten benzetim.
- Çalışan motorda profil değişimi (H4); paket yolunda toplu alma.
- Telemetri: hiçbir veri dışarı gitmez. Tanı raporunu kullanıcı kendisi kopyalar.
- Windows hizmeti, ARM64, Linux: önceki kararlar geçerli.
- Antivirüs tespitinden kaçmak için paketleme ya da gizleme.

## 7. Riskler ve bilinmeyenler

- **Okul ağları bu makineden denenemez.** N1 birim testiyle ve arkadaşlarının tanı raporlarıyla doğrulanır. MEB'in bütün siteleri mi yoksa bazı kategorileri mi denetlediği bilinmiyor.
- **Kurum ağı kararının yanlış çıkması** evde programı durdurur. Bu yüzden yalnız iki güçlü kanıt kapı oluyor; antivirüs kökleri ayrı tutuluyor; zayıf işaretler yalnız raporlanıyor. Bilinen antivirüs listesi eksik kalabilir: listede olmayan bir ev antivirüsü "kurum ağı" dedirtir. Bu durumda kullanıcı raporu gelir ve liste büyür; ayrıca kök makinenin kendi deposundaysa ve her ağda aynıysa (ağ değişince değişmiyorsa) yerel yazılım sayılması P1'de değerlendirilecek.
- **K1, `app.c` içinde sınama dikişi olmadan çalışıyor.** Kararlar saf işlevlere çıkarılarak sınanıyor; akışın kendisi günlük senaryosu ve incelemeyle. Tam dikiş (`ctl.c`) v3.0.0'da.
- **Motor düzeltmeleri önerilen yöntemin çevresine dokunuyor.** Türk Telekom hattında kendi kendine test tekrarlanmadan yayımlanmaz.
- **Yeni arayüz `ui.c`'nin yarısından fazlasına dokunuyor.** Erişilebilirlik bugün sağlam; UIA dökümleriyle korunur.
- **Diğer sağlayıcılar hâlâ ölçülmedi** (yalnız Türk Telekom). Tanı raporları bu açığı da kapatmaya başlar.
- **Maliyet:** v2.2.0 için 8 paket + 8 inceleme; üç sürümün toplamı 50–60 ajan çalışması.

## 8. Senin kararına kalanlar (beklemiyorum; varsayılanı uyguluyorum)

| Konu | Varsayılan | Değiştirmek için |
|---|---|---|
| Günlükten açılış sürelerini okumak (H0; bir kez yönetici izni, salt okuma) | **Yapıldı** (7 Aralık 2026, uçtan uca test takımıyla) | — |
| Rust derleyicisinin bu makineye kurulması | Kurulmuyor, pilot bekliyor | "Rust'ı kur" de |
| Windows 7/8.1 desteği | Korunuyor | Bırakmak istersen söyle |
| Okul ağı çizgisi (bölüm 2.4) | Tanı, açıkla, dur | İtirazın varsa konuşalım; tünel eklemeyi yine önermem |
| BTK "Güvenli İnternet" aile profili | Bugünkü davranış sürüyor (hibrit DNS onu da etkisiz kılıyor olabilir; doğrulanmadı) | Aile profili tespit edilince durmasını istersen kurum ağı kapısına eklenir |
| Pi-hole gibi yerel reklam engelleyicinin `0.0.0.0` yanıtı | Bugünkü gibi sahte sayılıyor | Kabul edilsin dersen v3.0.0'a girer |
| Kod imzalama | Yok | Açık kaynak projeler için ücretsiz seçenek var (SignPath Foundation); başvuruyu senin yapman gerekir. Antivirüs yanlış alarmlarının gerçek çözümü bu |
| GitHub "About" metni "GoodbyeDPI tabanlı" diyordu | **Düzeltildi** (7 Aralık 2026) | — |
| Otomatik güncellemenin canlı denemesi, v2.1.0 dosyalarının VirusTotal taraması | Yapılmadı; ayrı bir deneme deposuna karşı güncelleme provası hazırlanıyor | Uygun olduğunda söyle |
| İki üç arkadaşla beş dakikalık arayüz denemesi | — | v3.0.0 önizlemesi hazır olunca haber veririm |

Kapanan kararlar (7 Aralık 2026, sahibi): ayrı bir 2.2.0 sürümü yok (2.1.0 → 3.0.0); C1 3.0.0'da değil 3.1.0 dalında; düzeltmeler birikince ikinci ön sürüm v2.99.0-rc2; GitHub depo açıklaması düzeltildi; yönetici izinli uçtan uca koşulara ve H0 okumasına izin verildi (yapıldı).

## 9. Tartışma sonucu

Dört Opus eleştirmen planın ilk taslağını koda karşı sınadı: mühendislik gerçekçiliği, güvenlik ve gizlilik, ürün ve kullanıcı değeri, öğrenme tasarımı. Hiçbiri kod değiştirmedi.

**Ortak hüküm:** yön doğru (hız dilden gelmez; baştan yazım yok; okul filtresi aşılmaz; istatistik, model değil). İlk taslak on bir yerde yanlış ya da eksikti:

| # | İlk taslak | Eleştiri | Karar |
|---|---|---|---|
| 1 | Baştaki bağlantı kontrolünü kaldır (H1) | En sık açılışı (Wi-Fi henüz yok) yavaşlatır; A4 hatasını büyütür | Kontrol motorla aynı anda; A4 ön koşul |
| 2 | Beklemeleri olay tabanlı yap (H3) | Zaten öyle; teşhis yanlıştı | Düştü; önce ölçüm |
| 3 | Çalışan motorda profil değiştir (H4) | Süzgeç profile bağlı; yeni saldırı yüzeyi | Düştü |
| 4 | Alt güven sınırı formülü | Denenmemişi kanıtlanmışın önüne koyuyor | Wilson alt sınırı |
| 5 | "Yöntem değişti" kuralı | Sıradan site kesintisinde tetiklenir | Üç koşullu kural, v3.0.0 |
| 6 | IP engelli hedef 7 gün sayılmaz | Açılabilecek siteleri gizler; zorunlu kümeyi boşaltabilir | Sıkı kanıt + kademeli yeniden denetim |
| 7 | Kanarya adı filtre diyorsa şifreli DNS açılmaz | Sağlayıcıya herkes için kapatma düğmesi verir | Yalnız kanıtlanmış zehirlenmede açılır |
| 8 | Kurum ağında arama yok (ama motor çalışıyor) | Motor çalıştıkça yerel filtreyi yine aşıyor ve öğrenciyi riske atıyor | Motor durur |
| 9 | Yerel eklenmiş kök = kurum ağı | Ev antivirüsleri de kök kurar | Antivirüs kökleri ayrı sınıf |
| 10 | Kurallı benzetim "daha iyi öğreniyor"u kanıtlar | Döngüsel | Değişmez testleri + gerçek iz kaydı |
| 11 | Rust pilotu güncelleme paketi okuyucuda | Girdi zaten özet denetimli; kazanç yok | Pilot DNS ayrıştırıcıda |

Ayrıca kabul edilenler: v2.2.0 küçüldü ve v3.1.0 ayrıldı; ana ekran sadeleşti; metinler yeniden yazıldı; tanı raporu beyaz listeden üretiliyor; pasif sinyal salt dinleme tutamacına taşındı; proxy için otomatik algılama (ağdan gelen betiği yönetici yetkili işlemde çalıştırırdı) yasaklandı; güncelleme günlüğü düzeltmesi dosya kimliğine bağlandı.

Kabul etmediklerim:
- "Yerel filtre" işaretiyle (engelleyicinin yakınlığı) hemen durmak: sezgisel bir ölçü ve evde yanlış çıkarsa programı bozar. Önce raporlarda görülecek.
- Motor düzeltmelerini (B2, B4) v3.0.0'a atmak: küçükler ve testleri hazır; ayrı pakette, risk çıkarsa kayar.
- Hız işlerinin tamamını v3.0.0'a atmak: H1'in güvenli hâli başlangıç işlevini zaten elden geçiren P1 paketine giriyor.

Eleştirmenlerin bakmadıkları (kendi beyanları): hiçbir şey derlenmedi ve çalıştırılmadı; uygulama ile motor arasındaki borunun erişim listesi; ServerHello süzgeç kuralının doğruluğu; Güvenli İnternet'in adresleri; `smart.c` sıralama ayrıntıları; ekran görüntülerinin çoğu.

## 10. Durum (2026-12-07 gece)

*Sonradan eklendi:* 3.0.0 11 Aralık 2026 tarihinde yayımlandı; kodu ikinci ön sürüm v2.99.0-rc2 ile aynıdır, `version.h` 3.0.0'dır. Aşağıdaki bölüm 7 Aralık gecesinin durumunu olduğu gibi korur ("Yayımlanmış son sürüm hâlâ v2.1.0" o geceye aittir).

Yayımlanmış son sürüm hâlâ v2.1.0 (`releases/latest`). `version.h` 2.99.0'dır (3.0.0'ın ön sürüm numarası); 7 Aralık 2026'da **v2.99.0-rc1** ön sürüm olarak yayımlandı (aşağıda).

**v2.2.0** (`dev/v3`, taslak PR 7): dalga 1'den K1, K2, K3, N1, S3 ve UF (yalnızca tasarım), dalga 2'den P1 ve F1 birleşti. Her paketi bir ajan yazdı, başka bir ajan bağımsız olarak inceledi; bulunan hatalar birleştirmeden önce düzeltildi. CI'ın ilk koşusunun bulduğu hatalar düzeltildi; PR 7'nin CI'ı yeşil. Ayrı sürüm olarak çıkmayacak; kodu `dev/v30`'un içinde ve 7 Aralık'taki yönetici izinli koşularda gerçek hatta çalıştı. Gerçek bir okul/kurum ağı, giriş sayfası olan bir ağ ve yarıda kalan bir güncelleme hâlâ denenmedi.

**v3.0.0** (`dev/v30`, taslak PR 8): yeni arayüzün paketleri U3a (tasarım belirteçleri, hareket), A3 (süreli duraklatma ve site kaldırma için denetleyici kancaları), U3b (ana ekran, sayfa geçişleri), U3c (kaydırılan Ayrıntılar sayfası), U3d (Ayarlar, Sitelerim, kaldırma onay sayfası, sürüm satırı) ve U3e (Site kontrolü sayfası, tepsi menüsü ve "1 saat duraklat") birleşti; her biri ayrı bir ajanca incelendi ve düzeltildi. Birim testleri 36'ya, L2 ile 37'ye çıktı. O aşamada yalnızca birim testleri ve sahte verili önizleme penceresi (`--ui-preview`) ile denetlenmişti; gerçek uygulama koşuları aşağıda. Belgeler (CLAUDE.md, README, BENIOKU) 3.0.0 için "henüz yayımlanmadı" diye işaretlenmiş metinlerle güncellendi.

Sonradan birleşenler (aynı gün):
- **L2** (tanının kararlara bağlanması, açılamayan test siteleri, "Doğrulanamıyor" durumu, ağa özel engel sayfası listesi).
- **H5** (sessiz açılışta pencere ilk gösterimde kurulur; tanınmayan komut satırı seçenekleri en başta reddedilir). Yalnızca önizleme ve birim testleriyle denetlendi; gerçek `--tray` açılışı ölçülmedi.
- **U3f** (odak sağlamlığı, keskin kenarlıklar, iki satıra bölünen bildirimler) ve motor seçenek adlarının değişmesi (`--resolver…`).
- **Birleşik dalın bağımsız hata avı** (denetleyici, pencere, motor ve güvenlik; üç inceleyici): değişen kodda bellek güvenliği ya da yetki hatası bulunmadı. Mantık hataları iki pakette düzeltildi:
  - **K4** (denetleyici, dört tur, her biri yeniden incelendi): başlatma sırasında ağ değişimi, boşta denetim ve yalnızca tıklamayla düzelen hatalar, kısmi kipte karar, "böyle bir ad yok" yanıtının bir test sitesini devre dışı bırakmaması, kurum ağı doğrulama aralığı, nöbetçi için sabit son tarih.
  - **U3g** (pencere): gizli ya da simge durumundaki pencere girdi almaz, tepsi çift tıklaması, kaldırma sayfasının yeniden kurulması, basıldığı andaki eylemin çalışması, sayfa yığını, ekran okuyucu için geçiş katmanı, `oleacc`'in yalnız System32'den yüklenmesi.
- **Yönetici izinli uçtan uca test takımı** (`tools/e2e_v30.ps1`, `docs/E2E-V30.md`): yazıldı, kurulu kopyanın güvenliği açısından iki kez incelendi. İlk gerçek koşu 2026-12-07 17:29'da yapıldı (aşağıdaki "İlk yönetici izinli koşu" maddesi); takımın kendi kusurları bulundu, onarıldı ve ikinci koşu temiz geçti.
- `probe_loop_test`, ağır işlemci yükü altında iş parçacığı zamanlamasına bağlı olmaktan çıkarıldı (ürün hatası değildi).
- **U3h** (pencere, incelendi): tepsi simgesi ve tanı raporu penceresi ekran ölçeği (DPI) değişimini izler; rapor açıkken tepsi menüsü devre dışı ana pencereyi değil raporu öne getirir. Yalnızca önizleme benzetimleriyle denetlendi (`--sim-keys DPI<yüzde>`, `--sim-report`); pencere gerçekten başka ölçekli bir ekrana taşınarak denenmedi.

Sürmekte olanlar:
- **D1** eleştiriden sonra yalnızca ölçüme indirildi: **M1** yazıldı ve incelendi, `dev/v31` dalında (taslak PR 9); bkz. `docs/design/D1-SIFRELI-DNS.md` bölüm 0.
- **D3** (3.1.0 öğrenme tasarımı) eleştiriden sonra tek pakete indirildi: **A4** (pencere gösterilince sıradaki denetimin öne çekilmesi, bekleme kipinde kısa aralık), `dev/v31` için; bkz. `docs/design/D3-OGRENME-31.md` bölüm 0 (`dev/v31` dalında).
- **İlk yönetici izinli koşu** (2026-12-07 17:29, geliştiricinin makinesi, Türk Telekom, Ethernet; c4d5568 kodundan 2.0.99 etiketli yerel derlemeler): 11 adım geçti, 2 adım başarısız, 1 uyarı; kurulu 2.1.0 eksiksiz geri yüklendi.
  - Geçenler: `--selftest` x64 (3/3, 168 ms, ödeme siteleri dokunulmadan, motor farkı 0 ms) ve x86 (3/3, 113 ms, -2 ms); sessiz açılış (simge 73 ms, motor 348 ms, koruma 899 ms; ilk gösterimden önce 4,3 MB özel bellek, gdiplus ve pencere içeriği yok); pencere gezintisi; iki site kontrolü ve iptal; ödeme anahtarı; açılışta başlat anahtarı (görev silinip yeniden kuruldu); kaldırma sayfasından Esc/Vazgeç ile dönüş; tanı raporu; çıkış.
  - İki başarısız adım (site kontrolü, duraklatma) test takımının kusuru, ürün bulgusu değil: PowerShell 5.1'de tek nesnenin `.Count` değeri boş olduğu için motor ve düğme adı denetimleri geçersizdi; yoklama aracı tepsi menüsündeki vurguyu yanlış yerden okuduğu için hiçbir menü öğesini seçmedi. Duraklat/devam et yolunun kod okuması, motor olmadan "Koruma açık" gösteren bir yol bulmadı.
- **İkinci yönetici izinli koşu** (aynı gün 18:19, aynı derlemeler, onarılmış ve iki kez güvenlik incelemesinden geçmiş test takımı): 14 adımın 14'ü geçti; uyarı ve "denenmedi" satırı yok; 2 dakika 20 saniye; kurulu 2.1.0 eksiksiz geri yüklendi.
  - Artık gerçek uygulamada doğrulananlar: tepsi menüsünün bütün komutları (site kontrolü, duraklat, devam et, 1 saat duraklat, çıkış); pencereden ve tepsiden duraklatınca motorun durması, devam edince hızlı yoldan 812-859 ms içinde geri gelmesi; duraklatılmışken düğme ve ipucu metinleri; süreli duraklatmada menüdeki gri satır ve ipucundaki devam saati; Sitelerim'den site silme; tepsi menüsünden çıkış.
  - `--selftest` x64 (3/3, 166 ms, motor farkı -6 ms) ve x86 (3/3, 116 ms, +2 ms); sessiz açılışta koruma 862 ms'de açık, ilk gösterimden önce 4,1 MB özel bellek.
- Gerçek sistemde hâlâ DOĞRULANMAYANLAR: süreli duraklatmanın kendiliğinden bitmesi (bir saat beklenmedi; kuralı birim testli), yöntem araması gerektiren ya da "açılıyor" dışında sonuçlanan site kontrolü, K4'ün ağ değişimi kuralları (ağ değiştirilmedi), ekran ölçeği değişimi (U3h), fare tekerleği ve canlı tema değişimi, güncelleme devri, kaldırma (yalnızca sayfasından geri dönüş denendi), IPv6, başka sağlayıcılar, Windows 7/8.1, ekran okuyucu. 3.1.0 paketleri (M1, A4) gerçek hatta hiç çalışmadı.
- **H0** (ikinci koşunun `h0` adımı; kurulu uygulamanın günlüğü, salt okuma; yalnızca süreler): 47 açılış (39 uygulama, 8 kendi kendine test; 1.9.9–2.1.0 ve deneme derlemeleri). Süreleri günlüğe yazılmış 8 uygulama açılışında (altısı 2.1.0): koruma ortanca 1094 ms (899–1328), motor ortanca 552 ms (348–598), hızlı yol ortanca 492 ms; ayrıca hızlı başlangıç satırları ortanca 993 ms (828–1140, n=10). Süre satırı olmayan eski sürümlerde açılıştan ilk karara ortanca 2 sn (1–184 sn, n=37; en uzunu bir 2.0.2 açılışı). Profil denemesi ortanca 5 sn, en çok 32 sn (n=100). `cmd: … served after` yalnızca 2 satır, EV satırı 8: H2 için veri hâlâ az.

**Akşam ve gece (7 Aralık 2026):**
- **v2.99.0-rc1 yayımlandı** (GitHub ön sürümü, "latest" değil; kurulu 2.1.0 kopyaları ona güncellenmez). Etiket `dev/v30` dalında değil, `main`'in üstündeki tek bir birleştirilmiş commit'tedir (o anki `dev/v30` ile aynı ağaç): etiketler silinmez, çalışma dalının geçmişini taşımamalı. Yayımlanan dosyalarda bakılanlar: iki zip `SHA256SUMS.txt` ile uyuşuyor, WinDivert dosyaları sabitlenen 2.2.2-A dosyalarıyla bayt bayt aynı, iki exe'nin sürümü 2.99.0, önizleme kipinde çiziliyor; CI yeşil (yayından önceki turda `engproc_test` zamanlamaya bağlı olarak bir kez düştü, yeniden çalıştırmada geçti; nedeni sonra düzeltildi); yerel Defender taraması temiz. Yapılmayanlar: yayımlanan dosyalar yönetici izniyle gerçek uygulama olarak çalıştırılmadı, VirusTotal'a bakılmadı.
- **Dört bağımsız hata avı** (denetleyici; pencere; güncelleme/sistem; motor/DNS/ağ türü), her bulgu ikinci bir mühendisçe denetlendi. `dev/v30`'a birleşenler (incelendi, yönetici izniyle çalıştırılmadı): "Filter activated" deyip hemen kapanan motor artık başlamış sayılır, ölümü olağan çökme yolundan geçer; nöbetçinin "İnternet yok" kararı da ağ türü tanısını çalıştırır; "Bu ağda kapalı" metinleri ağın yanında bilgisayardaki bir filtre programını da anar; tanı raporunda IPv6 yolu ve sahte DNS alanları dolduruldu, ölçülmeyen sağlayıcı ve gecikme satırları kaldırıldı; kaldırma sayfası WinDivert hizmetini başka programların da kullanabileceğini söyler; yorum düzeltmeleri.
- Pencere avının beş bulgusu (B1-B5) gerçekti (her biri önizleme kipinde benzetilmiş tuş ve tıklamalarla yeniden üretildi) ve düzeltildi (`wp/y1-window`, `dev/v30`'a birleşti): kaldırma onayına her gelişte odak "Vazgeç"te; sayfayı değiştiren çift ya da üçlü tıklamanın sonraki basışları yok sayılır (en çok 500 ms); basılı tutulan Esc ve Alt+Sol yalnızca bir sayfa geri gider; onay kutusu açıkken gelen tanı raporu kutunun kapanmasını bekler; kutu açılmadan önce kuyruğa girmiş bir tıklama hiçbir şey çalıştırmaz. İkinci bir mühendis inceledi (onay; küçük notlar düzeltildi); duman testine 16 yeni önizleme denetimi eklendi. Gerçek uygulamada, gerçek fare, gerçek tuş tekrarı, dokunmatik ekran ya da ekran okuyucuyla denenmedi. Yerel doğrulama zinciri ve CI sonucu: yerel zincir temiz (37 birim testi x64/x86'da 0 hata, iki exe 0 uyarı, MSVC denetimi temiz); CI sonucu PR 8'de.
- Güncelleme/sistem avı hata bulmadı: kod okuması ve birim testlerine göre 2.1.0 → 3.0 devri uyumlu (devir çekirdeği v2.1.0 ile bayt bayt aynı; yeni seçenek denetimi 2.1.0'ın yazdığı her komut satırını kabul ediyor). Gerçek dosyalarla sürümler arası bir deneme henüz yok; ayrı bir deneme deposuna karşı prova hazırlanıyor.
- Araştırmalar: 2.0.2'deki "exe'de ~0,9 MB sıfır dolu veri" sorunu 2.1.0'dan beri yok (rc1 exe'sinde `.data` 6 KB). Nöbetçi her turda Windows'un bütün DNS önbelleğini boşaltıyor (varsayılan aralıkla günde yaklaşık 144 kez); 3.1.0'da değişecek. Güncelleme indirmesinde her engelleyen çağrının kendi zaman aşımı var, en kötü durum toplam sürenin yaklaşık 55 sn fazlası; indirme güncelleme iş parçacığında, pencereyi bekletmez.
- 3.1.0'a ertelenenler (küçük ya da kendi incelemesini isteyen davranış değişiklikleri): etkinleşir etkinleşmez ölen motorun çökme kuralına girmesi (C1 ile), nöbetçideki DNS önbelleği boşaltması, ağ türü tanısındaki DNS sorgularının süreye bağlanması, IPv6 hızlı geri dönüş, nöbetçinin çevrimdışı dalında denetimin motor durduktan sonra yinelenmesi, paylaşılan ağ kimliğinde "Bu seçim bu ağ için hatırlanır" cümlesi, kök başına "Yine de çalıştır" belleği (sahibinin kararı: ini'ye sertifika kimliği yazmak gerekir). WinDivert sabitlemesi değişmeden önce: yeniden denenmek üzere tutulan güncelleme günlüğünün silinebilmesi.

Açık kalanlar:
- **3.0.0 (7 Aralık gecesi; rc2 sonra yayımlandı, `version.h` 3.0.0 oldu):** rc2; yayımlanan dosyaların yönetici izinli koşusu; VirusTotal; güncelleme provası; `version.h` 3.0.0 ve sürüm notları (taslak `docs/RELEASE-NOTES-3.0.0.md`); exe boyutu hedefinin aşılması (bölüm 3).
- **H2**: veri birikmesini bekliyor (H0 yapıldı, EV satırları az).
- **C1**: 3.1.0 dalında (7 Aralık kararı); sonradan 3.1.0'dan çıkarıldı (yapılmadı). Planın "önce 2.2.0 gerçek hatta çalışsın" koşulu: 2.2.0'ın kodu 3.0.0'ın yönetici izinli koşularında çalıştı.
