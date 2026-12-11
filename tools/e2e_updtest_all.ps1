<#
.SYNOPSIS
  The whole update rehearsal (tools\e2e_updtest.ps1 S1..S6) from ONE elevated PowerShell console.

.DESCRIPTION
  Runs the scenarios in order, each as a child PowerShell process of tools\e2e_updtest.ps1 with the same
  -Releases / -Probe / -Work arguments:
    phase A (latest in the test repo must be v2.98.0): S1, S2
    phase B (v2.98.1, the broken build):              S3, S4
    phase C (v2.98.2):                                S5, S6, S6b (= S6 -From v2.98.0)

  It never changes anything on GitHub. Before each phase it reads
    https://api.github.com/repos/farmex441-temp/TurkishDPI-updtest/releases/latest
  (unauthenticated GET, generic User-Agent, nothing about the user) every -PollSec (60) seconds, with If-None-Match (a 304 is not counted), and waits up to
  -PhaseWaitMin minutes until tag_name is the tag the phase needs; meanwhile it prints which tag it waits
  for (English + Turkish) and keeps the same state in a status file in %TEMP%\TurkishDPI-e2e-results, so
  the lead can flip "latest" with gh from a normal console. When the tag is seen it waits -SettleSec more
  (GitHub may serve the old answer for about a minute) and reads once more. Errors and rate limits are
  retried, never taken as "reached"; when fewer than -QuotaReserve API requests are left this hour it waits
  for the reset (the scenario's app checks for updates from the same address). On timeout it stops BEFORE
  the phase: nothing touched.

  A scenario counts as done only when its exit code is 0 (tools\e2e_updtest.ps1: every check passed AND
  the restore matched the snapshot; 1 = a check failed or the restore did not match, 2 = prerequisites /
  aborted) AND its .json result holds the step "restore" with status PASS. Anything else stops the
  sequence; the remaining scenarios are listed as NOT RUN.

  Ctrl+C: the child runs in THIS console (Start-Process -NoNewWindow, own process, same process group), so
  the console delivers Ctrl+C to it directly and its own finally block restores the machine; this wrapper
  stops starting anything and waits in its finally block until the child has exited. If the console is
  CLOSED (or the PC restarts) no finally runs: do not start TurkishDPI; open an elevated PowerShell and run
  the RECOVERY line the scenario printed at its start (tools\e2e_updtest.ps1 -RestoreFrom "<run folder>",
  or -RestoreFrom "$env:ProgramData\TurkishDPI-e2e" which takes the only run folder), see
  docs\E2E-UPDTEST.md "If the run dies".

  -KeepGoing: when a scenario ends with exit 1 (a check failed) AND its own result file confirms the restore
  (step "restore" = PASS), the sequence goes on with the next scenario instead of stopping. It still stops
  after exit 2 (aborted / prerequisites), after any restore that is not confirmed, and the phase waits
  (releases/latest) are never skipped. The summary lists every scenario; the exit code is 1 when any
  scenario failed. Without the switch the first failure stops the sequence (unchanged).
  -Only (alias of -Scenarios): run just the chosen scenarios, e.g. -Only S4,S5,S6,S6b.

  Exit codes: 0 every chosen scenario passed, 1 a scenario failed (stopped there, or with -KeepGoing: at
  least one failed and the rest ran), 2 prerequisites / timeout waiting for the tag / interrupted.

.EXAMPLE
  .\tools\e2e_updtest_all.ps1 -Releases <dir> -Probe <uia_probe.exe> -DryRun
  .\tools\e2e_updtest_all.ps1 -Releases <dir> -Probe <uia_probe.exe>                  # elevated
  .\tools\e2e_updtest_all.ps1 -Releases <dir> -Probe <uia_probe.exe> -StartAt S4      # resume
  .\tools\e2e_updtest_all.ps1 -Releases <dir> -Probe <uia_probe.exe> -Scenarios S5,S6
  .\tools\e2e_updtest_all.ps1 -Releases <dir> -Probe <uia_probe.exe> -StartAt S4 -KeepGoing
#>
param(
    [string]$Releases = '',
    [string]$Probe = '',
    [string]$Work = '',
    [Alias('Only')][string[]]$Scenarios = @(),
    [string]$StartAt = '',
    [int]$PhaseWaitMin = 20,
    [int]$PollSec = 60,
    [int]$SettleSec = 70,
    [int]$QuotaReserve = 15,
    [switch]$KeepGoing,
    [switch]$DryRun
)
$ErrorActionPreference = 'Continue'
. (Join-Path $PSScriptRoot 'e2e_common.ps1')
. (Join-Path $PSScriptRoot 'e2e_updtest_lib.ps1')
$Child = Join-Path $PSScriptRoot 'e2e_updtest.ps1'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'

try { $runs = @(Select-UpdtestRuns (Get-UpdtestSequence) (Split-List $Scenarios) $StartAt) }
catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 }
if ($runs.Count -eq 0) { Write-Host 'ERROR: no scenario selected'; exit 2 }
if (-not $Releases -or -not (Test-Path -LiteralPath $Releases -PathType Container)) { Write-Host 'ERROR: -Releases <folder with one sub-folder per tag> is required'; exit 2 }
$Releases = (Resolve-Path -LiteralPath $Releases).Path.TrimEnd('\')
if ($Probe) { $Probe = (Resolve-Path -LiteralPath $Probe -ErrorAction SilentlyContinue).Path }
if ($Work) { $Work = $Work.TrimEnd('\') }
if (-not $DryRun -and -not (Test-Admin)) {
    Write-Host 'ERROR: run this from an elevated (Administrator) PowerShell; it never elevates itself. (-DryRun needs no elevation.)'
    exit 2
}

# masked output: a log of this wrapper, the status file for the lead, the summary
$resDir = Join-Path $env:TEMP 'TurkishDPI-e2e-results'
if (Test-Path -LiteralPath $resDir) { if ((Get-Item -LiteralPath $resDir -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { Write-Host "ERROR: $resDir is a link"; exit 2 } }
else { [void][IO.Directory]::CreateDirectory($resDir) }
$base = Join-Path $resDir ("updtest-all-$stamp-" + [guid]::NewGuid().ToString('N').Substring(0, 6))
$LogFile = "$base.txt"; $StatusFile = "$base-status.txt"; $SummaryFile = "$base-summary.txt"
foreach ($f in $LogFile, $StatusFile, $SummaryFile) { [IO.File]::Open($f, 'CreateNew', 'Write', 'None').Dispose() }
function Say([string]$s, [string]$Color = '') {
    $s = Hide-Sensitive $s
    if ($Color) { Write-Host $s -ForegroundColor $Color } else { Write-Host $s }
    try { Add-Content -LiteralPath $LogFile -Value $s -Encoding UTF8 } catch { }
}
function Set-Status([string[]]$Lines) {
    $t = @("updated $(Get-Date -Format s)") + $Lines
    try { [IO.File]::WriteAllLines($StatusFile, [string[]]@($t | ForEach-Object { Hide-Sensitive $_ })) } catch { }
}

# ---------- reading releases/latest (GET only) ----------
try { [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12 } catch { }
# polling sends If-None-Match with the last ETag: a 304 does not count against the hourly limit and means
# "unchanged" = the last parsed answer's tag (ConvertFrom-LatestAnswer -Last)
$script:LastEtag = ''
$script:LastAnswer = $null
function Read-Latest {
    $h = @{ Accept = 'application/vnd.github+json' }
    if ($script:LastEtag -and $script:LastAnswer -and $script:LastAnswer.Ok) { $h['If-None-Match'] = $script:LastEtag }
    try {
        $r = Invoke-WebRequest -Uri $script:LatestApiUrl -UseBasicParsing -UserAgent 'e2e-release-poll' -Headers $h -TimeoutSec 20 -ErrorAction Stop
        $c = $r.Content; if ($c -is [byte[]]) { $c = [Text.Encoding]::UTF8.GetString($c) }
        $a = ConvertFrom-LatestAnswer ([int]$r.StatusCode) ([string]$c) ([string]$r.Headers['X-RateLimit-Remaining']) ([string]$r.Headers['X-RateLimit-Reset']) $script:LastAnswer
        if ($a.Ok -and [int]$r.StatusCode -eq 200) { $script:LastAnswer = $a; $script:LastEtag = [string]$r.Headers['ETag'] }
        return $a
    } catch {
        $resp = $null
        try { $resp = $_.Exception.Response } catch { }
        if ($resp -and $resp.StatusCode) {
            $body = ''
            try { $sr = New-Object IO.StreamReader($resp.GetResponseStream()); $body = $sr.ReadToEnd(); $sr.Dispose() } catch { }
            return (ConvertFrom-LatestAnswer ([int]$resp.StatusCode) $body ([string]$resp.Headers['X-RateLimit-Remaining']) ([string]$resp.Headers['X-RateLimit-Reset']) $script:LastAnswer)
        }
        return (ConvertFrom-LatestAnswer 0 ([string]$_.Exception.Message))
    }
}
function Format-Answer($a) {
    $q = $(if ($null -ne $a.Remaining) { ", API requests left this hour: $($a.Remaining)" } else { '' })
    if ($a.Ok) { return "latest is $($a.Tag)$(if ($a.Kind -eq 'unchanged') { ' (unchanged, 304)' })$q" }
    return "no usable answer ($($a.Why))$q"
}
function Get-Epoch { return [long]([DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) }

# Waits until releases/latest is $Want. $Settle: after the tag is seen, wait -SettleSec and read once more.
# Returns $true when the phase may start, $false on timeout (nothing touched).
function Wait-Latest([string]$Want, [string]$Phase, [string]$Next, [bool]$Settle) {
    $deadline = (Get-Date).AddMinutes($PhaseWaitMin)
    $lastShown = ''; $polls = 0
    while ($true) {
        $a = Read-Latest
        $d = Get-TagDecision $a $Want $QuotaReserve
        $polls++
        if ($d -eq 'reached' -and $Settle) {
            Say "   $Want is latest; waiting $SettleSec s (GitHub may still serve the old answer) and reading once more - do NOT flip latest now"
            Say (Tr "   $Want art\u0131k 'latest'; $SettleSec sn bekleniyor - 'latest' \u015fimdi DE\u011e\u0130\u015eT\u0130R\u0130LMES\u0130N")
            Set-Status @((Get-FlipLine 'settling' '' $Want), "phase=$Phase next=$Next", (Format-Answer $a))
            Start-Sleep -Seconds $SettleSec
            $a = Read-Latest
            $d = Get-TagDecision $a $Want $QuotaReserve
            if ($d -eq 'reached') { Say "   confirmed: $(Format-Answer $a)"; return $true }
            Say "   after the wait: $(Format-Answer $a) - waiting again"
        } elseif ($d -eq 'reached') { Say "   $(Format-Answer $a)"; return $true }
        if ($d -eq 'low-quota') {
            $line = Get-FlipLine 'lowquota' '' $Want
            $en = "WAITING (do NOT flip): $Want is latest but only $($a.Remaining) API requests are left this hour (reserve $QuotaReserve for the app's own checks)"
            $tr = Tr "BEKLEN\u0130YOR ('latest' DE\u011e\u0130\u015eT\u0130R\u0130LMES\u0130N): $Want zaten 'latest', saatlik API kotas\u0131 bekleniyor"
            $hint = 'nothing to do: it starts by itself after the quota reset'
        } else {
            $line = Get-FlipLine 'waiting' '' $Want
            $en = "WAITING - FLIP NOW: the test repo's latest release must be $Want for phase $Phase (next: $Next); now: $(Format-Answer $a)"
            $tr = Tr "BEKLEN\u0130YOR - \u015e\u0130MD\u0130 DE\u011e\u0130\u015eT\u0130R\u0130N: faz $Phase i\u00e7in test deposunun 'latest' s\u00fcr\u00fcm\u00fc $Want olmal\u0131 (s\u0131radaki: $Next)"
            $hint = "lead, in a normal console: gh release edit $Want -R $($script:UpdtestRepo) --latest"
        }
        Set-Status @($line, "phase=$Phase next=$Next decision=$d deadline=$($deadline.ToString('s'))", $en, $tr, $hint)
        $shown = "$d|$($a.Tag)|$($a.Kind)"
        if ($shown -ne $lastShown -or ($polls % 6) -eq 0) { Say $line 'Yellow'; Say $en 'Yellow'; Say $tr 'Yellow'; Say "   ($hint)"; $lastShown = $shown }
        $left = ($deadline - (Get-Date)).TotalSeconds
        if ($left -le 0) { return $false }
        $delay = Get-PollDelay $a (Get-Epoch) $QuotaReserve $PollSec
        Start-Sleep -Seconds ([int][Math]::Max(1, [Math]::Min($delay, [Math]::Ceiling($left))))
    }
}

# ---------- child invocation ----------
function Get-ChildArgs($Row, [string]$OutFile, [bool]$Dry) {
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $Child, '-Scenario', $Row.Scenario, '-Releases', $Releases)
    if ($Probe) { $a += @('-Probe', $Probe) }
    if ($Work) { $a += @('-Work', $Work) }
    if ($OutFile) { $a += @('-Out', $OutFile) }
    $a += @($Row.Args)
    if ($Dry) { $a += '-DryRun' }
    return $a
}
# one command line for Start-Process (PS 5.1 joins an array without quoting): values with spaces quoted
function Join-CmdLine([string[]]$A) {
    return (@($A | ForEach-Object {
        if ($_ -match '"') { throw "argument with a quote refused: $_" }
        if ($_ -match '\s' -or $_ -eq '') { '"' + $_.TrimEnd('\') + '"' } else { $_ }
    }) -join ' ')
}

# ---------- plan ----------
Say "== TurkishDPI update rehearsal, all scenarios in one console $(Get-Date -Format s)$(if ($DryRun) { ' (DRY RUN: nothing is stopped, started, changed or waited for)' })"
Say "polling (GET only, never changed by this script): $($script:LatestApiUrl)"
Say "wrapper log: $(Format-TempPath $LogFile)"
Say "status file for the lead: $(Format-TempPath $StatusFile)  (flip latest only while it says flip=YES)"
foreach ($r in $runs) { Say ("   phase {0}  latest {1}  {2,-4} e2e_updtest.ps1 -Scenario {3}" -f $r.Phase, $r.Latest, $r.Id, $r.Label) }

if ($DryRun) {
    $a = Read-Latest
    Say "test repo now: $(Format-Answer $a)"
    $bad = 0
    foreach ($r in $runs) {
        $o = @(& powershell.exe @(Get-ChildArgs $r '' $true) 2>&1 | ForEach-Object { [string]$_ })
        $code = $LASTEXITCODE
        if ($code -ne 0) { $bad++ }
        Say ("   {0,-4} dry run exit {1}" -f $r.Id, $code)
        $o | Where-Object { $_ -match '^(from:|prerequisites:|PREREQUISITE|ERROR)|^   v\d' -or $_ -match 'must be newer|missing|refused|does not match' } | ForEach-Object { Say "        $_" }
    }
    Set-Status @((Get-FlipLine 'dry-run'), 'nothing was waited for')
    Say $(if ($bad) { "dry run: $bad scenario(s) with problems" } else { 'dry run: every scenario''s prerequisites OK' })
    exit $(if ($bad) { 2 } else { 0 })
}

# ---------- the real sequence ----------
$results = New-Object Collections.ArrayList
foreach ($r in $runs) { [void]$results.Add([pscustomobject]@{ Id = $r.Id; Label = $r.Label; Status = 'NOT RUN'; Minutes = ''; Exit = ''; Restore = ''; Result = ''; Folder = ''; Note = '' }) }
$exitCode = 0
$anyFail = $false
$confirmedPhase = ''
$p = $null
try {
    for ($i = 0; $i -lt $runs.Count; $i++) {
        $r = $runs[$i]; $res = $results[$i]
        Say ''
        Say "== $($r.Id) (phase $($r.Phase), latest must be $($r.Latest))"
        if (-not (Wait-Latest $r.Latest $r.Phase $r.Id ($confirmedPhase -ne $r.Phase))) {
            $res.Note = "timeout: $($r.Latest) was not latest within $PhaseWaitMin min; not started, nothing touched"
            Say "STOPPED before $($r.Id): $($r.Latest) did not become latest within $PhaseWaitMin minutes. Nothing was touched for this scenario. Resume with -StartAt $($r.Id)." 'Red'
            $exitCode = 2; break
        }
        $confirmedPhase = $r.Phase
        $out = New-ResultFile "e2e-updtest-$($r.Id)-$stamp"
        $res.Result = $out
        $runLine = Get-FlipLine 'running' $r.Id
        Set-Status @($runLine, "phase=$($r.Phase) latest=$($r.Latest)", "result file: $(Format-TempPath $out)")
        Say $runLine 'Cyan'
        Say "RUNNING $($r.Id): do NOT flip latest now (wait until the status says state=waiting)" 'Cyan'
        Say (Tr "\u00c7ALI\u015eIYOR $($r.Id): 'latest' \u015fimdi DE\u011e\u0130\u015eT\u0130R\u0130LMES\u0130N (durum state=waiting olana kadar bekleyin)") 'Cyan'
        $t0 = Get-Date
        $res.Status = 'RUNNING'
        $p = Start-Process -FilePath (Join-Path $PSHOME 'powershell.exe') -ArgumentList (Join-CmdLine (Get-ChildArgs $r $out $false)) -NoNewWindow -PassThru
        $null = $p.Handle   # keeps the exit code readable after the process ended
        try { while (-not $p.HasExited) { Start-Sleep -Milliseconds 500 } }
        finally {
            # Ctrl+C reached this loop: the child got it too and restores in its own finally - wait for it
            if (-not $p.HasExited) { Write-Host 'waiting for the scenario to finish its restore (do NOT close this window) ...' -ForegroundColor Yellow; $p.WaitForExit() }
        }
        $res.Minutes = [Math]::Round(((Get-Date) - $t0).TotalMinutes, 1)
        $res.Exit = $p.ExitCode
        $jt = ''
        try { $jt = [IO.File]::ReadAllText([IO.Path]::ChangeExtension($out, '.json')) } catch { $jt = '' }
        $oc = Get-ScenarioOutcome ([int]$res.Exit) $jt
        $res.Restore = $oc.Restore
        $wk = $(if ($Work) { $Work } else { Join-Path $env:ProgramData 'TurkishDPI-e2e' })
        $od = @(Get-ChildItem -LiteralPath $wk -Directory -Filter "out-updtest-$($r.Scenario)-*" -ErrorAction SilentlyContinue | Where-Object { $_.CreationTime -ge $t0.AddSeconds(-5) } | Sort-Object CreationTime)
        if ($od.Count) { $res.Folder = $od[-1].FullName }
        $p = $null
        if ($oc.Kind -eq 'pass') { $res.Status = 'PASS'; Say "$($r.Id): PASS ($($res.Minutes) min, restore verified)" 'Green'; continue }
        if ($oc.Kind -eq 'refused') {
            $res.Status = 'REFUSED'
            $res.Note = 'exit 2 before touching anything'
            Say "$($r.Id): refused before touching anything (exit 2): see $(Format-TempPath $out) - the sequence stops here." 'Red'
            $exitCode = 2; break
        }
        $res.Status = 'FAIL'
        $res.Note = "exit $($res.Exit), restore $($res.Restore)"
        $keep = Test-KeepGoing $KeepGoing.IsPresent ([int]$res.Exit) $res.Restore
        Say "$($r.Id): FAIL (exit $($res.Exit), restore step: $($res.Restore)) - $(if ($keep) { 'the sequence goes on (-KeepGoing)' } else { 'the sequence stops here' })." 'Red'
        Say "   result: $(Format-TempPath $out)$(if ($res.Folder) { " ; run output: $($res.Folder)" })"
        if ($res.Restore -ne 'PASS') { Say '   the restore was NOT verified: do NOT start TurkishDPI; follow the PROBLEM lines above (-RestoreFrom).' 'Red' }
        if ($keep) {
            $anyFail = $true
            $res.Note += ' (-KeepGoing: restore confirmed, going on)'
            Say "   -KeepGoing: the restore is confirmed (PASS), continuing with the next scenario; the phase waits still apply." 'Yellow'
            continue
        }
        $exitCode = $(if ($res.Exit -eq 2) { 2 } else { 1 }); break
    }
} finally {
    if ($p -and -not $p.HasExited) { Write-Host 'waiting for the scenario to finish its restore (do NOT close this window) ...' -ForegroundColor Yellow; $p.WaitForExit() }
    foreach ($x in $results) { if ($x.Status -eq 'RUNNING') { $x.Status = 'INTERRUPTED'; $x.Note = 'Ctrl+C: see its result file for the restore'; if ($exitCode -eq 0) { $exitCode = 2 } } }
    if (@($results | Where-Object { $_.Status -eq 'NOT RUN' }).Count -gt 0 -and $exitCode -eq 0) { $exitCode = 2 }
    if ($anyFail -and $exitCode -eq 0) { $exitCode = 1 }
    $sum = @('', "== summary $(Get-Date -Format s)")
    foreach ($x in $results) {
        $sum += ('   {0,-11} {1,-4} {2,-22} {3,6} min  {4}' -f $x.Status, $x.Id, $x.Label, $x.Minutes, $(if ($x.Note) { $x.Note } else { '' }))
        if ($x.Result) { $sum += "               result: $(Format-TempPath $x.Result)" }
        if ($x.Folder) { $sum += "               run output (admin-only): $($x.Folder)" }
    }
    $nr = @($results | Where-Object { $_.Status -eq 'NOT RUN' } | ForEach-Object { $_.Id })
    if ($nr.Count) { $sum += "   NOT RUN: $($nr -join ', ')$(if ($nr.Count -lt $results.Count) { " - resume with -StartAt $($nr[0])" })" }
    $sum += "   exit code: $exitCode"
    foreach ($l in $sum) { Say $l }
    try { [IO.File]::WriteAllLines($SummaryFile, [string[]]@($sum | ForEach-Object { Hide-Sensitive $_ })) } catch { }
    Set-Status (@((Get-FlipLine 'finished'), "exit=$exitCode") + $sum)
    Say "summary: $(Format-TempPath $SummaryFile)"
}
exit $exitCode
