# `.github/cppcheck-suppressions.txt`

**Özet:** `static-analysis.yml` içindeki cppcheck için gözden geçirilmiş bastırma listesi (`missingInclude*` ve `engine_proc.c` içindeki tek `memleak`).

- **Katman:** CI
- **Saf mı:** evet (yalnızca veri)
- **Başlık/eş dosya:** `.github/workflows/static-analysis.yml`

## Ne yapar
Biçim: her satır `<ileti kimliği>[:<dosya>[:<satır>]]` ya da birden fazla karakterli bir yorumdur (tek `#` satırı ve boş satır yasak: cppcheck bunu kimliksiz bastırma sayıp hata verir).
- `missingIncludeSystem`, `missingInclude`: Windows SDK/MinGW başlıkları Linux çalıştırıcısında cppcheck'e verilmez; bu, kodla değil cppcheck kurulumuyla ilgili bilgi iletileridir.
- `memleak:src/app/engine_proc.c`: `engine_start` içinde okuyucu bağlamı `CreateThread` ile `engine_reader` iş parçacığına verilir; iş parçacığı sahibidir ve sonunda `HeapFree` eder, iş parçacığı oluşmayan her yolda yerinde serbest bırakılır. cppcheck `CreateThread` üzerinden sahipliği izlemez ve "Memory leak: ctx" bildirir. Dosyada 2026-12-03 tarihli gözden geçirme notu vardır.

## Bağlantılar
- **Kullananlar:** `.github/workflows/static-analysis.yml`.
- **Testleri:** yok.

## Dikkat
- Maliyet: `engine_proc.c` içine sonradan eklenen gerçek bir sızıntı da gizlenir (ASan test işleri test edilen koddaki sızıntıları yine görür).
- Yalnızca gözden geçirilmiş yanlış pozitifler, sebebiyle birlikte eklenir; gerçek bulguyu susturmak için asla.
