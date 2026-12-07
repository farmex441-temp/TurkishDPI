# D3 - 3.1.0 öğrenme paketleri: pasif sinyal, sağlayıcı ön bilgisi, yöntem listesi (tasarım, kod yok)

Tarih: 2026-12-07. Dal: `wp/d3-design` (`origin/dev/v31` = `338876d` üzerinden). Plan: `docs/GELISTIRME-PLANI-V3.md`
bölüm 2.5 madde 8, 2.4, 6 "v3.1.0", 7, 9. Biçim örneği: `docs/design/D1-SIFRELI-DNS.md`.

Kaynak gösterme kuralı:
- `dosya:satır` motor dosyaları, `engine_proc.c`, `smart.c`, `learn.h`, `presets.h`, `config.c`, `ctlrules.h` için
  `338876d` sürümündedir. `app.c`, `reach.h`, `netgate.h`, `diag.h` için `dd4b77c` sürümündedir (`dev/v30`'un en yeni
  işi; `git show dd4b77c:src/app/app.c`). `engine_proc.c` iki sürüm arasında 2 satır kayar; burada `338876d` geçerli.
- **[varsayım]**: kodda doğrulayamadığım şey. **[ÖLÇ]**: gerçek hatta, yönetici izniyle ölçülmesi gereken şey.
  **[belge]**: WinDivert belgesinden bildiğim, başlık dosyasında yalnızca adı geçen şey.
- Hiçbir şey derlenmedi, çalıştırılmadı. `TurkishDPI.exe` hiç başlatılmadı.

İçindekiler: 0 Karar özeti · 1 Bugünkü durum (koddan) · 2 Pasif sinyal · 3 Sağlayıcı ön bilgisi · 4 Yöntem listesi ·
5 Gizlilik ve tehdit modeli · 6 Ayak izi · 7 Testler: birim testi ile gerçek hat · 8 Paketler ve sıra ·
9 Sahibine açık sorular · 10 Hangi durumda yapmaya değmez · Ek A Ölçüm protokolleri · Ek B Varsayımlar listesi

---

## 0. Karar özeti

| Paket | Öneri | Bir cümlelik gerekçe |
|---|---|---|
| Pasif sinyal | **Küçültülmüş hâliyle yap**, iki adımda | Etkin kipte ikinci tutamağa gerek yok: mevcut tutamak her giden ClientHello'yu (yeniden gönderilenler dahil) ve sahte RST'yi zaten görüyor. Salt dinleme tutamağı yalnız **bekleme kipinde**, yalnız Sitelerim boş değilse açılan ayrı bir "gözlem" motoru olarak kalır |
| Sağlayıcı ön bilgisi | **Yapma; yalnız gölge ölçüm ekle** | Uygulama, üçüncü tarafa bir şey göndermeden sağlayıcıyı bilemiyor (engel sayfası adresi bütün Türk sağlayıcılarında aynı, `dns.c:76-80`). Elimizde tek sağlayıcının ölçümü var. Gölge ölçüm, "makinenin diğer ağlarının oyu" ilk denemede ne seçerdi, onu günlüğe yazar; hiçbir sırayı değiştirmez |
| Yöntem listesi | **Küçültülmüş hâliyle yap** | Önce aday tablosu + G1 aracı + ölçüm protokolü (tam ayrık dosyalar). `app.c`'ye bağlayan arama kısmı (M-SEARCH) ancak bir gerçek rapor ya da `EV` satırı kapı koşulunun gerçekleştiğini gösterince. Türk Telekom'da kapı hiç açılmıyor (preset 0 çalışıyor), yani bugün ölü kod olur |

Plandan iki bilinçli sapma var. Eleştirmen bunları özellikle sınamalı:
1. Plan "motorun ikinci bir salt dinleme tutamacı" diyor. Etkin kipte bunu önermiyorum (bölüm 2.2). Salt dinleme
   tutamağı yalnız motorun çalışmadığı bekleme kipinde anlam taşıyor.
2. Plan sağlayıcı ön bilgisini v3.1.0 işi olarak sayıyor. Ben mekanizma yerine yalnız ölçüm öneriyorum (bölüm 3.5).

---

## 1. Bugünkü durum (koddan)

### 1.1 Motorun gördükleri

- **Tek tutamak, tek katman:** `WinDivertOpen(filter, WINDIVERT_LAYER_NETWORK, 0, 0)` (`engine.c:713`). Bayrak yok,
  yani her eşleşen paket yoldan alınır ve motor geri gönderene kadar bekler.
- **Süzgeç** (`policy.c:61-134`, `exact = 1` her zaman, `engine_args.c:134`):
  - giden: 443/80'e ClientHello (`Payload[0]==22`, `Payload[1]==3`, `Payload[5]==1`), HTTP istek satırları;
    tuzaklı yöntemlerde istemcinin TLS uyarıları (`policy.c:83-94`). tlsrec'te her giden IPv4 443 bölümü;
  - gelen, 443/80'den: yalnız "sahte görünen" RST'ler (yük yok; IPv4'te IP kimliği küçük pencerede, IPv6'da akış
    etiketi 0) (`policy.c:120-123`). SYN-ACK yalnız `--autottl` ve tuzakla (`:126`). TLS uyarısı yalnız tuzakla
    (`:127-129`);
  - **ServerHello hiç yönlendirilmiyor.** Yani motor bir bağlantının başarılı olduğunu hiç görmüyor.
- **ClientHello'nun adı:** `decide_tcp_out` her yönlendirilen giden bölümü `proto_inspect` ile ayrıştırıyor ve ad
  konumunu buluyor (`decide.c:443`). Ödeme koruması bu adla karar veriyor (`decide.c:447-454`).
- **Yeniden gönderim:** Windows bir ClientHello'yu yeniden gönderince bölüm aynı baytlarla başlıyor, aynı süzgeçten
  geçip yine motora geliyor. Motor bunu yeni bir ClientHello gibi yeniden bölüyor (`decide.c:442-487`). Aynı
  4'lü + aynı sıra numarasını sayan bir şey bugün yok (motorda "retrans" araması boş; yalnız `dns.c:30`'da DNS için
  var).
- **tlsrec istisnası:** kaydı bölünmüş bir bağlantının sonraki her bölümü, sınıflandırmadan önce `resend4` yolundan
  döner (`decide.c:430-440`). Yeniden gönderilen ClientHello oraya gider ve `proto_inspect`'e hiç ulaşmaz.
- **Sahte RST:** yalnız motorun o sunucuya dokunduğu durumda düşürülüyor (`rawscope_touched`, `decide.c:362-365`) ve
  "Reset distance" notu yazılıyor (`decide.c:347-358`, `engine.c:270-275`).
- **Motor → uygulama:** stdout satırları. `STATS` dışındaki her satır günlüğe kopyalanıyor (`engine_proc.c:133-137`).
  Döngü stdout'a hiç yazmıyor; not kuyruğu var (16 satır, dolarsa sayılıp düşürülüyor, `engine.c:134-198`).
- **Uygulama → motor:** yalnız stdin borusu. Motor baytları okuyup atıyor, kapanınca duruyor (`engine.c:562-588`).
  Boru `CreatePipe(..., NULL, 0)` ile, yani yükseltilmiş belirtecin varsayılan DACL'iyle kuruluyor
  (`engine_proc.c:595-596`). D1 (`D1-SIFRELI-DNS.md` 5.3) bu borunun "adsız, kimse açamaz" yorumunun yanlış olduğunu
  ve açık DACL alması gerektiğini zaten yazdı.
- **Komut satırı günlüğe giriyor:** `log_line("starting engine: preset %d: %s", preset, args)` (`engine_proc.c:590`).
  Aynı argümanlar `g_running_args` olarak "aynıysa motoru yeniden başlatma" kararında kullanılıyor
  (`engine_proc.c:567`). Arabellek 1024 bayt (`engine_proc.c:45`).

### 1.2 Uygulamanın bildikleri

- **Sitelerim:** `g_sites`, en çok `PROBE_MAX_HOSTS` (8) − yerleşik hedef sayısı. Yerleşik hedef üç tane, yani en
  çok 5 site (`config.c:17-38`, `probe.h:8`). Siteler her yoklama turunda yerleşiklerle birlikte yoklanıyor
  (`watch_list`, `app.c:267-272`) ama hiçbir karara girmiyor (`config.c:21-24`).
- **Nöbetçi:** varsayılan 10 dakikada bir (`app.c:4697`). İlk başarısızlık 20 sn sonra yeniden denetleniyor
  (`watchdog_check`, `app.c:2822-2871`). Doğrulanmış başarısızlık kaydediliyor (`health_record`, `app.c:2656-2664`).
- **Bekleme kipi:** hiçbir yöntem hedefleri açmıyor ama hedefler motorsuz açılıyorsa motor durur, durum
  `ST_STANDBY` olur (`app.c:2611-2619`). Bu kipte motor yok. Nöbetçi motorsuz yoklamaya devam ediyor
  (`app.c:2826`).
- **Tanı:** `method_diag` başarısız hedefleri, aynı yöntemin motoru çalışırken, tek bir 4,5 sn'lik süre içinde
  inceliyor (`app.c:2225-2312`, `ctlrules.h:176-178`). Hibrit DNS açıkken bu ağın engel sayfaları bilinmiyorsa
  sonuç "bilinmiyor" (`app.c:2233-2252`). `ctl_diag_name_based` kuralları `ctlrules.h:187-202`'de.
- **Kurum ağı kapısı:** `netgate_managed`, `NK_ALLOW_SEARCH`, `NK_ALLOW_LEARN` (`netgate.h:52-87`,
  `app.c:2437-2442`).
- **Ulaşılabilirlik:** `reach_required() == 0` ise "doğrulanacak bir şey yok", hiçbir şey kaydedilmiyor
  (`app.c:2082`, `reach.h:184-194`).
- **Sıralama:** `smart_order` → `learn_order` (`smart.c:496-499`, `learn.h:164-184`). Yeni bir ağ indeks sırasını
  alıyor (`learn.h:173-175`).
- **Sağlayıcı:** tanı raporunda bir alan var (`report.h:67-74`) ama hiç doldurulmuyor; `report_fill` onu 0
  ("bilinmiyor") bırakıyor (`app.c:4393-4397`).
- **Engel sayfası adresleri:** ağ başına `b0..b7` ve `bt` (`app.c:890-1014`). Motor 195.175.254.2'yi hibrit kipte
  kendisi ekliyor, yorumuna göre "bütün Türk sağlayıcılarının yanıt verdiği BTK engel sayfası" (`dns.c:76-80`).

---

## 2. Pasif sinyal

### 2.1 Amaç ve sınır (plandan)

Yalnız Sitelerim. Motor ad ya da ad özeti değil, sıra numarası bildirir. Pasif tetik en çok 10 dakikada bir, yalnız
bir **etkin kontrol** planlar. Öğrenme kayıtlarına hiçbir şey yazmaz.

Bugün ne kazandırır, dürüstçe:
- Sitelerim zaten her nöbetçi turunda yoklanıyor (bölüm 1.2). Pasif sinyal yeni bilgi getirmiyor; tespit süresini
  "en çok 10 dk (ortalama 5)" düzeyinden "kullanıcı siteyi açmaya çalıştıktan birkaç saniye sonra" düzeyine
  indiriyor.
- Tetiklenen kontrol yerleşik hedefleri de yokluyor. Yöntem herkes için bozulmuşsa ikinci vuruşla yeniden tarama
  başlar (bugünkü nöbetçi kuralı). Yalnız kullanıcının sitesi açılmıyorsa sonuç yalnız o sitenin satırını günceller:
  A5 kuralı gereği kullanıcının sitesi karar veremez.
- Bekleme kipinde motor olmadığı için bugün hiçbir pasif sinyal yok. Planın ölçü tablosundaki "yeni engelin 30 sn'de
  fark edilmesi … bekleme kipinde ölçülecek" hedefi (plan bölüm 3) ancak bekleme kipinde bir dinleyiciyle
  karşılanabilir.

### 2.2 İkinci tutamak gerekiyor mu?

**Etkin kip (motor çalışıyor): hayır.** Gerekçe:
- Mevcut tutamak, Sitelerim'den bir ada giden her ClientHello'yu ve onun her yeniden gönderimini görüyor
  (bölüm 1.1). Aynı 4'lü + aynı sıra numarasıyla ikinci ve üçüncü kopya, sunucunun ClientHello'yu hiç onaylamadığı
  anlamına geliyor. Bu, kullanıcının gördüğü "site açılmıyor" durumunun ta kendisi.
- Mevcut tutamak, o bağlantıya gelen sahte RST'yi de görüyor ve düşürüyor (`decide.c:362`).
- Süzgeç değişmiyor. Yeni yönlendirilen paket sayısı **sıfır**. "Her yönlendirilen paket iki bağlam geçişi" kuralı
  (CLAUDE.md "Narrow filter") hiç zorlanmıyor.

Etkin kipte ikinci tutamağın tek ek kazancı: motorun düşürmediği sıfırlamaları (sahte görünmeyen RST) ve
ServerHello'yu görmek. Bunu reddediyorum:
- ServerHello yalnız "oldu" sinyali verir. "Bir etkin kontrol planla" kararı için gerekmiyor.
- "Sahte görünmeyen RST" ile tarayıcı bağlantıyı bırakır. Bu durumda yeniden gönderim olmaz, sinyal kaçar. Bu bir
  boşluk; ölçülmeden büyüklüğü bilinmiyor **[ÖLÇ]**. Ölçüm boşluğun büyük olduğunu gösterirse bölüm 2.9'daki
  "gözlem tutamağı etkin kipte de" seçeneği yeniden açılır.

**Bekleme kipi (motor yok): evet, ama ayrı bir gözlem motoru olarak.** `TurkishDPI.exe --engine --observe` yalnız
dinleyen bir motor süreci başlatır:
- `WinDivertOpen(filter, WINDIVERT_LAYER_NETWORK, 0, WINDIVERT_FLAG_SNIFF | WINDIVERT_FLAG_RECV_ONLY)`
  (bayrak değerleri `windivert.h:191-195`);
- `SNIFF` [belge]: paket yoldan alınmaz, kopyası kuyruğa konur, asıl paket beklemeden yoluna devam eder. Yani gecikme
  eklemez ve hiçbir paketi düşüremez;
- `RECV_ONLY` [belge]: tutamaktan gönderim yapılamaz. Böylece bir hata bile paket enjekte edemez;
- `--observe` başka hiçbir yöntem seçeneğiyle birlikte kabul edilmez (ayrıştırıcı reddeder). Bu kipte `decide` hiç
  çağrılmaz, yalnız sinyal modülü çağrılır.

Gözlem motoru yalnız şu üç koşulda çalışır: durum `ST_STANDBY`, Sitelerim boş değil, ağ türü `NK_ALLOW_ENGINE` veriyor
(kurum ağında hiç çalışmaz).

### 2.3 Sinyal tanımı

Yeni saf modül: `src/engine/sitewatch.c/.h`. Win32 ve WinDivert yok; Linux'ta sanitizer altında sınanabilir.

```c
#define SW_NAMES     8          /* en çok izlenen ad (Sitelerim ≤ 5; pay bırakıldı)          */
#define SW_NAME_CAP  128        /* REACH_HOST_CAP ile aynı                                      */
#define SW_FLOWS     32         /* izlenen bağlantı                                             */
#define SW_FLOW_MS   20000      /* bir bağlantı en çok bu kadar izlenir                         */
#define SW_COPIES    3          /* ilk gönderim + 2 yeniden gönderim                            */
#define SW_QUIET_MS  600000     /* aynı ad için motorun iki raporu arası en az                  */

typedef struct {
    uint32_t key;               /* uzak adres (IPv4 olduğu gibi, IPv6 decide_key6)              */
    uint16_t sport, dport;      /* ağ bayt sırasında değil, sayı olarak                         */
    uint32_t seq;               /* ClientHello'nun ilk baytının sıra numarası                    */
    uint64_t first_ms;
    uint8_t  idx, copies, rst, told, v6, used;
} sw_flow_t;

typedef struct {
    uint32_t gen;               /* uygulamanın liste kuşağı                                     */
    int      n;
    char     name[SW_NAMES][SW_NAME_CAP];
    uint8_t  len[SW_NAMES];
    sw_flow_t f[SW_FLOWS];
    uint64_t last_told[SW_NAMES];
} sitewatch_t;

int  sitewatch_parse_line(sitewatch_t *w, const char *line, size_t len);  /* 1 tamam, 0 bozuk: liste boşaltılır */
int  sitewatch_match(const sitewatch_t *w, const char *name, size_t len); /* idx ya da -1                       */
void sitewatch_hello(sitewatch_t *w, int idx, uint32_t key, int v6, uint16_t sp, uint16_t dp,
                     uint32_t seq, uint64_t now);    /* yeni bağlantı ya da yeniden gönderim (aynı seq)       */
void sitewatch_resent(sitewatch_t *w, uint32_t key, uint16_t sp, uint16_t dp, uint32_t seq, uint64_t now);
                                                     /* tlsrec yolunda: adı bilinmeyen kopya, yalnız sayar    */
void sitewatch_rst(sitewatch_t *w, uint32_t key, uint16_t sp, uint16_t dp, uint64_t now);
int  sitewatch_due(sitewatch_t *w, uint64_t now, int observe, int *idx, int *why);  /* 1: bir satır yaz      */
```

Kurallar:
- **Eşleşme:** ad küçük harfe çevrilir; tam eşleşme ya da etiket sınırında sonek eşleşmesi (`m.example.com`,
  `example.com` ile eşleşir; `badexample.com` eşleşmez). Sondaki nokta yok sayılır.
- **Kayıt:** yalnız ödeme korumasının dışında kalan, adı segmentte olan ClientHello'lar sayılır. Ödeme koruması
  kapsamındaki bağlantıya motor dokunmuyor, yani başarısızlığı yöntemin suçu olamaz.
- **Yeniden gönderim:** aynı anahtar, kapılar ve `seq`, `first_ms`'den `SW_FLOW_MS` içinde. Kısaltılmış ya da yeniden
  paketlenmiş kopya da aynı `seq` ile başlar ve sayılır. tlsrec yöntemlerinde kopya `resend4`'e gider
  (`decide.c:430-438`): oradan `sitewatch_resent` çağrılır, adı gerekmez.
- **Rapor koşulu (etkin kip):** `copies >= SW_COPIES` ya da (`rst && copies >= 2`).
  - Neden 3 kopya? CLAUDE.md'ye göre ölçülen hop uzaklığı TTL'li tuzakta Windows ilk gerçek bölümü 300 ms RTO'dan
    sonra **bir kez** yeniden gönderiyor ve site yine açılıyor. 2 kopya o yöntemde her bağlantıda yanlış tetik
    olurdu.
  - Bu eşik bir tahmin **[ÖLÇ]**.
- **Rapor koşulu (gözlem kipi):** sahte görünen bir RST (`tcpdpi_is_injected_rst4/6`, etkin kiptekiyle aynı sınıflayıcı)
  ya da `copies >= SW_COPIES`. Bu kipte RST düşürülmediği için tarayıcıya ulaşıyor; tek RST yeterli.
- **Bir kez:** her bağlantı en çok bir kez rapor edilir (`told`). Her ad için motor en çok `SW_QUIET_MS`'de bir satır
  yazar.
- **Tablo dolarsa:** en eski giriş gider. Süresi dolan girişler her çağrıda temizlenir. Bellek sabit
  (~32 × 32 bayt + 8 × 128 bayt).

### 2.4 Motorun adları öğrenmesi

**Komut satırı reddedildi.** Dört nedeni var:
1. Argümanlar günlüğe yazılıyor (`engine_proc.c:590`). Adlar diske girer. Bu, planın gizlilik kuralını çiğner.
2. `g_running_args` karşılaştırması (`engine_proc.c:567`) yüzünden her site ekleme/silme motoru yeniden başlatır.
3. Uzunluk: 5 ad × 127 karakter, 1024 baytlık `g_running_args`'ı ve `cmd` arabelleğini (`engine_proc.c:429-433`) aşar.
4. Aynı makinedeki başka süreçler bir sürecin komut satırını okuyabilir **[varsayım: Windows 8.1'den beri
   `ProcessCommandLineInformation` için `PROCESS_QUERY_LIMITED_INFORMATION` yetiyor; yükseltilmiş bir sürece de
   yükseltilmemiş süreçten bu hak veriliyor. Doğrulanmadı.]**

**Seçilen: mevcut stdin borusu.** Uygulama "Filter activated"dan sonra ve Sitelerim her değiştiğinde tek satır yazar:

```
sites <gen> <n> <ad1> <ad2> ...\n
```

- `gen`: 32 bitlik sayaç, her liste değişiminde bir artar. `n` 0..8. Adlar `[a-z0-9.-]`, 1..127 karakter (`config.c`
  zaten normalleştiriyor).
- Satır en çok 1100 bayt. Motor `stdin_watch` içinde (`engine.c:575-588`) okuduğu baytları atmak yerine bir satır
  biriktirir. Satır çok uzunsa ya da bozuksa liste boşaltılır, motor `Site watch: list refused` yazar (içerik
  yankılanmaz). EOF davranışı aynen kalır.
- Liste bir SRW kilidiyle korunur. Döngü yalnız ClientHello'da, paylaşımlı kilitle okur.
- Paket A-PASSIVE iki boruya da açık DACL verir (D1 5.3'te yazılanı uygular): SYSTEM ve BUILTIN\Administrators tam
  erişim, başka kimse yok; sahip Administrators; `bInheritHandle = FALSE`, devralma yalnız mevcut tanıtıcı listesiyle.
  Ayrıca `engine.c:567-568`'deki yanlış yorum düzeltilir.

**Motorun yazdığı satır (stdout):**

```
Site signal: gen=<gen> idx=<i> why=retx|rst
```

- Ad, adres, kapı yok. Satır `note()` kuyruğundan geçer (`engine.c:143-159`). Kuyruk doluysa düşer; bu yalnız bir
  tetiğin kaybıdır.
- `engine_reader` bu satırı **günlüğe yazmaz**, `STATS` gibi ayrı tutar (`engine_proc.c:133`). Satır yalnız
  `gen == g_sites_gen` ve motor kuşağı güncelse (`ctx->gen == g_engine_gen`) kabul edilir. Sonuç bir
  `InterlockedOr(&g_site_signal, 1u << idx)` ve denetleyiciyi uyandıran yeni bir olaydır (`g_passive_event`).

### 2.5 Uygulama tarafı: tetikten etkin kontrole

Yeni saf modül: `src/app/passive.c/.h` (`tests/passive_test.c`).

```c
typedef struct {
    unsigned long long last_check_ms;   /* bu ağdaki son pasif kontrol (GetTickCount64)            */
    unsigned long long last_round_ms;   /* herhangi bir yoklama turu (nöbetçi, tarama, site testi)   */
    unsigned long long armed_ms;        /* motor ya da ağ değişiminden beri                            */
    int checks_hour, hour_start;        /* saat başına sayaç                                          */
    wchar_t net[40];
} passive_t;

typedef enum { PS_SKIP, PS_CHECK } passive_act_t;
passive_act_t passive_decide(passive_t *p, const wchar_t *net, unsigned long long now,
                             int state_kind, int in_scan, int paused, unsigned allowed, int *why_skip);
```

Kontrol şu koşulların hepsi tutarsa yapılır, yoksa sinyal atılır:
- son pasif kontrolden bu yana en az 10 dk;
- son herhangi bir yoklama turundan bu yana en az 2 dk;
- motor başladıktan ya da ağ değiştikten sonra en az 60 sn geçmiş;
- saatte en çok 3;
- tarama, site testi, duraklatma, güncelleme ya da kurum ağı durumu yok; ağ türü `NK_ALLOW_ENGINE` veriyor;
- durum `ST_ACTIVE`, `ST_PARTIAL` ya da `ST_STANDBY`.

Ağ değişiminde durum sıfırlanır ve hiçbir şey diske yazılmaz.

**Kontrolün kendisi:** yeni `passive_check()` (`app.c`), `watchdog_check`'in (`app.c:2822-2871`) kayıtsız bir kopyası:
- `watch_round(CTL_PHASE_FIRST)`, başarısızsa 20 sn bekleme, `watch_round(CTL_PHASE_FAIL_RECHECK)`.
- Doğrulanmış başarısızlıkta ve `control_ok()` geçerse: `set_reason(WHY_PASSIVE)` (yeni neden kodu), sonra
  `auto_scan()` ya da elle kipte `manual_start(g_preset)`.
- `health_record` **hiç çağrılmaz**, `g_wd_failed` ayarlanmaz.
- Gerekçe: tetiklenen turlar arıza şüphesinin hemen ardından yapılıyor. Kaydedilseler başarısızlıklar fazla
  sayılırdı (örnekleme yanlılığı).
- Yeniden taramanın kendi denemeleri bugünkü gibi kaydedilir. Taramalar zaten nöbetçi başarısızlığıyla da başlıyor.
- Nöbetçinin zamanlayıcısı değişmez. Pasif kontrol nöbetçi turu yerine sayılmaz, yoksa nöbetçinin "6 başarıdan
  biri" örneklemesi bozulur.
- Yalnız kullanıcının sitesi açılmıyorsa: tur, Sitelerim satırını bugünkü yoldan (`set_targets_ui`) günceller, başka
  bir şey olmaz.

**Bekleme kipinde:**
- `ST_STANDBY`'ye girerken, Sitelerim boş değilse `engine_start_observe()` (yeni, `engine_proc.c`) gözlem motorunu
  başlatır. Durumdan çıkarken, duraklatmada ve çıkışta durdurur.
- Motor durdurma ve iş nesnesi yolu aynıdır.
- Gözlem motoru `g_running_preset`'i değiştirmez. Nöbetçinin "motor ölü mü" denetimi (`app.c:2826`) ona bakmaz.
- Gözlem motoru başlayamazsa (sürücü hatası dahil) bir günlük satırı yazılır ve bekleme kipi bugünkü gibi sürer.
  `engine_fatal` çağrılmaz, çünkü bu bir yöntem başlatması değil.

### 2.6 Yanlış tetikler

| Durum | Ne olur | Bedeli |
|---|---|---|
| Site çökmüş, yavaş ya da IP engelli | Yeniden gönderimler → kontrol. Yerleşikler açılır, yalnız sitenin satırı "açılmadı" olur | Bir yoklama turu (~5 sn, ~10 HTTPS bağlantısı), en çok 10 dk'da bir |
| Kullanıcı sekmeyi kapattı | Windows kopyaları göndermeyi bırakır, eşiğe ulaşılmaz | Yok |
| Kayıplı Wi-Fi | Aynı ClientHello 20 sn içinde 3 kez gidebilir → gereksiz kontrol | Aynı; sıklığı **[ÖLÇ]** |
| tlsrec yöntemlerinde kısmi yeniden gönderim | `sitewatch_resent` sayar; `seq` kayıttakiyle aynı olmalı | Yok sayılır, sorun olmaz |
| IPv6 | `decide` IPv6 TCP'yi işliyor; uzantı başlıklı paketler ayrıştırılmıyor (`decide.c:53`) | O bağlantılar kaçar |
| ECH | Görünen ad `cloudflare-ech.com`, Sitelerim'le eşleşmez | Sessizce kaçar |
| Ad ilk segmentte değil (büyük PQ ClientHello) | `proto_inspect` adı bulamaz | Kaçar. v2.0.2 ölçümünde en büyük ilk segment 1412 bayttı (CLAUDE.md) |
| QUIC, etkin kip | Motor Initial'ı düşürür, tarayıcı TCP'ye döner | Görülür |
| QUIC, gözlem kipi | Gözlem motoru düşürmez (düşüremez). HTTP/3 bağlantıları hiç görünmez; tarayıcı TCP'ye dönerse görünür | Bekleme kipinde kısmi kapsam; dürüstçe belgelenir |
| Ödeme korumasındaki bir site | Sayılmaz | Kaçar, bilerek |
| Yerel HTTPS tarayan antivirüs | Antivirüsün kendi giden ClientHello'su aynı adı taşır | Görülür |
| Motor yeniden başladı | Tablo boşalır | Kısa bir kör pencere |

### 2.7 Kullanıcının gördüğü

- Yeni bir şey görmez, çünkü durum değişmez. Kontrol yöntemin bozulduğunu doğrularsa nedeni "Site açılmadı, yeniden
  denendi" türü bir alt satır olarak görünür (`WHY_PASSIVE` için yeni metin; ana ekranda DNS/SNI/paket kelimesi yok).
- Sitelerim satırı tazelenir.
- Ayarlar'da yeni bir anahtar yok (bölüm 9, S1). Gözlem motoru bekleme kipinde ikinci bir süreç olarak Görev
  Yöneticisi'nde görünür. README bunu söylemeli.

### 2.8 Günlük ve EV

- Motorun "Site signal" satırı günlüğe girmez (bölüm 5.1).
- Pasif kontrol başına bir satır: `EV type=passive act=check|skip why=<retx|rst|-> skip=<kod> eng=active|observe
  res=ok|fail|rescan`. `idx` **yazılmaz**.
- Gözlem motoru başlangıç/bitiş: bugünkü motor satırları (`engine: pid …`).

### 2.9 Reddedilen ve ertelenen seçenekler

| Seçenek | Karar | Neden |
|---|---|---|
| Etkin kipte ana tutamağa ServerHello kuralı eklemek | Hayır | Bağlantı başına bir paket daha yoldan alınır ve her ServerHello'ya gecikme eklenir. Kazancı yalnız "oldu" sinyali |
| Etkin kipte ikinci, salt dinleme tutamağı (RST + ServerHello) | Ertelendi | Gecikme eklemez ama motora ikinci bir okuma iş parçacığı ve tutamak ekler. Tek kazancı sahte görünmeyen RST'leri görmek; büyüklüğü **[ÖLÇ]** |
| Araştırmadaki oran ölçüsü (tls_ok/…) | Hayır | Plan 2.5 madde 8: motor her bağlantıyı böldüğü için sağlayıcı değişimini göremez |
| Araştırmadaki `FAILHOST` + SipHash | Hayır | Plan sıra numarası istiyor; özet + anahtar alışverişi gereksiz karmaşıklık |
| Akış katmanı (`WINDIVERT_LAYER_FLOW`, `windivert.h:79`) | Hayır | Bağlantı kuruldu/silindi olaylarını verir ama ad içermez; Sitelerim eşleşmesi yapılamaz |

---

## 3. Sağlayıcı ön bilgisi

### 3.1 Soru

Yeni bir ağda ilk denemenin sırasını "bu sağlayıcıda ne çalışıyor" bilgisine göre değiştirmek. Kısıtlar: üçüncü tarafa
hiçbir şey gönderilmeyecek, kullanıcı tanımlanmayacak, bir ağ tek oy.

### 3.2 Sağlayıcıyı bilmenin yolları (koda karşı)

| Aday | Sonuç | Kanıt |
|---|---|---|
| Öğrenilen engel sayfası adresleri | **Ayırt etmez.** 195.175.254.2, motorun yorumuna göre bütün Türk sağlayıcılarının yanıtı (BTK) | `dns.c:76-80` (yorum; diğer sağlayıcılarda ölçülmedi **[varsayım]**) |
| Sistem çözücüsünün adresi | Evlerin çoğunda yönlendiricinin LAN adresi (192.168.x.1); sağlayıcıyı söylemez. Yalnız doğrudan PPPoE'de (`LEARN_SRC_IFACE`, `learn.h:225`) sağlayıcının çözücüsüdür; o zaman da adres → sağlayıcı tablosu gerekir | Bu makinede ölçülmedi **[varsayım]** |
| M1'in DoH sonuçları (`du`, `dd`) | Sağlayıcı değil, ağın DNS davranışı. Ayırt etmez | `m1.h:15-22` |
| Bağdaştırıcının DNS soneki | DHCP'den gelir; ev yönlendiricilerinde boş ya da "home"/"lan" **[varsayım]** | Kodda okunmuyor |
| İlk genel atlama (TTL sınırlı ICMP) | Mümkün: TTL'i 2-4 olan paketler yalnız sağlayıcının yönlendiricilerine ulaşır, üçüncü tarafa ulaşmaz. Etiket için adres öneki → sağlayıcı tablosu gerekir; gruplama için gerekmez. CGNAT'lı mobil hatlarda ICMP çoğu zaman kapalı **[varsayım]** | Kodda yok; araştırma raporunda öneri (`ogrenme-ve-hatalar.md` d) |
| Sahte RST'nin izi (IP kimliği penceresi, TTL) | Sağlayıcıyı değil engelleyicinin cihazını tanır. Ama ancak bir deneme başarısız olduktan sonra görülür; ilk denemenin sırasını belirleyemez | `policy.c:120-123`, `decide.c:347-358` |
| Kullanıcıya sormak | Mümkün ama ne yapılacağını söyleyecek bir tablo yok | — |

**Sonuç:** Sağlayıcı ancak sezgisel bir izle (ilk genel atlamanın öneki) ve elle yazılmış bir önek tablosuyla
etiketlenebilir. Elimizdeki kanıt **tek bir sağlayıcının tek bir hattı** (Türk Telekom, 2026-11-08 ve 2026-11-14
ölçümleri, CLAUDE.md). O hatta indeks sırası (preset 0 önce) zaten doğru. Gömülü bir "sağlayıcı → yöntem" tablosunun
dolu tek satırı, bugünkü indeks sırasıyla aynı olurdu.

### 3.3 Sağlayıcısız bir ön bilgi: makinenin kendi ağları

Sağlayıcıyı bilmeden de bir ön bilgi kurulabilir: "bu makinenin daha önce öğrendiği ağların oyu".

- **Bir ağ, bir oy:**
  - her `[net_<id>]` bölümünün oyu, o ağın `learn_best` sonucudur (`learn.h:186-190`);
  - oy yalnız `LEARN_CLASS_WORKED` ise sayılır;
  - yüz denemesi olan ağ ile iki denemesi olan ağ eşit sayılır;
  - `net_unknown` ve kurum ağı olarak işaretli ağlar (kayıt yazamadıkları için zaten boş) oy vermez.
- **Eşik:** en az 2 ağ aynı yönteme oy vermiş olmalı ve o yöntem açık çoğunlukta olmalı. Yoksa oy yok, indeks sırası.
- **Etki:** yalnız `smart_learned_count() == 0` olan bir ağda, oylanan yöntem sıranın başına alınır. Wilson sıralamasına
  hiç girmez. İlk sonuç yazıldığı anda ağ "bilinen" olur ve ön bilgi bir daha kullanılmaz. Keşif kuralı
  (`ctl_scan_stop_known`, kazanan + en çok iki deneme) değişmez.
- **Yanlışsa:** oylanan yöntem bu ağda çalışmaz, ~5-6 sn'lik bir başarısız deneme olur (`app.c:790`'daki 5000 ms
  yoklama süresi + motor başlatma), tarama indeks sırasıyla devam eder. Başarısızlık o ağın kendi kaydına yazılır.
  Diğer ağların kayıtlarına dokunulmaz.
- **Kazancı:** ancak kullanıcının ağlarının çoğunda preset 0 dışında bir yöntem kazanmışsa ve yeni ağ da öyleyse bir
  ya da birkaç başarısız deneme (5-15 sn) kazandırır, o da ağ başına bir kez. Türk Telekom'da bu durum yok.

### 3.4 Neden mekanizma olarak yapmamak

- Kanıtsız: oyların bir sonraki ağ için doğru tahmin olup olmadığını bilmiyoruz. Ev (sağlayıcı A) ile okul ya da kafe
  (sağlayıcı B) arasında gidip gelen bir dizüstünde oy ters yönde çalışır.
- Kazanç küçük ve nadir (yukarıda). Buna karşılık hata modu kullanıcıya görünür: yeni ağda ilk açılış bir deneme
  kadar uzar.
- Plan "tek ağ tek oy" diyor ama verinin nereden geleceğini söylemiyor. Bu makinede tek bir sağlayıcının ağları var.

### 3.5 Öneri: gölge ölçüm (yalnız günlük)

- Yeni saf işlev `learn_vote(const learn_rec_t *const *nets, int nnet, int npreset, int today, int *votes, int *voters)`
  (`learn.c`). `tests/learn_test.c` tablo testleriyle sınanır: eşitlik, tek oy, bayat kayıt, `FAILED` sınıfı.
- `smart.c`: bölümleri okurken oyları sayar; diske yazmaz, yalnız bellekte tutar.
- `app.c`: yeni bir ağdaki ilk tam taramanın sonunda tek satır:
  `EV type=prior new=1 vote=<p|-> votes=<k>/<n> won=<p|-> first=<ilk denenen>`.
  Oy hiçbir sırayı değiştirmez.
- Tanı raporuna `prior_hit` alanı eklenmez. Yalnız sahibin kendi günlüğü kanıt toplar (bölüm 9, S4).
- Gölge veri ileride "oy olsaydı kaç deneme kazanılırdı" sorusunu cevaplar. Cevap anlamlıysa (bölüm 10) mekanizma
  3.3'teki gibi açılır. Sağlayıcı etiketi için önek tablosu, ancak birden fazla sağlayıcıdan raporlar gelirse.

---

## 4. Yöntem listesi

### 4.1 Gerçek seçenek uzayı (`engine_args.c:59-119`, `desync.c`)

| Seçenek | Değerler | Davranış (koddan) |
|---|---|---|
| `--desync` | `none` / `fake` / `fakedsplit` / `fakeddisorder` | `none` = tuzak yok (`engine_args.c:87`); `fake` önce tuzak, sonra seqovl ya da kesme ya da asıl bölüm (`desync.c:151-177`); `faked*` 3 bölüm: gerçek-sahte-gerçek (`desync.c:139-150`) |
| `--split` | `off` / `on` / `disorder` | Varsayılan `on` (`raw_desync.h:63`, `:84`). `none` + `off` = paket değişmez, yalnız DNS (`desync.c:135`) |
| `--split-pos` | 1..1000 (0 = adın içinden) | Tek kesme; 0 iken adın içinden en çok iki kesme (`tcpdpi.h:309-317`); ad yoksa bayt 2 (`TCPDPI_FALLBACK_CUT`) |
| `--autottl` / `--fake-ttl` | 0/1, 1..255 | Yalnız tuzaklı modda anlamlı. `autottl` SYN-ACK'ı süzgece ekler (`policy.c:126`) |
| `--seqovl` | 0..1000 | **Yalnız IPv4 ve yalnız tuzakla** (`desync.c:152`); IPv6'da yok sayılır (`desync.c:181-218`) |
| `--tlsrec` | 0/1 | IPv4, 443, ad segmentteyse. Bölme ayarları yok sayılır; tuzak isteğe bağlı (`desync.c:115-133`); süzgece her IPv4 443 bölümü girer (`policy.c:84`, `:116`) |
| `--decoy-name` | ad | Tuzak başka (izinli) bir ad taşır (`engine_args.c:93`, `desync.c:25-40`) |
| `--drop-rst` | 0/1 | Bütün presetlerde 1; tamamen eklemeli, değiştirmeye değmez |
| `--udp-fake`, `--no-quic-block` | | TLS engeliyle ilgisiz |
| `{DNS}` | var/yok | Hibrit DNS. Adaylar hep `{DNS}` ile |

Presetlerin kapladığı noktalar (`presets.h:22-52`), kanonik hâlde:

| # | desync | kesme | TTL | diğer |
|---|---|---|---|---|
| 0 | none | disorder, bayt 2 | — | |
| 1 | fake | disorder, bayt 2 | sabit 5 | |
| 2 | fakeddisorder | bayt 2 | ölçülen (yedek 5) | |
| 3 | fake | sıralı, bayt 2 | sabit 5 | |
| 4 | fake | (tlsrec) | ölçülen (yedek 4) | tlsrec |
| 5 | fake | sıralı, ad içi | ölçülen (yedek 4) | |
| 6 | fakeddisorder | ad içi | ölçülen (yedek 4) | |
| 7-9 | 0, 1, 4'ün DNS yönlendirmesiz hâli | | | |

Ölçülüp başarısız ya da zayıf bulunanlar (CLAUDE.md "Presets", `presets.h:23-31`):
- bayt 1'den kesme hiç çalışmadı, **dışlandı**;
- ad içinden kesme güvenilmez (roblox 1/5), **sona yakın**;
- ölçülen TTL'li tuzak + gerçek veri ~300 ms ekliyor, **sona yakın**.

### 4.2 Aday listesi (gözden geçirilmiş, sıralı, ölçülmemiş)

Sıralama ilkesi:
1. tuzaksız ve dar süzgeçli olanlar önce (en ucuz, en az olağan dışı trafik);
2. sonra sabit TTL'li tuzaklar;
3. sonra tlsrec (bütün IPv4 443 trafiğini yönlendirir);
4. sonra ölçülen TTL ve ad içi kesme (TT'de zayıf bulundu);
5. en sonda yalnız-DNS (plan 2.5 madde 5: "sıradan bir aday").

Hepsine `--drop-rst 1 {DNS}` eklenir. Kimlikler kalıcıdır: kaldırılan bir kimlik bir daha kullanılmaz.

| Sıra | Kimlik | Argümanlar | Hipotez (neden listede) |
|---|---|---|---|
| 1 | c01 | `--desync none --split on --split-pos 2` | Preset 0'ın sıralı hâli. Sırasız bölümleri düşüren ya da bekleten bir ara cihaz preset 0'ı bozar; sıralı kesme yine 2 baytlık bir ilk parça verir |
| 2 | c02 | `--desync none --split disorder --split-pos 5` | İlk parça tam olarak 5 baytlık kayıt başlığı, ikinci parça başlıksız gövde. Bayt 2'nin işe yaradığı varsayım ("çok kısa parça + başlıksız parça") başka bir eşikle denenir |
| 3 | c03 | `--desync none --split disorder` | Ad içinden ters kesme, tuzaksız (preset 6'nın tuzaksız hâli). Üç parça; yalnız iki bölümü birleştiren bir DPI'a karşı |
| 4 | c04 | `--desync none --tlsrec 1` | Yalnız TLS kaydı bölme, tuzaksız. TCP akışını birleştirip yalnız ilk kaydı okuyan DPI'a karşı; TTL'e bağlı değil |
| 5 | c05 | `--desync fake --split off --autottl 0 --fake-ttl 5` | Yalnız tuzak, asıl ClientHello bölünmeden. Akış başına yalnız ilk ClientHello'yu okuyan DPI'a karşı. Okumayı sürdüren bir DPI'da hızla başarısız olur |
| 6 | c06 | `--desync fake --split disorder --split-pos 2 --autottl 0 --fake-ttl 5 --decoy-name <izinli ad>` | Preset 1, ama tuzak izinli bir ad taşır. Akışı ilk gördüğü ada göre beyaz listeye alan DPI'a karşı. Ad bölüm 9 S6'da |
| 7 | c07 | `--desync fake --split disorder --split-pos 2 --autottl 0 --fake-ttl 5 --seqovl 2` | IPv4'te gerçek bölüm 2 baytlık örtüşmeyle başlar (DPI akışın başını `00 00` görür); IPv6'da preset 1'e düşer |
| 8 | c08 | `--desync fakedsplit --split-pos 2 --autottl 0 --fake-ttl 5` | Sıralı, sahte parça sınırda. Presetlerde yalnız ters hâli var |
| 9 | c09 | `--desync fakeddisorder --split-pos 2 --autottl 0 --fake-ttl 5` | Preset 2'nin sabit TTL'li hâli. SYN-ACK'tan ölçülen uzaklık yanıltıcıysa (anycast CDN) sabit TTL doğru olabilir |
| 10 | c10 | `--desync fake --split disorder --split-pos 2 --autottl 0 --fake-ttl 3` | Preset 1, TTL 3. Sağlayıcı içi CDN düğümü 4-5 atlamadaysa TTL 5'li tuzak sunucuya ulaşıp bağlantıyı bozar |
| 11 | c11 | `--desync fake --split disorder --split-pos 2 --autottl 0 --fake-ttl 8` | Preset 1, TTL 8. Engelleyici daha uzaksa (uzun mobil yol, CGNAT) TTL 5'li tuzak ona ulaşmaz |
| 12 | c12 | `--desync fake --tlsrec 1 --autottl 0 --fake-ttl 5` | Preset 4'ün sabit TTL'li hâli |
| 13 | c13 | `--desync fake --split disorder --split-pos 2 --autottl 1 --fake-ttl 5` | Preset 1'in ölçülen TTL'li hâli. TT'de ~300 ms ekleyen aile, bu yüzden geç sırada |
| 14 | c14 | `--desync fake --split on --autottl 0 --fake-ttl 5` | Preset 5'in sabit TTL'li hâli (ad içi kesme, TT'de zayıf) |
| 15 | c15 | `--desync fakeddisorder --autottl 0 --fake-ttl 5` | Preset 6'nın sabit TTL'li hâli (ad içi, TT'de zayıf) |
| 16 | c16 | `--desync none --split off` | Yalnız DNS. Preset 0'dan kesin olarak daha azını yapıyor; ancak kesmenin kendisi bir şeyi bozuyorsa işe yarar. Bu yüzden en sonda |

Bilerek dışarıda bırakılanlar:
- **Bayt 1 kesmesi:** ölçülüp başarısız bulundu.
- **Bayt 3/4 kesmeleri:** bayt 2'den ayrı bir hipotez taşımıyor. Bu bir koordinat araması olurdu.
- **tlsrec + disorder:** `desync.c:115-133` bölme ayarını yok sayıyor, c04 ile davranışça aynı. G1 bunu yakalamalı.
- **`--drop-rst 0`:** kazancı yok.
- **DNS yönlendirmesiz kopyalar:** kapı "ad tabanlı engel" istiyor ve presetlerde zaten 3 tane var.

16 aday, planın 15-25 aralığında. **Liste ölçülmedi.** Gerekçeler hipotezdir; hiçbir aday için başka bir
sağlayıcıda çalıştığına dair kanıt yok.

### 4.3 G1: kimlik ve geçerlilik aracı

Yeni dosyalar: `src/app/methods.h` (tablo: kimlik, argüman metni, kısa Türkçe ad; ayrıca `RETIRED_IDS[]`) ve
`tests/methods_test.c` (`presets_test.c` düzeninde; build-tests.sh'e bir satır). CI'da yönetici izni ve sürücü gerekmez.

G1 şunları kanıtlar; herhangi biri tutmazsa CI kırılır:
1. **Kimlik biçimi:** her kimlik `c[0-9][0-9]`, tabloda tek; `RETIRED_IDS` içindekilerle çakışmıyor.
2. **Ayrışma:** `{DNS}` her temiz çözücüyle, hibrit açık/kapalı, ödeme koruması açık/kapalı yerleştirilir.
   `engine_args_parse` 0 döner, `policy_build_filter` sığar (`presets_test.c`'nin yaptığı gibi).
3. **Davranış kimliği:** her aday ve preset 0-6 için sabit bir derlem `decide_packet_ck`'den geçirilir. Derlem:
   - IPv4 ve IPv6 ClientHello'lar: ad segmentte, ad segmentte değil, 1 baytlık ad, 1800 baytlık büyük segment;
   - bir HTTP isteği;
   - sabit saat, sabit IP kimliği.

   Çıktılardan (paket sayısı, uzunluklar, baytlar, sahte bayrakları) ve süzgeç metninden 64 bitlik bir
   **davranış özeti** hesaplanır. Bu özet her (preset ∪ aday) çifti için farklı olmalı. Argümanları farklı ama
   davranışı aynı iki aday (örneğin tlsrec + `--split disorder` ile c04) böylece yakalanır.
4. **Kararlılık:** her adayın beklenen davranış özeti testin tablosunda sabittir. Motor kodundaki bir değişiklik bir
   adayın çıktısını değiştirirse test kırılır ve bir gözden geçiren karar verir:
   - aday kimliğini korur (değişiklik amaçlıysa ve aynı hipotezi taşıyorsa);
   - ya da kimlik emekliye ayrılır, aday yeni bir kimlik alır. Saklanmış kayıtlar eski kimliğe bağlı.
5. **WinDivert derleyicisi:** smoke işinde (`.github/scripts/smoke.ps1`) her aday için
   `TurkishDPI.exe --engine <args> --check-args` çalışır ve 0 döner. Bu gerçek DLL'in süzgeç derleyicisidir.
   (Bu belgenin yazarı `.github/`'a dokunmuyor; dosyayı paket değiştirir.)
6. **Yasak kelimeler:** argüman metinleri ve adlar GoodbyeDPI seçenek adlarını içermez. Test, bilinen bir yasak
   listesine karşı arar (liste test dosyasında, yorumsuz).

### 4.4 Kapı (üç koşul + işletim koşulları)

Arama, `scan_walk`'ın kazanansız yolunda (`app.c:2594-2643`) ve yedek preset başlatılmadan **önce**, aşağıdakilerin
hepsi tutarsa çalışır:

1. **Bütün presetler başarısız:**
   - döngü `PRESET_COUNT` presetin hepsini denedi ve hiçbiri sayılan bütün hedefleri açmadı (`winner < 0`);
   - en az bir deneme kayda geçti (bağlantı vardı: `trial_link_ok` 1 döndü ya da bir deneme bir şey açtı);
   - motoru başlayamayan presetler sayılmaz.

   Yeni pure işlev `ctl_search_gate(...)` (`ctlrules.c`) bu sayımları alır.
2. **Teşhis "uzaktaki ad tabanlı engel":**
   - en iyi kısmi presetin (yoksa preset 0'ın) motoru çalışırken bir yoklama turu yapılır, başarısız maske
     (`ctl_fail_mask`) alınır;
   - `method_diag` çağrılır (`app.c:2225-2312`); sonuç **1** olmalı (`ctl_diag_name_based`);
   - hibrit açıkken engel sayfaları bilinmiyorsa sonuç -1 olur ve arama yapılmaz;
   - "uzak": `engine_reset_distance` bir engelleyici uzaklığı biliyorsa `blocker_hops >= 2` olmalı. Bilinmiyorsa
     koşul engel sayılmaz. Bu, plan 2.4 madde 4'ün "yakınlık yalnız raporlanır" kuralından bir sapma, ama **tutucu
     yönde**: yakın bir engelleyici aramayı yalnız durdurur, hiçbir şeyi açmaz (bölüm 9, S7).
3. **Kurum ağı değil:**
   - `netgate_managed(&g_gate) == 0`, `g_gate.phase != NG_PENDING`;
   - `g_gate_allowed` hem `NK_ALLOW_SEARCH` hem `NK_ALLOW_LEARN` içeriyor;
   - ağın notu `NET_CAPTIVE`/`NET_CLOCK` değil.

İşletim koşulları:
- `reach_required() > 0` ve başarısız hedeflerin hepsi sayılıyor (`reach_counts`). Yani bir hedefin "Doğrulanamıyor"
  durumu aramayı tetiklemez.
- Otomatik kip, duraklatma yok, `--selftest` değil, çakışma beklemesi yok.
- **Hız sınırı:** bu ağda son arama (`xs=`) 24 saatten eski. Kullanıcının "Yeniden tara"sı (`WHY_USER_RESCAN`) için
  1 saatten eski.

### 4.5 Arama yordamı

- **Durum metni:** `ST_SCANNING`, "Yeni yöntem aranıyor (k/16)". Ayrıntılar'da adayın kısa adı.
- **Başlangıç:** `xs=` damgası yazılır (yarıda kesilen arama da 24 saati başlatır; döngüye girmez).
  `EV type=msearch act=start n=16 why=<neden>`.
- **Her aday için:**
  - yuvaya (bölüm 4.6) adayın argümanları konur, `ENGINE_TRY(METHOD_FOUND)`, `targets_score`;
  - başarısız bir aday ~5-6 sn tutar: motor başlatma + 5000 ms yoklama süresi (`app.c:790`);
  - hiçbir şey açılmadıysa `trial_link_ok` sorulur; bağlantı yoksa arama biter, hiçbir şey kaydedilmez;
  - `EV type=mtrial c=<kimlik> sc=<açılan>/<sayılan> avg=<ms> ctl=<0|1>`;
  - başarısız adaylar ağa **kaydedilmez** (16 anahtar yazmamak için).
- **Kazanan iki kez doğrulanır:**
  - bir aday sayılan bütün hedefleri açarsa motor durdurulur;
  - 20 sn beklenir (`WATCHDOG_RECHECK_MS` gibi kesilebilir);
  - yeni bir motor süreci aynı argümanlarla başlatılır ve ikinci bir tam tur yapılır; `control_ok()` da geçmeli;
  - ikisi de tamsa **bulundu**, ikincisi tutmazsa liste kaldığı yerden sürer.
- **Bütçe:** başlangıçtan itibaren 150 sn. 16 × ~6,5 sn ≈ 104 sn, artı doğrulama ≈ 30 sn. Aşılırsa arama biter.
- **Kesme:** her aday arasında ve her bekleme içinde `cmd_pending()`, `probe_cancelled()`, `network_change_pending()`,
  `g_quitting`. Kesilirse `scan_interrupted("method search", -1)` yolu kullanılır; hiçbir şey kaydedilmez.
- **Nöbetçi:** arama tarama içinde çalışır (`g_in_scan`), nöbetçi o sırada çalışmaz.
- **Duraklatma:** bir komuttur, aramayı keser.
- **Pasif sinyal:** `passive_decide` taramada `PS_SKIP` döner.
- **Sonuç:**
  - bulunduysa `announce(METHOD_FOUND, s)` ve `EV type=msearch act=found c=<kimlik> v=2 ms=<toplam>`;
  - bulunamadıysa `EV type=msearch act=none tried=<k> ms=<toplam>` ve bugünkü yedek yol (`app.c:2621-2643`).

### 4.6 Ne saklanır, nasıl sıralanır, ne zaman emekliye ayrılır

- **Tek yuva:** her ağın en çok **bir** bulunmuş yöntemi var. Yöntem indeks uzayı `METHOD_COUNT = PRESET_COUNT + 1`;
  son indeks `METHOD_FOUND`.
  - Argümanları o ağın `xm=` kimliğinden gelir (`build_args`, `engine_proc.c:51-72`, yuva için `methods.h`'ten okur).
  - Kimlik bilinmiyorsa (daha yeni bir sürümün kimliği ya da emekli bir kimlik) yuva boştur ve ilgili anahtarlar
    yüklemede silinir.
- **Ini anahtarları** (`[net_<id>]`; mevcut `Name, u, Dns, w, bt, b0..b7, e<N>, ur, du, dd, dm, dt, mo` ile
  çakışmıyor; `smart.c:49`, `m1.c`, `app.c` içinde arandı):
  - `xm=c07`: bulunmuş yöntemin kimliği;
  - `xe=`: onun öğrenme kaydı, `e<N>` ile aynı biçimde (`learn.h:10-24`). Bulunduğunda iki başarıyla başlar:
    `learn_update` × 2. Wilson 2/2 ≈ 0,67;
  - `xs=`: son aramanın zamanı (1601'den saniye, `bt=` gibi).
- **Neden `e10` değil:** presetler indeksle anahtarlanıyor (`smart.c:54`). İleride 11. bir preset eklenirse `e10`
  çakışır.
- **Sıralama:** `smart_order` `n = METHOD_COUNT` ile çağrılır; yuva doluysa `learn_order`'a girer:
  - Wilson ve sınıf kuralları presetlerle aynı;
  - yuva boşsa kaydı "hiç denenmedi" sayılır ve sıranın sonuna konur. Aramanın dışında hiçbir zaman denenmez;
  - böylece bulunmuş yöntem, presetlerin `FAILED` olduğu bu ağda başa geçer. Hızlı başlangıç `learn_best` ile onu
    kullanır.
- **Emeklilik:**
  - `learn_class` `FAILED` olursa preset gibi sona düşer;
  - "sağlayıcı yöntem değiştirdi" kuralı (`method_check`) ona da uygulanır;
  - kayıt yaşlanıp `NONE` sınıfına düşerse (kanıt kalmadıysa) `xm/xe` silinir ve yuva boşalır;
  - yeni bir arama başka bir aday bulursa yuva değişir, eski kayıt silinir.
- **Elle kip:** `Preset=` en çok `PRESET_COUNT - 1` olabilir; menü bulunmuş yöntemi göstermez, Ayrıntılar gösterir.
  `--start-paused-for` ve güncelleme devri yuvayı taşımaz (preset indeksi taşıyorlar), çünkü ağ bilgisi ini'den
  yeniden okunuyor **[varsayım: `handover.c` yalnız indeks taşıyor; okunmadı]**.
- **`PRESET_COUNT` kullanımı:** `app.c`, `smart.c` ve arayüz dosyalarında 51 yer var. Her biri "yöntem mi, menü
  presetleri mi" diye tek tek sınıflanmalı. Bu M-SEARCH paketinin en riskli işi.

---

## 5. Gizlilik ve tehdit modeli

### 5.1 Gizlilik

| Veri | Nerede | Diske / günlüğe |
|---|---|---|
| Sitelerim adları | Zaten ini'de (`Sites=`, `config.c`). Yeni: motor belleğinde, stdin borusundan | Yeni bir yere yazılmaz. Komut satırında yok, günlükte yok |
| Hangi sitenin ne zaman başarısız olduğu | Motorun `Site signal` satırı, uygulamanın belleğinde bir bit | Günlüğe girmez. EV satırında `idx` yok |
| Pasif kontrolün zamanı | Günlükte bir `EV type=passive` satırı ve tur satırları | **Kalan risk:** sırasız bir yoklama turunun zamanı, kullanıcının o sırada Sitelerim'den birini açmaya çalıştığını ele verir (hangisi olduğunu değil). Bölüm 9, S2 |
| Gözlem motorunun gördüğü adlar | Yalnız Sitelerim eşleşmeleri; diğer adlar `proto_inspect`'ten sonra hiçbir yerde tutulmaz | Hiçbir yere |
| Yöntem araması | `xm`, `xe`, `xs` ve EV satırları; site adı yok | Ağ bölümünde, mevcut kayıtlar gibi |
| Ön bilgi gölgesi | EV satırında yöntem numaraları | Ağ kimliği yok |

Telemetri yok. Hiçbir paket dışarı veri göndermiyor. Yöntem araması yalnız bugünkü yoklamaların aynısını yapar
(yerleşik hedefler, kontrol siteleri).

### 5.2 Tehdit modeli (CLAUDE.md "Elevated code must not trust user-writable paths")

- **stdin satır ayrıştırıcısı:** yükseltilmiş motora yeni bir girdi. Kaynağı yalnız borunun yazma ucunu tutan
  uygulama. A-PASSIVE ile boruya açık DACL verilir (bölüm 2.4).
  - Yazabilen biri olsa bile yalnız izleme listesini değiştirebilir: paket değiştiremez, dosya açamaz.
  - En kötü sonuç 10 dk'da bir fazladan yoklama turudur.
  - Ayrıştırıcı saf, sınırlı (1100 bayt), fuzz hedefi (`tests/fuzz/`).
- **Gözlem motoru:** `SNIFF | RECV_ONLY`. Paket gönderemez [belge]. Aynı DLL/sürücü sabitleme kuralları geçerli
  (`windivert_dyn.c`); yeni bir yükleme yolu yok.
- **Ayrı süreç:** gözlem motoru da iş nesnesinde, uygulama ölünce ölür. Ek ayrıcalık yok.
- **Yöntem adayları:** derleme anında sabit tablo; ini'den argüman metni **okunmaz**, yalnız kimlik (`xm=`) okunur ve
  tabloda aranır. Bu, `startplan_args`'ın "bizim yazmadığımız argüman listelerini reddet" kuralıyla
  (`5551c81`) uyumlu. İni yazılabilir olsa bile (yazılamıyor; yalnız yöneticiler) yalnız tablodaki 16 adaydan biri
  seçilebilir.
- **Kurum ağı:** üç paket de kurum ağında hiçbir şey yapmaz. Gözlem motoru başlamaz, pasif kontrol yapılmaz, arama
  yapılmaz, oy sayılmaz.
- **Olağan dışı trafik:** yöntem araması 16 farklı tekniği art arda denemek demek. Plan 2.4 madde 3'ün gerekçesi
  (kişiye bağlı kayıt tutulan ağda olağan dışı trafik) burada geçerli. Kapının üçüncü koşulu ve "uzak engelleyici"
  koşulu bunun için var.

---

## 6. Ayak izi

| Paket | Boşta CPU | Bellek | Ağ | Ölçülecek |
|---|---|---|---|---|
| Pasif, etkin kip | ClientHello başına ≤8 ad karşılaştırması + 32 girişlik tablo; yeni yönlendirilen paket 0 | ~2 KB | Tetik başına bir yoklama turu, en çok 10 dk'da bir | Yanlış tetik oranı **[ÖLÇ]** |
| Pasif, gözlem kipi | Yalnız bekleme kipinde ve Sitelerim doluyken. TCP bağlantısı başına ~1 kopyalanmış paket (ClientHello) + sahte görünen RST'ler | Bir süreç daha (bugünkü motor 3 MB / 2 MB özel, CLAUDE.md) | Yok | Kopyalama + okuma maliyeti, ağır gezintide **[ÖLÇ]** |
| Ön bilgi gölgesi | Yeni ağdaki ilk taramada bir döngü | Yok | Yok | — |
| Yöntem listesi | Aramadışı sıfır | `methods.h` ~2 KB salt okunur | Arama başına ≤150 sn, ağ başına günde en çok bir | Adayların tek tek maliyeti **[ÖLÇ]** |

**Salt dinlenen paketin maliyeti [belge + ÖLÇ]:**
- Sürücü paketi kopyalar ve tutamağın kuyruğuna koyar. Asıl paket beklemez. Gecikme eklenmez; paket başına bekleyen
  bir bağlam geçişi yok.
- Ama kullanıcı kipindeki okuyucu her paketi (ya da `WinDivertRecvEx` ile bir grubu) almak için yine bir çekirdek
  geçişi yapar. Bu, CPU maliyetidir, gecikme değil.
- Okuyucu yetişemezse kuyruk sınırları (varsayılan 4096 paket / 2 sn / 4 MB, `windivert.h:317-325`) aşılır ve
  yalnız kopyalar düşer. Ağ etkilenmez.
- Bu söylenenler WinDivert 2.2 belgesine dayanıyor. Bu makinede ölçülmedi.

---

## 7. Testler: birim testi ile gerçek hat

| Ne | Birim testi (CI, yönetici izni yok) | Yalnız gerçek hatta |
|---|---|---|
| Ad eşleşmesi, tablo, yeniden gönderim sayımı, RST, süre dolması, rapor kuralı, satır ayrıştırma | `tests/sitewatch_test.c` (Linux ASan/UBSan dahil) + fuzz hedefi `sitewatch_parse_line` | — |
| decide kancaları: yeniden gönderilen ClientHello sayılıyor (IPv4, IPv6, tlsrec `resend4` yolu); ödeme korumalı akış sayılmıyor; **1500 bayta kadar paketlerde çıktı bayt bayt aynı** | `tests/decide_test.c`, `desync_test.c`, `pieces_test.c` | — |
| Gözlem süzgeci: yalnız ClientHello + sahte görünen RST; `--observe` başka seçenekle reddediliyor | `tests/policy_test.c`, `presets_test.c` (filtercase) | `--engine --observe --check-args` (DLL derleyicisi, yönetici izni yok) |
| Pasif tetik kapısı ve hız sınırı | `tests/passive_test.c` | — |
| Pasif kontrolün kayıt yazmaması | Akış `app.c`'de: günlük senaryosu + inceleme (`ctl.c` henüz yok, plan C1) | Bir gün normal gezinti: `EV type=passive` sayısı, `e<N>` kayıtlarının değişmemesi |
| Tespit süresi | — | Bekleme kipi ve etkin kip: Sitelerim'deki engelli bir site tarayıcıda açılır, satıra kadar geçen süre **[ÖLÇ]** |
| Oy işlevi | `tests/learn_test.c` | — |
| G1 | `tests/methods_test.c` + smoke `--check-args` | — |
| Kapı (`ctl_search_gate`) | `tests/ctlrules_test.c` | Kapının TT'de hiç açılmadığı (beklenen) |
| Arama yordamı | Günlük senaryosu; sahte dünya testi C1'i bekliyor | Ek A.2 |

---

## 8. Paketler ve sıra

Dosyaların ayrık kalması için (`app.c` en çok çekişilen dosya):

| Sıra | Paket | Model | Dosyalar | Bağımlılık |
|---|---|---|---|---|
| 1a | **E-PASSIVE** (motor) | Opus | yeni `src/engine/sitewatch.c/.h`; `decide.c/.h` (kanca, `decide_result`'a `site_idx/site_why`); `engine.c` (stdin satırı, not satırı, `--observe` açılışı); `engine_args.c` (`--observe`); `policy.c/.h` (gözlem süzgeci); testler; build-tests.sh; fuzz | Yok |
| 1b | **M-LIST** (tablo + G1) | Opus (tablo) + Sonnet (test) | yeni `src/app/methods.h`, `tests/methods_test.c`, build-tests.sh satırı, `smoke.ps1` | Yok. Motor dosyalarına dokunmaz; 1a ile paralel |
| 2 | **A-PASSIVE** (uygulama) | Opus | yeni `src/app/passive.c/.h`, `tests/passive_test.c`; `engine_proc.c` (stdin satırı yazma, `Site signal` ayrıştırma, boru DACL'leri, `engine_start_observe`); `app.c` (olay, `passive_check`, bekleme kipi); `app.h` (`WHY_PASSIVE`, EV biçimi); `uihome.c` (bir metin) | 1a |
| 3 | **PRIOR-SHADOW** | Sonnet | `learn.c/.h` (`learn_vote`), `smart.c` (oy sayımı), `app.c` (bir EV satırı), `tests/learn_test.c` | 2'den sonra (`app.c`) |
| 4 | **M-SEARCH** | Opus | `app.c` (kapı, arama, yuva), `smart.c` (`xm/xe/xs`, `METHOD_COUNT`), `engine_proc.c` (`build_args` yuvası), `ctlrules.c/.h` (`ctl_search_gate`), arayüz metinleri, testler | 1b, 2, 3; ayrıca bölüm 10'daki kanıt koşulu |
| — | Ölçüm | Sahip (UAC) | Ek A | 1a+2 için A.1; 1b için A.2 |

Her paket ayrı dalda, ayrı bir Opus ajanınca bağımsız incelenir. E-PASSIVE motor yolunu değiştirdiği için yayından
önce Türk Telekom hattında `--selftest` yeniden yapılmalı (plan bölüm 7, "motor düzeltmeleri").

---

## 9. Sahibine açık sorular (varsayılan uygulanıyor, beklenmiyor)

| # | Soru | Varsayılan |
|---|---|---|
| S1 | Pasif sinyal Ayarlar'da kapatılabilsin mi? | Hayır, ayrı anahtar yok. Sitelerim boşsa hiçbir şey çalışmıyor; siteyi silmek kapatmak demek |
| S2 | Pasif kontrol günlükte `EV type=passive` olarak görünsün mü (zaman bilgisi, bölüm 5.1)? | Evet, sitesiz. Özelliğin değerlendirilmesi buna bağlı. Alternatif: günde bir toplu sayı satırı |
| S3 | Bekleme kipinde gözlem motoru (ikinci süreç, sürücü yüklü kalır) | Açık, yalnız Sitelerim doluyken |
| S4 | Ön bilgi gölgesi tanı raporuna girsin mi? | Hayır, yalnız kendi günlüğün |
| S5 | Yöntem araması için kullanıcıya önceden sorulsun mu ("Yeni yöntem arayayım mı? ~2 dk")? | Hayır; kapı zaten yalnız hiçbir yöntem çalışmadığında açılıyor. Durum metni ne olduğunu söylüyor |
| S6 | c06'nın tuzak adı | Kontrol sitelerinden biri (`www.microsoft.com`). Tuzak düşük TTL'le sunucuya ulaşmaz, yalnız ağın cihazı görür |
| S7 | "Uzak engelleyici" koşulu (yakın engelleyicide arama yok) | Açık. Plan 2.4 madde 4'e göre tutucu yönde bir sapma |
| S8 | M-SEARCH kanıt gelmeden de yapılsın mı? | Hayır (bölüm 10) |

---

## 10. Hangi durumda yapmaya değmez

- **Pasif sinyal:**
  - Ek A.1'de normal gezintide saatte birden fazla gereksiz kontrol çıkarsa ve eşik (3 kopya, 20 sn) bunu
    düzeltmezse;
  - ya da gerçek bir arıza sırasında sinyal hiç gelmiyorsa: bağlantılar yeniden gönderim yerine sahte görünmeyen RST
    ile ölüyordur ve etkin kip kördür;
  - ya da raporlar kullanıcıların çoğunun Sitelerim'i boş bıraktığını gösterirse. Gözlem kipi ayrıca bekleme kipi
    nadirse değersiz: TT'de hiç olmuyor, çünkü engel var.
- **Sağlayıcı ön bilgisi:**
  - gölge ölçüm, yeni ağların ilk taramalarında oyun en az %30 oranında kazandırdığını (ilk denemeyi değiştirip
    başarılı bir kazanana götürdüğünü) **ve** hiçbir zaman ikiden fazla deneme kaybettirmediğini gösterene kadar;
  - mekanizma yapılmaz. Önek tablosu, en az iki sağlayıcıdan rapor olmadan yapılmaz.
- **Yöntem listesi (M-SEARCH):**
  - en az bir gerçek tanı raporu ya da `EV` satırı "bütün presetler başarısız + ad tabanlı engel + kurum ağı değil"
    durumunu göstermeden yapılmaz;
  - Ek A.2'de adayların çoğu kontrol sitelerini bozuyorsa (zarar ölçütü) liste kısaltılır. 8'in altına inerse arama
    yapmaya değmez; elle eklenen bir preset daha ucuzdur.
  - M-LIST (tablo + G1) ucuz ve ayrık olduğu için kanıtsız da yapılabilir. Tek başına kullanıcıya hiçbir şey
    kazandırmaz.

---

## Ek A - Ölçüm protokolleri (sonra, yönetici izniyle, sahip yapar)

### A.1 Pasif sinyal

1. **Yanlış tetik:** iki gün normal kullanım, Sitelerim'de 3 site (biri engelli, ikisi engelsiz). Günlükten:
   `EV type=passive` sayısı, `res=` dağılımı, `e<N>` kayıtlarının pasif kontrollerle değişmediği.
   - **Geçme:** saatte ortalama ≤ 0,5 kontrol; `res=rescan` yalnız gerçek arızada.
2. **Eşik:** etkin kipte, preset 0 ile ve bilerek çalışmayan bir yöntemle (örneğin el kipinde preset 7, hibrit DNS
   kapalıyken DNS engelli bir site), Sitelerim sitesi tarayıcıda 10 kez açılır.
   - Motor notlarından (geçici bir ölçüm yapısında `Site signal` günlüğe yazılır) kopya sayısı dağılımı alınır.
   - **Geçme:** çalışan yöntemde 0 tetik; çalışmayanda ≥ 9/10 tetik.
   - Ayrıca ölçülen TTL'li bir yöntemle (preset 2) kopya sayısı: tam olarak 2 mi?
3. **Tespit süresi, bekleme kipi:** gözlem motoru çalışırken engelli bir Sitelerim sitesi açılır. Tarayıcıdaki ilk
   denemeden `EV type=passive act=check`'e kadar geçen süre ölçülür.
   - **Hedef:** ≤ 30 sn (plan bölüm 3), 10 denemenin 9'unda.
4. **Gözlem kipi maliyeti:** ağır gezinti (10 sekme), 10 dk. Gözlem motorunun CPU zamanı ve çalışma kümesi; `--selftest`
   gecikmesi gözlem motoru açıkken ve kapalıyken.
   - **Geçme:** gecikme farkı ölçüm gürültüsü içinde (0-6 ms, plan bölüm 3).

### A.2 Yöntem adayları

Türk Telekom hattında yalnız **zarar** ve **maliyet** ölçülebilir. Engelli siteler preset 0 ile zaten açılıyor; bir
adayın başka bir sağlayıcıda işe yarayıp yaramadığı bu hatta ölçülemez.

1. **Kurulum:** uygulama kapalı. Her aday için motor tek başına, uygulamanın kuracağı argümanlarla (hibrit DNS + o
   ağın engel sayfaları) başlatılır, v2.0.2 ölçümündeki gibi. Betik: `tools/method_measure.ps1` (M-LIST paketi yazar;
   yönetici izniyle sahip çalıştırır).
2. **Her aday, 5 tur:**
   - `tests/hosts_test.c` ile engelli siteler (`discord.com`, `www.roblox.com`, `www.wattpad.com`, `www.wikipedia.org`)
     ve kontrol siteleri (`www.google.com`, `www.microsoft.com`) için TCP+TLS süresi ve açıldı/açılmadı;
   - motorun `STATS` satırı (`dropped`, `https`) ve "Reset distance" notları;
   - referans: aynı oturumda preset 0, aynı 5 tur.
3. **Geçme (listede kalmak için):**
   - kontrol siteleri 10/10;
   - kontrol sitelerinde ortanca süre ≤ preset 0 + 50 ms;
   - tuzağın sunucuya ulaştığını gösteren TLS uyarısı yok.

   Engelli sitelerin sonucu bilgi amaçlıdır, geçme ölçütü değildir. TT'de 0/20 açan bir aday listeden çıkmaz ama
   gerekçesi yeniden okunur.
4. **IPv6 hat varsa:** c07 ve tlsrec adayları için IPv6 bağlantılarının bozulmadığı (bu teknikler IPv6'da yok sayılır).
5. **Kayıt:** sonuçlar `methods.h`'teki her adayın yorumuna tarih ve sayılarla yazılır ("ölçülmedi" etiketi kalkar).
6. **Başka sağlayıcılar:** tanı raporu, bir arama yapıldıysa `msearch` sonucunu (bulunan kimlik ya da "bulunamadı")
   taşımalı. M-SEARCH paketi report.c'ye iki alan ekler, ağ kimliği ve site adı olmadan. Gerçek kanıt buradan gelir.

---

## Ek B - Doğrulayamadığım varsayımlar

1. `WINDIVERT_FLAG_SNIFF`: asıl paket beklemeden geçer, gecikme yok. `RECV_ONLY`: tutamak gönderemez. Kuyruk dolarsa
   yalnız kopya düşer. (WinDivert 2.2 belgesi; başlıkta yalnız tanımlar var, `windivert.h:191-198`.)
2. Salt dinlenen paketin CPU maliyeti, yönlendirilen paketinkinden küçük. Ölçülmedi.
3. Windows, onaylanmayan bir ClientHello'yu 20 sn içinde en az iki kez daha gönderir (RTO ~300 ms, katlanarak). Engel
   bağlantıyı karadeliğe atıyorsa sinyal gelir; sahte görünmeyen bir RST ile kesiyorsa gelmez.
4. Ölçülen TTL'li tuzakta tek bir yeniden gönderim oluyor (CLAUDE.md'deki "300 ms" notundan çıkarım).
5. Bir sürecin komut satırı, yükseltilmemiş başka bir süreçten okunabilir (`PROCESS_QUERY_LIMITED_INFORMATION` ile).
6. Yükseltilmiş belirtecin varsayılan DACL'i, `CreatePipe(NULL)` borusunu aynı kullanıcının yükseltilmemiş süreçlerine
   kapatır. Doğrulanmadı; bu yüzden açık DACL öneriliyor.
7. 195.175.254.2'yi bütün Türk sağlayıcıları kullanır (`dns.c:76-80` yorumu). Yalnız TT'de görüldü.
8. Ev yönlendiricileri DNS soneki olarak sağlayıcıyı söyleyen bir şey vermez; bağdaştırıcının DNS sunucusu çoğu
   evde yönlendiricidir.
9. Mobil/CGNAT hatlarında TTL sınırlı ICMP'ye yanıt gelmez.
10. `handover.c` ve `--start-paused-for` yöntem yuvasını taşımaz, yalnız preset indeksi taşır (okumadım).
11. Adayların hipotezleri (bölüm 4.2) başka sağlayıcıların DPI davranışı hakkında tahmindir. Hiçbiri ölçülmedi.
12. `decide.c` IPv6'da uzantı başlıklı paketleri ayrıştırmıyor (`decide.c:53`). Bunların trafikteki payı bilinmiyor.
13. Etkin kipte bir yöntem başarısız olduğunda TT'nin DPI'ı yalnız RST mi enjekte ediyor (motor düşürür, bağlantı
    yaşayabilir), yoksa sonraki paketleri de mi düşürüyor? Bilinmiyor. Pasif sinyalin hangi durumda geleceği buna
    bağlı.
