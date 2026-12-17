# docs/kod: her dosyanın sayfası

Bu klasörde projedeki **her kaynak dosyasının bir sayfası** vardır. Amaç: projeye
giren herkes (Claude Code, Antigravity ya da bir insan) bir dosyayı açmadan önce
ne işe yaradığını, kimlerin kullandığını ve nelere dikkat edilmesi gerektiğini
buradan öğrenebilsin.

- `src/app/smart.c` dosyasının sayfası `docs/kod/src/app/smart.c.md` dosyasıdır
  (yol aynen korunur, sonuna `.md` eklenir).
- Tüm sayfaların listesi: [INDEX.md](INDEX.md) (betik üretir).
- Kaynak olmayan her şey (kök dosyalar, belgeler, simgeler, ekran görüntüleri):
  [BELGELER.md](BELGELER.md).
- Kurala uyulduğunu `python tools/docs_map_check.py` denetler; CI de çalıştırır.

## Kural

1. `src/`, `tests/`, `tools/`, `.github/` altındaki her metin dosyasının ve
   `Makefile`'ın sayfası olmalıdır.
2. Yeni dosya ekleyen aynı commit'te sayfasını da ekler; dosyayı silen sayfasını
   da siler; bir dosyanın davranışını değiştiren sayfasını da günceller.
3. Başka her yeni dosya (belge, resim, kök dosya) `BELGELER.md`'de adıyla ya da
   klasörüyle anılır.
4. Değişiklikten sonra: `python tools/docs_map_check.py --write-index`.

## Sayfa biçimi

Sayfalar Türkçedir; işlev, tür, dosya ve ayar adları kodda yazıldığı gibi,
`ters tırnak` içinde kalır. Uzunluk dosyanın önemine göre 25-120 satır.

```markdown
# `src/app/ornek.c`

**Özet:** Dosyanın ne yaptığını anlatan tek cümle.

- **Katman:** uygulama | motor | motor çekirdeği (Shroudly, MIT) | birim testi | fuzz | elle çalıştırılan araç | geliştirme aracı | CI
- **Saf mı:** evet (Win32/WinDivert yok, birim testi var) | hayır
- **Başlık/eş dosya:** `ornek.h`

## Ne yapar
Kısa paragraf ya da 3-8 madde: sorumluluk, ana akış, tuttuğu durum.

## Önemli işlevler ve veriler
- `islev_adi()`: ne yapar, ne döndürür, kim çağırır.

## Bağlantılar
- **Kullandıkları:** hangi dosyalara/kitaplıklara dayanır.
- **Kullananlar:** hangi dosyalar bunu çağırır.
- **Testleri:** `tests/ornek_test.c` (ya da "birim testi yok; şununla denenir").

## Dikkat
Kilitler, güvenlik kuralları, sınırlar, tuzaklar, bilinen eksikler. Yoksa "Özel
bir tuzak yok." yazılır; uydurma madde eklenmez.
```

Bir sayfa yalnızca kodda gerçekten olanı yazar. Emin olunmayan şey yazılmaz ya da
"doğrulanmadı" diye belirtilir. Satır numarası verilmez (çabuk eskir); işlev adı
verilir.
