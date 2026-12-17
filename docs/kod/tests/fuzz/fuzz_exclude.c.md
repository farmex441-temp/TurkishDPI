# `tests/fuzz/fuzz_exclude.c`

**Özet:** `src/engine/exclude.c` (ödeme/banka "asla dokunma" listesi) için fuzz harness'ı; tek kaynaktan iki hedef çıkar: bellek içi adlar/DNS öğrenme ve liste dosyası yükleyici.

- **Katman:** fuzz
- **Saf mı:** hayır (`exclude.c` `<windows.h>` içerir; Windows başlıklarıyla derlenir)
- **Hedefler:** `fuzz_exclude` (`targets.txt`: `windows`, `-max_len 8192`, pay %100, sözlük `dns.dict`) ve `fuzz_exclude_list` (`-DEXCLUDE_LOADER`, `windows`, `-max_len 4096`, pay %60)

## Ayrım
Dosya G/Ç'si bir yürütmeyi iki mertebe yavaşlatır, bu yüzden yükleyici ayrı hedeftir:
- `fuzz_exclude`: dosya G/Ç yok; adlar `exclude_add` ile (liste baytlarının her satırı), sonra host eşleşmesi ve telde görülen DNS cevaplarından adres öğrenme.
- `fuzz_exclude_list` (`-DEXCLUDE_LOADER`): yalnız liste dosyası yükleyicisi; bellek içi giriş noktası olmadığı için baytlar her yürütmede çalışma klasörüne küçük bir geçici dosyaya (`fuzz_exclude_list.tmp`) yazılır.

## Girdi
`[h0][len_hi][len_lo] liste baytları... dns baytları...`: h0 bit0 yerleşik listeyi önce yükle, bit1 atla (ödeme koruması kapalı), bit2 (yalnız `fuzz_exclude`) ilk DNS baytlarından listedeki bir ad için iyi biçimli cevap kur ve adresin öğrenildiğini şart koş.

## Doğrulananlar
Yükleyici -1 ya da ad sınırı içinde bir sayı döner ve `exclude_enabled()` ile uyumludur; ikinci yükleme bir şey eklemez. Host eşleşmesi ve adres denetimi 0/1 döner; keyfi DNS baytları sınır dışı okumaz; listedeki bir ad için cevap (ilk 16) adresini öğretir ve adresler iki saat sonra düşer. Sahte saat çalışmayı yeniden üretilebilir kılar.

## Derleme ve çalıştırma
Kaynaklar `tests/fuzz/fuzz_exclude.c src/engine/exclude.c`; CI'de yalnız `fuzz.yml` `fuzz-windows` işinde (MSVC libFuzzer + ASan, `run-windows.ps1`); Linux replay listesinde değil. Otomatik birim testi listesinde değil.

## Bağlantılar
- **Testleri:** birim testi `tests/exclude_test.c`.

## Dikkat
Yükleyici hedefi çalışma klasörüne dosya yazar.
