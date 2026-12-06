> Araştırma raporu (2026-12-06, salt okuma yapan bir ajan tarafından yazıldı). Plan: docs/GELISTIRME-PLANI-V3.md. İçindeki [E] işaretli sayılar tahmindir.

# TurkishDPI v3: design direction

**How this was done.** Nothing tracked in the repo changed (`git status` is clean). I built the app with llvm-mingw into `build/ui-study/x64/`, which git ignores. I took 18 `--ui-preview` screenshots and viewed every one: 14 states on the status page, the details and settings pages, 200% scale, and black high contrast. They are in `C:\Users\sallanankedi\Desktop\TurkishDPI\.claude\worktrees\integration\build\ui-study\png\`.

To get real numbers for the GDI vs Direct2D choice, I wrote a small test program and ran it: `build\ui-study\d2dprobe.c`, untracked.

`tools/bmp_to_png.py` needs Pillow, which isn't installed. I converted with ffmpeg instead, using `-pix_fmt rgb24`. Without that flag GDI text comes out with alpha 0 and the shots look blank and white.

**Skills used:** impeccable (critique criteria: Nielsen scores, cognitive load, personas), make-interfaces-feel-better, transitions-dev and transitions-polish (motion tokens, open/close rules).
- I applied the impeccable critique only as criteria. I did not run its full flow: it was one pass in a single context, with no second reviewer and no saved snapshot.
- Its automated checker only reads web markup, so it can't read `ui.c`.
- Impeccable says a newer version (v4.13.2) is available. I did not update it.

**Not looked at:**
- Hover, pressed and focus states live
- 125% and 150% scale
- The tray icon on a real taskbar, balloon notifications, the native menus
- The conflict and uninstall message boxes
- Windows 7
- The details page with 8 sites (only the committed old screenshot)
- Figma (no access)
- The Rust toolkits: their numbers below are estimates, not measured

---

## 1. Critique of the current UI (v2.1.0)

**First impression.** It's a calm dark window with one big ring, a headline, a two-line card and one button. It answers "am I protected?" in about a second, which is good. But the most prominent part has hidden behaviour, the details page leaks the engineering, and red plays two opposite roles.

**Scores (Nielsen heuristics):** 23/40, in the "acceptable" band.

| Area | Score |
|---|---|
| Status visibility | 3 |
| Plain language | 2 |
| User control | 3 |
| Consistency | 2 |
| Error prevention | 3 |
| Recognition over recall | 2 |
| Efficiency | 2 |
| Minimalism | 2 |
| Error recovery | 2 |
| Help | 2 |

**What works:**
- Each state has its own glyph (✓ ! ✕ ‖ wifi-off shield), so state is never shown by colour alone.
- The window size is fixed.
- The accessibility work is solid: owner-drawn native BUTTONs, STATIC text mirrors for screen readers, UIA notifications loaded only when a screen reader is present, and a real high-contrast palette (the black HC screenshot is clean).
- A hidden window costs nothing. I measured the preview window at 13.5 MB working set and 3.4 MB private.

### Top 10 problems, by impact on users

1. **The biggest element has a hidden action.** The 120 px ring is the pause button, with no visible label (only a tooltip and the accessible name). The only visible button in the active state, "Bir site açılmıyor mu?", jumps to another tab. In the paused screenshot, resuming is a different control (the red "Korumayı aç" at y≈458), not the ring that paused it. Users can't form a model of "where do I turn it on and off".
2. **Red means both "press me" and "broken".** Primary buttons use #C81E2E: "Korumayı aç" when paused, "Kontrol et" on the details page. The error ring is #F87171 and the brand shield is red. On error-driver, a red ✕ sits a few centimetres from red buttons elsewhere. For a tool whose whole pitch is trust, a red call-to-action reads as alarm.
3. **The tabs compete with the status.** Durum / Ayrıntılar / Ayarlar is the first thing at the top, three equal items. That puts "Ayrıntılar", a power-user page of DNS IPs and TCP+TLS numbers, at the same rank as the answer to "am I protected".
4. **The details page is a jargon dump with broken layout.**
   - The method name is truncated: "TLS kaydı bölme (Supero…", squeezed next to "Değiştir ▾".
   - The rows are full of internals: "Hibrit · 208.67.222.222 · 42 ms", "TCP+TLS ortalaması", "18432 paket · 812 HTTPS · 37 HTTP · 655 DNS · 6 ödeme atlandı".
   - About 110 px of empty space (y≈380–490), then the counters jammed against the bottom edge.
   - The design system's own banned-words list (DNS, SNI, TLS, TCP, packet, IP) is broken on this page.
5. **The site-check answer is the quietest thing in its own flow.** The result is 12 px grey caption text, one line, truncated. The wording is engineer-speak: "✗ x: IP engeli ya da sunucu kapalı – DPI ile aşılamaz", "SNI/TLS engeli – çözüm aranıyor…". It says "profil" while every other screen says "Yöntem". The ✓/✗ marks are baked into the strings (app.c:1305–1386).
6. **Errors explain badly and act far away.**
   - error-driver: three body lines naming "WinDivert64.sys" and "Zip'teki", then a ~90 px gap, then "Nasıl düzeltilir?".
   - error-noprofile: the generic headline "Çalışamıyor" plus "Günlük dosyasına bakın", which sends a normal user to a log file.
   - "Profil" appears again.
7. **The waiting-for-a-decision state looks like work in progress.** The conflict screenshot shows a spinning ring and "Hazırlanıyor…" while the app is actually blocked on a MessageBox in another window ("Açılan soruyu yanıtlayın"). A spinner here says "wait", when the truth is "you must act".
8. **Weak labels and invisible structure.**
   - Card labels "Ağ", "Hız", "İlerleme" are 12 px semibold in text-3 colour.
   - At 12 px the dot on "İ" disappears, so "İlerleme" reads as "ilerleme" in the screenshots.
   - The card surface vs. background is 1.11:1 and the card border vs. card is 1.26:1, so the structure is close to invisible.
   - A card holding two rows doesn't earn a card.
9. **The footer contradicts the screen.** "✓ Ödeme koruması açık · 100+ banka…" with a green tick is on every status screen, including under the red ✕ of error-driver and under "İnternet yok". It's a second status competing with the main one. It reports a default, not an exception.
10. **The settings page is flat and mixes priorities.**
    - Four identical blue switches.
    - A 2×2 link grid mixing help (Antivirüs yardımı), developer tools ("Gelişmiş ayarlar" opens the ini in Notepad) and an external link (GitHub).
    - A permanent paragraph about uninstalling, with the red-text "Kaldır ve temizle…" at the same level as "Çıkış".
    - "Güncellemeler henüz denetlenmedi" as a grey footnote.

**Smaller issues:**
- Scanning shows progress three times at once: arcs spinning at 20 fps, "3/10" inside the ring, and a bar with "3 / 10" in the card.
- The banner's "+2 Onar →" chip has no explanation.
- "Hazırlanıyor…" is used for scanning, starting and conflict alike.
- The "updated" scenario looks identical to "active" in the window. I could not see where the "updated" confirmation appears (probably only a balloon).
- Tray menu: "Yeniden tara" and "Güncellemeleri denetle" are maintenance items in a menu that should hold three things.

**Persona checks:**
- **Jordan (first-timer):** won't find pause (hidden on the ring), and is sent to a log file on error.
- **Sam (screen reader):** well served today. Keep the HWND-based accessibility in any rewrite.
- **Alex (power user):** keyboard shortcuts exist only through Tab/Space. Escape doesn't go back, and there's no shortcut for the site check.

---

## 2. Information architecture for v3

**Main screen principle.** One question ("Korunuyor muyum, çalışıyor mu?"), one status, and **one action slot** whose content depends on the state. A primary (filled) button appears only when the user has to act. The main screen shows exceptions, not defaults: payment protection appears only when it is off, updates only when they need the user.

### Layout options (both 400×520 client area)

**Option 1: Home plus pushed sub-pages (RECOMMENDED)**
```
 0 ┌──────────────────────────────────────┐
   │ [shield] TurkishDPI              [⚙] │ 48  app bar; gear = "Ayarlar" (name + tooltip)
48 │                                      │
   │              ╭──────╮               │ status glyph 96, ring 3 px (indicator, NOT a button)
   │              │  ✓   │               │
   │              ╰──────╯               │
236│            Koruma açık               │ display 26/34
272│      Engelli siteler açılıyor.       │ body 14/20 secondary, ≤2 lines
320│ Ev Wi-Fi · 149 ms        Ayrıntılar ›│ context row 40, the whole row clickable
368│ [        Bir site açılmıyor mu?     ]│ ACTION SLOT 40: secondary normally, primary when action is required
424│ (notice slot 48: one notice, never moves anything) │
472│ [‖ Duraklat]                         │ quiet text button, footer 48
520└──────────────────────────────────────┘
```
- Ayrıntılar, Ayarlar and Site kontrolü are pushed pages with a "‹" back button. Escape and Alt+← also go back.
- Pros: the status is the only top-level element; pause is visible and labelled; the site check is one click from home; no tab strip.
- Cons: Details and Settings are one click deeper; it needs back-navigation code (small).

**Option 2: Keep three tabs, restyled as underline tabs**
- Pros: least code; discoverable.
- Cons: tabs keep competing with the status; Details keeps a top-level rank it doesn't deserve; no room for a site-check page without a fourth tab.

**Pick: Option 1.**

**For the large status element, I rejected a WARP-style big power switch.** A switch shows intent (on/off), not health, and ACTIVE, PARTIAL and ERROR are all "on". The ring stays a status indicator.

### What the action slot shows in each state

| State | Action slot | Footer |
|---|---|---|
| Active | secondary "Bir site açılmıyor mu?" | Duraklat |
| Partial | primary "Yeniden dene" | Duraklat |
| Scanning / starting | empty; progress lives in the ring (determinate arc) | Duraklat |
| Standby | secondary "Bir site açılmıyor mu?" | — |
| Paused | primary "Korumayı aç" | — |
| Offline | none | — |
| Captive portal (new) | primary "Giriş sayfasını aç" | — |
| Error | primary "Nasıl düzeltilir?" or "Yeniden dene" | — |
| Conflict (new, replaces the MessageBox) | primary "{ad}'ı durdur", secondary "Çıkış" | — |

- The conflict state uses no spinner. Its glyph is "?", not a busy arc.

### Details page
- One list, no cards:
  - Ağ
  - Yöntem: human name, wraps to two lines, never truncated; the row ends in "Otomatik ▾". This absorbs the "Otomatik yöntem seçimi" switch.
  - Hız
  - DNS: the server's name ("OpenDNS · 42 ms"); the IP only in the row's tooltip and accessible name.
  - Test siteleri: rows of icon + name + "148 ms" or "engelli".
- Then "Yeniden tara" as a secondary button.
- The counters line goes last, in caption style.

### Settings page
- **Genel:** Windows açılışında başlat, Otomatik güncelle.
- **Koruma:** Ödeme koruması.
- **Yardım:** Antivirüs yardımı · Günlüğü aç · GitHub, as list rows with a "›" or external-link glyph.
- **Hakkında:** "Sürüm 2.x · Güncel" plus a "Denetle" text button.
- Bottom: "Kaldır…" opens a confirmation page or sheet, so it no longer needs a paragraph; "Çıkış" sits next to it.
- "Gelişmiş ayarlar" (the ini file) moves under Yardım as "Gelişmiş: ayar dosyasını aç".

### First run
- No wizard. Home shows scanning with a determinate arc and the line "Bu ağ için en iyi yöntem aranıyor. Bir dakika sürebilir."
- After the first success, a one-time notice appears in the notice slot: "Hazır. Pencereyi kapatabilirsiniz; TurkishDPI tepside çalışır." It carries an inline "Windows açılışında başlat" switch, the one decision that matters on first run.

### Site check (its own page)
- A text field with focus already in it, a primary "Kontrol et" button, then **one result card**: verdict glyph (24) + title in body-strong + one sentence + an optional action.

| Diagnosis | Title | Sentence | Action |
|---|---|---|---|
| ok | discord.com açılıyor | — | — |
| dns_poison / tls_block (searching) | Engel bulundu | Uygun yöntem aranıyor… (determinate progress) | İptal |
| fixed | discord.com artık açılıyor | Yöntem değişti; site izleme listesine eklendi. | — |
| ip_block | Bu site IP ile engellenmiş | TurkishDPI bu tür engeli aşamaz; bir VPN gerekir. | none (no false hope) |
| no_dns | Adres bulunamadı | Yazımı kontrol edin. | — |
| not found | Çözüm bulunamadı | Bu engel DPI yöntemleriyle aşılamıyor. | — |

- No DNS, SNI or TLS on this page. The technical verdict goes into the card's accessible description and the log.
- Rename "profil" to "yöntem" everywhere. That touches app.c strings, so it needs approval.

### Network-kind messages (new; needs signals from app.c)
- These are informational notices in the notice slot, never errors.
- **Managed network:** "Bu ağı bir kurum yönetiyor olabilir. Okul ve şirket ağlarındaki bazı engelleri TurkishDPI aşamaz."
- **Captive portal:** its own state (see the table above).
- **Home ISP:** nothing is shown.

### Automatic updates, without noise

| Update state | Where it shows |
|---|---|
| Checking / downloading | Settings › Hakkında only ("İndiriliyor… %40") |
| Staged | Settings plus a quiet footer line "Yeniden başlatınca 2.2.0" |
| Updated | One-time inline note at the next open: "2.2.0'a güncellendi" (fades after 6 s or on the first click) |
| Failed | Settings only; on home only if it failed 2+ times over 7 days or needs action ("Elle indir") |

### Empty, loading and error states
- **Empty:** "Test sitesi yok" plus how to add one through the site check.
- **Loading:** values not known yet show as "—". No skeleton placeholders.
- **Errors:** title = what happened, sentence = what to do, slot = one action. Error codes and file names only on the Details page.

### Tray
- Icon: keep the shield coloured by state. Add a shape cue that survives colour blindness and HC: ✓, busy dot, !, ×, pause bars. The icon is never animated.
- Tooltip: "TurkishDPI · Koruma açık · Ev Wi-Fi".
- Menu, top to bottom:
  - [disabled header] Koruma açık
  - **Aç** (default)
  - Duraklat / Devam et
  - Bir siteyi kontrol et…
  - ─────
  - Çıkış
- "Yeniden tara" moves to Details; "Güncellemeleri denetle" moves to Settings.

### Window size and frame
- **Keep 400×520.** 520 × 1.25 + caption ≈ 690 px, which fits a 1366×768 screen at 125%. Width 400 is needed for Turkish text length. No compact mode: the tray tooltip and menu already are the compact mode. The flyout panel was already rejected for good reasons (positioning, losing focus closes it, screen readers).
- **Light theme following Windows: yes.**
  - Windows 11 apps default to light; a dark-only window looks foreign.
  - Cost: `palette_t` already exists; add a light palette, read `AppsUseLightTheme` (HKCU, same user even when elevated), react to the "ImmersiveColorSet" setting change, switch the dark-titlebar attribute. About 150 lines. The screenshot set doubles.
  - Memory cost: none.
- **No custom window chrome and no Mica.**
  - Keep the native caption, which already gets its colour set to the background on Windows 11. Also set border colour (34) and caption text colour (36).
  - Mica needs the frame extended into the whole client area and every pixel painted with alpha. GDI text writes alpha 0, so that forces Direct2D or alpha fix-ups.
  - Mica also makes contrast depend on the wallpaper, so WCAG checks can no longer be done mechanically. Windows 10 and 7 would need a fallback anyway.
  - A custom title bar loses snap layouts, the system menu and accessible caption buttons. Gain: cosmetic. Cost: high.

---

## 3. Design system v3

All values are logical px at 96 DPI, scaled with `S()`.

### Colour tokens (contrast computed with the WCAG 2.x formula)

| Token | Dark | vs base / raised | Light | vs base / raised |
|---|---|---|---|---|
| bg.base | #101114 | — | #F6F7F9 | — |
| bg.raised (rows, fields, secondary button) | #17191E | — | #FFFFFF | — |
| bg.hover | #1F2228 | — | #EEF0F3 | — |
| bg.pressed | #262A31 | — | #E4E7EB | — |
| border.subtle (dividers, decorative) | #262A31 | 1.31 | #E1E4E8 | 1.19 |
| border.control (field, switch-off track; must be ≥3:1) | #646A75 | 3.47 / 3.23 | #80868F | 3.42 / 3.67 |
| text.primary | #EDEEF0 | 16.3 / 15.2 | #16181D | 16.6 / 17.8 |
| text.secondary | #A4A9B3 | 8.0 / 7.5 | #535963 | 6.6 / 7.1 |
| text.tertiary | #8A909B | 5.9 / 5.5 | #676D78 | 4.85 / 5.2 |
| accent (focus, links, switch-on, busy) | #5AA2FF | 7.2 / 6.7 | #0F62D6 | 5.2 / 5.6 |
| status.ok | #3DD68C | 10.1 | #0F7B45 | 5.0 |
| status.warn | #F2B93B | 10.6 | #8A5A00 | 5.5 |
| status.error | #FF7A70 | 7.4 | #C42B1C | 5.3 |
| status.idle | #9AA1AC | 7.3 | #5D6470 | 5.6 |
| button.primary.bg / fg | #EDEEF0 / #101114 | 16.3 | #16181D / #FFFFFF | 17.8 |
| switch knob on accent | #101114 | 7.2 | #FFFFFF | 5.6 |
| brand.red | #E5293A, logo and tray only | — | same | — |

- Status tints are 12% of the status colour over base. Dark: ok #152922, warn #2B2519, error #2D1E1F, busy #192230; text.primary on them ≥13:1. Light tints: text ≥13.8:1, glyph ≥4.2:1.
- **The primary button is neutral (inverse), never red.** Red exists only as the brand mark and the error status.
- **High contrast:** keep today's mapping.
  - bg / raised → Window; text → WindowText; tertiary → WindowText (no greys).
  - accent and focus → Highlight; on-highlight → HighlightText; links → HotLight; disabled → GrayText.
  - Status colours → WindowText, with the glyph carrying the meaning; no tints.
  - Primary button → ButtonFace / ButtonText with a 1 px WindowText border.

### Type
Segoe UI Variable on Windows 11 (Display cut for ≥20 px, Text cut below), Segoe UI on Windows 10 and 7.

| Style | Size / line height | Weight |
|---|---|---|
| display | 26/34 | Semibold |
| title | 16/22 | Semibold |
| body | 14/20 | Regular |
| body-strong | 14/20 | Semibold |
| caption | 12/16 | Regular |

- Five styles total. No semibold 12 px labels (they lose the dot on "İ").
- Segoe UI's default digits are already tabular, so "149 ms" doesn't jitter. Keep this font; don't switch the numbers font.

### Spacing, radii, elevation, icons, focus
- **Spacing:** 4 px base; 8 / 12 / 16 / 24 / 32. Page padding 24. Row height 40, two-line row 56. Hit targets ≥40 px tall (≥32 for text buttons inside rows).
- **Radii:** 4 (chips, progress), 8 (buttons, fields, banner), 12 (result card), full (switch, glyph ring). Concentric rule: a button inside a card with 4 px padding gets radius 8 when the card is 12.
- **Elevation:** none inside the window (flat; native menus and tooltips bring their own shadow). Separation comes from bg.raised and border.subtle.
- **Icons:** drawn with GDI+ paths, round caps and joins.
  - 1.5 px stroke at 16/20 px next to regular text, 2 px next to semibold; the large status glyph is 3 px at 96 px.
  - Set: check, cross, bang, pause, play, wifi-off, shield, spinner arc, arrow-up, gear, chevron-left/right, refresh, globe, info, external, question.
  - Outlined by default; filled only for the selected or active state.
- **Focus ring:** 2 px accent, 2 px gap in the surface colour behind it, radius = control radius + 2. In HC: Highlight.

### Components and their states
All interactive components are native BUTTONs (owner-drawn) or EDIT controls.

| Component | Size | States |
|---|---|---|
| Status glyph (indicator, not focusable) | 96 | ok / warn / busy-determinate / busy-indeterminate / idle / paused / offline / error / question |
| Status headline + sub | display + body | per state, strings below |
| Action slot button | 352×40, r8 | primary / secondary × rest / hover / pressed / focus / disabled |
| Text button | h32, r8 | rest / hover (bg.hover) / pressed / focus / disabled |
| Icon button (gear, back) | 32×32 hit 40 | same; must have a name and a tooltip |
| List row (clickable) | h40/56 | rest / hover / pressed / focus; with value, chevron or external |
| Switch | 40×20, knob 14 | off / on / indeterminate (checking) / disabled / focus |
| Text field (EDIT) | h40, r8 | rest / focus (2 px accent) / disabled / error (status.error border + message) |
| Notice | 352×48, r8, tint | info / warn / error; with or without action; "+n" replaced by "n bildirim daha › Ayrıntılar" |
| Result card | 352×auto, r12 | ok / searching / fixed / blocked / not-found |
| Progress | arc in glyph; 4 px bar r2 in site check | determinate / indeterminate |
| Inline note (one-time) | caption + close | visible / fading |

---

## 4. Motion spec

**Curves:**
- `ease-out` = cubic-bezier(0.22, 1, 0.36, 1): anything that appears or moves.
- `ease-in-out` = cubic-bezier(0.65, 0, 0.35, 1): colour and crossfade.
- `linear`: the indeterminate rotation only.

| What | Why | Duration | Curve | How (GDI) |
|---|---|---|---|---|
| Status change: ring colour + glyph | say "something changed" without a flash | 200 ms | ease-in-out | lerp ring colour; glyph crossfade = lerp glyph colour toward the background |
| Headline/sub text swap | text replaced in place | 100 ms out, 150 ms in, 4 px rise | ease-out | **fade = text colour lerped toward the solid background** (works with ClearType, no alpha needed) |
| Page push / back | spatial model: home ↔ sub-page | 200 ms both ways, 8 px horizontal offset + fade | ease-out | draw the outgoing page into the cached buffer, blit with offset |
| Switch | confirm the toggle | 150 ms knob travel + track colour, no bounce | ease-out | inside the switch's own draw handler |
| Notice in / out | appears in its fixed slot, nothing moves | 200 ms in (fade + 4 px drop), 150 ms out (fade) | ease-out | slot rectangle only |
| Determinate scan progress | progress is real | 300 ms arc sweep to the new value | ease-out | ring rectangle only |
| Indeterminate (only while no progress number is known) | alive | 1200 ms per turn, 30 fps cap | linear | ring rectangle only; capped at 60 s, then a static arc |
| Result card | answer arrives | 200 ms fade + 4 px rise | ease-out | card rectangle |
| One-time "updated" note | gentle exit | 150 ms fade after 6 s | ease-out | one-shot timer |

**Never animated:**
- Numbers (speed, counters, ms): replaced in place with tabular digits.
- Hover (instant colour), pressed state (instant fill; no scale on press, because a scaled GDI bitmap blurs ClearType text).
- Window show/hide (the window manager's own animation).
- The tray icon.
- Errors (no shake).
- Layout reflow.
- First-run entrance or stagger.

**Reduced motion:**
- When "Show animations in Windows" is off (`SPI_GETCLIENTAREAANIMATION` = FALSE, re-read on setting change), every duration becomes 0, the final state is drawn at once, and the indeterminate rotation becomes a static ¾ arc.
- High contrast implies no tints, but fades stay allowed unless reduced motion is on.

**Hidden window:**
- One animation clock checks every tick that the window is visible and not minimized.
- On hide or minimize, every animation jumps to its end state and the timer is killed.
- No animation is ever started while hidden; the next show paints the final state.

**Frame budget and CPU:**
- One `SetTimer(10 ms)` clock, running only while at least one animation is active. That gives about 64 Hz on the default 15.6 ms system tick.
- Progress is computed from the high-resolution clock, never by counting frames, so timer jitter never changes the duration. The last frame snaps exactly to the end value.
- Each frame invalidates only the union of the animated rectangles, painted from a cached static layer.
- Budget: ≤2 ms of paint per frame at 100%, ≤4 ms at 200% on the reference machine; a 200 ms transition costs ≤30 ms of CPU in total.
- The test program measured 0.09 ms per full-window GDI repaint for a simple scene, so there's ample headroom.
- Debug counters (preview only): animation start/end clock times, frame count, max and total paint µs, timers alive.

---

## 5. Rendering technology

**Measured on this machine** with `build\ui-study\d2dprobe.c`: a 400×520 window with a ring and one line of text, 120 forced repaints, two runs each.

| Option | Working set | Private | 120 repaints |
|---|---|---|---|
| GDI (current approach) | 12.7–13.3 MB | 1.9–2.0 MB | 10–11 ms |
| Direct2D + DirectWrite, hardware | 46.5–51.8 MB | **56.9–57.6 MB** | 236 ms (≈2 ms present each) |
| Direct2D, software (WARP) | 22.9–23.0 MB | 7.1–7.2 MB | 39–40 ms |
| Current preview window (GDI + GDI+, measured) | 13.5 MB | 3.4 MB | — |

My local llvm-mingw build of the exe is 801 KB; the CI GCC release build is 1.84 MB.

How each option compares:
- **GDI/GDI+ plus an animation clock (current approach):**
  - Footprint: unchanged.
  - Text: ClearType.
  - Accessibility: the current child-window approach is proven (uia_probe, NVDA/Narrator).
  - Windows 7: works. DPI and HC: already done.
  - Imports: gdiplus is already loaded from System32.
  - Effort: moderate (a ui.c re-layout, about 1.5–2.5k lines touched, plus tokens and the clock).
  - Limits: no real alpha compositing (no blur, no translucency). Colour-lerp fades cover everything in the motion spec above.
- **Direct2D + DirectWrite (+ DirectComposition), from C or from Rust via `windows-sys`:**
  - The hardware path costs about +55 MB private (GPU driver user-mode memory), which is 8× the app's total today. Rejected.
  - WARP costs about +5 MB private and +10 MB working set (app private 7 → ~12 MB) for better antialiasing and alpha text.
  - Imports: only D2D1CreateFactory, DWriteCreateFactory and DCompositionCreateDevice, resolved through `load_system_dll`, so the static import table doesn't change. Everything else is COM vtables.
  - DirectComposition is Windows 8+ and needs a D3D device. Gain: animation runs in the window manager with zero app CPU. Not worth it for animations of 150–300 ms.
  - Windows 7: D2D/DWrite yes (SP1), DComp no.
  - Effort: high (rewrite the paint layer; about +1k lines of COM code in C).
- **Rust toolkits (not measured; estimates):**
  - **Slint:** binary about 2–8 MB depending on renderer; memory about 15 MB (software renderer) to 40–60 MB (OpenGL/Skia, GPU driver). Accessibility through AccessKit, but tab order, live announcements and HC have to be re-proven. Grayscale text, not ClearType. Windows 10+ only. License: royalty-free desktop terms require attribution (verify before choosing).
  - **egui / eframe:** needs a GPU backend, so the driver cost is in the same class as hardware D2D (+40–80 MB). AccessKit yes. Text and widgets look non-native. Windows 10+.
  - **iced:** no shipped screen-reader support as of my knowledge. Disqualified.
  - **Xilem / Masonry:** pre-1.0, and its renderer needs GPU compute. Disqualified.
  - Common to all of them:
    - New static imports (dxgi, d3d, opengl32, …) break the CI import allowlist and widen the DLL-planting surface for an elevated exe.
    - Windows 7 is lost: since Rust 1.78 the official Windows targets require Windows 10, and the Windows 7 targets are tier 3 (nightly compiler plus building std from source).

**Recommendation: stay on C + Win32 + GDI (text) + GDI+ (shapes)** for v3, and add:
- tokens generated from Figma (`ui_tokens.h`)
- the animation clock
- a cached static layer
- the light palette

**Don't couple the UI redesign to a Rust port.** The UI's risk is design, not memory safety. If the program moves to Rust later, port this same Win32 architecture 1:1 with `windows-sys`, not a toolkit, and decide Windows 7 explicitly at that point.

**What would change my mind:**
- If the approved Figma design truly needs translucency or blur, or alpha-composited text that colour-lerping can't fake, or if reviewers find GDI+ antialiasing at 125/150% unacceptable: switch the painter to **Direct2D WARP** (+5 MB private), created on show and released on hide.
- If Windows 7 is dropped and the whole app goes to Rust: Win32 through `windows-sys`.

---

## 6. Figma work plan

**Pages:**
- **00 Read-me:** the rules from this document, the token→code map, status.
- **01 Tokens (Variables):**
  - Collections: `color` (modes: dark, light, hc-black, hc-white), `space`, `radius`, `type`, `motion`.
  - Motion: durations as numbers, curves as strings "0.22,1,0.36,1".
  - Each colour variable documents its contrast pair in the description.
- **02 Icons:** 16 / 20 / 24 / 96 frames on a pixel grid, strokes 1.5 / 2 / 3. Vector only, no images.
- **03 Components** (variants plus properties `state=rest|hover|pressed|focus|disabled`, `tone=primary|secondary|text`, `status=ok|warn|error|busy|idle`): every component in the table in section 3.
- **04 Home × states:** active, partial, scanning (determinate and indeterminate), first-run, standby, paused, offline, captive, managed-network notice, error (driver, AV, engine, no method), conflict, updated note, payment-off notice, multiple notices.
- **05 Details:** 3 sites, 8 sites, long network name, unknown values.
- **06 Settings:** default, autostart "checking", update downloading / staged / failed, uninstall confirmation.
- **07 Site check:** empty, typing, every result row from section 2, invalid address, interrupted.
- **08 Tray:** icons per state at 16 / 20 / 24 / 32 on light and dark taskbars; tooltip; menu; balloon texts.
- **09 Motion:** a start and end frame per transition, annotated with duration, curve, distance and the rectangle that repaints; a "reduced motion" column.
- **10 Scale checks:** home, details and settings at 100% and 200% (Figma renders text differently from GDI hinting; the final check is the preview tool).
- **11 Hand-off tables.**

All frames are exactly 400×520 (client area), in dark, light and HC black at minimum.

**Naming that maps 1:1 to code:**
- The Figma variable `color/text/secondary` ↔ token id `color.text.secondary` ↔ C `TOK_COLOR_TEXT_SECONDARY`.
- `motion/duration/page` ↔ `TOK_MOTION_DURATION_PAGE`.
- Component `Button/Primary` ↔ `K_PRIMARY`; state names exactly as in the code.

**Hand-off package:**
1. Variables exported to JSON, run through a generator script (e.g. `tools/tokens_to_c.py`) to `src/app/ui_tokens.h`. The contrast checker reads the same JSON.
2. Each screen with measurements in logical px (x, y, w, h of every element; text style token; colour token).
3. A state table per component: state → fill / border / text / glyph token, plus its accessible name, role and toggle/selected value.
4. A string table, Turkish only: id, text, max length, wrapping (1 or 2 lines), where it is used. Limits: headline ≤22 characters, sub ≤90 (2 lines), button ≤28, notice ≤48 plus an action ≤12, result title ≤32, result sentence ≤90.
5. Tab order per page, plus keyboard shortcuts: Esc = back, Ctrl+, = Ayarlar, Ctrl+K = site check.
6. Motion table (section 4).

---

## 7. Acceptance criteria (mechanical)

1. **Screenshot matrix:**
   - Scenarios: all 27 from `ui_shots.ps1`, plus captive, managed, site-* results, update-staged, updated-note.
   - × pages: home, details, settings, site check.
   - × scales: 100, 125, 150, 175, 200.
   - × themes: dark, light, hc-black, hc-white; plus `--sim-unthemed` at 100%.
   - The preview tool reports text overflow (measured text rect vs. layout rect) and overlapping control rectangles: both must be **0**.
   - Converted with alpha dropped.
2. **Contrast:** a checker over the token JSON must pass:
   - text ≥4.5:1 on every surface it may sit on;
   - display text ≥3:1;
   - control borders, focus ring, switch tracks and status glyphs ≥3:1 against adjacent colours;
   - the HC modes may use only system colours (the preview asserts that the painted colour set is a subset of the GetSysColor set).
3. **UI Automation dump (`tests/uia_probe.c`) per page:**
   - the expected names, control types and toggle states;
   - no focusable element without a name;
   - tab order equals the spec list;
   - the status glyph is not focusable; the status text is readable;
   - a state change raises exactly one notification (`g_cnt_raised` +1).
4. **Idle CPU:**
   - Window hidden for 60 s: UI thread CPU time delta = 0 ms and 0 timers alive.
   - Window visible on ACTIVE for 10 s: 0 paints and 0 timers.
   - Scanning with a known progress number: 0 continuous timers between progress updates.
5. **Memory:**
   - Working set ≤18 MB and private ≤8 MB idle after the window has been shown once.
   - After 100 show/hide/page cycles: private +≤0.5 MB, GDI and USER handle counts unchanged.
   - Exe growth ≤+80 KB; the CI import allowlist is unchanged.
6. **Animation:**
   - Each logged animation lasts its spec duration ±17 ms.
   - ≥10 frames per 200 ms transition.
   - Max paint per frame ≤4 ms at 200%.
   - With reduced motion: every duration = 0 and the rotation timer never starts.
   - Hide during an animation: the timer is killed within one tick and the final state is drawn on the next show.
7. **Keyboard:**
   - A scripted Tab cycle matches the order list.
   - Esc returns from every sub-page.
   - The action slot is reachable within ≤2 Tab presses from opening the window.
8. **DPI:** `--sim-dpi-move` 100→150→200 with no layout jump and fonts recreated exactly once per DPI change.
9. **Strings:**
   - Every UI string is within its max length from the string table.
   - No DNS, SNI, TLS, TCP, IP, "paket" or "profil" on home, site check or notices (grep over the string table).
