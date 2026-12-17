# `tools/bmp_to_png.py`

**Özet:** `--ui-preview` ile alınan BMP ekran görüntüsünü Pillow ile PNG'ye çeviren küçük Python betiği.

- **Katman:** geliştirme aracı
- **Saf mı:** evet (dosya okur/yazar, ağ yok)

## Ne yapar
Kullanım: `python -I tools/bmp_to_png.py in.bmp out.png`. Girdiyi açar, RGB'ye çevirir ve `optimize=True` ile PNG olarak kaydeder. Tam iki argüman yoksa "usage: bmp_to_png.py in.bmp out.png" ile çıkar. Yükseltilmiş hak gerekmez; makinede başka bir şey değiştirmez, yalnızca verilen çıktı dosyasını yazar.

## Önemli işlevler ve veriler
- `main()`: argüman sayısını denetler, dönüştürür.

## Bağlantılar
- **Kullandıkları:** Pillow (`PIL.Image`).
- **Kullananlar:** `tools/ui_shots.ps1` (iki yerde `python -I tools\bmp_to_png.py` çağırır; PNG'ler `docs/design/screenshots/` altına gider).
- **Testleri:** yok.

## Dikkat
Pillow kurulu olmalıdır. Çıktı dosyası varsa üzerine yazılır.
