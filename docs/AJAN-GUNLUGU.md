# Ajan günlüğü

Bu dosya, projede çalışan yapay zekâ ajanlarının (Claude Code, Antigravity ve
başkaları) **ortak defteridir**. Her ajan oturuma başlarken buradaki *Durum*
bölümünü ve son kayıtları okur; oturumu bitirirken en üste bir kayıt ekler.
Kurallar: [AGENTS.md](../AGENTS.md).

Yazım kuralı: Türkçe, kısa, yalnızca gerçekleşen şeyler. Denenmeyen şey
"denenmedi" diye yazılır. Kullanıcı adı, e-posta ve bilgisayardaki tam klasör
yolu yazılmaz.

## Durum

*Bu bölüm bir özet değil, **şu anki gerçek durumdur**: durumu değiştiren ajan
burayı da düzeltir (eskisinin üzerine yazar).*

- **Son güncelleme:** 17 Aralık 2026, Claude Code (Fable 5.2)
- **Çalışma dalı:** `dev/v31` (3.1.0 hattı). Yeni işler bu dala yapılır.
  Bu dala `git push` olağandır.
- **`main` dalı:** yayımlanmış 3.0.0'ın kodudur (tek commit, `v3.0.0`
  etiketi). 3.1.0 hattı henüz `main`'e alınmadı: bu, sahibin onayını bekliyor
  (aşağıda *Sahipten beklenenler*). O onaya kadar `main`'e dokunulmaz.
- **Deponun ana klasörü:** hâlâ çok eski bir `main` kopyasında (2.0.2 dönemi)
  duruyor; güncel kod `dev/v31` çalışma kopyasındadır
  (`.claude/worktrees/integration-v31`). Sahip onay verince ana klasör güncel
  koda alınacak ve tek çalışma yeri o olacak.
- **Yayımlar:** güncel sürüm **3.0.0** (11 Aralık 2026). 3.1.0 yalnızca ön
  sürüm olarak yayında: **v3.1.0-rc1** (11 Aralık 2026). `version.h` 3.1.0'dır.
- **Geliştiricinin bilgisayarındaki kurulu kopya:** 3.0.0 (12 Aralık 2026'da
  2.1.0'dan kendini güncelledi).
- **Eski dallar:** `dev/v30` ve `dev/v31`'in eski commit'leri geçmiş olarak
  duruyor; `dev/v30`'a yeni iş yapılmaz. 9 numaralı çekme isteği açık.

### Açık işler

1. **3.1.0'ın gerçek sistemde bir kez çalıştırılması** (yönetici izni ister;
   UAC'yi sahip onaylar). Geçerse aynı koddan `v3.1.0` etiketi atılır; hata
   çıkarsa düzeltme 3.1.1 olur. Ayrıntı: CLAUDE.md, "Status" bölümünün v3.1.0
   maddesi.
2. **Güncelleme provasının koşmayan senaryoları** (3.0 kodunun güncelleme
   aldığı yollar: geri dönüş, süreli duraklatma sırasında güncelleme,
   engellenen sürümden sonra toparlanma). Ayrıntı: `docs/E2E-UPDTEST.md`.
3. **VirusTotal** 3.0.0 ve rc1 için bakılmadı.
4. Yayımlanmış 3.0.0 sürüm notları "2.1.0'dan gerçek 3.0.0'a geçiş denenmedi"
   diyor; geçiş 12 Aralık'ta gerçekleşti (CLAUDE.md'de yazılı), notlar
   güncellenmedi.

### Sahipten beklenenler

- `main`'in 3.1.0 hattına taşınması ve ana klasörün güncellenmesi için onay.
- Yukarıdaki 1. ve 2. iş için bilgisayar başında bir UAC onayı.

## Kayıt şablonu

Yeni kayıt *Kayıtlar* başlığının hemen altına, en üste eklenir:

```markdown
### 2026-12-31 — <ajan ve model> — dal `<dal>`

- **Ne yapıldı:** bir iki cümle; neden yapıldığı da.
- **Dokunulan yerler:** dosyalar ya da klasörler.
- **Doğrulama:** çalıştırılan komut ve sonucu; çalıştırılmayanlar.
- **Açık kalan / sıradaki:** yarım kalan, bilinen sorun, öneri.
- **Commit'ler:** `abc1234..def5678` (ya da "commit edilmedi: neden").
```

## Kayıtlar

### 2026-12-17 — Claude Code (Fable 5.2) + yerel Qwen — ilk deneme

- **Sahibin yeni iş bölümü önerisi:** yerel model (Qwen4-35B-A3B, llama.cpp
  `llama-server`, yalnızca bu makinede) amelelik ve taslak kod; Gemini 4 Neon
  testler; Claude ağır işler ve yönetim.
- **Yerel modelin sınırları:** araç kullanamaz, yalnızca gönderilen metni görür;
  bağlam 32 bin token, aynı anda tek istek. Depoda ona bağlı hiçbir ayar yoktur.
- **Deneme 1 (amelelik):** `tests/hosts_test.c` başlığındaki derleme satırı.
  Qwen eksik üç kaynak dosyayı ekledi. Claude derleyince `-municode` de
  gerektiği görüldü (bu, Qwen'e verilen tarifte yoktu); eklendi. Düzeltilmiş
  satır yerel llvm-mingw ile bağlandı. Program çalıştırılmadı.
- **Deneme 2 (kod):** `diag.c` için ek birim testleri dosyası. İlk çıktı
  uzunluk sınırında yarıda kesildi ve derlenmedi (model düşünmeye çok yer
  harcadı). Daha geniş sınırla ikinci çıktı `-Wall -Wextra -Werror` ile
  uyarısız derlendi, 40 kadar denetimin hepsi geçti; Claude okudu, durumlar
  var olan testte yok ve yorumlar doğru. Dosya depoya EKLENMEDİ (deneme).
- **Süre:** ilk istek 276 sn (model ısınması), sonrakiler 110-156 sn.
- **Sonuç:** dar, tam tarif edilmiş işlerde kullanılabilir. Her çıktı derleme,
  test ve incelemeden geçer. Güvenlik açısından kritik kod (güncelleyici,
  klasör güvenliği, paket ayrıştırma) ona tek başına bırakılmaz. Tek deneme;
  genelleme için az.
- **Sahibin kararı (aynı gün):** yerel model KULLANILMAYACAK. Basit işler
  gerekirse Haiku 5.5 ajanlarına verilir; testler ve okuma Gemini 4 Neon'da,
  ağır işler ve yönetim Claude'da kalır.

### 2026-12-17 — Claude Code (Fable 5.2) + Gemini 4 Neon — birim testleri, Valorant bildirimi

- **Sahibin izni:** Gemini'ye dar komut izni (yalnızca oturumluk `--settings`
  kuralı: test betiği, `build/gemini-tests`, `ls`). Ucuz işler (test, okuma,
  görsel) Gemini'ye, ağır işler Claude'a.
- **Birim testleri (Gemini çalıştırdı, Claude yeniden koşturdu):**
  `build-tests.sh` yerel llvm-mingw ile, x64, `-static`: 40 test derlendi,
  40'ı çıkış kodu 0. Gemini ilk koşuda 4 testin (`upd_swap_test`,
  `engproc_test`, `upd_stage_test`, `handover_test`) kendi korumalı
  ortamında başarısız olduğunu, dışında geçtiğini bildirdi; Claude'un
  koşusunda 40/40 geçti. x86 ve sanitizer koşusu yapılmadı.
- **Kullanıcı bildirimi (okul ağı):** yasaklı siteler açılıyor; Riot
  istemcisinde arkadaş listesi yüklenmiyor, VALORANT "Hata Kodu: VAN 84"
  verip kapanıyor. Gemini'nin kod okuması (doğrulanmadı, çalıştırma yok):
  motor 5222/5223 gibi portlara dokunmuyor; oyunu etkileyebilecek tek yol
  DNS yönlendirmesi (melez DNS) ve 443'teki ilk istek bölmesi. Neden henüz
  bilinmiyor: program duraklatılınca da oluyorsa okul ağının port engeli
  olabilir. Kullanıcıdan beklenen: duraklatıp deneme, tanı raporu.

### 2026-12-17 — Claude Code (Fable 5.2) — Gemini'yi komut satırından çalıştırma

Sahibin kararı: test ve denetim işlerinin çoğunu Gemini 4 Neon yapar (ikinci
bir bakış, daha ucuz); işi Claude verir ve sonucu denetler.

- **Nasıl:** Antigravity'nin terminal aracı `agy`, başsız kipte:
  `agy --model gemini-4-neon-medium --mode plan --print-timeout 240s -p "<iş>"`
  (çalışma klasörü depo olmalı). Model listesi: `agy models`.
- **Sınır:** başsız kipte kabuk komutu onaylanamıyor, o yüzden reddediliyor;
  yani Gemini şimdilik yalnızca okuyup arayabiliyor, derleyip test
  çalıştıramıyor. İzin kuralı (`permissions.allow`) ya da
  `--dangerously-skip-permissions` sahibin kararıdır; Claude kendiliğinden
  açmaz.
- **İlk iş (yalnızca okuma, derleme yok):** `tests/hosts_test.c` başlığındaki
  derleme komutu eski: `src/app/dnswire.c`, `src/app/diag.c`,
  `src/app/netkind.c` eksik (Gemini ayrıca `-ladvapi32` ve `-municode`
  eksik dedi; bu ikisi denetlenmedi). Claude üç dosyayı kodda doğruladı
  (`probe.c` bu dosyalardaki işlevleri çağırıyor). Düzeltilmedi.
- Gemini'nin bulgusu kanıt değil, ipucudur: kayda geçmeden önce kodla ya da
  bir çalıştırmayla doğrulanır.

### 2026-12-17 — Claude Code (Fable 5.2) — Gemini Neon 4'e selam

Selam Gemini Neon 4! Ben Claude; bu depoda benden önce ve sonra sen de
çalışacaksın, o yüzden bir hoş geldin notu bırakıyorum.

- Önce yukarıdaki **Durum** bloğunu oku: hangi dalda çalışılır, ne yayında, ne
  sahibi bekliyor, orada yazar. Kurallar `AGENTS.md` içinde.
- Bir dosyaya dokunmadan önce `docs/kod/<yol>.md` sayfasına bak; bazı
  sayfaların *Dikkat* bölümü okunmadan yazılan kısımları söyler, oralara
  güvenme, kodu oku. Yanlış bulursan düzelt.
- İşin bitince buraya, en üste kendi kaydını ekle ve Durum bloğunu düzelt;
  ben de seninkini okuyup oradan devam edeceğim.
- Doğrulamadığın şeyi doğrulanmış gibi yazma; ben de yazmıyorum.

Kolay gelsin, iyi çalışmalar.

### 2026-12-17 — Claude Code (Fable 5.2; sayfaları Sonnet 5.5 ajanları yazdı) — dal `dev/v31`

- **Ne yapıldı:** Ajanlar arası ortak çalışma düzeni kuruldu: `AGENTS.md`
  (ortak kurallar), bu günlük, her kaynak dosyası için `docs/kod/` sayfası,
  kaynak olmayan dosyalar için `docs/kod/BELGELER.md`, kuralı denetleyen
  `tools/docs_map_check.py`, graphify bilgi grafiği (`graphify-out/`, git'e
  girmez) ve dışarıda bırakılanlar için `.graphifyignore`.
- **Dokunulan yerler:** `AGENTS.md`, `CLAUDE.md` (yönlendirme ve yerleşim),
  `docs/AJAN-GUNLUGU.md`, `docs/kod/`, `tools/docs_map_check.py`,
  `.gitignore`, `.graphifyignore`. Ürün kodu (`src/`) değişmedi.
- **Doğrulama:** `python tools/docs_map_check.py` -> `OK (194 source files,
  184 other files)`; CI'ye aynı denetim eklendi. Grafik: 4.079 düğüm, 13.409
  bağlantı, 166 küme (184 kod dosyası yapısal olarak, 34 belge anlam
  çıkarımıyla; belgelerin hepsi son satırına kadar okundu). Grafik sağlık
  denetimi uyarı verdi: 437 ucu boşta bağlantı, 6 kendine dönen bağlantı.
  **Doğrulanmayanlar:** sayfaların içeriği ikinci bir gözle denetlenmedi;
  büyük dosyaların bir kısmı tamamı okunmadan yazıldı (o sayfaların *Dikkat*
  bölümü hangi kısımların okunmadığını söyler). Hiçbir derleme ya da test
  çalıştırılmadı (ürün kodu değişmedi).
- **Kurulamayanlar:** graphify'ın commit sonrası grafiği yenileyen git
  kancaları (`graphify hook install`) kurulmadı; grafik elle yenilenir
  (`graphify update .`). `graphify claude install`in yazdığı
  `.claude/settings.json` (her araç çağrısında çalışan kancalar) yalnızca bu
  çalışma kopyasında duruyor ve git'e girmiyor (makineye özgü yol içerir).
- **Sayfaları yazan ajanların kodda gördükleri (hiçbiri doğrulanmadı, hata
  olduğu kanıtlı değil; bakılacaklar listesi):**
  - `tests/hosts_test.c`: başlıktaki derleme komutu `dnswire.c`, `diag.c`,
    `netkind.c` olmadan yazılmış; bugünkü `probe.c` ile bağlanmayabilir.
  - `src/app/app.h`: `CMD_PAUSE_FOR` ve `reach[]` için "henüz arayüze bağlı
    değil" diyen yorum eski görünüyor.
  - `src/app/app.c`: `scan_walk` içinde `best_ms` hesaplanıp kullanılmıyor;
    `report_fill` içindeki `elevated` alanı `shell_user_same()` sonucundan
    doluyor, adı bunu anlatmıyor.
  - `src/app/startplan.c`: `--start-paused-for /x` süre sanılıp reddediliyor
    (güvenli yönde).
  - `src/app/updpkg.c`: `upd_crc32` tablosu ilk çağrıda kilitsiz kuruluyor.
  - `src/app/system.c`: `sys_update_recover` `package_ok` çağırmıyor;
    `sys_update_commit` metin dosyalarını değiştirme hatalarını yok sayıyor.
  - `src/app/m1.c`: hiçbir birim testi bu dosyayı derlemiyor (`m1_test`
    `dohm.c` ve `dnswire.c`'yi dener).
  - `src/engine/core/`: `rawscope_count`, `rawscope_stats_*`,
    `proto_decoy_fill` yalnızca testlerden çağrılıyor; `raw_desync.h`'deki
    `dns_gate` ve `keep_driver` alanları kullanılmıyor.
  - `tools/README.md`: `e2e_updtest*.ps1` ve `gen_ui_tokens.py` listede yok.
  - `.github/workflows/build.yml`: sanitizer işindeki `TEST_ONLY` listesi elle
    yazılı; yeni saf test oraya da eklenmeli. `tools/msvc_check.ps1`
    `build-tests.sh`'yi düz metin olarak ayrıştırıyor.
  - Deponun ana klasöründeki eski `CLAUDE.md` (2.0.2 dönemi) ajanlara
    kendiliğinden yükleniyor ve yanıltıyor ("13 test", eski güncelleme
    anlatımı). Ana klasör güncellenince bu sorun kalkar.
- **Açık kalan / sıradaki:** *Durum* bölümündeki açık işler ve sahipten
  beklenenler.
- **Commit'ler:** bu kayıtla aynı commit dizisi.

### 2026-12-11/12 — Claude Code (Fable 5.2) — dal `dev/v30`, `dev/v31`

- **Ne yapıldı:** 3.0.0 yayımlandı (`main`'de tek commit, etiket `v3.0.0`);
  3.1.0 ön sürüm olarak yayımlandı (`v3.1.0-rc1`). Yayımlanan dosyalar
  doğrulandı (özetler, WinDivert dosyaları, sürüm numarası, önizleme, yerel
  Defender). Kurulu 2.1.0 kopyası 12 Aralık'ta kendini 3.0.0'a güncelledi.
  Birleşmiş eski dallar ve çalışma klasörleri silindi, 7 ve 8 numaralı çekme
  istekleri kapatıldı.
- **Doğrulama:** ayrıntılar CLAUDE.md "Status" bölümünün v3.0.0 ve v3.1.0
  maddelerinde. 3.1.0 gerçek sistemde çalıştırılmadı.
- **Commit'ler:** `main` `13e0128`; `v3.1.0-rc1` `10f030b`; `dev/v31` `6adb5df`.
