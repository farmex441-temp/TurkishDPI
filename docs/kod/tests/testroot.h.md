# `tests/testroot.h`

**Özet:** Güncelleyici testlerinin ortak geçici klasörünü kuran başlık: korumalı DACL'li, Türkçe harfli ve boşluklu alt klasör.

- **Katman:** birim testi (yardımcı başlık)
- **Saf mı:** hayır (Win32: `CreateDirectoryW`, güvenlik tanımlayıcıları)
- **Kullananlar:** `tests/upd_stage_test.c`, `tests/upd_swap_test.c`

## Ne yapar
- `test_root_make(out, base, rm)`: çalışma dizini altında `base` klasörünü (varsa `rm` ile silerek) açar, içinde `Türkçe klasör ışğİ` adlı (geniş API ile oluşturulan) alt klasörü kurar ve yolunu `out`a yazar; 1 döner. Yol `MAX_PATH`a sığmazsa 0.
- `test_root_free(rm)`: üst klasörü `rm` ile siler.

## Neden böyle
- Klasör açıkça korumalı bir DACL ile oluşturulur (SYSTEM, Administrators ve geçerli kullanıcı tam yetkili, devralınan). Güncelleyicinin yazdığı dosyaların DACL'inde kullanıcı için DELETE yoktur; silme üst klasördeki `FILE_DELETE_CHILD` hakkına bağlıdır, `D:\` altındaki bir checkout'ta (Users yalnızca Modify) bu hak devralınmaz.
- Alt klasör adındaki 1252 kod sayfası dışı harflerle ürünün yol işlemesi her çalıştırmada, ASCII yollu CI makinesinde bile sınanır.

## Dikkat
Dosyada `static` değişken/işlevler vardır; yalnızca bir testin ana dosyasından dahil edilmek içindir. Testin adında "update", "install", "setup", "patch" geçmemesi kuralı (`CLAUDE.md`) bu başlığı etkilemez.
