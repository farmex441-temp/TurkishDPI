# `src/app/netgate.c`

**Özet:** `netgate.h` durum makinesinin uygulaması: ağ türü kararını bir eyleme (`NG_ACT_*`) çevirir, onay aralığını ve geçişleri yönetir.

- **Katman:** uygulama (saf mantık)
- **Saf mı:** evet
- **Başlık/eş dosya:** `netgate.h`

## Ne yapar
- `netgate_net`: farklı ağ kimliği durumu sıfırlar; aynı ağda bellekteki geçersiz kılma (override) asla silinmez (`override_on` OR'lanır); geçersiz kılma yönetilen durumu bitirir.
- `netgate_result`: ana karar tablosu. Yönetilen bir tür geldiğinde sırayla: override açıksa `NG_ACT_OVERRIDDEN`; yönetilen durumda `NG_ACT_STAY` (tür devralınır); bekleyen durumda onay turunda aynı türse `NG_ACT_ENTER`, farklı türse bırakılır (`NG_ACT_NONE`); boşta ilk karar `NG_ACT_CONFIRM`. Yönetilen durumda yönetilmeyen tür gelirse tür tablosuna göre `LEAVE`, `LEAVE_OFFLINE`, `NOTE` ya da `STAY`.
- `netgate_gap`: yalnızca `NG_ACT_CONFIRM` ve çalışan motor için; son tamamlanmış onaydan beri 10 dk dolmadıysa (geriye giden saat de "içinde" sayılır) `NG_ACT_DEFERRED`.
- `netgate_confirmed`: yalnızca `NET_OPEN` ya da `NET_INTERCEPT_LOCAL_AV` ile bitmiş onay aralığı açar; `NG_ACT_ENTER` aralığı temizler; diğerleri olduğu gibi bırakır.
- `netgate_allowed`: yönetilen ise `netkind_allowed(kind)`, captive/clock notu varsa onun izinleri, yoksa `NK_ALLOW_ALL`.
- `m1_allowed`: yalnızca `phase == NG_IDLE`, override yok ve not yok iken 1.
- `m1_parental`: yalnızca doğrulanmış ve `NET_INTERCEPT_LOCAL_AV` kararında, kontrol sitelerinden birinin kök satıcısı `qustodio`, `netnanny` ya da `adguard` ise 1; bu ağda M1 DoH teması yapılmaz.

## Önemli işlevler ve veriler
- `to_idle` (iç): fazı `NG_IDLE`, türü `NET_UNKNOWN` yapıp eylemi döndürür.
- `netgate_scrub_proxy`, `netgate_issuer_groups`, `netgate_ok_count` (sınırlar `NETKIND_MAX_CTL` ile kırpılır).
- `netgate_act_code`: günlükte kararlı kısa adlar (`"confirm"`, `"enter"`, ...).

## Bağlantılar
- **Kullandıkları:** `netgate.h`, `netkind.h` (`netkind_managed`, `netkind_allowed`, `netkind_av_name`).
- **Kullananlar:** `src/app/app.c`.
- **Testleri:** `tests/netgate_test.c` (`netgate_test|tests/netgate_test.c src/app/netgate.c src/app/netkind.c`).

## Dikkat
- `netgate_cancel` yalnızca bekleyen durumu bırakır; yönetilen durumu bozmaz.
- Onay turu iptal edilirse (tıklama, ağ değişimi) aralık açılmaz; başlığa göre bunun nedeni gerçek bir okul ağında 10 dk koruma kapalı kalmasını önlemektir.
