<#
.SYNOPSIS
  Elevated end-to-end release check of TurkishDPI on a real machine.

.DESCRIPTION
  Runs named steps, each PASS / FAIL / SKIP with evidence lines from the log,
  writes a result file (text + JSON) and exits 0 only if nothing failed and the
  machine state was restored.

  Steps (select with -Only / -Skip, wildcards allowed):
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
    * build\uia_probe.exe (built here with a MinGW gcc on PATH when missing; or -Probe)
    * the app's data folder (%ProgramData%\TurkishDPI) exists: start the app once

  What it changes on the machine (all restored in a finally block)
    * stops the running TurkishDPI (app first, then its engine) and runs the candidate
      builds from copies in a run folder under -Work
    * a candidate that is newer than the installed copy may replace the Program Files copy
      and re-register the logon task (autostart_migrate): files, task (exported XML) and
      the data-folder ini are backed up first and put back, the app that was running is
      started again the way it was (logon task or command line)
    * the settings-paused step writes PaymentProtection=0 into the ini before the app starts
      (turning protection OFF opens a confirmation box); the ini is restored from the backup
    * never touches antivirus settings; deletes only the run folder it created

  A step failing never stops the others. Exit codes: 0 all good, 1 a step failed or the
  restore did not match, 2 prerequisites missing / not elevated.

.PARAMETER Dist     folder with x64\ and/or x86\ package folders
.PARAMETER Arch     architectures to test (default x64,x86; app steps use the first)
.PARAMETER Probe    path of uia_probe.exe (default <repo>\build\uia_probe.exe, built if missing)
.PARAMETER Work     work folder (default %TEMP%\TurkishDPI-e2e); a run-<time> subfolder is created
.PARAMETER Out      result file (default <Work>\e2e-<time>.txt, JSON next to it)
.PARAMETER Only     run only these steps
.PARAMETER Skip     skip these steps
.PARAMETER Urls     URLs the engine step opens (default 3 blocked + 2 open sites)
.PARAMETER DryRun   check prerequisites and print the plan; stops and starts nothing
.PARAMETER KeepWork keep the run folder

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
    [switch]$DryRun,
    [switch]$KeepWork
)
$ErrorActionPreference = 'Continue'
$Repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'e2e_common.ps1')
$Only = Split-List $Only; $Skip = Split-List $Skip; $Arch = Split-List $Arch; $Urls = Split-List $Urls

$AllSteps = @('selftest-x64', 'selftest-x86', 'engine', 'app-start', 'ui-pages', 'second-start', 'second-tray',
              'pause-resume', 'settings-paused', 'autostart', 'exit', 'no-driver')

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
if (-not $Work) { $Work = Join-Path $env:TEMP 'TurkishDPI-e2e' }
if (-not $DryRun) { New-Item -ItemType Directory -Force $Work | Out-Null }
if (Test-Path $Work) { $Work = Get-LongPath $Work }
if (-not $Out) { $Out = Join-Path $Work "e2e-$stamp.txt" }
$Json = [IO.Path]::ChangeExtension($Out, '.json')
$run = Join-Path $Work "run-$stamp"

# ---------- prerequisites ----------
function Fail-Prereq([string]$m) { Write-Host "ERROR: $m"; exit 2 }
$problems = @()
if (-not $Dist) { $Dist = Join-Path $Repo 'build\dist' }
$archDir = @{}
foreach ($a in $Arch) {
    $d = Join-Path $Dist $a
    if (-not (Test-Path (Join-Path $d 'TurkishDPI.exe'))) { $problems += "no TurkishDPI.exe in $d"; continue }
    foreach ($f in 'WinDivert.dll', 'WinDivert64.sys') { if (-not (Test-Path (Join-Path $d $f))) { $problems += "$f missing in $d" } }
    $archDir[$a] = $d
}
$probePath = Find-Probe $Probe $Repo
if (-not $probePath -and -not $DryRun) { $probePath = Build-Probe $Repo '' }
if (-not $probePath) { $problems += 'uia_probe.exe not found (build it: see tools\README.md, or pass -Probe)' }
if (-not (Test-Path $DataDir)) { $problems += "$DataDir does not exist: start the installed app once" }
$mainArch = @($Arch | Where-Object { $archDir.ContainsKey($_) })[0]
$script:Probe = $probePath

if ($DryRun) {
    Write-Host '== e2e dry run (nothing is stopped or started)'
    Assert-Elevated $true
    Write-Host "repo: $Repo"
    Write-Host "dist: $Dist ; architectures found: $((@($archDir.Keys) | Sort-Object) -join ', ')"
    Write-Host "probe: $probePath"
    Write-Host "work: $Work (run folder $run)"
    Write-Host "result: $Out and $Json"
    Write-Host "installed copy: $PfExe version $(Get-FileVer $PfExe) sha256 $(Get-FileSha $PfExe)"
    Write-Host "logon task: $(Get-TaskDesc)"
    Write-Host ("app running: " + ((Get-AppProcs | ForEach-Object { "$($_.ProcessId) $($_.ExecutablePath)" }) -join '; '))
    Write-Host "PaymentProtection in the ini: $(Get-IniInt 'PaymentProtection')"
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
if (-not $mainArch) { Fail-Prereq 'no architecture available' }
New-Item -ItemType Directory -Force $run | Out-Null
$script:OutFile = $Out
Set-Content -Path $Out -Value "== TurkishDPI e2e $(Get-Date -Format s)" -Encoding UTF8
Out-Line "dist: $Dist ; architectures: $((@($archDir.Keys) | Sort-Object) -join ', ') ; app steps use $mainArch"
foreach ($a in $archDir.Keys) { Out-Line ("candidate {0}: version {1} sha256 {2}" -f $a, (Get-FileVer (Join-Path $archDir[$a] 'TurkishDPI.exe')), (Get-FileSha (Join-Path $archDir[$a] 'TurkishDPI.exe'))) }

# the candidates run from copies, so the dist folder is never modified
$pkg = @{}
foreach ($a in $archDir.Keys) { $pkg[$a] = Join-Path $run $a; Copy-Package $archDir[$a] $pkg[$a] }
$appExe = Join-Path $pkg[$mainArch] 'TurkishDPI.exe'

$before = Save-State (Join-Path $run 'backup')
Show-State $before 'state before the test'

function Ensure-App {
    if (@(Get-AppProcs | Where-Object { $_.CommandLine -notmatch '--engine' }).Count -gt 0) { return }
    # settings-paused needs protection OFF at start (switching it off would open a confirmation box)
    if ((Test-Selected 'settings-paused' $Only $Skip) -and (Get-IniInt 'PaymentProtection') -ne 0) { Set-IniValue 'PaymentProtection' '0'; Ev 'ini: PaymentProtection=0 written for the settings-paused step (restored at the end)' }
    $r = Start-AppAndWait $appExe @() 20 60
    if (-not $r.Decision) { throw 'the app did not reach a decision within 60 s' }
}
function Page([string]$name) { [void](Invoke-Probe invoke (Tr $name)); Start-Sleep -Milliseconds 700 }

$restoreProblems = @()
try {
    [void](Stop-AllApp)

    # ---------- selftest ----------
    foreach ($a in 'x64', 'x86') {
        $arch = $a
        Invoke-Step "selftest-$arch" {
            if (-not $pkg.ContainsKey($arch)) { Skip-Step "no $arch package in -Dist" }
            $r = Invoke-Selftest (Join-Path $pkg[$arch] 'TurkishDPI.exe') 180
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
            Chk ((Get-Content $eo -ErrorAction SilentlyContinue | Where-Object { $_ -match 'Filter activated' }).Count -gt 0) '"Filter activated"'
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
        if ((Test-Selected 'settings-paused' $Only $Skip) -and (Get-IniInt 'PaymentProtection') -ne 0) { Set-IniValue 'PaymentProtection' '0'; Ev 'ini: PaymentProtection=0 written for the settings-paused step (restored at the end)' }
        $r = Start-AppAndWait $appExe @() 20 60
        Chk $r.Window 'window appeared within 20 s'
        Chk $r.Decision 'first decision within 60 s'
        Get-LogSince $r.Mark | Where-Object { $_ -match 'starting$|starting engine|decision|scan:' } | Select-Object -First 5 | ForEach-Object { Ev "log: $_" }
        $d = @(Select-LogSince $r.Mark 'decision: preset (\d+) \((\d+)/(\d+)\)')
        if ($d.Count -gt 0 -and $d[0] -match 'decision: preset (\d+) \((\d+)/(\d+)\)') { Chk ($Matches[2] -eq $Matches[3]) "decision opens every target ($($Matches[2])/$($Matches[3]))" }
        Chk ((@(Get-AppProcs | Where-Object { $_.CommandLine -match '--engine' })).Count -ge 1) 'engine child process is running'
        Ev ('status: ' + (((Get-UiDump) -split "`n" | Where-Object { $_ -match 'Text name' } | Select-Object -First 1)))
    } $Only $Skip $false

    Invoke-Step 'ui-pages' {
        Ensure-App
        foreach ($pg in @(@('Durum', 'Durum'), @('Ayr\u0131nt\u0131lar', 'Details'), @('Ayarlar', 'Settings'))) {
            Page $pg[0]
            $d = Get-UiDump
            Chk ($d -match "Window name='TurkishDPI'") "$($pg[1]) page: window is named TurkishDPI"
            Chk ($d -notmatch "(Button|Text) name=''") "$($pg[1]) page: no unnamed button or text"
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
        $startMarks = Get-LogMark
        [void](Invoke-Probe invoke (Tr 'Kapat')); Start-Sleep -Seconds 1
        Chk (-not (Test-WindowVisible)) 'window hidden after "Kapat" (tray)'
        $p = Start-Process -FilePath $appExe -PassThru; $null = $p.Handle
        Chk ($p.WaitForExit(15000)) 'second instance exits by itself within 15 s'
        if ($p.HasExited) { Chk ($p.ExitCode -eq 0) "second instance exit code 0 (was $($p.ExitCode))" }
        Chk (Wait-Until { Test-WindowVisible } 5 250) 'window visible again (raised from the tray)'
        Ev ('foreground is the window: ' + ([E2E.U]::GetForegroundWindow() -eq (Get-AppWindow)) + ' (informational: Windows may refuse focus stealing)')
        [void](Invoke-Probe invoke (Tr 'Simge')); Start-Sleep -Seconds 1
        Chk (Test-WindowMinimized) 'window minimized'
        $p3 = Start-Process -FilePath $appExe -PassThru; $null = $p3.Handle
        [void]$p3.WaitForExit(15000)
        Chk (Wait-Until { (Test-WindowVisible) -and -not (Test-WindowMinimized) } 5 250) 'window restored from minimized by the third start'
        Chk ((Select-LogSince $startMarks ' starting$').Count -eq 0) 'no new " starting" log line (no second app instance)'
    } $Only $Skip $false

    Invoke-Step 'second-tray' {
        Ensure-App
        $m = Get-LogMark
        [void](Invoke-Probe invoke (Tr 'Kapat')); Start-Sleep -Seconds 1
        Chk (-not (Test-WindowVisible)) 'window hidden (tray) before the --tray start'
        $p = Start-Process -FilePath $appExe -ArgumentList '--tray' -PassThru; $null = $p.Handle
        Chk ($p.WaitForExit(15000)) '--tray second instance exits by itself'
        if ($p.HasExited) { Chk ($p.ExitCode -eq 0) "exit code 0 (was $($p.ExitCode))" }
        Start-Sleep -Seconds 1
        Chk (-not (Test-WindowVisible)) 'window stays hidden (silent)'
        Chk ((Select-LogSince $m ' starting$').Count -eq 0) 'no new " starting" log line'
        # bring the window back for the next steps
        $p2 = Start-Process -FilePath $appExe -PassThru; [void]$p2.WaitForExit(15000)
        [void](Wait-Until { Test-WindowVisible } 5 250)
    } $Only $Skip $false

    Invoke-Step 'pause-resume' {
        Ensure-App
        Page 'Durum'
        $m = Get-LogMark
        $rc = Invoke-Probe invoke (Tr 'Duraklat')
        Chk ($rc -eq 0) "pause button pressed (probe rc $rc)"
        Chk (Wait-Log $m '\[app\] paused' 10) 'log "paused"'
        Start-Sleep -Seconds 1
        Chk (((Get-UiDump) -match (Tr 'Duraklat\u0131ld\u0131'))) 'status text says paused'
        $rc2 = Invoke-Probe invoke (Tr 'Duraklat')
        Ev "second press of the pause button: probe rc $rc2 (4 = no such button any more)"
        Start-Sleep -Seconds 2
        Chk ((Select-LogSince $m '\[app\] paused$').Count -eq 1) 'exactly one "paused" line'
        $m2 = Get-LogMark
        $rc3 = Invoke-Probe invoke (Tr 'Devam')
        Chk ($rc3 -eq 0) "resume button pressed (probe rc $rc3)"
        Chk (Wait-Log $m2 '\[app\] resumed' 10) 'log "resumed"'
        Chk (Wait-Log $m2 'decision: preset \d+ \(\d+/\d+\) reason=resume' 60) 'decision with reason=resume'
        Get-LogSince $m | Where-Object { $_ -match 'pause|resum|scan:|decision' } | ForEach-Object { Ev "log: $_" }
    } $Only $Skip $false

    Invoke-Step 'settings-paused' {
        Ensure-App
        if ((Get-IniInt 'PaymentProtection') -ne 0) { Skip-Step 'payment protection is on in the ini (the app was started before this step); switching it off needs a confirmation box' }
        Page 'Durum'
        $m = Get-LogMark
        [void](Invoke-Probe invoke (Tr 'Duraklat'))
        Chk (Wait-Log $m '\[app\] paused' 10) 'paused'
        Page 'Ayarlar'
        $m2 = Get-LogMark
        $rc = Invoke-Probe invoke (Tr '\u00d6deme korumas')
        Chk ($rc -eq 0) "payment protection toggle pressed (probe rc $rc)"
        Chk (Wait-Log $m2 'payment protection on' 10) 'log "payment protection on"'
        Chk (Wait-Log $m2 'settings changed while paused: applied on resume' 10) 'log "settings changed while paused: applied on resume"'
        Start-Sleep -Seconds 4
        Chk ((Select-LogSince $m2 'starting engine|scan:').Count -eq 0) 'no engine start and no scan while paused'
        Page 'Durum'
        Chk (((Get-UiDump) -match 'Devam et')) 'window still shows the resume button (paused)'
        Chk ((Get-IniInt 'PaymentProtection') -eq 1) 'ini now has PaymentProtection=1'
        $m3 = Get-LogMark
        [void](Invoke-Probe invoke (Tr 'Devam'))
        Chk (Wait-Log $m3 'decision: preset \d+ \(\d+/\d+\) reason=resume' 60) 'resume reaches a decision'
        $line = @(Select-LogSince $m3 'starting engine: preset')
        if ($line.Count -gt 0) { Chk ($line[0] -notmatch '--no-payment-exclude') 'the engine started after resume has payment protection (no --no-payment-exclude)'; Ev "log: $($line[0])" }
        else { Chk $false 'an engine start after resume was logged' }
    } $Only $Skip $false

    Invoke-Step 'autostart' {
        Ensure-App
        $had = [bool](Get-LogonTask)
        Ev "logon task before: $(Get-TaskDesc)"
        $m = Get-LogMark
        Page 'Ayarlar'
        $rc = Invoke-Probe invoke 'Windows a'
        Chk ($rc -eq 0) "autostart toggle pressed (probe rc $rc)"
        Chk (Wait-Until { [bool](Get-LogonTask) -ne $had } 20 500) 'logon task state flipped within 20 s'
        Start-Sleep -Seconds 2
        if (Get-LogonTask) {
            $exe = ((Get-LogonTask).Actions | Select-Object -First 1).Execute
            Chk ($exe.Trim('"') -ieq $PfExe) "task runs the Program Files copy ($exe)"
            Chk (Test-Path $PfExe) 'Program Files copy exists'
            Ev ('Program Files folder ACL: ' + ((& "$env:SystemRoot\System32\icacls.exe" $PfDir 2>&1 | Where-Object { $_ }) -join ' | '))
            Chk (-not (Test-Path (Join-Path $DataDir 'autostart.xml'))) 'no task XML left in the data folder'
        }
        $rc = Invoke-Probe invoke 'Windows a'
        Chk ($rc -eq 0) "autostart toggled back (probe rc $rc)"
        Chk (Wait-Until { [bool](Get-LogonTask) -eq $had } 20 500) 'logon task state back to the start within 20 s'
        Start-Sleep -Seconds 2
        Ev "logon task after: $(Get-TaskDesc)"
        Get-LogSince $m | Where-Object { $_ -match 'autostart' } | ForEach-Object { Ev "log: $_" }
        Chk ((Select-LogSince $m 'autostart: .*(could not|failed|exit code)').Count -eq 0) 'no autostart error in the log'
        Page 'Durum'
    } $Only $Skip $false

    Invoke-Step 'exit' {
        Ensure-App
        $m = Get-LogMark
        Chk (Close-AppByUi) 'app and engine are gone within 25 s of "Cikis"'
        $l = [string[]]@(Get-LogSince $m)
        $i1 = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match 'exit: window hidden, stopping' })
        $i2 = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match '\[app\] exit$' })
        Chk ($i1 -ge 0) 'log "exit: window hidden, stopping"'
        Chk ($i2 -gt $i1 -and $i1 -ge 0) 'log "exit" follows it'
        Chk ((Get-AppProcs).Count -eq 0) 'no TurkishDPI process left (engine included)'
        $l | Where-Object { $_ -match 'exit' } | ForEach-Object { Ev "log: $_" }
    } $Only $Skip $false

    Invoke-Step 'no-driver' {
        [void](Stop-AllApp)
        $nd = Join-Path $run 'nodrv'
        Copy-Package $pkg[$mainArch] $nd -NoDriver
        Chk (-not (Test-Path (Join-Path $nd 'WinDivert64.sys'))) 'test copy has no WinDivert64.sys'
        $statsBefore = (Select-String -Path $IniFile -Pattern '^e\d+=' -ErrorAction SilentlyContinue | ForEach-Object { $_.Line }) -join ';'
        $taskBefore = Get-TaskDesc
        $m = Get-LogMark
        $p = Start-Process -FilePath (Join-Path $nd 'TurkishDPI.exe') -PassThru -WorkingDirectory $nd
        [void](Wait-Window 20)
        Chk (Wait-Log $m 'driver error|engine did not start' 40) 'the engine failed to start (log)'
        Start-Sleep -Seconds 3
        $l = Get-LogSince $m
        $l | Where-Object { $_ -match 'starting engine|engine did not|driver error|decision' } | ForEach-Object { Ev "log: $_" }
        Chk (@($l | Where-Object { $_ -match 'starting engine' }).Count -eq 1) 'exactly one engine start'
        Chk (@($l | Where-Object { $_ -match 'driver error 2: stopping, no preset is tried or recorded' }).Count -eq 1) 'log "driver error 2: stopping, no preset is tried or recorded"'
        Chk (@($l | Where-Object { $_ -match 'decision: preset' }).Count -eq 0) 'no decision (no preset worked)'
        Chk (((Get-UiDump) -match 'WinDivert64\.sys')) 'window text names WinDivert64.sys'
        $statsAfter = (Select-String -Path $IniFile -Pattern '^e\d+=' -ErrorAction SilentlyContinue | ForEach-Object { $_.Line }) -join ';'
        Chk ($statsBefore -eq $statsAfter) 'learned stats in the ini unchanged'
        Ev "logon task before: $taskBefore ; after: $(Get-TaskDesc) (known issue: a copy without the driver file removes the task; it is restored at the end)"
        Chk (Close-AppByUi) 'app exits by itself'
    } $Only $Skip $false
}
finally {
    Out-Line ''
    Out-Line '== restore'
    $restoreProblems = @(Restore-State $before)
    $after = Save-State (Join-Path $run 'backup-after')
    Show-State $after 'state after the restore'
    $rr = New-Object PSObject -Property @{ Name = 'restore'; Status = $(if ($restoreProblems.Count -eq 0) { 'PASS' } else { 'FAIL' }); Evidence = (New-Object System.Collections.ArrayList); Failed = $false; Seconds = 0; Error = '' }
    if ($restoreProblems.Count -eq 0) { [void]$rr.Evidence.Add('ok: Program Files copy, logon task, ini and the running app are as before') }
    foreach ($pr in $restoreProblems) { [void]$rr.Evidence.Add("FAIL: $pr"); Out-Line "   PROBLEM: $pr" }
    [void]$script:Results.Add($rr)
    $fails = Write-Summary 'e2e' $Json @{ machineBefore = @{ pfVersion = $before.PfVersion; task = $before.TaskDesc } }
    if (-not $KeepWork) { Remove-RunFolder $run $Work }
    Out-Line "result file: $Out"
    $script:FinalFails = $fails
}
if ($script:FinalFails -gt 0) { exit 1 }
exit 0
