# TurkishDPI – project guide

TurkishDPI is a small native Windows program (C, Win32, no frameworks) that gets
around DPI/DNS-based website blocking in Turkey without a VPN: an automatic,
self-learning controller with its own UI, and (since 2.0) its own packet engine
whose IPv4 path and helpers come from **Shroudly**'s core (umutxyp, MIT; kept
attributed in file headers, `NOTICE`, `THIRD_PARTY_LICENSES.txt`). License:
Apache-2.0. 1.x used a GoodbyeDPI-derived engine; the owner asked for it to be
removed entirely (trust), so no GoodbyeDPI code or GoodbyeDPI-style command
line remains - do not reintroduce it.

- Repo: https://github.com/farmex441-temp/TurkishDPI (public, account `farmex441-temp`)
- Releases: 3.0.0 (2026-12-11) is the current release ("Latest"; the updater
  only offers normal releases). 3.1.0 exists as pre-release `v3.1.0-rc1`
  (2026-12-11), built on `dev/v31` + `dev/v30` (M1, A4 and the small watchdog
  package on top of 3.0.0; see the v3.1.0 Status entry). This status was set by
  the lead agent and is not confirmed by the owner.
- 3.0.0 was built on `dev/v30`: the
  code of pre-release `v2.99.0-rc2` plus the version bump; pre-releases
  `v2.99.0-rc1` 2026-12-07 and `v2.99.0-rc2` 2026-12-08; v2.1.0 (2026-12-03)
  was the release before it. There is no 2.2.0
  release: what this guide labels "2.2.0" was built on `dev/v3` and ships inside
  3.0.0 (owner decision 2026-12-07).
- User-facing docs are Turkish (`README.md`, `docs/BENIOKU.txt`, UI strings).
  Code, comments and commit messages are English.

## Working with other agents (read first)

More than one AI agent works on this repository (Claude Code, Google
Antigravity), one after the other, without each other's conversation. The
shared rules are in `AGENTS.md` (Antigravity loads it by itself; Claude Code
must read it at the start of a session - it is short). In short:

- start: `git status`, `git log --oneline -15`, then the **Durum** block and
  the newest entries of `docs/AJAN-GUNLUGU.md` (the shared journal, Turkish):
  it names the working branch, the released versions and the open work;
- every source file has a page under `docs/kod/` (`src/app/smart.c` ->
  `docs/kod/src/app/smart.c.md`, list in `docs/kod/INDEX.md`, non-source files
  in `docs/kod/BELGELER.md`); a file that is added, removed or changed in
  behaviour gets its page added, removed or updated in the same commit, then
  `python tools/docs_map_check.py --write-index` (CI runs the check);
- end: commit, add an entry at the top of the journal's log, correct its
  Durum block, say what was verified and what was not;
- a knowledge graph of the code and documents may exist in `graphify-out/`
  (local, not in git; `.graphifyignore` lists what it leaves out):
  `graphify query`, `graphify callers NAME`, `graphify outline FILE`.

This guide stays the place for architecture, conventions and history; the
journal is the place for "who did what last". When they disagree, the code
and `git log` decide and the document is fixed.

## How it works (one exe, two roles)

`TurkishDPI.exe` (requires admin, `requireAdministrator` manifest):

1. **App** (no args or `--tray`): tray icon + main window. A controller thread
   picks a strategy preset, starts the engine as a child process, probes test
   sites, learns per network, watches the connection and re-tunes.
2. **Engine** (`--engine ARGS`, options in `engine_args.c`, `--engine --help`):
   the packet loop on WinDivert (src/engine/engine.c). The app starts it
   hidden, reads its stdout through a pipe, stops it by closing its stdin
   (`--stop-on-stdin-eof`) and kills it via a job object if the app dies.

The command line is decided by `startplan_args` (startplan.c; the valid forms
and their callers are listed there and in tests/startplan_test.c; 3.0.0,
H5). Words (arguments that do not start with `-` or `/`) are ignored,
as always: the logon task's `<Command>` is an unquoted path, and a split one or
a file dropped on the exe still starts the app. `--engine` and `--ui-preview`
count only as argv[1]; `--help`/`-h`/`/?` and `--selftest` only as the first
option, and `--selftest` takes no other option. Anything else - an unknown
option (the preview's flags without `--ui-preview` first), an option whose value
does not parse, a known option where it is not valid - is refused silently:
exit 2, one line on stderr, no message box, before the data folder, window or
engine. Residual case: an unquoted, split exe path whose folder name contains
` -` (`D:\Apps -x\...\TurkishDPI.exe --tray`) looks like an option and is
refused; the logon task always runs the `%ProgramFiles%\TurkishDPI` copy and the
updater quotes its path, so this needs a relocated Program Files with such a
name. `--selftest` is a lazy (quiet) start: its PASS no longer shows that
GDI+, the fonts and the controls can be built (the smoke job's `--ui-preview`
runs cover that). `--ui-preview --lazy [--realize-delay MS] [--realize-report]
[--tree out.txt]` builds the preview the way a `--tray` start does.

Other modes: `--selftest` (scan, verify payment pass-through, write `SELFTEST …`
lines to the log, exit; exits 3 if another instance runs), `--help`,
`--engine --check-args ARGS` (parse the options, build the filter, compile it
and run every synthetic packet class of `filtercase.c` through
`WinDivertHelperEvalFilter`; needs WinDivert.dll, never the driver, no admin;
exit 0 valid, 1 filter too long, 2 bad option, 3 filter rejected, 4 DLL not
usable, 5 a packet class diverted wrongly; CI's smoke job runs it for every
preset), `--ui-preview <scenario> [--scale F]
[--page home|details|settings|site|mysites|uninstall] [--focus N] [--shot out.bmp]
[--report]` (developer tool, not in `--help`: the
window with mock `g_ui` data, no data folder/engine/network/tray, every action
gated in `do_click`/`command`; own window class so the real app never finds it;
runs without admin via `__COMPAT_LAYER=RunAsInvoker`; scenarios in
`preview_fill` - 2.2.0 added `managed`, `captive`, `clock`; `--report` opens the
"Tanı raporu" window with a sample `report_build` text, with `--shot` only that
window is captured; 3.0.0 (branch `wp/u3a-ui-infra`) added `--theme dark|light|system` (default dark), `--reduced-motion`,
`--full-motion`, `--no-cache` (paint without the static layer; a shot must be
byte-identical either way), `--from S[,PAGE[,THEME[,SCALE]]]` and `--race S2`
(stale-layer checks with `--shot`), `--layout-report` (clipped texts and
overlapping controls on stdout, exit 2 if any) and `--sim-motion out.txt`; U3b
(branch `wp/u3b-home`) made home the root page (`--page home`, `status` still
accepted; `site` = Site kontrolü), `--focus`/`--press N` count from `ID_BACK`,
added the scenarios `active-new-method`, `active-learned`, `starting`,
`scanning-indeterminate`, `scanning-long`, `first-run-done`, `error-engine`
(now the retry row; the old one is `error-engine-fatal`), `notices-several`,
`conflict-named` (+ the spec's names `clock-wrong`, `managed-network`,
`error-antivirus`, `error-no-method` as aliases), `--sim-keys` keys `BACK`
(Alt+Left), `CTRLK`, `CTRLCOMMA`, `F5`, `P0`-`P3`, and `--sim-motion` lines for
every home transition and the page crossfade; its review round 1 added
`restarting` and `site-search` (busy phases with a stale 3 / 10 that must not
show), `first-run-later` (the latch after the first recorded trial),
`first-run-offered`, `paused-1h` (a timed pause ending 14:30 local),
`error-engine-loop`, `error-retrying`, `error-driver-<code>` (any code, the
controller's own `windivert_error_text`), `notices-all` (six notices),
`conflict-nobox` (the question box is gone: no button), and `--sim-motion`
lines 19b/19c (note hold while hidden / minimised) and 22b/22c (a size or scale
change ends the crossfade); the preview scenarios set the controller's codes
(`phase`, `first_run`, `new_method`, `why`, ...), not texts the window would
parse; U3c (branch `wp/u3c-details`) added `--scroll N|end` (Ayrıntılar
scrolled; with `--shot`, `--layout-report`, `--from`, `--race`, `--sim-keys`),
the scenarios `details-many` (8 test sites, blocked / unknown / a long name),
`details-notices-many` (six notices + 8 sites), `details-long-net` (a 61-character
network name), `details-unknown` (nothing known: every value "—") and the
`--sim-keys` keys `PGUP`, `PGDN`, `HOME`, `END`, `WHEELUP`, `WHEELDN`, `WHEELHR`
(a quarter notch), `DEACT` / `ACT` (activation lost / regained), `CLICK<id>`
(BM_CLICK, as UI Automation's Invoke: reveals, then runs), `FOCUS<id>` (SetFocus
without the mouse, as UIA SetFocus: reveals), `MOUSE<id>` (a mouse click on the
visible part with a view refresh while pressed: keeps the focus, no scroll,
runs), `MOUSEWHEEL<id>` (three wheel notches while pressed: hand-on after the
button-up); the preview wheel is 3 lines per notch unless `--wheel-lines N|page`;
on Ayrıntılar each focus line ends with
`scroll=a/b` and in-view / PARTLY / OUT-OF-VIEW, and a key that reached
`do_click` adds "click: ran id=N" or "click: BLOCKED id=N (<why>)" (why: out of
view / not on this page, hidden or disabled / not armed yet); U3d (Ayarlar,
Sitelerim, uninstall page) added `--page mysites|uninstall`, the `--sim-keys`
keys `BKSP` (Backspace), `RBKSP` (a held Backspace: repeats only; `RBACK` / `RESC`
the same for Alt+Left / Esc, `DBL<id>` / `TRIPLE<id>` a double / triple click as
Windows delivers it - B4/B5 of the 2026-12-07 hunt; `--sim-paygate` has a
two-queued-clicks case for B3) and page jumps
`P0`-`P5` (home, Ayrıntılar, Ayarlar, Site kontrolü, Sitelerim, uninstall), and the scenarios
`autostart-on`, `autostart-off`, `settings-all-off`, `settings-upd-current`,
`-checking`, `-downloading`, `-offer`, `-staged`, `-failed`, `-checkfail`,
`mysites-0|1|5|removing|untried|max`, `uninstall`, `uninstall-armed` ("Kaldır"
in its armed look at once); U3e (Site kontrolü, tray) added the scenarios
`site-<s>` (use with `--page site`; s = empty, checking, step1, step9, ok, fixed,
full, blocked, noaddr, notfound, cert, held, longname, longname-busy, invalid,
empty-error, paused: the `SR_*` code, verdict, step and typed text of
`pv_site_scenario`), the `--sim-keys` keys `T=<text>` (the site field's text),
`WAIT` (one second of the mock controller), `WAIT<ms>`, `ENDB` / `ENDC` (the
mock's running test ends blocked / certificate refused) and `--sim-tray out.txt`
(the scenario's tray menu items and tooltip); `--focus` / `--press` offsets of
the U3d controls are 200 and up (their ids start at 400). Known caveat:
`--sim-keys` results depend on the preview window keeping the foreground, and
several preview windows at once make runs flaky - run sims one at a time on an
idle desktop; more
developer options - `--workarea`, `--hc`, `--churn`, `--pv-*`, `--sim-*` -
are documented above the preview code in ui.c; they open windows, so do not run
them while the owner is using the machine).

App arguments (`handover_parse`): `--tray` (quiet start), `--start-paused`
(3.0.0: plus `--start-paused-for N` during a timed pause; a malformed N is a
plain pause; not in `--help`, like `--start-paused`), and the
three the updater passes to the new exe (never typed by hand):
`--updated-from X.Y.Z --ready-event 0x<h> --instance-mutex 0x<h>` (inherited
handles only; see Updates). Unknown or malformed ones are ignored.

Engine -> app protocol (stdout lines; every line but `STATS` is copied into the
log by `engine_reader`): `TurkishDPI engine <ver>` and one settings line;
`Engine: stdin watch active` (before the next line; confirms the graceful stop);
`Filter activated`; `Error opening filter: <code>`; `STATS packets=… https=…
http=… excluded=… dns=… maxpay=… in=… dropped=… lenmis=… held=… heldsent=…
xfull=…` (only when `engine_report_stats` is set, i.e. in `--engine` mode;
every 2 s if changed, and once more when the engine stops). **The app parses
only the first five fields; new fields are only ever appended** (readers must
ignore what they do not know). `packets` counts every packet the filter handed
to the engine (`in` the inbound ones) - the filter is much narrower than in
2.0.2 (see Narrow filter), so the number is not comparable with older versions.
STATS counters are unsigned 32-bit (`%lu`, modulo 2^32; 2.2.0).
Plain notes: `Large first segment: …`, `Length field differs: captured N, IP
field M, port P (IPv4|IPv6)` (first 5 per run), `Translation table full: new
connections are not record-split` (once), `Reset distance: blocker_hops=<n|?>
server_hops=<m|?>` (2.2.0: a dropped forged reset; hops to its sender estimated
from its TTL/hop limit by `decide_hops_guess`, the server's from the hop table -
only known with `--autottl` and decoys; at most `DECIDE_RST_NOTES` = 4 per run,
only when the pair changes; no address; `engine_proc.c` keeps the last pair for
the diagnostic report, cleared at each engine start), `DNS block list full: …`,
`Engine note: --stop-on-stdin-eof …` (ignored/unavailable), `Engine note: N note
lines dropped (output stalled)`, `Engine stopping: stdin closed`, `Engine
stopped`, `Engine stopped: receive error N`. **The packet loop never writes to
stdout** (2.2.0): its notes (Large first segment, Length field differs,
Translation table full, Reset distance) go into a 16-line queue that a writer
thread prints, so a stalled pipe reader cannot stop packet handling; a full
queue drops lines and says so.

## Layout

```
src/app/            the app (controller, UI, probes, learning)
  app.c             entry point (main, modes), controller thread (auto_scan,
                    fast_start with H1, manual_start, site_test, watchdog,
                    network events, command queue with tickets, deferred
                    work), state updates to the UI, exit/uninstall, conflict
                    question, block-page address handling (bt=, b0..b7), the
                    managed-network gate's wiring (netkind_run, gate_apply,
                    mo=), EV lines, report_fill (CMD_REPORT -> WM_REPORT)
  app.h             shared ui_state_t g_ui (guarded by g_lock), commands,
                    post_cmd tickets, prototypes of app.c/ui.c/smart.c; the
                    EV line format block; ST_MANAGED, NOTE_CAPTIVE/CLOCK
  app_int.h         declarations shared by the app's own modules (not the UI
                    contract): engine start results/error codes, spawn lock
  log.c             TurkishDPI.log: log_line/log_write, rotation at 1 MB
  config.c          ini [TurkishDPI] keys, Targets/Sites/Control lists
                    (normalised through probe_normalize_host on load):
                    g_targets = the built-in required targets Targets= names
                    (they alone decide), g_sites = the user's sites (Sites= +
                    every other Targets= name; probed and shown, never
                    deciding), split by ctl_split_targets; at most 6 required
                    (PROBE_MAX_HOSTS - 2: room for 2 control sites in the fast
                    round), 8 in all; a site test adds to Sites=
                    (targets_add), targets_remove serves CMD_SITE_REMOVE
                    (3.0.0, post_site_remove from Sitelerim); config_save
                    writes only changed keys, load rewrites nothing (a 2.1.0
                    ini stays as it was)
  ctlrules.c/.h     pure controller rules (tests/ctlrules_test.c): health
                    verdict and partial mode (ctl_health, ctl_watch_step/
                    _running/_net/_reset), confirmed-failure recording, zero-
                    open trials (ctl_zero_trial), scan early stop
                    (ctl_scan_stop_known), crash restart (ctl_crash_action),
                    fast-round slots (ctl_fast_slots), target split, window
                    rows, changed-key mask
  netkind.c/.h      pure: network-kind verdict from facts (netkind_classify:
                    OPEN / UNKNOWN / CAPTIVE / CLOCK / INTERCEPT_LOCAL_AV /
                    MANAGED_INTERCEPT / MANAGED_PROXY), what each allows
                    (netkind_allowed), report hints, HTTP-date / proxy / PAC /
                    resolver-locality / local-filter-vendor helpers
                    (tests/netkind_test.c); the rule text in netkind.h is the
                    reference
  netgate.c/.h      pure: the managed-network gate's state machine (two
                    agreeing runs, re-check intervals, leaving, captive/clock
                    note, per-network override, proxy scrub, report issuer
                    groups; tests/netgate_test.c)
  statsline.c/.h    pure: parser of the engine's STATS line (tests/statsline_test.c)
  evline.c/.h       pure: formatter of the log's `EV ` lines (printable ASCII,
                    <= 200 chars, sanitised keys/values; tests/evline_test.c);
                    the format is documented in app.h
  report.c/.h       pure: the diagnostic report from report_in_t (numbers,
                    enums, fixed-table indexes, NO text field) + the
                    report_selfcheck anonymity filter (tests/report_test.c)
  engine_proc.c     the engine child: command line from a preset, start
                    (inside the job, only its own pipe handles, verified
                    image), graceful stop, stdout reader (keeps the last
                    `Reset distance` pair: engine_reset_distance),
                    windivert_error_text
  autostart.c       logon task (Task Scheduler XML), its cached state
                    (autostart_enabled: 1/0/-1 unknown), migration to the
                    Program Files copy
  update.c          update thread (check, download, stage), install + hand-over
                    on the controller, install at start, journal repair, restart
                    or exit on the UI thread (see Updates)
  updplan.c/.h      pure: update schedule, install moment, strikes, staged-update
                    manifest, WinDivert swap plan, install journal format 2
                    (parse/write) and what the repair at start may do with it
                    (updplan_journal_action / _wd_step; tests/updplan_test.c)
  handover.c/.h     hand-over to the new exe: inherited ready event + instance
                    mutex, image check, wait/kill, argument parsing
  uictl.h           the window's controls as one list (ids, pages PG_HOME /
                    DETAILS / SETTINGS / SITE / MYSITES / UNINSTALL, kinds,
                    rects, dispatch); two contiguous id blocks (200.. and the
                    U3d block 400..412), retired ids kept (see Conventions)
  selftest.c        --selftest verdict
  startplan.c/.h    pure: fast-start decision, verification verdict, deferred
                    DNS restart rule, control-site reuse, ticket arithmetic
  learn.c/.h        pure: record format (7th field fs), ageing with a clock-
                    jump cap, Wilson reliability score, classes WORKED / NONE /
                    FAILED, speed order with incumbent, fast-start once a day,
                    network id rules, pruning, ini section merge
  smart.c/.h        Win32 shell of learning: finds the network (gateway MAC...),
                    reads/writes [net_<id>] (only changed keys), smart_set_winner,
                    smart_record_fast, smart_score, smart_rec (the report)
  probe.c/.h        async WinHTTP HTTPS probes (TCP+TLS set-up time, one
                    deadline per round, cancellable), DNS RTT probes, forged-
                    answer check, parallel block-page learning, site facts
                    (with how the HTTPS request failed: diag_https_class,
                    certificate flags), the network-kind collector
                    (probe_collect_netkind, probe_captive; see netkind)
  dnswire.c/.h      pure: DNS wire parsing for the probes, block-page decision,
                    host-name extraction/validation (IDN via probe.c)
  diag.c/.h         site diagnosis verdict (ok / no_dns / dns_poison /
                    tls_block / ip_block / cert) and diag_https_class; pure C,
                    no Win32, unit tested
  traypolicy.h      pure, header only: what a WM_TRAY callback may do
                    (tray_decide), and (3.0.0 U3e) the tray menu's items
                    (tray_menu_items, from home's footer and a timed pause's
                    end) and the icon's tooltip (tray_tooltip); tray_test
  ui.c              400x520 window (docs/design/V3-SPEC.md), 3.0.0 WIP (U3b):
                    home is the root page (app bar with the brand mark and the
                    gear, status glyph, headline, balanced sub-line, action
                    slot, notice + "n bildirim daha", footer pause /
                    Ayrıntılar), everything it shows from uihome.c;
                    Ayrıntılar, Ayarlar and Site kontrolü are pushed pages,
                    Sitelerim and the uninstall confirmation are pushed from
                    Ayarlar (navigation stack `nav_push` / `nav_back`; app
                    bar with back; Esc / Alt+Left / Backspace back (not in
                    the site field; a held key goes back once), Ctrl+K Site
                    kontrolü, Ctrl+, Ayarlar, F5 on Ayrıntılar "Yeniden
                    tara"; Esc on home does nothing; focus returns to the
                    opener; 200 ms crossfade of the
                    two page pictures in an overlay child, own DIB blend);
                    Ayarlar, Sitelerim and the uninstall page (U3d) from
                    uisettings.c, Site kontrolü (U3e) from uisite.c (see Key
                    behaviours); Ayrıntılar (U3c, V3-SPEC
                    section 3, decision 16.23) is one scrolling content area
                    between 52 and 421 (every notice as a row - text, own
                    action `ID_DN_ACT0..5`, mirrors `A_DN0..5` - the rows Ağ,
                    Yöntem with the method menu control `ID_CHANGE` (K_MENU),
                    Hız, DNS, Öğrenilen, "Test siteleri" + `ID_RESCAN`, every
                    site row) with fixed "Site kontrolü" (`ID_SITE_ROW`) and
                    "Günlüğü aç" (`ID_DT_LOG`) below; geometry and scroll
                    arithmetic from uidetails.c. Scrolling: content controls
                    sit at window y 52 + cy - `g_scroll` and carry a
                    `SetWindowRgn` of their visible part (empty = no clicks;
                    draw_item clips the same for PrintWindow), the static
                    layer paints the content clipped to the viewport and the
                    offset is part of the cache key; wheel, PgUp/PgDn/Home/End;
                    focus by anything but the mouse (Tab, UIA SetFocus,
                    BM_CLICK) reveals the control (`details_reveal` in
                    btn_proc_inner WM_SETFOCUS; BM_CLICK reveals then runs, so
                    screen readers reach every control); mouse focus and the
                    app's own SetFocus never scroll (`g_focus_by_mouse` /
                    `g_focus_noscroll`: counters around one synchronous call,
                    never stale); every offset or geometry change ends in
                    `details_place` -> `details_focus_fix` (a focused content
                    control not fully in view hands the focus on, the offset
                    untouched; also after activation; never while it holds
                    the capture or is pushed, never on a refresh that moved
                    nothing), and `do_click` refuses a content control with an
                    empty visible part as the last line where no reveal is
                    possible (other page, crossfade, not laid out; F5 is
                    exempt); wheel and page keys wait for the crossfade; a
                    4 px position indicator only on overflow; offset reset on
                    entering, clamped when the content shrinks; two tooltips
                    (method reason, DNS address/mode); the live
                    layer (glyph, texts, notice, outside focus rings) is drawn
                    over the cached static layer on every paint; home's
                    animations (signature ring -> check, status, settle,
                    progress, text swap, notice in/out/swap, one-time note,
                    still-trying) on the one motion timer;
                    GDI+ flat API + GDI text; clickable items
                    are native BUTTONs (owner-drawn push buttons, switches as
                    BS_3STATE check boxes, painted by the app in every theme
                    state; 3.0.0 has no tabs, so no radio buttons); the site
                    field is a borderless EDIT whose frame and cue text the
                    window paints; painted text is mirrored
                    into invisible STATIC controls (`g_a11y`) so Narrator/NVDA
                    read status, details, site results and the banner; tray
                    icon (NOTIFYICON_VERSION_4); the modal "Tanı raporu"
                    window (WM_REPORT, "Panoya kopyala"); --ui-preview; never
                    blocks on the controller. 3.0.0 WIP (H5): a quiet start
                    (`--tray`, `--selftest`) builds only the window handle and
                    the tray; GDI+, fonts, controls, mirrors and tooltips are
                    built by `ui_realize` on the first show. When gdiplus.dll
                    cannot be loaded, every explicit request to show the
                    window says "TurkishDPI penceresi açılamadı: …" in a box,
                    one box at a time, and the app keeps running in the tray;
                    a start that shows its window at once says "TurkishDPI
                    açılamadı: …" and exits. `WM_SHOWWINDOW` builds the
                    content first, or hides the window again. Preview
                    measurement (x64 median, `--ui-preview --lazy`, not the
                    real app): tray-only 25 modules / about 2.7 MB private /
                    9.8 MB working set, ready in 2.6 ms, against 32 modules /
                    3.1 MB / 13.2 MB / about 55 ms with the window built.
                    3.0.0 WIP (U3f): keyboard focus is a "wanted focus"
                    (`focus_want` / `focus_apply`): a page switch, dialog or
                    rebuild names the control that should get the focus; it
                    is applied only while the window is the active window
                    (GetActiveWindow) and the mouse is not busy; a want held
                    while the window has the capture, a move/size loop or a
                    menu loop runs on WM_CAPTURECHANGED / WM_EXITSIZEMOVE /
                    WM_EXITMENULOOP; a want is dropped when the user moves
                    the focus and expires when its page is left; before the
                    lazy window is realized no want is made. Focus cues are
                    drawn only after keyboard use (a double-click counts as
                    mouse). Borders are drawn crisp on whole device pixels
                    (`stroke_px`, `crisp_round_path`; 1 px is 2 device px at
                    200 %). Notice texts take one line, otherwise two lines
                    (`uh_notice_fit`, width from `uh_notice_maxw`), otherwise
                    words with an ellipsis; a two-line Ayrıntılar notice row
                    is 48 px high. `--sim-keys` runs the app's own focus code
                    (`focus_activate`) with the tokens DEACT/ACT, DRAG/DROP,
                    MENU/UNMENU; the `notice-*` scenarios show the notice
                    texts; smoke.ps1 compares the capture sims with and
                    without `--lazy`.
                    3.0.0 WIP (U3g, decision 16.27): while hidden or minimized
                    nothing runs (`do_click` / `nav_key` / focus / a late
                    report window gated on `view_visible`); after a tray menu
                    closed without a choice the hidden or minimized window
                    hands the foreground back to the taskbar; a tray double
                    click only shows (traypolicy.h `tray_toggle_action`);
                    hiding on the uninstall page returns to Ayarlar and
                    "Kaldır" (named "Kaldır, bekleyin" until armed) re-arms on
                    every show or restore; an action slot runs only the action
                    it showed at the press, the trash removes the host
                    recorded at the press; pages opened by a control are
                    pushed fresh (`nav_open`), shortcuts go back down
                    (`nav_push`), at most 4 below; the update note's hold
                    pauses off home; IAccPropServices comes from System32
                    oleacc's own DllGetClassObject (never CoCreateInstance);
                    the crossfade overlay is annotated off-screen for screen
                    readers; sims HIDE/HIDEF/MIN/SHOW/RESTORE/MOUSEX, and
                    DRAG/MENU/MOUSEX hold the mouse only in the simulation
                    (`g_pv_hold`, never a real capture).
                    3.0.0 WIP (U3h, decision 16.28): the tray icon's frame is
                    the small-icon size of the taskbar's DPI (`tray_icon_px`:
                    GetDpiForWindow / GetSystemMetricsForDpi through
                    GetProcAddress, SM_CXSMICON without them), checked on
                    every tray update and on WM_DPICHANGED /
                    WM_DISPLAYCHANGE, and replaced after NIM_MODIFY (old
                    handles destroyed, a partly failed reload keeps the old
                    set; the class small icon is its own shared handle);
                    "Tanı raporu" keeps its own scale (`g_rpt_scale`, `RS()`)
                    and remakes fonts, controls and size on its own
                    WM_DPICHANGED; while its modal loop runs, every show
                    request (tray click, the tray menu's "Aç" / "Bir siteyi
                    kontrol et…", a second start) only brings the report
                    forward (`rpt_front`, which also shows a report hidden by
                    a rolled-back update hand-over), the report gets the
                    foreground back after the tray menu, and an exit closes
                    it first; `--sim-keys DPI<percent>` and `--sim-report`
                    cover both. A real DPI change (second monitor, Settings)
                    was not tried.
                    3.0.0 WIP (U3a): dark and light
                    palettes from ui_tokens.h (Windows app mode, re-checked on
                    WM_SETTINGCHANGE "ImmersiveColorSet", show and activation;
                    high contrast wins), one 16 ms motion timer only while
                    something moves (switch knob, spinner), the page's static
                    layer cached in a bitmap. Window timers (ids): TIMER_TRAY
                    2 (NIM_ADD retry), TIMER_PEND 3 (pending feedback),
                    TIMER_PV 4 (preview's mock controller), TIMER_MOTION 5,
                    TIMER_STILL 6 ("Hâlâ deneniyor…"), TIMER_NOTE 7 (one-time
                    note's hold), TIMER_UNARM 8 (the uninstall page's
                    "Kaldır" arming repaint)
  ui_tokens.h       GENERATED from docs/design/tokens.json by
                    tools/gen_ui_tokens.py (`--check` exits 1 when stale); never
                    edit by hand
  uihome.c/.h       pure: controller state -> home (glyph, tone, headline,
                    sub-line, action slot, footer, notices in priority order
                    - update, proxy, rival, first-run, updated, payment-off
                    last - "n bildirim daha"), V3-SPEC 2.2 one row per state,
                    driver-error row by code (`uh_driver_row`), from codes only
                    (uh_in_t); balanced line break (uh_wrap), word-boundary
                    "…" (uh_fit_words), surrogate-safe middle ellipsis; unit
                    tested
  uidetails.c/.h    pure: the Ayrıntılar page - content geometry (notice rows,
                    info rows 40/56, divider, heading, 32 px site rows),
                    scroll arithmetic (clamp, reveal, indicator thumb, wheel
                    with high-resolution remainder, page keys), row texts
                    (Hız words, DNS, Öğrenilen, site values and mirrors,
                    method control name) and fitting (two lines, then middle
                    or word-end ellipsis); no printf; unit tested
  uisettings.c/.h   pure (3.0.0 U3d, V3-SPEC 4, 4.1, 4.2, decision 16.24):
                    Ayarlar's row model (`us_map`: "{n} site", switch states
                    on / off / checking with accessible names, the version
                    row's label, button, action, busy flag, name and mirror),
                    the geometry of Ayarlar / Sitelerim / the uninstall page,
                    Sitelerim's row texts ("kaldırılıyor…", "Kaldır: {site}")
                    and the moved-row click rule (`us_click_armed`), the
                    uninstall page's texts; no printf; uisettings_test
  reach.c/.h        pure (3.0.0 L2): built-in test sites that cannot be reached
                    on this network - verdict from one engine-off test
                    (`reach_classify`: IP = no TCP to any real address from
                    either resolver while the control connects; NAME = a real
                    NXDOMAIN/NODATA from the clean resolver), two agreeing
                    verdicts at least 10 min apart take a target out
                    (`reach_seen`), re-check delays 1 h / 6 h / 24 h / 72 h
                    (`reach_delay`/`reach_due`), `reach_required`,
                    `reach_score`, ini `ur=` in `[net_<id>]` (7 numbers,
                    built-in names only: `reach_format_list`/`parse_list`);
                    reach_test
  dohm.c/.h         pure (3.1.0 M1, docs/design/D1-SIFRELI-DNS.md 4): the
                    encrypted-DNS measurement's decisions - why codes
                    (`dohm_why_code`, incl. `local`), the 24 h rule
                    (`dohm_due`), the contact gate (`dohm_should_contact`),
                    `dohm_outcome` (what one contact stores: time-out retry
                    after 1 h, NO only on the 2nd time-out in a row), WinHTTP
                    error mapping, response check (status, 4096-byte cap,
                    `dnsw_check_answer`), Content-Type, and the certificate
                    NAME check (`dohm_cert_name_ok`: own DER reader, SAN
                    dNSName, CN only without SAN); m1_test
  dohreq.c/.h       M1's two DoH POSTs over WinHTTP (sysdll, async, req_run's
                    flags, IP-literal hosts 1.1.1.1 / 8.8.8.8, only
                    IGNORE_CERT_CN_INVALID): the name is checked in
                    SENDING_REQUEST and the request handle closed there
                    before the query leaves; one deadline (3 s) for both,
                    probe cancel signal; dohreq_test (loopback server)
  m1.c/.h           M1's glue: `m1_note_udp` after every pick_dns round,
                    `m1_doh_contact` (gates at contact time, network id fixed
                    at the start, ini `du/dd/dm/dt`, EV type=dohm),
                    `m1_report` for report_fill
  uisite.c/.h       pure (3.0.0 U3e, V3-SPEC 5, decision 16.25): the
                    controller's site-test outcome codes `SR_*` (app.h
                    includes uisite.h; appended only), `usite_map` (code +
                    verdict + step -> one result card: kind, glyph, tone,
                    title, sentence, progress, "İptal", busy, next hint,
                    accessible description), `us_check_input` /
                    `us_check_normalized` / `us_input_error` (the field is
                    checked the way probe_normalize_host checks, never
                    wider); no printf; uisite_test (one case per code)
  motion.c/.h       pure: easing (cubic bezier), motion_t progress/value,
                    colour lerp, spinner cycle and frame cap; unit tested
  sysdll.c/.h       winhttp.dll + iphlpapi.dll resolved at run time from
                    System32 (not linked), SetDefaultDllDirectories;
                    `sysdll_winhttp_tls` turns on TLS 1.2 on Windows 7/8.0;
                    optional WinHttpGetIEProxyConfigForCurrentUser (NULL if
                    missing); `sysdll_crypt32` loads crypt32.dll's certificate
                    chain/CTL functions on first use (sd_Cert*, never
                    redirected: callers check for NULL; a failure never stops
                    the app)
  system.c/.h       rival tools, broken system proxy repair, GitHub update check,
                    admin-only data folder (sys_secure_dir), protected
                    Program Files copy for autostart (sys_install_copy,
                    sys_autostart_plan, never replaces a newer copy),
                    uninstall, one-click update (sys_update_install = upd_fetch
                    + upd_install_files, http_get with a total deadline,
                    sys_update_cleanup)
  updpkg.c/.h       update package reader: SHA256SUMS.txt lookup, zip (stored
                    + own inflate, CRC-32), tag parse, PE machine and PE file
                    version; pure C, unit tested
  presets.h         strategy presets ({DNS} placeholder) and clean DNS servers
  version.h         version + GitHub URLs (`make VERSION=` overrides, see Build)
  TurkishDPI.rc, .exe.manifest, res/*.ico   resources (icons from tools/make_icons.py)
src/engine/         the packet engine
  engine.c/.h       engine_main, the receive loop (carries out decide.c's
                    verdicts), DNS hand-over to dns.c + the hold releaser
                    thread, payment learning, STATS reporter, --check-args,
                    stdin watch (graceful stop), the 16-line note queue and
                    its writer thread; the protocol is in engine.h
  engine_args.c/.h  pure: command line parsing; the filter options and the
                    decision context for a command line
  policy.c/.h       pure: the WinDivert filter text (policy_build_filter, with
                    a fit check) and the payment-exclusion precedence
                    (policy_excluded, ECH public names)
  decide.c/.h       pure: the per-packet decision (one parsed view for IPv4 and
                    IPv6): decoy/cut/tlsrec, reset drop (+ the reset-distance
                    note), hop table, decoy-hurt watch (also with tlsrec),
                    QUIC, Discord voice, DNS hand-over (never for IPv4
                    fragments), payment exclusion
  desync.c/.h       pure: composes the finished packets for one first request
                    (decoy, cut, fakedsplit/fakeddisorder, seqovl, tlsrec,
                    IPv4 and IPv6 without extension headers); a captured
                    packet up to 1500 bytes gives exactly the 2.0.1 output, a
                    larger one is sent in pieces of <= 1200 payload bytes
  filtercase.c/.h   pure: synthetic packet classes and, per filter option set,
                    whether each must be diverted (used by --check-args and
                    tests/presets_test.c)
  core/             from Shroudly core/src (MIT): proto (TLS/HTTP parse, decoy
                    names), tcpdpi (segment builders, hop table, tlsrec seq
                    translation), udpdpi (QUIC Initial, Discord voice), rawscope
                    (local addresses, touched servers for RST drop, no-decoy
                    table), raw_desync.h (config). Unchanged except a header
                    line, apart from tcpdpi.c/.h: TurkishDPI changed the tlsrec
                    translation (hash index, split-aware ACK/SACK mapping,
                    incremental checksum, close/reset/eviction rules; marked
                    `TurkishDPI:` in the source)
  dns.c/.h          own DNS question table + hybrid race verdicts (incl. the
                    NXDOMAIN hold) + forged-answer check (block IPs, bogons,
                    error rcodes, malformed = forged; LAN addresses allowed
                    from a local resolver); a repeated question (retransmit,
                    reused id) keeps its live entry (2.2.0: before, an expired
                    slot ahead of it gave it a second entry and a held answer
                    was delivered after the real one)
  exclude.c/.h      payment/bank "never touch" list (names + IPs learned from
                    DNS, expiring table, list-file loader)
  windivert_dyn.c   loads WinDivert.dll at runtime from the exe's folder only;
                    ARM64 Windows is refused with error 50 (no WinDivert driver)
  syslib.h          load_system_dll / load_dll_path: System32-only loading
                    that also works on Windows 7 without KB2533623
tests/              unit tests (no admin), listed in .github/scripts/build-tests.sh
                    (40; m1_test and dohreq_test are the newest): core/test_{proto,tcpdpi,udpdpi,rawscope}.c (Shroudly's,
                    strategy parts removed), exclude, dns, dnswire, diag, learn,
                    startplan, ctlrules (named controller scenarios), netkind
                    (verdict tables, parsers), netgate (gate state machine),
                    evline, report (golden text, hostile structs, selfcheck),
                    probe_loop (fake DNS server / loopback HTTPS,
                    cancellation), updpkg (+ updpkg_vectors.h from Python's
                    zlib; `updpkg_test pkg.zip name file` checks a real zip;
                    `--pe-version exe X.Y.Z` is what CI runs on the release
                    exes), xlate, pieces, policy, desync, decide, presets (every
                    preset through the parser + filter evaluator in
                    filtereval.h), engproc (the engine process control against
                    real processes), pfcopy (logon-task copy/plan rules),
                    upd_swap (the updater's install half), upd_stage (staging, manifest, journal),
                    updplan, handover (against stand-in processes), uictl,
                    tray (traypolicy.h), motion (easing, progress, frame cap),
                    uihome (one case per row of the home table), uidetails
                    (Ayrıntılar layout, scroll arithmetic, row texts, fitting),
                    uisite (one case per SR_* code, the field check),
                    uisettings (Ayarlar rows and version states, Sitelerim,
                    uninstall page; 8 rows fit without scrolling), reach,
                    statsline (the engine's STATS line parser),
                    m1 (dohm.c: codes, 24 h rule, gate, outcome sequences,
                    error map, response, the certificate name check against
                    the 11 OpenSSL-made certificates of dohcert_vectors.h and
                    hostile DER), dohreq (loopback HTTP server: request shape,
                    responses, cap, deadline, cancel, the abort in
                    SENDING_REQUEST with 0 bytes sent, early-failure handle
                    and context release)
                    _test.c. Not in the list: windivert_hash_test.c (DLL +
                    driver pinning, stand-in DLL, never the driver; run by its own
                    CI step); manual tools: probe_test.c (network/latency/
                    diagnosis; network kind of the three control sites and of
                    badssl.com hosts with broken TLS), hosts_test.c (DNS answer + TCP+TLS per host, e.g.
                    Discord endpoints), uia_probe.c (native UI Automation
                    dump/invoke/tray rect - what a screen reader sees),
                    doh_probe.c (M1's two real DoH requests, not elevated;
                    `--fake` loopback, `--wrong` name)
tests/fuzz/         libFuzzer harnesses for the byte parsers (11 targets, list
                    in targets.txt, README there), corpus generator, runners
third_party/WinDivert/include/windivert.h   header only; DLL/SYS are not in git
tools/              see tools/README.md (written for the elevated scripts'
                    safety rules): e2e.ps1 (release check on a real machine),
                    e2e_update.ps1 (real one-click update), measure.ps1 (the
                    plan's target numbers), msvc_check.ps1 (MSVC + ASan over
                    all sources and tests, no admin), e2e_common.ps1 +
                    e2e_helpers_test.ps1 (shared helpers and their test),
                    ui_shots.ps1 (--ui-preview screenshots -> docs/design/
                    screenshots/, plus `-ReportScenarios` shots of the "Tanı
                    raporu" window; `-Pages` home,details,settings,site,
                    mysites,uninstall, `-SiteScenarios` (the site-* ones),
                    `-Scroll`; bmp_to_png.py converts; smoke.ps1 reads its
                    -Scenarios default), tokens_check.py (WCAG contrast of
                    docs/design/tokens.json), gen_ui_tokens.py (tokens.json ->
                    src/app/ui_tokens.h, `--check`), make_icons.py
                    (src/app/res/*.ico + assets/logo.png, Pillow: flat shield,
                    tray shields coloured by state, uncompressed BMP frames)
docs/design/        UI audit, design system, screens, preview plan; V3-SPEC.md
                    (the v3.0.0 UI spec: built on `dev/v30`;
                    2.2.0 on `dev/v3` keeps the 2.x window; section 16 holds
                    the decisions taken while building) + tokens.json
                    (checked by tools/tokens_check.py); D1-SIFRELI-DNS.md
                    (encrypted DNS design for 3.1.0; section 0: measurement
                    only)
docs/IYILESTIRME-PLANI.md   the improvement plan (phases 1-3) with a status table
docs/GELISTIRME-PLANI-V3.md the plan for 2.2.0 / 3.0.0 / 3.1.0 (Turkish), its
                    research in docs/arastirma/
docs/RELEASE-NOTES-*.md     release notes (Turkish), one per release
AGENTS.md           shared rules for every AI agent (Claude Code, Antigravity)
docs/AJAN-GUNLUGU.md  the agents' shared journal (Turkish): current state,
                    open work, one entry per session
docs/kod/           one page per source file (Turkish; README.md = rules and
                    page format, INDEX.md = generated list, BELGELER.md =
                    every non-source file); checked by
                    tools/docs_map_check.py (`--write-index`, `--missing`)
.github/workflows/  build.yml (below), fuzz.yml (Linux clang libFuzzer + MSVC
                    libFuzzer), codeql.yml (MSVC build, security-extended),
                    static-analysis.yml (cppcheck, errors fail)
.github/scripts/    build-tests.sh (the one list of unit tests, used by every
                    job), smoke.ps1 (zip checks, --check-args per preset,
                    --ui-preview scenarios, the --report window)
```

build.yml jobs: `test` (native Windows gcc, all tests + WinDivert pinning),
`test-asan-windows` (MSVC ASan: dns, exclude, then probe_loop/engproc/pfcopy via
msvc_check.ps1), `test-sanitizers` (Ubuntu ASan/UBSan for the tests without
Windows headers), `build` (x64/x86 on Ubuntu MinGW: tag guard, import
allowlist, package zips, cross-built tests), `smoke` (runs the cross-built tests
and the shipped exes), `reproducible` (builds twice, byte-identical exes; not
required by the release), `release` (v* tags: draft, verify, publish) and
`attest` (after the release: build provenance of the zips and SHA256SUMS.txt).

Runtime data: `%ProgramData%\TurkishDPI\` (admin-owned, protected DACL):
`TurkishDPI.ini` (settings + learned data), `TurkishDPI.log` (rotated at 1 MB).
`[TurkishDPI]` keys read by the app: `Auto`, `Preset`, `Dns`, `PaymentProtection`,
`DnsHybrid`, `WatchdogMinutes`, `CheckUpdates`, `AutoUpdate`, `Targets`, `Sites`
(2.2.0), `Control`, `AutostartOffered` (3.0.0, see Home codes), `DohMeasure`
(3.1.0, M1: 0 = no DoH contact; default 1);
written by the updater: `UpdateLastCheck`, `UpdateFailedTag`, `UpdateFailedCount`, `UpdateFailedKind`.
`[net_<id>]`: `e<N>` records, `Dns`, `Name`, `u`, `w`, `bt`, `b0..b7`, `mo` (2.2.0,
app.c: 1 = the user chose "Yine de çalıştır" on this network), `ur` (3.0.0,
unreachable built-in targets, reach.c), `du`, `dd`, `dm`, `dt` (3.1.0, M1: clean
UDP DNS and DoH tri-states 0/1/2, last DoH measurement in seconds since 1601,
time-outs in a row 0/1; see M1 below).

## Key behaviours (what was built and why)

- **Auto scan** (`auto_scan`): no internet -> wait; measure all clean DNS servers
  in parallel and keep the fastest (a stored choice is kept unless another is
  >20% faster); with hybrid DNS on, learn the ISP's block-page IPs (engine must
  be stopped; `bt=` in `[net_<id>]` holds the time, seconds since 1601: a
  result is reused for 24 h per network, an empty result is retried after 1 h -
  `block_ips_stale`/`learn_block_ips_if_stale`; the learning is cancellable and
  stores nothing when cancelled); try presets in learned order; after the first
  preset that opens every target, try up to two more presets that were not
  known on this network (`extra` counts every preset whose engine started after
  the winner, working or not; a non-fatal start failure is skipped before it
  counts) and keep the fastest (a later preset replaces the winner only if it
  is more than 20% faster); the walk stops at a preset already known on this
  network, and on a network with more than one learned preset a known preset
  that works ends it at once - unless its Wilson score (after this success) is
  below 0.5 (`ctl_scan_stop_known`, 2.2.0: a weak method that keeps working
  must not keep the untried ones from ever being tried; the two-extra limit
  still holds). "Opens every target" means every BUILT-IN target
  (`g_ntargets`); the user's sites (`g_sites`) are probed and shown but never
  decide. A trial that opens no built-in target is recorded as a failure only
  when the link works (`ctl_zero_trial`: control sites with the engine, else
  again without it; both down = offline, nothing recorded). A driver error from the engine (any code except
  87, a filter syntax error) or an app-defined start error (JOB/IMAGE/SPAWN,
  `app_int.h`) is fatal after one attempt: `engine_fatal` shows the window text
  from `windivert_error_text` (unknown codes get a generic text that contains
  the code), tries no other preset and records no failure for any. The running
  engine stays on during the measurements and `engine_start` keeps it when the
  arguments are identical, so a re-check that ends on the same preset drops no
  connection. Watchdog every `WatchdogMinutes` (1-240) with a second strike: a
  failed check is repeated after 20 s, only a repeated failure rescans. A scan's
  or start's probe round (`targets_score`) first flushes the WHOLE Windows DNS
  cache (`probe_flush_dns_cache`). Since 3.1.0 the watchdog and `health_ok`
  (`targets_score_watch`) drop only the probed names and the control names
  (`probe_flush_dns_names`: dnsapi's undocumented `DnsFlushResolverCacheEntry_W`,
  resolved at run time through `load_system_dll`; the whole cache once for the
  round when the export is missing or any per-name call returns FALSE); in 3.0.0
  they flushed the whole cache every round (about 144 times a day at the default
  10 minutes). When the watchdog's check fails and the control sites are down
  too while an engine runs, the link is not blamed for what the engine may have
  broken (3.1.0, `ctl_wd_link`): the window shows "restarting", the engine is
  stopped and the control sites are probed again without it; if they open, a
  rescan follows (`g_scan_hint` hands the stopped preset to it as the previous
  preset through `ctl_scan_prev`, so the "provider changed its method" note and
  `smart_reduce` still work), otherwise the state is offline. The watchdog
  records nothing on this path; the rescan's own trial does. A command that
  arrives during the re-check leaves `g_start_due` set, so the loop starts
  again afterwards (shown reason: self check). Network
  changes are debounced (4 s quiet, 20 s max). Partial mode: see its own
  bullet. Only every 6th successful check counts in the learning
  stats (`health_record`; one counter shared by the watchdog and the
  post-network-change check `health_ok(1)` in the controller loop), i.e.
  hourly only at the default 10 minutes with no network changes. A confirmed
  watchdog failure counts (outside partial mode) only when the link works and
  no network change waits to be identified (`ctl_record_confirmed_fail`; every
  watchdog result path returns early while a change is pending, so nothing
  lands in the previous network's data); the post-network-change check has no
  second strike, so a single failure there counts at once. Engine crash
  (`ctl_crash_action`): automatic mode restarts the preset that ran up to 3
  crashes close together and keeps it only if every built-in target opens,
  then the full scan; manual mode restarts the user's preset, more than 3 =
  error state. The winner is announced only with its engine running (see
  Conventions: `announce`).
  Manual mode (`Auto=0`) holds the user's preset: a scan only re-checks it, a
  site test does no preset search. A site check while paused runs without the
  engine and starts nothing.
- **Fast start** (2.1.0, `fast_start`, decision in `startplan_decide`): at
  startup, when the internet is back, on resume and after a failed check on a
  network change, a network where learning has settled (a preset with a success,
  more than one preset with history, a stored DNS) skips the scan: the learned
  preset starts with the network's DNS at once and ONE probe round (targets +
  control sites together, `fast_round`) verifies it. First the prelude
  (`start_prelude`: network id, link check - offline means wait, nothing
  recorded). Block-page addresses are re-learned first only when due. Verdict
  (`startplan_verdict`): all targets open = keep, record one success, reason
  `known_network`; targets fail but the control sites work = the full scan takes
  the round over as its first trial; control sites failed too = engine stopped,
  the scan checks the link (records nothing). Slow work comes afterwards, one
  step at a time between commands (`deferred_run`): the DNS re-measurement (the
  engine restarts only when the choice changed, reason `dns_switch`), the logon
  task query/migration. Selftest, manual mode and a network without settled
  learning always take the full scan. Log lines `fast start: …` and
  `start: <phase> t=<ms>` (since process creation) measure a real start (2.2.0
  keeps their format; H1 fields come after `t=`).
  **H1** (2.2.0, `fast_start`): with a fast plan, no block-page relearning due,
  no engine running, no fresh control result (`startplan_ctl_reuse`) and not
  the network of the last failed concurrent check (`g_h1_fail_net`), the
  control check runs on a worker thread (`h1_ctl_thread`) WHILE the engine
  starts. Pre-gate without traffic: `route_up` (GetBestRoute2 to a public
  address; no route = offline at once, no probe). A failed concurrent check
  never makes "offline" by itself: the engine is stopped and the link checked
  again WITHOUT it (`prelude_link`); only if that fails too is it offline (+
  the network-kind diagnosis); if it works, the planned preset is started and
  verified the old way, and when the engine had run, `g_h1_fail_net` = this
  network (its next start checks the link first; cleared by a verified fast
  start and by a new network id). Nothing is recorded on a cancel. The fast
  round has at least min(nctl, 2) control slots (`ctl_fast_slots`). A verified
  fast start records its success through `smart_record_fast` (at most once a
  day per preset, see Learning). The speed gain (~one control round) was NOT
  measured on a real start.
- **Partial mode** (2.2.0 rules in `ctlrules.c`, state `ctl_watch_t` in app.c;
  "Kısmen aktif" / "Çalışan yöntem bulunamadı" with a preset kept): entered
  with `last_score` of the built-in targets open. Each watchdog check
  (`ctl_watch_step`): every target open -> a re-check 20 s later, and only a
  second full round leaves partial (RECOVER, reason `partial_recovered`; one
  full round after a failed re-check is not enough); fewer open than
  `last_score` -> FAIL (second strike, rescan); more (not all) -> OK, streak
  restarts; the same -> "not better", streak + 1, and a STALE rescan (reason
  `partial_recheck`; no longer WHY_WATCHDOG, so an identical engine is kept)
  once the streak reaches 3 << min(rescans, 4) checks (3, 6, 12, 24, 48: a
  network where nothing works is not rescanned - ten trials, ten records -
  every half hour for ever) or after `CTL_PARTIAL_MAX_S` = 6 h whatever the
  streak. After a recovery, for `CTL_RECOVER_GRACE` = 6 scheduled checks a drop
  to a score no worse than the old partial score re-enters partial QUIETLY
  (REPARTIAL, reason `partial_again`: no failure recorded, no rescan, no
  balloon), and partial is then held for `CTL_RECOVER_HOLD` = 6 checks before
  it may be left again (no flapping on a flaky target). The state carries its
  network id (`ctl_watch_net`): another network's state is reset and partial
  mode decided there is not judged (a start follows, nothing recorded);
  `ctl_watch_reset` on scan, pause, manual start, standby, error, offline,
  starting; without a running preset REPARTIAL/RECOVER become FAIL/OK
  (`ctl_watch_running`). Accepted gap: the grace compares counts only, so a
  DIFFERENT target failing during it (same number open) also re-enters partial
  quietly for a few checks.
- **Responsiveness**: every probe is cancellable (`probe_cancel`; async WinHTTP,
  the request handle closed by its owner; one deadline per round, a retry only
  after a fast failure and only when a full attempt still fits). A command or
  exit interrupts whatever the controller is doing within about a second
  (`cmd: <name> served after N ms` in the log). **A cancelled probe or start
  records nothing** (`PROBE_CANCELLED` / `ENGINE_START_CANCELLED` are not
  failures: no counter, no state change). `post_cmd`/`post_site_test` return a
  TICKET; `ui_state_t.cmd_done` is the last finished one, so the UI shows
  pending feedback until its ticket is done (failed, ignored, held and refused
  commands finish too). A site test a later command interrupted is repeated
  after it (unless that command was pause, another site test, rescan, auto or
  select). Pause/exit stop the engine through its stdin (1 s grace, then
  `TerminateProcess`). A quiet (`--tray`) start with a conflicting service holds
  the start (`CMD_CONFLICT_DONE`) without blocking the controller or window.
- **Learning** (`learn.c`, ini `[net_<id>]`; learn.h's header is the
  reference): record `e<N>=trials,ok,ms,day,t100,o100[,fs]`; `trials`/`ok` are
  the v2.0.x fields (kept >= 1 as "ever tried" / "ever worked": ageing never
  makes a preset unknown), `t100`/`o100` the same counts with weights in 1/100,
  `ms` the smoothed TCP+TLS time, `day` the last result (never moved backwards),
  `fs` (2.2.0, optional, written only when set) the day a fast start last
  counted. A v2.0.x record `trials,ok,ms` is read as today's and rewritten with
  all fields; a 7th field that is not a day, or more fields, belong to a later
  version and are not rewritten. Forgetting (2.2.0): each new result first
  multiplies the old weighted counts by 0.95 (so ~20 results carry a record),
  and the calendar halves them every 14 days without results; one step applies
  at most `LEARN_MAX_STEP_AGE` = 61 days of calendar ageing (a clock that jumps
  ahead cannot wipe a history). Successes are rounded DOWN in every step
  (failures to nearest): with rounding to nearest 0.95 * x == x for x <= 10 and
  a dead preset kept "worked" for good. Reliability (`learn_score_q`): the
  Wilson lower bound with z = 1 (1/1 = 0.50, 4/4 = 0.80, 20/20 = 0.95), integer
  arithmetic. Class (`learn_class`): WORKED = a success that still weighs and a
  score >= `LEARN_SCORE_FLOOR` (0.01), or - when successes were at least half of
  the results - less than one result's weight of failures; FAILED = at least one
  result of failures and nothing above; NONE = the rest (an idle dead preset
  fades to NONE, never back to WORKED). Order (`learn_order`): reliability
  tiers (score, tier width 0.10; a FAILED record ranks with score 0), inside a
  tier WORKED presets with a speed in speed groups (<= 25% apart, index order
  inside), then WORKED without speed, NONE, FAILED in index order; the
  INCUMBENT (the preset the controller runs, `w=`) stays first when it is
  WORKED, in the first tier and nothing there is >20% faster. `learn_best`
  returns only a WORKED preset. A verified fast start counts at most once a day
  per preset (`learn_update_fast` / `smart_record_fast`), so daily restarts do
  not push the running preset towards 100%. **Only the controller names the incumbent**
  (`smart_set_winner` from `announce`, automatic mode only); `smart_record`
  never does. Network id: default gateway's MAC (IPv4 ARP or IPv6 neighbour);
  one failed look-up on the same connection reuses the last id (memo); else
  `gw<hex ip>` for an IPv4 gateway; `if<hash>` for an on-link default route
  (PPPoE/VPN); else `unknown`. `u=` is the last-use day; at most 32 `[net_*]`
  sections are kept (oldest unused dropped). Every ini write changes only what
  changed (each `WritePrivateProfileString` rewrites the file). For a v2.0.2
  section without `u=` the pruning day comes from `bt=` (seconds since 1601,
  converted by `learn_unix_from_1601` first),
  else the section is stamped with today
  (`learn_prune_day`).
- **Probes**: one DNS transaction id per attempt; block-page learning asks one
  worker per canary site (discord.com, www.wattpad.com, www.roblox.com,
  pastebin.com, imgur.com) in parallel under one 6 s deadline, and an address is
  a block page only when at least 2 sites got it from the network's resolver, at
  least 2 of them have a usable clean answer and no clean answer contains it
  (`dnsw_pick_block_ips`); `probe_normalize_host` turns what the user typed (and
  the ini `Targets`/`Control` lists on load) into an ASCII/punycode host: no
  scheme/path/port, strict label rules, at least two labels, IP literals refused.
- **Updates** (2.0.1 one-click, 2.1.0 automatic; `update.c` threads/controller/UI glue,
  `updplan.c` pure decisions, `handover.c` hand-over, `system.c` download, stage,
  install, journal). Two modes, ini `AutoUpdate` (default 1; the 4th switch
  "Otomatik güncelle" on Ayarlar): **automatic** and **one-click** (off = 2.0.2
  behaviour: the banner's "Güncelle →" downloads, verifies, stages and installs at
  once). `CheckUpdates=0` stops all checks.
  - *Check* (update thread, never the controller): first decision of the run +
    2 min, then every 6 h +- 1/12 jitter; consecutive failures back off 1 h / 6 h /
    24 h silently (`updplan_wait_s`; `UpdateLastCheck` = last attempt, Unix s).
    The tray item "Güncellemeleri denetle" and the Ayarlar line "Son denetim" use it
    (2.x window; 3.0.0: the tray item is gone, the version row's "Denetle" on
    Ayarlar asks for a check, and "Son denetim" is only in that row's screen-
    reader mirror).
  - *Download/stage* (automatic: at once after a check that finds a newer tag):
    `SHA256SUMS.txt` (30 s total) and `TurkishDPI-<tag>-<x64|x86>.zip` (3 min total)
    from github.com through `http_get`, which follows redirects itself (each target
    https on github.com or *.githubusercontent.com, at most 3; every blocking call
    has its own WinHTTP timeout capped by the time left - resolve 10, connect 15,
    send/receive 30 s - so the worst case is about the total deadline plus ~55 s;
    a server that drips handshake bytes is not bounded by a measured figure). It
    runs on the update thread, never the controller or the UI; exit waits for it
    at most 3 s, uninstall 10 s. Checks: zip SHA-256 against SHA256SUMS.txt, the exe's
    PE machine, PE file version == tag and newer than the running build
    (`upd_pe_file_version`); the WinDivert files must include WinDivert.dll and the
    driver this system loads (`updplan_swap_plan`: replace what differs, add what
    is missing, keep what the package does not ship; otherwise refused). Staged
    files go to `%ProgramData%\TurkishDPI\update\` (admin-only folder, files with
    a protected DACL) with a manifest `staged.txt` (`updplan_manifest_*`: tag, name,
    size, SHA-256 per file; parsed strictly, re-verified before install). A later
    check that shows the staged tag withdrawn or another tag latest unstages it
    (`updplan_keep_staged`); a failed check changes nothing.
  - *Install moment* (`updplan_moment`; automatic mode only): (a) at app start,
    before the engine starts (`update_at_start`); (b) after the session has been
    "not present" (locked, screen saver, user switched; `SHQueryUserNotificationState`)
    for 60 s without a break; (c) fallback for never-locked machines: staged >= 7
    days AND >= 60 min without keyboard/mouse AND Windows accepts notifications AND
    the foreground window is the desktop/taskbar or none. A click on "Şimdi kur →"
    (staged banner) or "Güncelle →" installs at once (`user_asked`). Never during
    a full-screen app/game, a busy controller (scan, site test, deferred work,
    network change, queued command), the conflicting-service question, or while
    our window is open and in use (it offers "Şimdi kur" instead); a run that
    gave up (file in use, one slow start) waits for the next start or a click.
  - *Install* (controller thread): engine stopped, exe and, when the release
    changed them, WinDivert files swapped all-or-nothing with rollback; a journal
    `update\journal.txt` is open during the transaction and `sys_update_repair`
    finishes or undoes it at the next start, before the engine, whatever
    `AutoUpdate` says (see *Journal and repair*). Window and tray icon go away
    first. Old exe is moved to
    `<name>.<tick>.old` (deleted by the next start after 20 s together with
    `<known file>.upd-new`, nothing else: `sys_update_cleanup_in`, which keeps
    the `.old` names a present journal may still need); new files are
    created CREATE_NEW without following links, checked inside the folder and
    renamed relative to the folder handle with `NtSetInformationFile`; the new
    exe is re-opened read-only without delete sharing and compared byte by byte;
    the licence/read-me texts are replaced only after the exe is in place.
  - *Journal and repair* (2.2.0, `updplan.h` "the install journal" is the
    reference; `sys_update_repair` in system.c): journal FORMAT 2, rewritten
    atomically before each step: `tag`, `from` (the version that started the
    transaction), `dir`, `exe`, `self` and `new` (volume serial + file ID +
    SHA-256 of the running exe and of the new exe), one `wd` line per WinDivert
    file added or replaced (identities of the new and, if replaced, the old
    file and its aside name), `exeaside`; anything malformed = unusable. The
    repair acts ONLY for the exe the journal belongs to: same folder and exe
    name AND the running exe is provably the journaled `self` file with this
    build's version == `from` (ROLLBACK: put its WinDivert files back) or the
    journaled `new` file with version == `tag` (COMPLETE: add missing WinDivert
    files from the verified stage). Per WinDivert file
    (`updplan_journal_wd_step`) only files whose identity is the journaled one
    are touched: an old file goes back only if it is still the one moved aside
    and the name holds the file the update wrote (or nothing); a file the
    update ADDED is moved aside (`<name>.<n>.old`, never deleted directly) on
    rollback, so a newer driver left next to an old exe cannot fail its pins
    and cost the logon task; nothing is renamed over a taken name; anything
    else is left alone and logged; a held file = retry at the next start. One
    shared 5 s wait budget for held files per repair (`REPAIR_BUSY_BUDGET_MS`:
    same-user code holding them cannot delay a start longer). A 2.1.0 journal
    (format 1) is never acted on (dropped when it is this folder's). A journal
    that is not this exe's (another folder/name/file, versions that do not
    fit, a later format) is kept, untouched, for `UPDPLAN_JOURNAL_KEEP_S` = 2
    days (was 14), then dropped. A byte-identical copy extracted later is a
    new file ID, so it never acts on an old journal. Accepted limits: on
    FAT/exFAT a file ID can change on a rename, the identities then do not
    match and the repair fails safe (touches nothing); a 2.1.0 copy that runs
    while a journal is kept acts on it by 2.1.0's own rules (its code cannot be
    changed from here). Repair, cleanup and journal parser were exercised by
    unit tests and fuzzing only, never by a real interrupted update.
  - *Hand-over* (`handover.c`): the new exe is started suspended with ONLY
    inherited handles (explicit handle list): `--updated-from X.Y.Z --ready-event
    0x<h> --instance-mutex 0x<h>` (plus `--tray`/`--start-paused` as the old
    process had them). The old process checks that the process runs exactly the
    locked file it installed (volume + file ID), resumes it and waits at most 90 s
    (`HANDOVER_WAIT_MS`) for the ready event, which the new process sets once its
    controller runs and its window exists. The single-instance mutex is inherited
    too, so the name never disappears (the child adopts it with
    `handover_adopt_mutex` instead of creating it; both adopt functions require
    HANDLE_FLAG_INHERIT on a handle of the right object type and clear the flag at
    once, so nothing is passed on to the engine). Confirmed: the old process exits.
    Not confirmed (timeout, early exit, start failure): the new process is ended,
    the previous files are put back, tray icon and protection come back (reason
    `update`), and the tag gets strikes (`UpdateFailedTag/Count/Kind`,
    `updplan_strike`): a timeout = 1 (second chance at the next start, not in this
    run), early exit / refused package = 2; 2 strikes block that tag from automatic
    installs until a newer release (`updplan_failed_cleared`) or a click. Banner
    "Yeniden dene →" names the failure only after 3 consecutive automatic failures
    (`updplan_show_failure`), at once after a click.
  - *No update path opens a browser* (no `ShellExecute`, no `explorer.exe URL`):
    the last-resort message box (old exe could not be put back) shows the releases
    URL as text and the app exits.
  - *UI*: banner ranks in `ui.c` (installing > proxy > rival > failed
    "Yeniden dene →" > staged "<sürüm> hazır: uygun anda kurulacak" + "Şimdi kur →"
    > offered "Yeni sürüm hazır" + "Güncelle →"). 2.0.1/2.0.2 users press
    "Güncelle" once to reach 2.1.0; after that updates are automatic.
    3.0.0 (dev/v30): the update is home's first notice (uihome.c priority:
    update, proxy, rival, first-run, updated, payment-off) and Ayarlar' version
    row (`us_map`: idle "Sürüm x.y.z" + " · güncel" only when
    `g_ui.update_current` says the last COMPLETED check found nothing newer -
    update.c sets it from that check's answer and clears it when a check starts
    or a newer release / a failure is published, so the row never claims
    "güncel" from a stale or failed check; checking / busy rows show "Denetle"
    drawn disabled but focusable and inert (`US_VA_NONE`); offer "Güncelle",
    staged "Şimdi kur", failed "Yeniden dene" with the reason as label when it
    fits 28 characters). A press re-maps the row from a fresh snapshot and runs
    nothing when the action changed since it was laid out (`g_ver_laid_act`).
  - *Honesty (also in README/BENIOKU)*: the exe is not code-signed; the chain
    (HTTPS to github.com, SHA256SUMS.txt, PE checks) protects against broken or
    altered downloads, NOT against a compromised GitHub account; with automatic
    updates on (the default) such a release would install without a click; the
    off switch is "Otomatik güncelle" (`AutoUpdate=0`). "Confirmed" means the new
    version's controller runs, not that its engine works (a new version that
    cannot start its engine logs `update: this version … cannot start its engine`
    and shows the error as usual). The automatic flow had not been run on a real
    system before the 2.1.0 release (unit tests and stand-in processes only).
- **Explained decisions**: every scan/start has a reason (`set_reason`,
  `WHY_*`): logged as `scan: reason=…` / `decision: preset N … reason=…` and
  shown after the method name in the window. 2.2.0 reasons: `partial_recovered`,
  `partial_again`, `partial_recheck`, `netgate_left`, `netgate_user`,
  `self_check` (a start that `g_start_due` asked for). User-visible strings say
  "yöntem", never "profil" (2.2.0), and no text tells the user to read the log.
  3.0.0: `pause_timeout` (a timed pause ran out).
- **Timed pause** (3.0.0 on dev/v30; the UI's only way in is
  the tray item "1 saat duraklat" = `CMD_PAUSE_FOR` 60, home's footer pauses
  untimed; `CMD_PAUSE_FOR`, arg minutes 1..1440, else refused; rules `ctl_pause_*` in
  ctlrules.c, glue `pause_command` / `pause_timer_check` in app.c): the normal
  pause plus a deadline on `GetTickCount64` (counts sleep, ignores wall-clock
  changes: never early, a sleep past the deadline resumes at wake, setting the
  clock neither shortens nor extends it). Timed again while paused replaces
  the deadline; a plain `CMD_PAUSE` makes it untimed; `CMD_RESUME` (or a
  rescan / auto / profile / "Yine de çalıştır") ends it. At the deadline the
  loop does exactly what "Devam et" does in that state (the start's prelude
  finds offline / managed / driver errors; with the conflict question open
  only the pause ends). Commands queued at the deadline go first; the loop
  waits at most 60 s at a time while the timer runs. `g_ui.pause_until`:
  FILETIME UTC of the end for display (0 = untimed), recomputed as now + time
  left on every pass (0 while the shown state is not `ST_PAUSED`).
  Not persisted: a restart is unpaused. An update hand-over during a timed
  pause passes the minutes left (`--start-paused --start-paused-for N`, N
  rounded up, 1..1440, `ctl_pause_left_minutes`); the new controller starts
  the same timer (`ctl_pause_cmd`) and comes up in `ST_PAUSED` (a start after
  an update never asks the conflicting-service question). A rollback leaves
  the old process with its own timer; the "broken" recovery start passes only
  `--tray` (not paused, as before). An automatic install still waits while a
  timed pause runs (`app_controller_idle`/`app_update_blocked`).
  `EV type=pause act=start|timeout`.
- **Ayrıntılar page** (3.0.0 U3c, branch `wp/u3c-details`;
  V3-SPEC section 3, decision 16.23): one scrolling page (see ui.c above). Ağ is
  `g_ui.network` (Windows' interface alias, e.g. "Wi-Fi"; "—" for "" and smart.c's
  placeholder "Ağ"; no new state field), Yöntem wraps to two lines beside the
  "Otomatik"/"Elle" menu control (the Mod row is gone), Hız "{ms} ms · iyi|orta|
  yavaş" (< 250, 250-600, > 600), DNS "{name} · {ms} ms" (`dns_server_t.name`
  in presets.h; address and mode only in tooltip and mirror), no counters line
  (decision 16.11). U3b carry-overs done here: `notice_action` runs only when a fresh
  `home_map` of a live `snapshot()` still has the laid-out notice with the
  laid-out action (`g_laid_notice`/`g_laid_action`; otherwise it refreshes), the token `size.window.height-compact` is gone.
  Verified only through `--ui-preview` (layout report 0 findings for 61 scenarios
  x dark/light x 1/1.25/1.5/2 x home/details/details scrolled to the end; cached
  = uncached shots incl. scrolled, `--from`/`--race`; `--sim-keys` for the Tab
  order, reveal, page keys and wheel steps): a real wheel, tooltip hover,
  Narrator/NVDA while scrolled and moving between monitors of different DPI were
  not tried on the running app.
- **Home codes** (3.0.0 U3b): the window decides from codes in `g_ui`, never
  from `status` / `detail` / `reason` text (those stay for the log, the tray
  and verbatim display). Appended to `ui_state_t`, set by the controller under
  `g_lock`: `why` (why_t of the decision in force: published together with
  `reason` by `announce` / `partial_again_quietly` - `set_reason` only sets the
  pending reason; why_t moved to app.h),
  `new_method` (`ctl_new_method`: a scan sequence - a full scan plus what
  finishes it after an interruption, `g_scan_cont`/`g_abort_seq` - started
  because the running method stopped working (`why_broke`: `WHY_WATCHDOG`,
  `WHY_PARTIAL_STALE`) ended, in its own announce (`g_scan_announce`: scan_walk
  or `restart_redo` of its winner), on another preset than the one running
  when it began, on the same network; cleared by every other
  decision, `set_state` to anything but active/partial, `partial_again_quietly`),
  `phase` (`PH_CHECK/SCAN/RESTART/SITE/START` with `ST_SCANNING/ST_STARTING`,
  else `PH_NONE`; given through `set_state_x(kind, phase, flags, status,
  detail)`, plain `set_state` = `PH_CHECK` when busy; `scan_pos/scan_total`
  are cleared unless busy in `PH_SCAN`), `no_method` (`SF_NO_METHOD`),
  `conflict` + `conflict_name` (`SF_CONFLICT`; the name the open question asks
  about, set around the `MessageBoxW` by `conflict_ask_begin/_end`),
  `retry_due` (ST_ERROR without `SF_NO_RETRY`: 0 only for "Motor sürekli
  kapanıyor" and "Başlatılamadı" after three refused announces - the pause
  toggle is hidden then; note the watchdog still rescans in those states),
  `first_run` (`ctl_first_run`: decided once per scan sequence in `scan_walk`
  - `smart_learned_count() == 0` - and kept by the scan that finishes an
  interrupted one on the same network; shown until `set_state` leaves the
  scan), a state put back after a site test is restored with all of these
  (`ui_snap_take`/`ui_snap_put`: phase, flags, new_method, first_run, net
  note, pause end, why - the only place that saves and re-applies a state),
  `autostart_offered` (ini `AutostartOffered`, see below). The conflict box is
  recorded by a thread-local `WH_CBT` hook (`HCBT_CREATEWND`, top-level
  `#32770`) installed only while that `MessageBoxW` runs; `app_conflict_box()`
  returns it only while it is a window of this process created by the asking
  thread (`GetWindowThreadProcessId`, else NULL); notice buttons act on the
  notice id they were laid out for (`g_laid_notice`), not on a list index; the UI's "Soruyu göster" calls
  `SetForegroundWindow` on it - never a window found by title. The first-run
  offer ("Windows ile başlasın mı?") is made once per installation:
  answered or closed -> `CMD_AUTOSTART_OFFERED` -> `config_autostart_offered`
  writes `AutostartOffered=1`; an ini without the key counts as offered when it
  has any `[net_*]` section (an existing installation), and `config_save`
  writes the computed value the first time (SAVE_KEYS).
- **Removing a user site** (3.0.0 on dev/v30; Sitelerim's trash
  buttons; `post_site_remove(host)` -> `CMD_SITE_REMOVE` (the name goes in one
  of `CMD_QUEUE` slots `g_rm_req`, the command carries the slot; no free slot =
  dropped and logged), `targets_remove` in config.c,
  rule `ctl_site_remove_kind`): only user sites (Sites= and the other names an
  old Targets= carries; Targets= is rewritten too when it lists the name),
  never a required built-in target; an exact, case-insensitive match on the
  normalised name only (rows hold whole names: `g_ui.target` is
  `UI_HOST_CAP` = `CTL_HOST_CAP` = 128 wide, every list entry is normalised
  into 128 by `load_hosts`). Not there: a no-op, the ticket answered anyway. Only Sites= /
  Targets= are written; the rows are refreshed (`targets_reload` ->
  `targets_ui_keep`); no rescan (user sites never decide: `targets_score`,
  `fast_round` and the watchdog count `g_ntargets` only). A test of that very
  site waiting to be repeated is dropped (a repeat would add it back). Which
  rows are user rows: `i >= g_ui.nreq`.
  UI side (ui.c "Sitelerim" block, V3-SPEC 4.1): one click removes, no
  confirmation. A trash button removes the site its row was LAID OUT for
  (`g_ms_laid`), not what the row shows when the click arrives. The row does
  not vanish while the controller works: it stays with its trash disabled, its
  value "kaldırılıyor…" and its name and status icon in `text.tertiary`
  (mirror "{site}: kaldırılıyor") until the site is gone from `g_ui` or the
  pending timeout ends it (`ms_removing`). Armed presses: when a row starts
  to show another site while the page is shown (one above it went), its
  button ignores clicks for one double-click time (`us_click_armed` with
  `g_ms_laid_at`; `g_ms_laid_at` is reset when the page is entered), so the
  second click of a double click never removes the site that moved under the
  pointer; a trash button that receives the focus from the removed one is
  stamped the same way (a second Enter / Space removes nothing). The focus
  follows its site. A refused / failed removal leaves the row as it was (the
  log says why: `site remove: …`).
- **Ayarlar and the uninstall page** (3.0.0 U3d on dev/v30;
  V3-SPEC 4 / 4.2, decision 16.24): rows top to bottom Sitelerim ("{n}
  site"), "Banka sitelerine dokunma", "Windows açılışında başlat", "Otomatik
  güncelle" (switches with a caption; autostart not known yet = "checking",
  disabled), Tanı raporu ("Göster"), Antivirüs yardımı (the 2.x help box, then
  `windowsdefender://threat`), the version row (above, Updates *UI*),
  "Kaldır…"; "Çıkış" in the footer. Gone from the 2.x page: the "Otomatik
  yöntem seçimi" switch (the method control on Ayrıntılar), "Günlüğü aç" (now
  Ayrıntılar' footer), "Gelişmiş ayarlar" (ini in Notepad) and "GitHub
  sayfası": `IDM_INI` / `IDM_GITHUB` are still handled by `command()` but no
  control or menu reaches them, so the window no longer opens the ini at all.
  "Kaldır…" pushes the confirmation page (what is deleted: settings / learned
  data / log, the logon task, the Program Files copy, the WinDivert service;
  what stays: the downloaded folder; `US_UN_NOTE` adds that other programs, e.g.
  other DPI tools, may use the same driver service). It is the ONLY confirmation (the 2.x
  message box is gone): "Vazgeç" has the focus on entry; "Kaldır"
  (`ID_UN_OK`, danger) runs `IDM_UNINSTALL` at once but is ARMED only once
  the page has been fully shown (crossfade over) for one double-click time
  (`un_ok_armed`; `do_click` refuses it before: "not armed yet"); until then it
  is painted in the disabled look while staying an enabled, focusable control,
  and a one-shot `TIMER_UNARM` repaints it at the arming moment (killed when the
  page is left). So the double click that opened "Kaldır…" or an Enter meant
  for Ayarlar cannot confirm.
- **Unreachable built-in targets, method change, the unverified state** (3.0.0
  L2 on dev/v30; rules in reach.c and ctlrules.c, glue in app.c,
  nothing of it run on a real line):
  - *Method change:* after a failed trial in a scan that was started because
    the running method broke, a diagnosis (`method_diag`, 4.5 s in total,
    cancelled by a command, quit or a network change) may cut the previous
    method's record on this network to about 4 effective results
    (`learn_reduce`). It does so only when every failed target is name-based:
    a forged DNS answer, a TLS reset, or two handshake timeouts whose starts
    are at least 2 s apart (100 ms slack, measured with the performance
    counter) while the control site completed TLS (`ctl_diag_one`).
  - *Unreachable targets:* a built-in target stops counting after two
    agreeing engine-off verdicts at least 10 min apart. The test
    (`probe_reach_many`) runs only beside the block-page learning (engine
    stopped), only when a target is due, with a 3.5 s budget from its own
    start (TCP 2.5 s); targets whose test did not finish are left as they
    were. So it runs at most about once a day per network and the re-check
    times are lower bounds; it can add up to about 3.5 s to that scan's start.
    Any round in which the target opens brings it back at once. Scores and
    the self-test count opened/counting targets (`targets_last_raw`; the
    self-test PASSes only with at least one counting target, all opened).
  - *Nothing to verify:* when every built-in target is out, the method keeps
    running and the app says "Doğrulanamıyor" instead of "Koruma açık": home
    (`uh_in_t.unverified`, warn tone), the tray (warn icon through
    `tray_icon_pick`, the same headline in the tooltip), the report line
    "doğrulanamıyor: evet". No balloon is shown for this state, an "active"
    told before it began is forgotten so the next verified active state is
    announced again, and the first-run autostart offer waits for a check
    that verified something (`uh_firstrun_offer`). The control check still
    catches a dead line. Preview scenario `active-unverified`.
- **Controller rules from the whole-branch bug hunt** (3.0.0 K4 on dev/v30; pure rules in ctlrules.c / startplan.c / netgate.c / learn.c with
  scenario tests, glue in app.c and smart.c; none of it run on a real line):
  - *Network change during a start:* a yield point peeks at the id the network
    would get now (`smart_network_peek`: the identify look-up, nothing stored)
    and gives way only for another network or one it cannot determine
    (`ctl_net_class` OTHER); the same id goes on and may record, the change
    stays pending. After two such yields in one start sequence
    (`CTL_NET_YIELD_MAX`, `g_net_yields`) the walk no longer yields, records
    nothing (`g_walk_norec`, log code `net_bound`) and announces; the change is
    handled after it, so a flapping adapter cannot leave the user unprotected.
    The yields survive while an interrupted start waits to be finished and
    reset when the loop idles (`ctl_net_yields_reset`). Nothing is recorded
    into the previous network while a change to another one is pending
    (`ctl_may_record`, `ctl_scan_go`): trials, failed starts, the incumbent,
    block-page addresses, the reachability test, the DNS choice and the health
    check's record. The peek is cached (`learn_peek_cache_t`) so the blocking
    neighbour resolution (ResolveIpNetEntry2, seconds when the gateway does not
    answer) does not run at every yield point: the key is the route tuple
    (interface, next hop, source address and its CreationTimeStamp) plus the
    gateway's MAC from the non-blocking neighbour-table read (Reachable or
    Permanent only); only MAC-based answers are stored, for 30 s at most
    (`LEARN_PEEK_TTL_MS`); the cache is dropped when the address event is
    consumed, on resume and whenever the network is identified. Accepted
    limits: A->B->A within one probe round records a score partly measured on
    B into A; the bounded walk on B uses A's block-page list and DNS choice
    until `network_change` identifies B.
  - *Idle check and click-only errors:* `ctl_idle_check` (START / HEALTH /
    HOLD from `shown_class()`): only a decision in force (active, partial,
    standby) gets the health check; offline, a retried error, a leftover busy
    state or an interrupted start starts once; an error with no automatic
    retry is held by both the watchdog and a network change. Click-only errors
    ("Başlatılamadı" after three refused announces, "Motor sürekli kapanıyor")
    are told by one balloon per entry (`notify_hold`), even when the last
    state told was already an error; the next `announce` clears that.
  - *Settling a checked preset:* `startplan_settle` (ANNOUNCE / CHECK_LINK /
    OFFLINE / FALLBACK, through `settle_check`) is the one rule for
    restart_running, restart_checked, the restore after a site test and the
    scan's best partial preset. A zero score asks about the link first
    (`trial_link_ok`): link down means offline and nothing is recorded; link
    up means it is never announced in automatic mode. Manual mode keeps the
    user's preset at its score (shown as "Kısmen çalışıyor" even at 0). A
    partial score is kept in manual mode, by the scan's own best-partial
    decision, or when it is not worse than the partial score shown before on
    this network (`partial_before`); an interrupted restart keeps that score
    in `g_abort_pb`, so finishing it does not fall back to a full scan.
  - *Unreachable targets:* a "no such name" (NAME) verdict never takes a
    built-in target out (the clean resolver's NXDOMAIN can be forged on-path);
    only IP verdicts start or complete a pair, a NAME verdict is logged and
    drops a pending pair, stored NAME entries are rejected on load (`sane`).
  - *Managed-network confirmation gap:* a first managed verdict stops the
    engine for the 20 s confirmation. Only a conclusive non-managed result
    (NET_OPEN, NET_INTERCEPT_LOCAL_AV) opens a 10-min gap per network
    (`netgate_confirmed`, `NETGATE_CONFIRM_GAP_MS`) during which a new first
    verdict is only noted (`NG_ACT_DEFERRED`) while the engine keeps running;
    ENTER clears the gap, any other result leaves it as it was.
  - *Site tests:* a newer site test replaces a still-queued older one; a site
    test on a managed network finishes the start it interrupted through
    `finish_interrupted_scan`, which re-checks the managed state
    (`ctl_managed_mismatch`); a restored state keeps its driver or start
    error (`ui_snap_t`).
  - *Report:* `rescans_1h` counts only watchdog, network-change and user
    rescans (`report_rescan_counts`).
  - *Watchdog deadline:* the watchdog keeps an absolute deadline (`g_wd_due`;
    `wd_arm` / `wd_restart` / `wd_drop` / `wd_ran`, pure `ctl_wd_arm`,
    `ctl_wd_left`), so events arriving more often than the interval cannot
    starve it and a same-id network event does not move it. Every announced
    decision (`announce`) and every command restarts it; a watchdog run
    restarts it or keeps it in phase through `g_wd_next` / `ctl_wd_next` (used
    by 3.1.0's attention check, below); it is dropped while
    paused, in the conflict wait, offline or in the managed state. A watchdog
    round, its confirmed-fail record and its 20 s re-check are thrown away
    only for a change to another network; after a same-id wake the re-check
    waits out the remaining time (`ctl_wait_left`) without watching the net
    event, so a later change to another network in that window is noticed up
    to 20 s late (it is re-peeked before anything is recorded).
  - *Attention check and standby interval* (3.1.0 A4; not run on a
    real line): showing the window (`ui_show_as` ->
    `app_attention`: stamps `g_attn_show` and sets the auto-reset
    `g_attn_event`; no lock, no command; nothing in `--ui-preview`; the tray's
    "Bir siteyi kontrol et…" passes `say` 2 and does not signal, its site test
    would cancel the round) may pull the NEXT scheduled watchdog round
    forward. The event is in the loop's wait list only while the loop waits
    for the watchdog's absolute deadline, last (commands, network, resume and
    the engine win): the offline poll and the managed re-check are relative
    timeouts a wake would push back. `attention_take` gathers the inputs
    (`g_ui.kind` copied under `g_lock`) and pure `ctl_attention` refuses, in
    this order: paused (timed too), conflict wait, network change pending, a
    start due, an interrupted start waiting, managed state, a state other
    than active/partial/standby, nothing to verify (`reach_required() == 0`),
    no deadline armed, a show not after the last probe round (STALE: an event
    left set while the loop did not watch it; `g_round_tick` is stamped in
    `round_keep`), a round younger than 120 s, less than one interval since
    the END of the last pulled round (`g_attn_last`), or the scheduled round
    due in under 30 s. A refusal changes nothing and logs nothing. Acceptance
    runs the existing watchdog section as at the deadline (same
    `watchdog_check`, second strike, `EV type=watch`, no new line) with
    `g_wd_next` = the old due, so the next due is old due + interval
    (`ctl_wd_next`), moved by the pulled round's own length at the first wait
    after it (`g_wd_ran_at`, `ctl_wd_kept_shift`; a scheduled round's next due
    also counts from its end). The pulled round ends at the loop top
    (`g_wd_ran_end`, stamped with `g_attn_last`), before the deferred work and
    M1's DoH contact, so neither lengthens it (G4a). It replaces the scheduled round: rounds per
    day, the every-6th `health_record` and partial mode's thresholds see the
    same count (simulated with 20-90 s rounds; a pulled round that announces
    restarts the deadline like any decision). `ctl_wd_arm` clamps a deadline
    to one interval; only a due marked kept by `wd_ran` (`g_wd_kept` + its
    interval, `ctl_wd_is_kept`; cleared by `wd_restart`/`wd_drop`) may lie up
    to two intervals away. Standby: the interval is min(WatchdogMinutes, 3)
    min (`ctl_watch_interval_ms`, used by every interval computation), and
    entering ST_STANDBY (`set_state` -> `wd_standby_entered`, the one way in)
    restarts the deadline. Back-off (`ctl_standby_backoff`, flag
    `g_sb_backoff`): a watchdog rescan begun in standby that ends in standby
    again uses the full WatchdogMinutes for the next rounds; a command, an
    announce, or a watchdog round or post-network-change health check that
    succeeds brings the 3 minutes back. A network event by itself does not
    touch the back-off (the start that follows clears it through `wd_restart`
    or `wd_standby_entered`; a passed check in `network_change` counts as a
    good round), and every arm consumes the pulled round's start time
    (`ctl_wd_arm_step`), so a stale round length is never added later. Known
    limit: restoring from minimized or Alt-Tab does not signal.
- **Site kontrolü** (3.0.0 U3e on dev/v30; V3-SPEC 5, decision
  16.25): a pushed page (home's action slot / Ayrıntılar' "Site kontrolü" row,
  Sitelerim's "Site ekle…", Ctrl+K, tray "Bir siteyi kontrol et…"). The field
  is checked before anything is posted (`us_check_input`, then the
  controller's own `probe_normalize_host` + `us_check_normalized`; empty / not
  a name / too long show on the field's error line, nothing is sent). The
  controller reports every outcome as a code: `site_begin` (new test:
  `site_seq` + 1, `SR_CHECKING`, verdict and step cleared), `site_facts`
  (verdict = diag_t + 1, search step pos / total), `site_result(code, …)` (the
  `SR_*` code with the log's text line, which the window never parses),
  `site_skipped` (cancelled before it began: `SR_CANCELLED` WITHOUT moving
  `site_seq`, so a newer "Kontrol et" keeps its checking card); `usite_map`
  turns code + verdict + step into the one card. Cancel: "İptal" on a busy
  card, Esc and back post `CMD_SITE_CANCEL` and the card goes at once (a
  second Esc then goes back). A test still queued with a cancel after it and
  no newer test in between is skipped (`site_cancel_queued`; an `EV type=site
  … out=cancelled` line, `g_last_site` - the report's last site test - not
  updated). A running test is interrupted like any command interrupts it:
  `site_test` puts back what ran before (`ENGINE_RESTORE` of the previous
  preset or engine stopped, then `ui_snap_put` of the state with its codes),
  or leaves an interrupted scan to be finished; the held test is then dropped
  because `CMD_SITE_CANCEL` is in `site_retry_dropped_by` (`SR_CANCELLED`);
  nothing is learned or recorded. After a "blocked" or certificate card the
  field gets the focus with its text selected (once per result, only while
  the window is in the foreground and the text was not edited since).
- **Tray menu and tooltip** (3.0.0 U3e on dev/v30; V3-SPEC 10,
  decision 16.25): items from `tray_menu_items` (traypolicy.h, tray_test):
  "Aç" (default, bold); in a timed pause a grayed "Saat ss:dd olunca devam
  eder"; "Duraklat" + "1 saat duraklat" or "Devam et" exactly when home's
  footer offers the toggle (nothing while nothing runs); "Bir siteyi kontrol
  et…" (shows the window on Site kontrolü); "Çıkış". The 2.x header line,
  "Yeniden tara" and "Güncellemeleri denetle" are gone (Ayrıntılar / Ayarlar
  have them). Tooltip (`tray_tooltip`): "TurkishDPI · {home headline} ·
  {network}", without a known network (or offline) "TurkishDPI · {headline}",
  in a timed pause the deadline instead of the network; cut to the shell's 128
  characters with "…", never half a surrogate pair. The safety rules of the
  2.x menu are unchanged (letters inert, nothing preselected, no re-entry,
  WM_TRAY only on our icon).
- **Balloons** (`notify_state`): only when the kind of state last told to the
  user changes (error/partial/active/managed); restarts and re-checks are
  silent; the quiet partial re-entry leaves the last told kind unchanged (on a
  flaky line only the first recovery shows a balloon); the managed balloon
  once per network.
- **Site test diagnosis**: before trying presets for a site that does not
  open, `probe_collect_facts` + `diag_classify` tell DNS poisoning and TLS/SNI
  blocks (worth a preset search) from IP blocks / dead servers and unknown
  names (reported at once; no preset can fix them). 2.2.0: the facts say how
  the HTTPS request ended (`diag_https_class`: OK / CERT / RESET / TIMEOUT /
  CONNECT / NAME / OTHER; only real certificate reasons make CERT - a secure
  failure with nothing but SECURITY_CHANNEL_ERROR is RESET, as an injected
  reset mid-handshake looks like that) and a refused certificate's
  `DIAG_CERT_*` flags (WinHTTP's own bit values). Verdict order: ok, no_dns,
  ip_block, dns_poison (BEFORE anything certificate-related: a Turkish
  block-page address answers HTTPS with another name's certificate - a DNS
  block, not interception), cert, tls_block. `DIAG_CERT` is bypassable
  (searched like TLS_BLOCK) but its own verdict for the log, the report and
  the window text; a CERT verdict also triggers the network-kind run. While
  managed or paused, a site test only checks without the engine (no
  diagnosis, no search).
- **Network kind and the managed-network gate** (2.2.0; netkind.h, netgate.h,
  probe.h `probe_collect_netkind`, app.c `netkind_run`/`gate_apply`). WHY: on a
  school/company network that inspects TLS itself (its own CA installed, or a
  forced proxy) no packet trick can work, and running the engine there would
  only bypass the institution's filter and put the user at odds with its rules.
  So the app diagnoses, explains and stops - it never tunnels, never installs
  or trusts a certificate, never changes a proxy, never tries to evade. And
  because a wrong "managed" verdict at home would switch the program off, the
  evidence is strict and every doubtful case fails open (today's behaviour).
  *When*: only after a failure - a confirmed control-site failure (start
  prelude, network change, H1, a scan trial with the link down, the watchdog's
  offline verdict after two failed checks: `link_down_offline("watchdog")`, engine
  already stopped) or a site test
  whose control check failed or whose site got a certificate error - and while
  managed, for its re-checks. Never on the healthy path, never periodically
  while everything works. Not without a route out (`route_up`). *Cost*: at
  most 5 connections under one 5 s deadline: a plain HTTP GET of
  `www.msftconnecttest.com/connecttest.txt` (captive portal + the server's Date
  for the clock) and one HTTPS HEAD per control site, plus one DNS query per
  control site to the network's resolver (TCP first, then UDP) - in 3.0.0 one
  after another and NOT bounded by the 5 s deadline (a silent resolver can add
  tens of seconds; a command cancels it); since 3.1.0 in parallel on their own
  threads and ended with the run's deadline (a query still running then is
  abandoned and frees its own copy; `test_netkind_dns_deadline`) -, and local reads
  (the user's proxy settings, Microsoft's root list in HKLM, the adapters' DNS
  servers). Control sites: exactly `www.google.com`, `www.microsoft.com`,
  `www.apple.com` (`NETKIND_CTL` in app.c; never the user's sites, never the
  ini's `Control=`). Every request is direct (no proxy, no WPAD, no PAC download
  or execution), follows no redirect, sends no cookies or credentials, and never
  ignores a certificate error (a refused certificate is read from the failed
  handshake; no request is sent; it is never a success). Names are reduced in
  the probe to a root class / vendor index; the leaf issuer only as a 64-bit
  hash (`issuer_id`) that stays in memory. *Verdicts* (netkind.h rules, first
  match wins): CAPTIVE (portal answer and no control site answered), CLOCK
  (date errors on >= 2 sites, or >= 1 with the clock known off by > 24 h),
  MANAGED_INTERCEPT, INTERCEPT_LOCAL_AV, MANAGED_PROXY, OPEN (any control site
  answered), else UNKNOWN. MANAGED_INTERCEPT needs >= 3 control sites, none
  DNS-poisoned, no local-filter root on any, and an AGREEING PAIR: two control
  sites of different operators with the same non-zero leaf-issuer hash, each
  of which either failed with a TRUST error (`DIAG_CERT_UNKNOWN_CA` or
  `DIAG_CERT_INVALID`; a name, date, usage or revocation error alone never
  counts - one valid public certificate for another name served for every site,
  e.g. an ISP redirect, says nothing about the signer) or answered over a chain
  ending in a FOREIGN root (needs Microsoft's root list); a PUBLIC-root site
  never takes part, UNKNOWN/NONE roots never count, one site never decides.
  Why it holds: different operators' sites carry leaf certificates from
  different issuing CAs, an intercepting box signs every site with its own.
  Local security/filter software (antivirus HTTPS scanning, parental/ad
  filters; `netkind_av_match`, whole words) is INTERCEPT_LOCAL_AV = carry on as
  normal. MANAGED_PROXY needs a manual proxy or PAC that is NOT on this
  computer (never "detect automatically", never a local or unparseable one),
  evidence that the line carries traffic (`net_up`: the system resolver
  answered while every configured resolver is beyond the LAN
  (`netkind_resolver_local`), the captive check got an HTTP answer, or a TLS
  set-up reached a certificate), >= 2 control sites and every one failed at
  connection level (CONNECT/TIMEOUT/RESET; a NAME failure does not count).
  Proxy facts are the elevated process's HKCU: they are used only when the
  process user is provably the shell user (`shell_user_same` == 1, token user
  of the shell window's process; otherwise `netgate_scrub_proxy` drops them and
  MANAGED_PROXY cannot fire - over-the-shoulder UAC). *Gate* (`netgate_result`):
  UNKNOWN never changes a visible state; a first managed verdict changes
  nothing visible: the engine is stopped, 20 s pass (`NETGATE_CONFIRM_WAIT_MS`;
  a command, exit, network change or resume cancels it and drops the pending
  verdict) and a confirmation runs; only the SAME managed kind twice enters
  ST_MANAGED "Bu ağda kapalı" (engine stopped, no search, no learning records,
  no block-page learning, no proxy repair, no watchdog - all through
  `netkind_allowed()` bits mirrored in `g_gate_allowed`). Re-checks every 30
  min (interception) / 2 min (proxy, the weaker evidence) and on every network
  event; interception is left only on OPEN with >= 2 control sites answering
  (`NETGATE_LEAVE_MIN_OK`), proxy on the first run that is not MANAGED_PROXY
  (UNKNOWN -> the normal offline path). A different network id resets
  everything. CAPTIVE / CLOCK: shown as offline with a note ("Ağa giriş
  gerekiyor" / "Bilgisayarın saati yanlış olabilir"; engine stopped, no search,
  no records), cleared by the next working control check. *Override* "Yine de
  çalıştır" (CMD_NETGATE_RUN, yes/no question): every managed verdict on this
  network is then OVERRIDDEN (logged only); stored as `[net_<id>] mo=1` only
  for an id of the network's own (MAC / interface source: `gate_id_own`) -
  a shared id (`gw…`, `unknown`) would carry it to other networks, so then it
  is kept in memory only; a method chosen by hand while managed is an
  in-memory override. Invariant (`managed_mismatch`): the controller loop
  checks the shown state against the gate (at most once a minute) and starts
  when they disagree. Accepted gaps: an appliance that passes some control
  sites through, or signs each with a different CA, is missed (fails open); a
  proxy-only network whose resolver refuses outside names is missed; an
  undetected captive portal that answers every site with one self-signed
  certificate reads as managed until the login (the re-checks then leave);
  local filter vendors' CORPORATE gateways (Kaspersky, ESET, McAfee, Trend
  Micro, Bitdefender name them too; "comodo" was a public CA) read as local
  software, i.e. not managed; the reverse: locally installed HTTPS-filtering
  software whose root name is not in the vendor table reads as managed after a
  failure-triggered run - the texts name both causes ("Bu ağ ya da
  bilgisayardaki bir güvenlik/filtre programı…") and the override is asked once
  per network and remembered (`mo=1`; memory-only for a shared id); a dead IPv6
  path eats the probe round (WinHTTP's connect timeout is per address, no IPv6
  fast fallback set), so such a line reads offline as in 2.1.0, and "Bu ağda
  kapalı" if a remote proxy/PAC is also set (not fixed in 3.1.0). None of
  this was run on a real managed, captive or proxy network.
- **EV log lines** (2.2.0; format block in app.h, formatter evline.c): one
  structured `EV type=<trial|fast|watch|site|netkind> key=value …` line per scan
  trial, fast start, watchdog round, site test and network-kind run, so the
  rules can later be tuned from real traces instead of guesses. Always
  printable ASCII, <= `EV_MAX` = 200 characters, keys `[a-z0-9_]`, values
  `[A-Za-z0-9_.,:/+-]` (anything else becomes `_`), ` cut=1` when pairs had to
  be dropped. PRIVACY RULE: codes, numbers and indexes only - built-in targets
  by index in order, never a user site's name, a host name, an address, a
  network id, certificate or proxy data. Extending a type: append keys, update
  the app.h block.
- **Encrypted-DNS measurement M1** (3.1.0, released;
  docs/design/D1-SIFRELI-DNS.md 4, revised after review 2026-12-07; dohm.c
  pure, dohreq.c requests, m1.c glue): records for the report only
  `udp_clean_ok` (a clean UDP resolver answered pick_dns truthfully) and
  `doh_ok` (one DoH POST for the fixed name discord.com to Cloudflare
  https://1.1.1.1/dns-query, name cloudflare-dns.com, or Google
  https://8.8.8.8/dns-query, name dns.google, returned a valid answer);
  `dns_forged` comes from block pages learned on the current network.
  - *When:* pick_dns only records udp_clean_ok (`m1_note`) and marks the DoH
    contact pending for that network id. The controller loop makes it
    (`dohm_deferred`) after the scan, after other deferred work, with no
    command / network change queued, only while the chosen preset's engine
    runs (not paused, `engine_alive`) - never inside a scan, so it cannot
    delay the first preset trial; it goes through the running engine (EV
    `eng=1`). No engine (standby, driver error, paused): stays pending; a
    pending contact for another network id is dropped without traffic. Gates
    at contact time: `DohMeasure` != 0, `m1_allowed` (gate NG_IDLE, no
    override, no captive/clock note), no parental-control AV verdict
    (`m1_parental`), known network id, `route_up`, `dohm_due` (24 h, a clock
    set back makes it due), NK_ALLOW_LEARN. The id is fixed at the start; a
    different id, a pending change to another network (`ctl_may_record` with
    `net_class`; a change that peeks as the same id does not count) or a
    bounded walk at the end discards the result (log line only); the contact
    never touches the watchdog's deadline (`g_wd_due`). `--selftest`: no contact, nothing M1-related in the ini.
    It does not start while `g_start_due` or a network change is pending.
  - *Outcome* (`dohm_outcome`): either OK -> yes; either `local`
    (winhttp/crypt32 not loadable, out of memory, no readable certificate in
    SENDING_REQUEST - Windows 7/8.1) with none OK -> unknown, `dm` stamped (a
    day); a time-out with none OK -> first time unknown with `dm` an hour from
    due (`now - 23 h`, the `bt=` pattern), the second in a row no; both
    failed definitely -> no at once; cancel or discard (once the requests
    started) -> no result (`dd`/`dt` untouched) but `dm = now - 23 h`
    (`dohm_retry_stamp`): not again within the hour, not re-armed (the next
    scan marks it). Any failure before WinHttpSendRequest is `local`.
  - *Ini* `[net_<id>]` (only with NK_ALLOW_LEARN, never in the self-test):
    `du=` / `dd=` tri-states 0/1/2, `dm=` seconds since 1601, `dt=` time-outs
    in a row (0/1). EV `type=dohm udp eng cf gg doh cfms ggms cfwhy ggwhy`.
  - *Certificate:* WinHTTP checks chain and dates (never relaxed); only
    IGNORE_CERT_CN_INVALID (IP-literal host); the NAME is ours in
    SENDING_REQUEST, failure closes the request before a byte of the query is
    sent (dohreq_test: 0 bytes). Request handle in `ctx->req` right after
    WinHttpOpenRequest; whoever exchanges it out closes it. The test hook
    `dohreq_test_fail_secflags` exists only with `-DDOHREQ_TEST_HOOKS`
    (dohreq_test's flags in build-tests.sh), never in the app.
  - Verified: unit tests, ASan/UBSan, the real endpoints with
    `tests/doh_probe.c` (not elevated). NOT verified: the app making the
    contact on a real line (needs the elevated app), Windows 7/8.1.
- **Diagnostic report** (2.2.0; report.h is the contract, report_fill in app.c
  the one mapping): Ayarlar -> "Tanı raporu" -> "Göster" posts CMD_REPORT; the
  controller fills `report_in_t` (snapshot under `g_lock`, `report_build`
  outside it), hands the UTF-16 text over through `app_report_take` and posts
  WM_REPORT (no pointer in the message: any other sender finds nothing to
  take); the UI opens a modal window with the privacy line, the whole text
  read-only and "Panoya kopyala" (CF_UNICODETEXT) / "Kapat". Nothing is written
  to disk or sent. Builder contract: the caller zeroes the whole struct first
  (memset), every enum-like field is defined so that 0 = unknown / none (a fact
  is claimed only when set), fields marked "value + 1" in report.h store the
  value plus one (0 = none); integers are clamped, out-of-table values print
  `?`, counts and times print as buckets, ages are relative (seconds + 1),
  never an absolute time. NEVER add a char array, a pointer or any other
  free-text field to `report_in_t`: the anonymity guarantee comes from the
  struct having no text; `report_selfcheck` (rejects address-, path-, mail-,
  host-, MAC/IPv6- and identifier-like text, long digit/hex runs, overlong
  lines) is defence in depth, run on every output (a failure returns a fixed
  fallback report). Since 2026-12-07 (dev/v30): `ipv6` = a route look-up toward
  a public IPv6 address (GetBestRoute2, nothing sent; line "IPv6 yolu");
  `dns_forged` = YES only when this network has learned block pages, never NO;
  the provider and latency lines were removed (only the self-test measures
  latency); a forged reset from 0 hops prints "yakin" (`reset_known` flag).
  `udp_clean_ok`, `doh_ok`: M1 (3.1.0, see above).
  3.0.0 (dev/v30): a "Sayaçlar" section with paket / https /
  http / dns as `traffic_bucket` buckets (no payment counter). They are
  "bilinmiyor" until the running engine's first STATS line arrived
  (`counters_known = alive && ui.st_known`; `st_known` is set in
  engine_proc.c's reader under `g_lock` together with the counters, only for
  the current engine generation, and cleared at every engine start), so a
  report never shows the zeros of an engine that has not reported yet.
- **STANDBY** only happens when no preset opens any target but the targets
  open without the engine (the engine itself is the problem). If the test
  sites are simply unblocked, every preset scores full and one stays active.
- **Hybrid DNS** (`--dns-hybrid`, `--dns-block-ip`): each query goes to the
  system resolver *and* the clean one; first trustworthy answer wins; forged
  answers (block pages, bogons, NXDOMAIN/SERVFAIL/REFUSED from the ISP) dropped.
  Exception (2.0.2): an answer from the resolver the question went to may carry
  RFC 1918 / 169.254 addresses when that resolver is itself local (RFC 1918,
  169.254, loopback, IPv6 ULA/link-local; not carrier CGNAT 100.64/10), so
  router/NAS/intranet names resolve; 0/8, loopback, multicast, block-list
  addresses and error rcodes stay forged for every resolver. Residual risk: a
  home router forwards its ISP's answers, so a censor answering with a private
  address passes unless that address is on the block list.
  **NXDOMAIN hold** (2.1.0, dns.h "Holding"): the clean resolver's NXDOMAIN is
  not delivered at once while the asked resolver is silent - it is held for
  clamp(3*srtt + 100, 250, 1000) ms (srtt of the asked resolver, 500 ms without
  a sample) so names only that resolver knows (VPN, split DNS) still resolve;
  the asked resolver's non-forged answer wins and the held one is thrown away.
  Only NXDOMAIN is held; at most 32 held answers; after 3 holds that ran out
  with no answer the resolver counts as silent and nothing is held for it, until
  it answers a question the clean resolver called NXDOMAIN, or 30 s after the
  last miss (then one 250 ms probe). Needs the engine's `hold_releaser` thread
  (otherwise delivered at once as before); at shutdown every held answer is
  sent. Side effect: on an ISP that answers nonexistent names itself with an
  address the clean resolver says do not exist, the system answer wins as soon
  as it is not forged. `dns_add_block_ip` returns 1 added/present, 0 does not
  parse, -1 list full (32 per family, built-in included); the built-in block
  page is added first (hybrid on) so it is never the one a full list drops.
  **Fragments** (2.2.0, `decide_udp`): an IPv4 UDP fragment never takes the DNS
  path (dns.c would judge and rewrite part of a message; a large answer's
  first fragment used to be dropped as malformed or broke its reassembly) and
  gets no voice decoys. Later fragments always pass. Dropped are only first
  fragments of a QUIC Initial (as before) and, while the hybrid race is on,
  inbound first fragments from port 53 or the clean resolver's port: a
  fragmented answer cannot be judged, and passing it would let a forged one
  through unchecked; the name is still served by the race's other answer or
  the program's retry over TCP. Without the race nothing is dropped.
- **Narrow filter** (`policy_build_filter`: divert only what a feature that is
  on consumes; `filtercase.c` + `--check-args` prove it, `presets_test`
  checks the cases): outbound a TLS ClientHello (record 22, handshake type 1)
  to 443 or 80, and an HTTP request line to 80 (an exact method clause, not
  every payload segment); with decoys also client TLS alerts (21) on 443; with
  tlsrec every outbound IPv4 443 segment (its sequence numbers move) and,
  inbound, every IPv4 segment from 443 (their ACKs are translated); QUIC
  Initials; DNS port 53 out, answers from 53 (hybrid/learning) and from the
  clean resolver's exact IP:port; inbound from 80/443: only resets that the
  classifier can call forged (no payload; IPv4 IP id in the injector's window
  except id 0 with DF; IPv6 flow label 0), SYN-ACKs only when a decoy's TTL
  needs the hop table (autottl with TCP or UDP decoys), TLS alerts only with
  decoys. So preset 0 (`--desync none`) diverts only ClientHello/HTTP request,
  forged-looking resets, QUIC Initials and DNS. Do not widen this without a
  reason: every diverted packet costs two context switches; a new feature must
  add its clause in policy.c, its packet class in filtercase.c and a case in
  presets_test.
- **Packet view** (decide.c `pkt_view_parse`): the IP length field is checked
  against the capture: equal = normal; smaller on a capture of <= 46 bytes =
  Ethernet padding (the view ends at the field); smaller (or 0 when sending) on
  a larger capture = a large-send segment, the whole capture is the segment;
  larger than the capture or below the headers = `badlen`, TCP passed unchanged.
  IPv4 TCP fragments are passed unchanged (UDP fragments: see Hybrid DNS,
  Fragments); IPv6 with extension headers is not
  parsed; the TLS record split only applies to port 443; the decoy-hurt watch
  takes a server's TLS alert only when its hop count is within 1 of the
  SYN-ACK's, in both families (IPv6 took any alert before 2.1.0), and since
  2.2.0 also runs with tlsrec (it sees the client's segment as the client sent
  it, before the record split).
- **tlsrec** (presets 4 and 9; adds 5 bytes to the stream): `tcpdpi.c` keeps a
  4096-entry table with a hash index; outbound sequence numbers shift, inbound
  ACK and SACK edges map back (never beyond what the client sent), the TCP
  checksum is updated incrementally (RFC 1624) following WinDivert's checksum
  flag rules (decide.h), re-sent parts of the grown segment are rebuilt. An
  entry is freed 60 s after both FINs or a reset (a reset the client ignores
  keeps it); silent entries (6 h) are reclaimed only when room is needed; a
  full table evicts one entry silent for > 30 min, otherwise the new
  connection is refused and not record-split (`xfull`, one log line).
- **Presets** (presets.h, measured on Türk Telekom 2026-11-08, 5 runs x 4
  sites per technique): cutting the first request after byte 2
  (`--split-pos 2`) and sending the pieces in reverse order opens every
  blocked site every time at no extra latency (~150 ms) - preset 0, no decoy.
  Cutting inside the site name (Shroudly's default) was unreliable (roblox
  1/5); a hop-distance-TTL decoy followed by real data costs ~300 ms (the
  filter drops the real first segment, Windows resends after its 300 ms
  minimum RTO); a cut after byte 1 fails; fixed-TTL 5 decoys with the
  byte-2 cut work. Learned stats use keys `e<N>` in `[net_<id>]` (1.x `p<N>`
  keys are ignored); reordering presets invalidates them. On a tlsrec
  connection a retransmitted segment that holds the split point is rebuilt in
  its grown form (`resend4`) and sent WITHOUT a new decoy (the first send had
  one); how a real filter treats such resends has not been measured.
  Large first segments (2.0.2): when segmentation offload hands the engine one
  segment over 1500 bytes (e.g. a ~1.8 KB ClientHello), it is sent in pieces of
  <= 1200 payload bytes (a decoy carries the first 1200); packets up to 1500
  bytes are byte-identical to 2.0.1 (`desync_test`, `pieces_test`, and the
  2.1.0 differential tests). The engine prints `Large first segment: ...` (it
  ends up in the log). A TLS ClientHello whose name is not in the segment gets
  the byte-2 cut instead of no cut (`TCPDPI_FALLBACK_CUT`), also for the
  name-based and tlsrec presets.
- **Payment protection** (default on, `--no-payment-exclude` / ini
  `PaymentProtection=0` to disable): ~100 bank/payment/3-D Secure domains are
  never modified. `policy_excluded` (policy.c): the visible SNI/Host name decides
  if there is one; an address learned from DNS (`exclude_check_ip`) counts only
  when the segment carries no name or the name is a known ECH public name
  (`cloudflare-ech.com`) - before 2.0.2 a blocked site sharing a CDN address with
  a payment site was left alone for up to 2 hours. Learned addresses expire after
  2 h, at most 16 per DNS answer, a full table replaces the entry that expires
  soonest; the built-in names always fit. `--exclude` files load after the
  built-in list (LF/CRLF/CR, UTF-8 BOM, `#` comments; NUL or over-long lines are
  skipped).
- **QUIC** Initials are dropped (engine default, both families) so browsers fall back to TCP.
- **Engine process** (`engine_proc.c`): created inside `g_job` (kill on close,
  die on unhandled exception, no breakaway) with `PROC_THREAD_ATTRIBUTE_JOB_LIST`
  (Windows 10+) and a handle list of exactly its two pipe ends (stdout write,
  stdin read) - nothing else is inherited; where the job list is unsupported it
  is created and assigned, with breakaway if the app's own job is in the way.
  The image started must be the locked running exe (`image_is_self`, compared
  with `g_self_exe`; three candidate paths) or `ENGINE_ERR_IMAGE`. Outside the
  job only on Windows before 8 with an outer job that allows neither nesting nor
  breakaway, and then only if the engine confirms `Engine: stdin watch active`
  (else it is terminated and `ENGINE_ERR_JOB` is reported). App-defined start
  errors (`ENGINE_ERR_JOB/IMAGE/SPAWN`, bit 29) are never Windows codes and are
  fatal like driver errors; the window shows "Motor başlatılamadı (JOB|IMAGE|
  SPAWN)". 3.0 home: a failed engine process creation (`ENGINE_ERR_SPAWN`,
  `app_err` 1) shows "Koruma başlatılamadı" with the controller's text (Windows
  error + antivirus hint), "Yeniden dene", and Duraklat while the watchdog
  retries (V3-SPEC decision 16.29; preview scenario `error-engine-start`); a
  driver error wins over it. `engine_start` returns 1/0/-1 (cancelled: test `== ENGINE_START_OK`,
  -1 is non-zero). An engine that prints `Filter activated` and exits at once
  counts as started ("engine: filter activated, then exited at once"): the
  activation event is checked again after the reader drained the pipe, and the
  exit is handled by the controller's normal crash path. A stop that cannot be
  graceful (no confirmed watch) is killed by the job.
- **Logon task** (`autostart.c`, `sys_autostart_plan`): after `sys_install_copy`
  the task is registered when the copy succeeded; when it failed, the task is
  KEPT (re-registered) only if the existing Program Files copy was verified (2.0.0
  or newer, complete, pinned) or - when that cannot be told because a file is
  held open - the existing task demonstrably runs the protected copy (its action is read from `schtasks /Query /XML`); otherwise
  it is deleted (an elevated task must never run from a writable folder).
  `autostart_enabled()` is tri-state (1 exists, 0 not, -1 not known yet:
  compare with `== 1`). The query runs on its own thread from the start;
  everything that changes the task waits for it.
- **Window input rules from the 2026-12-07 hunt** (`uictl.h`, ui.c): every
  arrival on the uninstall confirmation starts on Vazgeç; no page restores focus
  to Kaldır or a Sitelerim trash button (`uictl_focus_returns`). The second and
  third press of a multiple click that changed the page are ignored (window:
  min(double-click time, 500 ms), `uictl_press_ignored`, `UICTL_DBL_CAP_MS`).
  Held Esc and Alt+Left go back one page. A report that arrives during a
  confirmation box waits for it (`TIMER_RPT_HELD`; dropped if a report window is
  already open). A click queued before a box opened runs nothing.
- **Accessibility and tray** (`ui.c`, `traypolicy.h`): switches are check boxes
  and tabs radio buttons whose state is set from what is shown (a click only
  posts: `WM_UI_CLICK`, so no modal box opens while a control's region is empty);
  only the selected tab is a Tab stop, arrows move between tabs; the notice
  banner shows one line by the rank update-installing > broken proxy > rival
  tool > update failed > update offered (+N for the others), is disabled when it
  has nothing to press, and its text is mirrored for screen readers and
  announced on change; high contrast uses system colours; Esc closes to the tray
  (in the site box: back to the tab); the window is refitted to the monitor's
  work area; the UI does no work when nothing it shows changed. Tray: icon
  version 4, keyboard activation only shows the window, menu letters are inert
  and no item is preselected, a window shown by the tray/second start focuses a
  tab button, never the control that had focus (`traypolicy.h` has the threat
  model: a forged `WM_TRAY` can show the window or menu, never act).
  3.0.0 (dev/v30) changes the window side: there are no tabs
  (so no radio buttons and no arrow keys between them); pages are pushed and
  popped (`nav_push` / `nav_back`); Esc goes back on a pushed page (on Site
  kontrolü it first cancels a running test) and does nothing on home (the
  window closes to the tray only with its close button); a window shown from
  the tray / a second start focuses `page_safe(page)` - home's "Ayrıntılar",
  a pushed page's back button, the site field, or the uninstall page's
  "Vazgeç" - never the control that had focus. The theme follows Windows:
  HKCU `...\Themes\Personalize\AppsUseLightTheme`, re-read on
  `WM_SETTINGCHANGE` "ImmersiveColorSet"; high contrast wins; a missing value
  (or Windows before 10) means dark.
- **No bundled/embedded driver in the exe**: releases are zips with
  `TurkishDPI.exe` + WinDivert's signed `WinDivert.dll`/`WinDivert64.sys`
  (+ `WinDivert32.sys` on x86). The v1.0 single-file build that embedded and
  unpacked the driver was flagged 3/55 on VirusTotal and was removed. Never
  ship WinDivert's official zip/sample tools (Defender flags them). The app
  never changes antivirus settings itself.

## Build & test

Toolchain: MinGW-w64 GCC (CI) or llvm-mingw (local, used during development).

```bash
make ARCH=x86_64          # build/x86_64/TurkishDPI.exe
make ARCH=i686            # build/i686/TurkishDPI.exe
make ARCH=x86_64 OUT=build/v64 VERSION=1.9.9   # relabelled test build (e2e_update.ps1)
# put WinDivert.dll + WinDivert64.sys (x64) next to the exe to run it
```

`make VERSION=X.Y.Z` (command line only, three numbers 0..65535 without leading
zeros) relabels all five version macros so the exe's file version and log line
follow; releases never use it, and the CI tag guard reads the unchanged
`#define` lines of `version.h`. The exe's PE timestamp comes from
`SOURCE_DATE_EPOCH` when set (CI: commit time); the Makefile has no
`-fdata-sections` (GNU ld then stored ~0.9 MB of zeros in `.data`).

Unit tests: the one list of tests lives in `.github/scripts/build-tests.sh`
(40 since 3.1.0: the 38 of 3.0.0 - the 31 of the 2.2.0 work plus motion, uihome,
uidetails, uisite, uisettings, reach and statsline - and 3.1.0's m1_test and dohreq_test;
`<exe>|<sources>|<flags>|<libs>` per line, `-Wall -Wextra
-Werror`, the same script for the native, cross (-static, x64/x86) and
sanitizer builds; the Linux sanitizer job's `TEST_ONLY` in build.yml lists the
tests without Windows headers - add a new pure test there too):

```bash
bash .github/scripts/build-tests.sh gcc build/tests          # native
bash .github/scripts/build-tests.sh x86_64-w64-mingw32-gcc build/t64 -static
# sanitizers (Linux or MinGW with ASan; tests that include Windows headers need
# TEST_ONLY=...): -g -O1 -fsanitize=address,undefined
powershell -NoProfile -ExecutionPolicy Bypass -File tools\msvc_check.ps1   # MSVC + ASan, all sources and tests
```

Run them under sanitizers when touching engine parsing code. dns, exclude,
probe_loop, engproc and pfcopy need Windows headers: CI runs them under MSVC
ASan (`tools/msvc_check.ps1` reads the test table; `-Only tests -Test <name>`
for one). It needs no admin and writes only `build\msvc`. Release exes link with
`-Wl,-S` (drops only the DWARF debug info that the static MinGW libraries bring,
so the exe is smaller); never `-s`: the symbol table stays on purpose (AV
hygiene, see the v1.1.0-rc3 and VirusTotal notes in Status).

Exe size (3.0.0): after the link the Makefile removes only the per-function
section symbols (`.text$*`, `.xdata$*`, `.pdata$*` - three per function with GNU
ld and `-ffunction-sections`, about 180 KB) with `$(CPREFIX)objcopy`;
`tools/symtrim_check.py` fails the build unless the headers (except
NumberOfSymbols/CheckSum), every section byte and every other symbol are
unchanged, so function and variable names stay. lld writes no such symbols (a
no-op locally); CI sets `SYMTRIM_REQUIRE=1` so a pattern that stops matching
fails the build. The exe build therefore needs Python 3 (`make PYTHON=...`).
The window code (ui, uihome, uisite, uisettings, uidetails, motion) is compiled
with `-Os`, everything else `-O2`. No scanf in the exe: the engine's STATS line
is parsed by the pure `src/app/statsline.c` (stricter than the old `sscanf`:
signs, extra spaces and values over 32 bits are rejected), `--workarea WxH` by
`parse_wxh` in ui.c.

Fuzzing (`tests/fuzz/README.md`): 11 libFuzzer targets over the byte parsers
(fuzz_dnswire, 3.1.0: DNS answer check, name reader, M1's certificate name
check and SAN name match; seeds include dohcert_vectors.h's certificates);
Linux/clang runs 8 of them, MSVC the 3 that include Windows headers (dns,
exclude, exclude list); `bash tests/fuzz/run-replay.sh` replays the seed corpus
with gcc + ASan/UBSan and needs no libFuzzer. CI: fuzz.yml (60 s per target).

C runtime: a local llvm-mingw build links ucrt, the CI release build uses
Ubuntu's `gcc-mingw-w64` and links msvcrt (the Makefile does not choose; the
toolchain does). The same source must work with both - see Conventions. To use a
WinDivert other than the pinned official one: `make WINDIVERT=<folder>` (layout
of the official archive: `include/`, `x64/`, `x86/`); the Makefile computes the
DLL/driver SHA-256 pins from that folder.

Quick checks without admin:
- `__COMPAT_LAYER=RunAsInvoker TurkishDPI.exe --engine <args>`: "Error opening
  filter: 5" means the filter compiled (only the driver needs admin); 87 means
  a filter syntax error. Better: `TurkishDPI.exe --engine --check-args <args>`
  (WinDivert.dll next to the exe) also checks what the filter diverts.
- `tests/probe_test.c`: DNS RTTs, learned block IPs, per-site TCP+TLS times.

Real end-to-end tests (admin, UAC prompt; close any running instance first; the
scripts refuse to run when another TurkishDPI runs and restore everything they
touch - read the safety rules in `tools/README.md` first):
`TurkishDPI.exe --selftest` then the `SELFTEST` lines in the log;
`tools/e2e.ps1` (2.x release check: logon-task round trip, selftest x64/x86, engine
alone, window/UIA pages, tray, second start, pause/resume, autostart toggle,
exit, copy without driver; `-DryRun` first; it walks the 2.x tab pages, so for
the 3.0 window use `tools/e2e_v30.ps1`, docs/E2E-V30.md), `tools/e2e_update.ps1` (a
relabelled older build updates itself to the published release),
`tools/measure.ps1` (start/pause/exit timings, diverted packets per connection,
latency). They replace the old `tools/uia_e2e.ps1`. The UIA probe they use is
built by hand (`tests/uia_probe.c`; the scripts never compile).
`tools/e2e_v30.ps1` extras (2026-12-08; four safety review rounds, NOT run
elevated yet): `-Published <folder>` runs every step with the zips of a GitHub
release (sums, zip layout, WinDivert pins via `-WinDivertDir`, exe version =
tag; pure helpers in `tools/e2e_v30_lib.ps1`) and needs
`-AcceptInstalledReplace` when the release is newer than the installed copy
(the Program Files copy is replaced during the run and restored by hash);
always: site cases (`.invalid` name, unreachable address, a real method
search) and measurements; optional: `-UiX86` (deletes and re-creates the logon
task around a 32-bit window pass), `-AskNetworkChange` (asks the person to
cut the network), `-PauseExpiry` (starts the copy in the update hand-over form
with `--start-paused-for 1`; not the tray command), `-Uninstall` (last step:
real uninstall with the test copy, then the two folders are re-created with
the recorded security in one call - a folder that exists again is never
adopted - and the files come back by hash). Before the installed app is
started again an owner gate checks every entry of the data and Program Files
folders (Administrators/SYSTEM; only paths this restore wrote are re-owned);
on a problem the app is NOT started, the run folder is kept and the exact
`-RestoreFrom` command is printed. uia_probe `--allow-uninstall <pid>` allows
invoke-id 412 only for a copy inside an e2e run folder. The update rehearsal
(`tools/e2e_updtest.ps1`, docs/E2E-UPDTEST.md) runs against the test
repository farmex441-temp/TurkishDPI-updtest. `tools/e2e_updtest_all.ps1`
runs its seven scenario runs from one elevated console: it changes nothing on
GitHub, polls the test repository's `releases/latest` every 60 s (unauthenticated,
a reserve of 15 of the 60 requests per hour is left for the test app's own
checks; a 304 answer still counts against the limit) and waits until the lead
has flipped `latest` for the next phase (status file says `flip=YES` / `flip=NO`);
it stops at the first scenario that is not exit 0 with a PASS restore step.

## Releasing

Bump `src/app/version.h` (string macros AND the three numeric
`TURKISHDPI_VER_*` macros: the updater compares the numbers, the exe's file
version comes from them), commit, push `main`, push a tag `vX.Y.Z` (tags with a
`-`, e.g. `v1.1.0-rc2`, become pre-releases). Since the one-click updater
exists, a pre-release carries a number BELOW the final version (the updater
compares three numbers; 3.0.0's pre-releases are `v2.99.0-rcN` with version.h
2.99.0): a copy labelled 3.0.0 would never see the final 3.0.0 as newer and the
Program Files copy would not be replaced by it. A pre-release tag sits on ONE
squashed commit on top of `main` with the working branch's tree at that time
(v2.99.0-rc1: dev/v30's tree), not on the working branch: tags are never
deleted, so they must not carry working-branch history. A pre-release is never
"latest", so released copies do not update to it. CI refuses a tag that differs from
version.h (a `-suffix` of the tag is ignored for the comparison), builds with
`SOURCE_DATE_EPOCH` = the commit time, runs the tests and the shipped exes
("smoke"), and the release job creates the GitHub Release as a DRAFT with
`TurkishDPI-<tag>-x64.zip`, `-x86.zip`, `SHA256SUMS.txt`, verifies exactly those
three assets (names, sizes, digests, sums) and only then publishes it
(`make_latest` for normal tags, never for pre-releases): the one-click updater
cannot see a half-uploaded release. Afterwards the `attest` job signs build
provenance for the two zips and `SHA256SUMS.txt` (users check with `gh
attestation verify <zip> --repo <owner>/TurkishDPI`); it runs in its own job
after the release is published, so a failure there changes nothing about the
release ("Re-run failed jobs" repeats only it). The `reproducible` job (two
builds from two folders, byte-identical exes) is deliberately not a
prerequisite of the release and shows only that the exe does not depend on the
build folder or time; the zips are not reproducible. A release that is already
published is never touched: the job refuses; "Re-run jobs" or `workflow_dispatch`
on a tag does not run the release job. Never delete or re-push a tag; publish a
new version instead. WinDivert is pinned to 2.2.2-A by SHA-256 in the workflow.
Text files in the zip get CRLF line endings, BENIOKU.txt a UTF-8 BOM (done in
the Package step; the repo files stay LF).

Local builds use clang (llvm-mingw) while CI uses GCC and MSVC, so GCC-only
warnings (e.g. `-Wmisleading-indentation` under `-Werror`) and MSVC's default C
mode (`/std:c17` is needed for C11) only show up in CI: push the branch and let
CI run before trusting "warning-free". The CodeQL, cppcheck and fuzz workflows
likewise first ran in CI only.

## Conventions and gotchas

- Code must compile with both msvcrt (CI GCC) and ucrt (clang): no `wcstok`
  with 3 args, use `_snwprintf` + explicit termination for bounded wide output,
  `%ls` for wide strings, `%lu` for DWORD.
- Test executables must not have "update", "install", "setup" or "patch" in
  their name: an unmanifested 32-bit exe with such a name is treated as an
  installer and demands elevation (hence `upd_swap_test`). build-tests.sh says
  so too.
- Engine stdout lines (all but `STATS`) are copied into the log by
  `engine_reader`. STATS: new fields are only appended after `xfull`; the app
  parses the first five (`packets https http excluded dns`).
- Pure engine logic (desync.c, policy.c, decide.c, engine_args.c, filtercase.c,
  parts of dns.c/exclude.c) stays free of WinDivert/Win32 so it can be unit
  tested; keep new decisions there, not in engine.c's loop. The same holds for
  the app's pure modules (startplan, learn, dnswire, diag, updpkg, updplan,
  ctlrules, netkind, netgate, evline, report, traypolicy.h): **a new controller
  decision goes into a pure module with NAMED SCENARIO TESTS** (a sequence of
  steps that tells the story, e.g. "flaky target after a recovery"), app.c
  only gathers inputs and acts. Every review round of 2.2.0 found its bugs in
  sequences (flapping, a result landing on another network, a dead preset
  reviving), not in single steps.
- UI colours (3.0.0 WIP) come only from the tokens (`ui_tokens.h` via
  `palette_t`): no literal `RGB(` in ui.c outside `sys_color` (the simulated
  high-contrast tables) and `mix`; change tokens.json, then run
  `python -I tools/gen_ui_tokens.py` and `python -I tools/tokens_check.py`.
  Every change of what the page paints must reach `cache_drop()` /
  `page_invalidate()` (the static layer also repaints itself when the
  `g_ui` state it was painted from differs); prove it with `--shot` against
  `--no-cache` (`--from`, `--race`).
- **Never call `announce` without the preset's engine running.** An engine
  state ("active"/"partial") must never be shown without that engine:
  `announce` refuses (`g_running_preset != p || !engine_alive()`), logs
  `announce_no_engine`, stops the engine, sets `g_start_due` and gives up with
  an error after 3 refusals in a row (no loop of starts). A path that stopped
  the engine for a check (`trial_link_ok`, the netkind confirmation) must start
  and re-check it before announcing.
- **Every start clears `g_start_due`** (`start_due_clear` in `scan_begin`,
  `manual_start`, `fast_start`): whatever start ran first answers the due one,
  no second scan follows; a start that is not the self-check's own resets the
  refusal count.
- **Log lines and EV lines carry codes only**: never a network id (the
  watchdog's new-network line has none), a host name of a user site, an
  address, certificate data (names, issuers, hashes) or proxy data (address,
  PAC URL). The log is admin-only but users paste it into issues.
- **report.h has no free-text field** and never gets one (no char array, no
  pointer); see Diagnostic report.
- **WM_REPORT must never be allowed through UIPI** (like WM_COMMAND): it is
  `WM_APP + 4` and carries no pointer; only the controller's own
  `app_report_take` text is shown. The UIPI allow-list stays `TaskbarCreated`
  + `WM_TRAY` (`TURKISHDPI_SHOW_MSG` is not on it either).
- **Proxy facts only when the shell user equals the process user**
  (`shell_user_same` == 1, `netgate_scrub_proxy`): under over-the-shoulder UAC
  the elevated HKCU is the admin's, not the logged-in user's, and a remote
  proxy there would read as a managed network.
- **The netkind control sites must be three operators with different issuing
  CAs** (now Google Trust Services, Microsoft, Apple; checked 2026-12-06): the
  agreeing-pair rule assumes two control sites never share a public issuing CA
  (no two Let's Encrypt or same-CDN sites). Re-check the issuers before
  changing `NETKIND_CTL` / `PROBE_NETKIND_EXTRA_CTL`.
- MSVC needs `/utf-8` for sources with Turkish string literals (app.c, ui.c,
  report.c, tests that compare them) when you build tests by hand;
  `tools/msvc_check.ps1` passes it already. Without it the files (UTF-8
  without BOM) are decoded in the system's ANSI code page: wide literals come
  out wrong and text comparisons can fail for reasons that are not bugs.
- Engine buffers are packed bytes: use `memcpy`, not misaligned pointer casts.
- `g_lock` guards `g_ui` and the command queue; file logging uses `g_log_lock`.
  Never hold `g_lock` across process waits, file I/O or message boxes.
- The UI talks to the controller only through `post_cmd`/`post_site_test`
  (they return tickets; the UI shows pending feedback until `cmd_done`
  reaches the ticket). Clicks of switches and tabs are POSTED (`WM_UI_CLICK`)
  and handled after the control's own message returned.
- **Every `CreateProcess` in the app uses `bInheritHandles=FALSE`** unless it
  passes its own handle list or holds `engine_spawn_lock` while handles are
  inheritable (engine start, `run_hidden` with output): a stray inheritable
  handle would reach the engine or schtasks and keep a pipe open.
- A cancelled probe, scan, start or site test records nothing: no learning
  record, no counter, no state change from `PROBE_CANCELLED` /
  `ENGINE_START_CANCELLED` (a cancelled `engine_start` is `-1`, which is
  non-zero: compare with `== ENGINE_START_OK`).
- The controller is the only source of the learning incumbent
  (`smart_set_winner`); learning code never decides what runs. Every record
  (`smart_record`, `smart_record_fast`, `smart_set_winner`, block-page
  learning) is guarded by `NK_ALLOW_LEARN` in `g_gate_allowed`: nothing is
  learned on a managed, captive or wrong-clock network.
- Update paths: the stage folder `%ProgramData%\TurkishDPI\update\` is admin-only
  and only the update code writes into it (manifest `staged.txt`, journal
  `journal.txt`; everything is re-verified before install, never trusted because
  it is "ours"); the ready event and the instance mutex go to the new process
  ONLY as inherited handles named on its command line (explicit handle list,
  validated by object type, inherit flag cleared on adoption); no update path
  opens a browser or calls `ShellExecute` (the last-resort box shows a URL as
  text); an automatic install never runs during a full-screen app, a busy
  controller or while the window is in use (`updplan_moment`: add a case and a
  test when changing it); a hand-over that is not confirmed always rolls back;
  the journal repair touches files only for the exe the journal names, by
  file identity (volume + file ID + SHA-256), never by name or version alone.
- UI controls live in ONE list (`uictl.h`: ids, pages, rectangles, dispatch);
  add a control there, not by extending an id range (`tests/uictl_test.c`
  checks that every control is dispatched, ids are unique and nothing overlaps).
  Ids are never renumbered or reused: a control that goes away leaves a
  retired id (`ID_RETIRED_211` was the automatic-method switch, 215 / 216 / 218
  the 2.x "Günlüğü aç" / "Gelişmiş ayarlar" / "GitHub" links; `uictl_retired`,
  `uictl_known` is 0 for them) and new controls are appended (the U3d block
  starts at 400). `do_click` is the one gate for every control action, however
  it arrived (mouse, Enter / Space, BM_CLICK, UI Automation Invoke, a queued
  `WM_UI_CLICK`): an unknown id, a control of another page, a hidden or a
  disabled one runs nothing ("not on this page, hidden or disabled"), a
  scrolled Ayrıntılar control out of view neither ("out of view"), nor "Kaldır"
  before it is armed ("not armed yet"); a hidden button that got the focus
  hands it to `page_safe`. Only shortcuts (`g_click_shortcut`, F5) pass. A new
  "dangerous" control gets its own arming rule there, not only a disabled look.
- `--ui-preview` evidence is the mock window, not the app: no controller, no
  engine, no tray, `g_ui` filled by `preview_fill`. Its `--sim-keys` results
  depend on the preview window keeping the foreground; several preview windows
  at once make runs flaky - run sims one at a time on an idle desktop, and
  never quote a preview run as a check of the real app.
- Elevated test scripts keep their backups in a protected folder (admin-only
  DACL, created by the script, a link or foreign owner is refused), select the
  processes they stop by their exe PATH (Program Files copy or the run folder,
  never by name), restore everything in a `finally` block and refuse to run
  next to a TurkishDPI that is not theirs. Never run them, or any `--ui-preview`
  window, while the owner is using the machine.
- Elevated code must not trust user-writable paths. Threat model: unprivileged
  code of the *same* user (same SID - "owned by the current user" is never
  trusted), other local users, the network/ISP. Rules:
  - trusted owners are only BUILTIN\Administrators and SYSTEM
    (`owner_is_trusted`); `sys_set_default_owner()` makes everything the app
    creates Administrators-owned regardless of local policy;
  - `sys_secure_dir(dir, users_read)`: handle opened with
    `FILE_FLAG_OPEN_REPARSE_POINT`; a folder someone else created first is
    moved aside (`.untrusted-<tick>`) and recreated; owner + protected DACL
    (SY/BA full, OW read-only, BU read only for the Program Files copy - the
    data folder is admin-only because it holds network history); entries not
    owned by BA/SY or that are links are removed through handles; if anything
    cannot be verified/removed it returns 0 and the app refuses to start;
  - deletions go through `delete_object` / `delete_tree_in`: open without
    following links, check the real location with `GetFinalPathNameByHandle`
    stays inside the root, delete by handle (FileDispositionInfo). Delete-at-
    reboot only in admin-only folders, after renaming the file aside;
  - the exe's own folder is NOT trusted (zips get extracted to Downloads):
    the logon task always runs the protected copy in `%ProgramFiles%\TurkishDPI`
    (`sys_install_copy`; `autostart_migrate` re-registers on every start when a
    task exists; what happens when the copy fails: see Logon task). Copy rules:
    only pinned drivers, hash checked on the very handle that is copied
    (`windivert_handle_ok`), single-link plain files only, the driver this OS
    needs must be present. The exe comes from `g_self_exe` (`lock_self_exe`:
    opened without delete sharing, path not truncated, same file as the mapped
    image - otherwise the app refuses to start); the engine is started from it
    and its image verified;
  - WinDivert.dll **and the driver this system uses** only from the exe's own
    folder, and only if their SHA-256 match the build-time pins
    (`WINDIVERT_DLL_SHA256`, `WINDIVERT_SYS64_SHA256`, `WINDIVERT_SYS32_SHA256`;
    Makefile computes them from the checksum-pinned archive and tracks them in
    `obj/wdpin.stamp`; CI sets `REQUIRE_WINDIVERT_HASH=1`). Checked on handles
    that deny writes/deletes (DLL until mapped, driver for the whole engine
    process); a pinned driver must exist (error 2), mismatch 1006, locked or
    quarantined 1920;
  - no static imports of non-KnownDLLs (winhttp, iphlpapi, dnsapi, bcrypt,
    gdiplus - the last is not a KnownDLL on Windows 7/8): `sysdll.c`,
    `gdiplus_load()` in ui.c, `load_system_dll()` from syslib.h (never a bare
    `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`: unpatched Windows 7
    rejects the flag with error 87); CI's "Check imports" step fails the
    build otherwise;
  - never `ShellExecute` from the elevated process (it resolves file types via
    the user-writable HKCU\Software\Classes): `launch()` = `CreateProcessW`
    with an absolute path (`explorer.exe` for URLs so the browser is not
    elevated, System32 `notepad.exe` for log/ini, `run_hidden` for schtasks);
  - single instance: mutex `TurkishDPI\app` in a private namespace bounded by
    the Administrators SID (`instance_mutex`), so it cannot be squatted;
  - window messages: only `TaskbarCreated` and `WM_TRAY` pass UIPI; `WM_TRAY`
    is acted on only as `traypolicy.h` allows (pointer on our icon or a
    keyboard anchor, never re-entered while a menu is open) and never leads to
    an action without a deliberate input in our own UI; never allow
    `WM_COMMAND`;
  - logon task XML: `<UserId>` is DOMAIN\user resolved from the token user's
    SID (`LookupAccountSidW`, not environment variables); the XML is written
    to the admin-only data folder and **closed before schtasks runs** -
    schtasks opens it without FILE_SHARE_WRITE, so any handle of ours with
    write access makes /Create fail with exit code 1 (the v1.2.0 bug); the
    file is deleted right after;
  - DNS learning for payment exclusion trusts only answers that match a
    tracked query (txid, port, the server it went to) or come from the clean
    resolver (the `trusted` decision in engine.c's DNS hand-over: race verdict
    `DNS_IN_PASS` or `dns_answer_matches`); malformed answers count as forged.
- Autostart is a Task Scheduler logon task registered from XML
  (`autostart_set`): no "AC power only", no 72 h limit. Its state is queried on
  the controller thread; the UI only reads the cache and posts `CMD_AUTOSTART`.
- The UI window allows `TaskbarCreated`/`WM_TRAY` through UIPI
  (`ChangeWindowMessageFilterEx`), otherwise an elevated tray icon disappears
  for good when Explorer restarts. Never `WM_COMMAND`: any unprivileged
  process could then post menu commands (exit, autostart, profile).
- Exit/uninstall call `stop_controller()` (sets `g_quitting`, joins the
  controller) before touching the engine or files.
- The clean resolver on a custom port is diverted with an exact
  `ip.SrcAddr == X and udp.SrcPort == P` clause (in `policy_build_filter`); a
  plain port rule would catch mDNS (5353) or QUIC (443).
- Known limits (be honest in docs/UI): IP-level blocks cannot be bypassed by
  DPI tricks; a network that inspects TLS itself (own CA, forced proxy) cannot
  be passed by any packet method and the app deliberately does not try (see
  Network kind); no Windows service mode (logon task instead - a service would
  need an IPC channel between session 0 and the UI, new attack surface);
  Windows only (WinDivert), no ARM64 (no WinDivert ARM64 driver). Discord was
  measured on 2026-11-08: web, gateway, CDN and updater (updates.discord.com)
  are DNS/SNI-blocked and open with the engine; voice (*.discord.media, UDP)
  is not blocked in Turkey and connects;
  WinDivert's signed driver itself gets generic "WinDivert" detections on
  VirusTotal (see Status), same as GoodbyeDPI/zapret. Payment protection
  relies on the SNI in the first TLS segment (or, without a name / with an ECH
  public name, on addresses seen in plain DNS answers); with browser DoH and a ClientHello split over two segments it may
  not apply (not measured yet, docs/SECURITY-REVIEW.md S6). IPv6 has only been
  exercised with synthetic packets (unit tests, fuzzing, `--check-args`), never
  on a real IPv6 line.
- The log is rotated at 1 MB on write (`log_write`), not only at start.

## Status / history

- v1.0.0/v1.0.1: first public release (single-file exe with embedded driver).
- v1.1.0 (rc2 published as pre-release): hybrid DNS, fastest DNS, narrow
  filter, honest latency metric, payment IP learning, no embedded driver,
  first bug-hunting round (21 findings).
- Branch `feature/hardening-autopilot` (merged into main, first released in
  v1.2.0): security hardening and autopilot work from
  docs/DEVELOPMENT-ROADMAP.md items 1, 2, 3 (partly), 5, 16. docs/ARCHITECTURE,
  PROJECT-ANALYSIS, SECURITY-REVIEW, DEVELOPMENT-ROADMAP and docs/design/UI-AUDIT,
  PREVIEW-PLAN are historical v1.1.0 snapshots (each says so at the top).
- v1.2.0: merge of feature/hardening-autopilot + feature/ui-redesign, then a
  /code-review round (driver pinning, TCP-first diagnosis), a bug hunt
  (10 findings) and a full security audit (14 findings: same-user attacker
  model for the data folder, handle-based deletes, mandatory pinned driver,
  self-exe lock check, no ShellExecute, private-namespace mutex, WM_TRAY
  guard, trusted-only DNS learning, gdiplus from System32, SID task user,
  persist-credentials: false in CI).
- v1.2.1: "start with Windows" fixed (the XML was still open for writing
  while schtasks read it -> exit code 1 on every toggle); screen-reader text
  for the painted pages and a name for the site box (checked with native UIA
  via tests/uia_probe.c); tray icon retried until Explorer accepts it;
  Windows 7 without KB2533623 (syslib.h) and TLS 1.2 for WinHTTP on 7/8.0;
  clear ARM64 message. Verified elevated with tools/uia_e2e.ps1 (since
  replaced by tools/e2e.ps1): selftest PASS, task created/removed, tray icon on
  the taskbar, clean exit.
- v2.0.0: own packet engine - GoodbyeDPI code removed; Shroudly core (MIT)
  for the IPv4 path, own DNS/IPv6/payment/CLI; an independent review found
  8 issues (clean NXDOMAIN dropped in the hybrid race, tlsrec close/reuse,
  option-parse crash, ...), all fixed; `--split-pos 2` reverse cut measured
  20/20 at ~150 ms on Türk Telekom and made preset 0. Verified elevated:
  selftest x64/x86 PASS (latency +6/-1 ms), 3 consecutive scans on preset 0,
  Discord endpoints, NXDOMAIN fast, tlsrec downloads close cleanly, UI e2e.
- v2.0.1: one-click update (see Key behaviours), exe version info no longer
  names GoodbyeDPI. Verified elevated with a build labelled 1.9.9 against the
  real v2.0.0 release: x64 and x86 replaced themselves and restarted as the
  release exe (byte-identical), Program Files copy not downgraded, a forced
  failure (exe held open without delete sharing) leaves the app running with
  the "failed" banner and the exe unchanged, 2.0.1 removes the `.old` file.
  The parser extracts every file of the real v2.0.0 zips (Info-ZIP deflate),
  120 Python-made zips and a .NET-made zip identically. (Windows PowerShell
  5.1's Compress-Archive writes backslashes in names; those zips are refused
  by design - releases are made by Info-ZIP in CI.) Released 2026-11-08;
  then a 1.9.9 build updated itself to the published v2.0.1 (byte-identical
  release exe, `.old` removed, Program Files copy refreshed to v2.0.1).
  v2.0.0 users must download 2.0.1 by hand once (no updater in 2.0.0).
  Elevated test scripts must stop the app before its engine: killing the
  engine first makes the app start a new one that is orphaned (suspended,
  outside the job) when the app is killed right after.
- v2.0.2 (released 2026-11-14; merge of seven work packages, each
  reviewed independently by a second reviewer before merging): engine
  correctness (large first segments, nameless ClientHello cut, payment
  precedence with ECH public names, never-valid decoy checksum, `--exclude`
  after the built-in list), hybrid DNS accepting LAN addresses from local
  resolvers, payment list loader/table hardening, controller/UI fixes (second
  start raises the window, pause survives settings, one exit path for
  interrupted scans and site tests, driver errors fatal after one attempt,
  idempotent pause/resume, windows hidden first on exit/uninstall/update),
  updater hardening (exe version must equal the tag and be newer, total
  download deadlines, own redirect handling, specific failure reasons, WinDivert
  files must match, texts replaced after the exe, exact leftover cleanup),
  build/CI (smaller exe, draft-then-publish release, tag guard, smoke job,
  one list of unit tests) and these docs.
  Verification: unit tests on x64/x86 and under ASan pass (13 tests).
  Elevated, 2026-11-14, developer's machine (Windows 11, Türk Telekom line,
  Ethernet), local llvm-mingw builds of the merged branch (the release exe is
  built by CI):
  - `--selftest` x64: PASS, blocked targets 3/3, average 164 ms, payment
    pass-through excluded=3, latency with/without engine -1 ms. x86: PASS, 3/3,
    109 ms, excluded=3, +2 ms.
  - Engine alone (preset 0) with Chromium 156 opening discord.com, roblox.com,
    wattpad.com, wikipedia.org, github.com: all opened; 109 ClientHellos seen;
    the largest first-segment payload was 1412 bytes (STATS maxpay). So no
    segment larger than one packet reached the engine: the large-segment path
    was NOT exercised on the real line; it is covered by unit tests and an
    independent 700,000-case invariant check only.
  - App: paused, then payment protection switched on -> "settings changed while
    paused: applied on resume", stayed paused, next start used the new setting;
    a second start brought the running window forward (from the tray and from
    minimized); a `--tray` second start stayed silent; exit hid the window first
    ("exit: window hidden, stopping"); a copy without WinDivert64.sys made one
    engine start, logged "driver error 2: stopping, no preset is tried or
    recorded", showed the text naming WinDivert64.sys and left the learned
    stats in the ini unchanged.
  - One-click update: a build of this branch labelled 1.9.9 updated itself to
    the published v2.0.1 in about 2 s through the new download code (manual
    redirect, version check): exe byte-identical to the release exe, licence and
    read-me texts installed, the moved-aside exe removed by the next start.
  - Reviews: every package was reviewed by a second engineer-agent; the engine's
    output for packets up to 1500 bytes was compared byte for byte with the
    released engine in 376,236 cases (no difference except the intended cut for
    ClientHellos without a usable name); the PE version reader agreed with
    Windows on 7,603 real binaries; the new download code fetched the real
    release files with a matching SHA-256.
  - NOT verified on a real system: double-click on pause/resume (code review
    only), the site-check interruption paths, unknown driver error codes, update
    failure/recovery paths (covered without elevation by tests/upd_swap_test.c),
    the download deadline on a throttled line, IPv6, other ISPs, Windows 7/8.1.
  - Known issue (fixed in 2.1.0, see the Logon task rule): starting a copy that
    lacks the driver file while "Windows açılışında başlat" is on removed the
    logon task although it already pointed at an intact Program Files copy.
  - Released 2026-11-14 (PR 5 merged as e864d33, tag v2.0.2). The first CI run
    of the reworked workflow failed on two toolchain differences that local
    builds could not show (GCC's -Wmisleading-indentation in
    tests/core/test_tcpdpi.c under -Werror; MSVC needing /std:c17 for a C11
    _Static_assert in exclude.c); after the fix all jobs passed, and the tag run
    created the draft, verified the three assets and published it.
  - Release exe built by CI (GNU ld, msvcrt): x64 1,842,861 bytes, x86
    1,834,600 bytes (v2.0.1 x64: 2,159,187); zips 392,039 (x64) and 438,314
    (x86) bytes. About 0.9 MB of that exe was a zero-filled `.data` section
    (objdump: .data 0xdb980, .bss 0xc40) - GNU ld with -fdata-sections; removed
    in 2.1.0 (no `-fdata-sections`; CI prints the sections, warning only; the
    CI-built v2.99.0-rc1 x64 exe stores 6 KB of `.data`).
  - Verified with the PUBLISHED files on the developer's machine, elevated:
    `--selftest` of the release exes PASS for x64 (3/3, 155 ms, latency -10 ms)
    and x86 (3/3, 110 ms, -5 ms); the installed v2.0.1 (Program Files copy
    started by the logon task) updated itself to v2.0.2 with one click in about
    2 s - exe byte-identical to the release exe, texts replaced (BENIOKU.txt now
    with BOM), the moved-aside exe removed, logon task intact, protection active
    afterwards. Assets match SHA256SUMS.txt; WinDivert files identical to the
    pinned ones.
  - Antivirus: local Windows Defender scan (signatures of 2026-11-14, real-time
    protection on) of both zips and both exes: no threats. VirusTotal was NOT
    checked for this release (its page required a reCAPTCHA); no numbers carried
    over from earlier releases.
- v2.1.0 (branch `release/v2.1.0`; plan phase 2, docs/IYILESTIRME-PLANI.md; 14
  work packages merged one at a time, each reviewed by an independent second
  agent, plus automatic updates, see below): R1 app.c split; U1 UI performance,
  Esc, banner ranks, window fit; T2 e2e tools and `make VERSION=`; A3 fast
  start; T1 fuzz/CodeQL/cppcheck/reproducible/attest; P1 probes (DNS id per
  attempt, parallel block-page learning, wire parser, IDN); L1 learning (ageing,
  speed order with incumbent, network id, pruning); E5 pure decision core, filter
  built from consumers, `--check-args`, graceful stop, IPv6 parity; A2
  cancellable probes and command tickets; E6 hybrid DNS NXDOMAIN hold; A4
  engine process and logon-task rules; U2 accessibility and keyboard tray; I1
  wiring (engine start results, cancel event, CI test lists); E4 tlsrec.
  S2 automatic updates (staged download, install at start or while locked,
  confirmed hand-over with rollback, no browser) merged last. The new version is
  2.1.0 (`version.h`).
  How it was verified: unit tests (26) on x64 and x86
  and under Linux ASan/UBSan, MSVC ASan runs of the Windows-only tests; each
  package was reviewed by an independent agent (several twice or three times);
  the E5 engine was compared with the 2.0.2 engine by a differential test with
  no undeclared difference; the tlsrec path was checked by an end-to-end model
  with loss and reordering; probes by 40,000 hostile async-WinHTTP rounds (half
  under ASan); the hybrid-DNS model, the tlsrec header translation and the
  other parsers by the fuzz harnesses. Window-based checks of the last UI fixes
  (posted clicks of switches/tabs) were desk-checked only, the "long
  differential sweep" for tlsrec was deferred.
  After those packages: `wp/c2-ci-fixes` and `wp/c3-swap-test` (first CI runs of
  the branch, see below), `wp/t3-probe-test` (the fake DNS server of
  probe_loop_test lost queries under load: `select()` instead of SO_RCVTIMEO)
  and `wp/s3-update-fixes` (second review of S2: the failure counter was reset
  before staging, the journal repair also ran in the handed-over child and in
  `--selftest`, a journal of another folder is now kept for 14 days for the
  copy it names).
  First CI runs (2026-12-03): GCC `-Wformat-truncation` in system.c's journal
  reader (now: a tag or path that does not fit, or a line longer than the
  buffer, makes the journal invalid) and in engproc_test; a libFuzzer
  dictionary that used CR/LF escapes (libFuzzer knows only the backslash, the
  quote and the hex-byte escape); bare `#` lines in the cppcheck suppression
  file (read as a suppression without id);
  cppcheck `memleak` for the reader context that engine_start hands to the
  reader thread (file-scoped suppression with the reason); CodeQL
  `cpp/path-injection` and `cpp/world-writable-file-creation` (command line of
  an elevated program, POSIX mode bits: excluded in
  `.github/codeql/codeql-config.yml` with the residual risk stated);
  upd_swap_test expected "the same user cannot write a placed file", which is
  false for the elevated runner account (the write attempt now runs under a
  restricted token with Administrators deny-only). `sudo apt-get install` in a
  workflow failed once with "Unable to locate package" (re-run fixed it).
  Elevated, 2026-12-03, developer's machine (Windows 11, Türk Telekom,
  Ethernet), local pinned x64 build of 64e4931 (before the four fix branches
  above): `--selftest` PASS, blocked targets 3/3, average 176 ms, payment
  pass-through excluded=3, latency with/without engine 84/88 ms, "engine: pid
  N, created in the job", "Engine: stdin watch active", stop with exit code 0
  in 0 ms; the self-test takes the full-scan path (decided t=2237 ms), the fast
  start was not measured. `tools/e2e.ps1 -Only task-roundtrip` PASS; its
  `selftest-x64` step skipped with "no x64 package in -Dist" although the
  package was found (the loop variable `$arch` was the script's `-Arch`
  parameter, a string[]; fixed after the release). Not run: x86 self-test, the
  other e2e steps, e2e_update.ps1, measure.ps1.
  Open after the last review (not a blocker, for the next version; addressed
  on `dev/v3` by S3, journal format 2, see v2.2.0): a
  journal kept for another folder can be acted on up to 14 days later, after
  that folder was changed by something else (the logon-task copy refreshed, a
  different zip extracted); the repair decides "old or new" only by comparing
  the tag with its own version. Harmless while every release pins the same
  WinDivert files. Planned fix: a `from <version>` line in the journal, repair
  only when the running version is `from` or the tag, otherwise drop it. Also:
  when the stage is gone and the tag equals the running version, every start
  logs rc -1 and keeps the journal until a new release is staged.
  Test scripts: after killing the app wait until no TurkishDPI process is left
  (plus a few seconds) before starting another copy; 3 s after the kill the
  instance mutex still existed and `--selftest` exited with 3 without a log
  line. Seen once, cause unknown: the installed 2.0.2, restarted through its
  logon task right after such a run while the machine was under heavy test
  load, logged "starting" and started its engine only 3 minutes later.
  NOT verified: the automatic-update flow on a real system (unit tests -
  updplan, upd_stage, handover, upd_swap - and stand-in processes only); IPv6 on
  a real line; the large-send path (segments over 1500 bytes were never seen on
  the real line); Windows 7/8.1; other ISPs; "confirmed" after an update only
  means the new controller runs, not its engine. Known issue carried: `packets`
  in STATS/UI is not comparable with 2.0.2 (narrower filter).
  Released 2026-12-03 (PR 6 merged as 15ea836, tag v2.1.0; the tag run built,
  drafted, verified the three assets, published and attested). Release exe
  (GNU ld, msvcrt): x64 1,158,531 bytes, x86 1,152,795 (v2.0.2 x64:
  1,842,861); zips 481,701 (x64) and 530,665 (x86) bytes. Assets match
  SHA256SUMS.txt, WinDivert files identical to the pinned ones.
  Verified with the PUBLISHED files on the developer's machine, elevated,
  2026-12-03: `--selftest` of the release x64 exe PASS (3/3, 144 ms, payment
  excluded=3, latency with/without engine 81/85 ms, controller up t=56 ms,
  decided t=1776 ms on the full-scan path). The installed v2.0.2 (Program
  Files copy) then updated itself to v2.1.0 with its own one-click update in
  about 2 s: exe byte-identical to the release exe, texts replaced, no
  leftover file, logon task intact; the new version took the fast start
  (engine up t=567 ms, verified t=1054 ms, decision reason=known_network
  t=1063 ms, autostart and DNS re-measured afterwards by t=1331 ms) and a
  blocked site opened. A v2.0.2 started after 2.1.0 had written the ini ran
  normally (start to decision 2 s), so the 3-minute start seen earlier under
  test load was not reproduced.
  Still NOT run on a real system: the automatic (no click) update path of
  2.1.0 itself - staging, install at start / while locked, hand-over with
  confirmation, rollback (tools/e2e_update.ps1 with builds labelled 1.9.9 and
  9.9.9 can do it now that a release >= 2.1.0 exists); x86 on a real system;
  VirusTotal and a Defender scan of the 2.1.0 files.
- v2.2.0 (built on `dev/v3`; never released on its own: on 2026-12-07 the
  owner decided that it ships inside 3.0.0, and `dev/v30` contains it). Plan: docs/GELISTIRME-PLANI-V3.md (wave
  1: K1, K2, K3, N1, S3, UF; wave 2: P1, F1). Merged, each package written by
  one agent and reviewed independently by another, with fix rounds:
  - K3 engine (dns.c, decide.c/.h, engine.c/.h, engine_args.c): a repeated DNS
    question keeps its live entry; IPv4 UDP fragments skip the DNS path (hybrid:
    inbound first fragments from 53 / the clean port dropped); decoy-hurt watch
    with tlsrec; unsigned STATS counters; note queue + writer thread;
    `Reset distance:` line.
  - S3 update journal (updplan.c/.h, system.c, update.c): format 2 with file
    identities, repair only for the journal's own old/new exe, per-file
    rollback/complete rules, 2-day keep window, 2.1.0 journals never acted on,
    cleanup keeps journaled aside files, one 5 s wait budget. Closes the open
    point of the v2.1.0 review below.
  - K2 learning (learn.c/.h, smart.c): clock-jump cap, Wilson score, classes
    with the floor, one 0.95 forgetting factor, successes rounded down, no
    revival of an idle dead preset, fast start once a day (`fs`).
  - K1 controller (ctlrules.c/.h, app.c, config.c, engine_proc.c): pure rules,
    partial mode with ways out, no result on another network's data, `Sites=`
    vs `Targets=`, `config_save` writes only changed keys.
  - N1 network kind (netkind.c/.h, probe.c/.h, diag.c/.h, sysdll.c/.h) and P1
    wiring (app.c, netgate.c/.h, evline.c/.h, ui.c, uictl.h): H1, the
    managed-network gate, EV lines, announce guard, "profil" -> "yöntem",
    diagnostic report window; F1 report builder (report.c/.h).
  - Also on the branch: docs/arastirma/*, docs/design/tokens.json,
    tools/tokens_check.py, docs/design/V3-SPEC.md (v3.0.0 UI spec only).
  Verification: unit tests (31) pass on x64 and x86 with a local llvm-mingw
  (clang) build; both exes build without warnings; the pure parts were fuzzed
  by the reviewers (update-journal parser 1.9 M cases, netkind parsers 2-3 M,
  report builder 2 M structs under ASan/UBSan, EV formatter 2 M, netgate state
  machine 5 M random steps); `--ui-preview` screenshots of the new states and
  the report window were looked at; the manual tool `tests/probe_test.c` run
  unelevated on the developer's line gave verdict `open` for the three control
  sites; the three control sites' issuers were checked to differ on 2026-12-06.
  Its code first ran elevated, on a real line, inside the 3.0.0 runs of
  2026-12-07 (below; real starts with H1). Still NOT verified: a real managed /
  captive / proxy / school network, antivirus HTTPS scanning, a real
  interrupted update, a real over-the-shoulder UAC case; the 20 s confirmation
  and the 2/30 min re-checks only in unit scenarios; Windows 7/8.1; other ISPs;
  IPv6. Known gaps the reviewers accepted: the update
  repair on FAT/exFAT fails safe (no repair); a 2.1.0 copy running while a
  journal is kept acts on it by 2.1.0's rules; during the grace after a
  partial recovery a different target failing is masked for a few checks; an
  undetected captive portal with one self-signed certificate reads as managed
  until the login; local filter vendors' corporate gateways are missed (read
  as local software).
  CI (draft PR 7 from `dev/v3`, 2026-12-06): the first run found a GCC
  built-in name clash (a static `yn` in report.c), advapi32 missing from the
  MSVC link of probe_loop_test (probe.c reads the registry now) and a cppcheck
  doubleFree report on `rpt_copy` (SetClipboardData ownership; restructured,
  one inline suppression). The run after those fixes passed every job (tests
  with GCC, MSVC ASan, Linux ASan/UBSan, cppcheck, fuzz, build x64/x86, smoke,
  reproducible) except CodeQL, which flagged two "offset used before range
  check" loops in `ev_str`; the bound is tested first since then. A local
  `tools/msvc_check.ps1` run (every source, all 31 tests under ASan) was clean.
- v3.0.0 (built on `dev/v30`, draft PR 8; `version.h` said 2.99.0 from b98ba10
  until the release bump to 3.0.0, 2.99.0 being the number of the pre-releases). The new window of docs/design/V3-SPEC.md
  in work packages, each written by one agent, reviewed by another and fixed
  in review rounds before merging: U3a (design tokens, motion_test), A3
  (controller hooks: timed pause `CMD_PAUSE_FOR`, user-site removal
  `CMD_SITE_REMOVE`), U3b (home screen from codes, page navigation, home
  motion; uihome.c), U3c (Ayrıntılar as one scrolling page; uidetails.c), U3d
  (Ayarlar, Sitelerim with removal, the uninstall confirmation page, the
  version row; uisettings.c, the `do_click` gate for every control, Sayaçlar in
  the report) and U3e (Site kontrolü page with codes and cancel, tray menu with
  "1 saat duraklat" and the new tooltip; uisite.c, traypolicy.h). Also merged:
  docs/design/D1-SIFRELI-DNS.md (design only, nothing built). What each part
  does is in Key behaviours above (Home codes, Ayrıntılar page, Removing a
  user site, Ayarlar and the uninstall page, Site kontrolü, Tray menu and
  tooltip, Timed pause, the 3.0.0 notes of Updates, Diagnostic report and
  Accessibility and tray).
  Verification: the unit tests (37 with L2's reach_test) build and pass with a local llvm-mingw
  build on x64 and x86, and the MSVC + ASan check (`tools/msvc_check.ps1`)
  ran on the packages; the pure UI parts (uihome, uidetails, uisettings,
  uisite, traypolicy, uictl) are pinned by those tests; `--ui-preview` layout
  reports, `--sim-keys` runs and screenshots of the scenarios were looked at
  by the authors and reviewers; CI ran on earlier heads of the branch (the
  result for the latest head is in PR 8, not repeated here).
  (Nothing of this had run as the real app at that point; the two elevated
  runs below say what has been verified since and what still has not.)
  The controller-side bookkeeping in app.c (site codes, cancel paths,
  `site_remove_command`) has no unit test; it was checked by review only.
  Merged after that: L2 (unreachable built-in targets, method-change
  diagnosis, the "Doğrulanamıyor" state, a block-page list per network) and H5
  (lazy window on a quiet start, the argument check `startplan_args`); H5's
  real `--tray` start, the logon task and the update hand-over with the new
  argument check were NOT run (preview and unit tests only).
  U3f (wanted focus, focus cues, crisp borders, two-line notices) and the
  engine option names `--resolver`, `--resolver-port`, `--resolver6`,
  `--resolver6-port` are merged too (preview and unit tests only).
  A whole-branch bug hunt by three independent reviewers (controller, window,
  engine + security) found no memory-safety, TOCTOU or option-injection defect
  in the changed code; its logic findings are fixed in K4 (controller, four
  rounds, see "Controller rules from the whole-branch bug hunt") and U3g
  (window, decision 16.27), each re-reviewed. The elevated end-to-end kit for
  3.0.0 (`tools/e2e_v30.ps1`, `tools/e2e_common.ps1`, `tests/uia_probe.c`,
  docs/E2E-V30.md; restores the installed copy on every exit path, a test
  build must be labelled lower than the installed version: `make
  VERSION=2.0.99`) is merged after two safety reviews (its two real runs are below). probe_loop_test no
  longer depends on thread scheduling under heavy CPU load (it failed there,
  not a product bug). Until the runs below, all of this was checked by unit
  tests, preview, local builds, MSVC/ASan and CI only.
  U3h (reviewed, "safe to include") makes the tray icon and the report window
  follow a DPI change and keeps the app reachable while the report is open.
  First elevated run of 3.0.0 on the real line (2026-12-07 17:29, developer's
  machine, Windows 11, Türk Telekom, Ethernet; local llvm-mingw builds of
  c4d5568 labelled 2.0.99; kit result PASS=11 FAIL=2 WARN=1, installed 2.1.0
  restored: every file, the logon task and the ini SAME, protecting again):
  - `--selftest` x64 PASS: blocked targets 3/3, average 168 ms, payment
    pass-through excluded=3, latency with/without engine 0 ms. x86 PASS: 3/3,
    113 ms, excluded=3, -2 ms.
  - Quiet `--tray` start (H5): tray icon 73 ms after the process start,
    engine up 348 ms, verified and active 899 ms; before the first show 38
    modules, no gdiplus.dll, no child window, 4.3 MB private / 15 MB working
    set (5.7 / 18 MB after the decision); first show from a tray click with
    its content after about 1.2 s (includes the probe's own start).
  - Passed in the real app: the window walk by Invoke and by keyboard (every
    page, focus rules), two site checks (out=untouched) and a check cancelled
    by "İptal" and by Esc, the payment switch with its question box (No, Yes,
    back on; ini and log follow), the autostart switch twice (task removed and
    re-created with the expected principal, trigger, no battery or time
    limit, Program Files copy), the uninstall page left by Esc and "Vazgeç",
    the report window (no site/user/computer/network name in the text), exit.
  - The two FAILs were kit faults (PowerShell 5.1's `.Count` of a single
    object; the tray-menu highlight read through UIA focus; a check against a
    hidden window), so that run did not verify the tray menu, pause/resume or
    removing a site - the second run did.
  Second elevated run, same day 18:19, same builds, kit repaired
  (wp/e2e-v30-fixes, two safety reviews; docs/E2E-V30.md): PASS=14,
  FAIL=0, no WARN, no NOT TESTED line, 2 min 20 s; installed 2.1.0 restored
  (all SAME) and protecting again.
  - `--selftest` x64 PASS (3/3, 166 ms, excluded=3, -6 ms), x86 PASS (3/3,
    116 ms, excluded=3, +2 ms). Quiet start: icon 81 ms, engine up 342 ms,
    active 862 ms; 4.1 MB private before the first show.
  - Now verified in the real app as well: every tray menu command chosen by
    keyboard (Bir siteyi kontrol et… opens the window on Site kontrolü,
    Duraklat, Devam et, 1 saat duraklat, Çıkış); pause by window and by tray:
    an engine child was seen before each pause, gone after it ("engine
    stopped: exit code 0"), and back after each resume through the fast path
    ("fast start: trigger=resume", new engine pid, active again in 812-859
    ms); the toggle reads "Devam et" / "Duraklat", the tooltip "Duraklatıldı"
    and, for the timed pause, "Saat 19:21 olunca devam eder" with the grayed
    menu line and the resume time 60 minutes ahead (log "paused for 60
    minute(s)", `EV type=pause act=start min=60`); a user site removed in
    Sitelerim (row gone, ini and log follow); exit through the tray menu.
  - Still NOT verified on a real system: the timed resume itself (nobody
    waited an hour; `ctl_pause_due` is unit tested), a site check that needs
    a method search (out=settled) or ends in a verdict other than "opens",
    K4's network-change rules (the network was not changed), U3h's DPI
    change, mouse wheel / live theme switch, the update hand-over, uninstall
    (only the way back out of its page), IPv6, other ISPs, Windows 7/8.1, a
    screen reader. The elevated run of 2.2.0 alone (dev/v3) was not made;
    dev/v30 contains it.
- 2026-12-07 evening/night (dev/v30). Pre-release `v2.99.0-rc1` published
  (GitHub pre-release, not latest; installed 2.1.0 copies do not update to it):
  tag a71beaa = one squashed commit on `main` (bcde852 = v2.1.0) with b98ba10's
  tree. Checked on the published files: both zips match SHA256SUMS.txt, their
  WinDivert files are byte-identical to the pinned 2.2.2-A ones, both exes
  carry file version 2.99.0 and draw in `--ui-preview`; CI green (in the round
  before publishing `engproc_test` failed once on timing and passed on re-run;
  cause fixed in 198d375, below); local Defender scan (signatures of
  2026-12-07, real-time protection on) clean. NOT done: the published exes were
  not run elevated as the real app (the two runs above used local builds of
  c4d5568: same `src/`, only version.h differs), VirusTotal not checked, no
  update from 2.1.0.
  Owner decisions that day: no separate 2.2.0 release (2.1.0 -> 3.0.0); C1
  (`ctl.c` move + random-event invariant tests) goes to the 3.1.0 branch; a
  second pre-release `v2.99.0-rc2` when fixes accumulate; the GitHub repository
  description no longer calls the project GoodbyeDPI-based.
  Four independent bug hunts over everything changed since v2.1.0
  (controller; window; update/system; engine/DNS/network kind), each finding
  checked by a second engineer. Merged after rc1 (b98ba10..dea0b44, reviewed,
  none of it run elevated): `engine_start` counts an engine that confirmed and
  died at once as started (198d375; `engproc_test` forces the losing order);
  the watchdog's offline verdict runs the network-kind diagnosis (07c711e);
  the managed-network texts name both the network and a filtering program on
  this PC (a02c5da); report `ipv6` / `dns_forged` filled, provider and latency
  lines removed, 0 hops = "yakin" (433daac, bf4395d); the uninstall note says
  other programs may use the WinDivert service (9495d8f); comments (the
  Türk Telekom block page and port-53 interception seen only on that ISP;
  decide.c's dropped-fragment cost).
  The five window findings (B1-B5) were real (each reproduced in preview mode
  with simulated keys/clicks) and are fixed on wp/y1-window (239570c, 7306c23,
  ce0f415, 4fcc969, 971305c; merged 03c4f84): see "Window input rules" in Key
  behaviours. A second engineer reviewed them (GO; nits fixed in d15fe5a:
  triple click, ignore window capped at 500 ms, a held report dropped when a
  report window is open); 16 new preview runs in smoke.ps1 (a477ded). NOT
  tried in the real app, with a real mouse, real key auto-repeat, touch or a
  screen reader. Local verification chain on a477ded (37 unit tests x64/x86, both
  exes 0 warnings, token checks, MSVC check): all good; the CI result for
  the head is in PR 8. Older behaviour kept: the tray `command()` still runs while a
  confirmation box is open.
  The update/system hunt found no defect: by code reading and unit tests the
  2.1.0 -> 3.0 hand-over is compatible (hand-over core byte-identical to
  v2.1.0; `startplan_args` accepts every command line 2.1.0 writes); no
  cross-version run of real binaries exists yet (a rehearsal against a
  separate test repository is being prepared). The final tag needs version.h
  3.0.0.
  Deferred to 3.1.0 (3.1.0 took the DNS flush, the network-kind DNS bound and
  the offline re-check; the rest stayed open, see the v3.1.0 entry): an engine that dies right
  after activation should feed the crash rule instead of recording failures
  (with C1); no system-wide DNS flush on the watchdog path; bound the
  network-kind DNS look-ups; IPv6 fast fallback / shorter per-address connect
  timeout; the watchdog's offline branch re-checking control after
  `engine_stop`; "Bu seçim bu ağ için hatırlanır" is untrue for a shared
  network id; per-root override memory (needs the issuer id in the ini - owner,
  privacy statement). Before the WinDivert pin ever changes: a journal kept for
  retry can be cleared by `stage_clear`.
  Later the same night (2026-12-08): a failed engine process creation got its
  own home row ("Koruma başlatılamadı", merge 8119748; reviewed, preview and
  unit tests only, no real blocked start). Exe size: the CI x64 exe was
  1,542,136 bytes in rc1 (+383,605 over v2.1.0: 58% code, 27% symbol table);
  after the size package (section-symbol trim, `-Os` for the window code, no
  scanf - see "Exe size" in Build & test; reviewed) CI builds 1,280,859 bytes
  (+122,328 over v2.1.0; x86 1,364,293), `symtrim_check: ok: 3276 section
  symbols removed, 1287 function names kept` (x86: 1091 removed, 1297 kept),
  reproducible job and smoke green on 838ca8a. 38 unit tests. The update
  rehearsal kit (tools/e2e_updtest.ps1, docs/E2E-UPDTEST.md) is on dev/v30;
  the test repository farmex441-temp/TurkishDPI-updtest holds test releases
  v2.1.0 and v2.98.0-v2.98.2 built from history-free commits (never real
  releases). Not run elevated yet.
  Open for 3.0.0 at that time: rc2, runs of the published files, VirusTotal,
  the update rehearsal, version.h 3.0.0 and the release notes (draft:
  docs/RELEASE-NOTES-3.0.0.md); see the v3.0.0 entry below. For 3.1.0: M1 and A4 (built later on dev/v31 and shipped in 3.1.0; C1 was
  not built). H2 (scan timeouts) waits for data: H0 is read
  (docs/GELISTIRME-PLANI-V3.md section 10) but there are only 8 EV lines.
- v3.0.0 (2026-12-11). The release is the code of the second pre-release
  `v2.99.0-rc2` (published 2026-12-08; CI-built exes x64 1,280,859 and x86
  1,364,293 bytes, zips 579,834 and 650,480 bytes) plus the version bump
  (`version.h` 3.0.0, string and numeric macros); after rc2 only test tools
  and documents changed. The 3.0.0 exe differs from the rc2 exe by a few
  bytes at most (file version, embedded strings); a document that states the
  size of 3.0.0 must say "rc2 figure" or take the number from the release.
  Release notes: docs/RELEASE-NOTES-3.0.0.md (also the GitHub release body).
  Verified on a real system: exactly what the 2026-12-07 entries above say
  (two elevated runs with local builds). Everything below is NOT recorded
  here until someone writes the result in:
  Published-file run (2026-12-11, elevated, developer's machine: Windows 11,
  Türk Telekom, Ethernet; `tools/e2e_v30.ps1 -Published` with the rc2 release
  files, their SHA-256 checked by the kit): the full run passed 16 of 18
  steps (428 checks). The two failed steps were kit faults - card texts of
  2.x expected, and a press sent while another program had the foreground -
  and passed with the fixed kit the same day on the same files (site-check
  3 runs of 3, site-cases 1 of 1). `--selftest` x64 PASS (3/3, 164 ms,
  excluded=3, 81 ms with the engine against 91 ms without), x86 PASS (3/3,
  111 ms, excluded=3, 63 against 67 ms); quiet start, window walk, pause and
  resume, a 1-minute timed pause running out by itself (resumed, engine
  running), settings, report, exit, the x86 window; site checks ending in
  "Adres bulunamadı" (no_dns) and "Bu engel aşılamıyor" (ip_block) without a
  search. Memory, x64, hidden and idle for 60 s: app 8.55 MB private / 5 MB
  working set, engine 2.77 / 9.63 MB. The installed 2.1.0 was restored
  unchanged after every run. Not tested in these runs: a site check that
  needs a method search (the site opened with the running method), network
  change, uninstall.
  Update rehearsal (2026-12-11, elevated, same machine; `tools/e2e_updtest_all.ps1`
  against the test repository `TurkishDPI-updtest`: the published 2.1.0 exe
  as the starting copy, test releases v2.98.x built from the 3.0 code): S1
  PASS (one click 2.1.0 -> 2.98.0: banner pressed, downloaded, verified,
  staged, installed, both sides confirmed, new exe byte-identical to the
  release exe, protection active again); S2 PASS (automatic path: staged
  without a click, not installed while the user may be at the screen,
  installed at the next start before the engine, silent `--tray`,
  byte-identical, protection active); S3 (rollback by the 2.1.0 code from
  the broken v2.98.1): every check passed - never confirmed, ended after
  90 s, rolled back, strike 1 keeps the package, strike 2 blocks the tag,
  restarts install nothing, final exe is 2.1.0 - except the exe-hash check
  right after the rollback, which the kit could not read (the old process
  holds the exe with DELETE access and FILE_SHARE_READ only, so
  `Get-FileHash` got a sharing violation; the kit now reads with
  ReadWrite+Delete sharing, `Get-FileShaEx`, not re-run). NOT run: S4
  (rollback by the 3.0 code), S5 (update during a timed pause), S6/S6b
  (recovery after a blocked tag) - i.e. every path where the 3.0 code is
  the side that receives an update - and the update to the real 3.0.0
  files. Earlier attempts the same day failed on kit faults only
  (`FindWindowW(class, $null)` passes "" in PowerShell 5.1; a minimized
  window has no banner button).
  Released 2026-12-11 (published 16:03 UTC): main received dev/v30's tree as
  one squashed commit (13e0128, parent the v2.1.0-era main), tag `v3.0.0`;
  the tag run built, tested, drafted, verified and published it (Latest).
  Published files checked the same evening on the developer's machine, not
  elevated: both zips match SHA256SUMS.txt (x64 580,275 bytes, x86 651,135);
  exes x64 1,280,347 bytes (SHA-256 31bb9d29...a42cd6) and x86 1,363,269
  (29c5e0ec...23d86e); every WinDivert file byte-identical to rc2's; PE file
  version 3.0.0 on both (`updpkg_test --pe-version`); `--ui-preview active
  --shot` of both exes exit 0; local Defender scan (signatures 2026-12-10,
  real-time protection on): no threats. NOT done: `--selftest` or any
  elevated run of the published 3.0.0 files (the rc2 files with the same code
  were run, see above), VirusTotal, and the self-update of the installed
  2.1.0 to 3.0.0 had not happened yet when this was written (copy still
  2.1.0 twenty minutes after the release; its next check was due about 6 h after
  its last start). Observed later: at 2026-12-12 01:10 local time the
  installed copy (Program Files, started by the logon task) replaced itself
  with 3.0.0 - the exe is byte-identical to the release exe (same SHA-256),
  BENIOKU.txt replaced, WinDivert files untouched, app and engine processes
  running again from 01:10/01:11, logon task present, and discord.com,
  www.roblox.com and www.wattpad.com answered HTTP 200 right after (curl,
  TLS set-up 0.18-0.26 s). Seen from outside only (file version, hash,
  processes): the admin-only log was not read, so whether it was the
  automatic path or a click is not proven (nobody was known to be at the
  machine). PRs 7 and 8 were closed without a merge; merged remote
  branches were deleted; dev/v30 keeps the commit history.
  Uninstall through the new confirmation page has not been run on a real
  system (only the way back from the page was tried) and was not before the
  release. Unit tests at the release: 38 (x64 and x86); the bump itself was
  checked by building both exes with llvm-mingw, running all unit tests,
  `tokens_check.py`, `gen_ui_tokens.py --check` and the PE file version
  (`updpkg_test --pe-version <exe> 3.0.0`).
- v3.1.0, published as PRE-RELEASE `v3.1.0-rc1` on 2026-12-11 (not a normal
  release; the status was decided by the lead agent and is not confirmed by the
  owner). Built on `dev/v31` (dev/v30 merged in several times) and prepared on
  `wp/rel-310`: `version.h` stays 3.1.0 (string and numeric macros), so the rc1
  exes call themselves 3.1.0; no product logic changed in the release branch.
  Why a pre-release: no 3.1.0 build has ever run on a real system (not
  elevated, not on a real line); it is covered by unit tests (40, and 11 fuzz
  targets), CI (incl. the smoke job running the built exes in preview
  scenarios) and independent reviews only. 3.0.0 stays the current release
  ("Latest"); the updater looks only at the latest normal release, so
  installed copies are NOT offered the pre-release (download the zip by
  hand). The final v3.1.0 is to be tagged from the same code after one
  elevated run on a real system passes; a defect found by that run ships as
  3.1.1. (A copy installed by hand from rc1 already calls itself 3.1.0 and
  will not be moved to the final 3.1.0 by the updater; with identical code
  that is harmless.)
  rc1 as published (2026-12-11): tag `v3.1.0-rc1` on the squashed commit
  10f030b (dev/v31's tree, parent 13e0128; not on main - the final release
  fast-forwards main to it or to a successor). Zips match SHA256SUMS.txt
  (x64 591,320 bytes, x86 663,741); exes x64 1,300,707 bytes (SHA-256
  1e156a91...98ea18), x86 1,388,775 (0d8924ef...3b15c9); WinDivert files
  byte-identical to 3.0.0's; PE file version 3.1.0; `--ui-preview active`
  exit 0 for both; local Defender scan: no threats; `releases/latest` still
  answers v3.0.0.
  Release notes: docs/RELEASE-NOTES-3.1.0.md (also the GitHub release body).
  Contents: M1, the encrypted-DNS measurement (D1 section 0; dohm.c, dohreq.c,
  m1.c; key `DohMeasure`, `[net_]` du/dd/dm/dt, report fields `udp_clean_ok` /
  `doh_ok`, `EV type=dohm`; see Key behaviours); A4, the attention check and
  standby interval (D3 section 0; ctl_attention, ctl_watch_interval_ms,
  ctl_standby_backoff; G4a: a pulled watchdog round's length ends at the loop
  top, `g_wd_ran_end`); and the "small package" of the 3.0.0 bug hunt's
  deferrals: the watchdog drops only the probed names from the DNS cache
  (`probe_flush_dns_names`), probes the control sites again without the engine
  before it says offline and shows "restarting" (`ctl_wd_link`, `g_scan_hint`),
  and the network-kind DNS queries run in parallel under the run's deadline.
  Each package was reviewed independently before merging.
  Known limits; the decisions were taken by the lead agent during unattended
  work and were not confirmed by the owner: (a) the crash rule (more than 3
  engine exits within 10 minutes lead to a scan or give-up) does not cover an
  engine that dies right after activation - the deferred 3.0.0 hunt item
  "such an engine feeds the crash rule", planned with C1, was NOT built; (b) C1 (`ctl.c` move + random-event invariant tests) was
  dropped from 3.1.0 and the pure rules stay in `ctlrules.c`; (c) the DoH leg
  (using encrypted DNS for real resolution; D1 packages L1-L4) was dropped:
  only the measurement M1 shipped. Also still open from the 3.0.0 deferrals:
  IPv6 fast fallback, the "Bu seçim bu ağ için hatırlanır" sentence for a
  shared network id, per-root override memory, the update-journal deletion
  case; H2 (scan timeouts) waits for data.
  Verification before the release preparation (on dev/v31): unit tests x64/x86
  (-static), both exes without warnings, token checks, the dev/v30 preview
  smoke lines by hand; M1 against the real endpoints with `tests/doh_probe.c`
  (not elevated); CI. The small package's watchdog changes were reviewed by a
  second reviewer. The unit-test list holds 40 tests at the release (3.0.0: 38).
  NOT run on a real system when this entry was written: no elevated run of a
  3.1.0 build, so neither the app's DoH contact on a real line, nor A4's
  pull-forward / standby timing, nor the watchdog's "restarting" re-check
  path has run for real; M1's exe-growth target (<= 20 KB x64) and A4's "is it
  worth it" count are not measured; Windows 7/8.1 not tried. What was run is
  recorded here by whoever ran it:
  No 3.1.0 build has run on a real system (see the reason above). The only
  piece that touched a real line: the DoH request code (`tests/doh_probe.c`, same functions as M1) ran once on the developer's line (Türk Telekom) in a stand-alone test tool, without the app and not elevated: Cloudflare ok (TLS set-up 183 ms, HTTP 200, 252 ms), Google ok (178 ms, HTTP 200, 237 ms), both in parallel doh_ok=2 in 219 ms; certificate chain and DoH name accepted for both; the loopback fake confirmed the name check closes the request before anything is sent.
  The update from 3.0.0 to 3.1.0 has not been tried: pre-releases are not
  offered by the updater, so there is nothing to try yet.
- Size and memory of the released v2.0.1 (measured 2026-11-14, idle): exe
  2.16 MB, x64 zip about 0.57 MB; app process 16 MB working set / 7 MB private,
  engine process 3 MB / 2 MB (README quotes these; do not quote older figures).
- After rc2 (released in v1.1.0-rc3 and v1.1.0): second bug-hunting round - app layer
  (17 findings: folder-security race, laptop autostart, tray icon after
  Explorer restart, manual mode overridden by site test, watchdog balloon
  loop, validated block IPs, absolute System32 paths, non-elevated browser,
  controller join on exit, DPI sizing) and engine (exact clean-DNS filter
  clause instead of a port rule, payment IPs learned from clean-resolver
  answers too, built-in block IPs independent of argument order).
- v1.1.0-rc3 / v1.1.0: engine STATS from a reporter thread, self-test checks
  payment exclusion and engine latency, AV hygiene (no long sleeps, BMP icons,
  symbols kept).
- Verified on the developer's network (Turkish ISP, DNS block page
  195.175.254.2) with `--selftest`: blocked targets 3/3, TCP+TLS ~150 ms,
  fastest clean DNS OpenDNS 42 ms (Yandex 96 ms), payment connections passed
  untouched (excluded=6), engine overhead ~9 ms (247 vs 238 ms).
- VirusTotal: release zip 3/68, all three are WinDivert-driver labels
  (Elastic Rootkit.WinDivert, Kaspersky not-a-virus RiskTool, Lionic
  Riskware) that every WinDivert-based tool gets. The v1.0 single-file exe was
  3/55 (embedded driver), rc2's exe 3/71 (ML "dropper"); the rc3 changes
  target those heuristics. v1.2.0 (2026-11-08): x64 zip 3/68 (the same three
  WinDivert labels), `TurkishDPI.exe` alone 1/71 (Elastic ML "Malicious (high
  Confidence)"; Microsoft, Kaspersky, ESET, BitDefender etc. clean), local
  Defender scan clean. v1.2.1: x64 zip 3/68 (same WinDivert labels), exe
  alone 2/71: Elastic ML plus Microsoft cloud ML `Trojan:Win32/Wacatac.B!ml`
  (a generic label for new unsigned binaries; local Defender without cloud
  protection is clean). It blocks the download in Edge and Chrome (Chrome
  hands downloads to Defender; Google Safe Browsing itself reports the URL
  clean). False-positive report sent 2026-11-08, submission ID
  89a9c5f0-2095-46ea-b5b0-f9f4a55ae401 (status at https://www.microsoft.com/en-us/wdsi/submission/89a9c5f0-2095-46ea-b5b0-f9f4a55ae401;
  cloud label then `Program:Win32/Wacapew.A!ml`, determination pending).
  v2.0.0 (own engine): x64 zip 3/68 (the WinDivert labels), exe alone 1/71
  (Elastic ML only; Microsoft clean), local Defender clean. Remaining options are code signing and false-positive
  reports to the vendors (both need the owner); do not try to dodge ML
  detectors with packing/obfuscation.

## graphify

This project has a knowledge graph at graphify-out/ with god nodes, community structure, and cross-file relationships.

Rules:
- When graphify-out/graph.json exists, use the graph before your first grep, search or source-file read for a codebase question, and put this rule in every subagent prompt that explores code. For a precise structural lookup, run a terse `file:line` command — `graphify def NAME`, `graphify callers NAME` / `graphify callees NAME` (add `--depth 3` for callers of callers), `graphify chain FROM TO`, `graphify importers FILE`, `graphify tests NAME`, or `graphify outline FILE`; `callers` already cross-checks with rg, so do not grep again to confirm. Use `graphify query "<question>"` for a broad question about how a feature spans files. Read raw files only for the lines these commands point to. Use `graphify path "<A>" "<B>"` for relationships and `graphify explain "<concept>"` for focused concepts. When the answer is under a Markdown heading, `graphify section "<heading>"` prints that section's text, so the .md need not be opened. These return a scoped subgraph, usually much smaller than GRAPH_REPORT.md or raw grep output.
- If graphify-out/wiki/index.md exists, use it for broad navigation instead of raw source browsing.
- Read graphify-out/GRAPH_REPORT.md only for broad architecture review or when query/path/explain do not surface enough context.
- After modifying code, run `graphify update .` to keep the graph current (AST-only, no API cost).
- A committed graphify-out/graph.json is rewritten whole on every build, so a large diff to it in a pull request is expected. Do not flag it as churn or suggest skipping the graph rebuild or its hooks.
