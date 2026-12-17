# Kaynak olmayan dosyalar: belgeler, simgeler, görseller

Bu sayfa projedeki **kaynak olmayan** her dosyayı adıyla ya da klasörüyle anar
(`src/`, `tests/`, `tools/`, `.github/` ve `Makefile` dosyalarının sayfaları
`docs/kod/` altında kendi yollarıyla bulunur; bkz. [INDEX.md](INDEX.md)).
Her satır dosyanın ne olduğunu, **güncel mi yoksa tarihsel bir anlık görüntü mü**
olduğunu ve **kim bakımını yaptığını** (elle yazılan / hangi araç üretiyor) söyler.
Kural: yeni bir belge, resim ya da kök dosya eklenince bu sayfaya da eklenir;
`python tools/docs_map_check.py` unutulanı bulur.

## Kök dosyalar

| Dosya | Ne | Durum / bakım |
|---|---|---|
| `README.md` | Kullanıcıya dönük tanıtım (Türkçe): ne işe yarar, indirme, kullanım. | Güncel; elle yazılır. |
| `CLAUDE.md` | Proje rehberi: mimari, kurallar, tuzaklar, sürüm geçmişi (İngilizce, çok uzun). | Güncel, en yetkili özet; elle yazılır, kod ile çelişirse kod geçerlidir. |
| `AGENTS.md` | Ajanlar için ortak çalışma kuralları; Claude Code ve Antigravity ikisi de okur. | Güncel; elle yazılır (dosya kısa süre içinde eklenir). |
| `LICENSE` | Apache-2.0 lisans metni. | Sabit. |
| `NOTICE` | Lisans bildirimi; Shroudly (MIT) çekirdeğine atıf. Zip'e girer. | Elle; atıf kurallarına bağlı. |
| `THIRD_PARTY_LICENSES.txt` | Üçüncü taraf lisans metinleri (Shroudly vb.). Zip'e girer. | Elle. |
| `.editorconfig` | Karakter kümesi ve girinti kuralları. | Elle. |
| `.gitattributes` | Satır sonu (`eol=lf`) ve ikili dosya kuralları. | Elle. |
| `.gitignore` | Git'in yok saydığı yollar (`build/`, `graphify-out/` vb.). | Elle. |
| `.graphifyignore` | Bilgi grafiğinin dışında bırakılanlar (dosya kısa süre içinde eklenir). | Elle. |
| `.agents/` | Antigravity kural ve iş akışı dosyaları; graphify kurar (klasör kısa süre içinde eklenir). | Araç üretir (graphify), elle düzenlenmez. |

## Kullanıcı belgeleri

| Dosya | Ne | Durum / bakım |
|---|---|---|
| `docs/BENIOKU.txt` | Zip'in içine giren Türkçe kullanım kılavuzu. | Güncel; elle yazılır. CI paketlerken CRLF ve UTF-8 BOM ekler (`build.yml`, depodaki dosya LF kalır). |
| `assets/logo.png` | README'deki logo (düz kalkan). | `tools/make_icons.py` üretir (Pillow); elle düzenlenmez. |

## Geliştirici belgeleri ve planlar

| Dosya | Ne | Durum / bakım |
|---|---|---|
| `docs/AJAN-GUNLUGU.md` | Ajanların ortak günlüğü: kim ne yaptı, güncel durum. | Güncel; her ajan oturum sonunda elle ekler (dosya kısa süre içinde eklenir). |
| `docs/IYILESTIRME-PLANI.md` | v2.0.1 sonrası altı bağımsız denetimin sonucu olan iyileştirme planı (2026-11-14). | Plan belgesi; yazıldığı tarihe göre, sonradan izlenmez. Elle. |
| `docs/GELISTIRME-PLANI-V3.md` | v2.2.0, v3.0.0, v3.1.0 geliştirme planı (2026-12-06, "taslak 2"); sonradan verilen kararlar içinde işaretlidir. | Plan; tarihsel kararlar için başvuru, durum için `CLAUDE.md`. Elle. |
| `docs/ARCHITECTURE.md` | Mimari: mevcut ve hedef. | **Tarihsel**, v1.1.0 anlık görüntüsü; `goodbyedpi.c` gibi artık olmayan dosyaları anar. Elle, güncellenmez. |
| `docs/PROJECT-ANALYSIS.md` | Proje analizi (v1.1.0). | **Tarihsel** anlık görüntü. Elle, güncellenmez. |
| `docs/SECURITY-REVIEW.md` | Güvenlik incelemesi (v1.1.0). | **Tarihsel** anlık görüntü; sonraki düzeltmeler burada işlenmemiştir. Elle. |
| `docs/DEVELOPMENT-ROADMAP.md` | Geliştirme yol haritası (v1.1.0). | **Tarihsel**; maddelerin durumu izlenmez. Elle. |
| `docs/E2E-UPDTEST.md` | Güncelleme provasının (`tools/e2e_updtest.ps1`) kılavuzu: test deposuna karşı gerçek güncelleme denemesi. | Yalnızca `updtest/v3.0` dalına ilişkin; o dal asla birleştirilmez. Elle. |
| `docs/E2E-V30.md` | 3.0.0 için yükseltilmiş uçtan uca sınama takımı (`tools/e2e_v30.ps1`) kılavuzu. | Sürüm 3.0.0 sınaması için; elle. |
| `docs/superpowers/plans/2026-11-08-ui-redesign.md` | Arayüz yenilemesi (400x520, üç sekmeli pencere) uygulama planı. | Tarihsel plan (2026-11-08); ajan beceri biçiminde yazılmış. Elle / ajan üretimi. |
| `third_party/WinDivert/include/windivert.h` | WinDivert başlığı (DLL ve `.sys` git'te yoktur). | Üçüncü taraf, değiştirilmez; sabitlenmiş WinDivert 2.2.2-A sürümünden. |

## Sürüm notları

| Dosya | Ne | Durum / bakım |
|---|---|---|
| `docs/RELEASE-NOTES-2.0.2.md` | v2.0.2 sürüm notları (Türkçe). | Yayımlanmış sürüm; elle, sonradan değişmez. |
| `docs/RELEASE-NOTES-2.1.0.md` | v2.1.0 sürüm notları. | Yayımlanmış sürüm; elle. |
| `docs/RELEASE-NOTES-3.0.0.md` | v3.0.0 sürüm notları (11 Aralık 2026). | Yayımlanmış sürüm; elle. |
| `docs/RELEASE-NOTES-3.1.0.md` | 3.1.0 ön sürümünün (v3.1.0-rc1) notları. | Ön sürüm notu, normal sürüm değil; elle. |

## Tasarım belgeleri (`docs/design/`)

| Dosya | Ne | Durum / bakım |
|---|---|---|
| `docs/design/tokens.json` | Tasarım jetonlarının tek kaynağı (renk, boşluk, yarıçap, tür, hareket). | **Güncel**; elle yazılır. `tools/tokens_check.py` adları, türleri ve karşıtlığı denetler; `tools/gen_ui_tokens.py` ondan `src/app/ui_tokens.h` üretir. |
| `docs/design/V3-SPEC.md` | v3 arayüz mühendislik şartnamesi (GDI/GDI+ ile çizim, sayfalar, klavye). | Güncel arayüzün şartnamesi (3.0.0); elle. |
| `docs/design/D1-SIFRELI-DNS.md` | D1: 3.1.0 şifreli DNS tasarımı (kod yok, 2026-12-06). | Tasarım belgesi; elle / ajan yazımı. |
| `docs/design/D3-OGRENME-31.md` | D3: 3.1.0 öğrenme paketleri tasarımı (2026-12-07, kod yok). | Tasarım belgesi; elle / ajan yazımı. |
| `docs/design/DESIGN-SYSTEM.md` | Tasarım dili taslağı. | Taslak; v1.2.0 yenilemesi için, onay bekliyordu. Elle. |
| `docs/design/SCREENS.md` | Ekran önerileri taslağı. | Taslak; elle. |
| `docs/design/UI-AUDIT.md` | Arayüz denetimi. | **Tarihsel**, v1.1.0 koduna göre (440x734 tek sayfa). Elle. |
| `docs/design/PREVIEW-PLAN.md` | `--ui-preview` aracının teknik planı. | **Tarihsel** taslak; araç artık yazıldı, güncel hali `src/app/ui.c` içindedir. Elle. |
| `docs/design/screenshots/` | Ekran görüntüleri klasörü (`before/`, `after/`). | `after/` `tools/ui_shots.ps1` ile üretilir (`--ui-preview` BMP -> `tools/bmp_to_png.py` PNG); `before/` eski arayüzden karşılaştırma görüntüleridir (kaynağı doğrulanmadı). Elle düzenlenmez. |

## Araştırma (`docs/arastirma/`)

Dördü de 2026-12-06 tarihli, salt okuma yapan bir ajanın yazdığı araştırma
raporudur; `docs/GELISTIRME-PLANI-V3.md` planına dayanak olmuştur. İçlerindeki
`[E]` işaretli sayılar tahmindir. **Tarihsel** anlık görüntüler: güncellenmezler.

| Dosya | Ne |
|---|---|
| `docs/arastirma/arayuz-yonu.md` | v3 arayüz yönü: GDI ile Direct2D karşılaştırması, 18 ekran görüntüsü. |
| `docs/arastirma/ogrenme-ve-hatalar.md` | v2.1.0 öğrenme sisteminin hata avı ve tasarımı. |
| `docs/arastirma/okul-aglari.md` | Okul ve kampüs ağlarında TurkishDPI (masa başı araştırma). |
| `docs/arastirma/rust-gecisi.md` | Hız için Rust'a geçiş değerlendirmesi (salt okuma). |

## Simgeler ve görseller

- `assets/logo.png` yukarıda anıldı. Uygulama simgeleri (`src/app/res/*.ico`) kaynak
  klasöründedir; `tools/make_icons.py` ile üretilir ve bu belgelerin kapsamı dışındadır
  (ikili dosya).
- `docs/design/screenshots/`: bkz. "Tasarım belgeleri".

## Diğer

- `docs/kod/`: bu klasör. `README.md` biçimi anlatır, `INDEX.md` (betik üretir,
  elle düzenlenmez) tüm sayfaları listeler, `BELGELER.md` bu sayfadır.
- `build/` (git'te yoktur): yerel çalışma çıktıları ve geçici belgeler.
