<#
.SYNOPSIS
  Takes the numbers of the improvement plan's targets table from the real
  app, so two versions can be compared (text table + JSON).

.DESCRIPTION
  Parts (select with -Only / -Skip):
    task-roundtrip  before anything is stopped: the logon task must be re-creatable (see tools\e2e.ps1)
    startup   time from the "starting" log line to the first "decision: preset"
              line on a known network, several runs, median. Two numbers per run:
              log seconds (timestamps of the two lines, 1 s resolution, what the
              plan names) and wall milliseconds (process start -> decision line seen,
              polled every 25 ms).
    pause     response of the "Duraklat" button while the startup scan runs: time
              from pressing it (UI Automation call) to the "paused" log line.
              Includes the probe's own start-up (~0.1-0.3 s). A run where the scan had
              already finished is marked and left out of the median.
    exit      the same for "Cikis": time to "exit: window hidden, stopping" and until
              the process and its engine are gone.
    packets   diverted packets per connection on preset 0: the engine is started alone
              with the preset-0 arguments of the last scan (from the log), N known URLs
              are opened on fresh connections, the STATS counters are compared. Close
              browsers and other network programs first: STATS counts every diverted
              packet of the machine.
    selftest  --selftest: average blocked-site time and the engine latency lines
              ("with engine .. ms, without .. ms, difference .. ms").

  Prerequisites: elevated PowerShell 5.1+ (refuses otherwise), the app has run on this
  network before (the learned preset makes the "known network" case), build\uia_probe.exe.
  -Exe: the exe to measure (default: the installed Program Files copy, measured in
  place). Any other exe is copied with its folder (WinDivert files must sit next to it)
  into a run folder.

  Safety of the backup: the run folder (-Work, default %ProgramData%\TurkishDPI-e2e) is created
  by the script with a protected DACL (SYSTEM + Administrators, owner Administrators, no
  inheritance); backups (Program Files files, ini, task XML) and the copies of the measured exe
  and of the probe live there with their SHA-256; every backup file is hash-checked before it is
  copied back. The run folder is kept when the restore reported a problem or the run was
  interrupted; finish later with -RestoreFrom <folder>. Only TurkishDPI processes running the
  Program Files exe or an exe inside the run folder are ever stopped.

  What it changes: stops the running app, starts/stops the measured exe many times,
  backs up and restores exactly like tools\e2e.ps1 (Program Files copy, logon task,
  ini - the learned stats of the measured network are put back, too - and restarts the
  app that was running). Never touches antivirus settings; deletes only its run folder.

  Output: <Out> (text; default a new file under %TEMP%\TurkishDPI-e2e-results) and the same name with .json. -CompareWith <older json> prints the deltas.
  Exit codes: 0 done, 1 a part failed or the restore did not match, 2 prerequisites.

.PARAMETER Exe          exe to measure (default: installed Program Files copy)
.PARAMETER Runs         runs per part (default 5); -Warmup extra first startup runs are dropped
.PARAMETER Warmup       startup runs not counted (default 1: the first run may learn)
.PARAMETER Urls         URLs for the packets part
.PARAMETER Label        name in the table (default: the exe's file version)
.PARAMETER CompareWith  JSON of an earlier run
.PARAMETER RestoreFrom  finish a restore from a kept run folder
.PARAMETER Probe, Work, Out, Only, Skip, DryRun, KeepWork   as in tools\e2e.ps1 (the probe must be prebuilt)

.EXAMPLE
  .\tools\measure.ps1 -DryRun
  .\tools\measure.ps1 -Runs 5 -Out C:\temp\v202.txt
  .\tools\measure.ps1 -Exe build\x64\TurkishDPI.exe -CompareWith C:\temp\v202.txt.json
#>
param(
    [string]$Exe = '',
    [int]$Runs = 5,
    [int]$Warmup = 1,
    [string[]]$Urls = @('https://discord.com/', 'https://www.roblox.com/', 'https://www.wattpad.com/', 'https://www.wikipedia.org/', 'https://github.com/'),
    [string]$Label = '',
    [string]$CompareWith = '',
    [string]$Probe = '',
    [string]$Work = '',
    [string]$Out = '',
    [string[]]$Only = @(),
    [string[]]$Skip = @(),
    [string]$RestoreFrom = '',
    [switch]$DryRun,
    [switch]$KeepWork
)
$ErrorActionPreference = 'Continue'
$Repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'e2e_common.ps1')
$Only = Split-List $Only; $Skip = Split-List $Skip; $Urls = Split-List $Urls

$Parts = @('task-roundtrip', 'startup', 'pause', 'exit', 'packets', 'selftest')
Assert-StepNames $Only $Parts '-Only'
Assert-StepNames $Skip $Parts '-Skip'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
if (-not $Work) { $Work = Join-Path $env:ProgramData 'TurkishDPI-e2e' }
$run = Join-Path $Work "run-measure-$stamp"
if ($RestoreFrom) { exit (Invoke-RestoreFromFolder $RestoreFrom $Work ([bool]$DryRun)) }
try { if ($Out) { $Out = Resolve-OutFile $Out } } catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 }

$problems = @()
if (-not $Exe) { $Exe = $PfExe }
if (-not (Test-Path -LiteralPath $Exe)) { $problems += "exe not found: $Exe" } else { $Exe = (Resolve-Path -LiteralPath $Exe).Path }
$probeSrc = Find-Probe $Probe $Repo
if (-not $probeSrc) { $problems += 'a prebuilt uia_probe.exe is required (nothing is built by this script): see tools\README.md, or pass -Probe' }
if (-not (Test-Path -LiteralPath $DataDir)) { $problems += "$DataDir does not exist: start the installed app once" }
if ($Runs -lt 1) { $problems += '-Runs must be at least 1' }

if ($DryRun) {
    Write-Host '== measure dry run (nothing is stopped or started)'
    Assert-Elevated $true
    Write-Host "exe: $Exe version $(if (Test-Path -LiteralPath $Exe) { Get-FileVer $Exe })"
    Write-Host "probe: $probeSrc ; runs $Runs, warm-up $Warmup"
    Write-DryState
    foreach ($p in $Parts) { Write-Host ("   {0,-9} {1}" -f $p, $(if (Test-Selected $p $Only $Skip) { 'will run' } else { 'not selected' })) }
    Write-Host "output: $(if ($Out) { $Out + ' (+ .json)' } else { '<your TEMP>\TurkishDPI-e2e-results\measure-<time>-<random>.txt (+ .json)' }) ; protected run folder $run"
    if ($problems.Count -gt 0) { Write-Host 'PREREQUISITE PROBLEMS:'; $problems | ForEach-Object { Write-Host "   $_" }; exit 2 }
    Write-Host 'prerequisites: OK'
    exit 0
}

Assert-Elevated $false
if ($problems.Count -gt 0) { $problems | ForEach-Object { Write-Host "ERROR: $_" }; exit 2 }
if (-not $Out) { try { $Out = New-ResultFile "measure-$stamp" } catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 } }
$Json = [IO.Path]::ChangeExtension($Out, '.json')
Assert-NoForeignProcs
$whyWork = Test-WorkLocation $Work
if ($whyWork) { Write-Host "ERROR: -Work: $whyWork"; exit 2 }
try {
    Get-ProtectedDir $Work
    $Work = Get-LongPath $Work
    $run = Join-Path $Work "run-measure-$stamp"
    New-ProtectedDir $run
    $script:RunRoot = $run
    $script:ProbeExe = Copy-Probe $probeSrc $run
    # measured exe: the installed copy runs in place, anything else from a copy of its folder inside the run folder
    $mExe = $Exe
    if ($Exe -ine $PfExe -and (-not $PfExe86 -or $Exe -ine $PfExe86)) { $d = Join-Path $run 'pkg'; [void](Copy-Package (Split-Path $Exe) $d); $mExe = Join-Path $d (Split-Path $Exe -Leaf) }
    $before = Save-State $run
    if ($before.Errors.Count -eq 0 -and -not (Save-Manifest $before)) { $before.Errors += 'manifest.json could not be written and read back' }
} catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 }
if ($before.Errors.Count -gt 0) {
    $before.Errors | ForEach-Object { Write-Host "ERROR: snapshot incomplete: $_" }
    Write-Host 'nothing was stopped or changed'
    Remove-RunFolder $run $Work
    if (Test-Path -LiteralPath $run) { Write-Host "NOTE: the partial run folder is still there (admin-only): $run" }
    exit 2
}
$script:OutFile = $Out
Set-Content -LiteralPath $Out -Value "== TurkishDPI measure $(Get-Date -Format s)" -Encoding UTF8
$ver = Get-FileVer $mExe
if (-not $Label) { $Label = $ver }
$sha = Get-FileSha $mExe
Out-Line "measuring: $Exe (version $ver, sha256 $sha), label '$Label', runs $Runs ; protected run folder $run ; probe copy sha256 $(Get-FileSha $script:ProbeExe)"
Show-State $before 'state before the measurement'

function Get-Median($values) {
    $v = @($values | Where-Object { $_ -ne $null } | Sort-Object)
    if ($v.Count -eq 0) { return $null }
    if ($v.Count % 2 -eq 1) { return [double]$v[($v.Count - 1) / 2] }
    return ([double]$v[$v.Count / 2 - 1] + [double]$v[$v.Count / 2]) / 2
}
function Round1($x) { if ($x -eq $null) { return $null } return [Math]::Round([double]$x, 1) }
function Summarize($values) {
    $v = @($values | Where-Object { $_ -ne $null })
    if ($v.Count -eq 0) { return @{ n = 0; median = $null; min = $null; max = $null } }
    return @{ n = $v.Count; median = (Round1 (Get-Median $v)); min = (Round1 ($v | Measure-Object -Minimum).Minimum); max = (Round1 ($v | Measure-Object -Maximum).Maximum) }
}

$M = [ordered]@{}
$finished = $false
try {
    $needPrepare = @($Parts | Where-Object { $_ -ne 'task-roundtrip' -and (Test-Selected $_ $Only $Skip) }).Count -gt 0
    Invoke-Step 'task-roundtrip' { Invoke-TaskRoundtrip $before } $Only $Skip $false $needPrepare
    if ($needPrepare) {
        Invoke-Step 'prepare' {
            $before.Touched = $true
            Chk (Stop-AllApp) 'the installed app and its engine are stopped'
            [void](Save-Ini $before 'afterstop')
            Chk ($before.Errors.Count -eq 0) 'ini copied again after the app stopped'
            Chk (Save-Manifest $before) 'manifest written in the protected run folder'
        } $Only $Skip $false $true
    }

    # ---------- startup ----------
    Invoke-Step 'startup' {
        $rows = @()
        for ($i = 1; $i -le ($Warmup + $Runs); $i++) {
            [void](Stop-AllApp)
            $m = Get-LogMark
            $sw = [Diagnostics.Stopwatch]::StartNew()
            $p = Start-Process -FilePath $mExe -PassThru -WorkingDirectory (Split-Path $mExe)
            $ok = Wait-Log $m 'decision: preset|driver error' 60 25
            $wall = $sw.ElapsedMilliseconds
            $l = Get-LogSince $m
            $ts = Get-LogTime (@($l | Where-Object { $_ -match ' starting$' })[0])
            $td = Get-LogTime (@($l | Where-Object { $_ -match 'decision: preset' })[0])
            $logS = $null; if ($ts -and $td) { $logS = ($td - $ts).TotalSeconds }
            $reason = ''; $dl = @($l | Where-Object { $_ -match 'decision: preset' })[0]; if ($dl -match 'reason=(\w+)') { $reason = $Matches[1] }
            Ev ("run {0}{1}: log {2} s, wall {3} ms, decision ok={4} reason={5}" -f $i, $(if ($i -le $Warmup) { ' (warm-up)' } else { '' }), $logS, $wall, $ok, $reason)
            if ($i -gt $Warmup -and $ok -and $td) { $rows += @{ logS = $logS; wallMs = $wall } }
        }
        [void](Stop-AllApp)
        $M['startup_log_s'] = Summarize ($rows | ForEach-Object { $_.logS })
        $M['startup_wall_ms'] = Summarize ($rows | ForEach-Object { $_.wallMs })
        $M['startup_runs'] = @($rows)
        Chk ($rows.Count -gt 0) "at least one run reached a decision ($($rows.Count) of $Runs)"
    } $Only $Skip $false

    # ---------- pause / exit while the startup scan runs ----------
    function Start-AndWaitScan {
        [void](Stop-AllApp)
        $m = Get-LogMark
        $p = Start-Process -FilePath $mExe -PassThru -WorkingDirectory (Split-Path $mExe)
        $script:ExpectPid = $p.Id
        [void](Wait-Window 20)
        $inScan = Wait-Log $m 'scan: reason=|starting engine' 20 20
        return @{ Mark = $m; Proc = $p; InScan = $inScan }
    }
    Invoke-Step 'pause' {
        $rows = @()
        for ($i = 1; $i -le $Runs; $i++) {
            $s = Start-AndWaitScan
            $sw = [Diagnostics.Stopwatch]::StartNew()
            $rc = Press (Tr 'Duraklat')
            $ok = Wait-Log $s.Mark '\[app\] paused$' 30 20
            $ms = $sw.ElapsedMilliseconds
            Start-Sleep -Milliseconds 300
            $l = Get-LogSince $s.Mark
            $pi = [array]::FindIndex([string[]]$l, [Predicate[string]]{ param($x) $x -match '\[app\] paused$' })
            $di = [array]::FindIndex([string[]]$l, [Predicate[string]]{ param($x) $x -match 'decision: preset' })
            $during = ($di -lt 0 -or $di -gt $pi)
            Ev ("run {0}: probe rc {1}, paused after {2} ms, scan still running at that time: {3}" -f $i, $rc, $ms, $during)
            if ($rc -eq 0 -and $ok -and $during) { $rows += $ms }
        }
        [void](Stop-AllApp)
        $M['pause_ms'] = Summarize $rows
        $M['pause_runs'] = @($rows)
        Chk ($rows.Count -gt 0) "at least one pause run landed inside the scan ($($rows.Count) of $Runs)"
        if ($rows.Count -lt $Runs) { Ev 'NOTE: on a known network the startup scan is short; runs that missed it are not counted' }
    } $Only $Skip $false

    Invoke-Step 'exit' {
        $rows = @(); $hiddenRows = @()
        for ($i = 1; $i -le $Runs; $i++) {
            $s = Start-AndWaitScan
            [void](Press (Tr 'Ayarlar')); Start-Sleep -Milliseconds 400
            $sw = [Diagnostics.Stopwatch]::StartNew()
            $rc = Press (Tr '\u00c7\u0131k')
            $hid = Wait-Log $s.Mark 'exit: window hidden, stopping' 30 20
            $hms = $sw.ElapsedMilliseconds
            $gone = Wait-Until { (Get-AppProcs).Count -eq 0 } 40 25
            $ms = $sw.ElapsedMilliseconds
            $dl = @(Get-LogSince $s.Mark | Where-Object { $_ -match 'decision: preset' }).Count
            Ev ("run {0}: probe rc {1}, window hidden after {2} ms, process gone after {3} ms (gone={4}), decision already logged: {5}" -f $i, $rc, $hms, $ms, $gone, ($dl -gt 0))
            if ($rc -eq 0 -and $hid -and $gone) { $rows += $ms; $hiddenRows += $hms }
            [void](Stop-AllApp)
        }
        $M['exit_hidden_ms'] = Summarize $hiddenRows
        $M['exit_gone_ms'] = Summarize $rows
        $M['exit_runs'] = @($rows)
        Chk ($rows.Count -gt 0) "at least one exit run completed ($($rows.Count) of $Runs)"
    } $Only $Skip $false

    # ---------- packets per connection on preset 0 ----------
    Invoke-Step 'packets' {
        $rows = @()
        for ($i = 1; $i -le $Runs; $i++) {
            [void](Stop-AllApp)
            $eo = Join-Path $run "engine-$i.txt"
            $e = Start-EngineAlone $mExe $eo
            try {
                if (-not $e.Ready) { Ev "run ${i}: engine did not report a start"; continue }
                Start-Sleep -Seconds 3
                $b = Get-LastStats $eo
                $okc = 0
                foreach ($u in $Urls) { $t = Test-Url $u 15000; if ($t.Ok) { $okc++ } else { Ev "run ${i}: $u failed ($($t.Err))" } }
                Start-Sleep -Seconds 5   # STATS every 2 s when changed
                $a = Get-LastStats $eo
                if (-not $a) { Ev "run ${i}: no STATS line"; continue }
                $dp = $a['packets'] - $(if ($b) { $b['packets'] } else { 0 })
                $dh = $a['https'] - $(if ($b) { $b['https'] } else { 0 })
                $dd = $a['dns'] - $(if ($b) { $b['dns'] } else { 0 })
                $ppc = $null; if ($okc -gt 0) { $ppc = $dp / $okc }
                Ev ("run {0}: {1} of {2} URLs opened; diverted packets +{3} (https +{4}, dns +{5}); {6} packets per connection, maxpay {7}" -f $i, $okc, $Urls.Count, $dp, $dh, $dd, (Round1 $ppc), $a['maxpay'])
                if ($okc -gt 0) { $rows += @{ packets = $dp; https = $dh; dns = $dd; conns = $okc; perConn = $ppc; perConnNoDns = (($dp - $dd) / $okc) } }
            } finally { if (-not $e.Proc.HasExited) { Stop-Process -Id $e.Proc.Id -Force -ErrorAction SilentlyContinue } }
        }
        $M['packets_per_connection'] = Summarize ($rows | ForEach-Object { $_.perConn })
        $M['packets_per_connection_no_dns'] = Summarize ($rows | ForEach-Object { $_.perConnNoDns })
        $M['https_per_connection'] = Summarize ($rows | ForEach-Object { $_.https / $_.conns })
        $M['packets_runs'] = @($rows)
        Ev 'note: "packets" in STATS counts every diverted packet of the machine (DNS too); the no_dns value subtracts the dns counter'
        Chk ($rows.Count -gt 0) "at least one packets run produced numbers ($($rows.Count) of $Runs)"
    } $Only $Skip $false

    # ---------- selftest ----------
    Invoke-Step 'selftest' {
        $n = [Math]::Min($Runs, 3)
        $avg = @(); $diff = @(); $with = @(); $wo = @()
        for ($i = 1; $i -le $n; $i++) {
            $r = Invoke-Selftest $mExe 180
            $pass = (@($r.Lines | Where-Object { $_ -match 'SELFTEST PASS' }).Count -eq 1)
            $a = $null; $l = @($r.Lines | Where-Object { $_ -match 'avg_ms=(\d+)' })[0]; if ($l -match 'avg_ms=(\d+)') { $a = [int]$Matches[1] }
            $lat = @($r.Lines | Where-Object { $_ -match 'SELFTEST latency' })[0]
            $w = $null; $o = $null; $dv = $null
            if ($lat -match 'with engine (-?\d+) ms, without (-?\d+) ms, difference (-?\d+) ms') { $w = [int]$Matches[1]; $o = [int]$Matches[2]; $dv = [int]$Matches[3] }
            Ev ("run {0}: exit {1}, pass {2}, avg blocked-site {3} ms, latency with {4} / without {5} / difference {6} ms" -f $i, $r.Exit, $pass, $a, $w, $o, $dv)
            if ($pass) { $avg += $a; $diff += $dv; $with += $w; $wo += $o }
        }
        $M['selftest_avg_ms'] = Summarize $avg
        $M['selftest_latency_diff_ms'] = Summarize $diff
        $M['selftest_latency_with_ms'] = Summarize $with
        $M['selftest_latency_without_ms'] = Summarize $wo
        Chk ($avg.Count -gt 0) "at least one selftest passed ($($avg.Count) of $n)"
    } $Only $Skip $false
    $finished = $true
}
finally {
    try {
        # ---------- the table ----------
        $rowsDef = @(
            @('startup_log_s',               'start -> decision, log timestamps (s)', 'startup_log_s'),
            @('startup_wall_ms',             'start -> decision, wall (ms)',          'startup_wall_ms'),
            @('pause_ms',                    'Duraklat during scan (ms)',             'pause_ms'),
            @('exit_hidden_ms',              'Cikis: window hidden (ms)',             'exit_hidden_ms'),
            @('exit_gone_ms',                'Cikis: process gone (ms)',              'exit_gone_ms'),
            @('packets_per_connection',      'diverted packets / connection',         'packets_per_connection'),
            @('packets_per_connection_no_dns', 'same, without DNS packets',           'packets_per_connection_no_dns'),
            @('https_per_connection',        'ClientHellos / connection',             'https_per_connection'),
            @('selftest_avg_ms',             'selftest: blocked sites avg (ms)',      'selftest_avg_ms'),
            @('selftest_latency_diff_ms',    'selftest: engine latency diff (ms)',    'selftest_latency_diff_ms')
        )
        $other = $null
        if ($CompareWith -and (Test-Path -LiteralPath $CompareWith)) { try { $other = Get-Content -LiteralPath $CompareWith -Raw | ConvertFrom-Json } catch { Out-Line "could not read $CompareWith" } }
        Out-Line ''
        Out-Line ("== measurements: {0} (version {1})" -f $Label, $ver)
        $hdr = '{0,-42} {1,4} {2,9} {3,9} {4,9}' -f 'metric', 'n', 'median', 'min', 'max'
        if ($other) { $hdr += ('  | {0,9} {1,9}' -f 'older', 'delta') }
        Out-Line $hdr
        foreach ($r in $rowsDef) {
            if (-not $M.Contains($r[0])) { continue }
            $s = $M[$r[0]]
            $line = '{0,-42} {1,4} {2,9} {3,9} {4,9}' -f $r[1], $s.n, $s.median, $s.min, $s.max
            if ($other) {
                $o = $other.metrics.($r[0])
                if ($o -and $o.median -ne $null -and $s.median -ne $null) { $line += ('  | {0,9} {1,9}' -f $o.median, (Round1 ($s.median - $o.median))) }
            }
            Out-Line $line
        }
        $obj = @{ label = $Label; version = $ver; sha256 = $sha; exe = $Exe; date = (Get-Date -Format s); runs = $Runs; warmup = $Warmup
                  os = [Environment]::OSVersion.VersionString; metrics = $M; urls = @($Urls) }
        $obj | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $Json -Encoding UTF8
    } catch { Out-Line "could not print or write the table: $($_.Exception.Message)" }
    $script:ExitCode = Complete-Run $before 'measure' $null $Work $finished ([bool]$KeepWork) $null
    Out-Line "text: $Out ; json: $Json"
}
exit $script:ExitCode
