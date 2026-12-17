# `tools/symtrim_check.py`

**Özet:** `Makefile`'ın bağlama sonrası `objcopy` ile yaptığı sembol kırpmanın yalnızca `.text$`, `.xdata$`, `.pdata$` bölüm sembollerini sildiğini kanıtlayan saf Python denetimi.

- **Katman:** geliştirme aracı
- **Saf mı:** evet (standart kütüphane, Win32 yok)
- **Başlık/eş dosya:** `Makefile`

## Ne yapar
`python3 -I tools/symtrim_check.py BAĞLANMIŞ.exe KIRPILMIŞ.exe`. İki PE dosyasını ayrıştırır ve şunlar doğru değilse çıkış 1 verir:
- Sembol tablosuna kadar tüm baytlar (başlıklar, bölüm tablosu, bölüm içerikleri) aynıdır; yalnızca `NumberOfSymbols`, PE `CheckSum` ve bölümün `VirtualSize` sonrası dolgusu (`0x00` ya da `0xCC`) farklı olabilir; yani zaman damgası ve yerleşim değişmemiştir.
- Dize tablosundan sonra yalnızca 512 bayttan kısa sıfır dolgu vardır.
- Kırpılmışta hiç `.text$`/`.xdata$`/`.pdata$` sembolü yoktur; kalan semboller, silinenler çıkarılmış bağlanmışın aynısıdır (ad, değer, bölüm, tür, depolama sınıfı, aux sayısı çoklu kümesi olarak).
- İşlev sembolleri (`DT_FCN`) sayısı aynıdır ve sıfır değildir.
`SYMTRIM_REQUIRE=1` iken (CI) silinecek hiç sembol bulunamazsa da hata verir (GNU ld ile mutlaka olmalı; yoksa desen eşleşmeyi bırakmış demektir). Başarıda silinen sembol sayısı, korunan işlev adı sayısı ve boyutlar yazılır.

## Önemli işlevler
- `parse()`: PE/COFF başlıklarını, sembol ve dize tablolarını okur; maskelenmiş başlık özeti döndürür.
- `is_func()`: türün işlev olduğuna bakar.
- `main()`: karşılaştırmaları yapar.

## Bağlantılar
- **Kullananlar:** `Makefile` (`$(OUT)/TurkishDPI.exe` kuralı); CI `SYMTRIM_REQUIRE=1` ile.
- **Testleri:** ayrı birim testi yok; her derlemede kendisi denetim olarak çalışır.

## Dikkat
- Sembol tablosu bilerek bırakılır (`-s` kullanılmaz); bu betik sembollerin yalnızca gereksiz kısmının gittiğini garanti eder.
- lld (llvm-mingw) bu bölüm sembollerini yazmaz; kırpma orada bir şey değiştirmez ve `SYMTRIM_REQUIRE` ayarlanmamalıdır.
