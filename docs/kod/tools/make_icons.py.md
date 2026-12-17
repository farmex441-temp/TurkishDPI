# `tools/make_icons.py`

**Özet:** TurkishDPI'nin uygulama simgesini, durum renkli tepsi simgelerini ve logosunu Pillow ile çizip `.ico`/`.png` dosyaları olarak yazan geliştirme betiği.

- **Katman:** geliştirme aracı (elle çalıştırılır; CI çalıştırmaz)
- **Saf mı:** hayır (dosya yazar; Pillow gerekir)
- **Başlık/eş dosya:** çıktılar `src/app/res/*.ico` ve `assets/logo.png`

## Ne yapar
- 1024 px'lik tuvalde düz (parlaklık/gölge yok) bir kalkan çizer: `shield_mask`, `gradient`, `emblem` (hilal + ileri ok), `mark("cross"|"bang")` (hata/uyarı için beyaz işaret, durumlar renkle birlikte biçimle de ayrılsın diye), `build`.
- `main` yazar: `app.ico` (marka kırmızısı degrade, 16-128 px) ve 512 px `assets/logo.png`; tepsi simgeleri (16-64 px): `tray_active` yeşil, `tray_scan` mavi, `tray_paused` gri, `tray_error` kırmızı + çarpı, `tray_warn` turuncu + ünlem.
- `save_ico` sıkıştırılmamış BMP kareleri yazar; PNG kareli kaynak bölümü paketlenmiş veri gibi göstererek antivirüs sezgisellerini tetiklediği için bilerek böyledir.

## Kullanım
`python tools/make_icons.py` (depo kökünden ya da herhangi bir yerden; kökü dosya yolundan bulur). Çıktı klasörlerini yoksa yaratır. Mevcut `.ico` dosyalarının üzerine yazar.

## Bağlantılar
- **Kullandıkları:** Pillow (`PIL`).
- **Kullananlar:** simgeleri `src/app/TurkishDPI.rc` içeriği ve `src/app/ui.c` tepsi kodu kullanır; betiği geliştirici çağırır.
- **Testleri:** yok.

## Dikkat
Tepsi renkleri pencerenin durum renkleriyle uyumlu tutulur (`docs/design/DESIGN-SYSTEM.md`, başlık yorumundan); jetonlar değişirse buradaki sabit renkler elle güncellenir.
