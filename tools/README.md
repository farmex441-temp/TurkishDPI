# tools/

Maintained developer tools. PowerShell scripts are Windows PowerShell 5.1
compatible and ASCII-only; every script has a header comment (purpose,
prerequisites, usage, what it changes and how it restores it).

| Script | Needs | What it does |
|---|---|---|
| `e2e.ps1` | admin | 2.x release check on a real machine (its window steps walk the 2.x tab pages, so they do not fit the 3.0 window: use `e2e_v30.ps1` there): `task-roundtrip` (logon task re-creatable?), `--selftest` x64/x86, engine alone (preset 0), window/UI Automation pages and tray icon, second start, `--tray` second start, pause/resume, settings while paused, autostart toggle + logon task, exit, copy without driver. Steps are PASS/FAIL/SKIP with log evidence; `-Only` / `-Skip` select them; result file + JSON; exit code 0 only if nothing failed and the machine was restored. |
| `e2e_update.ps1` | admin, internet | No run recorded yet (CLAUDE.md Status). Real one-click update: a build labelled older (`make VERSION=1.9.9`) updates itself to the published release; byte identity, texts, leftover cleanup, logon task, protection afterwards; the forced failure (exe held open without delete sharing); optional installed-copy update (`-Installed`). |
| `e2e_v30.ps1` | admin (`-DryRun`, `-H0From`, `-PreviewExe`: none) | 3.0 kit, see `docs/E2E-V30.md`: H0 start timings from the installed app's log, `--selftest` x64/x86, H5 quiet start (tray time, memory, no content before the first show), page walk by UIA Invoke and keyboard against expected names, site check / cancel / Sitelerim, pause and 1-hour pause by tray menu and window, settings and the uninstall page (never "Kaldır"), diagnostic report privacy, exit; restores the installed copy. Needs `uia_probe.exe` (`--pid` aware). |
| `measure.ps1` | admin | No run recorded yet (CLAUDE.md Status). Numbers of the plan's targets table (start -> decision, pause/exit response during the scan, diverted packets per connection on preset 0, selftest latency) as a text table + JSON (same name, `.json`); `-CompareWith` another run's JSON. |
| `msvc_check.ps1` | none | Compiles all sources with MSVC and runs every unit test under ASan; the test list is read from `.github/scripts/build-tests.sh`. Visual Studio is found with `vswhere`. |
| `e2e_common.ps1` | - | Shared helpers (dot-sourced by the scripts above). |
| `e2e_helpers_test.ps1` | none | Checks the helpers of `e2e_common.ps1` (hash-checked restore, log reading across a rotation, task XML normalisation, process ownership by path, step-name and `-Out` validation, protected-folder detection, download URL guard) in a temp folder; exit code 1 on a failure. Run it after changing the helpers. |
| `ui_shots.ps1`, `make_icons.py`, `bmp_to_png.py` | - | UI screenshots and icons (see the file headers). |

`uia_e2e.ps1` (older UI check) was folded into `e2e.ps1` (steps `ui-pages`,
`autostart`, `exit`); it left autostart off and did not restore the logon task.

## Safety of the elevated scripts

* They refuse to run when not elevated and never elevate themselves; they also refuse
  when a TurkishDPI app that is not theirs is running (it would hold the single-instance
  mutex and the candidate would not start).
* `-DryRun` prints prerequisites, the machine state (read only; marked incomplete when
  not elevated) and the planned steps; nothing is stopped or started.
* Everything they keep (backups of the Program Files files, the logon task XML and the
  data-folder ini, copies of the candidate builds and of the probe, a manifest with all
  SHA-256 values) lives in a run folder under `-Work` (default
  `%ProgramData%\TurkishDPI-e2e`) that the script creates with a protected DACL
  (SYSTEM + Administrators, owner Administrators, no inheritance). An existing folder
  with another owner/ACL, or a link, is refused. Candidates and the probe are started
  only from there. Nothing is compiled by the scripts: the probe must be prebuilt.
* The snapshot (hashes of both Program Files locations - `Program Files` and, for an x86
  candidate, `Program Files (x86)` - the ini, the task XML, the manifest) is verified BEFORE
  anything is stopped; if anything is missing they exit 2 having changed nothing. The step
  `task-roundtrip` (default first step) additionally re-creates the logon task from its exported
  XML under a throwaway name with the restore's own method chain (`schtasks /Create /XML`, the
  same XML with account names instead of SIDs, `Register-ScheduledTask -Xml`), compares the
  normalised export and deletes the throwaway task; if no method reproduces the task the run
  exits 2 before anything is changed. `-RestoreFrom` uses the same chain.
* `-Work` (default `%ProgramData%\TurkishDPI-e2e`): a custom folder must sit directly in
  ProgramData / Program Files / the Windows folder or inside a protected folder, and is itself
  created or verified protected; anything else is refused.
* Results: `-Out` (default: a new uniquely named file under `%TEMP%\TurkishDPI-e2e-results`,
  created with CreateNew so a planted link cannot redirect it, plus the same name with `.json`)
  holds step names, PASS/FAIL, the evidence lines and log excerpts of the test run (engine
  start lines with DNS server addresses, decisions, update lines). It never holds ini content;
  `[net_<id>]` section names and MAC addresses are masked. File and folder names of the run
  appear in it. The backups stay in the admin-only run folder.
* Only TurkishDPI processes whose exe is the Program Files exe or sits inside the run
  folder are stopped (app first, then its engine); `--ui-preview` windows and other
  checkouts are never touched. UI steps first check that the window belongs to the
  process the script started.
* In a `finally` block everything is put back: every backup file is hash-checked
  before it is copied to a temporary name next to the destination, verified and
  renamed; the logon task is re-created with `schtasks /Create /XML` (what the app
  itself uses) and compared by normalised XML; the app that was running is started
  again and checked by path. If anything goes wrong or the run is interrupted the run
  folder is KEPT (it is admin-only, it holds a copy of the ini) and its path printed;
  finish with `<script> -RestoreFrom <folder>`. A failed restore makes exit code 1.
* The data-folder ini is only backed up and restored. The one deliberate edit
  (`PaymentProtection=0`, inside the `settings-paused` step of `e2e.ps1` only) is put
  back when that step ends.
* Antivirus settings are never touched. Only the run folder the script created is deleted.
* Exit codes: 0 all good, 1 a step failed or the restore did not match, 2 prerequisites
  / unknown step names / nothing was executed / the preparation failed.
* Elevated `--engine` processes of other checkouts, and app instances that are not ours, make the
  scripts refuse to start (exit 2): they would divert traffic or hold the single-instance mutex.
* Known: a candidate that lacks the driver file, or one newer than the installed copy,
  makes the app change the logon task / Program Files copy by itself
  (`autostart_migrate`); the restore puts both back. If `Program Files\TurkishDPI` or
  `Program Files (x86)\TurkishDPI` did not exist before, the restore reports what the run
  left there and does not delete it. An x86 candidate installs into the (x86) folder.

## Preparing the inputs

```
# build.  Without VERSION the exe is the normal build.
make ARCH=x86_64 OUT=build/x64
make ARCH=x86_64 OUT=build/v64 VERSION=1.9.9      # relabelled for e2e_update.ps1
# WinDivert.dll + WinDivert64.sys must sit next to the exe (copy from a release zip)

# UI Automation probe: build it yourself (the elevated scripts never compile anything)
x86_64-w64-mingw32-gcc -O1 -municode tests/uia_probe.c -lole32 -loleaut32 -luuid -o build/uia_probe.exe
# (the scripts use `uia_probe invoke <prefix> button`, which skips static texts: rebuild an old probe)
```

`-Dist` of `e2e.ps1` is a folder with `x64\` and/or `x86\` package folders
(each: `TurkishDPI.exe`, `WinDivert.dll`, `WinDivert64.sys`), for example the
extracted release zips, so the published exes can be checked.
`e2e_update.ps1 -Release` is one such package folder; `-Fetch` downloads and
verifies the latest release (SHA256SUMS.txt) itself.

`make VERSION=X.Y.Z` (command line only; three numbers 0..65535 without leading zeros) passes the three numbers and the token `X.Y.Z` to the
compiler and to windres; `src/app/version.h` builds the two string macros from
the token, so the exe's file version and the log line follow. The CI tag guard
still reads the unchanged `#define` lines of `version.h`.

```
powershell -NoProfile -ExecutionPolicy Bypass -File tools\msvc_check.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\e2e.ps1 -Dist C:\path\to\release -DryRun
```
