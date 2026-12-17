# `tests/m1_test.c`

**Özet:** M1'in (şifreli DNS) saf kararlarını (`src/app/dohm.c`): 24 saat kuralı, saklanan zaman ayrıştırma, temas kapısı, sonuç katlama, WinHTTP hata eşlemesi, yanıt ve Content-Type denetimi ve sertifika ADI denetimini sınayan test.

- **Katman:** birim testi
- **Saf mı:** evet (ağ yok; `dohm.c` ve `dnswire.c`)
- **Başlık/eş dosya:** `dohm.h`, `dohcert_vectors.h`

## Ne yapar
`docs/design/D1-SIFRELI-DNS.md` bölüm 4'teki kararları sınar. Sertifika vakaları `tests/dohcert_vectors.h` içindeki sabit DER sertifikalarını kullanır; ayrıca bunların her kesilmişi ve çok sayıda tek baytlık bozulması denenir (tampon sonunu aşan okuma olmamalı; ASan altında çalıştırılır).

## Vaka grupları
- `test_due`: `dohm_due` 24 saat kuralı, saat geri gitmesi / gelecekteki saklı zaman (bir kez "due"), taşma yok.
- `test_parse`: saklanan zaman ayrıştırıcısı.
- `test_gate`: temas kapısı; her girdi tek başına teması kapatır.
- `test_fold`: sonuç katlama; iptal hiçbir şey kaydetmez.
- `test_outcome_table`, `test_outcome_sequences`: `dohm_outcome` için tüm `DOHM_WHY` çiftleri ve durum dizileri.
- `test_codes`, `test_map`: `dohm_map_error` (örn. 12002 zaman aşımı, 12017 iptal, 12029/12030 bağlantı) eşlemesi.
- `test_response`: durum kodu, 4096 baytlık sınır, engel sayfası yanıtı = forged, kimlik/soru uyuşmazlığı = malformed, iddia ettiğinden az bildiren gövde.
- `test_ctype`: Content-Type denetimi.
- `test_name_match`, `test_certs`, `test_cert_hostile`: sertifika adı eşleşmesi (SAN, CN geri düşüşü yok, joker kuralları, büyük/küçük harf, gömülü NUL, süresi dolmuş sertifikada tarihin karışmaması) ve bozulmuş sertifika girdileri.

## Derleme ve çalıştırma
Otomatik listede VAR: `tests/m1_test.c src/app/dohm.c src/app/dnswire.c`, `-Isrc/app -Itests` (başlığı bulmak için). Sanitizer işinin `TEST_ONLY` listesinde de koşar. MSVC satırı ilk satırda. Çıktı: `m1_test: N checks, M failures`; hata varsa çıkış 1 (ilk 60 hata yazdırılır).

## Bağlantılar
- **Kullandıkları:** `src/app/dohm.c`, `src/app/dnswire.c`, `tests/dohcert_vectors.h`.
- **Kullananlar:** yok.
- **Yakın testler:** `tests/dohreq_test.c` (WinHTTP yarısı), `tests/doh_probe.c` (elle).

## Dikkat
Sayfa dosyanın tamamı okunarak yazılmadı (yaklaşık 28 KB); başlık, ilk gruplar, işlev listesi ve `main` okundu.
