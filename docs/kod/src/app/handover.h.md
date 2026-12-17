# `src/app/handover.h`

**Özet:** Çalışan (eski) süreçten yeni kurulmuş sürüme onaylı devir (hand-over) için bildirim: yeni süreci askıda başlatma, onay olayını bekleme, geri alma yardımcıları ve yeni sürecin komut satırı ayrıştırması.

- **Katman:** uygulama
- **Saf mı:** kısmen (`handover_parse`, `handover_parse_minutes` saf; geri kalanı Win32)
- **Başlık/eş dosya:** `handover.c`

## Ne yapar
- Eski süreç yeni exe'yi **askıda** başlatır, çalıştırdığı dosyanın tam olarak kilitlediği dosya olduğunu (hacim + dosya kimliği) doğrular, devam ettirir ve bekler. Yeni sürece **tek** kalıtılan nesne verilir: adsız bir olay (`--ready-event 0x...`) ve isteğe bağlı olarak tek-örnek mutex'i (`--instance-mutex 0x...`); açık bir handle listesiyle, adlandırılmış nesne yok.
- Yeni süreç denetleyicisi çalışıp penceresi oluşunca olayı ayarlar. Yeni süreç çıkarsa ya da `HANDOVER_WAIT_MS` = 90 000 ms içinde sessiz kalırsa eski süreç onu sonlandırır ve geri alır (`update.c`).
- API: `handover_start(exe, args, from, image_lock, mutex, h)`, `handover_wait(h, timeout_ms)` (1 onay, 0 önce çıktı, -1 yanıt yok), `handover_kill`, `handover_close`.
- Yeni süreç tarafı: `handover_args_t` (`tray`, `start_paused`, `updated`, `from`, `has_ready`/`ready`, `has_mutex`/`mutex`, 3.0.0'da `start_paused_for`), `handover_parse(argc, argv, a)`, `handover_parse_minutes`, `handover_adopt` (Event), `handover_adopt_mutex` (Mutant), `handover_signal`.

## Bağlantılar
- **Kullandıkları:** `windows.h`.
- **Kullananlar:** `app.c` (komut satırı ayrıştırması, onay), `update.c` (devri başlatır), `handover.c`, `tests/handover_test.c`.
- **Testleri:** `tests/handover_test.c` (`handover_test`).

## Dikkat
- Çocuk, komut satırındaki değere körü körüne güvenmez: kendi tablosunda **kalıtılmış** (`HANDLE_FLAG_INHERIT` taşıyan) bir Event/Mutant olmalıdır; yoksa dokunmaz. Kalıtım bayrağı hemen temizlenir (motora geçmesin).
- `HANDOVER_PAUSE_MAX_MIN` (1440) `ctlrules.h`'teki `CTL_PAUSE_MAX_MINUTES` ile eşit olmalıdır (`app.c` denetler).
