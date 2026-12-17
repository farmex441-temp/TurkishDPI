# `tests/fuzz/replay.c`

**Özet:** Her fuzz harness'ını libFuzzer olmadan, sıradan bir derleyiciyle (gcc, clang, MSVC) dosyalar üzerinde çalıştıran yeniden oynatma sürücüsü.

- **Katman:** fuzz
- **Saf mı:** hayır (Windows'ta `FindFirstFileA`, başka yerde `dirent`/`stat` kullanır)
- **Başlık/eş dosya:** `fuzz_common.h`

## Ne yapar
`replay <dosya-ya-da-klasör>...` komutuyla her argümanı çalıştırır. Klasör bir seviye derin okunur (nokta ile başlayan adlar atlanır). Her dosya tamamen okunur, **tam n baytlık** yeni bir tampona kopyalanır ve `LLVMFuzzerTestOneInput`'a verilir; böylece ASan aşan okumayı görür. Sonda `replay: N input(s) ran` yazar ve 0 döner.

Harness'taki bir `FUZZ_CHECK` başarısız olursa süreç `abort` eder; `SIGABRT` işleyicisi (`on_abort`) önce hatalı girdinin dosya adını stderr'e yazar ("replay: failing input"), yani yeniden üretim dosyası bellidir. Dosya açılamazsa ya da bellek biterse çıkış kodu 2, argümansız çağrıda da 2.

## Önemli işlevler ve veriler
- `run_file()`: dosyayı okur, tam boyutlu tampona kopyalar, harness'ı çağırır, sayacı (`ran`) artırır.
- `run_path()`: dosya mı klasör mü karar verir.
- `on_abort()`: başarısız girdiyi bildirir.

## Bağlantılar
- **Kullandıkları:** her harness'ın `LLVMFuzzerTestOneInput` işlevi.
- **Kullananlar:** `run-replay.sh` (gcc + ASan/UBSan), `run-windows.ps1 -Mode replay` (MSVC + ASan).
- **Testleri:** ayrı testi yok; tohum klasörleri `make_corpus.py` üretir ve CI işi `fuzz-linux` önce bunu çalıştırır.

## Dikkat
Özel bir tuzak yok.
