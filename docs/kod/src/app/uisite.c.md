# `src/app/uisite.c`

**Özet:** Site kontrolü sonuç kodunu tek bir sonuç kartına (tür, simge, ton, başlık, cümle, düğmeler) çeviren ve yazılan site adresini doğrulayan saf C dosyası.

- **Katman:** uygulama
- **Saf mı:** evet
- **Başlık/eş dosya:** `uisite.h`

## Ne yapar
- `usite_map`: `switch (in->code)` ile her `SR_*` için kartı kurar. Spec'in altı türü vardır; spec'te satırı olmayan sonuçlar (karar 16.25) en yakın türün görünümünü ve kendi düz cümlesini alır (`look()`).
  - Aranıyor/bekliyor (`SR_CHECKING`, `SR_SEARCHING`, `SR_HELD`): yenileme simgesi, "İptal" ve meşgul; `SR_SEARCHING`'de adım `pos / total` varsa ilerleme çubuğu (adım toplamı geçemez).
  - Açılıyor/düzelti: `SR_OK`, `SR_PAUSED_OK`, `SR_MANAGED_OK` (tik); `SR_FIXED*` dört biçimde Sitelerim'e eklendi/zaten vardı/liste dolu/kaydedilemedi cümlesi verir.
  - Aşılamayan: `SR_BLOCKED` ve `SR_CERT` ("Başka bir site" önerisi), `SR_DRIVER`.
  - Bulunamadı ve uyarı türleri: `SR_NO_ADDRESS`, `SR_NOT_FOUND`, `SR_NO_SEARCH`, `SR_MANUAL`, `SR_NO_NET`, `SR_OFFLINE`, `SR_GATED`, `SR_*_FAIL`, `SR_CONFLICT`.
  - `SR_INVALID`: kart yok, alanın hata satırı (`field_error`). `SR_NONE`, `SR_INTERRUPTED`, `SR_CANCELLED`: kart kaldırılır.
- Kart kimliği `id` sonuç koduna eşittir; aynı aramanın yeni adımı aynı kimliği korur (değişim animasyonu yalnız kimlik değişince).
- Kartı olan sonuçlarda tanı kararı varsa erişilebilir açıklama "Teknik ayrıntı: ok / no_dns / dns_poison / tls_block / ip_block / cert" olur (`verdict_code`).
- Başlıktaki site adı `uh_middle_ellipsis` ile ortasından kısaltılır; ad yoksa "Site" yazılır.
- `us_check_input`: boş (boşluk, TAB, 0x3000, 0xA0 sayılır) -> `US_IN_EMPTY`; 1000 karakterden uzun -> `US_IN_LONG`; `dnsw_host_extract` ile şema/yol/port temizlenir; ASCII dışı harf varsa `US_IN_IDN`, yoksa `dnsw_host_check_ascii` ile doğrulanır (`US_IN_OK` ya da `US_IN_BAD`). Sonuç `cap` karakterden uzunsa `US_IN_LONG`.

## Önemli işlevler ve veriler
- `usite_map`, `us_check_input`, `us_check_normalized`, `us_input_error`, `us_check_name`.
- Yardımcılar: `site_title`, `look`, `verdict_code`, küçük `sb_t` dizi oluşturucusu.

## Bağlantılar
- **Kullandıkları:** `uisite.h`, `uihome.h` (`uh_middle_ellipsis`), `dnswire.h` (`dnsw_host_extract`, `dnsw_host_check_ascii`).
- **Kullananlar:** `src/app/ui.c`.
- **Testleri:** `tests/uisite_test.c`.

## Dikkat
- Metinler V3-SPEC bölüm 5 ve 10 ile birebirdir; test hepsini sabitler.
- `us_check_input` yalnızca ön denetimdir; IDN adın gerçek geçerliliğini denetleyicinin dönüşümü belirler (`us_check_normalized`).
