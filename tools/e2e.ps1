<#
.SYNOPSIS
  Elevated end-to-end release check of TurkishDPI on a real machine.

.DESCRIPTION
  Runs named steps, each PASS / FAIL / SKIP with evidence lines from the log,
  writes a result file (text + JSON) and exits 0 only if nothing failed and the
  machine state was restored.

  Steps (select with -Only / -Skip, wildcards allowed):
    task-roundtrip              BEFORE anything is stopped: the logon task is re-created from its exported
                                XML under a throwaway name (the restore's method) and compared; no method
                                that reproduces it = exit 2 with nothing changed
    selftest-x64, selftest-x86  --selftest of the exe: exit code 0, "SELFTEST PASS",
                                all blocked targets open, payment sites excluded
    engine                      the engine alone with the preset-0 arguments (taken from
                                the log): "Filter activated", known URLs open, STATS grow
    app-start                   normal start: window, first "decision: preset", engine child
    ui-pages                    what a screen reader gets (UI Automation) on the three pages:
                                named controls only; the tray icon is on the taskbar
    second-start                a second start brings the running window back (hidden in the
                                tray, then minimized); no second "starting" line
    second-tray                 a second start with --tray stays silent (hidden stays hidden)
    pause-resume                pause, second press does nothing, resume rescans
    settings-paused             payment protection toggled while paused: stays paused,
                                "applied on resume", next engine start uses the setting
    autostart                   "start with Windows" toggled twice; logon task appears /
                                disappears and runs the Program Files copy; back to the start
    exit                        exit through the window: window hidden first, process and
                                engine gone
    no-driver                   a copy without WinDivert64.sys: exactly one engine start,
                                driver-error text, learned stats unchanged

  Prerequisites
    * elevated PowerShell 5.1+ (the script refuses otherwise, it never elevates itself)
    * -Dist: a folder with x64\ and/or x86\ package folders, each holding TurkishDPI.exe,
      WinDivert.dll and WinDivert64.sys (x86 also WinDivert32.sys): an extracted release
      zip, or a local build plus those files (see tools\README.md)
    * a PREBUILT uia_probe.exe (build\uia_probe.exe or -Probe); nothing is compiled by this
      script. It is copied into the protected run folder and started from there.
    * the app's data folder (%ProgramData%\TurkishDPI) exists: start the app once

  Safety of the backup: the run folder (-Work, default %ProgramData%\TurkishDPI-e2e) is created
  by the script with a protected DACL (SYSTEM + Administrators, owner Administrators, no
  inheritance); an existing folder with another owner/ACL or a link is refused. The backups
  (Program Files files, ini, task XML), the candidate and probe copies and a manifest with
  their SHA-256 live there; every backup file is hash-checked before it is copied back
  (to a temporary name, verified, then renamed). The run folder is kept whenever the restore
  reported a problem or the run was interrupted; finish it later with -RestoreFrom <folder>.
  Only TurkishDPI processes that run the Program Files exe or an exe inside the run folder
  are ever stopped; --ui-preview windows and other checkouts are never touched.

  What it changes on the machine (all restored in a finally block)
    * stops the running TurkishDPI (app first, then its engine) and runs the candidate
      builds from copies in a run folder under -Work
    * a candidate that is newer than the installed copy may replace the Program Files copy
      and re-register the logon task (autostart_migrate): files, task (exported XML) and
      the data-folder ini are backed up first and put back, the app that was running is
      started again the way it was (logon task or command line)
    * the settings-paused step writes PaymentProtection=0 into the ini before it starts its own
      app (turning protection OFF opens a confirmation box) and puts the value back when the
      step ends; the whole ini is restored from the backup at the end
    * never touches antivirus settings; deletes only the run folder it created

  A step failing never stops the others. Exit codes: 0 all good, 1 a step failed or the
  restore did not match, 2 prerequisites missing / not elevated.

.PARAMETER Dist     folder with x64\ and/or x86\ package folders
.PARAMETER Arch     architectures to test (default x64,x86; app steps use the first)
.PARAMETER Probe    path of the PREBUILT uia_probe.exe (default <repo>\build\uia_probe.exe; never built here)
.PARAMETER Work     protected work folder (default %ProgramData%\TurkishDPI-e2e; a custom one must sit in ProgramData /
                  Program Files / the Windows folder or inside a protected folder); a run-<time> subfolder is created
.PARAMETER Out      result file (default: a new file under %TEMP%\TurkishDPI-e2e-results, readable without admin; the
                  JSON goes next to it). It holds log excerpts and step evidence: no ini content; [net_<id>] names
                  and MAC addresses are masked
.PARAMETER Only     run only these steps
.PARAMETER Skip     skip these steps
.PARAMETER Urls     URLs the engine step opens (default 3 blocked + 2 open sites)
.PARAMETER DryRun   check prerequisites and print the plan; stops and starts nothing
.PARAMETER KeepWork keep the run folder (admin-only; it holds a copy of the ini)
.PARAMETER RestoreFrom  finish a restore from a kept run folder (same code path as the automatic one)

.EXAMPLE
  .\tools\e2e.ps1 -Dist C:\path\to\extracted-release -DryRun
  .\tools\e2e.ps1 -Dist C:\path\to\extracted-release -Skip selftest-x86,no-driver
#>
param(
    [string]$Dist = '',
    [string[]]$Arch = @('x64', 'x86'),
    [string]$Probe = '',
    [string]$Work = '',
    [string]$Out = '',
    [string[]]$Only = @(),
    [string[]]$Skip = @(),
    [string[]]$Urls = @('https://discord.com/', 'https://www.roblox.com/', 'https://www.wattpad.com/', 'https://www.wikipedia.org/', 'https://github.com/'),
    [string]$RestoreFrom = '',
    [switch]$DryRun,
    [switch]$KeepWork
)
$ErrorActionPreference = 'Continue'
$Repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'e2e_common.ps1')
$Only = Split-List $Only; $Skip = Split-List $Skip; $Arch = Split-List $Arch; $Urls = Split-List $Urls

$AllSteps = @('task-roundtrip', 'selftest-x64', 'selftest-x86', 'engine', 'app-start', 'ui-pages', 'second-start', 'second-tray',
              'pause-resume', 'settings-paused', 'autostart', 'exit', 'no-driver')
Assert-StepNames $Only $AllSteps '-Only'
Assert-StepNames $Skip $AllSteps '-Skip'
foreach ($a in $Arch) { if ($a -notin 'x64', 'x86') { Write-Host "ERROR: -Arch must be x64 and/or x86, not '$a'"; exit 2 } }

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
if (-not $Work) { $Work = Join-Path $env:ProgramData 'TurkishDPI-e2e' }
$run = Join-Path $Work "run-$stamp"
if ($RestoreFrom) { exit (Invoke-RestoreFromFolder $RestoreFrom $Work ([bool]$DryRun)) }
try { if ($Out) { $Out = Resolve-OutFile $Out } } catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 }

# ---------- prerequisites ----------
$problems = @()
if (-not $Dist) { $Dist = Join-Path $Repo 'build\dist' }
$archDir = @{}
foreach ($a in $Arch) {
    $d = Join-Path $Dist $a
    if (-not (Test-Path -LiteralPath (Join-Path $d 'TurkishDPI.exe'))) { $problems += "no TurkishDPI.exe in $d"; continue }
    foreach ($f in 'WinDivert.dll', 'WinDivert64.sys') { if (-not (Test-Path -LiteralPath (Join-Path $d $f))) { $problems += "$f missing in $d" } }
    $archDir[$a] = $d
}
$probeSrc = Find-Probe $Probe $Repo
if (-not $probeSrc) { $problems += 'a prebuilt uia_probe.exe is required (nothing is built by this script): see tools\README.md, or pass -Probe' }
if (-not (Test-Path -LiteralPath $DataDir)) { $problems += "$DataDir does not exist: start the installed app once" }
$mainArch = @($Arch | Where-Object { $archDir.ContainsKey($_) })[0]

if ($DryRun) {
    Write-Host '== e2e dry run (nothing is stopped or started)'
    Assert-Elevated $true
    Write-Host "repo: $Repo"
    Write-Host "dist: $Dist ; architectures found: $((@($archDir.Keys) | Sort-Object) -join ', ')"
    Write-Host "probe: $probeSrc"
    Write-Host "work: $Work (protected run folder $run)"
    Write-Host "result: $(if ($Out) { $Out + ' (+ .json)' } else { '<your TEMP>\TurkishDPI-e2e-results\e2e-<time>-<random>.txt (+ .json)' })"
    Write-Host "installed copy sha256: $(Get-FileSha $PfExe)"
    Write-DryState
    Write-Host 'planned steps:'
    foreach ($s in $AllSteps) {
        $sel = Test-Selected $s $Only $Skip
        if ($s -like 'selftest-*' -and -not $archDir.ContainsKey($s.Substring(9))) { $sel = $false }
        Write-Host ("   {0,-16} {1}" -f $s, $(if ($sel) { 'will run' } else { 'not selected' }))
    }
    Write-Host 'then: restore (Program Files copy, logon task, ini, running app) and result files'
    if ($problems.Count -gt 0) { Write-Host 'PREREQUISITE PROBLEMS:'; $problems | ForEach-Object { Write-Host "   $_" }; exit 2 }
    Write-Host 'prerequisites: OK'
    exit 0
}

Assert-Elevated $false
if ($problems.Count -gt 0) { $problems | ForEach-Object { Write-Host "ERROR: $_" }; exit 2 }
if (-not $mainArch) { Write-Host 'ERROR: no architecture available'; exit 2 }
if (-not $Out) { try { $Out = New-ResultFile "e2e-$stamp" } catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 } }
$Json = [IO.Path]::ChangeExtension($Out, '.json')
Assert-NoForeignProcs

# ---------- protected run folder, copies, snapshot: nothing is stopped before all of it is verified ----------
$whyWork = Test-WorkLocation $Work
if ($whyWork) { Write-Host "ERROR: -Work: $whyWork"; exit 2 }
try {
    Get-ProtectedDir $Work
    $Work = Get-LongPath $Work
    $run = Join-Path $Work "run-$stamp"
    New-ProtectedDir $run
    $script:RunRoot = $run
    $script:ProbeExe = Copy-Probe $probeSrc $run
    $pkg = @{}; $pkgSha = @{}
    foreach ($a in $archDir.Keys) { $pkg[$a] = Join-Path $run $a; $pkgSha[$a] = Copy-Package $archDir[$a] $pkg[$a] }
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
Set-Content -LiteralPath $Out -Value "== TurkishDPI e2e $(Get-Date -Format s)" -Encoding UTF8
Out-Line "dist: $Dist ; architectures: $((@($archDir.Keys) | Sort-Object) -join ', ') ; app steps use $mainArch ; protected run folder: $run"
Out-Line ("probe copy: {0} sha256 {1}" -f $script:ProbeExe, (Get-FileSha $script:ProbeExe))
foreach ($a in $archDir.Keys) { Out-Line ("candidate {0}: version {1} sha256 {2} (copy in the run folder)" -f $a, (Get-FileVer (Join-Path $pkg[$a] 'TurkishDPI.exe')), $pkgSha[$a]) }
$appExe = Join-Path $pkg[$mainArch] 'TurkishDPI.exe'
Show-State $before 'state before the test'

function Ensure-App {
    $mine = @(Get-OurApps | Where-Object { $_.ExecutablePath -ieq $appExe })
    if ($mine.Count -gt 0) { $script:ExpectPid = [int]$mine[0].ProcessId; return }
    [void](Stop-AllApp)
    $r = Start-AppAndWait $appExe @() 20 60
    if ($r.Exited) { throw 'the candidate exited at once: another instance holds the single-instance mutex' }
    if (-not $r.Window) { throw 'no window of the candidate appeared' }
    if (-not $r.Decision) { throw 'the app did not reach a decision within 60 s' }
}
function Page([string]$name) { [void](Press (Tr $name)); Start-Sleep -Milliseconds 700 }

$finished = $false
try {
    # ---------- preparation (always runs): stop the installed app, take the ini copy again without a torn write ----------
    # the logon task must be re-creatable on this machine BEFORE anything is stopped or changed
    $needPrepare = @($AllSteps | Where-Object { $_ -ne 'task-roundtrip' -and (Test-Selected $_ $Only $Skip) }).Count -gt 0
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

    # ---------- selftest ----------
    foreach ($a in 'x64', 'x86') {
        $stArch = $a   # not $arch: that is the -Arch parameter (a string[]), assigning to it made every lookup miss
        Invoke-Step "selftest-$stArch" {
            if (-not $pkg.ContainsKey($stArch)) { Skip-Step "no $stArch package in -Dist" }
            $r = Invoke-Selftest (Join-Path $pkg[$stArch] 'TurkishDPI.exe') 180
            Chk ($r.Exit -eq 0) "exit code 0 (was $($r.Exit))"
            $r.Lines | Where-Object { $_ -match 'SELFTEST|starting$|decision|driver error|engine did not' } | ForEach-Object { Ev "log: $_" }
            Chk (@($r.Lines | Where-Object { $_ -match 'SELFTEST PASS' }).Count -eq 1) 'log has "SELFTEST PASS"'
            $t = @($r.Lines | Where-Object { $_ -match 'SELFTEST state=.* targets=(\d+)/(\d+)' })
            if ($t.Count -gt 0 -and $t[0] -match 'targets=(\d+)/(\d+)') { Chk (($Matches[1] -eq $Matches[2]) -and ([int]$Matches[2] -gt 0)) "all blocked targets open ($($Matches[1])/$($Matches[2]))" } else { Chk $false 'targets line present' }
            $p = @($r.Lines | Where-Object { $_ -match 'excluded_after=(\d+)' })
            if ($p.Count -gt 0 -and $p[0] -match 'excluded_after=(\d+)') { Chk ([int]$Matches[1] -gt 0) "payment sites were left alone (excluded_after=$($Matches[1]))" } else { Chk $false 'payment line present' }
        } $Only $Skip $false
    }

    # ---------- engine alone ----------
    Invoke-Step 'engine' {
        [void](Stop-AllApp)
        $eo = Join-Path $run 'engine-out.txt'
        $e = Start-EngineAlone (Join-Path $pkg[$mainArch] 'TurkishDPI.exe') $eo
        try {
            Ev ('arguments: ' + $e.Args)
            Chk $e.Ready 'engine printed a start line within 15 s'
            Chk ((Get-Content -LiteralPath $eo -ErrorAction SilentlyContinue | Where-Object { $_ -match 'Filter activated' }).Count -gt 0) '"Filter activated"'
            Chk (-not $e.Proc.HasExited) 'engine process is alive'
            $okc = 0
            foreach ($u in $Urls) {
                $t = Test-Url $u 15000
                if ($t.Ok) { $okc++ }
                Ev ("url {0}: {1} (HTTP {2}, {3} ms {4})" -f $u, $(if ($t.Ok) { 'opened' } else { 'FAILED' }), $t.Code, $t.Ms, $t.Err)
            }
            Chk ($okc -eq $Urls.Count) "every URL opened ($okc of $($Urls.Count))"
            Start-Sleep -Seconds 4   # STATS are written every 2 s when they changed
            $st = Get-LastStats $eo
            if ($st) { Ev ('last STATS: ' + (($st.Keys | Sort-Object | ForEach-Object { "$_=$($st[$_])" }) -join ' ')); Chk ($st['https'] -gt 0) 'engine saw ClientHellos (https > 0)' }
            else { Chk $false 'a STATS line was written' }
        } finally {
            if (-not $e.Proc.HasExited) { Stop-Process -Id $e.Proc.Id -Force -ErrorAction SilentlyContinue }
        }
    } $Only $Skip $false

    # ---------- app scenarios ----------
    Invoke-Step 'app-start' {
        [void](Stop-AllApp)
        $r = Start-AppAndWait $appExe @() 20 60
        Chk (-not $r.Exited) 'the candidate keeps running (it did not just raise another instance)'
        Chk $r.Window 'window of the candidate appeared within 20 s'
        Chk $r.Decision 'first decision within 60 s'
        Get-LogSince $r.Mark | Where-Object { $_ -match 'starting$|starting engine|decision|scan:' } | Select-Object -First 5 | ForEach-Object { Ev "log: $_" }
        $d = @(Select-LogSince $r.Mark 'decision: preset (\d+) \((\d+)/(\d+)\)')
        if ($d.Count -gt 0 -and $d[0] -match 'decision: preset (\d+) \((\d+)/(\d+)\)') { Chk ($Matches[2] -eq $Matches[3]) "decision opens every target ($($Matches[2])/$($Matches[3]))" }
        Chk ((@(Get-AppProcs | Where-Object { $_.CommandLine -match '--engine' })).Count -ge 1) 'engine child process (of the candidate) is running'
        Ev ('status: ' + (((Get-UiDump) -split "`n" | Where-Object { $_ -match 'Text name' } | Select-Object -First 1)))
    } $Only $Skip $false

    Invoke-Step 'ui-pages' {
        Ensure-App
        foreach ($pg in @(@('Durum', 'Durum'), @('Ayr\u0131nt\u0131lar', 'Details'), @('Ayarlar', 'Settings'))) {
            Page $pg[0]
            $d = Get-UiDump
            Chk ($d -match "Window name='TurkishDPI'") "$($pg[1]) page: window is named TurkishDPI"
            Chk ($d -notmatch "(Button|Text|CheckBox|RadioButton) name=''") "$($pg[1]) page: no unnamed button, switch, tab or text"
            Ev ("{0} page: {1} UI elements" -f $pg[1], (($d -split "`n").Count))
            if ($pg[1] -eq 'Settings') {
                Chk ($d -match 'Windows a') 'settings page offers the "Windows a..." (start with Windows) toggle'
                Chk ($d -match (Tr '\u00d6deme korumas')) 'settings page offers the payment-protection toggle'
            }
        }
        Page 'Durum'
        $rc = Invoke-Probe tray
        Ev ('tray: ' + ($script:ProbeOut -join ' '))
        Chk ($rc -eq 0) "tray icon found on the taskbar (probe rc $rc)"
    } $Only $Skip $false

    Invoke-Step 'second-start' {
        Ensure-App
        $m = Get-LogMark
        Chk (Hide-AppWindow) 'window closed (WM_CLOSE: hides to the tray)'
        Chk (Wait-Until { -not (Test-WindowVisible) } 5 250) 'window hidden'
        $p = Start-Process -FilePath $appExe -PassThru; $null = $p.Handle
        Chk ($p.WaitForExit(15000)) 'second instance exits by itself within 15 s'
        if ($p.HasExited) { Chk ($p.ExitCode -eq 0) "second instance exit code 0 (was $($p.ExitCode))" }
        Chk (Wait-Until { Test-WindowVisible } 5 250) 'window of the first instance visible again (raised from the tray)'
        Ev ('foreground is the window: ' + ([E2E.U]::GetForegroundWindow() -eq (Get-AppWindow)) + ' (informational: Windows may refuse focus stealing)')
        Chk (Minimize-AppWindow) 'window minimized (SW_MINIMIZE)'
        Chk (Wait-Until { Test-WindowMinimized } 5 250) 'window is minimized'
        $p3 = Start-Process -FilePath $appExe -PassThru; $null = $p3.Handle
        [void]$p3.WaitForExit(15000)
        Chk (Wait-Until { (Test-WindowVisible) -and -not (Test-WindowMinimized) } 5 250) 'window restored from minimized by the third start'
        Chk ((Select-LogSince $m ' starting$').Count -eq 0) 'no new " starting" log line (no second app instance)'
    } $Only $Skip $false

    Invoke-Step 'second-tray' {
        Ensure-App
        $m = Get-LogMark
        [void](Hide-AppWindow)
        Chk (Wait-Until { -not (Test-WindowVisible) } 5 250) 'window hidden (tray) before the --tray start'
        $p = Start-Process -FilePath $appExe -ArgumentList '--tray' -PassThru; $null = $p.Handle
        Chk ($p.WaitForExit(15000)) '--tray second instance exits by itself'
        if ($p.HasExited) { Chk ($p.ExitCode -eq 0) "exit code 0 (was $($p.ExitCode))" }
        Start-Sleep -Seconds 1
        Chk (-not (Test-WindowVisible)) 'window stays hidden (silent)'
        Chk ((Select-LogSince $m ' starting$').Count -eq 0) 'no new " starting" log line'
        $p2 = Start-Process -FilePath $appExe -PassThru; [void]$p2.WaitForExit(15000)   # bring the window back for the next steps
        [void](Wait-Until { Test-WindowVisible } 5 250)
    } $Only $Skip $false

    Invoke-Step 'pause-resume' {
        Ensure-App
        Page 'Durum'
        $m = Get-LogMark
        $rc = Press (Tr 'Duraklat')
        Chk ($rc -eq 0) "pause button pressed (probe rc $rc)"
        Chk (Wait-Log $m '\[app\] paused' 10) 'log "paused"'
        Start-Sleep -Seconds 1
        Chk (((Get-UiDump) -match (Tr 'Duraklat\u0131ld\u0131'))) 'status text says paused'
        $rc2 = Press (Tr 'Duraklat')
        Ev "second press of the pause button: probe rc $rc2 (4 = no such button any more)"
        Start-Sleep -Seconds 2
        Chk ((Select-LogSince $m '\[app\] paused$').Count -eq 1) 'exactly one "paused" line'
        $m2 = Get-LogMark
        $rc3 = Press (Tr 'Devam')
        Chk ($rc3 -eq 0) "resume button pressed (probe rc $rc3)"
        Chk (Wait-Log $m2 '\[app\] resumed' 10) 'log "resumed"'
        Chk (Wait-Log $m2 'decision: preset \d+ \(\d+/\d+\) reason=resume' 60) 'decision with reason=resume'
        Get-LogSince $m | Where-Object { $_ -match 'pause|resum|scan:|decision' } | ForEach-Object { Ev "log: $_" }
    } $Only $Skip $false

    # PaymentProtection=0 is written ONLY here (turning protection OFF opens a confirmation box) and put back at the end of the step
    Invoke-Step 'settings-paused' {
        $orig = Get-IniInt 'PaymentProtection'
        [void](Stop-AllApp)
        Set-IniValue 'PaymentProtection' '0'
        Ev "ini: PaymentProtection=0 for this step only (it was $orig; put back when the step ends)"
        try {
            $r = Start-AppAndWait $appExe @() 20 60
            Chk $r.Decision 'the app (protection off) reached a decision'
            Page 'Durum'
            $m = Get-LogMark
            [void](Press (Tr 'Duraklat'))
            Chk (Wait-Log $m '\[app\] paused' 10) 'paused'
            Page 'Ayarlar'
            $m2 = Get-LogMark
            $rc = Press (Tr '\u00d6deme korumas')
            Chk ($rc -eq 0) "payment protection toggle pressed (probe rc $rc)"
            Chk (Wait-Log $m2 'payment protection on' 10) 'log "payment protection on"'
            Chk (Wait-Log $m2 'settings changed while paused: applied on resume' 10) 'log "settings changed while paused: applied on resume"'
            Start-Sleep -Seconds 4
            Chk ((Select-LogSince $m2 'starting engine|scan:').Count -eq 0) 'no engine start and no scan while paused'
            Page 'Durum'
            Chk (((Get-UiDump) -match 'Devam et')) 'window still shows the resume button (paused)'
            Chk ((Get-IniInt 'PaymentProtection') -eq 1) 'ini now has PaymentProtection=1'
            $m3 = Get-LogMark
            [void](Press (Tr 'Devam'))
            Chk (Wait-Log $m3 'decision: preset \d+ \(\d+/\d+\) reason=resume' 60) 'resume reaches a decision'
            $line = @(Select-LogSince $m3 'starting engine: preset')
            if ($line.Count -gt 0) { Chk ($line[0] -notmatch '--no-payment-exclude') 'the engine started after resume has payment protection (no --no-payment-exclude)'; Ev "log: $($line[0])" }
            else { Chk $false 'an engine start after resume was logged' }
        } finally {
            [void](Stop-AllApp)
            $back = $(if ($orig -ge 0) { $orig } else { 1 })
            Set-IniValue 'PaymentProtection' "$back"
            Ev "ini: PaymentProtection put back to $back"
        }
    } $Only $Skip $false

    Invoke-Step 'autostart' {
        Ensure-App
        $had = [bool](Get-LogonTask)
        $candSha = Get-FileSha $appExe
        $candVer = Get-FileVer $appExe
        $pfVerBefore = Get-FileVer $PfExe
        Ev "logon task before: $(Get-TaskDesc)"
        $m = Get-LogMark
        # whichever toggle creates the task, its fields are checked (what the app writes: see autostart_set)
        $expectExe = $PfExe; $expectDir = $PfDir
        if ($mainArch -eq 'x86' -and $PfExe86) { $expectExe = $PfExe86; $expectDir = $PfDir86 }
        $pfVerBefore = Get-FileVer $expectExe
        $sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
        $user = [Security.Principal.WindowsIdentity]::GetCurrent().Name
        $checkTask = {
            foreach ($f in (Get-TaskFieldResults (Get-TaskXmlText) $sid $user @($expectExe))) { Chk $f.Ok $f.What }
            Chk (Test-Path -LiteralPath $expectExe) 'the installed copy exists'
            if ($pfVerBefore -and $candVer -and ([version]$candVer) -ge ([version]$pfVerBefore)) { Chk ((Get-FileSha $expectExe) -eq $candSha) 'the installed exe equals the candidate build' }
            else { Ev 'installed exe vs candidate: not compared (the candidate is older than the installed copy, which is never downgraded)' }
            Chk (-not (Test-Path -LiteralPath (Join-Path $DataDir 'autostart.xml'))) 'no task XML left in the data folder'
            Ev ('installed folder ACL: ' + ((& "$env:SystemRoot\System32\icacls.exe" $expectDir 2>&1 | Where-Object { $_ }) -join ' | '))
        }
        Page 'Ayarlar'
        for ($n = 1; $n -le 2; $n++) {
            $want = $(if ($n -eq 1) { -not $had } else { $had })
            # right after a start the switch is "Windows açılışında başlat: denetleniyor…"
            # (state not known yet, disabled): wait for the plain name before pressing
            Chk (Wait-Until { $d = Get-UiDump; ($d -match "CheckBox name='Windows a") -and ($d -notmatch 'denetleniyor') } 20 500) 'autostart switch state known (no "denetleniyor")'
            $rc = Press 'Windows a'
            Chk ($rc -eq 0) "autostart toggle pressed ($n of 2, probe rc $rc)"
            Chk (Wait-Until { [bool](Get-LogonTask) -eq $want } 20 500) "logon task state $(if ($want) { 'present' } else { 'absent' }) within 20 s"
            Start-Sleep -Seconds 2
            if (Get-LogonTask) { & $checkTask }
        }
        Ev "logon task after: $(Get-TaskDesc)"
        Get-LogSince $m | Where-Object { $_ -match 'autostart' } | ForEach-Object { Ev "log: $_" }
        Chk ((Select-LogSince $m 'autostart: .*(could not|failed|exit code)').Count -eq 0) 'no autostart error in the log'
        Page 'Durum'
    } $Only $Skip $false

    Invoke-Step 'exit' {
        Ensure-App
        if (-not (Test-WindowVisible)) { $p2 = Start-Process -FilePath $appExe -PassThru; [void]$p2.WaitForExit(15000); [void](Wait-Until { Test-WindowVisible } 5 250) }
        $m = Get-LogMark
        Chk (Close-AppByUi) 'app and engine are gone within 25 s of the exit button'
        $l = [string[]]@(Get-LogSince $m)
        $i1 = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match 'exit: window hidden, stopping' })
        $i2 = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match '\[app\] exit$' })
        Chk ($i1 -ge 0) 'log "exit: window hidden, stopping"'
        Chk ($i2 -gt $i1 -and $i1 -ge 0) 'log "exit" follows it'
        Chk ((Get-AppProcs).Count -eq 0) 'none of our TurkishDPI processes is left (engine included)'
        $l | Where-Object { $_ -match 'exit' } | ForEach-Object { Ev "log: $_" }
    } $Only $Skip $false

    Invoke-Step 'no-driver' {
        [void](Stop-AllApp)
        $nd = Join-Path $run 'nodrv'
        [void](Copy-Package $pkg[$mainArch] $nd -NoDriver)
        Chk (-not (Test-Path -LiteralPath (Join-Path $nd 'WinDivert64.sys'))) 'test copy has no WinDivert64.sys'
        $statsBefore = (Select-String -LiteralPath $IniFile -Pattern '^e\d+=' -ErrorAction SilentlyContinue | ForEach-Object { $_.Line }) -join ';'
        $taskBefore = Get-TaskDesc
        $r = Start-AppAndWait (Join-Path $nd 'TurkishDPI.exe') @() 20 40
        Chk (-not $r.Exited) 'the copy keeps running'
        Chk $r.Decision 'the engine failed to start (log "driver error")'
        Start-Sleep -Seconds 3
        $l = Get-LogSince $r.Mark
        $l | Where-Object { $_ -match 'starting engine|engine did not|driver error|decision' } | ForEach-Object { Ev "log: $_" }
        Chk (@($l | Where-Object { $_ -match 'starting engine' }).Count -eq 1) 'exactly one engine start'
        Chk (@($l | Where-Object { $_ -match 'driver error 2: stopping, no preset is tried or recorded' }).Count -eq 1) 'log "driver error 2: stopping, no preset is tried or recorded"'
        Chk (@($l | Where-Object { $_ -match 'decision: preset' }).Count -eq 0) 'no decision (no preset worked)'
        Chk (((Get-UiDump) -match 'WinDivert64\.sys')) 'window text names WinDivert64.sys'
        $statsAfter = (Select-String -LiteralPath $IniFile -Pattern '^e\d+=' -ErrorAction SilentlyContinue | ForEach-Object { $_.Line }) -join ';'
        Chk ($statsBefore -eq $statsAfter) 'learned stats in the ini unchanged'
        Ev "logon task before: $taskBefore ; after: $(Get-TaskDesc) (known issue: a copy without the driver file removes the task; it is restored at the end)"
        Chk (Close-AppByUi) 'app exits by itself'
    } $Only $Skip $false
    $finished = $true
}
finally {
    $script:ExitCode = Complete-Run $before 'e2e' $Json $Work $finished ([bool]$KeepWork) @{ machineBefore = @{ pfVersion = $before.PfVersion; task = $before.TaskDesc } }
    Out-Line "result file: $Out"
}
exit $script:ExitCode
