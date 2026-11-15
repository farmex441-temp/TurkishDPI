# tools/

Maintained developer tools. PowerShell scripts are Windows PowerShell 5.1
compatible and ASCII-only; every script has a header comment (purpose,
prerequisites, usage, what it changes and how it restores it).

| Script | Needs | What it does |
|---|---|---|
| `e2e.ps1` | admin | Release check on a real machine: `--selftest` x64/x86, engine alone (preset 0), window/UI Automation pages and tray icon, second start, `--tray` second start, pause/resume, settings while paused, autostart toggle + logon task, exit, copy without driver. Steps are PASS/FAIL/SKIP with log evidence; `-Only` / `-Skip` select them; result file + JSON; exit code 0 only if nothing failed and the machine was restored. |
| `e2e_update.ps1` | admin, internet | Real one-click update: a build labelled older (`make VERSION=1.9.9`) updates itself to the published release; byte identity, texts, leftover cleanup, logon task, protection afterwards; the forced failure (exe held open without delete sharing); optional installed-copy update (`-Installed`). |
| `measure.ps1` | admin | Numbers of the plan's targets table (start -> decision, pause/exit response during the scan, diverted packets per connection on preset 0, selftest latency) as a text table + JSON; `-CompareWith` another run's JSON. |
| `msvc_check.ps1` | none | Compiles all sources with MSVC and runs every unit test under ASan; the test list is read from `.github/scripts/build-tests.sh`. Visual Studio is found with `vswhere`. |
| `e2e_common.ps1` | - | Shared helpers (dot-sourced by the three scripts above). |
| `ui_shots.ps1`, `make_icons.py`, `bmp_to_png.py` | - | UI screenshots and icons (see the file headers). |

`uia_e2e.ps1` (older UI check) was folded into `e2e.ps1` (steps `ui-pages`,
`autostart`, `exit`); it left autostart off and did not restore the logon task.

## Safety of the elevated scripts

* They refuse to run when not elevated and never elevate themselves.
* `-DryRun` prints prerequisites, the current machine state (read only) and the
  planned steps; nothing is stopped or started.
* Before the first change they record the Program Files copy (files + hashes,
  copied to the backup folder), the logon task (exported XML), the ini of the
  data folder and the running app; in a `finally` block they stop the app (app
  first, then its engine), put everything back and start the app that was
  running again (logon task or its command line). A failed restore makes the
  exit code 1.
* The data-folder ini is only backed up and restored. The one deliberate edit
  (`PaymentProtection=0` before the app starts, for the `settings-paused` step
  of `e2e.ps1`) is announced in the step's evidence and undone by the restore.
* Antivirus settings are never touched. Only the run folder the script created
  under `-Work` (default `%TEMP%\TurkishDPI-e2e`) is deleted.
* Known: a candidate that lacks the driver file, or one newer than the installed
  copy, makes the app change the logon task / Program Files copy by itself
  (`autostart_migrate`); the restore puts both back.

## Preparing the inputs

```
# build.  Without VERSION the exe is the normal build.
make ARCH=x86_64 OUT=build/x64
make ARCH=x86_64 OUT=build/v64 VERSION=1.9.9      # relabelled for e2e_update.ps1
# WinDivert.dll + WinDivert64.sys must sit next to the exe (copy from a release zip)

# UI Automation probe (needs a MinGW gcc; the scripts build it when missing)
x86_64-w64-mingw32-gcc -O1 tests/uia_probe.c -lole32 -loleaut32 -luuid -o build/uia_probe.exe
```

`-Dist` of `e2e.ps1` is a folder with `x64\` and/or `x86\` package folders
(each: `TurkishDPI.exe`, `WinDivert.dll`, `WinDivert64.sys`), for example the
extracted release zips, so the published exes can be checked.
`e2e_update.ps1 -Release` is one such package folder; `-Fetch` downloads and
verifies the latest release (SHA256SUMS.txt) itself.

`make VERSION=X.Y.Z` passes the three numbers and the token `X.Y.Z` to the
compiler and to windres; `src/app/version.h` builds the two string macros from
the token, so the exe's file version and the log line follow. The CI tag guard
still reads the unchanged `#define` lines of `version.h`.

```
powershell -NoProfile -ExecutionPolicy Bypass -File tools\msvc_check.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\e2e.ps1 -Dist C:\path\to\release -DryRun
```
