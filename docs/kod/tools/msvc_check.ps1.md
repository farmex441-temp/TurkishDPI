# `tools/msvc_check.ps1`

**Özet:** Tüm kaynakları MSVC ile derleyip (`cl /c`) tüm birim testlerini AddressSanitizer altında derleyip çalıştıran, MinGW ve yönetici hakkı gerektirmeyen denetim betiği.

- **Katman:** elle çalıştırılan araç / CI
- **Saf mı:** hayır
- **Başlık/eş dosya:** `.github/scripts/build-tests.sh`

## Ne yapar
`powershell -NoProfile -ExecutionPolicy Bypass -File tools\msvc_check.ps1 [-Only compile|tests] [-Test <ad>] [-Repo ...] [-OutDir ...]`.
1. `vswhere` ile Visual Studio'yu bulur (sabit yol yok), `vcvars64.bat` ortamını işleme alır. Bulunamazsa çıkış 2.
2. "compile": `src\app`, `src\engine`, `src\engine\core` altındaki her `.c` dosyası `cl /c` ile derlenir (`/std:c17 /experimental:c11atomics /utf-8 /Dssize_t=intptr_t`); zaman sınırı 300 sn.
3. "tests": test listesi `.github\scripts\build-tests.sh` içindeki `TESTS="` tablosundan ve `CORE=` satırından ayrıştırılır (kopyası tutulmaz); `-I`/`-D` bayrakları MSVC biçimine çevrilir, `-lX` kütüphaneleri `X.lib` olur; her test `/fsanitize=address /MD` ile derlenip çalıştırılır (çalışma sınırı 120 sn, takılan öldürülür).
Çıktı yalnızca `<repo>\build\msvc` altına yazılır. Çıkış 0 hepsi iyi, 1 başarısızlık, 2 VS bulunamadı ya da tablo okunamadı.

## Bağlantılar
- **Kullandıkları:** `.github/scripts/build-tests.sh` (tablo biçimine bağımlıdır).
- **Kullananlar:** `build.yml` `test-asan-windows` işi (`-Only tests -Test probe_loop_test|engproc_test|pfcopy_test`); yerel geliştirme.

## Dikkat
- `dns_test` ve `exclude_test` için `build.yml` bu betiği değil doğrudan `cl` satırlarını kullanır.
- `build-tests.sh` tablo biçimini değiştirmek bu ayrıştırmayı bozar.
