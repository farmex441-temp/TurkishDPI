# TurkishDPI v3 UI - engineering spec (work package UF)

Status: design proposal for v3.0.0, 2026-12-06. Decisions come from
`docs/GELISTIRME-PLANI-V3.md` section 2.3/2.4; the direction study is
`docs/arastirma/arayuz-yonu.md`. This file is for the engineers who paint the
window with GDI (text) and GDI+ (shapes). All numbers are logical px at 96 DPI,
scaled with `S()`. `docs/design/tokens.json` is the single source of truth for
every value named `color.*`, `space.*`, `radius.*`, `type.*`, `motion.*`,
`size.*`; `tools/tokens_check.py` checks it (run `python -I tools/tokens_check.py`).

Figma: "TurkishDPI v3 UI", https://www.figma.com/design/egLE8rp74Z64lN1VhLkXXg
(node ids in section 12). Figma draws text with **Inter** as a stand-in: Segoe UI
is not in Figma's font list. Segoe UI is 5-8 % narrower, so a string that fits in
Figma fits in the app, but line breaks can differ. The final word is the
`--ui-preview` screenshot, not Figma.

## 1. Global rules

- Window: client area **400 x 520** (the only size, section 11), native caption kept
  (dark caption attribute + caption/border colour set to `bg.base` on Windows 11).
  No custom chrome, no Mica, no translucency, no blur, no shadows inside the window.
- Coordinates below are relative to the client area's top-left.
- Page padding 24 (`space.page`). Content column x = 24, width 352.
- Font: Segoe UI Variable (Text cut < 20 px, Display cut >= 20 px) on Windows 11,
  Segoe UI elsewhere. Five styles only:

| Token | Size / line | Weight | Use |
|---|---|---|---|
| `type.display` | 26 / 34 | 600 | home headline |
| `type.title` | 16 / 22 | 600 | app bar title, page titles |
| `type.body` | 14 / 20 | 400 | sub-line, rows, secondary/text buttons, fields, "n bildirim daha" |
| `type.body-strong` | 14 / 20 | 600 | primary button, result title, notice action, list heading |
| `type.caption` | 12 / 16 | 400 | switch-row captions, hints, field error |

  No 12 px semibold (the dot on "İ" disappears). Segoe UI's digits are tabular:
  numbers are replaced in place and never animated.
- Themes: `color.dark.*` and `color.light.*` (follow `AppsUseLightTheme`, react
  to `WM_SETTINGCHANGE "ImmersiveColorSet"`), high contrast = system colours only
  (section 9). C names: `color.dark.text.secondary` -> `TOK_COLOR_DARK_TEXT_SECONDARY`
  (the generator from plan 2.3 upper-cases and turns `.`/`-` into `_`).
- Red (`color.*.brand.red`) only for the brand mark and the tray; `status.error`
  only for errors. The primary button is neutral (inverse) and appears only when
  the user must act.
- Icons: stroke icons on a 24 grid, round caps and joins; 1.5 px stroke at 16/20 px
  next to regular text, 2 px next to semibold; in the 40 px status glyph 4 px for
  check, cross and minus, 3 px for the other marks (section 6.1).
  Outline only. Set (Figma `icon/*`): check, cross, bang, minus, pause, play,
  wifi-off, shield, shield-off, spinner, arrow-up, gear, chevron-left/right/down,
  refresh, globe, info, external, question, copy, clock, trash, close.
- Focus ring: 2 px `focus`, 2 px gap in the surface colour, radius = control radius
  + 4 (outer edge 4 px outside the control). Exception: list rows draw a 2 px ring
  inside their own rect (rows touch each other) and the text field turns its own
  border into a 2 px `focus` border.
- Hit targets >= 40 tall, text buttons inside rows and cards >= 32.
- Two-line text that is centred (home sub-line) is broken in code: measure, then
  break at the space nearest the middle; never `DT_WORDBREAK` alone, never a single
  word on the last line. Strings keep plain spaces; Figma shows the break as a soft
  line break (U+2028).

## 2. Home (pages: none, it is the root)

### 2.1 Layout (400 x 520)

| Element | x, y, w, h | Style / colour token |
|---|---|---|
| App bar | 0, 0, 400, 48 | `bg.base` |
| Brand mark | 24, 14, 20, 20 | `brand.red`, notched shield, no inner mark |
| App name "TurkishDPI" | 52, 13, auto, 22 | `type.title`, `text.primary` |
| Settings icon button (gear) | 344, 4, 40, 40 (visual 32 at 348, 8) | icon 20, `text.primary` |
| Status glyph | 152, 92, 96, 96 | section 6.1 |
| Headline | 24, 212, 352, 34 (1 line, centred) | `type.display`, `text.primary` |
| Sub-line | 24, 254, 352, 60 (top-aligned, centred, <= 2 lines, balanced break; 3 reserved) | `type.body`, `text.secondary` |
| Action slot | 24, 326, 352, 40 | Button primary/secondary |
| Notice slot | 24, 375, 352, 48 (ends at 423) | Notice; its text is one line, two when it does not fit beside its action, ended at a word with "…" only past two lines (decisions 16.18, 16.26) |
| "n bildirim daha ›" link | 24, 433, auto, 20 (hit 24, 423, w, 40: the band 423-463) | `type.body`, `accent` |
| Footer divider | 0, 463, 400, 1 | `border.subtle` |
| Pause toggle (left) | 16, 476, auto, 32 | TextButton, icon 16; hidden in the states listed in 2.2 |
| "Ayrıntılar" (right) | right edge 384, 476, auto, 32 | TextButton neutral, no icon |

Slots never move: an empty slot is just background. The status group (glyph to
action) sits 20 px lower than in the first draft; the notice slot and the link band
are anchored just above the footer, whether or not the link is shown, so a notice
change never moves anything. The sub-line keeps 60 px (3 lines) so a long sentence
never moves the action slot. The gap between the action slot and the notice is
9 px; accepted for now, to be judged on real renders in U3b.

### 2.2 Per-state table

Network name in the examples: "Ev Wi-Fi". `{ağ}` is replaced verbatim (no suffix is
glued to it; the following word "ağında" is a separate word).

| State (Figma frame) | Glyph | Headline | Sub-line | Action slot | Notice | Footer left |
|---|---|---|---|---|---|---|
| active | ok | Koruma açık | {ağ} ağında engelli siteler açılıyor. | secondary "Bir site açılmıyor mu?" (opens Site kontrolü) | - | Duraklat |
| active-new-method (`g_ui.new_method`: a rescan ended on another method than the one that ran before it, on the same network; cleared at the next decision, so a re-check that ends on the same method is plain active) | ok | Koruma açık | Sağlayıcı engelleme yöntemini değiştirdi; yeni yöntem bulundu. | secondary "Bir site açılmıyor mu?" | - | Duraklat |
| (active, learned: `g_ui.why` = WHY_KNOWN_NET) | ok | Koruma açık | Bu ağ için öğrenilen yöntem kullanıldı. | secondary | - | Duraklat (string only, no frame) |
| active-unverified (`g_ui.reach_empty`, 3.0.0 L2: every built-in test site is unreachable on this network, so nothing verifies the method; it keeps running; wins over the other active sub-lines; no balloon - an "active" told before is forgotten, so the next verified active state is told again; tray: warn icon, tooltip "TurkishDPI · Doğrulanamıyor · {ağ}", menu as active; no first-run autostart offer while it lasts; report line "doğrulanamıyor: evet") | warn | Doğrulanamıyor | Test siteleri bu ağda açılmıyor; yöntemin çalıştığı denetlenemiyor. | secondary "Bir site açılmıyor mu?" | - | Duraklat |
| partial | warn | Kısmen çalışıyor | {ağ} ağında bazı engelli siteler hâlâ açılmıyor. | primary "Yeniden dene" | - | Duraklat |
| scanning (determinate: only during a scan trial, `g_ui.phase` = PH_SCAN with a known step) | busy (arc = fraction) | Yöntem aranıyor | {ağ} ağı için uygun yöntem deneniyor: {i} / {n}. | empty | - | Duraklat |
| scanning-indeterminate (every other busy phase: check, restart, site search, start; a step left over from a scan is never shown) | busy-indeterminate | Bağlantı denetleniyor | Birkaç saniye sürer. | empty | - | Duraklat |
| scanning-long (after 15 s, in any of those busy phases) | busy-indeterminate | Hâlâ deneniyor… | Bu ağ yavaş yanıt veriyor; biraz daha sürebilir. | empty | - | Duraklat |
| first-run (`g_ui.first_run`: latched when the scan's search begins with nothing learned on this network, kept until that scan ends - not lost when its first trial is recorded) | busy | İlk kurulum | Bu ağ için en iyi yöntem aranıyor. Bir dakika sürebilir. | empty | - | Duraklat |
| first-run-done | ok | Koruma açık | {ağ} ağında engelli siteler açılıyor. | secondary | info "Windows ile başlasın mı?" + action "Evet" + close; offered once per installation (ini `AutostartOffered`, written when it is answered or closed) | Duraklat |
| standby | idle (minus) | Engel görünmüyor | {ağ} ağında siteler TurkishDPI olmadan da açılıyor. | secondary "Bir site açılmıyor mu?" | - | Duraklat |
| paused | paused | Duraklatıldı | Engelli siteler şu an açılmıyor. | primary "Devam et" | - | **Devam et** (accent, play icon) |
| paused-1h | paused | Duraklatıldı | Saat {ss:dd} olunca kendiliğinden devam eder. | primary "Devam et" | - | Devam et (accent) |
| offline | offline | İnternet yok | Bağlantı gelince TurkishDPI kendiliğinden başlar. | empty | - | Duraklat |
| captive | captive (globe) | Giriş gerekiyor | Bu ağa önce giriş yapmanız gerekiyor. | primary "Giriş sayfasını aç" | - | Duraklat |
| clock-wrong | clock | Saat yanlış | Bilgisayarın saati yanlış; bu yüzden güvenli siteler açılmıyor. | primary "Saat ayarlarını aç" | - | Duraklat |
| managed-network | managed (shield-off, warn tone); engine stopped | Bu ağda kapalı | Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir. | secondary "Yine de çalıştır" (asks for confirmation; then the engine runs on this network and the choice is remembered per network, as in 2.2.0) | - | none (hidden) |
| error-driver (driver error 2, 126, 193, 1006: files missing or wrong; decision 16.21) | error | Sürücü yüklenemedi | TurkishDPI'ın ağ sürücüsü eksik ya da bozuk. Programı yeniden indirmek sorunu çözer. | primary "Nasıl düzeltilir?" (asks, then opens the download page) | - | none (hidden) |
| error-driver, any other code (5, 577, 1753, unknown, ...) | error | Sürücü yüklenemedi | the controller's own text for that code (`windivert_error_text`, with "(hata N)"), ended at a word with "…" if it needs more than three lines | empty: no download offer (a new download does not help) | - | none (hidden) |
| error-antivirus (driver error 1275, 1920) | error | Antivirüs engelledi | Antivirüs programı TurkishDPI'ın sürücüsünü durdurdu. | primary "Nasıl izin verilir?" | - | none (hidden) |
| error-engine | error | Koruma durdu | Koruma beklenmedik biçimde kapandı. | primary "Yeniden dene" | - | Duraklat only while the controller retries by itself (`g_ui.retry_due`); hidden in "Motor sürekli kapanıyor" and in "Başlatılamadı" after three refused starts |
| error-engine-start (`g_ui.app_err` 1: the engine process could not be created, `ENGINE_ERR_SPAWN`; decision 29) | error | Koruma başlatılamadı | the controller's text verbatim (`windivert_error_text`: "Motor işlemi başlatılamadı (Windows hatası N). Antivirüs TurkishDPI.exe'yi engellemiş olabilir."; without a text "Motor işlemi başlatılamadı."), ended at a word with "…" if it needs more than three lines | primary "Yeniden dene" | - | Duraklat only while the controller retries by itself (`g_ui.retry_due`) |
| error-no-method (`g_ui.no_method`) | error | Yöntem bulunamadı | {ağ} ağında hiçbir yöntem engelli siteleri açamadı. | primary "Yeniden dene" | - | none (hidden) |
| conflict (`g_ui.conflict`; {ad} = `g_ui.conflict_name`, the service the open question asks about) | question | Çakışan program var | {ad} de aynı işi yapıyor; ikisi birlikte çalışamaz. (no name known: "Başka bir program da aynı işi yapıyor; ikisi birlikte çalışamaz.") | secondary "Soruyu göster" (brings the controller's question box to the front; shown only while that box exists; decision 16.19) | - | none (hidden) |
| updated (one-time) | per state | per state | per state | per state | info "Sürüm {x.y.z} yüklendi" + close; fades after 6 s on screen (the hold stops while the window is hidden or minimised and starts again when it is shown) or at the first click | per state |
| payment-off | per state | per state | per state | per state | warn "Banka siteleri korunmuyor." + action "Aç" | per state |
| notices-several | per state | per state | per state | per state | the first notice by priority (decision 16.18) + link "{n} bildirim daha ›" (opens Ayrıntılar, which lists them all) | per state |

Rules:
- The pause toggle is always in the same place: "Duraklat" (pause icon, neutral)
  while something runs or is scheduled (active, partial, scanning, first-run,
  standby, offline, captive, clock-wrong, error-engine and error-engine-start
  with a retry pending); in paused it reads "Devam et" (play icon, accent). It is **hidden** when the engine
  is stopped and no retry is scheduled (managed-network, error-driver,
  error-antivirus, error-no-method, conflict): there is nothing to pause, and
  "Ayrıntılar" keeps its place on the right (decision 16.1).
- Paused shows a primary "Devam et" in the action slot as well as the footer
  toggle (decision 16.4): the most important recovery path gets the big target.
- `{ağ}` longer than 24 characters: ellipsis in the middle ("Kafe Misafir…Kat 2").
- Notice priority (decision 16.18): the update notice first (running, ready
  "Şimdi kur", failed "Yeniden dene", rolled back "{tag} kurulamadı", package incomplete "{tag} dosyası eksik" - a running update is always the one shown, as in 2.x), then the proxy
  repair ("Onar"), then the other bypass tool, then the one-time notes (first-run
  question, updated), and "Banka siteleri korunmuyor." last. Exactly one notice is
  drawn; the rest are counted in the link; every notice text is one line, ended
  with "…" when it does not fit.
- The conflict question stays the controller's message box (decision 16.19); home
  shows the state with one secondary button "Soruyu göster" and no spinner while
  the app waits for the user.
- Every state above comes from the controller as a code (`g_ui.phase`,
  `first_run`, `new_method`, `why`, `no_method`, `retry_due`, `conflict`,
  `conflict_name`, `pause_until`, `driver_err`), never from its status or detail
  text; the detail is shown verbatim only where a row says so.
- A controller text shown on home (driver errors without a row, "Koruma durdu"
  with a fatal start error (`app_err` 2), "Koruma başlatılamadı" when the engine
  process could not be created (`app_err` 1)) never ends
  mid-word: it is cut at a word boundary with "…" when it would need more than
  three lines.
- The managed-network state stops the engine, records nothing, and never repairs
  the proxy (plan 2.4). "Yine de çalıştır" is the way out of a wrong verdict
  (decision 16.15); the diagnostic report is reached from Ayarlar ("Tanı raporu").

## 3. Ayrıntılar (pushed page)

What 3.0.0 builds (package U3c, decision 16.23; the earlier "U3b keeps the 2.x
rows" table is gone). Technical words are allowed on this page. The geometry of
the scrolling content, the scroll arithmetic and the row texts live in the pure
module `src/app/uidetails.c` (unit test `tests/uidetails_test.c`); ui.c measures
text, moves the controls and paints.

**Fixed parts** (never scroll):

| Element | x, y, w, h | Style / notes |
|---|---|---|
| Back icon button | 8, 4, 40, 40 | chevron-left, name "Geri" |
| Title "Ayrıntılar" | 52, 13 | `type.title` |
| "Site kontrolü" | 12, 423, 376, 36 | ListRow nav (label at 24, chevron-right 16 at 360, `text.secondary`); opens Site kontrolü; present in every state (decision 16.20) |
| Footer divider | 0, 463, 400, 1 | `border.subtle` |
| "Günlüğü aç" | 16, 476, auto, 32 | TextButton neutral with the external icon 16 before the label; opens the log in System32 Notepad (same command as the Ayarlar row) |

**The scrolling content area** is the viewport 0, 52 .. 400, 421 (369 px high).
Content y 0 is window y 52 when nothing is scrolled; a content item at content y
`cy` is drawn at window y `52 + cy - offset`. From top to bottom:

| Element | Content y, x, w, h | Style / notes |
|---|---|---|
| Notice rows | 36 i, x 24, w 352, h 32 (pitch always 36: the page scrolls, six rows squeeze nothing) | one row per current notice in home's priority order (decision 16.18); tint of the notice's tone (none in high contrast: `border` outline); icon 16 centred on x 40 (32..48), text from 56 to (action - 8), one line with end ellipsis; the action button (same command as on home) right-aligned to 368, 32 high, `type.body-strong`; no close button. Each row's text has its own STATIC mirror, read before its button; the button's name is "{notice}: {action}" as on home |
| Info rows | after the notices; h 40, or 56 when the value takes two lines | label at 24, row y + 10, 104 wide (`type.body`, `text.secondary`); value at 136, row y + 10, w 240 (`type.body`, `text.primary`; "—" in `text.secondary`) |
| "Ağ" | | the network name `g_ui.network` (Windows' interface alias, e.g. "Wi-Fi", "Ethernet"): two lines broken at the space nearest the middle, then shortened in the middle with "…"; "—" when empty or smart.c's placeholder "Ağ" |
| "Yöntem" | | the method's human name (`PRESETS[i].name`) in the width left of the method control (136 .. control - 8): two lines, then ended at a word with "…"; "—" when no method runs. The method control (K_MENU) sits in the row at row y + 4, 32 high, right edge 384: accent text "Otomatik" or "Elle", a 4 px gap, a 16 px chevron-down (accent), 8 px padding on both sides; it opens the method menu (Otomatik + presets) right-aligned under itself; accessible name "Yöntem: Otomatik, değiştir" / "Yöntem: Elle, değiştir". Tooltip on the value: why it was chosen ("Otomatik seçildi: {reason}" / "Elle seçildi") |
| "Hız" | | "{ms} ms · iyi" (under 250 ms), "· orta" (250-600), "· yavaş" (over 600); "—" without a measurement |
| "DNS" | | "{server name} · {ms} ms" (name from `DNS_SERVERS[i].name`: Yandex, AdGuard, OpenDNS), without the time when it is unknown, "—" without a server. The address, port and mode (hybrid / plain) only in the tooltip and the mirror |
| "Öğrenilen" | | "{n} / {total} yöntem bu ağda denendi" |
| Divider | last row's bottom + 8; x 24, w 352, h 1 | `border.subtle` |
| Heading "Test siteleri" | divider + 13, 32 high band (text centred in it), x 24 | `type.body-strong`, `text.primary` |
| "Yeniden tara" | divider + 13, right edge 384, w 8 + 16 + 8 + text + 8, h 32 | TextButton neutral with the refresh icon 16 before the label (F5 does the same) |
| Site rows | divider + 49 + 32 i, h 32 | icon 16 at 24, y + 8; name at 48, y + 6, w 200, shortened in the middle; value right-aligned in 256..376. ok: check `status.ok` + "148 ms" (no time: "açık") `text.secondary`; blocked: cross `status.error` + "engelli" `status.error`; unknown: minus `text.tertiary` + "—". No sites: one row "Test sitesi yok" (`text.secondary`) |

Every test site gets a row (at most `PROBE_MAX_HOSTS` = 8: the 3 built-in
targets plus up to 5 of Sitelerim); there is no "… ve {k} site daha" and no
"Test siteleri ({n})" any more. The content ends at the last site row's bottom:
there is no padding under it (0 px; the 32 px row already leaves 6 px below its
text). So with no notices and one-line values the content is 257 + 32 n high
(n >= 1; no sites: one row), plus 16 per two-line value and 36 per notice; three
sites end at 353 (window 405), so the default page does not scroll; a two-line
method value with three sites fills the viewport exactly. The offset range and
the position indicator use this one height (8 sites with one two-line value: 529,
offsets 0..160, thumb 252 px at 56..307 and at 165..416).

**Scrolling** (content taller than 369 px):
- Offset 0 .. content - 369. It is reset to 0 when the page is entered, unless
  the focus returns to a content control, which is brought into view (e.g. back
  from a page opened from "Yeniden tara"); it is kept
  across repaints and state changes, and clamped when the content shrinks.
- Input: the mouse wheel anywhere on the page (the system's lines per notch, a
  line = `type.body.line` 20 px, high-resolution wheels accumulate; "one page
  per notch" scrolls 337 px); focus that does not come from the mouse (Tab /
  Shift+Tab, UI Automation SetFocus, BM_CLICK / Invoke) brings a content control
  fully into view with its focus ring (4 px around it; section 7); Page Up / Page Down (337 px), Home and
  End while a content control has the focus (section 7). The offset jumps; there
  is no scroll animation (nothing to reduce for reduced motion).
- Clipping: everything in the content is painted clipped to the viewport; a
  content control is clipped to its visible part (`SetWindowRgn`) so the part
  outside takes no clicks, and one fully outside takes none at all.
- Position indicator, only when the content overflows: a 4 px wide thumb
  (`size.scroll.indicator`, radius 2) at x 392 in a track from 56 to 417, height
  track x 369 / content (at least `size.scroll.indicator-min` 24), colour
  `border.control` (`COLOR_WINDOWTEXT` in high contrast). It is not a control: it
  takes no clicks and no focus.
- The cached static layer includes the offset in its key; cached and uncached
  frames are identical at every offset (`--ui-preview ... --scroll N|end`,
  `--no-cache`).

**Screen readers**: every value has a STATIC mirror, in reading order: notice
texts (each before its action), "Ağ: {name}." ("bilinmiyor" when unknown),
"Yöntem: {name}. {why}.", the method control, "Hız: {ms} ms, {word}; test
sitelerine TCP ve TLS kurulumunun ortalaması.", "DNS: {name}, {ms} ms. Adres {ip},
port {p}. {mode}", "Öğrenilen: …", "Test siteleri", "Yeniden tara", then one
mirror per site ("discord.com: 148 ms", "…: engelli", "…: denenmedi"). Mirrors
move with the content; a row scrolled out of view keeps its mirror (it is still
read) as a 1 px band at the viewport edge it left by, so a reader's highlight
never lands on the app bar or the footer.

## 4. Ayarlar (pushed page) and Sitelerim

Rows are ListRow (x 12, w 376, label text at x 24). Nav, external and action rows
are 40 high (label at y+10). Switch rows are 56 high: label at 24, y+8 (`type.body`,
`text.primary`), caption at 24, y+30, 304, 16 (`type.caption`, `text.tertiary`, one
line, end ellipsis), switch at 336, y+18.

| y | Row | Kind | Right side |
|---|---|---|---|
| 52 | Sitelerim | nav, 40 | "{n} site" + chevron -> Sitelerim page |
| 92 | Banka sitelerine dokunma | switch, 56; caption "Banka ve ödeme siteleri değiştirilmeden geçer." | on by default (ini `PaymentProtection`, engine option unchanged) |
| 152 | divider 24, 152, 352, 1 | | |
| 157 | Windows açılışında başlat | switch, 56; caption "Oturum açınca tepside sessizce başlar." | state from the controller cache; "checking" while unknown |
| 213 | Otomatik güncelle | switch, 56; caption "Yeni sürümü kendisi indirir, uygun anda kurar." | |
| 273 | divider | | |
| 278 | Tanı raporu | nav, 40 | "Göster" + chevron -> diagnostic report window (copy is done there) |
| 318 | Antivirüs yardımı | external, 40 | shows the 2.x help box (what to restore, which folder to exclude), then opens Windows Güvenliği's protection history (`windowsdefender://threat`); no browser page |
| 362 | divider | | |
| 367 | "Sürüm 3.0.0 · güncel" | action, 40 | text button, right-aligned to 384, its label by update state (decision 16.24): "Denetle" / "Güncelle" / "Şimdi kur" / "Yeniden dene" |
| 407 | Kaldır… | nav, 40 | chevron -> confirmation page; last row |
| 463 | footer divider 0, 463, 400, 1 | | |
| 476 | "Çıkış" right-aligned to 384; nothing on the left | | |

This fits 520 without scrolling and without group labels (dividers separate the
groups; the last row ends at 447). "Günlüğü aç" is on Ayrıntılar (section 3). The
"Dokunulmayacak siteler" row and its list page are merged into the bank switch row;
a UI for the user's own list does not exist in 3.0.0 (the `--exclude` file stays).
"Gelişmiş: ayar dosyasını aç" (ini in Notepad) is left out of v3 on purpose; it can
return under Yardım if the owner wants it.

As built (U3d): the version row's label and button follow the update state
(`us_map` in `uisettings.c`, unit tested; the same states as home's update notice):

| State | Label (24, 377, up to the button) | Button |
|---|---|---|
| idle | "Sürüm {x.y.z}" (+ " · güncel" only when the last completed check said "up to date": `g_ui.update_current`, set by update.c, cleared when a check starts or a newer release is known) | "Denetle" |
| checking (also from the press until the controller has taken the check) | "Güncellemeler denetleniyor…" | "Denetle", busy |
| busy (downloading, installing, re-checking with a known tag) | "Güncelleniyor: {tag}…" (as home's notice) | "Denetle", busy |
| offered | "Yeni sürüm hazır: {tag}" | "Güncelle" (installs, like home's notice) |
| staged | "{tag} kurulmaya hazır" | "Şimdi kur" |
| failed | the controller's reason when it fits 28 characters ("Güncellemeler denetlenemedi", "{tag} dosyası eksik", "Güncelleme indirilemedi", ...), else "Güncelleme yapılamadı" | "Yeniden dene" |

Its accessible name is "{label}: {button}" (busy: "{label}, bekleyin" - no verb the button does not perform then);
the mirror adds a reason that did not fit, the last check, the licence line and the
stop line. Busy, the button stays enabled and focusable (a disabled focused button
would hand the focus to back, and a second Enter would leave the page), is drawn
as disabled and does nothing. A press runs only the action the button showed: the
row is mapped again from a fresh snapshot and a different action (e.g. "Denetle"
pressed just as an offer arrived) runs nothing and refreshes the row. "Denetle"
stays "checking" from the press until the controller has taken the command, so
repeated presses queue nothing. There is no download percentage in `g_ui`, so none
is shown.

### 4.1 Sitelerim (pushed from Ayarlar)

Intro 24, 60, 352, 40 (`type.body`, `text.secondary`) "Site kontrolünde açılan
siteler buraya eklenir ve düzenli olarak denenir."; rows at y 112 + 41 i (at most 8:
the controller keeps at most 8 hosts in all, `PROBE_MAX_HOSTS`, so the page never
scrolls; asserted in `uisettings_test`): a status icon column centred on x 32 (as on
Ayrıntılar; a dash for a site never tried; the column is left out while no site has
been tried, the name then starts at 24), name at 48, y+10 (`text.primary`, middle ellipsis),
value right-aligned to 332 ("{ms} ms" / "engelli" / "açık"; empty when never tried),
remove icon button (trash, `GL_TRASH`; accessible name "Kaldır: {site}" - no suffix
glued to the variable) at 340, y, 40, 40, divider under each row; secondary button
"Site ekle…" at 24, last + 16, 352, 40 (opens Site kontrolü). Empty: "Henüz site
yok. Site kontrolünde açılan siteler buraya eklenir." with "Site ekle…" at 116.

Removal (decision 16.24): one click removes, no confirmation (the site can be added
again in seconds through Site kontrolü). The row does not vanish while the
controller works: its trash is disabled and its value reads "kaldırılıyor…" until
the site is gone from the state (or the controller goes silent, the usual pending
timeout). In a row being removed, the site name and the status icon are also drawn
in `text.tertiary`. A row whose site changed while the page was shown (the list moved up
under the pointer) ignores clicks for one double-click time, so a fast second click
never removes the next site. The focus follows its site when the list moves; if the
focused site was removed it goes to the next trash, else the previous one, else
"Site ekle…". A trash button that gets the focus that way (from the pressed one,
now disabled) is stamped like a moved row: a second Enter / Space within one
double-click time removes nothing. A refused or failed removal leaves the row as it
was; the controller's log says why ("site remove: refused (built-in)" / "not
watched, nothing changed" / "not saved" in `site_remove_command`, "site remove:
dropped, N removals already waiting" in `post_site_remove`, "command N dropped:
queue full" in `post_cmd`).

### 4.2 Kaldır confirmation (pushed from Ayarlar, decision 16.24)

Title "TurkishDPI'ı kaldır". Lead 24, 64, 352 (`type.body`, `text.primary`)
"TurkishDPI kapanır ve bu bilgisayardan şunlar silinir:"; four dot items from y 112,
pitch 28 (`text.secondary`): "Ayarlar, öğrenilen bilgiler ve günlük", "Windows
açılışında başlatma görevi", "Program Files'taki kopya (varsa)", "WinDivert sürücü
hizmeti"; note 24, 236, 352, 120 (`type.caption`, `text.tertiary`) "İndirdiğiniz
TurkishDPI klasörü silinmez; onu sonra kendiniz silebilirsiniz. WinDivert sürücü
hizmetini başka programlar da (ör. başka DPI araçları) kullanıyor olabilir; bu durumda
onları yeniden başlatmanız gerekebilir." (The driver service is shared with
any other WinDivert-based tool, and uninstall stops and deletes it.) Buttons at y 456:
"Vazgeç" (secondary, 24, 172 wide) and "Kaldır" (danger, 204, 172 wide; tokens
`button.danger.*`). The focus starts on "Vazgeç"; Esc, Alt+Left, Backspace and back
return to Ayarlar with the focus on "Kaldır…". "Kaldır" runs the uninstall at once:
this page is the only confirmation (the 2.x message box is gone). It is armed only
once the page has been fully shown (crossfade over) for one double-click time; before
that a click, Enter or UI Automation Invoke does nothing (the double click that
opened "Kaldır…" cannot confirm). Until it is armed it is painted in the disabled
look (high contrast: GrayText on Window with a GrayText border) but stays an enabled,
focusable control; a one-shot timer repaints it once at the arming moment (no fade,
so reduced motion changes nothing) and is killed when the page is left. `--sim-keys`
reports the painted look as `un_ok_look=disabled|armed`; the preview scenario
`uninstall-armed` shows the armed look at once. `app_uninstall` runs at most once.

## 5. Site kontrolü (pushed page)

| Element | x, y, w, h | Notes |
|---|---|---|
| Prompt | 24, 64 | "Açılmayan sitenin adresini yazın." `type.body`, `text.secondary` |
| Field (EDIT) | 24, 92, 352, 40 | focused on entry; cue banner "örnek: discord.com"; name "Site adresi" |
| Field error line | 24, 136, 352, 16 (reserved, empty unless invalid) | `type.caption`, `status.error`: "Bir site adresi yazın, örnek: discord.com" |
| "Kontrol et" | 24, 160, 352, 40 | primary (the page's required action); looks disabled and does nothing while searching (stays focusable, section 7); Enter triggers it |
| Hint (empty state) | 24, 216, 352, auto | `type.caption`, `text.tertiary`: "TurkishDPI siteyi dener; açılmıyorsa uygun yöntemi arar." |
| Result card | 24, 216, 352, auto | ResultCard, one at a time |
| Next hint (blocked only) | 24, card bottom + 12, 352, 20 | `type.body`, `text.secondary`: "Başka bir siteyi deneyebilirsiniz."; the field gets focus with its text selected |

The searching card puts "İptal" (TextButton neutral, 32 high) at the card's right
edge, top-aligned with the title; the title, sentence and progress bar take the
remaining width (225).

| Diagnosis | Kind | Glyph | Title | Sentence | Extra |
|---|---|---|---|---|---|
| ok | ok | check, status.ok | {site} açılıyor | Bu site şu an engelli değil. | - |
| dns_poison / tls_block, searching | searching | refresh, status.busy | Engel bulundu | Uygun yöntem aranıyor… {i} / {n} | progress bar; "İptal" at the right edge |
| fixed | fixed | check, status.ok | {site} artık açılıyor | Yöntem değişti; site Sitelerim listesine eklendi. | - |
| ip_block | blocked | cross, status.error | Bu engel aşılamıyor | Sağlayıcı bu sitenin sunucusuna giden yolu kapatmış. TurkishDPI bu tür engeli aşamaz. | no action (no false hope); next hint under the card |
| no_dns | no-address | bang, status.warn | Adres bulunamadı | Böyle bir site yok ya da adres yanlış yazılmış. | - |
| nothing worked | not-found | bang, status.warn | Çözüm bulunamadı | Denenen yöntemlerin hiçbiri bu siteyi açamadı. | - |
| interrupted (İptal / Esc / back while searching) | - | - | (card removed) | - | search cancelled, nothing recorded |

Outcomes beyond the table (U3e, decision 16.25) take the nearest card kind; the
controller reports each as an `SR_*` code (src/app/uisite.h), uisite.c maps it:

| Outcome | Kind | Title | Sentence |
|---|---|---|---|
| checking (before the diagnosis) | searching (no bar) | {site} deneniyor | Site açılıyor mu, bakılıyor… |
| held (another command runs first) | searching (no bar) | Kontrol bekliyor | Başka bir işlem bitince yeniden denenecek. |
| fixed, already watched | fixed | {site} artık açılıyor | Yöntem değişti; site zaten listede. |
| fixed, Sitelerim full | fixed | {site} artık açılıyor | Yöntem değişti. Sitelerim listesi dolu olduğu için site eklenmedi. |
| fixed, ini not written | fixed | {site} artık açılıyor | Yöntem değişti; site listeye kaydedilemedi. |
| certificate refused | blocked (next hint) | Güvenli bağlantı kurulamıyor | Ağ ya da sağlayıcı bu siteyle bağlantının arasına giriyor olabilir. |
| driver error | blocked | Koruma başlatılamadı | Site denenemedi. Ne yapılacağı ana ekranda yazıyor. |
| network kind allows no search | not-found | Bu ağda yöntem aranmıyor | Site açılmıyor; bu ağın türü yöntem denemeye uygun değil. |
| manual mode | not-found | Seçili yöntem açamıyor | Uygun yöntemi otomatik seçim arar; Ayrıntılar sayfasından açabilirsiniz. |
| no internet | not-found | İnternet bağlantısı yok | Site denenemedi; bağlantı gelince yeniden deneyin. |
| link lost while searching | not-found | Bağlantı kesildi | Arama yarıda kaldı; bağlantı gelince yeniden deneyin. |
| network inspects connections | not-found | Bu ağda kapalı | Bu ağ ya da bilgisayardaki bir program bağlantıları denetliyor olabilir; site denenemedi. |
| paused, opens / does not | ok / not-found | {site} açılıyor / açılmadı | Koruma duraklatılmışken TurkishDPI olmadan denendi. / Koruma duraklatıldı. Devam ettirip yeniden deneyin. |
| managed, opens / does not | ok / not-found | {site} açılıyor / açılmadı | TurkishDPI bu ağda kapalı; site onsuz denendi. / TurkishDPI bu ağda kapalı; site onsuz açılmıyor. |
| conflict question open | not-found | Kontrol yapılamadı | Önce çakışan program sorusunu yanıtlayın. |
| interrupted by another command | - | (card removed) | - |

{site} is middle-ellipsised until the title fits the card's text column. The
field is checked before anything is sent (`us_check_input`, then the controller's
own `probe_normalize_host` and `us_check_normalized`): nothing typed → "Bir site
adresi yazın, örnek: discord.com"; not a host name → "Bu bir site adresi değil,
örnek: discord.com"; a name longer than the controller takes (127 characters,
its `host[128]`; for a name with Turkish letters its punycode form counts) →
"Adres çok uzun." So the controller's refusal never shows in practice; when it
does, the field error line says "Bu bir site adresi değil, örnek: discord.com"
until the name is edited.

Cancel: "İptal", Esc and back while the card is busy post `CMD_SITE_CANCEL`; the
card disappears at once (the UI does not wait for the controller). A test still
queued (a cancel follows it in the queue with no newer test in between) is
skipped: it writes an `EV type=site ... out=cancelled` line and does not move
`site_seq`, so a newer "Kontrol et" keeps its checking card; it is not the
diagnostic report's last site test. A running one is interrupted (probes
cancelled) and ends as "cancelled": nothing is learned or recorded, an
interrupted scan is finished.

## 6. Components

All interactive parts are native BUTTON (owner-drawn) or EDIT controls; painted
text is mirrored into invisible STATIC controls for screen readers (as today).

### 6.1 Status glyph (not focusable)

96 x 96: disc 90 at (3, 3) filled `tint.<tone>`; ring = 3 px arc (`size.glyph.ring-stroke`)
in `status.<tone>`; glyph 40 x 40 at (28, 28) in `status.<tone>`, stroke 4 px for
check, cross and minus (`size.glyph.icon-stroke`), 3 px for the other marks. The
ring stays a circle in 3.0.0 (a shield-shaped ring is an option for the owner).

| Variant | Tone | Glyph | Notes |
|---|---|---|---|
| ok | ok | check (4 px) | |
| warn | warn | bang | |
| error | error | cross (4 px) | |
| idle | idle | minus (4 px) | standby only |
| managed | warn | shield-off (shield with a slash) | managed network; never the grey minus |
| paused | idle | pause | |
| offline | idle | wifi-off | |
| busy | busy | none | track = full ring `border.control` (>= 2:1 against the background); arc from 12 o'clock clockwise = progress fraction |
| busy-indeterminate | busy | none | track as busy; 90° arc rotating (motion table) |
| question | warn | question | conflict |
| captive | warn | globe | |
| clock | warn | clock | |
| completing | ok | none | full ring, transition frame of the signature moment |

Accessible: the glyph has no control. The STATIC mirror reads "{headline}. {sub-line}"
and a state change raises one UIA notification.

### 6.2 State tables

| Component | State | Fill | Border | Text / glyph | Accessibility |
|---|---|---|---|---|---|
| Button primary (352x40, r8, `type.body-strong`) | rest | `button.primary.bg` | - | `button.primary.fg` | role push button, name = label |
| | hover | `button.primary.hover` | - | `button.primary.fg` | |
| | pressed | `button.primary.pressed` | - | `button.primary.fg` | |
| | focus | rest + focus ring | - | | focused |
| | disabled | `bg.pressed` | - | `text.disabled` | unavailable |
| Button secondary (`type.body`) | rest | `bg.raised` | 1 px `border.control` | `text.primary` | push button |
| | hover / pressed | `bg.hover` / `bg.pressed` | `border.control` | `text.primary` | |
| | focus | rest + ring | | | |
| | disabled | `bg.raised` | `border.subtle` | `text.disabled` | unavailable |
| TextButton (h32, r8, icon 16 + 8 gap, padding 8) | rest | none | - | neutral `text.primary` / accent `accent` | push button |
| | hover / pressed | `bg.hover` / `bg.pressed` | - | same | |
| | focus | ring | | | |
| | disabled | none | - | `text.disabled` | |
| IconButton (hit 40, visual 32 r8, icon 20) | rest / hover / pressed | none / `bg.hover` / `bg.pressed` | - | `text.primary` (back, gear); `text.secondary` for Sitelerim's trash, a quiet row action (decision 16.26) | push button; name + tooltip: "Ayarlar" (gear), "Geri" (back), "Kaldır: {site}" (trash) |
| | focus | ring 40x40 r12 | | | |
| ListRow (376x40 at x 12, r8; switch rows 376x56 with a caption) | rest / hover / pressed | none / `bg.hover` / `bg.pressed` | - | label `text.primary`, value `text.secondary`, chevron/external `text.secondary` | nav: push button "Sitelerim, 3 site"; external: push button (link); switch row: check box with toggle state, name = label; action: the trailing text button is the control, the label is its name prefix ("Sürüm 3.0.0 · güncel: Denetle") |
| | focus | 2 px `focus` ring inside the row, r8 | | | |
| Switch (40x20, knob 14) | off | none (hover: `bg.hover`) | 1 px `border.control` | knob `switch.knob-off` at x 3 | toggle off |
| | on | `accent` | - | knob `switch.knob` at x 23 | toggle on |
| | checking | none | `border.control` | 14x2 dash `text.secondary` centred | toggle indeterminate, name + ", denetleniyor" |
| | disabled | none / `bg.pressed` (on) | `border.subtle` | knob `text.disabled` | unavailable |
| | focus | ring 48x28 r14 | | | |
| TextField (352x40, r8) | rest | `bg.raised` | 1 px `border.control` | value `text.primary`, cue `text.tertiary` | edit, name "Site adresi" |
| | hover | `bg.raised` | 1 px `text.secondary` | | |
| | focus | `bg.raised` | 2 px `focus` | caret `text.primary` | |
| | error | `bg.raised` | 2 px `status.error` | message line in `status.error` | description = error text |
| | disabled | `bg.raised` | 1 px `border.subtle` | `text.disabled` | |
| Notice (352x48, r8, padding 14/6, gap 12) | info / ok / warn / error | `tint.busy` / `tint.ok` / `tint.warn` / `tint.error` | - | glyph 16 `status.<tone>`; text `text.primary` (1 line, ellipsis); action `text.primary` `type.body-strong`; close button 32 x 32 with icon 16 `text.secondary` | STATIC text + buttons; appearance raises one polite UIA notification; close name "Kapat" |
| ResultCard (352 x auto, r12, padding 16, gap 12) | any | `bg.raised` | 1 px `border.subtle` | glyph 24 `status.<tone>`; title `text.primary` body-strong; sentence `text.secondary` body; searching: "İptal" TextButton (h32) as the card's last column | STATIC mirror "title. sentence", description = technical verdict |
| Progress (h4, r2) | determinate / indeterminate | track `border.subtle` | - | bar `status.busy` | progress bar with value / no value |

Hover and pressed colours switch instantly (no animation, no scale on press:
a scaled GDI bitmap blurs ClearType text).

## 7. Keyboard

| Page | Tab order (first item gets focus when the page opens) |
|---|---|
| Home | action slot (one button; "Soruyu göster" in conflict) -> notice action -> notice close -> "n bildirim daha" -> pause toggle (skipped when hidden) -> Ayrıntılar -> Ayarlar (gear). With an empty action slot the pause toggle gets the first focus (Ayrıntılar when it is hidden). The action slot is always reachable in <= 1 Tab. When the window is shown (tray, second start) the focus goes to "Ayrıntılar", never to an action (decision 16.22). |
| Ayrıntılar | back -> each notice row's action, top to bottom (rows without an action are skipped; their text is read before the next control) -> the method control ("Otomatik" / "Elle") -> "Yeniden tara" -> "Site kontrolü" -> "Günlüğü aç" (value rows are not focusable; their text is in STATIC mirrors). A content control (notice action, method control, "Yeniden tara") that gets the focus from the keyboard scrolls fully into view with its ring. |
| Ayarlar | back -> Sitelerim -> Banka sitelerine dokunma -> Windows açılışında başlat -> Otomatik güncelle -> Tanı raporu -> Antivirüs yardımı -> Denetle -> Kaldır… -> Çıkış |
| Sitelerim | back (focused on entry) -> remove buttons top to bottom (a disabled one, "kaldırılıyor…", is skipped) -> Site ekle… |
| Kaldır confirmation | "Vazgeç" (focused on entry) -> "Kaldır" -> back. Neither Enter nor Space on entry can remove anything. |
| Site kontrolü | field (focused on entry) -> Kontrol et (while a check runs: drawn disabled but still focusable and inert, as Ayarlar' busy version button, so a focused button never hands the focus to back) -> card action ("İptal", only while busy; when it goes, the focus it held moves to the field) -> back. Backspace inside the field edits the text and never goes back. After a "Bu engel aşılamıyor" or "Güvenli bağlantı kurulamıyor" result the field gets the focus with its text selected, once per result, only on this page (a window that is not active then gets it on its next activation, decision 16.26), and never when the field's text changed after the check was posted (the user is typing the next name). An invalid entry keeps the focus in the field; the error line is the field's accessible description. The card's mirror reads "title. sentence" (description: "Teknik ayrıntı: {verdict}") and a new card is announced once (keyed on outcome + title, so the "i / n" steps are not read out). |

Shortcuts: **Esc** and **Alt+Left** = back on every pushed page (Esc while a search
runs cancels it first, a second Esc goes back); **Ctrl+,** = Ayarlar; **Ctrl+K** =
Site kontrolü; **F5** = "Yeniden tara" on Ayrıntılar; **Enter** in the field =
Kontrol et; **Space** toggles the focused switch row. Esc on home does nothing (the
window closes to the tray with the caption's close button, as today). **Backspace**
= back on every pushed page except while the Site kontrolü field has the focus (it
edits the text there); a held Backspace goes back one page only (its auto-repeats,
lParam bit 30 set, are swallowed - as for Enter and Space). Back from Sitelerim or the Kaldır confirmation puts the focus
on the Ayarlar row that opened it ("Sitelerim", "Kaldır…").

Every control runs only on the page that shows it, visible and enabled: a click on a
control of another page, a hidden or a disabled one (BM_CLICK, UI Automation's
Invoke, a queued switch click, Enter) does nothing (`do_click`). Shortcuts (F5,
Esc, Alt+Left, Backspace, Ctrl+, Ctrl+K) are not controls and keep working on the
pages section 7 names.

`--sim-keys` (U3d) also accepts BKSP, RBKSP (Backspace held: repeats only), P4 / P5
(jump to Sitelerim / the Kaldır confirmation) and WAIT<ms> (time passes; the
preview's mock controller answers the queued commands, e.g. a site removal); on
Sitelerim each line lists the rows, which are "(removing)" and how many clicks were
ignored (`ignored=N`); on Ayarlar `ver_stale=N` counts version-button presses that
ran nothing. A refused click prints "click: BLOCKED id=N (reason)": out of view, not
on this page, hidden or disabled, not armed yet.

Scrolling on Ayrıntılar (section 3), while a content control (notice action, method
control, "Yeniden tara") has the focus: **Page Up / Page Down** move the content by
the viewport less 32 px (337 px), **Home / End** to the top / bottom. With the
focus on back, "Site kontrolü" or "Günlüğü aç" these keys do nothing (the mouse
wheel still scrolls). Wheel and page keys are ignored while the page crossfade runs.

Focus rule:
- A content control that gets the focus by anything but the mouse (Tab /
  Shift+Tab, a screen reader's UI Automation SetFocus, BM_CLICK) scrolls fully
  into view, with its focus ring. Invoke / BM_CLICK on a control out of view
  brings it into view first, then it runs. So every control stays usable with a
  screen reader wherever the content is scrolled.
- Focus from a mouse press never scrolls (the control would move away from the
  pointer before the button-up). Neither does the focus given back when the
  window is activated, nor the hand-on below.
- Whenever the offset or the content's geometry changes (wheel, page key, the
  content shrinking or growing) and when the focus is given back on activation,
  a focused content control that is not fully in view hands the focus on: to
  the first control fully in view if it left at the top, the last one if it left
  at the bottom, else to "Site kontrolü" (top) or back (bottom). The offset is not
  touched. Two exceptions keep a mouse click whole: the focus never moves while
  the control holds the mouse capture or is pushed, and a refresh that moves
  nothing leaves a partly visible, mouse-focused control alone.
- So after a wheel step, a page key, a shrink or a re-activation the focus is
  never on a control that is not fully in view, and Space / Enter never run a
  control that is not on screen. The last line: a content control whose visible
  part is empty never runs its action, whatever activates it, for the cases where
  no reveal is possible (the page is not shown, the crossfade runs, the control is
  not laid out). F5 is a shortcut, not the control, and still rescans.

`--ui-preview ... --sim-keys` accepts PGUP, PGDN, HOME, END, the wheel steps
WHEELUP, WHEELDN (one notch) and WHEELHR (a quarter notch down), DEACT / ACT (the
window loses / regains activation), CLICK<id> (BM_CLICK to a control, as UI
Automation's Invoke), FOCUS<id> (SetFocus without the mouse, as UI Automation's
SetFocus) and MOUSE<id> (a mouse click on the control's visible part, with a view
refresh and a forced focus check while the button is down) and MOUSEWHEEL<id> (the
same with three wheel notches while the button is down: the hand-on waits for the
button-up). The preview's wheel is 3 lines per notch, never the machine's setting;
`--wheel-lines N|page` picks another. It prints
`scroll=offset/max` with in-view / PARTLY / OUT-OF-VIEW for the focused control on
Ayrıntılar, and "click: ran id=N" or "click: BLOCKED id=N (out of view)" after a
key that reached a control's action. On Site kontrolü it also accepts `T=text`
(sets the field), WAIT (one second of the mock controller), ENDB / ENDC (the
mock's running test ends "Bu engel aşılamıyor" / "Güvenli bağlantı
kurulamıyor") and prints the card
title, busy / cancel state, whether "İptal" is shown and "Kontrol et" enabled, the
field text and selection, the error line and both accessible descriptions.
`--sim-tray out.txt` prints the tray menu (labels, ids, default / grayed) and the
tooltip for a scenario.

## 8. Motion

One clock: `SetTimer(motion.duration.tick = 16 ms)` only while an animation runs
(Windows rounds shorter timers up to about 15.6 ms anyway; decision 16.9);
progress from the high-resolution clock, last frame snaps to the end value; only the
listed rectangle is invalidated, painted from a cached static layer. Curves:
`motion.curve.out` = (0.22, 1, 0.36, 1), `motion.curve.in-out` = (0.65, 0, 0.35, 1),
linear only for the indeterminate rotation. A "fade" is the text/glyph colour
lerped toward the solid background behind it (no alpha, works with ClearType).

| Transition | Duration token (ms) | Curve | Distance | Repaint rect | Reduced motion |
|---|---|---|---|---|---|
| Page push / back | `page` 200 | out | none: crossfade between two cached page bitmaps (`AlphaBlend` on whole bitmaps is safe with ClearType); no 8 px slide (decision 16.9) | client area | instant |
| Protection turns on (signature, once) | `ring-complete` 300 arc to 360°, then `status` 200 colour busy->ok, then `check-in` 150 check fade | out / in-out / out | - | glyph rect | final check at once |
| Other status change | `status` 200 | in-out | - | glyph rect | instant |
| Busy -> warn / error (scan ends in partial or error) | `status-settle` 240 | in-out | arc fills to a full ring while the ring colour fades busy -> state colour, then the mark fades in from the tint | glyph rect | final glyph at once |
| Headline / sub-line swap | `text-out` 100 + `text-in` 150 | out | none (no rise) | headline + sub-line rects | instant |
| Notice in / out | `notice-in` 200 / `notice-out` 150 | out | none | notice slot | instant |
| Notice reflow (the count changes) | `notice-swap-out` 150, then `notice-swap-in` 200 | out | none: old notice fades out, the new highest-severity one fades in; the link keeps its place, its text is replaced in place | notice slot + link band | instant |
| One-time "updated" note | holds `note-hold` 6000 (or first click), then `note-fade` 150 | out | none | notice slot | removed at once |
| Switch | `switch` 150 | out | knob `distance.switch` 20 px | switch rect + 4 | instant |
| Determinate progress step | `progress` 300 | out | arc angle | glyph rect (or bar rect) | instant |
| Indeterminate wait | `spin-turn` 1200 per turn, `fps.spin-cap` 30 | linear | 90° arc | glyph rect | static 3/4 arc |
| "Hâlâ deneniyor…" | text swap after `still-trying` 15000 | out | - | text rects | text swaps at once |
| Spinner limit | stops after `spin-max` 60000 as a static 3/4 arc | - | - | - | - |
| Result card | `result` 200 in; replace = 100 out + 150 in | out | none | card rect | instant |

Never animated: numbers, hover, pressed, window show/hide, the tray icon, errors
(no shake), layout reflow, first-run entrance. Window hidden or minimised: every
animation jumps to its end state and the timer is killed; nothing starts while hidden.
Reduced motion = `SPI_GETCLIENTAREAANIMATION` FALSE (re-read on `WM_SETTINGCHANGE`).

## 9. High contrast mapping (system colours only, no tints)

| Role (tokens) | System colour |
|---|---|
| `bg.base`, `bg.raised`, `tint.*` | `COLOR_WINDOW` |
| `bg.hover`, `bg.pressed` | `COLOR_HIGHLIGHT` fill with `COLOR_HIGHLIGHTTEXT` content |
| `text.primary`, `text.secondary`, `text.tertiary` | `COLOR_WINDOWTEXT` (no greys) |
| `text.disabled` | `COLOR_GRAYTEXT` |
| `border.subtle`, `border.control` | `COLOR_WINDOWTEXT` (1 px) |
| `accent`, `focus`, switch on track | `COLOR_HIGHLIGHT`; knob `COLOR_HIGHLIGHTTEXT` |
| links (accent text buttons) | `COLOR_HOTLIGHT` |
| `status.*` ring and glyph | `COLOR_WINDOWTEXT`; meaning carried by the glyph shape |
| Button primary | `COLOR_BTNFACE` fill, `COLOR_BTNTEXT` text, 1 px `COLOR_WINDOWTEXT` border |
| Button secondary | `COLOR_WINDOW` fill, `COLOR_WINDOWTEXT` text and 1 px border |
| Brand mark | `COLOR_WINDOWTEXT` outline only |

Fades stay allowed in HC (lerp between system colours) unless reduced motion is on.
HC frames were not drawn in Figma (section 13).

## 10. String table (Turkish)

Limits: headline <= 22 characters, 1 line; sub-line <= 90, 2 lines; button <= 28;
notice message <= 34 with an action, <= 40 without (see note); notice action <= 12;
result title <= 32; result sentence <= 90, 2 lines. Banned on home, site check and
notices (whole words): DNS, SNI, TLS, TCP, IP, DPI, paket, profil (the brand name
"TurkishDPI" is not the word DPI). "Sitelerim", never "izleme listesi". No suffix is
glued to a variable.

Note on notices: one line of 14 px text in a 352 px notice with a 16 px glyph and an
action has room for about 34 Segoe UI characters, so the 48 of the research doc
cannot be met on one line; the limit here is tighter on purpose.

| Id | Text | Len | Max | Lines | Where |
|---|---|---|---|---|---|
| app.name | TurkishDPI | 10 | - | 1 | app bar |
| home.active.head | Koruma açık | 11 | 22 | 1 | home |
| home.active.sub | {ağ} ağında engelli siteler açılıyor. | 31+{ağ} | 90 | 2 | home |
| home.active.sub.learned | Bu ağ için öğrenilen yöntem kullanıldı. | 39 | 90 | 2 | home |
| home.active.sub.newmethod | Sağlayıcı engelleme yöntemini değiştirdi; yeni yöntem bulundu. | 62 | 90 | 2 | home |
| home.unverified.head | Doğrulanamıyor | 14 | 22 | 1 | home |
| home.unverified.sub | Test siteleri bu ağda açılmıyor; yöntemin çalıştığı denetlenemiyor. | 67 | 90 | 2 | home |
| home.partial.head | Kısmen çalışıyor | 16 | 22 | 1 | home |
| home.partial.sub | {ağ} ağında bazı engelli siteler hâlâ açılmıyor. | 42+{ağ} | 90 | 2 | home |
| home.scan.head | Yöntem aranıyor | 15 | 22 | 1 | home |
| home.scan.sub | {ağ} ağı için uygun yöntem deneniyor: {i} / {n}. | 45+{ağ} | 90 | 2 | home |
| home.wait.head | Bağlantı denetleniyor | 21 | 22 | 1 | home |
| home.wait.sub | Birkaç saniye sürer. | 20 | 90 | 1 | home |
| home.wait.long.head | Hâlâ deneniyor… | 15 | 22 | 1 | home |
| home.wait.long.sub | Bu ağ yavaş yanıt veriyor; biraz daha sürebilir. | 48 | 90 | 2 | home |
| home.firstrun.head | İlk kurulum | 11 | 22 | 1 | home |
| home.firstrun.sub | Bu ağ için en iyi yöntem aranıyor. Bir dakika sürebilir. | 56 | 90 | 2 | home |
| home.standby.head | Engel görünmüyor | 16 | 22 | 1 | home |
| home.standby.sub | {ağ} ağında siteler TurkishDPI olmadan da açılıyor. | 46+{ağ} | 90 | 2 | home |
| home.paused.head | Duraklatıldı | 12 | 22 | 1 | home, tray header |
| home.paused.sub | Engelli siteler şu an açılmıyor. | 32 | 90 | 1 | home |
| home.paused.sub.timed | Saat {ss:dd} olunca kendiliğinden devam eder. | 43 (with "14:30") | 90 | 1 | home; {ss:dd} = `g_ui.pause_until` in local time, two-digit hour and minute |
| home.offline.head | İnternet yok | 12 | 22 | 1 | home |
| home.offline.sub | Bağlantı gelince TurkishDPI kendiliğinden başlar. | 49 | 90 | 2 | home |
| home.captive.head | Giriş gerekiyor | 15 | 22 | 1 | home |
| home.captive.sub | Bu ağa önce giriş yapmanız gerekiyor. | 37 | 90 | 1 | home |
| home.captive.action | Giriş sayfasını aç | 18 | 28 | 1 | home (primary) |
| home.clock.head | Saat yanlış | 11 | 22 | 1 | home |
| home.clock.sub | Bilgisayarın saati yanlış; bu yüzden güvenli siteler açılmıyor. | 63 | 90 | 2 | home |
| home.clock.action | Saat ayarlarını aç | 18 | 28 | 1 | home (primary) |
| home.managed.head | Bu ağda kapalı | 14 | 22 | 1 | home |
| home.managed.sub | Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı bağlantıları denetliyor olabilir. | 89 | 90 | 2 | home |
| home.managed.action | Yine de çalıştır | 16 | 28 | 1 | home (secondary; asks for confirmation) |
| home.err.driver.head | Sürücü yüklenemedi | 18 | 22 | 1 | home |
| home.err.driver.sub | TurkishDPI'ın ağ sürücüsü eksik ya da bozuk. Programı yeniden indirmek sorunu çözer. | 84 | 90 | 2 | home |
| home.err.driver.action | Nasıl düzeltilir? | 17 | 28 | 1 | home (primary) |
| home.err.av.head | Antivirüs engelledi | 19 | 22 | 1 | home |
| home.err.av.sub | Antivirüs programı TurkishDPI'ın sürücüsünü durdurdu. | 53 | 90 | 2 | home |
| home.err.av.action | Nasıl izin verilir? | 19 | 28 | 1 | home (primary) |
| home.err.engine.head | Koruma durdu | 12 | 22 | 1 | home |
| home.err.engine.sub | Koruma beklenmedik biçimde kapandı. | 35 | 90 | 1 | home |
| home.err.start.head | Koruma başlatılamadı | 20 | 22 | 1 | home, tray tooltip |
| home.err.start.sub | (the controller's text; "Motor işlemi başlatılamadı (Windows hatası 12345). Antivirüs TurkishDPI.exe'yi engellemiş olabilir."; the code is a DWORD, so up to 10 digits = 104 characters, still three lines at 100/125/200 %) | 99 | 159 | 3, then end "…" at a word | home |
| home.err.start.sub.fallback | Motor işlemi başlatılamadı. | 27 | 90 | 1 | home (no controller text) |
| home.err.nomethod.head | Yöntem bulunamadı | 17 | 22 | 1 | home |
| home.err.nomethod.sub | {ağ} ağında hiçbir yöntem engelli siteleri açamadı. | 46+{ağ} | 90 | 2 | home |
| home.retry | Yeniden dene | 12 | 28 | 1 | home (primary) |
| home.conflict.head | Çakışan program var | 19 | 22 | 1 | home |
| home.conflict.sub | {ad} de aynı işi yapıyor; ikisi birlikte çalışamaz. | 47+{ad} | 90 | 2 | home |
| home.conflict.sub.noname | Başka bir program da aynı işi yapıyor; ikisi birlikte çalışamaz. | 64 | 90 | 2 | home, when the controller names no service |
| home.conflict.show | Soruyu göster | 13 | 28 | 1 | home conflict (secondary; only while the question box exists) |
| home.exit | Çıkış | 5 | 28 | 1 | Ayarlar, tray |
| home.err.driver.text | (the controller's text for the code, `windivert_error_text`, "(hata N)" added when it lacks the number) | - | 3 lines, word-boundary "…" | 3 | home, driver errors other than 2, 126, 193, 1006, 1275, 1920 |
| home.sitecheck | Bir site açılmıyor mu? | 22 | 28 | 1 | home (secondary) |
| home.pause | Duraklat | 8 | 28 | 1 | home footer, tray |
| home.resume | Devam et | 8 | 28 | 1 | home footer, tray |
| home.details | Ayrıntılar | 10 | 28 | 1 | home footer, page title |
| home.more | {n} bildirim daha › | 16+ | 24 | 1 | home, under the notice |
| notice.firstrun | Windows ile başlasın mı? | 24 | 34 | 1 | notice (info) |
| notice.firstrun.action | Evet | 4 | 12 | 1 | notice |
| notice.updated | Sürüm {x.y.z} yüklendi | 14+{x.y.z} | 40 | 1 | notice (info, close) |
| notice.payoff | Banka siteleri korunmuyor. | 26 | 34 | 1 | notice (warn) |
| notice.payoff.action | Aç | 2 | 12 | 1 | notice |
| notice.upd.staged | {tag} kurulmaya hazır. | 17+{tag} | 34 | 1 | notice (info) + action "Şimdi kur" (9) |
| notice.upd.failed | {why} (controller text, e.g. "Güncelleme yapılamadı.", 22) | - | 34 | 1 | notice (warn) + action "Yeniden dene" (12) |
| notice.upd.rolledback | {tag} kurulamadı | 11+{tag} | 34 | 1 | notice (warn) + action "Yeniden dene"; fits beside the 12-character action at every scale with a tag as long as "v12.10.11" (20); the log keeps the full story (the new version did not start, the old one stayed) - no other page shows the update failure |
| notice.upd.package | {tag} dosyası eksik | 14+{tag} | 34 | 1 | notice (warn) + action "Yeniden dene"; the downloaded package lacked a file (update.c ui_blocked); "dosyası", not "paketi" (paket is a banned word); fits beside the action with "v12.10.11" (23, preview scenario banner-update-package); the log keeps the details |
| notice.proxy | Proxy ayarı bozuk. | 18 | 34 | 1 | notice (warn) + action "Onar" (4) |
| notice.rival | {ad} çalışıyor; birini kapatın. | 27+{ad} | 40 | 1 | notice (warn), no action |
| details.notice.row | (the notice's own text) | - | 2 lines (row 48 high), then end "…" at a word (decision 16.26) | 1 | Ayrıntılar notice rows |
| details.sitecheck | Site kontrolü | 13 | 28 | 1 | Ayrıntılar (ListRow nav) |
| notice.close.name | Kapat | 5 | - | - | accessible name |
| site.title | Site kontrolü | 13 | - | 1 | page title, tray "Bir siteyi kontrol et…" opens it |
| site.prompt | Açılmayan sitenin adresini yazın. | 33 | 60 | 1 | site check |
| site.cue | örnek: discord.com | 18 | 30 | 1 | field cue banner |
| site.field.name | Site adresi | 11 | - | - | accessible name |
| site.invalid | Bir site adresi yazın, örnek: discord.com | 41 | 56 | 1 | field error |
| site.check | Kontrol et | 10 | 28 | 1 | site check (primary) |
| site.hint | TurkishDPI siteyi dener; açılmıyorsa uygun yöntemi arar. | 56 | 90 | 2 | site check empty |
| site.ok.title | {site} açılıyor | 9+{site} | 32 | 1 | result |
| site.ok.text | Bu site şu an engelli değil. | 28 | 90 | 1 | result |
| site.search.title | Engel bulundu | 13 | 32 | 1 | result |
| site.search.text | Uygun yöntem aranıyor… {i} / {n} | 30 | 90 | 1 | result |
| site.cancel | İptal | 5 | 12 | 1 | result |
| site.fixed.title | {site} artık açılıyor | 15+{site} | 32 | 1 | result |
| site.fixed.text | Yöntem değişti; site Sitelerim listesine eklendi. | 49 | 90 | 2 | result |
| site.blocked.title | Bu engel aşılamıyor | 19 | 32 | 1 | result |
| site.blocked.text | Sağlayıcı bu sitenin sunucusuna giden yolu kapatmış. TurkishDPI bu tür engeli aşamaz. | 85 | 90 | 2 | result |
| site.blocked.next | Başka bir siteyi deneyebilirsiniz. | 34 | 60 | 1 | site check, under the blocked card |
| site.noaddr.title | Adres bulunamadı | 16 | 32 | 1 | result |
| site.noaddr.text | Böyle bir site yok ya da adres yanlış yazılmış. | 47 | 90 | 2 | result |
| site.notfound.title | Çözüm bulunamadı | 16 | 32 | 1 | result |
| site.notfound.text | Denenen yöntemlerin hiçbiri bu siteyi açamadı. | 46 | 90 | 2 | result |
| site.gated.text | Bu ağ ya da bilgisayardaki bir program bağlantıları denetliyor olabilir; site denenemedi. | 89 | 90 | 3 | result (title "Bu ağda kapalı"); 3 card lines at 1x, 1.25x and 2x (`--ui-preview site-gated --page site`) |
| details.* | Ağ, Yöntem, Otomatik, Elle, Hız, DNS, Öğrenilen, Test siteleri, Yeniden tara, engelli, açık, —, Günlüğü aç | - | - | 1 | Ayrıntılar (technical words allowed) |
| details.method.name | Yöntem: {Otomatik\|Elle}, değiştir | - | - | - | accessible name of the method control |
| details.speed | {ms} ms · iyi / orta / yavaş | - | - | 1 | "Hız" value: iyi under 250 ms, orta 250-600, yavaş over 600 |
| details.dns | {ad} · {ms} ms | - | - | 1 | "DNS" value (Yandex, AdGuard, OpenDNS) |
| details.learned | {n} / {total} yöntem bu ağda denendi | - | - | 1 | "Öğrenilen" value |
| details.nosites | Test sitesi yok | 15 | - | 1 | the only site row when there are none |
| details.tip.method | Otomatik seçildi: {neden} / Elle seçildi: {neden} / Elle seçildi | - | - | - | tooltip of the "Yöntem" value |
| details.tip.dns | Adres {ip}, port {p}. Hibrit: her soru sistemin DNS'ine de sorulur, ilk güvenilir yanıt kullanılır. / Düz: sorular yalnızca bu sunucuya gider. | - | - | - | tooltip of the "DNS" value (also in its mirror) |
| details.mirror.unknown | bilinmiyor / denenmedi | - | - | - | mirror words for "—" (values / sites) |
| settings.* | Ayarlar, Sitelerim, {n} site, Windows açılışında başlat, Otomatik güncelle, Tanı raporu, Göster, Antivirüs yardımı, Sürüm {x.y.z} · güncel, Denetle, Kaldır…, Çıkış | - | 28 per label | 1 | Ayarlar |
| settings.payment | Banka sitelerine dokunma | 24 | 28 | 1 | Ayarlar (switch row) |
| settings.payment.caption | Banka ve ödeme siteleri değiştirilmeden geçer. | 46 | 50 | 1 | Ayarlar (caption) |
| settings.start.caption | Oturum açınca tepside sessizce başlar. | 38 | 50 | 1 | Ayarlar (caption; from 2.x `toggle_desc`) |
| settings.update.caption | Yeni sürümü kendisi indirir, uygun anda kurar. | 46 | 50 | 1 | Ayarlar (caption; from 2.x `toggle_desc`) |
| mysites.intro | Site kontrolünde açılan siteler buraya eklenir ve düzenli olarak denenir. | 73 | 90 | 2 | Sitelerim |
| mysites.add | Site ekle… | 10 | 28 | 1 | Sitelerim |
| mysites.remove.name | Kaldır: {site} | - | - | - | accessible name |
| mysites.empty | Henüz site yok. Site kontrolünde açılan siteler buraya eklenir. | 63 | 90 | 2 | Sitelerim, no sites |
| mysites.removing | kaldırılıyor… | 13 | - | 1 | Sitelerim row value while the removal waits |
| settings.ver.checking | Güncellemeler denetleniyor… | 27 | 28 | 1 | Ayarlar version row |
| settings.ver.busy | Güncelleniyor: {tag}… | 16+{tag} | 28 | 1 | Ayarlar version row, as home's notice (25 with "v12.10.11") |
| settings.ver.offer | Yeni sürüm hazır: {tag} | 18+{tag} | 28 | 1 | Ayarlar version row; button "Güncelle" |
| settings.ver.staged | {tag} kurulmaya hazır | 16+{tag} | 28 | 1 | Ayarlar version row; button "Şimdi kur" |
| settings.ver.failed | {why} when it is <= 28 (e.g. Güncellemeler denetlenemedi, 27), else Güncelleme yapılamadı (21) | - | 28 | 1 | Ayarlar version row; button "Yeniden dene"; a longer reason is in the mirror |
| settings.ver.name | {label}: {button} / {label}, bekleyin (busy) | - | - | - | accessible name of the version button |
| settings.payment.confirm | "Banka sitelerine dokunma" kapatılırsa banka ve ödeme sitelerinin trafiği de değiştirilir. … Yine de kapatılsın mı? | - | - | - | message box before the switch turns off (names the switch) |
| settings.report.name | Tanı raporu, göster | - | - | - | accessible name |
| uninstall.title | TurkishDPI'ı kaldır | 19 | 22 | 1 | page title |
| uninstall.lead | TurkishDPI kapanır ve bu bilgisayardan şunlar silinir: | 54 | 90 | 2 | Kaldır confirmation |
| uninstall.items | Ayarlar, öğrenilen bilgiler ve günlük / Windows açılışında başlatma görevi / Program Files'taki kopya (varsa) / WinDivert sürücü hizmeti | <= 37 each | 44 | 1 | Kaldır confirmation, dot list |
| uninstall.note | İndirdiğiniz TurkishDPI klasörü silinmez; onu sonra kendiniz silebilirsiniz. WinDivert sürücü hizmetini başka programlar da (ör. başka DPI araçları) kullanıyor olabilir; bu durumda onları yeniden başlatmanız gerekebilir. | 220 | 6 caption lines | 4 | Kaldır confirmation |
| uninstall.cancel / ok | Vazgeç / Kaldır | 6 / 6 | 16 | 1 | Kaldır confirmation (secondary / danger) |
| tray.tooltip | TurkishDPI · {durum} · {ağ} | - | 127 | 1 | tray; {durum} = home's headline; in a timed pause {ağ} is replaced by "Saat {ss:dd} olunca devam eder"; without a known network the last part is left out, and it is also left out in the offline state (`ST_OFFLINE`: "TurkishDPI · İnternet yok") (decision 16.25) |
| tray.open / pause / pause1h / check / exit | Aç / Duraklat (Devam et) / 1 saat duraklat / Bir siteyi kontrol et… / Çıkış | - | - | 1 | tray menu: Aç (default, bold) / separator / [grayed "Saat {ss:dd} olunca devam eder" in a timed pause] / Duraklat or Devam et / 1 saat duraklat (only with Duraklat) / Bir siteyi kontrol et… / separator / Çıkış. The pause items follow home's footer: hidden where home hides "Duraklat" (decision 16.1) |

Checks done by hand on this table: every home/site-check/notice string is free of
the banned words; every headline <= 22, every button <= 28, every result title <= 32
for {site} <= 17 characters (longer names: ellipsis in the middle); every sub-line
<= 90. Strings keep plain spaces: the balanced two-line break (section 1) is
computed in code at run time. Removed in the 2026-12-06 pass: "Raporu kopyala"
(home), "Ödeme koruması kapalı.", "Ödeme koruması", "Dokunulmayacak siteler",
"Banka ve ödeme" (row value), "Kopyala" (Ayarlar row), "Sayaçlar koruma başlayınca
görünür." (details.nocounters). Caption limit 50 = one 12 px line in the 304 px
caption box.

## 11. Window size: 400 x 520 only

The 460 px height is dropped (decision 16.17): the window is 400 x 520. The 460
frames stay in Figma as an archive (`archive home/dark/460/*`) and are not
maintained. Why 520:
- Sub-pages fit without scrolling: Ayarlar's last row ends at 447, footer 464-520;
  Ayrıntılar with 3 test sites ends at 405, "Günlüğü aç" sits in the footer. At 460
  both would need a scroll region, i.e. owner-drawn scrolling, more code and a
  worse keyboard story. (Ayrıntılar got one anyway in U3c, decision 16.23, for
  notices and more test sites; in the default state it still does not scroll.)
- It fits a 1366 x 768 screen at 125 %: client 520 x 1.25 = 650 px, plus caption
  and frame about 39 + 10 px = ~699 px, inside the ~708 px work area (768 minus a
  60 px Windows 11 taskbar at 125 %; Windows 10's 50 px taskbar leaves ~718). The
  margin is small (~9 px), so the window must be positioned with
  `SystemParametersInfo(SPI_GETWORKAREA)` and clamped, never placed from saved
  coordinates without the clamp. 460 would leave ~84 px.
- Home has a quiet band between the action and the footer when there is no notice
  (366-463, ~97 px). That is the price of fixed slots; it never looks broken, and
  the notice slot and link band use it.

## 12. Figma map (file egLE8rp74Z64lN1VhLkXXg)

Pages (Starter plan allows 3): `01 Foundations + Components` (0:1), `02 Screens`
(8:2), `03 Tray + Motion` (8:3).

Variables: collections `color-dark` (31), `color-light` (31) - one collection per
theme because the Starter plan allows only 1 mode per collection; names map 1:1 to
the token id without the theme (`color-dark` / `color/text/secondary` =
`color.dark.text.secondary`). `space` (8), `radius` (4), `type` (15), `motion` (27),
`size` (32). Text styles `type/display`, `type/title`, `type/body`,
`type/body-strong`, `type/caption` (size and line height bound to the `type`
variables; Inter as stand-in). Components are bound to `color-dark`; light frames
are clones whose paints were re-bound to `color-light`.

Components (page 0:1): Icons frame 9:2 (24 icon components; `icon/shield-off`
19:93), StatusGlyph 9:136 (13 variants; `Status=managed` 19:96), Button 10:35,
TextButton 10:78, IconButton 10:105, Switch 10:126, TextField 10:139, Progress
10:144, BrandMark 10:145 (vector 10:147), Notice 11:78, ResultCard 11:122 (searching
11:85, "İptal" frame 11:93 is its last column), ListRow 11:224 (`Kind=switch`
variants 11:174/178/182/186 are 376x56 with a `caption` text), AppBar 11:244.

Screens (page 8:2), every frame exactly the client size (400 x 520):

| Frame `home/dark/520/…` | Node | Frame | Node |
|---|---|---|---|
| active | 12:93 | managed-network | 12:525 |
| active-new-method | 12:124 | error-driver | 12:556 |
| partial | 12:155 | error-antivirus | 12:587 |
| scanning | 12:186 | error-engine | 12:618 |
| scanning-indeterminate | 12:214 | error-no-method | 12:649 |
| scanning-long | 12:242 | conflict | 12:680 |
| first-run | 12:270 | updated | 12:713 |
| first-run-done | 12:298 | payment-off | 12:756 |
| standby | 12:343 | notices-several | 12:800 |
| paused | 12:374 | offline | 12:432 |
| paused-1h | 12:403 | captive | 12:461 |
| clock-wrong | 12:493 | | |

Light (520): home active 12:1589, scanning 12:1618, paused 12:1644,
managed-network 12:1671, error-driver 12:1700, partial 12:1729;
details 13:1502, settings 13:1541, site-check blocked 13:1600, my-sites 13:1618.

Sub-pages dark (520): details/three-sites 13:1179, details/long-name-unknown
13:1222, settings/default 13:1265, my-sites/three-sites 13:1328, site-check: empty
13:1362, invalid 13:1375, ok 13:1388, searching 13:1406, fixed 13:1430, blocked
13:1448, no-address 13:1466, not-found 13:1484.

Archive (not maintained): `archive home/dark/460/*`, the 23 frames 12:843 to 12:1546
in the same order as above.

Nodes added on 2026-12-06 (read back by name): paused "Devam et" action 21:1395
(dark), 21:1413 (light), paused-1h 21:1397; Ayarlar "Kaldır…" row 21:1420 (dark),
21:1425 (light); "Tanı raporu" row 13:1296 / 13:1550 (now `Kind=nav`, value "Göster");
Ayrıntılar `footer-divider` + `open-log` 21:1430 + 21:1431 (13:1179), 21:1436 +
21:1437 (13:1222), 21:1442 + 21:1443 (13:1502); site-check `next-hint` 21:1448
(13:1448), 21:1450 (13:1600). Removed: Ayarlar rows "Dokunulmayacak siteler"
(13:1277, 13:1544) and "Günlüğü aç" (13:1307, 13:1552), footer "Kaldır…" (13:1320,
13:1556), Ayrıntılar counters (13:1221, 13:1264, 13:1527), BrandMark tick (10:148).

Tray + motion (page 8:3): tray icons 14:93 (6 states x 16/20/24/32 x dark/light
taskbar + tooltip), tray menus 14:309 (protecting/dark, paused/light), motion sheet
15:93 (11 rows; new: busy -> warn/error 22:218, notice reflow 22:238).

## 13. Not done / known gaps

- High-contrast frames are not drawn in Figma (mapping in section 9 only).
- No 125 % / 200 % scale frames; no "Yine de çalıştır" confirmation; no diagnostic
  report window; light theme only for the frames listed in section 12.
- Ayarlar, Sitelerim and the Kaldır confirmation (U3d, sections 4-4.2) are not drawn
  in Figma; the `--ui-preview` shots are the reference (scenarios autostart-on,
  autostart-off, settings-all-off, settings-upd-current / -checking / -downloading /
  -offer / -staged / -failed / -checkfail, mysites-0 / -1 / -5 / -removing / -untried / -max,
  uninstall; `--page settings|mysites|uninstall`). Checked only through
  `--ui-preview` (layout report, cached vs uncached frames, `--sim-keys`): the real
  uninstall from the new page, a real site removal through the controller, the
  version button against a real update check and Narrator / NVDA on the new pages
  were not tried on the running app. No download percentage (no field in `g_ui`).
- Ayrıntılar (U3c, section 3): the scrolling page is not drawn in Figma; the
  `--ui-preview` shots are the reference (scenarios details-many,
  details-notices-many, details-long-net, details-unknown; `--scroll N|end`).
  Checked only through `--ui-preview` (layout report, cached vs uncached frames,
  `--sim-keys`): a real mouse wheel, tooltip hover, Narrator / NVDA reading the
  mirrors while scrolled, and moving the window between monitors of different DPI
  were not tried on the running app. The scroll is instant (no animation); there is
  no draggable scroll bar (the indicator only shows the position). The
  accessible-description property does not exist for the STATIC mirrors: the DNS
  address and the method's reason are in the mirror text itself and the tooltip.
- The motion sheet's mini frames are scaled copies drawn by hand; the page-push
  minis follow the new home layout, the other rows show components only.
- Variables carry no code syntax (Figma offers only WEB/ANDROID/iOS; the C name rule
  is in section 1).
- Text in Figma is Inter, not Segoe UI.

## 14. Self-critique (impeccable criteria)

- **Hierarchy / one question:** strong. One glyph, one headline, one action. The
  primary button now means "you must act", which fixes the red-CTA problem.
- **Emptiness at 520:** the band under the action slot reads as unused space in
  calm states. Acceptable for an Operate-mode utility, but it is the weakest visual
  moment; the fixed notice slot is what justifies it.
- **Paused discoverability:** solved by decision 16.4 (primary "Devam et" in the
  action slot as well as the footer toggle).
- **Brand:** the window is very neutral; brand lives only in the red mark, now a
  neutral notched shield without the white tick (decision 16.12).
- **Notices:** one line is tight (about 34 characters with an action); copy must be
  written to that.
- **Ayrıntılar:** clean. The method chooser "Otomatik" got a 16 px chevron-down
  (accent) after a first review showed no menu affordance; the technical counters
  left the page (decision 16.11): they were then only in the `--selftest` log
  lines; U3d added them to the diagnostic report ("Sayaçlar", decision 24). Built in U3c (decision 16.23)
  as one scrolling page; the chevron numbers of the first draft (button to 368,
  chevron at 362) did not add up and were replaced by one control right-aligned to
  384 (8 + label + 4 + 16 + 8).
- **Spacing:** the 9 px gap between the action slot and the notice is tight; to be
  judged on real renders in U3b (decision 16.16).
- **Figma fidelity:** Inter vs Segoe UI and Figma's anti-aliasing differ from GDI;
  every layout number must be re-checked in `--ui-preview` at 100-200 %.
- **Motion:** restrained and specified per rectangle; the only flourish is the ring
  completing. Not verified in motion (Figma frames are static).

## 15. Open questions for the owner

All five are answered by section 16 (decisions 4, 3, 12, 13 and 10/17); kept as
asked.

1. Paused: keep the action slot empty and resume only through the footer's accent
   "Devam et" (consistent place), or also show a primary "Devam et" in the action
   slot (more discoverable, but two controls doing the same thing)?
2. The managed-network sentence fixed by the plan is 103 characters (limit 90). Keep
   it, or shorten to "Okul ya da kurum ağı bağlantıları denetliyor olabilir.
   TurkishDPI bu ağa dokunmaz." (82)?
3. Brand mark: keep the white tick inside the red shield, or use a neutral cut so it
   cannot be read as the "ok" status next to an error ring?
4. Standby headline "Engel görünmüyor" - acceptable, or prefer "Gerek görülmedi"?
5. Window height: confirm 520 (sub-pages without scrolling, ~9 px spare at
   1366 x 768 / 125 %) over 460.

## 16. Decisions after the design critique (2026-12-06)

An independent critique (Nielsen 28/40; the visuals were judged good, the state
logic and wording weak) was run on the Figma file. On 2026-12-06 (package U3a) the
earlier sections of this file and the Figma file were brought in line with these
decisions; read sections 1-14 as they stand. This section is kept as the record
of why. The owner has not confirmed the decisions: they are the organiser's
defaults.

1. **No "Duraklat" when nothing runs.** Footer-left is hidden in managed-network,
   error-driver, error-antivirus, error-no-method and conflict (section 2.2 rules).
2. **"Koruma" means one thing.** "Koruma açık" stays the status headline. The
   payment setting is renamed everywhere: switch row "Banka sitelerine dokunma"
   (on by default), merged with the "Dokunulmayacak siteler" row into one row whose
   caption is "Banka ve ödeme siteleri değiştirilmeden geçer."; the warn notice
   becomes "Banka siteleri korunmuyor." + action "Aç". The ini key
   `PaymentProtection` and the engine option keep their names.
3. **Managed network is its own state, not "broken".** Own glyph (shield with a
   slash, warn tone; never the grey minus of standby), headline "Bu ağda kapalı",
   sub-line "Okul ya da kurum ağı bağlantıları denetliyor olabilir. TurkishDPI bu
   ağda kapalı kalır." (87 characters, inside the 90 limit). Changed before the
   3.0.0 release to "Bu ağ ya da bilgisayardaki bir güvenlik/filtre programı
   bağlantıları denetliyor olabilir." (89): an HTTPS-filtering program on this PC
   whose root is not in the vendor table gives the same verdict, so the text no
   longer blames the network alone; the "Yine de çalıştır" confirmation, the
   balloon and the site-check card say the same.
4. **Paused:** primary "Devam et" in the action slot plus the footer toggle;
   "1 saat duraklat" stays tray-only. Timed sub-line: "Saat {ss:dd} olunca
   kendiliğinden devam eder."
5. **Ayarlar gets its one-line captions back** (12/16, tertiary) under every switch
   row; rows are 56 px. "Günlüğü aç" moves to Ayrıntılar. "Kaldır…" leaves the
   footer and becomes the last list row; the footer holds only "Çıkış".
6. **Balanced two-line wrapping** for headline sub-lines, done in code (measure,
   then break at the space nearest the middle); never `DT_WORDBREAK` alone, never a
   single word on the last line.
7. **Site kontrolü:** after "Bu engel aşılamıyor" the field is focused and selected
   and one neutral line follows ("Başka bir siteyi deneyebilirsiniz."); "İptal" on
   the searching card is a 32 px text button at the card's right edge.
8. **Status glyph:** stroke 4 px (was 3) for the tick/cross/minus; the busy track
   uses `border.control` at a contrast of at least 2:1 against the background
   (tokens_check gets this pair). The ring stays a circle in 3.0.0; drawing it as
   the brand's shield outline is noted as an option for the owner, not done.
9. **Motion:** 16 ms timer; page change is a crossfade of cached bitmaps, no slide;
   add two transitions to the table in U3a: busy -> warn/error glyph (ring fades to
   the state colour, mark fades in, 240 ms) and notice reflow when the count
   changes (no movement: old notice fades out, new one fades in).
10. **Layout:** the status group moves down 20 px (exact numbers in decision 16);
    the notice slot is anchored just above the footer. Window stays 400 x 520.
11. **Targets:** "{n} bildirim daha ›" is 14 px text with a 40 px target; the
    notice close button is 32 x 32. The counters line in Ayrıntılar (it said
    "paket" and "HTTPS") leaves the page; the counters were then only in the
    `--selftest` log lines; U3d added them to the diagnostic report (decision
    24).
12. **Brand mark:** neutral cut (the notched shield of 2.1), no white tick, so it
    never reads as "ok" beside an error ring.
13. **Kept:** standby headline "Engel görünmüyor".
14. **Engineering notes for U3b:** pixel-snap 1 px borders and the ring at 125 %
    (`PixelOffsetModeHalf`); request "Segoe UI Variable Display" by exact family
    name with "Segoe UI" as the fallback; keep the work-area clamp; the Windows
    "Text size" setting is honoured only through the DPI path in 3.0.0 (stated as a
    known limit).
15. **Managed network action:** the action slot holds the secondary button "Yine
    de çalıştır" (not "Raporu kopyala"). 2.2.0 already ships this override: it asks
    for confirmation, then the engine runs on this network and the choice is
    remembered per network. A wrong verdict at home is the costly failure, so the
    way out must be on the screen. The diagnostic report stays reachable from
    Ayarlar ("Tanı raporu" row -> "Göster").
16. **Decision 10 corrected:** the shift is +20 px: glyph y 92, headline 212,
    sub-line 254, action 326, notice slot 375-423, link band 423-463. The phrase
    "glyph centre near 40 % of the client height" was wrong (the centre is at 140,
    27 %) and is removed. The 9 px gap between action and notice is accepted for
    now and is to be judged on real renders in U3b.
17. **The 460 px height is dropped:** the window is 400 x 520 only. The 460 frames
    stay in Figma as an archive (`archive home/dark/460/*`) and are not maintained.

18. **Notice priority and the list on Ayrıntılar (U3b review, round 1).** Home
    shows one notice, chosen in this order: the update (running, ready "Şimdi
    kur", failed "Yeniden dene", rolled back "{tag} kurulamadı", package incomplete "{tag} dosyası eksik";
    a running update is always the one shown, the 2.x rule), the proxy repair
    ("Onar"), the other bypass tool, the one-time notes, and "Banka siteleri
    korunmuyor." last - a lasting choice the user made must not hide something
    that needs doing. "{n} bildirim daha ›" opens Ayrıntılar, which lists every
    current notice at its top, each row with its text and its own action (the
    same command as home's), reachable with Tab and mirrored for screen readers.
    Every notice text is one line with an end ellipsis, never two lines.
19. **The conflict question stays the controller's message box.** Home shows
    "Çakışan program var" with one secondary button, "Soruyu göster", which brings
    that box to the front. The box is found through the window handle the
    controller records when it creates it (a CBT hook on the asking thread), never
    by its title (any process can copy a title); while no such box exists the
    button is not shown. No "Diğer programı durdur" and no second button: stopping
    a service is the box's own Yes/No, asked by the code that does it.
20. **"Site kontrolü" on Ayrıntılar in every state**, as a ListRow nav row at the
    bottom of the page, in addition to home's action slot (active, standby) and
    Ctrl+K - the states whose action slot holds something else (errors, paused,
    busy) still reach it with the mouse.
21. **Driver-error rows by code.** "eksik ya da bozuk … yeniden indirmek" and the
    download question only for 2, 126, 193 and 1006 (missing or wrong files);
    1275 and 1920 are the antivirus row; every other code (5 no rights, 577
    signature, 1753 BFE off, unknown codes) shows the controller's own text for
    it with no download offer, because a new download would not help.
22. **On show the focus goes to "Ayrıntılar".** The window can be shown by a
    tray message, and WM_TRAY is let through UIPI so any program can post it: a
    forged message must never leave the focus on an action (Duraklat, Yeniden
    dene, Şimdi kur, a switch) that a following Enter or Space would trigger.
    "Ayrıntılar" only opens a page.
23. **Ayrıntılar is one scrolling page (U3c, the owner's decisions).** Fixed: the
    app bar, "Site kontrolü" (12, 423), the footer divider (463) and "Günlüğü aç"
    (16, 476; external icon, opens the log). Everything between 52 and 421 scrolls
    as one content area: the notice rows, the info rows (Ağ, Yöntem, Hız, DNS,
    Öğrenilen), a divider, "Test siteleri" with "Yeniden tara", every site row.
    "… ve {k} site daha" and "Test siteleri ({n})" are gone, and so are the "Mod"
    row (the method control in the Yöntem row says "Otomatik" / "Elle") and the
    counters line (decision 16.11). Note (U3c review): the diagnostic report
    did not carry the engine counters; closed in U3d (decision 24): the report
    has a "Sayaçlar" section.
    Ağ shows the network's name as Windows names the interface (`g_ui.network`,
    e.g. "Wi-Fi"), two lines then a middle ellipsis, "—" when unknown; no new state
    field. Hız gets a word (iyi < 250 ms, orta 250-600, yavaş > 600); DNS shows the
    server's name and time, the address and mode only in tooltip and mirror.
    Scrolling: wheel, Tab brings a control into view, Page Up / Page Down / Home /
    End with the focus in the content, a thin position indicator only on overflow,
    no scroll animation. The arithmetic is pure C (`uidetails.c`, unit tested);
    controls are moved with the content and clipped with a window region so a
    hidden part takes no clicks. Notice rows keep their pitch of 36 (the page
    scrolls, nothing is squeezed); their icon is centred on x 40 and their text
    starts at 56, as built in U3b (the earlier "icon at 40" meant the centre).
24. **Ayarlar, Sitelerim and the Kaldır confirmation (U3d).**
    - Ayarlar is section 4's table. Left out of the 2.x page on purpose: the
      "Otomatik yöntem seçimi" switch (the method control on Ayrıntılar does it),
      "Günlüğü aç" (on Ayrıntılar), "Gelişmiş: ayar dosyasını aç" (section 4),
      "GitHub sayfası" (not in this spec; the licence line and the last check are
      in the version row's mirror).
    - The version row's button follows the update state (section 4 table) and
      runs the same command as home's update notice: "Denetle" asks for a check,
      "Güncelle" / "Şimdi kur" install, "Yeniden dene" checks again. Busy, it
      is inert but keeps its focus; a press runs only the action it showed
      (review round 1).
    - Sitelerim removes on one click with no confirmation, through
      `post_site_remove`; the row stays (disabled, "kaldırılıyor…") until the
      controller has removed it; a row whose site moved under the pointer
      ignores clicks for one double-click time; the focus follows its site
      (section 4.1). The page never scrolls (8 rows at most fit).
    - Uninstall is a page, not a message box: honest about what is deleted and
      what stays, "Vazgeç" (focused on entry) and a destructive "Kaldır" (new
      `button.danger.*` tokens, both themes; high contrast uses ButtonFace /
      Highlight / ButtonText). It is the only confirmation; "Kaldır" runs the
      uninstall at once, armed only after the page has been fully shown for one
      double-click time (painted disabled until then, section 4.2). The 2.x box
      (which still named GoodbyeDPI) is gone.
    - Backspace is back on pushed pages (section 7).
    - A control acts only on its own page, visible and enabled (section 7).
    - The four removed rows keep their control numbers as retired ids
      (`ID_RETIRED_211/215/216/218` in uictl.h, never dispatched), so every
      later id keeps its number (`--focus` / `--press` offsets, smoke's
      CLICK<id> cases). The new controls are 400-412.
    - The diagnostic report gets a "Sayaçlar" section after "Motor": paket,
      https, http, dns, each as a bucket ("0", "1-99", "100-999", "1 bin-10
      bin", "10 bin-100 bin", "100 bin-1 milyon", ">1 milyon"), "bilinmiyor"
      while the engine is not running or has not sent its first STATS line yet
      (`g_ui.st_known`) - never an exact count (privacy rule of the report: no
      number with 5 or more digits). No payment pass-through counter: even as a
      bucket it would tell whoever receives the report that bank or payment
      sites were used.

25. **Site kontrolü and the tray (U3e).** The page is built as section 5 says,
    with these additions. Every controller outcome is an `SR_*` code in
    `g_ui.site_code` (with the verdict, the search step i / n, a sequence number
    and the host); `uisite.c` maps it to the card (pure, unit tested) and outcomes
    the table does not name take the nearest card kind (section 5, second table).
    The field is checked in the UI before anything is posted (empty / not a name /
    too long), so nothing is sent that the controller would refuse. "İptal", Esc
    and back cancel a busy search with a new command, `CMD_SITE_CANCEL`: the card
    is removed at once and stays removed until the controller has finished (a
    sequence number guards against a late "searching" line); a queued test is
    skipped, a running one interrupted, nothing is recorded. The cue "örnek:
    discord.com" is painted by the window in `text.tertiary` (EM_SETCUEBANNER
    draws in the system's grey, which does not follow the theme's tokens); the
    field's frame (border, hover, focus, error) is painted by the window around a
    borderless EDIT, and a click on the frame focuses the field. The technical
    verdict reaches screen readers as the card mirror's accessible description
    (UI Automation's FullDescription through IAccPropServices, ole32 loaded from
    System32 at run time). Card motion: in 200 ms; a changed card 100 ms out +
    150 ms in; removal instant; the bar moves on the motion clock; reduced motion
    swaps at once. The sentence wraps with home's balanced two-line rule.
    Tray: the menu is built from a pure model (`traypolicy.h`
    `tray_menu_items`, tested in tray_test.c) that follows home's footer; the
    2.x header line, "Yeniden tara" and "Güncellemeleri denetle" are no longer in
    the menu (they are on Ayrıntılar and Ayarlar). The safety rules are unchanged
    (letters do nothing, WM_TRAY only on our icon, never re-entered while a menu is
    open). The tooltip is "TurkishDPI · {home headline} · {network or pause
    deadline}".

26. **Focus robustness and visual polish (U3f).** Where the spec was silent the
    build decides as follows; the design file follows the build.
    - **Wanted focus.** Every focus move the app makes by itself (a page opened,
      a control that went away, Sitelerim's hand-on, the field after a blocked
      result, Ayrıntılar' hand-on, the shown window) names its target
      (`focus_want` in ui.c). It runs at once while the window is active (its
      thread's active window, shown, not minimized - not the foreground test:
      a UI Automation Invoke on a window behind others runs it, and SetFocus
      never takes the foreground); otherwise it waits for the next activation
      and then overrides the remembered focus. It never activates the window or
      brings it forward, and it waits while a control or the window itself
      holds the mouse (capture, pushed, a press giving the focus; the window's
      move / size loop and a menu's loop): the button-up, the capture change or
      the loop's end runs it. A target that is no longer shown and enabled is
      dropped: the focus stays where it is if that is a shown control, else the
      page's safe control gets it. A want expires when its page is left, and
      is dropped when the user moves the focus himself meanwhile (mouse, Tab, a
      screen reader's SetFocus while the window is active). Section 7's Site kontrolü
      rule therefore reads: a blocked / certificate result that arrives while
      the window is not active selects the field on the next activation, unless
      the field's text was edited after the check was posted.
    - **Focus cues.** A page opened from the keyboard (Enter, Space, Esc,
      Backspace, Alt+Left, Ctrl+K / Ctrl+,, BM_CLICK - a screen reader's
      Invoke) shows the focus ring on its first control; one opened by a mouse
      click hides it (WM_CHANGEUISTATE), unless Windows keeps the cues always
      on. Pages opened by the app (tray menu, preview) leave the cues as they are.
    - **`--sim-keys`** simulates the activation (DEACT / ACT run the same code
      as WM_ACTIVATE): the real one (another window in front) has no effect on
      a sim, and a focus it took is given back, so the sims give the same lines
      whichever window is in the foreground; a want runs only where the app
      itself runs it. DRAG / DROP and MENU / UNMENU hold and release the
      window's own capture (move loop, menu loop). Each line ends with
      `cues=on|off|always`.
    - **Button labels.** Table 1 is the rule: filled buttons (primary, danger)
      and notice actions use `type.body-strong` (600), secondary and text buttons
      `type.body` (400). Weight 600 is now really semibold: GDI maps 600 on the
      "Segoe UI" / "Segoe UI Variable" families to Bold, so the app asks for the
      "... Semibold" family (this also makes the display headline and the titles
      semibold, as the tokens say). The design file's semibold secondary buttons
      follow the build (regular).
    - **Icon buttons.** Every IconButton draws a 20 px icon (`size.icon.md`,
      stroke `size.icon.stroke-regular`) in its 32 px visual / 40 px hit area:
      back, gear and Sitelerim's trash (was 16). Back and gear use
      `text.primary`; the trash uses `text.secondary`: it is a quiet row action,
      and `text.primary` would compete with the site name beside it (section 6.2's
      table says so). Row status icons (not buttons) stay 16.
    - **Whole-pixel strokes.** Borders and the focus ring cover whole device
      pixel rows: width = logical width × scale, rounded down, at least 1 (1 px
      borders: 1/1/1/2 device px at 100/125/150/200 %; the 2 px ring and the
      field's 2 px focus border 2/2/3/4). A 1 px border becoming 2 device px at
      200 % is intended: it is the exact double of 100 %, as every other length
      at 200 %. The ring's outer edge stays 4 logical px
      (rounded) outside the control, so the gap is the rest: 2/3/3/4. Fills cover
      exactly their rectangle (no half-covered edge pixel). This applies to every
      shape drawn with `fill_round`: buttons, cards, notices, the field, switch
      tracks, progress bars, scroll indicator.
    - "Kontrol et" is named "Kontrol et, bekleyin" while a check runs (inert, drawn
      disabled), as Ayarlar' busy version button.
    - **Notice texts.** A notice's text (home's notice and Ayrıntılar' notice
      rows) stays on one line when it fits beside its action (or close button);
      otherwise it takes two lines broken at the space nearest the middle, and
      only a text longer than two lines ends at a word with "…" (`uh_notice_fit`
      in uihome.c; the Turkish text is never shortened otherwise). The width is
      the device px of the text's rectangle at the current scale less 2 (each
      edge rounded as the rectangle is), so a text measured to fit is never
      clipped at 125/150 %. Home's notice keeps its 48 px; the two lines (2 ×
      `type.body.line`) are centred in it. An Ayrıntılar row with two lines is
      48 high instead of 32 (its action button takes the row's height); the rows
      below move down, 4 apart as before. Preview scenarios `notice-upd-saved`,
      `-upd-verify`, `-upd-start`, `-upd-install`, `-upd-generic`,
      `-proxy-managed`, `-rival-warp`, `-rival-winws` show every notice text that
      no other scenario shows.
    - Preview scenarios `site-too-long` ("Adres çok uzun.") and `site-typed` (a
      name typed, no result yet).
27. **Window defects (U3g).** Where the spec was silent the build follows these:
    - **A hidden or minimized window takes no input.** While the window is
      hidden to the tray or minimized nothing of it runs: `do_click` refuses
      every control (whatever reached it: a key while the hidden window kept
      the foreground after its tray menu, BM_CLICK / UI Automation's Invoke, a
      queued click), the keyboard shortcuts (Esc, Backspace, Alt+Left, Ctrl+K,
      Ctrl+,, F5) do nothing, the site box does not start a check, and an
      activation gives no control the focus (a focus a control had is
      dropped; the page's focus is given on the next activation of the shown
      window). There are no exceptions: the tray menu's items are commands,
      not clicks, and a second start shows the window. After the tray menu
      closes without a choice while the window is hidden, the foreground goes
      back to the taskbar (only if the hidden window still holds it), so typed
      keys do not land in an invisible window.
    - **Tray clicks.** A single click toggles the window as before (shown and
      in front: hide; otherwise show). A double click only ever shows it
      (never hides), and a hide that comes within one double-click time of a
      show made by a tray click is ignored, so the two clicks of a double
      click do not show and hide it again (`tray_toggle_action` in
      traypolicy.h; tray_test covers every start state: hidden, in front,
      behind another window, minimized, never shown yet).
    - **Kaldır confirmation and hiding.** The confirmation page does not
      survive a hide: hiding the window on it (close button, tray) goes back
      to Ayarlar (shown again, the focus starts on that page's safe control);
      decision 26). Every show and every restore from
      minimized re-arms "Kaldır" (one double-click time from that moment,
      section 4.2), so a click that shows or restores the window cannot
      confirm. Until it is armed its accessible name is "Kaldır, bekleyin" (as
      "Kontrol et, bekleyin").
    - **A held control runs what it showed at the press.** Home's action
      slots record the action at button-down (mouse) or Space-down; if the
      slot shows another action at the release (the state changed while it
      was held) nothing runs. Sitelerim's trash records the site of its row at
      the press and removes only that site; if the row shows another site at
      the release nothing is removed. Painting never changes state: the
      Sitelerim pending entries expire in the view update, not in paint.
    - **The update note's hold.** The one-time "Sürüm x yüklendi" note's hold
      pauses while another page is shown (Ayrıntılar lists the same note as a
      row) and runs on for the time it had left back on home. Hidden or
      minimized it starts again from the beginning (as before); the first click
      into the window still ends it.
    - **The page stack.** A page opened by a control of the current page is
      pushed on top of it, and an older entry of the same page leaves the
      stack: back always returns to the page (and the control) that opened it -
      "Site ekle…" on Sitelerim reached through home > Ayrıntılar > Site
      kontrolü > Ctrl+, > Sitelerim comes back to Sitelerim. A keyboard
      shortcut (Ctrl+K, Ctrl+,) and the tray's "Bir siteyi kontrol et…" go back
      down to the page when it is already below (as before). Every page is on
      the stack at most once; an exhaustive walk of every control and shortcut
      from home (22 reachable states) reaches at most 4 pages below the current
      one (the deepest: home > Ayrıntılar > Ayarlar > Kaldır with Site
      kontrolü opened by Ctrl+K on top), so the 4-entry stack never refuses a
      push.
    - **The crossfade overlay** (the picture shown for 200 ms during a page
      change) is marked invisible and off-screen for assistive technology
      (Dynamic Annotation of its MSAA state), so UI Automation reports it as
      off-screen and screen readers skip it; it stays in the raw tree.
    - **oleacc.dll** (Dynamic Annotation, decision 25) is loaded from System32
      and its class factory comes from its own `DllGetClassObject`; the service
      is no longer created through the registry (CoCreateInstance), whose
      per-user part an unprivileged process can write. Checked on Windows 11
      only (x64 and x86); Windows 7/8.1 not checked.
    - **Text breaks.** A line never begins with a space: a run of spaces is
      broken at its last space (the others end the line before and count in
      its width). A first word longer than the output buffer is cut there, never
      between the halves of a surrogate pair. Ayrıntılar' notice rows draw the
      one-or-two-line decision their height was laid out for.
    - **`--sim-keys`:** `HIDE` (as the close button), `HIDEF` (hidden, the
      window keeps the foreground as after the tray menu), `MIN`, `SHOW`,
      `RESTORE`; while hidden, keys go to the window itself (as Windows sends
      them to an active window without a focus). `MOUSEX<id>=<scenario>`
      presses the control, switches to the scenario while it is held and
      releases it (`press: STALE ...` when the press no longer matches). Lines
      add ` win=hidden|min` and ` note=held|paused|waiting|gone`. DRAG / MENU
      hold the mouse only in the simulation (no real capture of the
      desktop's mouse); DROP / UNMENU deliver the capture's end themselves.
      Preview scenario `mysites-4` (`mysites-5` without pastebin.com).
28. **DPI changes and the report window's modal loop (U3h).** Where the spec
    was silent the build follows these:
    - **Tray icon frame.** The icon's frame is the small-icon size of the
      notification area's DPI (the taskbar's), asked on every tray update and
      on the main window's WM_DPICHANGED / WM_DISPLAYCHANGE, and the icon is
      replaced (NIM_MODIFY) when it changes: 16 px at 100 %, 24 at 150 %, 32
      at 200 %. Before Windows 10 1607 the system small-icon size stays.
    - **"Tanı raporu" follows its own DPI.** It opens at the main window's
      scale; on its own WM_DPICHANGED its fonts, controls and size are made
      again for the new DPI (no drift back and forth).
    - **While the report is open** (its loop runs everything that arrives):
      a tray click, the tray menu's "Aç" or "Bir siteyi kontrol et…" and a
      second start bring the report to the front - no page opens behind it
      and the disabled main window is never left in front; after the tray
      menu closes the report gets the foreground back. A second report only
      replaces the text (never two windows). An exit request closes the
      report first and then exits.
    - **`--sim-keys DPI<percent>`** sends WM_DPICHANGED through the real
      handler and logs scale, client size and tray frame; **`--sim-report`**
      runs the report's DPI changes and the requests above inside its modal
      loop.

29. **A failed engine start explains itself (2026-12-08).** When the app
    cannot create the engine process (`ENGINE_ERR_SPAWN`, `g_ui.app_err` 1 -
    typically an antivirus holding TurkishDPI.exe), home shows the row
    error-engine-start: "Koruma başlatılamadı" (the site check's title for the
    same case), the controller's text with the Windows error code and the
    antivirus hint, "Yeniden dene", and Duraklat while a retry is scheduled.
    Why: 2.1.0 showed this text on the home screen; until now 3.0 showed the
    generic "Koruma beklenmedik biçimde kapandı." (wrong: the engine never
    ran), and the text reached the user only in a balloon once per error code
    and in the log. The tray tooltip and the screen-reader mirror follow the
    headline and sub-line as in every other state. "Motor sürekli kapanıyor"
    and "Başlatılamadı" after three refused starts stay error-engine.

Open questions 1-5 of section 15 are answered by decisions 4, 3, 12, 13 and 10/17.
Not reviewed by the critic (Figma rate limit): tray icons and menus, the motion
sheet, the component state tables (focus rings), every 460 frame, and at full size
scanning-determinate, first-run, clock-wrong, error-antivirus, error-engine,
error-no-method, updated, payment-off. There are no high-contrast or 125-200 %
frames in the file.
