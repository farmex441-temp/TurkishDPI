<#
  Pure helpers of tools\e2e_updtest.ps1 (dot-sourced; no admin, no system state): the scenario table,
  the release folder check (SHA256SUMS.txt), the zip extraction without path tricks, and what an exe
  says about where it looks for updates. Tested by tools\e2e_helpers_test.ps1.
  UPDATE-TEST BRANCH ONLY (updtest/v3.0): never merged into the product.
#>

$script:UpdtestRepo = 'farmex441-temp/TurkishDPI-updtest'
$script:RealRepo = 'farmex441-temp/TurkishDPI'
$script:BrokenMarker = 'TEST ONLY: broken update-test build'

# The plan of build\updtest\RUNBOOK.md: v2.1.0 (released code), v2.98.0 good, v2.98.1 broken,
# v2.98.2 good. Per scenario: the copy that runs first (From), the release that must be "latest" in the
# test repo (To), whether To is the broken build, the remembered failed tag (S6), how the update is
# started, and the time budget in minutes.
function Get-UpdtestPlan([string]$Scenario) {
    switch ($Scenario) {
        'S1' { return @{ From = 'v2.1.0';  To = 'v2.98.0'; Broken = $false; Failed = '';        Auto = 0; Budget = 20; What = 'one-click, 2.1.0 -> newest' } }
        'S2' { return @{ From = 'v2.1.0';  To = 'v2.98.0'; Broken = $false; Failed = '';        Auto = 1; Budget = 20; What = 'automatic, 2.1.0 -> newest' } }
        'S3' { return @{ From = 'v2.1.0';  To = 'v2.98.1'; Broken = $true;  Failed = '';        Auto = 1; Budget = 35; What = 'rollback by the OLD code (2.1.0)' } }
        'S4' { return @{ From = 'v2.98.0'; To = 'v2.98.1'; Broken = $true;  Failed = '';        Auto = 1; Budget = 35; What = 'rollback by the NEW code (3.0 based)' } }
        'S5' { return @{ From = 'v2.98.0'; To = 'v2.98.2'; Broken = $false; Failed = '';        Auto = 1; Budget = 20; What = '3.x -> 3.x+1 with a timed pause handed over' } }
        'S6' { return @{ From = 'v2.1.0';  To = 'v2.98.2'; Broken = $false; Failed = 'v2.98.1'; Auto = 1; Budget = 20; What = 'recovery: a newer good release after a failed one' } }
    }
    return $null
}

# What a scenario does, step by step (printed by -DryRun; the real run follows the same order).
function Get-ScenarioSteps([string]$Scenario) {
    $common = @('snapshot (Program Files files, logon task XML, ini) into the protected run folder; task round-trip check',
                'stop the installed app (app before engine); back up ini + data files; delete the logon task for the run; stage folder must be empty (first failed check stops)',
                'ini: AutoUpdate / CheckUpdates=1 / UpdateLastCheck removed / UpdateFailed* removed / WatchdogMinutes marker',
                'copy the -From package into the run folder')
    $tail = @('only if touched: stop the copies; empty + VERIFY the stage folder; restore Program Files, task, ini, data files; SAME/DIFF; installed app started only if verified, must protect again')
    switch ($Scenario) {
        'S1' { $s = @('start the copy with its window; wait "update: vX available" (first check 2 min after the first decision)',
                      'press the banner "Yeni surum hazir" (UI Automation Invoke); "download requested"; "downloaded, verified and staged"',
                      'check the hand-over: new process at the same path, byte-identical exe, both confirmation lines, window shown (not --tray), protection active, texts, .old gone within 60 s, stage + journal empty, ini marker + [net_] sections kept') }
        'S2' { $s = @('start the copy with --tray; no window; wait "downloaded, verified and staged" (no click)',
                      'trigger: restart -> stop and start with --tray: "is staged: installed before the engine starts" (before any engine); or lock -> LockWorkStation, "nobody at the screen for a minute, installing"',
                      'check the hand-over as S1, but quiet: --tray and no window') }
        { $_ -eq 'S3' -or $_ -eq 'S4' } { $s = @('start the copy with --tray; wait "downloaded, verified and staged" (the broken build)',
                      'restart -> install at start; the new exe logs "TEST ONLY: broken ..." and never confirms; "did not confirm in time"/"exited before confirming"; "rolled back to <From>"',
                      'check: old exe byte-identical, one app instance, UpdateFailedTag/Count/Kind, decision + engine again',
                      'watch -NoRetryMin minutes (evidence only; NOT TESTED below 120 s): no second "update: installing" in this run; "update: moment:" lines checked when logged',
                      'strike 1 (too slow): restart -> second attempt at start -> rollback -> strike 2, "not installed automatically again", stage emptied',
                      'restart with the check due: "failed before: not installed automatically", nothing downloaded or installed') }
        'S5' { $s = @('start the copy with its window; wait "downloaded, verified and staged"',
                      'window to the tray; tray menu "1 saat duraklat"; "paused for 60 minute(s)"',
                      'second start shows the window; press "<To> kurulmaya hazir: Simdi kur" (or Ayarlar -> "Simdi kur")',
                      'check: "the timed pause is handed over (N minute(s) left)"; new process has --start-paused-for N, logs "timed pause handed over" and "paused (as before the update)", no engine; exe, texts, stage, ini as S1') }
        'S6' { $s = @('ini remembers -Failed as blocked (UpdateFailedTag/Count=2/Kind=start)',
                      'start with --tray; "<To> is newer than the failed <Failed>: tried again"; staged',
                      'restart -> install at start; hand-over checks as S2; UpdateFailedTag cleared') }
        default { $s = @() }
    }
    return @($common + $s + $tail)
}

# 'v2.98.1' -> [version] 2.98.1, $null when it is not v<n>.<n>.<n>
function ConvertFrom-Tag([string]$Tag) {
    if ($Tag -notmatch '^v(\d{1,5})\.(\d{1,5})\.(\d{1,5})$') { return $null }
    return [version]("{0}.{1}.{2}" -f [int]$Matches[1], [int]$Matches[2], [int]$Matches[3])
}

# SHA256SUMS.txt text -> @{ <file name> = <UPPER hex> } (the CI format "<hex>  <name>"; "*name" allowed)
function Read-SumsText([string]$Text) {
    $h = @{}
    foreach ($l in ($Text -split "`r?`n")) {
        if ($l -match '^([0-9a-fA-F]{64}) [ *]?(\S.*)$') { $h[$Matches[2].Trim()] = $Matches[1].ToUpperInvariant() }
    }
    return $h
}

# <Releases>\<tag>\ must hold SHA256SUMS.txt and TurkishDPI-<tag>-x64.zip whose SHA-256 is listed there.
# Returns @{ Ok; Problems; Zip }.
function Test-ReleaseDir([string]$Releases, [string]$Tag) {
    $r = @{ Ok = $false; Problems = @(); Zip = $null }
    $dir = Join-Path $Releases $Tag
    $name = "TurkishDPI-$Tag-x64.zip"
    if (-not (Test-Path -LiteralPath $dir -PathType Container)) { $r.Problems += "$Tag`: folder $dir missing (gh release download $Tag ...)"; return $r }
    $sumsFile = Join-Path $dir 'SHA256SUMS.txt'
    $zip = Join-Path $dir $name
    if (-not (Test-Path -LiteralPath $sumsFile -PathType Leaf)) { $r.Problems += "$Tag`: SHA256SUMS.txt missing" }
    if (-not (Test-Path -LiteralPath $zip -PathType Leaf)) { $r.Problems += "$Tag`: $name missing" }
    if (@($r.Problems).Count -gt 0) { return $r }
    $sums = Read-SumsText ([IO.File]::ReadAllText($sumsFile))
    if (-not $sums.ContainsKey($name)) { $r.Problems += "$Tag`: $name is not listed in SHA256SUMS.txt"; return $r }
    $got = (Get-FileHash -Algorithm SHA256 -LiteralPath $zip).Hash
    if ($got -ne $sums[$name]) { $r.Problems += "$Tag`: $name does not match SHA256SUMS.txt"; return $r }
    $r.Ok = $true; $r.Zip = $zip
    return $r
}

# Extracts a release zip into $Dest (must not exist or be empty) without trusting entry names: every
# entry must be "<one top folder>/<file>" with a plain file name (no "..", no drive, no backslash, no
# deeper folder - the CI zips look exactly like that). Returns the package folder (exe + WinDivert +
# texts) or throws.
function Expand-ReleaseZip([string]$Zip, [string]$Dest) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if ((Test-Path -LiteralPath $Dest) -and @(Get-ChildItem -LiteralPath $Dest -Force).Count -gt 0) { throw "$Dest is not empty" }
    [void][IO.Directory]::CreateDirectory($Dest)
    $z = [IO.Compression.ZipFile]::OpenRead($Zip)
    try {
        $top = $null
        foreach ($e in $z.Entries) {
            $n = $e.FullName
            if ($n.EndsWith('/')) { continue }
            # case-SENSITIVE: under a Turkish culture -match folds "I" to dotless i (U+0131), which is outside A-Za-z
            if ($n -cnotmatch '^([A-Za-z0-9._-]+)/([A-Za-z0-9._-]+)$' -or $n.Contains('..')) { throw "unexpected entry in $Zip`: $n" }
            [void]($n -cmatch '^([A-Za-z0-9._-]+)/([A-Za-z0-9._-]+)$')
            if ($null -eq $top) { $top = $Matches[1] } elseif ($top -ne $Matches[1]) { throw "more than one top folder in $Zip" }
            $out = Join-Path (Join-Path $Dest $Matches[1]) $Matches[2]
            [void][IO.Directory]::CreateDirectory((Split-Path $out))
            [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $out, $false)
        }
        if (-not $top) { throw "$Zip holds no files" }
        $pkg = Join-Path $Dest $top
        if (-not (Test-Path -LiteralPath (Join-Path $pkg 'TurkishDPI.exe'))) { throw "$Zip holds no $top/TurkishDPI.exe" }
        return $pkg
    } finally { $z.Dispose() }
}

# Where an exe looks for updates: @{ Updtest = occurrences of the test repo; Real = occurrences of the
# real repo NOT followed by "-updtest"; Broken = it carries the broken-build marker } (ASCII and UTF-16LE).
function Get-ExeRepoFacts([string]$Exe) {
    $b = [IO.File]::ReadAllBytes($Exe)
    $res = @{ Updtest = 0; Real = 0; Broken = $false }
    # a byte-for-byte search through a 1:1 Latin-1 string view of the file
    $hay = [Text.Encoding]::GetEncoding(28591).GetString($b)
    foreach ($enc in @([Text.Encoding]::ASCII, [Text.Encoding]::Unicode)) {
        $needle = [Text.Encoding]::GetEncoding(28591).GetString($enc.GetBytes($script:RealRepo))
        $suffix = [Text.Encoding]::GetEncoding(28591).GetString($enc.GetBytes('-updtest'))
        $i = 0
        while (($i = $hay.IndexOf($needle, $i, [StringComparison]::Ordinal)) -ge 0) {
            $after = $i + $needle.Length
            if ($after + $suffix.Length -le $hay.Length -and $hay.Substring($after, $suffix.Length) -eq $suffix) { $res.Updtest++ } else { $res.Real++ }
            $i = $after
        }
        if ($enc -eq [Text.Encoding]::ASCII -and $hay.IndexOf($script:BrokenMarker, [StringComparison]::Ordinal) -ge 0) { $res.Broken = $true }
    }
    return $res
}

# the [net_<id>] section names of an ini text (the learned per-network data)
function Get-NetSections([string]$IniText) {
    return @([regex]::Matches([string]$IniText, '(?m)^\s*\[(net_[0-9A-Za-z]+)\]\s*$') | ForEach-Object { $_.Groups[1].Value })
}

# ---------- tools\e2e_updtest_all.ps1: the whole sequence in one elevated console ----------
$script:LatestApiUrl = "https://api.github.com/repos/$($script:UpdtestRepo)/releases/latest"

# The sequence: phase A (latest v2.98.0) S1, S2; phase B (v2.98.1) S3, S4; phase C (v2.98.2) S5, S6,
# S6 -From v2.98.0. Latest = the scenario plan's To (Get-UpdtestPlan), so the two tables cannot drift.
function Get-UpdtestSequence {
    $rows = @(@{ Id = 'S1'; Scenario = 'S1'; Args = @() }, @{ Id = 'S2'; Scenario = 'S2'; Args = @() },
              @{ Id = 'S3'; Scenario = 'S3'; Args = @() }, @{ Id = 'S4'; Scenario = 'S4'; Args = @() },
              @{ Id = 'S5'; Scenario = 'S5'; Args = @() }, @{ Id = 'S6'; Scenario = 'S6'; Args = @() },
              @{ Id = 'S6b'; Scenario = 'S6'; Args = @('-From', 'v2.98.0') })
    $phase = @{ 'v2.98.0' = 'A'; 'v2.98.1' = 'B'; 'v2.98.2' = 'C' }
    foreach ($r in $rows) {
        $r.Latest = (Get-UpdtestPlan $r.Scenario).To
        $r.Phase = $phase[$r.Latest]
        $r.Label = ($r.Scenario + $(if ($r.Args.Count) { ' ' + ($r.Args -join ' ') } else { '' }))
    }
    return $rows
}

# The rows to run: -Scenarios (ids, in sequence order whatever order they are given) and -StartAt (first
# id to run). Throws on an unknown id or a StartAt outside the chosen rows.
function Select-UpdtestRuns($Seq, [string[]]$Scenarios, [string]$StartAt) {
    $ids = @($Seq | ForEach-Object { $_.Id })
    foreach ($s in @($Scenarios)) { if ($s -and $ids -notcontains $s) { throw "unknown scenario id '$s' (known: $($ids -join ', '))" } }
    $rows = @($Seq | Where-Object { -not @($Scenarios | Where-Object { $_ }).Count -or $Scenarios -contains $_.Id })
    if ($StartAt) {
        $i = [array]::IndexOf([string[]]@($rows | ForEach-Object { $_.Id }), $StartAt)
        if ($i -lt 0) { throw "-StartAt $StartAt is not among the scenarios to run ($(@($rows | ForEach-Object { $_.Id }) -join ', '))" }
        $rows = @($rows[$i..($rows.Count - 1)])
    }
    return $rows
}

# One answer of the releases/latest API -> @{ Ok; Tag; Kind ('ok' | 'ratelimit' | 'error'); Why; Remaining; Reset }.
# $Status 0 = no HTTP answer (network error, $Body holds the reason). Remaining/Reset come from the
# X-RateLimit-* headers ($null when absent). Never Ok without a well-formed tag_name.
# $Last: the previous parsed answer (polling sends If-None-Match with its ETag). 304 Not Modified = "unchanged":
# the last parsed tag again (Kind 'unchanged'); without an earlier usable answer it is an error. So a 304 is
# "reached" only when the last parsed tag already was the wanted one (Get-TagDecision).
function ConvertFrom-LatestAnswer([int]$Status, [string]$Body, [string]$Remaining = '', [string]$Reset = '', $Last = $null) {
    $a = @{ Ok = $false; Tag = $null; Kind = 'error'; Why = ''; Remaining = $null; Reset = $null }
    $n = 0L
    if ($Remaining -and [long]::TryParse($Remaining, [ref]$n)) { $a.Remaining = $n }
    if ($Reset -and [long]::TryParse($Reset, [ref]$n)) { $a.Reset = $n }
    $j = $null
    if ($Body) { try { $j = $Body | ConvertFrom-Json -ErrorAction Stop } catch { $j = $null } }
    $msg = $(if ($j -and $j.PSObject.Properties['message']) { [string]$j.message } else { '' })
    if ($Status -eq 0) { $a.Why = 'no answer: ' + $(if ($Body) { $Body } else { 'network error' }); return $a }
    if ($Status -eq 304) {
        if ($Last -and $Last.Ok -and $Last.Tag) { $a.Ok = $true; $a.Kind = 'unchanged'; $a.Tag = $Last.Tag; return $a }
        $a.Why = 'HTTP 304 without an earlier usable answer'; return $a
    }
    if (($Status -eq 403 -or $Status -eq 429) -and ($msg -match '(?i)rate limit' -or $a.Remaining -eq 0)) {
        $a.Kind = 'ratelimit'; $a.Why = "HTTP $Status rate limit" + $(if ($msg) { ": $msg" } else { '' }); return $a
    }
    if ($Status -ne 200) { $a.Why = "HTTP $Status" + $(if ($msg) { ": $msg" } else { '' }); return $a }
    if (-not $j) { $a.Why = 'HTTP 200 but the body is not JSON'; return $a }
    $t = $(if ($j.PSObject.Properties['tag_name']) { [string]$j.tag_name } else { '' })
    if ($t -cnotmatch '^v\d+\.\d+\.\d+$') { $a.Why = "HTTP 200 without a usable tag_name ('$t')"; return $a }
    $a.Ok = $true; $a.Kind = 'ok'; $a.Tag = $t
    return $a
}

# What to do with an answer while waiting for $Want: 'reached' (start, quota permitting), 'other' (a
# different release is latest: keep waiting), 'retry' (error / rate limit: never counts as reached),
# 'low-quota' (the tag is right but fewer than $Reserve API requests are left this hour: the scenario's own
# app needs some of them for its update checks from the same address).
function Get-TagDecision($Answer, [string]$Want, [int]$Reserve = 10) {
    if (-not $Answer -or -not $Answer.Ok) { return 'retry' }
    if ($Answer.Tag -cne $Want) { return 'other' }
    if ($null -ne $Answer.Remaining -and $Answer.Remaining -lt $Reserve) { return 'low-quota' }
    return 'reached'
}

# Seconds until the next poll: $Base normally; when the quota is (nearly) used up and the reset time is
# known, until 5 s after the reset (unauthenticated: 60 requests per hour per address).
function Get-PollDelay($Answer, [long]$NowEpoch, [int]$Reserve = 10, [int]$Base = 20) {
    if ($Answer -and $null -ne $Answer.Reset -and (($Answer.Kind -eq 'ratelimit') -or ($null -ne $Answer.Remaining -and $Answer.Remaining -lt $Reserve))) {
        return [int][Math]::Max($Base, [Math]::Min(3600, $Answer.Reset - $NowEpoch + 5))
    }
    return $Base
}

# The status-file / console line telling the lead whether "latest" may be flipped now. Only 'waiting' (the
# wrapper really waits for the next phase's tag) says flip=YES; running, settling, low quota, finished: NO.
function Get-FlipLine([string]$State, [string]$Scenario = '', [string]$Want = '') {
    switch ($State) {
        'running'  { return "state=running scenario=$Scenario flip=NO (wait for state=waiting)" }
        'waiting'  { return "state=waiting want=$Want flip=YES" }
        'settling' { return "state=settling want=$Want flip=NO (it is already $Want; leave it)" }
        'lowquota' { return "state=waiting-quota want=$Want flip=NO (it is already $Want; leave it)" }
        default    { return "state=$State flip=NO" }
    }
}

# How a finished scenario child is classified: @{ Kind = 'pass' | 'refused' | 'fail'; Restore }.
# $JsonText: the .json result ('' or $null when empty/absent). 'refused' = exit 2 with an empty or absent
# .json: the scenario script stopped before its snapshot (it writes the .json only in Complete-Run), so
# nothing was touched. 'pass' needs exit 0 AND the step restore = PASS. Everything else is 'fail'.
function Get-ScenarioOutcome([int]$Exit, [string]$JsonText) {
    $restore = 'no .json'
    if ($JsonText -and $JsonText.Trim()) {
        try {
            $j = $JsonText | ConvertFrom-Json -ErrorAction Stop
            $r = @($j.steps | Where-Object { $_.name -eq 'restore' })
            $restore = $(if ($r.Count) { [string]$r[-1].status } else { 'no restore step' })
        } catch { $restore = 'unreadable .json' }
    } elseif ($Exit -eq 2) { return @{ Kind = 'refused'; Restore = 'not needed (nothing touched)' } }
    if ($Exit -eq 0 -and $restore -eq 'PASS') { return @{ Kind = 'pass'; Restore = $restore } }
    return @{ Kind = 'fail'; Restore = $restore }
}

# -KeepGoing of the wrapper: may the sequence go on after a scenario? Only after a FAILED check (exit 1) whose
# restore the scenario itself confirmed (restore step PASS in its .json). Exit 2 (aborted / prerequisites), any
# other restore state, an unreadable result, or a switch that is off: no. Pure.
function Test-KeepGoing([bool]$KeepGoing, [int]$Exit, [string]$Restore) {
    return ($KeepGoing -and $Exit -eq 1 -and $Restore -eq 'PASS')
}

# A path under $Temp shown as %TEMP%\... (the masking would turn C:\Users\<name> into <user>, which cannot be
# opened); other paths unchanged.
function Format-TempPath([string]$Path, [string]$Temp = $env:TEMP) {
    if (-not $Path -or -not $Temp) { return $Path }
    $t = $Temp.TrimEnd('\')
    if ($Path.Length -gt $t.Length -and $Path.StartsWith($t + '\', [StringComparison]::OrdinalIgnoreCase)) { return '%TEMP%' + $Path.Substring($t.Length) }
    return $Path
}
