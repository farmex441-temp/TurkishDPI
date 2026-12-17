# `tests/statsline_test.c`

**Özet:** Motorun `STATS` satırını ayrıştıran `stats_line_parse` (`src/app/statsline.c`) işlevini gidiş-dönüş, bozuk satır ve rastgele bozma testleriyle sınar.

- **Katman:** birim testi
- **Saf mı:** evet (yönetici gerekmez)
- **Sınanan:** `src/app/statsline.c`, başlık `statsline.h`

## Ne sınar
3.0.0 öncesi uygulama `sscanf("packets=%lu https=%lu ...")` kullanıyordu; elle yazılmış ayrıştırıcı motorun bastığı her satır için aynı değeri verir, gerisinde daha katıdır (işaret yok, fazla/eksik boşluk yok, 32 bit üstü yok, dns sayısına bitişik karakter yok).

## Durum grupları
- Motorun gerçek satırları: sıfırlar, `maxpay=... xfull=...` ekli uzun biçim, 4294967295 sınırı, sondaki tek boşluk, sonradan eklenmiş alanların yok sayılması, baştaki sıfırlar.
- Gidiş-dönüş: 20000 rastgele/uç sayaç seti, kısa ve uzun motor biçimiyle (`engine_line`).
- Bozuk satırlar (`bad_line`): `NULL`, boş, eksik alan, `5x`, tab/CR, baştaki boşluk, çift boşluk, `-1`, `+1`, 2^32, `0x10`, yanlış sıra, büyük harf, `STATS ` öneki; her başarısızlıkta çıktı dizisinin değişmediği denetlenir.
- `dns=` rakamlarından önceki her kesik satır reddedilir.
- 20000 rastgele bayt bozma/rastgele satır: çökmez; kabul edilen satırda beş anahtar sırayla vardır.

## Derleme ve çalıştırma
- Otomatik listede: `statsline_test|tests/statsline_test.c src/app/statsline.c|-Isrc/app|-`.
- Sabit tohumlu (`rng = 20261208`) kendi rastgele üreticisini kullanır; sonuç tekrarlanabilir.
- Argüman almaz; ilk 40 hata `FAIL dosya:satır` olarak yazılır.

## Dikkat
Özel bir tuzak yok.
