<#
.SYNOPSIS
  Elevated REHEARSAL of the self-update with real CI builds from the test repository
  farmex441-temp/TurkishDPI-updtest (UPDATE-TEST BRANCH ONLY: updtest/v3.0, never merged).

.DESCRIPTION
  One scenario per run (-Scenario); between runs the lead flips which release is "latest" in the
  test repo. Every scenario starts from the state the snapshot recorded and ends with the full restore
  of tools\e2e_common.ps1 (Program Files copy, logon task, ini, running app) in a finally block.

    S1  one-click, 2.1.0 -> newest: AutoUpdate=0, the 2.1.0 copy offers "Yeni surum hazir", the banner is
        pressed through UI Automation; the new exe at the same path is the release exe byte for byte, runs,
        confirmed, the old exe was moved aside and is gone 60 s later, the stage folder (and its journal)
        is empty, ini settings and learned sections survived, protection is active again
    S2  automatic, 2.1.0 -> newest: AutoUpdate=1, started with --tray (as the logon task does), no click;
        2.1.0 checks 2 minutes after its first decision (UpdateLastCheck is removed so the check is due),
        downloads, verifies and stages by itself; the install follows at the NEXT START (the app is
        stopped and started again with --tray: "is staged: installed before the engine starts") or,
        with -Trigger lock, after a minute of locked screen; same checks, and silently (--tray, no window)
    S3  rollback by the OLD code: the broken build is "latest"; 2.1.0 stages it, installs it at the next
        start, the new exe never confirms; 2.1.0 ends it, puts its own exe back (byte-identical), runs and
        protects, remembers the tag (UpdateFailedTag/Count/Kind); a "too slow" strike is retried once at
        the next start, then blocked; an exit before confirming blocks at once; a plain restart installs
        nothing, a start with a due check says "failed before: not installed automatically". The no-retry
        rule is proved by these restarts; the same-run watch (-NoRetryMin) is evidence only, NOT TESTED
        below 120 s
    S4  the same, rollback by the NEW code (a 3.0-based copy, -From v2.98.0, broken v2.98.1)
    S5  3.x -> 3.x+1 (v2.98.0 -> v2.98.2) with a timed pause: staged automatically, "1 saat duraklat" from
        the tray menu, then "Simdi kur" in the window; the new process gets --start-paused-for N, logs the
        handed-over timer and stays paused (no engine)
    S6  recovery: the ini remembers the broken tag as blocked (as S3/S4 left it); a newer good release is
        latest; the copy (-From v2.1.0 default, or v2.98.0) clears the memory, stages and installs it

  What the run changes (all restored in finally): the installed app is stopped (app before engine);
  the LOGON TASK IS DELETED for the run so no test copy ever re-registers it or copies itself into
  Program Files (autostart_migrate runs only while the task exists); ini keys AutoUpdate,
  CheckUpdates, UpdateLastCheck, UpdateFailed*, WatchdogMinutes (a marker); the stage folder
  %ProgramData%\TurkishDPI\update must be empty at the start and is emptied after the scenario (an
  update left staged there would be installed by the real app at its next start). Test copies run from
  the protected run folder %ProgramData%\TurkishDPI-e2e\run-updtest-<time>.

  Network: only the app's own update check and download from the test repo (the exes are verified to
  look there and nowhere else before anything is stopped).

  Exit codes: 0 all good, 1 a check failed or the restore did not match, 2 prerequisites / aborted.

.PARAMETER Scenario   S1 .. S6 (one per run)
.PARAMETER Releases   folder with one sub-folder per tag holding SHA256SUMS.txt and TurkishDPI-<tag>-x64.zip
                      (gh release download <tag> -R farmex441-temp/TurkishDPI-updtest -D <Releases>\<tag>
                       -p "*-x64.zip" -p SHA256SUMS.txt); the script verifies and extracts them itself
.PARAMETER From       tag of the copy that runs first (default per scenario, see Get-UpdtestPlan)
.PARAMETER To         tag that is "latest" in the test repo now (default per scenario)
.PARAMETER Failed     S6: the tag the ini remembers as failed (default v2.98.1)
.PARAMETER Trigger    S2: restart (default: the next start installs) or lock (LockWorkStation; log on again)
.PARAMETER NoRetryMin S3/S4: minutes watched for a forbidden second attempt in the same run (default 3)
.PARAMETER Probe, Work, Out, DryRun, KeepWork, RestoreFrom   as in tools\e2e_update.ps1

.EXAMPLE
  .\tools\e2e_updtest.ps1 -Scenario S3 -Releases C:\updtest\rel -DryRun
  .\tools\e2e_updtest.ps1 -Scenario S3 -Releases C:\updtest\rel          # elevated
#>
param(
    [ValidateSet('S1', 'S2', 'S3', 'S4', 'S5', 'S6')][string]$Scenario = '',
    [string]$Releases = '',
    [string]$From = '',
    [string]$To = '',
    [string]$Failed = '',
    [ValidateSet('restart', 'lock')][string]$Trigger = 'restart',
    [int]$NoRetryMin = 3,
    [string]$Probe = '',
    [string]$Work = '',
    [string]$Out = '',
    [string]$RestoreFrom = '',
    [switch]$DryRun,
    [switch]$KeepWork
)
$ErrorActionPreference = 'Continue'
$Repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'e2e_common.ps1')
. (Join-Path $PSScriptRoot 'e2e_updtest_lib.ps1')
$script:KitScript = $PSCommandPath   # recovery lines name this script

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
if (-not $Work) { $Work = Join-Path $env:ProgramData 'TurkishDPI-e2e' }
# Restore hooks (Restore-State runs them; $s is the restore's state, also in -RestoreFrom):
#   PreRestart  after files / task / ini / data / stage are back and BEFORE the installed app starts:
#               SAME/DIFF of every Program Files file, the task, the ini, the data files and the stage folder
#   PostRestart the restarted installed app must PROTECT again (decision line or its engine) within 90 s
$script:Cmp = $null
$script:RestartMark = $null
$UpdtestHooks = @{
    PreRestart = {
        $c = New-Object Collections.ArrayList
        foreach ($k in @($s.Pf.Keys)) {
            foreach ($n in @($s.Pf[$k].Files.Keys)) {
                $p = Join-Path $s.Pf[$k].Dir $n
                [void]$c.Add(('{0,-5} {1}' -f $(if ((Get-FileSha $p) -eq $s.Pf[$k].Files[$n]) { 'SAME' } else { 'DIFF' }), $p))
            }
        }
        $taskNow = Get-CurrentTaskNorm
        [void]$c.Add(('{0,-5} logon task (normalised XML)' -f $(if ((-not $s.TaskPresent -and -not $taskNow) -or ($taskNow -and $taskNow -eq $s.TaskNormSha)) { 'SAME' } else { 'DIFF' })))
        $iniNow = Get-FileSha $script:IniFile
        [void]$c.Add(('{0,-5} {1}' -f $(if ((-not $s.IniExisted -and -not $iniNow) -or ($iniNow -and $iniNow -eq $s.IniSha)) { 'SAME' } else { 'DIFF' }), $script:IniFile))
        if ($s.ContainsKey('DataFiles')) {
            foreach ($rel in @($s.DataFiles.Keys)) { [void]$c.Add(('{0,-5} data folder {1}' -f $(if ((Get-FileSha (Join-Path $script:DataDir $rel)) -eq $s.DataFiles[$rel]) { 'SAME' } else { 'DIFF' }), $rel)) }
        }
        $st = @(Get-ChildItem -LiteralPath $script:StageDir -Force -ErrorAction SilentlyContinue)
        [void]$c.Add(('{0,-5} stage folder {1}' -f $(if ($st.Count -eq 0) { 'SAME' } else { 'DIFF' }), $(if ($st.Count) { 'holds ' + (($st | ForEach-Object { $_.Name }) -join ', ') } else { 'empty' })))
        $script:Cmp = $c
        $script:RestartMark = Get-LogMark
        foreach ($l in $c) { Out-Line "   $l" }
    }
    PostRestart = {
        if (@($s.Procs).Count -eq 0) { Out-Line '   no app was running before the test: nothing to check'; return }
        $sw = [Diagnostics.Stopwatch]::StartNew()
        $engOf = { @(Get-AllTdpi | Where-Object { ($_.ExecutablePath -ieq $script:PfExe -or ($script:PfExe86 -and $_.ExecutablePath -ieq $script:PfExe86)) -and [string]$_.CommandLine -match '--engine' }) }
        $ok = Wait-Until { (@(Select-LogSince $script:RestartMark 'decision: preset').Count -gt 0) -or (@(& $engOf).Count -gt 0) } 90 1000
        $r = New-Object PSObject -Property @{ Name = 'installed-protecting'; Status = $(if ($ok) { 'PASS' } else { 'FAIL' }); Evidence = (New-Object Collections.ArrayList); Failed = (-not $ok); Seconds = [Math]::Round($sw.Elapsed.TotalSeconds, 1); Error = '' }
        if ($ok) { [void]$r.Evidence.Add("ok: installed app protecting again after $($r.Seconds) s (engine processes $(@(& $engOf).Count))") }
        else { [void]$r.Evidence.Add('FAIL: installed app protecting again: no decision line and no engine of the installed copy within 90 s') }
        Out-Line "   installed app protecting again: $($r.Status) ($($r.Seconds) s)"
        [void]$script:Results.Add($r)
    }
}
if ($RestoreFrom) {
    $rc = Invoke-RestoreFromFolder $RestoreFrom $Work ([bool]$DryRun) $UpdtestHooks
    if ($rc -eq 0 -and $script:Cmp -and @($script:Cmp | Where-Object { $_ -like 'DIFF*' }).Count -gt 0) { Write-Host 'PROBLEM: the comparison before the restart shows DIFF lines'; $rc = 1 }
    $pp = @($script:Results | Where-Object { $_.Name -eq 'installed-protecting' -and $_.Status -ne 'PASS' })
    if ($rc -eq 0 -and $pp.Count -gt 0) { Write-Host 'PROBLEM: the installed app is not protecting again'; $rc = 1 }
    exit $rc
}
if (-not $Scenario) { Write-Host 'ERROR: -Scenario S1..S6 is required (one scenario per run)'; exit 2 }
try { if ($Out) { $Out = Resolve-OutFile $Out } } catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 }
$plan = Get-UpdtestPlan $Scenario
if ($From) { $plan.From = $From }
if ($To) { $plan.To = $To }
if ($Failed) { $plan.Failed = $Failed }
$run = Join-Path $Work "run-updtest-$Scenario-$stamp"
$TextFiles = @('BENIOKU.txt', 'LICENSE', 'NOTICE', 'THIRD_PARTY_LICENSES.txt', 'WinDivert-LICENSE.txt')

# ---------- inputs: release folders, sums, what the exes are (also in -DryRun) ----------
# Extracts every needed release into $Into\<tag> and checks it; returns @{ Problems; Pkg = @{ tag = dir } }
function Test-Inputs([string]$Into) {
    $res = @{ Problems = @(); Pkg = @{}; Lines = @() }
    if (-not $Releases -or -not (Test-Path -LiteralPath $Releases -PathType Container)) { $res.Problems += '-Releases <folder> is required (one sub-folder per tag)'; return $res }
    $vFrom = ConvertFrom-Tag $plan.From; $vTo = ConvertFrom-Tag $plan.To
    if (-not $vFrom) { $res.Problems += "-From '$($plan.From)' is not vX.Y.Z" }
    if (-not $vTo) { $res.Problems += "-To '$($plan.To)' is not vX.Y.Z" }
    if ($vFrom -and $vTo -and $vTo -le $vFrom) { $res.Problems += "-To $($plan.To) must be newer than -From $($plan.From)" }
    if ($Scenario -eq 'S6') {
        $vF = ConvertFrom-Tag $plan.Failed
        if (-not $vF) { $res.Problems += "-Failed '$($plan.Failed)' is not vX.Y.Z" }
        elseif ($vTo -and $vTo -le $vF) { $res.Problems += "S6: -To $($plan.To) must be newer than the failed $($plan.Failed) (that is what clears the memory)" }
    }
    if ($Scenario -eq 'S4' -or $Scenario -eq 'S5') { if ($vFrom -and $vFrom -lt [version]'2.98.0') { $res.Problems += "$Scenario needs a 3.0-based -From (v2.98.0 or later), not $($plan.From)" } }
    if (@($res.Problems).Count -gt 0) { return $res }
    foreach ($tag in @($plan.From, $plan.To)) {
        # copied first (into the protected run folder in a real run), then checked and extracted from the copy:
        # a file swapped in the user-writable -Releases folder after the check is never used
        $dl = Join-Path $Into 'dl'
        $src = Join-Path $Releases $tag
        if (-not (Test-Path -LiteralPath $src -PathType Container)) {
            $res.Problems += "$tag`: folder $src missing (gh release download $tag -R $($script:UpdtestRepo) -D $src -p ""*-x64.zip"" -p SHA256SUMS.txt)"
            continue
        }
        $dst = Join-Path $dl $tag
        [void][IO.Directory]::CreateDirectory($dst)
        foreach ($n in 'SHA256SUMS.txt', "TurkishDPI-$tag-x64.zip") {
            $f = Join-Path $src $n
            if (Test-Path -LiteralPath $f -PathType Leaf) { Copy-Item -LiteralPath $f -Destination $dst -Force }
        }
        $t = Test-ReleaseDir $dl $tag
        if (-not $t.Ok) { $res.Problems += $t.Problems; continue }
        $res.Lines += "$tag`: zip matches SHA256SUMS.txt"
        try { $pkg = Expand-ReleaseZip $t.Zip (Join-Path $Into $tag) } catch { $res.Problems += "$tag`: $($_.Exception.Message)"; continue }
        $exe = Join-Path $pkg 'TurkishDPI.exe'
        foreach ($f in 'WinDivert.dll', 'WinDivert64.sys') { if (-not (Test-Path -LiteralPath (Join-Path $pkg $f))) { $res.Problems += "$tag`: $f missing in the zip" } }
        $ver = Get-FileVer $exe
        if ("v$ver" -ne $tag) { $res.Problems += "$tag`: the exe's file version is '$ver'" }
        $facts = Get-ExeRepoFacts $exe
        if ($facts.Updtest -lt 1) { $res.Problems += "$tag`: the exe does not name the test repo $($script:UpdtestRepo): it would update from somewhere else" }
        if ($facts.Real -gt 0) { $res.Problems += "$tag`: the exe names the REAL repo $($script:RealRepo) $($facts.Real) time(s): refused" }
        $wantBroken = ($tag -eq $plan.To -and $plan.Broken)
        if ($facts.Broken -ne $wantBroken) { $res.Problems += "$tag`: broken-build marker is $($facts.Broken), this scenario expects $wantBroken" }
        $res.Lines += ("{0}: version {1}, test repo named {2}x, real repo 0x, broken={3}, exe sha256 {4}" -f $tag, $ver, $facts.Updtest, $facts.Broken, (Get-FileSha $exe))
        $res.Pkg[$tag] = $pkg
    }
    return $res
}

$probeSrc = Find-Probe $Probe $Repo
if ($DryRun) {
    Write-Host "== e2e_updtest dry run, scenario $Scenario ($($plan.What)) - nothing is stopped, started or downloaded"
    Assert-Elevated $true
    Write-Host "from: $($plan.From)   latest in the test repo must be: $($plan.To)$(if ($plan.Failed) { "   remembered as failed: $($plan.Failed)" })"
    $tmp = Join-Path $env:TEMP ('updtest-dry-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
    try {
        $in = Test-Inputs $tmp
        $in.Lines | ForEach-Object { Write-Host "   $_" }
        Write-Host "probe: $(if ($probeSrc) { $probeSrc } else { '(missing: build\uia_probe.exe or -Probe)' })"
        Write-Host "work: $Work (protected run folder $run)"
        Write-DryState
        if (Test-Admin) {
            $st = @(Get-ChildItem -LiteralPath $StageDir -Force -ErrorAction SilentlyContinue)
            Write-Host "stage folder $StageDir`: $(if ($st.Count) { 'NOT empty: ' + (($st | ForEach-Object { $_.Name }) -join ', ') } else { 'empty' })"
        } else { Write-Host "stage folder: (not readable without elevation)  [incomplete: not elevated]" }
        Write-Host 'planned steps:'
        foreach ($l in (Get-ScenarioSteps $Scenario)) { Write-Host "   $l" }
        Write-Host "time budget: $($plan.Budget) minutes; then: restore (Program Files copy, logon task, ini, stage folder emptied, running app)"
        $p = @($in.Problems)
        if (-not $probeSrc) { $p += 'a prebuilt uia_probe.exe is required (build\uia_probe.exe or -Probe)' }
        if ($p.Count -gt 0) { Write-Host 'PREREQUISITE PROBLEMS:'; $p | ForEach-Object { Write-Host "   $_" }; exit 2 }
        Write-Host 'prerequisites: OK'
        exit 0
    } finally { if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue } }
}

# ======================================================================
# the real run (elevated)
# ======================================================================
Assert-Elevated $false
if (-not $probeSrc) { Write-Host 'ERROR: a prebuilt uia_probe.exe is required (build\uia_probe.exe or -Probe)'; exit 2 }
if (-not (Test-Path -LiteralPath $DataDir)) { Write-Host "ERROR: $DataDir does not exist: start the installed app once"; exit 2 }
if (@(Get-ChildItem -LiteralPath $StageDir -Force -ErrorAction SilentlyContinue).Count -gt 0) {
    Write-Host "ERROR: the stage folder $StageDir is not empty: an update of the installed app is staged there. Nothing was changed; let the installed app install it (or look at it) first."
    exit 2
}
if (-not $Out) { try { $Out = New-ResultFile "e2e-updtest-$Scenario-$stamp" } catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 } }
$Json = [IO.Path]::ChangeExtension($Out, '.json')
Assert-NoForeignProcs
$whyWork = Test-WorkLocation $Work
if ($whyWork) { Write-Host "ERROR: -Work: $whyWork"; exit 2 }
$rf = Get-RunFolders $Work
$open = @($rf.Runs | Where-Object { -not $_.Restored })
if ($open.Count -gt 0) { Write-Host "ERROR: an earlier run was not restored: $(Format-RunFolder $open[0]) - run -RestoreFrom `"$($open[0].Dir)`" first"; exit 2 }
try {
    Get-ProtectedDir $Work
    $Work = Get-LongPath $Work
    $run = Join-Path $Work "run-updtest-$Scenario-$stamp"
    New-ProtectedDir $run
    $script:RunRoot = $run
    $script:ProbeExe = Copy-Probe $probeSrc $run
    $in = Test-Inputs (Join-Path $run 'pkg')
    if (@($in.Problems).Count -gt 0) { throw ('inputs: ' + (@($in.Problems) -join '; ')) }
    $before = Save-State $run
    # opt-in restore parts of e2e_common.ps1: stage folder emptied + verified, data files put back, the
    # installed app started only when stage, ini, data files and Program Files are verified (also -RestoreFrom)
    $before.UpdateRehearsal = $true
    $before.DataFiles = @{}
    $before.PreRestart = $UpdtestHooks.PreRestart
    $before.PostRestart = $UpdtestHooks.PostRestart
    if ($before.Errors.Count -eq 0 -and -not (Save-Manifest $before)) { $before.Errors += 'manifest.json could not be written and read back' }
} catch {
    Write-Host "ERROR: $($_.Exception.Message)"
    if (Test-Path -LiteralPath $run) { Remove-RunFolder $run $Work }
    exit 2
}
if ($before.Errors.Count -gt 0) {
    $before.Errors | ForEach-Object { Write-Host "ERROR: snapshot incomplete: $_" }
    Write-Host 'nothing was stopped or changed'
    Remove-RunFolder $run $Work
    exit 2
}
$script:OutFile = $Out
# the recovery line FIRST (console, result file, summary.txt): a run that dies without its finally block
# (window closed, PC restarted) is restored only by this command
$recover = @("RECOVERY: if this window closes or the PC restarts before the run ends, do NOT start TurkishDPI; open an elevated PowerShell and run:",
             "   powershell -ExecutionPolicy Bypass -File `"$(Join-Path $PSScriptRoot 'e2e_updtest.ps1')`" -RestoreFrom `"$run`"")
$recover | ForEach-Object { Write-Host $_ -ForegroundColor Yellow }
Set-Content -LiteralPath $Out -Value (@($recover) + @("== TurkishDPI e2e update rehearsal $Scenario ($($plan.What)) $(Get-Date -Format s)")) -Encoding UTF8
Out-Line "protected run folder: $run"
$in.Lines | ForEach-Object { Out-Line "   $_" }
Show-State $before 'state before the test'
$outDir = Join-Path $Work "out-updtest-$Scenario-$stamp"
$script:Deadline = (Get-Date).AddMinutes($plan.Budget)
$script:RunMark = Get-LogMark
$MarkerWatchdog = '23'
$FromPkg = $in.Pkg[$plan.From]
$ToPkg = $in.Pkg[$plan.To]
$ToVer = $plan.To.Substring(1)
$FromVer = $plan.From.Substring(1)
$script:AppExe = $null

# ---------- small helpers of this script ----------
if (-not ('E2EUPD.W' -as [type])) {
    Add-Type -Namespace E2EUPD -Name W -MemberDefinition @'
public delegate bool EnumProc(IntPtr h, IntPtr l);
[DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc f, IntPtr l);
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, System.Text.StringBuilder s, int n);
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
public static IntPtr Find(string cls, uint pid) {
    IntPtr found = IntPtr.Zero;
    EnumWindows(delegate(IntPtr h, IntPtr l) {
        System.Text.StringBuilder sb = new System.Text.StringBuilder(256);
        GetClassNameW(h, sb, 256);
        if (sb.ToString() != cls) return true;
        uint p; GetWindowThreadProcessId(h, out p);
        if (pid != 0 && p != pid) return true;
        found = h; return false;
    }, IntPtr.Zero);
    return found;
}
'@
}
# the scenario's time budget: every wait is cut to what is left; nothing is left -> the scenario stops
function Get-Left { return ($script:Deadline - (Get-Date)).TotalSeconds }
function Wait-LogB($Mark, [string]$Pattern, [double]$Sec) {
    $left = Get-Left
    if ($left -le 0) { throw "time budget of $($plan.Budget) minutes used up (waiting for: $Pattern)" }
    return (Wait-Log $Mark $Pattern ([Math]::Min($Sec, $left)))
}
function Remove-IniKey([string]$Key) { [void][E2E.U]::WritePrivateProfileStringW('TurkishDPI', $Key, [NullString]::Value, $script:IniFile) }
function Get-IniText { try { return [IO.File]::ReadAllText($script:IniFile) } catch { return '' } }
function Set-ScenarioIni {
    Set-IniValue 'AutoUpdate' ([string]$plan.Auto)
    Set-IniValue 'CheckUpdates' '1'
    Remove-IniKey 'UpdateLastCheck'                  # last = 0: the first check is due 2 minutes after the first decision
    foreach ($k in 'UpdateFailedTag', 'UpdateFailedCount', 'UpdateFailedKind') { Remove-IniKey $k }
    Set-IniValue 'WatchdogMinutes' $MarkerWatchdog   # a setting that must survive the update
    # the 3.0 first-run offer "Windows ile baslasin mi?" must never appear in a test copy: a "yes" would
    # register the logon task and copy the TEST build into Program Files (2.1.0 ignores the key)
    Set-IniValue 'AutostartOffered' '1'
    if ($Scenario -eq 'S6') {
        Set-IniValue 'UpdateFailedTag' $plan.Failed; Set-IniValue 'UpdateFailedCount' '2'; Set-IniValue 'UpdateFailedKind' 'start'
    }
    Ev ("ini: AutoUpdate={0} CheckUpdates={1} UpdateLastCheck='{2}' UpdateFailedTag='{3}' WatchdogMinutes={4}" -f (Get-IniInt 'AutoUpdate'), (Get-IniInt 'CheckUpdates'),
        (Get-IniString 'UpdateLastCheck'), (Get-IniString 'UpdateFailedTag'), (Get-IniInt 'WatchdogMinutes'))
}
# starts the copy ($A: arguments) without waiting; @{ Proc; Mark }
function Start-Copy([string[]]$A) {
    $m = Get-LogMark
    $sp = @{ FilePath = $script:AppExe; PassThru = $true; WorkingDirectory = (Split-Path $script:AppExe) }
    if ($A -and $A.Count -gt 0) { $sp.ArgumentList = $A }
    $p = Start-Process @sp
    $script:ExpectPid = $p.Id
    return @{ Proc = $p; Mark = $m }
}
# "the next start": the running copy is stopped (app before engine) and started again with --tray
function Restart-Copy {
    Chk (Stop-AllApp) 'the running copy is stopped (app before engine)'
    return (Start-Copy @('--tray'))
}
# The automatic install of the staged release: normally at the next start (restart, "is staged: installed
# before the engine starts"). If the running copy already began on its own (the screen was locked for a
# minute: "nobody at the screen for a minute, installing"), that install is the one checked - never
# interrupted by a restart. Returns @{ Proc; Mark } of the process that installs.
function Invoke-NextStartInstall($r) {
    Start-Sleep -Seconds 3
    if (@(Select-LogSince $r.Mark 'update: .*, installing$').Count -gt 0) {
        Ev 'NOTE: the running copy started the install by itself (locked screen / idle desktop): checked as it is, no restart'
        return $r
    }
    $r2 = Restart-Copy
    Chk (Wait-LogB $r2.Mark "update: $([regex]::Escape($plan.To)) is staged: installed before the engine starts" 60) 'the next start installs it before its engine'
    $l = [string[]]@(Get-LogSince $r2.Mark)
    $iInst = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match 'is staged: installed before the engine starts' })
    $iEng = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match 'decision: preset' })
    Chk ($iInst -ge 0 -and ($iEng -lt 0 -or $iEng -gt $iInst)) 'before any protection decision of the old version'
    return $r2
}
function Test-MenuOpen { return ([E2EUPD.W]::Find('#32768', [uint32]$script:ExpectPid) -ne [IntPtr]::Zero) }
# right click on OUR verified tray icon, then the menu item starting with $Label (probe "menu key")
function Use-TrayItem([string]$Label) {
    $p = [string]$script:ExpectPid
    $rc = Invoke-Probe --tsv --class $WinClass --pid $p trayclick right
    Ev "trayclick right: rc $rc $($script:ProbeOut -join ' | ')"
    $ok = $false
    if ($rc -eq 0 -and (Wait-Until { Test-MenuOpen } 4 100)) {
        Start-Sleep -Milliseconds 300
        $rc = Invoke-Probe --tsv --pid $p menu key $Label
        Ev "menu key '$Label': rc $rc $($script:ProbeOut -join ' | ')"
        $ok = ($rc -eq 0) -and (Wait-Until { -not (Test-MenuOpen) } 2 100)
        if (Test-MenuOpen) { [void](Invoke-Probe --tsv --pid $p menu close) }
    } elseif ($rc -eq 0) { Ev 'the tray menu did not open within 4 s' }
    [void](Invoke-Probe --tsv trayflyout close)
    return $ok
}
function Get-EngineOfPid([int]$AppPid) { return @(Select-EngineOf (Get-AllTdpi) $AppPid) }
function Get-OldFiles([string]$Dir) { return @(Get-ChildItem -LiteralPath $Dir -Force -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '\.\d+\.old$|\.upd-new$' }) }
# a preparation check that must hold: recorded like Chk, and the first failure throws (stops the step)
function Need($Cond, [string]$What) {
    Chk $Cond $What
    if (-not $Cond) { throw "preparation stopped: $What" }
}
function Write-AppLog($Mark, [string]$Title) {
    Get-LogSince $Mark | Where-Object { $_ -match 'update|starting$|decision|paused|pause|TEST ONLY|exit|autostart' } | Select-Object -First 200 | ForEach-Object { Ev "log: $_" }
}

# The hand-over to a GOOD release, after "update: installing" was logged since $r.Mark by $old.
# $Quiet: automatic (new process with --tray, no window); $Paused: the new process must stay paused.
function Test-Success($r, $old, [bool]$Quiet, [bool]$Paused, $NetBefore) {
    $exePath = $script:AppExe
    $dir = Split-Path $exePath
    $relExe = Join-Path $ToPkg 'TurkishDPI.exe'
    $newHash = Get-FileSha $relExe
    Chk (Wait-LogB $r.Mark 'update: installing ' 120) 'log "update: installing ..."'
    Chk (Wait-LogB $r.Mark 'update: .* started \(pid \d+\), waiting for its confirmation' 60) 'log "... started (pid N), waiting for its confirmation"'
    $script:newProc = $null
    $script:sawOld = $false
    $okSwap = Wait-Until {
        if (@(Get-OldFiles $dir).Count -gt 0) { $script:sawOld = $true }
        $script:newProc = @(Get-OurApps | Where-Object { $_.ProcessId -ne $old.Id -and $_.ExecutablePath -ieq $exePath })[0]
        ($old.HasExited -and $script:newProc)
    } ([Math]::Min(120, [Math]::Max(1, (Get-Left)))) 500
    $new = $script:newProc
    Chk $okSwap 'the old process exited and a new one runs from the same path'
    Chk (Wait-LogB $r.Mark "update: v$([regex]::Escape($ToVer)) confirmed its start" 40) "log ""update: v$ToVer confirmed its start"" (old process)"
    Chk (Wait-LogB $r.Mark 'update: start confirmed to the previous version' 40) 'log "update: start confirmed to the previous version" (new process)'
    Chk (Wait-LogB $r.Mark "update: started by version $([regex]::Escape($FromVer)) \(confirming\)" 40) "log ""update: started by version $FromVer (confirming)"""
    # the product's rule: the running exe is renamed to <name>.<n>.old before the new one starts; the new
    # version removes it 20 s after its start (checked below: gone within 60 s)
    $oldNow = @(Get-OldFiles $dir | Where-Object { $_.Name -match '^TurkishDPI\.exe\.\d+\.old$' })
    Chk ($script:sawOld -or $oldNow.Count -gt 0) "the old exe was moved aside to TurkishDPI.exe.<n>.old (seen while swapping: $($script:sawOld); now: $(($oldNow | ForEach-Object { $_.Name }) -join ', '))"
    if ($new) {
        $script:ExpectPid = [int]$new.ProcessId
        $cmd = [string]$new.CommandLine
        Ev ('new process arguments: ' + ($cmd -replace '^\s*"[^"]*"\s*', ''))
        if ($Quiet) {
            Chk ($cmd -match '--tray') 'automatic: the new process runs with --tray'
            Start-Sleep -Seconds 3
            Chk (-not (Test-WindowVisible)) 'automatic: no window appeared'
        } else {
            Chk ($cmd -notmatch '--tray') 'after a click in the open window: the new process is started without --tray'
            Chk (Wait-Until { Test-WindowVisible } 20 250) 'after a click in the open window: the new window is shown'
        }
        if ($Paused) { Chk ($cmd -match '--start-paused-for \d+') 'the new process got --start-paused-for N' }
    }
    Chk ((Get-FileSha $exePath) -eq $newHash) "the exe at the same path is byte-identical to the release exe of $($plan.To)"
    Chk ((Get-FileVer $exePath) -eq $ToVer) "exe file version is $ToVer"
    $startPat = "TurkishDPI $([regex]::Escape($ToVer)) starting"
    Chk (Wait-LogB $r.Mark $startPat 30) "the new version logs ""TurkishDPI $ToVer starting"""
    if ($Paused) {
        Chk (Wait-LogB $r.Mark 'start: timed pause handed over, \d+ minute\(s\) left' 30) 'new process: "start: timed pause handed over, N minute(s) left"'
        Chk (Wait-LogB $r.Mark 'start: paused \(as before the update\)' 30) 'new process: "start: paused (as before the update)"'
        Start-Sleep -Seconds 15
        Chk ($new -and @(Get-EngineOfPid ([int]$new.ProcessId)).Count -eq 0) 'no engine 15 s after the start (it stays paused)'
    } else {
        $dec = Wait-Until {
            $l = [string[]]@(Get-LogSince $r.Mark)
            $i = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match $startPat })
            ($i -ge 0) -and (@($l[($i + 1)..($l.Length - 1)] | Where-Object { $_ -match 'decision: preset \d+' }).Count -gt 0)
        } ([Math]::Min(120, [Math]::Max(1, (Get-Left)))) 500
        Chk $dec 'a decision line after the new version''s "starting" line (protection active again)'
        Chk ($new -and (Wait-Until { @(Get-EngineOfPid ([int]$new.ProcessId)).Count -ge 1 } 30 500)) 'the new process has an engine child'
    }
    foreach ($t in $TextFiles + @('WinDivert.dll', 'WinDivert64.sys')) {
        $rt = Join-Path $ToPkg $t
        if (Test-Path -LiteralPath $rt) { Chk ((Get-FileSha (Join-Path $dir $t)) -eq (Get-FileSha $rt)) "$t is the package's" }
    }
    Ev ('files right after: ' + ((Get-ChildItem -LiteralPath $dir -Force | ForEach-Object { $_.Name }) -join ', '))
    Chk (Wait-Until { @(Get-OldFiles $dir).Count -eq 0 } 60 1000) 'no "<name>.<n>.old" / ".upd-new" left 60 s later (removed by the new version, 20 s after its start)'
    Chk (Wait-Until { -not (Test-Path -LiteralPath (Join-Path $StageDir 'journal.txt')) -and -not (Test-Path -LiteralPath (Join-Path $StageDir 'staged.txt')) } 30 500) 'the transaction is closed: no journal.txt and no staged.txt in the stage folder'
    Chk ((Get-IniString 'UpdateFailedTag') -eq '') 'no failed tag remembered'
    Chk ((Get-IniInt 'WatchdogMinutes' -1) -eq [int]$MarkerWatchdog) "the ini setting WatchdogMinutes=$MarkerWatchdog survived"
    $netAfter = @(Get-NetSections (Get-IniText))
    $lost = @($NetBefore | Where-Object { $netAfter -notcontains $_ })
    Chk ($lost.Count -eq 0) "the learned [net_*] sections survived ($(@($NetBefore).Count) before, $($netAfter.Count) after)"
    Chk ((Get-FileSha $PfExe) -eq $before.Pf['pf'].Files['TurkishDPI.exe']) 'the Program Files exe was not touched'
    Chk (-not (Get-LogonTask)) 'no logon task was re-created by the test copies'
}

# The exe at the app's path against a recorded hash, with the reason when it fails: "could not be read (error)"
# is told apart from "different hash (got/expected, first 16 hex)". Reads with FileShare ReadWrite+Delete: after an
# update rollback the running old process holds that file with DELETE access (its lock), which a FileShare.Read
# open (Get-FileHash) cannot coexist with. -Immediate: an unreadable file is NOT TESTED (a later check, with no
# process running, covers it) instead of FAIL.
function Test-ExeHash([string]$Expected, [string]$What, [switch]$Immediate) {
    $x = Get-FileShaEx $script:AppExe
    $c = Compare-ShaResult $x.Sha $Expected $x.Error
    if ($c.Unreadable -and $Immediate) { NotTested $What "$($c.Text); checked again once no process runs" ; return }
    Chk $c.Ok "$What ($($c.Text))"
}

# A rollback by the running copy after "update: installing" of the broken release since $r.Mark.
# Returns the strike count found in the ini.
function Test-Rollback($r, $proc, [string]$OrigHash) {
    $tagRe = [regex]::Escape($plan.To)
    Chk (Wait-LogB $r.Mark 'update: installing ' 120) 'log "update: installing ..."'
    Chk (Wait-LogB $r.Mark 'update: .* started \(pid \d+\), waiting for its confirmation' 60) 'log "... started (pid N), waiting for its confirmation"'
    Chk (Wait-LogB $r.Mark 'TEST ONLY: broken update-test build' 30) 'the broken build ran and logged that it will not confirm'
    Chk (Wait-LogB $r.Mark "update: $tagRe (did not confirm in time|exited before confirming): ending it and rolling back" 150) 'log "... did not confirm in time / exited before confirming: ending it and rolling back" (90 s bound)'
    Chk (Wait-LogB $r.Mark "update: rolled back to $([regex]::Escape($FromVer))" 30) "log ""update: rolled back to $FromVer"""
    $early = @(Select-LogSince $r.Mark 'exited before confirming').Count -gt 0
    Start-Sleep -Seconds 3
    Chk (-not $proc.HasExited) 'the old process is still running'
    Test-ExeHash $OrigHash "the exe is the $FromVer exe again (same SHA-256)" -Immediate
    Chk (@(Get-OurApps).Count -eq 1) 'exactly one app instance (the broken one was ended; the instance lock never disappeared)'
    Chk ((Get-IniString 'UpdateFailedTag') -eq $plan.To) "UpdateFailedTag=$($plan.To)"
    Chk ((Get-IniString 'UpdateFailedKind') -eq 'start') 'UpdateFailedKind=start'
    $n = Get-IniInt 'UpdateFailedCount' -1
    Chk ($n -ge 1) "UpdateFailedCount=$n ($(if ($early) { 'exited at once: 2 expected' } else { 'too slow: one strike more' }))"
    if ($early) { Chk ($n -eq 2) 'an early exit blocks the tag at once (UpdateFailedCount=2)' }
    $dec = Wait-Until {
        $l = [string[]]@(Get-LogSince $r.Mark)
        $i = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match 'update: rolled back to ' })
        ($i -ge 0) -and (@($l[($i + 1)..($l.Length - 1)] | Where-Object { $_ -match 'decision: preset \d+' }).Count -gt 0)
    } ([Math]::Min(150, [Math]::Max(1, (Get-Left)))) 500
    Chk $dec 'protection active again after the rollback (a decision line after "rolled back")'
    Chk (Wait-Until { @(Get-EngineOfPid $proc.Id).Count -ge 1 } 30 500) 'the old process has an engine child again'
    return $n
}

# ---------- the scenarios ----------
function Invoke-S1 {
    $netBefore = @(Get-NetSections (Get-IniText))
    $r = Start-AppAndWait $script:AppExe @() 20 120
    Chk ($r.Window -and -not $r.Exited) "the $FromVer copy runs with its window"
    Chk $r.Decision 'first decision (protection active before the update)'
    Chk (Wait-LogB $r.Mark 'update: v[\d.]+ available' 360) 'log "update: vX available" (first check 2 min after the first decision)'
    Ev ((Select-LogSince $r.Mark 'update: v[\d.]+ available') -join ' | ')
    Chk (@(Select-LogSince $r.Mark "update: $([regex]::Escape($plan.To)) available").Count -gt 0) "the offered release is $($plan.To) (is it latest in the test repo?)"
    Start-Sleep -Seconds 2
    $clicked = $false
    for ($i = 0; $i -lt 20 -and -not $clicked; $i++) {
        [void](Ensure-WindowReady 'the banner press')
        [void](Press (Tr 'Durum'))
        if ((Press 'Yeni s') -eq 0) { $clicked = $true } else { Start-Sleep -Seconds 2 }
    }
    Chk $clicked 'update banner pressed ("Yeni surum hazir: <tag>. Guncelle")'
    if (-not $clicked) { Ev ('window: ' + (Get-UiDump)); return }
    Chk (Wait-LogB $r.Mark 'update: download requested' 15) 'log "update: download requested"'
    Chk (Wait-LogB $r.Mark 'update: v[\d.]+ downloaded, verified and staged' 300) 'log "... downloaded, verified and staged"'
    Test-Success $r $r.Proc $false $false $netBefore
}

function Invoke-S2 {
    $netBefore = @(Get-NetSections (Get-IniText))
    $r = Start-AppAndWait $script:AppExe @('--tray') 20 120
    Chk (-not $r.Exited) "the $FromVer copy runs (--tray, as the logon task starts it)"
    Chk $r.Decision 'first decision'
    Start-Sleep -Seconds 2
    Chk (-not (Test-WindowVisible)) 'no window'
    Chk (Wait-LogB $r.Mark "update: $([regex]::Escape($plan.To)) downloaded, verified and staged" 420) "staged by itself (no click): ""$($plan.To) downloaded, verified and staged"""
    Chk (@(Select-LogSince $r.Mark 'update: .*installing').Count -eq 0) 'not installed while the user may be at the screen'
    if ($Trigger -eq 'lock') {
        Ev "SHQueryUserNotificationState = $(Get-QunsState)"
        Write-Host '   locking the workstation now: log on again once the install has happened (about 1-2 minutes)'
        & (Join-Path $env:SystemRoot 'System32\rundll32.exe') user32.dll,LockWorkStation
        Chk (Wait-LogB $r.Mark 'update: nobody at the screen for a minute, installing' 300) 'installed after a minute of locked screen'
        Test-Success $r $r.Proc $true $false $netBefore
        return
    }
    $r2 = Invoke-NextStartInstall $r
    Test-Success $r2 $r2.Proc $true $false $netBefore
}

# The no-retry rule is proven through the mechanism that would retry: RESTARTS (a staged or re-downloaded
# build is installed at a start). Product rule (updplan_strike): a too-slow start = 1 strike, retried once at
# the NEXT start; a second strike or an exit before confirming = blocked (UpdateFailedCount=2) until a newer
# release. After the block, neither a plain restart nor a restart with the check due may download, stage
# or install the tag again.
$MinSameRunWatchS = 120
function Invoke-Rollback {
    $origHash = Get-FileSha $script:AppExe
    $tagRe = [regex]::Escape($plan.To)
    $r = Start-AppAndWait $script:AppExe @('--tray') 20 120
    Chk (-not $r.Exited -and $r.Decision) "the $FromVer copy runs, protection decided"
    Chk (Wait-LogB $r.Mark "update: $tagRe downloaded, verified and staged" 420) "the broken $($plan.To) is staged by itself"
    # attempt 1: at the next start
    $r2 = Invoke-NextStartInstall $r
    $n = Test-Rollback $r2 $r2.Proc $origHash
    $early = @(Select-LogSince $r2.Mark 'exited before confirming').Count -gt 0
    Write-AppLog $r2.Mark 'attempt 1'
    # same run: no second attempt. In this run the update thread re-evaluates the moment only at its next
    # wake-up (up to an hour away after a start-time rollback), so this watch is evidence, not the proof -
    # the restarts below are. Below the minimum it is NOT TESTED, never PASS.
    $watch = [int][Math]::Min($NoRetryMin * 60, [Math]::Max(0, (Get-Left) - 600))
    if ($watch -lt $MinSameRunWatchS) {
        NotTested 'no second attempt in the same run' "only $watch s of the time budget left for the watch (minimum $MinSameRunWatchS s)"
    } else {
        Ev "watching $watch s for a second attempt in the same run"
        Start-Sleep -Seconds $watch
        Chk (@(Select-LogSince $r2.Mark 'update: installing ').Count -eq 1) "no second attempt in the same run ($watch s watched)"
    }
    # only the moment lines AFTER the rollback: a lock-triggered install logs "moment: install" before it
    $l2 = [string[]]@(Get-LogSince $r2.Mark)
    $iRb = [array]::FindLastIndex($l2, [Predicate[string]]{ param($x) $x -match 'update: rolled back to ' })
    $mom = @($(if ($iRb -ge 0 -and $iRb -lt $l2.Length - 1) { $l2[($iRb + 1)..($l2.Length - 1)] } else { @() }) | Where-Object { $_ -match 'update: moment: ' })
    if ($mom.Count -gt 0) {
        Ev ('moment lines: ' + ($mom -join ' | '))
        if (-not $early -and $n -eq 1) { Chk ($mom[-1] -match 'waiting: the next start \(gave up in this run\)') 'the last logged moment after strike 1 is "waiting: the next start (gave up in this run)"' }
        Chk (@($mom | Where-Object { $_ -match 'update: moment: install' }).Count -eq 0) 'no "moment: install" after the rollback'
    } else { NotTested 'the logged "update: moment:" state after the rollback' 'no moment line after "rolled back to" in this run (the update thread had not woken up yet)' }
    if ($n -eq 1) {
        Chk (@(Select-LogSince $r2.Mark "update: $tagRe was too slow to confirm \(strike 1 of 2\): tried again at the next start").Count -gt 0) 'log "... was too slow to confirm (strike 1 of 2): tried again at the next start"'
        Chk (Test-Path -LiteralPath (Join-Path $StageDir 'staged.txt')) 'after strike 1 the release stays staged for the next start'
        # restart 1: the next start tries it once more -> strike 2 -> blocked
        $r3 = Restart-Copy
        Chk (Wait-LogB $r3.Mark "update: $tagRe is staged: installed before the engine starts" 60) 'restart 1: the next start tries the slow release once more'
        $n = Test-Rollback $r3 $r3.Proc $origHash
        Chk ($n -eq 2) 'second strike: UpdateFailedCount=2'
        Chk (Wait-LogB $r3.Mark "update: $tagRe is not installed automatically again \(strike 2\)" 10) 'log "... is not installed automatically again (strike 2)"'
        Write-AppLog $r3.Mark 'attempt 2'
    } else {
        Chk ($early -and $n -eq 2) 'an exit before confirming blocks at once (UpdateFailedCount=2)'
    }
    Chk (Wait-Until { -not (Test-Path -LiteralPath (Join-Path $StageDir 'staged.txt')) } 20 500) 'the blocked release is no longer staged'
    # restart 2: a plain next start (check NOT due) - nothing staged, nothing installed
    $r4 = Restart-Copy
    Chk (Wait-LogB $r4.Mark 'decision: preset' 150) 'restart 2: protection decided'
    Start-Sleep -Seconds 30
    Chk (@(Select-LogSince $r4.Mark 'update: (installing |.* is staged: installed|downloading )').Count -eq 0) 'restart 2: no install at start, nothing downloaded'
    # restart 3: the check is due - the blocked tag is recognised and not fetched again
    Chk (Stop-AllApp) 'stopped'
    # no process holds the exe now: the unlocked check of the rollback (before restart 3 could change anything)
    Test-ExeHash $origHash "no app running: the exe is the $FromVer exe (same SHA-256)"
    Remove-IniKey 'UpdateLastCheck'
    $r5 = Start-Copy @('--tray')
    Chk (Wait-LogB $r5.Mark "update: $tagRe failed before: not installed automatically" 420) 'restart 3 (check due): "<tag> failed before: not installed automatically"'
    Chk (@(Select-LogSince $r5.Mark 'update: (downloading |installing |.* downloaded, verified and staged|.* is staged: installed)').Count -eq 0) 'restart 3: nothing downloaded, staged or installed'
    # final state
    Chk ((Get-IniString 'UpdateFailedTag') -eq $plan.To -and (Get-IniInt 'UpdateFailedCount' -1) -eq 2 -and (Get-IniString 'UpdateFailedKind') -eq 'start') "final ini: UpdateFailedTag=$($plan.To) UpdateFailedCount=2 UpdateFailedKind=start"
    Chk (@(Get-ChildItem -LiteralPath $StageDir -Force -ErrorAction SilentlyContinue | Where-Object { $_.Name -eq 'staged.txt' }).Count -eq 0) 'final: nothing staged'
    Test-ExeHash $origHash "final: still the $FromVer exe"
    $att = @(Select-LogSince $script:RunMark 'update: installing ').Count
    Chk ($att -eq $(if ($early) { 1 } else { 2 })) "install attempts over the whole scenario: $att (rule: $(if ($early) { '1 for an exit before confirming' } else { '2 for a too-slow start' }))"
    Write-AppLog $r5.Mark 'blocked'
}

function Invoke-S5 {
    $netBefore = @(Get-NetSections (Get-IniText))
    $r = Start-AppAndWait $script:AppExe @() 20 120
    Chk ($r.Window -and $r.Decision) "the $FromVer copy runs with its window, protection decided"
    Chk (Wait-LogB $r.Mark "update: $([regex]::Escape($plan.To)) downloaded, verified and staged" 420) "$($plan.To) staged by itself"
    Chk (Hide-AppWindow) 'window to the tray'
    Start-Sleep -Seconds 1
    $m = Get-LogMark
    $tp = Use-TrayItem '1 saat duraklat'
    Chk $tp 'tray menu "1 saat duraklat" chosen'
    Chk (Wait-LogB $m 'paused for 60 minute\(s\)' 15) 'log "paused for 60 minute(s)"'
    # a second start brings the running window forward (and exits)
    $p2 = Start-Process -FilePath $script:AppExe -PassThru -WorkingDirectory (Split-Path $script:AppExe)
    [void]$p2.WaitForExit(15000)
    Chk (Wait-Until { Test-WindowVisible } 15 250) 'the window is shown again (second start)'
    Start-Sleep -Seconds 1
    [void](Ensure-WindowReady 'the install press')
    $pressed = ((Press "$($plan.To) kurulmaya") -eq 0)
    if (-not $pressed) {
        Ev ('home: ' + (Get-UiDump))
        [void](Press (Tr 'Ayarlar')); Start-Sleep -Milliseconds 600
        $pressed = ((Press (Tr '\u015eimdi kur')) -eq 0)
    }
    Chk $pressed '"Simdi kur" pressed (home notice, else the settings page)'
    if (-not $pressed) { Ev ('window: ' + (Get-UiDump)); return }
    Chk (Wait-LogB $r.Mark 'update: the timed pause is handed over \(\d+ minute\(s\) left\)' 30) 'old process: "the timed pause is handed over (N minute(s) left)"'
    Ev ((Select-LogSince $r.Mark 'timed pause is handed over') -join ' | ')
    Test-Success $r $r.Proc $false $true $netBefore
}

function Invoke-S6 {
    $netBefore = @(Get-NetSections (Get-IniText))
    $r = Start-AppAndWait $script:AppExe @('--tray') 20 120
    Chk (-not $r.Exited -and $r.Decision) "the $FromVer copy runs, protection decided"
    Chk (Wait-LogB $r.Mark "update: $([regex]::Escape($plan.To)) is newer than the failed $([regex]::Escape($plan.Failed)): tried again" 420) "log ""$($plan.To) is newer than the failed $($plan.Failed): tried again"""
    Chk (Wait-LogB $r.Mark "update: $([regex]::Escape($plan.To)) downloaded, verified and staged" 300) "$($plan.To) staged"
    $r2 = Invoke-NextStartInstall $r
    Test-Success $r2 $r2.Proc $true $false $netBefore
}

$finished = $false
try {
    Invoke-Step 'task-roundtrip' { Invoke-TaskRoundtrip $before } @() @() $false $true
    # every check of the preparation is a Need: the first one that fails throws, the step fails and
    # nothing after it runs (the finally block restores what was done up to there)
    Invoke-Step 'prepare' {
        Need ($before.IniExisted) 'the installed app has an ini (a test ini would otherwise be left behind)'
        $before.Touched = $true   # from here on the finally block stops, empties and restores
        Need (Stop-AllApp) 'the installed app and its engine are stopped (app first)'
        Need (-not (Test-AnyIn { Get-AppProcs })) 'no TurkishDPI process of ours runs any more'
        [void](Save-Ini $before 'afterstop')
        Need ($before.Errors.Count -eq 0) 'ini copied again after the app stopped'
        Save-DataFiles $before
        Need ($before.Errors.Count -eq 0) "the data folder's other files backed up and verified ($(@($before.DataFiles.Keys).Count) files)"
        Need (Save-Manifest $before) 'manifest (with the data files) written in the protected run folder'
        if (Get-LogonTask) {
            & "$env:SystemRoot\System32\schtasks.exe" /Delete /F /TN $TaskName 2>&1 | Out-Null
            Need (-not (Get-LogonTask)) 'logon task deleted for the run (re-created from the snapshot by the restore)'
        } else { Ev 'there is no logon task' }
        Need (@(Get-ChildItem -LiteralPath $StageDir -Force -ErrorAction SilentlyContinue).Count -eq 0) 'stage folder empty'
        $dir = Join-Path $run 'app'
        [void](Copy-Package $FromPkg $dir)
        $script:AppExe = Join-Path $dir 'TurkishDPI.exe'
        Need ((Get-FileVer $script:AppExe) -eq $FromVer) "test copy $($plan.From) in the run folder"
        Set-ScenarioIni
    } @() @() $false $true
    Invoke-Step "$Scenario $($plan.What)" {
        switch ($Scenario) {
            'S1' { Invoke-S1 }
            'S2' { Invoke-S2 }
            'S3' { Invoke-Rollback }
            'S4' { Invoke-Rollback }
            'S5' { Invoke-S5 }
            'S6' { Invoke-S6 }
        }
    } @() @() $false
    $finished = $true
}
finally {
    # Runs on every exit of the script body (a failed check, an exception, a timeout, Ctrl+C). Only when the
    # preparation touched anything ($before.Touched): the test copies are stopped and the stage folder is
    # emptied, each in its OWN try; Complete-Run -> Restore-State then empties and VERIFIES the stage folder
    # again and starts the owner's app only if stage, ini, data files and Program Files are verified.
    $script:ExpectPid = 0
    if ($before.Touched) {
        try { if (-not (Stop-AllApp)) { Out-Line '   cleanup: not every test process stopped (the restore tries again)' } }
        catch { Out-Line "   cleanup (stop): $($_.Exception.Message)" }
        try {
            $st = Clear-StageVerified 10
            if ($st) { Out-Line "   cleanup: $st - the restore tries again and does NOT start the installed app while it is not empty" }
            else { Out-Line "   stage folder empty: $StageDir" }
        } catch { Out-Line "   cleanup (stage): $($_.Exception.Message)" }
    }
    # UNMASKED app log of the run (admin-only folder): for the lead only, never shared or attached
    $appLog = Join-Path $outDir 'applog-UNMASKED-do-not-share.txt'
    try {
        New-ProtectedDir $outDir
        [IO.File]::WriteAllLines($appLog, [string[]]@(Get-LogSince $script:RunMark))
    } catch { Out-Line "   app log: $($_.Exception.Message)" }
    $script:ExitCode = Complete-Run $before "e2e_updtest $Scenario" $Json $Work $finished ([bool]$KeepWork) @{ scenario = $Scenario; from = $plan.From; to = $plan.To; failed = $plan.Failed }
    # the comparison before the restart (PreRestart) and the protecting check after it (PostRestart)
    if ($script:Cmp -and @($script:Cmp | Where-Object { $_ -like 'DIFF*' }).Count -gt 0) { Out-Line 'PROBLEM: the comparison before the restart shows DIFF lines'; if ($script:ExitCode -eq 0) { $script:ExitCode = 1 } }
    if (@($script:Results | Where-Object { $_.Name -eq 'installed-protecting' -and $_.Status -ne 'PASS' }).Count -gt 0 -and $script:ExitCode -eq 0) { $script:ExitCode = 1 }
    try { Copy-Item -LiteralPath $Out -Destination (Join-Path $outDir 'summary.txt') -Force } catch { }
    Out-Line "result file: $Out ; summary.txt in $outDir"
    Out-Line "UNMASKED app log (addresses, names, network ids - DO NOT SHARE, do not attach to issues): $appLog"
}
exit $script:ExitCode
