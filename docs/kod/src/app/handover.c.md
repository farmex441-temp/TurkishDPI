# `src/app/handover.c`

**Özet:** Güncelleme sonrası yeni sürüme devir: yeni exe'yi askıda başlatır, görüntüsünü doğrular, onay olayını bekler; yeni tarafta komut satırını ayrıştırır ve kalıtılan Event/Mutex tutacaklarını doğrulayıp devralır.

- **Katman:** uygulama
- **Saf mı:** hayır (Win32 süreç/nesne; ayrıştırma işlevleri saf)
- **Başlık/eş dosya:** `handover.h`

## Ne yapar
- `handover_start`: `from` yalnızca rakam ve noktalardan, en çok 15 karakter olmalı. Adsız, elle sıfırlanan bir olay yaratır; komut satırı `"<exe>" [args] --updated-from X.Y.Z --ready-event 0xH [--instance-mutex 0xH]` olur. Olay ve (varsa) mutex yalnızca bu `CreateProcess` için kalıtılabilir yapılır, `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` ile açıkça listelenir, süreç `CREATE_SUSPENDED` başlatılır; `image_is` (`QueryFullProcessImageNameW` + hacim seri no + dosya kimliği) `image_lock` ile aynı dosyayı göstermiyorsa süreç sonlandırılır ve **hiç çalıştırılmaz**. `image_lock` NULL ya da `INVALID_HANDLE_VALUE` ise kontrol atlanır (yalnızca testler). Bayraklar sonra eski haline getirilir.
- `handover_wait`: onay olayı ve süreç tutacağı birlikte beklenir; olay önce denetlendiği için süreç hemen çıksa bile onay sayılır.
- `handover_kill`: sonlandırıp 5 sn bekler; `handover_close`.
- `handover_parse`: `--tray`, `--start-paused`, `--start-paused-for N` (N geçersizse düz duraklatma; sonraki `-` ile başlayan argüman N sayılmaz), `--updated-from`, `--ready-event`, `--instance-mutex` (`parse_hex`: `0x` + en çok 8 onaltılık hane, sıfır olmayan, 4'ün katı). Geçersiz seçenek yok sayılır.
- `handover_parse_minutes`: 1-4 rakam, 1..1440.
- `adopt` (statik): `GetHandleInformation` ile tutacak tablodaysa ve kalıtılmışsa `NtQueryObject` (ObjectTypeInformation) ile tür adını (`Event` ya da `Mutant`) karşılaştırır; sonra kalıtım bayrağını siler.
- `handover_signal`: olayı ayarlar ve kapatır.

## Bağlantılar
- **Kullandıkları:** `handover.h`, `ntdll.dll` (`NtQueryObject`, çalışma zamanında çözülür).
- **Kullananlar:** `app.c`, `update.c`.
- **Testleri:** `tests/handover_test.c`: test exe'si kendini "yeni sürüm" olarak başlatır; onay, onaysızlık, erken çıkış, farklı dosya (hiç devam ettirilmez), yalnızca onay olayının kalıtılması ve çocuğun doğrulaması sınanır (`handover_test|tests/handover_test.c src/app/handover.c|-Isrc/app`).

## Dikkat
`NtQueryObject` tür adı tamponu sabit 512 bayttır; adı alınamayan ya da farklı olan tutacak reddedilir.
