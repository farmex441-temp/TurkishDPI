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

The test versions stay below 2.99.0 / 3.0.0 on purpose: should a test exe ever
end up somewhere it should not, the real release replaces it.

## Scenarios (one per run, `-Scenario S1..S6`)

| id | runs first | latest    | checks |
|----|------------|-----------|--------|
| S1 | v2.1.0     | v2.98.0   | one-click: banner pressed through UI Automation; byte-identical exe at the same path, confirmation on both sides, window shown, protection on, texts, `.old` removed, stage + journal empty, ini settings and `[net_*]` sections kept |
| S2 | v2.1.0     | v2.98.0   | automatic: staged without a click, installed at the next start before the engine (or `-Trigger lock`), silent (`--tray`, no window) |
| S3 | v2.1.0     | v2.98.1   | rollback by the 2.1.0 code: ended after 90 s, own exe back byte for byte, `UpdateFailed*`, no second attempt in the run, one retry at the next start, then blocked; a later due check says "failed before" |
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
* every wait is bounded by the scenario's time budget; the restore runs in
  `finally`.

Output: the masked result file (+ .json) in `%TEMP%\TurkishDPI-e2e-results`,
and `summary.txt` + `applog.txt` (unmasked app log of the run, admin-only) in
`%ProgramData%\TurkishDPI-e2e\out-updtest-<scenario>-<time>`.

`-DryRun` needs no elevation: it copies and checks the release folders
(SHA256SUMS.txt, zip layout, exe version, repository, broken marker), prints
every step and the machine state, and changes nothing.
