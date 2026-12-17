# Dosya dizini

Bu dosyayı `python tools/docs_map_check.py --write-index` üretir; elle düzenlemeyin.
Her satır bir kaynak dosyasının sayfasına gider. Kaynak olmayan dosyalar: [BELGELER.md](BELGELER.md).


## `.github/codeql`

- [`codeql-config.yml`](.github/codeql/codeql-config.yml.md) — CodeQL `security-extended` takımından iki sorguyu (`cpp/path-injection`, `cpp/world-writable-file-creation`) gerekçesiyle çıkaran yapılandırma.

## `.github`

- [`cppcheck-suppressions.txt`](.github/cppcheck-suppressions.txt.md) — `static-analysis.yml` içindeki cppcheck için gözden geçirilmiş bastırma listesi (`missingInclude*` ve `engine_proc.c` içindeki tek `memleak`).

## `.github/scripts`

- [`build-tests.sh`](.github/scripts/build-tests.sh.md) — Tüm birim testlerinin tek listesini (`TESTS` tablosu) tutan ve her testi verilen derleyiciyle tek klasöre derleyen betik.
- [`smoke.ps1`](.github/scripts/smoke.ps1.md) — CI'daki `smoke` işinin, yayına giren zip'lerdeki exe'leri olduğu gibi (yükseltilmemiş, sürücü açmadan) deneyen PowerShell betiği.

## `.github/workflows`

- [`build.yml`](.github/workflows/build.yml.md) — Ana CI iş akışı: birim testleri, derleme (x64/x86), paketleme, smoke testi, tekrarlanabilirlik denetimi ve `v*` etiketlerinde taslak sürüm oluşturup doğrulayarak yayımlayan ve kanıt belgesi üreten release hattı.
- [`codeql.yml`](.github/workflows/codeql.yml.md) — C kaynakları için CodeQL `security-extended` çözümlemesini Windows'ta MSVC ile elle derleyerek çalıştıran ve bulguları GitHub Code scanning'e yükleyen iş akışı.
- [`fuzz.yml`](.github/workflows/fuzz.yml.md) — Düşmanca bayt işleyen ayrıştırıcıları kısa, sınırlı libFuzzer çalışmalarıyla (Linux clang ASan+UBSan, Windows MSVC ASan) deneyen iş akışı.
- [`static-analysis.yml`](.github/workflows/static-analysis.yml.md) — `src/` üzerinde cppcheck çalıştıran iş akışı: yalnızca `error` önem derecesi işi kırar, stil/performans/taşınabilirlik bulguları kırmayan ikinci adımda listelenir.

## `(kök)`

- [`Makefile`](Makefile.md) — MinGW-w64 (GCC) ya da llvm-mingw ile `TurkishDPI.exe` dosyasını derleyen, WinDivert DLL ve sürücü SHA-256 sabitlerini derlemeye gömen ve bağlama sonrası sembol tablosunu kırpıp doğrulayan tek yapı dosyası.

## `src/app`

- [`TurkishDPI.exe.manifest`](src/app/TurkishDPI.exe.manifest.md) — `TurkishDPI.exe` içine gömülen uygulama bildirimi (manifest): yönetici yetkisi ister, Windows 7-11 uyumluluğunu bildirir, ekranı DPI duyarlı yapar ve Common Controls 6 kullanır.
- [`TurkishDPI.rc`](src/app/TurkishDPI.rc.md) — `TurkishDPI.exe`'nin Windows kaynak betiği: manifesti, uygulama ve tepsi simgelerini ve sürüm bilgisini (VERSIONINFO) exe'ye gömer.
- [`app.c`](src/app/app.c.md) — Uygulamanın merkezi: `main` giriş noktası, tek örnek/kilit/veri klasörü kurulumu, denetleyici (controller) iş parçacığı, komut kuyruğu, tarama/karar mantığı, izleme (watchdog), site testi, çakışan hizmet sorusu ve çıkış/kaldırma yolları.
- [`app.h`](src/app/app.h.md) — Denetleyici (controller) iş parçacığı ile arayüz (UI) arasındaki sözleşme: ortak `g_ui` durumu, komutlar, bilet (ticket) sistemi ve pencere iletileri.
- [`app_int.h`](src/app/app_int.h.md) — Uygulamanın kendi modüllerinin (app.c, log.c, config.c, engine_proc.c, autostart.c, update.c, selftest.c) paylaştığı bildirimler; arayüz sözleşmesi olan `app.h` değildir.
- [`autostart.c`](src/app/autostart.c.md) — "Windows ile başlat": Program Files'taki korumalı kopyayı çalıştıran, XML ile tanımlı bir Görev Zamanlayıcı oturum açma görevini kaydeder, sorgular ve siler; `schtasks.exe`'yi gizli çalıştıran yardımcıları da içerir.
- [`config.c`](src/app/config.c.md) — `TurkishDPI.ini` içindeki `[TurkishDPI]` bölümünü okur/yazar ve hedef ile kontrol site listelerini (yerleşik hedefler, kullanıcının siteleri, kontrol siteleri) yönetir.
- [`ctlrules.c`](src/app/ctlrules.c.md) — `ctlrules.h`'te tanımlanan denetleyici kurallarının saf (Win32'siz, global'siz) uygulaması; kararlar burada alınır, `app.c` yalnızca girdileri toplayıp eylemi yapar.
- [`ctlrules.h`](src/app/ctlrules.h.md) — Denetleyicinin saf karar kuralları için bildirimler ve sabitler: sağlık denetimi, gözcü (watchdog) zamanlaması, kısmi mod, ağ değişimi, duraklatma süreölçeri, motor çökmesi, hedef listeleri; ayrıntılı tasarım yorumları burada.
- [`diag.c`](src/app/diag.c.md) — Site tanı kararının (`diag_classify`) ve WinHTTP hata kodundan HTTPS sonuç sınıfına çevirmenin (`diag_https_class`) uygulaması; Windows başlığı içermez.
- [`diag.h`](src/app/diag.h.md) — Bir site neden açılmıyor sorusunun platformdan bağımsız bildirimi: probe'ların topladığı olgular (`diag_facts_t`), karar türleri (`diag_t`) ve HTTPS sonuç sınıfları (`diag_https_t`).
- [`dnswire.c`](src/app/dnswire.c.md) — DNS tel biçimi ve site adı işlemlerinin uygulaması: sorgu kurma, sıkıştırılmış isim okuma, yanıt doğrulama, sahte adres tanıma, engel sayfası öğrenme kararı, yazılan adı ayıklama.
- [`dnswire.h`](src/app/dnswire.h.md) — Ağdan gelen DNS baytlarını ve kullanıcının yazdığı site adlarını işleyen saf C işlevlerinin bildirimi.
- [`dohm.c`](src/app/dohm.c.md) — `dohm.h`'teki M1 karar kurallarının uygulaması; ayrıca sertifika DER'ini okuyup DNS adına uyup uymadığını söyleyen küçük bir ayrıştırıcıyı içerir.
- [`dohm.h`](src/app/dohm.h.md) — M1'in (şifreli DNS ölçümü) saf karar kuralları için bildirim: 24 saat kuralı, iletişim kapısı, sonuç katlama, WinHTTP hatasını nedene çevirme, yanıt doğrulama ve sertifika ad denetimi.
- [`dohreq.c`](src/app/dohreq.c.md) — M1'in iki DoH POST isteğini WinHTTP ile gönderir: sertifika adını gönderimden önce denetler, yanıtı 4096+1 bayta kadar okur, tek bir son tarih ve iptal sinyaliyle sınırlar.
- [`dohreq.h`](src/app/dohreq.h.md) — M1'in iki DoH isteğinin (WinHTTP yarısı) bildirimi: uç nokta tanımı, sonuç yapısı ve bir ya da iki isteği tek bir son tarihle paralel çalıştıran işlevler.
- [`engine_proc.c`](src/app/engine_proc.c.md) — Motor alt sürecini (`TurkishDPI.exe --engine ...`) yönetir: komut satırını hazır ayardan kurar, kilitli exe'nin doğrulanmış imgesini iş nesnesi (job) içinde başlatır, stdout'unu okur, zarifçe durdurur ve sürücü hatası için pencere metnini üretir.
- [`evline.c`](src/app/evline.c.md) — "EV" günlük satırlarının biçimlendiricisi: anahtar/değerleri temizleyerek ekler, uzunluk sınırını aşan çiftleri atıp sonuna ` cut=1` koyar.
- [`evline.h`](src/app/evline.h.md) — Günlükteki "EV" satırlarını (ayarlama için yapılandırılmış iz kayıtları) kuran saf biçimlendiricinin bildirimi.
- [`handover.c`](src/app/handover.c.md) — Güncelleme sonrası yeni sürüme devir: yeni exe'yi askıda başlatır, görüntüsünü doğrular, onay olayını bekler; yeni tarafta komut satırını ayrıştırır ve kalıtılan Event/Mutex tutacaklarını doğrulayıp devralır.
- [`handover.h`](src/app/handover.h.md) — Çalışan (eski) süreçten yeni kurulmuş sürüme onaylı devir (hand-over) için bildirim: yeni süreci askıda başlatma, onay olayını bekleme, geri alma yardımcıları ve yeni sürecin komut satırı ayrıştırması.
- [`learn.c`](src/app/learn.c.md) — Ağ başına öğrenmenin saf uygulaması: kayıt ayrıştırma/biçimlendirme, yaşlanma ve unutma, Wilson skoru, hazır ayar sıralaması, ağ kimliği üretimi, ini bölümü birleştirme.
- [`learn.h`](src/app/learn.h.md) — Ağ başına öğrenmenin saf kısmının bildirimi ve şartnamesi: saklanan kayıt biçimi, yaşlanma, güvenilirlik skoru, hazır ayar sıralaması, ağ kimliği, ini bölümü birleştirme; ağı bulan ve ini'yi yazan Win32 kabuğu `smart.c`'dir.
- [`log.c`](src/app/log.c.md) — Uygulamanın günlük dosyasını (`TurkishDPI.log`, veri klasöründe) yazar: zaman damgalı satırlar, 1 MB'ta `.old` dosyasına döndürme.
- [`m1.c`](src/app/m1.c.md) — M1 ölçümünün (şifreli DNS / DoH erişilebilirliği) uygulama tarafı: sonuçları ağ başına ini'ye yazar, iki DoH isteğini başlatır ve rapora okunacak değerleri verir.
- [`m1.h`](src/app/m1.h.md) — M1 (şifreli DNS ölçümü) için uygulama tarafındaki yapıştırıcının arayüzü: `m1_note_udp`, `m1_doh_contact`, `m1_report` ve girdi yapısı `m1_in_t`.
- [`motion.c`](src/app/motion.c.md) — Arayüz animasyonlarının saf hesabı: cubic-bezier yumuşatma, ilerleme/değer hesabı, renk karışımı ve kare numarası; libm kullanmaz.
- [`motion.h`](src/app/motion.h.md) — Arayüzün hareket saatinin arayüzü: yumuşatma eğrileri, animasyon yuvası `motion_t` ve zamanı dışarıdan alan yardımcılar.
- [`netgate.c`](src/app/netgate.c.md) — `netgate.h` durum makinesinin uygulaması: ağ türü kararını bir eyleme (`NG_ACT_*`) çevirir, onay aralığını ve geçişleri yönetir.
- [`netgate.h`](src/app/netgate.h.md) — "Yönetilen ağ" kapısının arayüzü: ağ türü kararlarını (`netkind.h`) denetleyicinin ne yapacağına çeviren saf durum makinesi ve M1 için iki kapı işlevi.
- [`netkind.c`](src/app/netkind.c.md) — Ağ türü sınıflandırıcısı ve sondanın kullandığı saf yardımcılar: HTTP tarih ayrıştırma, proxy/PAC yerellik denetimi, operatör eşleme, çözücü yerel mi, yerel güvenlik yazılımı adı eşleme.
- [`netkind.h`](src/app/netkind.h.md) — "Bu hangi tür ağ?" kararının saf arayüzü: olgu yapıları, `netkind_t` kararları, izinler ve probun kullandığı yardımcı ayrıştırıcılar.
- [`presets.h`](src/app/presets.h.md) — Motor için strateji ön ayarları (`PRESETS`) ve temiz DNS sunucuları (`DNS_SERVERS`) tablosu; yalnızca `static const` veri.
- [`probe.c`](src/app/probe.c.md) — Otomatik algılayıcının bütün ağ sondalarının uygulaması: WinHTTP ile gerçek TLS+HTTP HEAD, kendi DNS istemcisi, engel sayfası öğrenme, site teşhisi olguları, ulaşılabilirlik testi ve ağ türü olguları.
- [`probe.h`](src/app/probe.h.md) — Bağlantı sondalarının genel arayüzü: HTTPS/DNS/TCP sondaları, iptal sinyali, engel sayfası öğrenme, site teşhisi için olgu toplama, ulaşılabilirlik testi ve ağ türü olguları.
- [`reach.c`](src/app/reach.c.md) — `reach.h` kurallarının saf uygulaması: sınıflandırma, durum geçişleri, vade hesabı, puanlama ve `ur=` metninin yazılıp okunması.
- [`reach.h`](src/app/reach.h.md) — Ulaşılamayan yerleşik hedeflerin (3.0.0) saf kural kümesi: bir hedefin "ulaşılamaz" sayılması için gereken kanıt, durum makinesi, puanlama ve ini'de saklama biçimi.
- [`report.c`](src/app/report.c.md) — Tanı raporunun gövdesini sabit tablolar ve kovalarla kurar, çıktıyı anonimlik filtresinden (`report_selfcheck`) geçirir; geçmezse sabit yedek rapor verir.
- [`report.h`](src/app/report.h.md) — Tanı raporunun ("Raporu kopyala") arayüzü: yalnızca sayı, bayrak, sıralama ve sabit tablo indeksi taşıyan `report_in_t`, `report_build`, `report_selfcheck` ve yeniden tarama sayma kuralı.
- [`selftest.c`](src/app/selftest.c.md) — `--selftest` bitiş adımı: ilk taramadan sonra hedefleri, ödeme geçişini ve motorun eklediği gecikmeyi denetler, `SELFTEST` satırlarını günlüğe yazıp çıkar.
- [`smart.c`](src/app/smart.c.md) — Uyarlanır strateji seçiminin ("akıllı motor") Win32 kabuğu: ağı kimliklendirir, ağ başına öğrenme kaydını `[net_<id>]` ini bölümüne okuyup yazar ve eski ağ bölümlerini budar.
- [`smart.h`](src/app/smart.h.md) — `app.h`'deki `smart_*` işlevlerine eklenen günlük ve denetleyici işlevleri: ağ kimliğinin kaynağı, budama sayısı, kazanan ön ayar ve kayıt azaltma.
- [`startplan.c`](src/app/startplan.c.md) — `startplan.h` karar işlevlerinin uygulaması; komut satırı ayrıştırıcısı (`startplan_args`) ve hızlı başlangıç/yerleşme kuralları.
- [`startplan.h`](src/app/startplan.h.md) — Denetleyicinin başlatma kararlarının saf arayüzü: hızlı başlangıç, doğrulama sonucu, kesintiye uğrayan başlangıcın bitirilmesi, ön ayar yerleşme kuralı ve komut satırının ne anlama geldiği.
- [`statsline.c`](src/app/statsline.c.md) — `STATS` satırı ayrıştırıcısı: beş sabit anahtarı sırayla, katı biçimde okur.
- [`statsline.h`](src/app/statsline.h.md) — Motorun `STATS` satırının ayrıştırıcısının arayüzü: `stats_line_parse` ve `STATS_FIELDS`.
- [`sysdll.c`](src/app/sysdll.c.md) — `winhttp.dll`, `iphlpapi.dll` ve `crypt32.dll`'yi yalnızca System32'den yükleyip işlev işaretçilerini çözer; süreç DLL arama yolunu System32'ye kısıtlar.
- [`sysdll.h`](src/app/sysdll.h.md) — WinHTTP, IP Helper ve crypt32 işlevlerinin yalnızca System32'den, çalışma anında çözülmüş işaretçilerinin arayüzü; ad yönlendirmeleri (`#define`) ile mevcut kod değişmeden bunları kullanır.
- [`system.c`](src/app/system.c.md) — Yönetici yetkisiyle çalışan uygulamanın sistemle güvenli konuşmasını sağlar: rakip araç ve bozuk vekil denetimi, yalnızca-yönetici klasörler, korumalı Program Files kopyası, oturum açma görevi XML doğrulaması, kaldırma ve GitHub'dan indirilen güncellemenin hazırlanıp kurulması.
- [`system.h`](src/app/system.h.md) — `system.c` dosyasının dışa açtığı işlevlerin ve sabitlerin bildirimidir: rakip araç denetimi, vekil onarımı, güncelleme denetimi, güvenli klasör, Program Files kopyası, oturum açma görevi planı ve iki aşamalı güncelleme.
- [`traypolicy.h`](src/app/traypolicy.h.md) — Bildirim alanı (tepsi) simgesinin `WM_TRAY` geri çağrısına ne yapılacağına, tepsi menüsünün öğelerine, simge seçimine ve ipucu metnine karar veren, Win32 çağrısı içermeyen yalnızca-başlık modeldir.
- [`ui.c`](src/app/ui.c.md) — Uygulamanın tüm pencere ve tepsi arayüzü: elle çizilen 400x520 koyu/açık pencere (Win32 + GDI+ düz API + GDI yazı), sayfa yığını, sahibi çizen düğmeler, ekran okuyucu yansıması, tepsi simgesi ve menüsü, tanı raporu penceresi ve geliştirici aracı `--ui-preview` (mock denetleyici, ekran görüntüsü ve simülasyon sürücüleri).
- [`ui_tokens.h`](src/app/ui_tokens.h.md) — `docs/design/tokens.json` dosyasından üretilen, arayüzün renk, ölçü, tipografi ve hareket sabitlerini `TOK_*` makroları olarak tutan oluşturulmuş başlık.
- [`uictl.h`](src/app/uictl.h.md) — Pencerenin bütün denetimlerini (kimlik, sayfa, tür, konum, boyut) tek bir `UICTL_LIST` tablosunda toplayan, saf C başlığı; tıklama dağıtıcısı ve denetim tablosu bundan üretilir.
- [`uidetails.c`](src/app/uidetails.c.md) — `uidetails.h`'daki Ayrıntılar sayfası geometrisini, kaydırma hesabını, Türkçe metinleri ve uzun ad sığdırmayı gerçekleyen saf C dosyası.
- [`uidetails.h`](src/app/uidetails.h.md) — "Ayrıntılar" sayfasının kaydırılan içerik geometrisini, kaydırma aritmetiğini, satır metinlerini ve uzun adların sığdırılmasını bildiren saf C başlığı.
- [`uihome.c`](src/app/uihome.c.md) — Ana ekranın metin ve düğme kararlarını (durum -> başlık, alt satır, simge, eylemler, bildirimler) ile ortak satır kırma işlevlerini gerçekleyen saf C dosyası.
- [`uihome.h`](src/app/uihome.h.md) — Ana ekranın ne göstereceğini (başlık, alt satır, durum simgesi, eylem düğmeleri, alt şerit, bildirimler) denetleyici durumundan türeten `uh_map` arayüzünü ve ortak satır kırma/sığdırma işlevlerini bildirir.
- [`uisettings.c`](src/app/uisettings.c.md) — Ayarlar sayfasının anahtar ve sürüm satırı modelini, Sitelerim ve kaldırma onayı metinlerini üreten saf C dosyası.
- [`uisettings.h`](src/app/uisettings.h.md) — "Ayarlar" sayfasının satır modelini, "Sitelerim" ve kaldırma onayı sayfalarının geometri ve metinlerini bildiren saf C başlığı.
- [`uisite.c`](src/app/uisite.c.md) — Site kontrolü sonuç kodunu tek bir sonuç kartına (tür, simge, ton, başlık, cümle, düğmeler) çeviren ve yazılan site adresini doğrulayan saf C dosyası.
- [`uisite.h`](src/app/uisite.h.md) — "Site kontrolü" sayfasının denetleyici sonuç kodlarını (`SR_*`), tek sonuç kartının modelini ve kullanıcının yazdığı adresin denetimini bildiren saf C başlığı.
- [`update.c`](src/app/update.c.md) — Otomatik güncellemenin Win32 tarafı: GitHub'ı zamanlanmış denetleyen güncelleme iş parçacığı, indirilen sürümün hazırlanması (stage), kurulumun denetleyici iş parçacığında yapılması, yeni sürüme devir ve başarısızlıkta geri alma.
- [`updpkg.c`](src/app/updpkg.c.md) — `updpkg.h`'nin gerçeklemesi: kendi yazılmış inflate, CRC-32, zip merkez dizini okuyucusu, sürüm etiketi ayrıştırıcı ve PE sürüm okuyucu.
- [`updpkg.h`](src/app/updpkg.h.md) — Güncelleme paketini okuyan saf C arayüzü: `SHA256SUMS.txt` araması, zip çıkarma (stored/deflate, CRC-32 denetimli), sürüm etiketi ayrıştırma ve PE dosya sürümü okuma.
- [`updplan.c`](src/app/updplan.c.md) — `updplan.h`'daki güncelleme kararlarının, günlük ve hazırlama bildirimi ayrıştırıcılarının ve WinDivert takas planının gerçeklemesi.
- [`updplan.h`](src/app/updplan.h.md) — Otomatik güncelleyicinin bütün kararlarını ve dosya biçimlerini (zamanlama, kurulum anı, kurulum günlüğü, hazırlama bildirimi, WinDivert değiştirme planı, hatalı sürüm hafızası) saf C olarak bildirir.
- [`version.h`](src/app/version.h.md) — Sürüm numarası (üç sayısal makro ve iki dize makrosu) ile GitHub adreslerini tutan küçük başlık.

## `src/engine/core`

- [`proto.c`](src/engine/core/proto.c.md) — İlk istemci yükünü (TLS ClientHello ya da HTTP isteği) inceleyip sunucu adını bulur; ayrıca ağın izin verdiği "sahte ad" listesini yönetir.
- [`proto.h`](src/engine/core/proto.h.md) — `proto.c` arayüzü: ilk yükü inceleme ve sahte ad işlevleri.
- [`raw_desync.h`](src/engine/core/raw_desync.h.md) — Paket katmanı ayarlarının tek yapısı (`raw_config`), varsayılanları ve sahte pakette ad taşımak için ayrılan yer hesabı.
- [`rawscope.c`](src/engine/core/rawscope.c.md) — Motorun neye dokunabileceğini ve neyi hatırladığını tutar: yerel hedefleri ayıklar, yakın zamanda "desync" edilen sunucuları, sahtenin zarar verdiği sunucuları ve sayaçları yönetir.
- [`rawscope.h`](src/engine/core/rawscope.h.md) — `rawscope.c` arayüzü ve motorun dokunma kapsamının kuralları: yerel hedefe asla, yalnızca yakın zamanda desync edilen sunucudan gelen sahte RST düşer.
- [`tcpdpi.c`](src/engine/core/tcpdpi.c.md) — Paket katmanı DPI-aşma yardımcıları: sahte RST sınıflandırıcı, atlama (hop) tablosu, IPv4/IPv6 TCP parça üreticileri, kesme planları ve TLS kaydı bölünce sıra numarası çevirisi.
- [`tcpdpi.h`](src/engine/core/tcpdpi.h.md) — `tcpdpi.c` arayüzü; sahte RST kuralı, parça planı türleri ve sınırları, TLS kaydı bölme ve sıra çevirisi sözleşmeleri başlık yorumlarında anlatılır.
- [`udpdpi.c`](src/engine/core/udpdpi.c.md) — UDP yük sınıflayıcıları (QUIC Initial, Discord ses keşfi, STUN), WinDivert UDP filtre parçası, akış başına sınırlı tablo ve IPv4+UDP sahte datagram üreticisi.
- [`udpdpi.h`](src/engine/core/udpdpi.h.md) — `udpdpi.c` arayüzü: QUIC/Discord/STUN sınıflayıcıları, çekirdek ön süzgeç sabitleri, akış tablosu ve sahte UDP datagram üreticisi.

## `src/engine`

- [`decide.c`](src/engine/decide.c.md) — Motorun paket başına kararı: paketi ayrıştırır, yönüne ve protokolüne göre sahte paket, kesme, TLS kayıt bölme, sahte RST düşürme, QUIC/Discord ses ve DNS devrini seçer.
- [`decide.h`](src/engine/decide.h.md) — Motorun paket başına karar arayüzü: ayrıştırılmış paket görünümü (`pkt_view`), karar bağlamı (`decide_ctx`), sonuç (`decide_result`) ve `decide_packet` ile dönüş kodları (`DECIDE_*`).
- [`desync.c`](src/engine/desync.c.md) — `desync.h`'nin gerçeklemesi: bir ilk istek için teknik sırasını (TLS kayıt bölme, sahte paket, fakedsplit, sıra örtüşmesi, düz kesme) uygulayıp bitmiş paket listesini kurar.
- [`desync.h`](src/engine/desync.h.md) — Bir giden ilk isteğin (TLS ClientHello ya da HTTP isteği) için gönderilecek bitmiş paket listesini (sahte paket, kesme, fakedsplit/fakeddisorder, sıra örtüşmesi, TLS kayıt bölme) oluşturan saf arayüz.
- [`dns.c`](src/engine/dns.c.md) — `dns.h`'nin gerçeklemesi: açık adresli soru tablosu, yanıtın sahte olup olmadığının denetimi, hibrit yarış kararları ve NXDOMAIN bekletme tablosu.
- [`dns.h`](src/engine/dns.h.md) — DNS yönlendirmesi ve "hibrit yarış" arayüzü: giden soruları hatırlar, gelen yanıtlar için karar (`DNS_IN_*`) verir, sahte yanıtları ayıklar ve temiz çözücünün NXDOMAIN yanıtını sınırlı süre bekletme mekanizmasını sunar.
- [`engine.c`](src/engine/engine.c.md) — Paket motorunun ana dosyası: `TurkishDPI.exe --engine ...` çalışınca WinDivert'i açar, paket döngüsünü yürütür, kararları (`decide.c`) uygular ve uygulamaya durum satırları yazar.
- [`engine.h`](src/engine/engine.h.md) — Motorun dışa açılan tek yüzü: `engine_main()` ve `engine_report_stats`; başlık yorumu uygulama ile motor arasındaki stdout/stdin sözleşmesini anlatır.
- [`engine_args.c`](src/engine/engine_args.c.md) — Motorun komut satırı çözümleyicisi; seçeneklerden ham yapılandırmayı, WinDivert filtre seçeneklerini ve karar bağlamını üretir.
- [`engine_args.h`](src/engine/engine_args.h.md) — Motor komut satırı çözümleyicisinin arayüzü: `engine_args` yapısı ve dört işlev.
- [`exclude.c`](src/engine/exclude.c.md) — Ödeme/banka "dokunma" listesi: yerleşik alan adları, kullanıcı dosyaları ve DNS cevaplarından öğrenilen (süreli) adresler.
- [`exclude.h`](src/engine/exclude.h.md) — Ödeme/banka "dokunma" listesinin arayüzü (`exclude.c`).
- [`filtercase.c`](src/engine/filtercase.c.md) — Motorun WinDivert filtresinin doğruluğunu sınamak için her paket sınıfından yapay paketler üretir ve verilen seçeneklerde filtrenin o paketi yakalayıp yakalamaması gerektiğini söyler.
- [`filtercase.h`](src/engine/filtercase.h.md) — Filtre doğrulaması için yapay paket durumlarının arayüzü.
- [`policy.c`](src/engine/policy.c.md) — WinDivert filtre metnini açık özelliklerden kuran ve ödeme-dışlama önceliğini belirleyen saf karar dosyası.
- [`policy.h`](src/engine/policy.h.md) — Filtre metni kurucusu ve ödeme-dışlama önceliğinin arayüzü.
- [`syslib.h`](src/engine/syslib.h.md) — Bir DLL'i yalnızca System32'den (ya da mutlak yoldan) yükleyen iki satır-içi işlev; Windows 7'de KB2533623 olmasa da çalışır.
- [`windivert_dyn.c`](src/engine/windivert_dyn.c.md) — WinDivert.dll'i çalışma zamanında, yalnızca exe klasöründen ve derleme zamanında sabitlenen SHA-256 değerleriyle doğrulayarak yükler; `windivert.h` işlevlerini ileten ince saplamalar sunar.

## `tests/core`

- [`test_proto.c`](tests/core/test_proto.c.md) — `src/engine/core/proto.c` için Shroudly'den gelen birim testi: TLS ClientHello SNI ve HTTP Host ayrıştırması ile decoy ad yeniden yazımı.
- [`test_rawscope.c`](tests/core/test_rawscope.c.md) — `src/engine/core/rawscope.c` için birim testi: motorun hangi hedeflere dokunabileceği, dokunulan/decoy'suz tablolar, TLS kayıt sınıflandırıcı ve decoy'un el sıkışmaya zarar verdiğinin işaretleri.
- [`test_tcpdpi.c`](tests/core/test_tcpdpi.c.md) — `src/engine/core/tcpdpi.c` paket katmanı yardımcılarını elle kurulmuş IPv4/IPv6 + TCP tamponlarıyla sınayan birim testi.
- [`test_udpdpi.c`](tests/core/test_udpdpi.c.md) — `src/engine/core/udpdpi.c` için birim testi: QUIC Initial, Discord IP keşfi ve STUN sınıflandırıcıları, port yardımcıları, akış tablosu, IPv4+UDP decoy kurucu ve WinDivert ön süzgeç cümleleri.

## `tests`

- [`ctlrules_test.c`](tests/ctlrules_test.c.md) — `src/app/ctlrules.c` içindeki denetleyici kurallarının (kısmi mod, bekçi kararı, çökme sonrası yeniden başlatma, duraklatma, site silme, ağ değişikliği vb.) saf mantık birim testi.
- [`decide_test.c`](tests/decide_test.c.md) — Motorun paket başına kararını (`src/engine/decide.c`) sentetik IPv4/IPv6 paketlerle sınayan birim testi; WinDivert ve ağ gerekmez.
- [`desync_test.c`](tests/desync_test.c.md) — Motorun bir ilk istek için ne gönderdiğini belirleyen `src/engine/desync.c` bileşimini, eski motor bileşiminin kopyasına karşı birebir ve büyük segmentler için parça kurallarıyla sınayan birim testi.
- [`diag_test.c`](tests/diag_test.c.md) — Site tanı sınıflandırıcısının (`src/app/diag.c`: `diag_classify`, `diag_https_class`, `diag_bypassable`) tablo tabanlı küçük birim testi.
- [`dns_test.c`](tests/dns_test.c.md) — `src/engine/dns.c` içindeki sahte DNS cevabı tespitini ve hibrit DNS yarışını (ISS çözücüsü ile temiz çözücü), temiz NXDOMAIN'in bekletilmesini ve soru tablosunu sınayan birim testi.
- [`dnswire_test.c`](tests/dnswire_test.c.md) — Ağdan gelen DNS baytlarının ayrıştırılmasını, blok sayfası öğrenme kararını ve kullanıcının yazdığı sunucu adının çıkarılmasını (`src/app/dnswire.c`) sınayan birim testi.
- [`doh_probe.c`](tests/doh_probe.c.md) — Uygulamadaki M1'in (şifreli DNS / DoH) isteklerini gerçek iki uç noktaya ve bir loopback sahtesine karşı tek tek çalıştırıp sonuçları yazdıran, elle çalıştırılan denetim aracı.
- [`dohcert_vectors.h`](tests/dohcert_vectors.h.md) — `tests/m1_test.c` içindeki sertifika adı denetimi (`dohm_cert_name_ok`) için sabit, atılabilir DER sertifikalarını bayt dizisi olarak tutan test başlığı.
- [`dohreq_test.c`](tests/dohreq_test.c.md) — M1'in WinHTTP yarısını (`src/app/dohreq.c`) `127.0.0.1` üzerindeki düz HTTP sahte sunucusuna karşı sınayan test; ağa çıkmaz, sertifika kurmaz.
- [`engproc_test.c`](tests/engproc_test.c.md) — `src/app/engine_proc.c` içindeki motor süreci denetimini (başlatma, durdurma, iş nesnesi, tutamaç listesi, imaj denetimi, iptal, düzgün durdurma) gerçek süreçlerle sınayan test.
- [`evline_test.c`](tests/evline_test.c.md) — "EV" olay satırı biçimleyicisini (`src/app/evline.c`) normal satırlarda tam metinle, düşmanca girdilerde ise bozulmaz özellikle sınayan test.
- [`exclude_test.c`](tests/exclude_test.c.md) — Ödeme/banka "dokunma" listesini (`src/engine/exclude.c`): ana makine adı eşleştirici, DNS yanıtlarından öğrenilen adresler, öğrenilen adres tabloları ve `--exclude` dosya yükleyicisini sınayan test.
- [`filtereval.h`](tests/filtereval.h.md) — `policy_build_filter` ve `udp_windivert_clause` çıktısındaki WinDivert süzgeç metnini WinDivert.dll olmadan değerlendiren küçük bir test değerlendiricisi.

## `tests/fuzz`

- [`README.md`](tests/fuzz/README.md.md) — Fuzz harness'larının (düşman bayt işleyen ayrıştırıcıların) amacını, hedef tablosunu, nasıl çalıştırıldığını ve CI'deki yerini anlatan klasör kılavuzu.

## `tests/fuzz/dict`

- [`dns.dict`](tests/fuzz/dict/dns.dict.md) — DNS iletisi parçalarını (bayraklar, türler, etiketler, sahte yanıt adresleri) içeren libFuzzer sözlüğü.
- [`tls_http.dict`](tests/fuzz/dict/tls_http.dict.md) — TLS ClientHello ve HTTP istek parçalarını içeren libFuzzer sözlüğü.

## `tests/fuzz`

- [`fuzz_common.h`](tests/fuzz/fuzz_common.h.md) — Bütün fuzz harness'larının ortak başlığı: `LLVMFuzzerTestOneInput` bildirimi ve çökerten `FUZZ_CHECK` makrosu.
- [`fuzz_desync.c`](tests/fuzz/fuzz_desync.c.md) — `desync.c` (+ `core/tcpdpi.c`, `core/proto.c`) için fuzz harness'ı: yakalanan bir IPv4/IPv6+TCP ilk isteğinden motorun kurduğu paketlerin değişmezlerini her girdi için doğrular.
- [`fuzz_diag.c`](tests/fuzz/fuzz_diag.c.md) — `src/app/diag.c` site tanı hükmünü (`diag_classify`) her olgu bileşimi için sınayan fuzz harness'ı.
- [`fuzz_dns.c`](tests/fuzz/fuzz_dns.c.md) — `src/engine/dns.c` için fuzz harness'ı: DNS mesaj denetimleri ve hibrit yarış; ham bayt kipi ile, `dns.h`'deki "Holding" kurallarından yazılmış bağımsız bir modele karşı kip.
- [`fuzz_dnswire.c`](tests/fuzz/fuzz_dnswire.c.md) — `src/app/dnswire.c` (temiz çözücü sondalarının ve M1 DoH cevaplarının geçtiği DNS cevap denetimi) ve `src/app/dohm.c` (M1 cevap denetimi, sertifika AD denetimi) için fuzz harness'ı.
- [`fuzz_exclude.c`](tests/fuzz/fuzz_exclude.c.md) — `src/engine/exclude.c` (ödeme/banka "asla dokunma" listesi) için fuzz harness'ı; tek kaynaktan iki hedef çıkar: bellek içi adlar/DNS öğrenme ve liste dosyası yükleyici.
- [`fuzz_proto.c`](tests/fuzz/fuzz_proto.c.md) — `src/engine/core/proto.c` için fuzz harness'ı: bir TCP bağlantısının ilk istemci yükünü (TLS ClientHello / HTTP isteği) ayrıştırma ve decoy ad yeniden yazımı.
- [`fuzz_rawscope.c`](tests/fuzz/fuzz_rawscope.c.md) — `src/engine/core/rawscope.c` için fuzz harness'ı: motorun dokunabileceği hedefler, dokunulan/decoy'suz tablolar ve decoy zararını belirleyen TLS uyarı sınıflandırıcı.
- [`fuzz_udpdpi.c`](tests/fuzz/fuzz_udpdpi.c.md) — `src/engine/core/udpdpi.c` için fuzz harness'ı: UDP sınıflandırıcıları (QUIC Initial, Discord IP keşfi, STUN), WinDivert UDP cümlesi, akış tablosu ve IPv4+UDP decoy kurucu.
- [`fuzz_updpkg.c`](tests/fuzz/fuzz_updpkg.c.md) — `src/app/updpkg.c` için fuzz hedefi: güncelleyicinin indirdiği her şeyi (etiket, `SHA256SUMS.txt`, zip, inflate, PE başlığı, CRC-32) düşmanca baytlarla çalıştırır ve sonuçların değişmezlerini denetler.
- [`fuzz_xlate.c`](tests/fuzz/fuzz_xlate.c.md) — `core/tcpdpi.c` içindeki tlsrec sıra/onay numarası çevirisini (`tcpdpi_xlate_seq_hdr`, `tcpdpi_xlate_ack_hdr`) düşmanca TCP seçenek baytlarıyla çalıştıran ve sonucu bağımsız bir kâhinle karşılaştıran fuzz hedefi.
- [`make_corpus.py`](tests/fuzz/make_corpus.py.md) — Fuzz harness'larının tohum (seed) derlemini tek seferde, deterministik olarak üreten Python betiği; depoya ikili tohum konmaz.
- [`replay.c`](tests/fuzz/replay.c.md) — Her fuzz harness'ını libFuzzer olmadan, sıradan bir derleyiciyle (gcc, clang, MSVC) dosyalar üzerinde çalıştıran yeniden oynatma sürücüsü.
- [`run-linux.sh`](tests/fuzz/run-linux.sh.md) — `targets.txt` içinde "linux" işaretli hedefleri clang (libFuzzer + ASan + UBSan) ile derleyip her birini sınırlı süre fuzz'layan betik; CI işi `fuzz-linux` kullanır.
- [`run-replay.sh`](tests/fuzz/run-replay.sh.md) — "linux" hedeflerini libFuzzer'sız, `replay.c` sürücüsü ve sade gcc (ASan + UBSan) ile derleyip üretilmiş tohum derlemi üzerinde çalıştıran betik.
- [`run-windows.ps1`](tests/fuzz/run-windows.ps1.md) — Fuzz hedeflerini MSVC (AddressSanitizer) ile derleyip ya tohum derlemini yeniden oynatan ya da libFuzzer ile sınırlı süre fuzz'layan PowerShell betiği.
- [`targets.txt`](tests/fuzz/targets.txt.md) — Tüm fuzz hedeflerinin tek listesi: her satır bir harness'ın adını, kaynaklarını, bayraklarını, nerede fuzz'landığını, azami girdi boyunu, süre payını ve sözlüğünü verir.

## `tests`

- [`handover_test.c`](tests/handover_test.c.md) — Yeni kurulan sürüme devri (`src/app/handover.c`) yer tutucu çocuk süreçlerle sınayan test; pencere, yükseltme veya başka bir şey gerekmez.
- [`hosts_test.c`](tests/hosts_test.c.md) — Komut satırında verilen her ana makine için sistem DNS yanıtını ve HTTPS (TCP+TLS) sonucunu yazan, elle çalıştırılan küçük araç.
- [`learn_test.c`](tests/learn_test.c.md) — Ağ başına öğrenmeyi (`src/app/learn.c`): saklanan kayıtlar, yaşlanma, ön ayar sıralaması, ağ bölümleri ve ağ kimliğini kapsamlı biçimde sınayan en büyük birim testlerinden biri.
- [`m1_test.c`](tests/m1_test.c.md) — M1'in (şifreli DNS) saf kararlarını (`src/app/dohm.c`): 24 saat kuralı, saklanan zaman ayrıştırma, temas kapısı, sonuç katlama, WinHTTP hata eşlemesi, yanıt ve Content-Type denetimi ve sertifika ADI denetimini sınayan test.
- [`motion_test.c`](tests/motion_test.c.md) — Arayüzün hareket saatini (`src/app/motion.c`) ve üretilmiş `src/app/ui_tokens.h` içindeki renk makrosunu sınayan, libm kullanmayan birim testi.
- [`netgate_test.c`](tests/netgate_test.c.md) — `src/app/netgate.c` içindeki "yönetilen ağ kapısı" durum makinesini adlandırılmış senaryolarla sınayan birim testi.
- [`netkind_test.c`](tests/netkind_test.c.md) — `src/app/netkind.c` içindeki ağ türü kararını (açık / captive / yönetilen müdahale / yerel AV süzgeci ...) tablo güdümlü satırlarla ve saf yardımcılarla sınayan birim testi.
- [`pfcopy_test.c`](tests/pfcopy_test.c.md) — Oturum açma görevinin korumalı Program Files kopyasıyla ilgili `src/app/system.c` mantığını (görev planı, kopya bütünlüğü, görev komutu, eski `.new` temizliği) gerçek dosyalarla, yükseltmesiz sınayan birim testi.
- [`pieces_test.c`](tests/pieces_test.c.md) — Her boyuttaki yükü sınırlı parçalara kesen `tcpdpi` işlevlerini ve adı ilk segmentte olmayan ClientHello için kesim seçimini, 2.0.2 öncesi referans üreticilerle bayt bayt karşılaştırarak sınayan birim testi.
- [`policy_test.c`](tests/policy_test.c.md) — Motorun saf kararlarını (`src/engine/policy.c`): WinDivert filtre metnini ve ödeme dışlaması önceliğini, eski üreticiyle karşılaştırarak sınayan birim testi.
- [`presets_test.c`](tests/presets_test.c.md) — `src/app/presets.h` içindeki her strateji ön ayarını, her temiz DNS sunucusuyla, motorun argüman çözücüsünden ve filtre üreticisinden geçirip filtre metnini ve paket sınıfı tüketicilerini WinDivert olmadan sınayan birim testi.
- [`probe_loop_test.c`](tests/probe_loop_test.c.md) — `src/app/probe.c` dosyasının G/Ç yarısını yönetici hakkı ve dış ağ olmadan, 127.0.0.1 üzerindeki sahte DNS/TCP/HTTP sunucularla sınayan büyük birim testi.
- [`probe_test.c`](tests/probe_test.c.md) — Otomatik algılayıcının sondalarını (DNS RTT, engel sayfası IP öğrenme, yazılan ad normalleştirme, HTTPS, site teşhisi, ağ türü) gerçek ağda elle çalıştırıp yazdıran araç.
- [`reach_test.c`](tests/reach_test.c.md) — `src/app/reach.c` (3.0.0: ulaşılamayan yerleşik hedeflerin gizlenmesi/yeniden denenmesi) için saf, saatsiz birim testi.
- [`report_test.c`](tests/report_test.c.md) — `src/app/report.c` içindeki tanı raporu üreticisini ve anonimlik denetimini (`report_selfcheck`) sınayan birim testi.
- [`startplan_test.c`](tests/startplan_test.c.md) — `src/app/startplan.c` içindeki denetleyicinin başlatma kararlarını (tam tarama mı hızlı başlatma mı), doğrulama kararını ve ertelenmiş DNS yeniden başlatmasını girdi kombinasyonlarının tamamı üzerinde sınar.
- [`statsline_test.c`](tests/statsline_test.c.md) — Motorun `STATS` satırını ayrıştıran `stats_line_parse` (`src/app/statsline.c`) işlevini gidiş-dönüş, bozuk satır ve rastgele bozma testleriyle sınar.
- [`testroot.h`](tests/testroot.h.md) — Güncelleyici testlerinin ortak geçici klasörünü kuran başlık: korumalı DACL'li, Türkçe harfli ve boşluklu alt klasör.
- [`tray_test.c`](tests/tray_test.c.md) — Tepsi simgesi geri çağrı ilkesini (`src/app/traypolicy.h`) sınar: gerçek ya da başka bir program tarafından sahte gönderilmiş `WM_TRAY` iletisinin yükseltilmiş uygulamaya ne yaptırabileceği.
- [`uia_probe.c`](tests/uia_probe.c.md) — TurkishDPI penceresini yerel UI Automation ile (Narrator/NVDA'nın kullandığı API) gezen, ekran okuyucunun ne aldığını yazdıran ve e2e betikleri için pencereyi/tepsi simgesini/menüyü sürebilen elle çalıştırılan araç.
- [`uictl_test.c`](tests/uictl_test.c.md) — Pencerenin denetim listesini (`src/app/uictl.h`) pencere açmadan sınar: her kimlik listede tam bir kez, dağıtıcı tarafından tanınır, sayfaya sığar, aynı sayfada çakışmaz.
- [`uidetails_test.c`](tests/uidetails_test.c.md) — "Ayrıntılar" sayfasının içerik geometrisini, kaydırma aritmetiğini ve metinlerini (`src/app/uidetails.c`) sınar (`docs/design/V3-SPEC.md` bölüm 3 ve 10).
- [`uihome_test.c`](tests/uihome_test.c.md) — Ana ekranın içerik modelini (`src/app/uihome.c`) sınar: `docs/design/V3-SPEC.md` bölüm 2.2'deki her satır için glif ve ton, başlık, alt satır, eylem yuvası, sol alt metin ve bildirimler; orta üç nokta ve dengeli satır kırma.
- [`uisettings_test.c`](tests/uisettings_test.c.md) — Ayarlar sayfasının satır modelini (otomatik başlatma, güncelleme, ödeme koruması), Sitelerim sayfasının geometri ve metinlerini, ikinci tıklama kuralını ve kaldırma onayı metinlerini (`src/app/uisettings.c`) sınar.
- [`uisite_test.c`](tests/uisite_test.c.md) — "Site kontrolü" sonuç kartını (`src/app/uisite.c`) her denetleyici kodu için, şartname sınırlarıyla ve kullanıcının yazdığı girdinin denetimiyle sınar.
- [`upd_net_probe.c`](tests/upd_net_probe.c.md) — Güncelleyicinin 1. aşamasını GitHub'daki YAYINLANMIŞ sürüme karşı elle denemek için araç: son sürümü sorar, indirir, doğrular, sahneler, sahte bir uygulama klasörüne kurar, geri alır, tekrar kurar ve onaylar.
- [`upd_stage_test.c`](tests/upd_stage_test.c.md) — Güncelleyicinin sahneleme, kurma, günlük (journal), geri alma ve kurtarma mantığını (`src/app/system.c`, `updplan.c`, `updpkg.c`) gerçek dosyalarla sınar; yükseltme ve ağ gerekmez.
- [`upd_swap_test.c`](tests/upd_swap_test.c.md) — Güncellemenin dosya kuran yarısını (`upd_install_files`, commit ve geri alma, `src/app/system.c`) gerçek dosyalar üzerinde, yükseltilmeden ve ağsız sınar.
- [`updpkg_test.c`](tests/updpkg_test.c.md) — Güncelleme paketi okuyucusunu (`src/app/updpkg.c`) sınar: CRC-32, inflate, `SHA256SUMS.txt` araması, zip çıkarma ve reddedilen zipler, etiket ve PE sürümü.
- [`updpkg_vectors.h`](tests/updpkg_vectors.h.md) — `updpkg_test.c` için Python'un `zlib`/`zipfile` modülleriyle üretilmiş sabit bayt dizileri (ham DEFLATE akışları ve deflate'li bir zip).
- [`updplan_test.c`](tests/updplan_test.c.md) — Otomatik güncelleyicinin saf kararlarını (`src/app/updplan.c`) sınar: zamanlama, kurulum anı, başarısız etiket belleği, kurulum günlüğü, manifest ve WinDivert takas planı.
- [`windivert_hash_test.c`](tests/windivert_hash_test.c.md) — `src/engine/windivert_dyn.c` içindeki WinDivert.dll/sürücü SHA-256 sabitlemesini, gerçek sürücüye dokunmadan sınayan küçük program.
- [`xlate_test.c`](tests/xlate_test.c.md) — TLS kayıt bölmesinin (tlsrec) sıra numarası çevirisini (`tcpdpi_xlate_*`) bir bağlantının kapanışı, dört'lü yeniden kullanımı, SACK ve sağlama toplamı güncellemesi boyunca bağımsız bir modele karşı sınar.

## `tools`

- [`README.md`](tools/README.md.md) — `tools/` klasöründeki bakımı yapılan geliştirici araçlarının (özellikle yükseltilmiş uçtan uca betikleri) tablosu, güvenlik kuralları ve girdilerin nasıl hazırlanacağı.
- [`bmp_to_png.py`](tools/bmp_to_png.py.md) — `--ui-preview` ile alınan BMP ekran görüntüsünü Pillow ile PNG'ye çeviren küçük Python betiği.
- [`docs_map_check.py`](tools/docs_map_check.py.md) — Her kaynak dosyasının `docs/kod/` altında sayfası olduğunu, sayfaların biçimini ve kaynak olmayan her dosyanın `docs/kod/BELGELER.md` içinde anıldığını denetleyen betik.
- [`e2e.ps1`](tools/e2e.ps1.md) — 2.x sürümleri için, gerçek makinede ve yönetici hakkıyla çalışan uçtan uca yayın denetimi: adımları PASS/FAIL/SKIP olarak günlük kanıtıyla raporlar ve makineyi eski haline getirir.
- [`e2e_common.ps1`](tools/e2e_common.ps1.md) — Yükseltilmiş uçtan uca betiklerin (`e2e.ps1`, `e2e_update.ps1`, `measure.ps1`; `e2e_v30.ps1` ve test kitleri de) ortak yardımcı kitaplığı: süreç/günlük/UI okuma, korumalı çalışma klasörü, yedek alma ve doğrulamalı geri yükleme, adım ve sonuç yönetimi.
- [`e2e_helpers_test.ps1`](tools/e2e_helpers_test.ps1.md) — `e2e_common.ps1` (ve ona bağlı `e2e_v30_lib.ps1`, `e2e_updtest_lib.ps1`) yardımcılarını yönetici hakkı olmadan, geçici klasörde sınayan birim tarzı PowerShell betiği.
- [`e2e_update.ps1`](tools/e2e_update.ps1.md) — Gerçek tek tıkla güncellemeyi, otomatik güncellemeyi ve geri almayı denetleyen yükseltilmiş betik: eski etiketli bir yapı kendini yayımlanmış son sürüme günceller.
- [`e2e_updtest.ps1`](tools/e2e_updtest.ps1.md) — Kendi kendini güncelleme yolunun, test deposundaki (`farmex441-temp/TurkishDPI-updtest`) gerçek CI yapılarıyla yükseltilmiş (yönetici) prova betiği; her çalıştırmada tek senaryo (S1..S6) yürütür ve makineyi `finally` içinde eski haline getirir.
- [`e2e_updtest_all.ps1`](tools/e2e_updtest_all.ps1.md) — Güncelleme provasının tüm senaryolarını (`e2e_updtest.ps1` S1..S6 ve S6b) tek yükseltilmiş konsoldan, test deposundaki "latest" etiketini bekleyerek sırayla çalıştıran sarmalayıcı.
- [`e2e_updtest_lib.ps1`](tools/e2e_updtest_lib.ps1.md) — Güncelleme provasının (`e2e_updtest.ps1`, `e2e_updtest_all.ps1`) saf yardımcıları: senaryo tablosu, yayın klasörü denetimi, zip açma, exe'nin güncelleme adresi ve `releases/latest` yanıtı kararları.
- [`e2e_v30.ps1`](tools/e2e_v30.ps1.md) — 3.0 sürümünün gerçek makinede, tek yükseltmeyle (UAC) çalışan uçtan uca denetim betiği; kurulu TurkishDPI'yi durdurur, test yapılarını korumalı bir klasörden çalıştırır ve sonunda kurulu kopyayı olduğu gibi geri koyar.
- [`e2e_v30_lib.ps1`](tools/e2e_v30_lib.ps1.md) — `e2e_v30.ps1` tarafından nokta-kaynaklanan, sistem durumuna dokunmayan saf yardımcılar (yayın klasörü denetimi, zip açma, sahiplik ve kaldırma kararları).
- [`gen_ui_tokens.py`](tools/gen_ui_tokens.py.md) — `docs/design/tokens.json` tasarım jetonlarından `src/app/ui_tokens.h` başlığını üreten (ya da güncelliğini denetleyen) saf Python betiği.
- [`make_icons.py`](tools/make_icons.py.md) — TurkishDPI'nin uygulama simgesini, durum renkli tepsi simgelerini ve logosunu Pillow ile çizip `.ico`/`.png` dosyaları olarak yazan geliştirme betiği.
- [`measure.ps1`](tools/measure.ps1.md) — Gerçek uygulamadan iyileştirme planının hedef tablosundaki sayıları (başlangıç süresi, duraklat/çıkış yanıtı, bağlantı başına paket, selftest) ölçen, iki sürümü karşılaştırabilen yükseltilmiş PowerShell aracı.
- [`msvc_check.ps1`](tools/msvc_check.ps1.md) — Tüm kaynakları MSVC ile derleyip (`cl /c`) tüm birim testlerini AddressSanitizer altında derleyip çalıştıran, MinGW ve yönetici hakkı gerektirmeyen denetim betiği.
- [`symtrim_check.py`](tools/symtrim_check.py.md) — `Makefile`'ın bağlama sonrası `objcopy` ile yaptığı sembol kırpmanın yalnızca `.text$`, `.xdata$`, `.pdata$` bölüm sembollerini sildiğini kanıtlayan saf Python denetimi.
- [`tokens_check.py`](tools/tokens_check.py.md) — `docs/design/tokens.json` dosyasındaki tasarım jetonlarının adlarını, değer türlerini ve her iki tema için WCAG 2.x karşıtlık oranlarını denetler.
- [`ui_shots.ps1`](tools/ui_shots.ps1.md) — Yönetici hakkı gerektirmeden `TurkishDPI.exe --ui-preview` ile senaryo x sayfa x ölçek ekran görüntüleri üretip PNG'ye çeviren geliştirme aracı.
