# `src/app/version.h`

**Özet:** Sürüm numarası (üç sayısal makro ve iki dize makrosu) ile GitHub adreslerini tutan küçük başlık.

- **Katman:** uygulama
- **Saf mı:** evet (yalnızca makrolar)
- **Başlık/eş dosya:** yok

## Ne yapar
- `TURKISHDPI_VER_MAJOR`, `_MINOR`, `_PATCH` (şu an 3, 1, 0), `TURKISHDPI_VERSION_A` ("3.1.0") ve `TURKISHDPI_VERSION_W` (`L"3.1.0"`) tanımlar.
- `make VERSION=X.Y.Z` ile derleme yapılırsa Makefile üç sayıyı ve çıplak `X.Y.Z` jetonunu (`TURKISHDPI_VERSION_TOKEN`) komut satırından verir; iki dize makrosu buradan üretilir, exe'nin dosya sürümü de buna uyar. Bu, güncelleme testi içindir (`tools/e2e_update.ps1`); sürümler bunu kullanmaz.
- GitHub adresleri: `TURKISHDPI_URL`, `TURKISHDPI_RELEASES_URL`, `TURKISHDPI_REPO_PATH_A`, `TURKISHDPI_RELEASE_API`.

## Önemli işlevler ve veriler
- Üç sayısal makro: güncelleyici sürümleri sayıları karşılaştırarak ayırt eder (`version_newer`) ve exe'nin VERSIONINFO'su bunlardan gelir.
- Sütun-0'daki `#define` satırlarını CI'nin etiket koruması okur; bu yüzden her tanım tek satırdır ve girintili tanımlar onun gözünden kaçar.

## Bağlantılar
- **Kullandıkları:** hiçbir şey.
- **Kullananlar:** `src/app/app.c`, `src/app/system.c`, `src/app/TurkishDPI.rc`, `src/app/ui.c`, `src/app/update.c`, `src/engine/engine.c`, `tests/uisettings_test.c`.
- **Testleri:** ayrı birim testi yok; `tests/uisettings_test.c` sürüm dizesini kullanır, CI etiket koruması sürüm numarasını `vX.Y.Z` etiketiyle karşılaştırır.

## Dikkat
- Sürüm yükseltirken beş değer birlikte değişir (üç sayı + iki dize); yalnızca birini değiştirmek exe sürümü ile dize arasında fark yaratır.
- Ön sürümler (`v2.99.0-rcN` etiketleri) son sürümden DÜŞÜK numara taşımalıdır, yoksa onların kopyası son sürümü yeni görmez (`version_newer`) ve `sys_install_copy` kopyayı değiştirmez; dosya başındaki not bunu anlatır.
