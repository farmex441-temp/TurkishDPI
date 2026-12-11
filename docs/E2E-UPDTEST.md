# Update rehearsal against a test repository (`tools/e2e_updtest.ps1`)

**Branch `updtest/v3.0` only; never merged.** Builds of this branch (and of
`updtest/v2.1.0`) look for updates in `farmex441-temp/TurkishDPI-updtest`
instead of the real repository: the four addresses in `src/app/version.h` are
the only product change. The redirect allow-list (github.com,
*.githubusercontent.com) is unchanged.

Purpose: watch the self-update of the released 2.1.0 code and of the 3.0 code
happen with real CI builds, real downloads and real hand-overs, before 3.0.0
is published as "latest" in the real repository.

## Releases in the test repository

| tag       | from                         | what                                                            |
|-----------|------------------------------|-----------------------------------------------------------------|
| `v2.1.0`  | `updtest/v2.1.0`             | the released 2.1.0 code, only the update address changed        |
| `v2.98.0` | `updtest/v3.0` + version     | good 3.0-based build                                            |
| `v2.98.1` | `v2.98.0` + `broken.patch`   | TEST ONLY: valid package, the new exe never confirms its start  |
| `v2.98.2` | `updtest/v3.0` + version     | good 3.0-based build (S5 target, S6 recovery)                   |

The test versions stay below 2.99.0 / 3.0.0 only so that the copy rules of
the Program Files install (never replace a newer copy) cannot block the real
release later. They do NOT make a stray test exe harmless: a test exe looks for
updates in the test repository only and never sees the real release, so a
test exe left in Program Files or a test build left in the stage folder stays
until it is removed by hand or by `-RestoreFrom`. That is why the restore
verifies both before it starts the installed app (see "If the run dies").

## Scenarios (one per run, `-Scenario S1..S6`)

| id | runs first | latest    | checks |
|----|------------|-----------|--------|
| S1 | v2.1.0     | v2.98.0   | one-click: banner pressed through UI Automation; byte-identical exe at the same path, confirmation on both sides, window shown, protection on, texts, `.old` removed, stage + journal empty, ini settings and `[net_*]` sections kept |
| S2 | v2.1.0     | v2.98.0   | automatic: staged without a click, installed at the next start before the engine (or `-Trigger lock`), silent (`--tray`, no window) |
| S3 | v2.1.0     | v2.98.1   | rollback by the 2.1.0 code: ended after 90 s, own exe back byte for byte, `UpdateFailed*`; the no-retry rule is proved through restarts: a "too slow" strike 1 keeps it staged and the next start tries once more (strike 2, blocked), an exit before confirming blocks at once; a plain restart installs and downloads nothing; a restart with a due check says "failed before: not installed automatically"; final ini `UpdateFailedTag`/`Count=2`/`Kind=start`, exactly 2 (or 1) `update: installing` lines over the run; `update: moment:` lines asserted when logged. The same-run watch (`-NoRetryMin`) is evidence only and NOT TESTED below 120 s |
| S4 | v2.98.0    | v2.98.1   | the same, rollback by the 3.0 code |
| S5 | v2.98.0    | v2.98.2   | good path while a timed pause ("1 saat duraklat") runs: `--start-paused-for N` handed over, the new version stays paused |
| S6 | v2.1.0 (or `-From v2.98.0`) | v2.98.2 | recovery: the ini remembers v2.98.1 as blocked; the newer release clears it and is installed |

What triggers an automatic update in 2.1.0 (and 3.0): the update thread waits
20 s, then for the first protection decision, then checks
`max(UpdateLastCheck + 6 h (+jitter, back-off after failures), start + 2 min)`.
A newer release is downloaded, verified and staged at once; it is installed at
the next start (before the engine), after a minute of locked screen, or after
a week staged plus an idle hour - never at an arbitrary moment. The script
removes `UpdateLastCheck` so the check is due 2 minutes after the first
decision, and restarts the copy with `--tray` (what the logon task does) to
get the install.

## Safety

Everything from `tools/e2e_common.ps1` applies (protected run folder under
`%ProgramData%\TurkishDPI-e2e`, backup and hash-checked restore of the
Program Files copy, logon task, ini and the running app, app stopped before
its engine, `-RestoreFrom`). In addition:

* every exe is checked before anything is stopped: version equals its tag, it
  names the test repository and never the real one, the broken marker only in
  the scenario's broken release;
* the logon task is deleted for the run (restored from its XML at the end), so
  no test copy re-registers it or copies itself into Program Files;
* the stage folder `%ProgramData%\TurkishDPI\update` must be empty at the start
  and is emptied at the end: a staged test build would otherwise be installed
  by the real app at its next start;
* the preparation stops at its first failed check (ini present, app and engine
  stopped, ini and the data folder's other files backed up and hash-checked,
  manifest written, task deleted, stage empty, test copy in place);
* the `finally` block acts only when the preparation touched anything: it
  stops the test copies and empties the stage folder, each in its own `try`;
  the restore (also `-RestoreFrom`) then empties the stage folder again with
  bounded retries and VERIFIES it, puts back the ini and the data folder's
  files, compares everything (SAME/DIFF lines) and starts the installed app
  ONLY if stage, ini, data files and Program Files match the snapshot;
  otherwise it prints "THE INSTALLED APP WAS NOT STARTED" and fails;
* after the restart the installed app must protect again (a decision line or
  its engine within 90 s), else the run fails;
* every wait is bounded by the scenario's time budget.

Output: the masked result file (+ .json) in `%TEMP%\TurkishDPI-e2e-results`,
and in `%ProgramData%\TurkishDPI-e2e\out-updtest-<scenario>-<time>`:
`summary.txt` and `applog-UNMASKED-do-not-share.txt`. The latter is the app log
of the run WITHOUT masking (addresses, host names, network ids): read it
locally, never share it or attach it to an issue; share the masked result file
instead.

`-DryRun` needs no elevation: it copies and checks the release folders
(SHA256SUMS.txt, zip layout, exe version, repository, broken marker), prints
every step and the machine state, and changes nothing.

## All scenarios in one console (`tools/e2e_updtest_all.ps1`)

From ONE already elevated PowerShell (it never elevates itself; without
elevation only `-DryRun` works):

```
.\tools\e2e_updtest_all.ps1 -Releases <dir> -Probe <uia_probe.exe>             # S1 S2 | S3 S4 | S5 S6 S6b
.\tools\e2e_updtest_all.ps1 -Releases <dir> -Probe <uia_probe.exe> -DryRun     # every scenario's own -DryRun
.\tools\e2e_updtest_all.ps1 ... -StartAt S4        # resume;  -Scenarios S5,S6  picks a subset
.\tools\e2e_updtest_all.ps1 ... -StartAt S4 -KeepGoing   # go on after a failed check whose restore is confirmed
.\tools\e2e_updtest_all.ps1 ... -Only S4,S6b      # -Only is an alias of -Scenarios
```

* Phases: A (latest must be `v2.98.0`) S1, S2; B (`v2.98.1`) S3, S4; C
  (`v2.98.2`) S5, S6, S6b (= S6 `-From v2.98.0`). Each scenario runs as its own
  child `powershell.exe -File tools\e2e_updtest.ps1 ...` with the same
  `-Releases` / `-Probe` / `-Work`.
* The wrapper never changes GitHub. Before a phase it reads
  `https://api.github.com/repos/farmex441-temp/TurkishDPI-updtest/releases/latest`
  every 20 s (GET, no token) and waits up to `-PhaseWaitMin` (20) minutes for
  the phase's tag, printing which tag it waits for (English + Turkish) and the
  `gh release edit <tag> -R farmex441-temp/TurkishDPI-updtest --latest` line
  for the lead, who runs it from a normal console. The same state is in
  `%TEMP%\TurkishDPI-e2e-results\updtest-all-<time>-status.txt`. When the tag
  appears it waits 70 s more and reads again. Errors and rate limits never
  count as "reached"; with fewer than 10 API requests left in the hour it
  waits for the reset (the scenario's app checks from the same address;
  unauthenticated limit 60 per hour). On timeout it stops before the phase.
* A scenario counts as passed only with exit code 0 AND the step `restore`
  = PASS in its `.json`. Anything else stops the sequence: that scenario's
  result file is printed and the rest is listed as NOT RUN (resume with
  `-StartAt`).
* `-KeepGoing` (off by default): after a scenario that ended with exit 1 (a
  check failed) AND whose own result file says `restore` = PASS, the wrapper
  goes on with the next scenario. It still stops after exit 2 (aborted or
  prerequisites), after any restore that is not confirmed (FAIL, missing,
  unreadable result), and it never skips a phase wait (the tag check and the
  70 s settle before a new phase still happen). The summary lists every
  scenario and the wrapper's exit code is 1 when any scenario failed.
  Safety properties of the scenarios (what they stop, back up and restore,
  the owner gate, the window-must-belong-to-our-pid rule, nothing changed on
  GitHub) are unchanged.
* Exe hash checks after a rollback (S3/S4) read the file with
  `FileShare.ReadWrite|Delete` and say why they fail: "could not be read
  (error text)" versus "different hash: got X expected Y" (first 16 hex). The
  running old process keeps the exe open with DELETE access after a rollback
  (that handle is its lock), so a plain `Get-FileHash` (`FileShare.Read`) gets
  a sharing violation although the bytes are right. An unreadable file at that
  moment is NOT TESTED, never PASS; a check with no app running (before
  restart 3) and the final check cover it.
* Ctrl+C reaches the running scenario directly (same console); its own
  `finally` restores, and the wrapper waits for it before it stops. Do NOT
  close the window while a scenario runs: then no restore runs - follow "If
  the run dies" with the RECOVERY line the scenario printed at its start.
* Output (masked): `updtest-all-<time>.txt` (log), `-status.txt`,
  `-summary.txt` (per scenario PASS / FAIL / NOT RUN, minutes, result file,
  run output folder) in `%TEMP%\TurkishDPI-e2e-results`.

## If the run dies

A run that ends without its `finally` block (console window closed, the
process killed, a second Ctrl+C during the restore, a power cut or reboot)
leaves the machine in the test state:

* do NOT start TurkishDPI (the real 2.1.0 would install whatever test build is
  in the stage folder at its next start);
* the logon task is MISSING until it is restored, so TurkishDPI does not start
  with Windows;
* the ini may hold test values (`AutoUpdate`, `UpdateFailed*`,
  `WatchdogMinutes=23`, ...).

Every run prints its exact recovery line at the start (console and the first
lines of the result file). Otherwise, in an elevated PowerShell in the repo:

```
powershell -ExecutionPolicy Bypass -File tools\e2e_updtest.ps1 -RestoreFrom "$env:ProgramData\TurkishDPI-e2e"
```

Given the work folder, it takes the only run folder in it; when
there is more than one it lists them and the exact one must be named
(`-RestoreFrom "$env:ProgramData\TurkishDPI-e2e\run-updtest-<scenario>-<time>"`).
It stops the test copies, puts back the Program Files files, the ini, the data
files and the logon task, empties and verifies the stage folder, prints the
SAME/DIFF comparison and starts the installed app only if everything matches;
it fails if the app does not protect again. Afterwards check that
`%ProgramData%\TurkishDPI\update` is empty (or absent).

Manual fallback, elevated, only if `-RestoreFrom` keeps failing (`<run>` is
the run folder above):

1. end every `TurkishDPI.exe` (the app before its `--engine` process);
2. delete everything inside `%ProgramData%\TurkishDPI\update`;
3. copy `<run>\backup\TurkishDPI.ini.<newest tag>` (the name is in
   `<run>\manifest.json`, `iniBackupName`) to `%ProgramData%\TurkishDPI\TurkishDPI.ini`,
   and every file under `<run>\backup\data\` back to the same relative path in
   `%ProgramData%\TurkishDPI\`;
4. if a file in `%ProgramFiles%\TurkishDPI` differs from its copy in
   `<run>\backup\pf\` (for `%ProgramFiles(x86)%\TurkishDPI`: `<run>\backup\pf86\`),
   copy it back;
5. `schtasks /Create /TN TurkishDPI /XML "<run>\backup\task.xml"`;
6. check that the update folder is still empty, then start TurkishDPI.

## Exit paths

| how the run ends | what restores the machine |
|------------------|---------------------------|
| before the preparation (inputs, snapshot, task round trip fail) | nothing was stopped or changed (`Touched` false): nothing to restore, the owner's app kept running |
| the preparation fails a check | the step throws at the first failed check; `finally` (only if `Touched`) stops test copies, empties the stage; `Restore-State` restores and restarts the app |
| a scenario check fails | the scenario step goes on or ends; `finally` + `Restore-State` as above; exit 1 |
| an exception in a scenario | caught by the step (FAIL); `finally` + `Restore-State`; exit 1 |
| time budget exhausted / a wait times out | every wait is bounded; the step fails; `finally` + `Restore-State` |
| Ctrl+C once | PowerShell runs `finally`: same restore; "the run was interrupted" makes it fail |
| Ctrl+C again during the restore, console closed, process killed, reboot | no restore: the run folder stays unrestored; follow "If the run dies" (`-RestoreFrom`); a new run refuses to start until then |
| the test app hangs | `Stop-AllApp` kills it (app first, then engine); if a process of ours survives 30 s, nothing is restored or started and the PROBLEM line says what to do |
| a half-swapped exe / journal left in the stage | the test exe lives in the run folder, never in Program Files; the stage folder (journal included) is emptied and verified; a Program Files file that differs is put back; any mismatch blocks the restart |
| no network | the update steps time out and fail; restore as above (it needs no network) |
| another TurkishDPI process (not ours) runs | refused before anything is stopped; during the restore: waited for 30 s, then nothing restored or started, PROBLEM line names it |
| stage, ini, data or Program Files cannot be verified | "THE INSTALLED APP WAS NOT STARTED", exit 1, run folder kept: fix by `-RestoreFrom` or the manual fallback |
| the installed app does not protect again within 90 s | `installed-protecting` FAIL, exit 1 |
