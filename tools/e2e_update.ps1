<#
.SYNOPSIS
  Elevated test of the real one-click update: an older-labelled build updates
  itself to the latest PUBLISHED release, the way users do it.

.DESCRIPTION
  Steps (select with -Only / -Skip):
    task-roundtrip      BEFORE anything is stopped: the logon task is re-created from its exported XML
                        under a throwaway name (the restore's method) and compared; failure = exit 2
    update-relabelled   a build labelled with an older version (make VERSION=1.9.9)
                        runs from a test folder, sees the banner, "Guncelle" is pressed;
                        then it is checked that
                          * the old process exited and a new one runs from the same path
                          * the exe is byte-identical to the published release exe and has
                            its version
                          * the licence / read-me texts match the release (BENIOKU.txt with BOM)
                          * the leftover "<name>.<tick>.old" / ".upd-new" files are removed
                            by the next start (about 20 s later)
                          * the logon task is unchanged, the Program Files copy not downgraded
                          * the protection is active afterwards (decision line + engine child)
    update-failure      the forced failure: the exe is held open WITHOUT delete sharing, so
                        the updater cannot move it aside; the app must keep running (same
                        process), show the "Guncelleme yapilamadi" banner, log
                        "update: failed (...)" and leave the exe unchanged
    update-installed    (only with -Installed -OldPackage) the installed Program Files copy is
                        replaced by an older release, updates itself and is restored afterwards
    switch-autoupdate   the "Otomatik guncelle" switch is invoked through UI Automation (what a click,
                        Space or Enter do) and the ini read back: AutoUpdate 1 -> 0 -> 1
    update-auto         AutoUpdate=1, window closed to the tray, NO click: the relabelled build checks,
                        downloads, verifies and stages the release by itself ("downloaded, verified and
                        staged"); while the user is there it only waits ("waiting: the user is
                        present"); then the script LOCKS THE WORKSTATION (LockWorkStation - log on
                        again afterwards) and the install must follow about a minute later ("nobody at
                        the screen for a minute, installing"); the new process runs with --tray and
                        shows no window
    update-staged-start (needs -NewBuild: a build labelled 9.9.9) a staged update is written into the
                        admin-only stage folder; the 1.9.9 build installs it at start, BEFORE its engine
                        starts, and 9.9.9 confirms; the stage is emptied
    update-windivert    (needs -NewBuild) as update-staged-start, but the folder's WinDivert.dll differs
                        (one byte appended): the update replaces it with the package's file; the
                        moved-aside "WinDivert.dll.<n>.old" is removed by the next start
    update-rollback     a release that never confirms its start: the published release when it is older
                        than 2.1.0 (it does not know --ready-event / --instance-mutex: it finds the
                        inherited instance lock held and exits at once) is staged and installed by the
                        1.9.9 build; the build sees "exited before confirming", puts its own files
                        back, keeps running with protection, blocks the tag at once
                        (UpdateFailedTag, UpdateFailedCount=2) and shows "... açılmadı; eski sürüme
                        dönüldü". (A release that is only slow: one strike, retried at the next start,
                        UpdateFailedCount=1 - see the manual steps in the report.)

  Which outcome the click/automatic scenarios expect: a published release >= 2.1.0 confirms its start
  (the update succeeds); an older one (2.0.2) cannot, so those scenarios check the rollback instead.

  Prerequisites
    * elevated PowerShell 5.1+ (refuses otherwise, never elevates itself)
    * internet access to github.com (the app downloads the release itself)
    * -Build: folder with the relabelled build: TurkishDPI.exe + WinDivert.dll +
      WinDivert64.sys (build it with `make VERSION=1.9.9 OUT=build\v64`, copy the WinDivert
      files next to it). The label must be OLDER than the latest release.
    * the release package for byte comparison: -Release <folder of the extracted zip>, or
      -Fetch to download the latest release zip (checked against SHA256SUMS.txt) into the
      run folder. Use the same architecture as -Build.
    * a PREBUILT uia_probe.exe (build\uia_probe.exe or -Probe); nothing is compiled here

  Safety of the backup: the run folder (-Work, default %ProgramData%\TurkishDPI-e2e) is created
  by the script with a protected DACL (SYSTEM + Administrators, owner Administrators, no
  inheritance); an existing folder with another owner/ACL or a link is refused. Backups
  (Program Files files, ini, task XML), the copies of the builds and of the probe and a
  manifest with their SHA-256 live there; every backup file is hash-checked before it is
  copied back (to a temporary name, verified, then renamed). The run folder is kept when the
  restore reported a problem or the run was interrupted; finish later with -RestoreFrom <folder>.
  Only TurkishDPI processes running the Program Files exe or an exe inside the run folder are
  ever stopped; --ui-preview windows and other checkouts are never touched.

  What it changes (restored in a finally block)
    * the same as tools\e2e.ps1: stops the running app, runs copies from a run folder
      under -Work, backs up and restores the Program Files copy, the logon task (exported
      XML) and the data-folder ini, starts the app that was running again
    * the updated copy is a test copy in the run folder (deleted at the end); with
      -Installed the Program Files exe is replaced by -OldPackage and restored from the
      backup afterwards
    * never touches antivirus settings; deletes only the run folder it created

  Exit codes: 0 all good, 1 a step failed or the restore did not match, 2 prerequisites.

.PARAMETER Build        folder with the relabelled (older) build
.PARAMETER Release      folder with the published release package (same architecture)
.PARAMETER Fetch        download the latest release instead of -Release
.PARAMETER Arch         x64 (default) or x86: only used with -Fetch to pick the zip
.PARAMETER Installed    also run update-installed
.PARAMETER OldPackage   folder with an OLDER published release package (exe + texts) for -Installed
.PARAMETER NewBuild     folder with a build labelled 9.9.9 (make VERSION=9.9.9) + WinDivert files, for
                        update-staged-start and update-windivert
.PARAMETER IdleWaitMin  update-auto: how long to wait for the staging (default 20 minutes)
.PARAMETER RestoreFrom  finish a restore from a kept run folder
.PARAMETER Out  result file (default: a new file under %TEMP%\TurkishDPI-e2e-results; log excerpts only, ids masked)
.PARAMETER Probe, Work, Out, Only, Skip, DryRun, KeepWork   as in tools\e2e.ps1

.EXAMPLE
  make VERSION=1.9.9 OUT=build/v64          # then copy WinDivert.dll / WinDivert64.sys next to it
  .\tools\e2e_update.ps1 -Build build\v64 -Fetch -DryRun
  .\tools\e2e_update.ps1 -Build build\v64 -Fetch
#>
param(
    [string]$Build = '',
    [string]$Release = '',
    [switch]$Fetch,
    [ValidateSet('x64', 'x86')][string]$Arch = 'x64',
    [switch]$Installed,
    [string]$OldPackage = '',
    [string]$NewBuild = '',
    [int]$IdleWaitMin = 20,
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
$Only = Split-List $Only; $Skip = Split-List $Skip
$AllSteps = @('task-roundtrip', 'update-relabelled', 'update-failure', 'update-installed', 'switch-autoupdate', 'update-auto',
              'update-staged-start', 'update-windivert', 'update-rollback')
Assert-StepNames $Only $AllSteps '-Only'
Assert-StepNames $Skip $AllSteps '-Skip'

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
if (-not $Work) { $Work = Join-Path $env:ProgramData 'TurkishDPI-e2e' }
$run = Join-Path $Work "run-upd-$stamp"
if ($RestoreFrom) { exit (Invoke-RestoreFromFolder $RestoreFrom $Work ([bool]$DryRun)) }
try { if ($Out) { $Out = Resolve-OutFile $Out } } catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 }
$TextFiles = @('BENIOKU.txt', 'LICENSE', 'NOTICE', 'THIRD_PARTY_LICENSES.txt', 'WinDivert-LICENSE.txt')

# ---------- prerequisites ----------
$problems = @()
if (-not $Build) { $problems += '-Build is required (folder with the relabelled build)' }
elseif (-not (Test-Path -LiteralPath (Join-Path $Build 'TurkishDPI.exe'))) { $problems += "no TurkishDPI.exe in $Build" }
else {
    foreach ($f in 'WinDivert.dll', 'WinDivert64.sys') { if (-not (Test-Path -LiteralPath (Join-Path $Build $f))) { $problems += "$f missing in $Build (copy it from the release zip)" } }
}
if (-not $Release -and -not $Fetch) { $problems += 'give -Release <folder> or -Fetch' }
elseif ($Release -and -not (Test-Path -LiteralPath (Join-Path $Release 'TurkishDPI.exe'))) { $problems += "no TurkishDPI.exe in $Release" }
if ($Installed -and $Arch -eq 'x86') { $problems += '-Installed works on the 64-bit installed copy: use -Arch x64' }
if ($Installed -and (-not $OldPackage -or -not (Test-Path -LiteralPath (Join-Path $OldPackage 'TurkishDPI.exe')))) { $problems += '-Installed needs -OldPackage <folder with an older release>' }
if ($NewBuild -and -not (Test-Path -LiteralPath (Join-Path $NewBuild 'TurkishDPI.exe'))) { $problems += "no TurkishDPI.exe in $NewBuild" }
elseif ($NewBuild -and (Get-FileVer (Join-Path $NewBuild 'TurkishDPI.exe')) -ne '9.9.9') { $problems += "-NewBuild must be labelled 9.9.9 (make VERSION=9.9.9)" }
$probeSrc = Find-Probe $Probe $Repo
if (-not $probeSrc) { $problems += 'a prebuilt uia_probe.exe is required (nothing is built by this script): see tools\README.md, or pass -Probe' }
if (-not (Test-Path -LiteralPath $DataDir)) { $problems += "$DataDir does not exist: start the installed app once" }

if ($DryRun) {
    Write-Host '== e2e_update dry run (nothing is stopped, started or downloaded)'
    Assert-Elevated $true
    Write-Host "build (relabelled): $Build  version $(if ($Build) { Get-FileVer (Join-Path $Build 'TurkishDPI.exe') })"
    Write-Host "release package: $(if ($Fetch) { '(will be fetched: latest release, ' + $Arch + ')' } elseif ($Release) { $Release + '  version ' + (Get-FileVer (Join-Path $Release 'TurkishDPI.exe')) } else { '(missing)' })"
    Write-Host "probe: $probeSrc"
    Write-Host "work: $Work (protected run folder $run)"
    Write-Host "result: $(if ($Out) { $Out + ' (+ .json)' } else { '<your TEMP>\TurkishDPI-e2e-results\e2e-update-<time>-<random>.txt (+ .json)' })"
    Write-DryState
    Write-Host 'planned steps:'
    foreach ($s in $AllSteps) {
        $sel = Test-Selected $s $Only $Skip
        if ($s -eq 'update-installed' -and -not $Installed) { $sel = $false }
        Write-Host ("   {0,-18} {1}" -f $s, $(if ($sel) { 'will run' } else { 'not selected' }))
    }
    Write-Host 'then: restore (Program Files copy, logon task, ini, running app) and result files'
    if ($problems.Count -gt 0) { Write-Host 'PREREQUISITE PROBLEMS:'; $problems | ForEach-Object { Write-Host "   $_" }; exit 2 }
    Write-Host 'prerequisites: OK'
    exit 0
}

Assert-Elevated $false
if ($problems.Count -gt 0) { $problems | ForEach-Object { Write-Host "ERROR: $_" }; exit 2 }
if (-not $Out) { try { $Out = New-ResultFile "e2e-update-$stamp" } catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 } }
$Json = [IO.Path]::ChangeExtension($Out, '.json')
Assert-NoForeignProcs

# ---------- protected run folder, copies, snapshot: nothing is stopped before all of it is verified ----------
$whyWork = Test-WorkLocation $Work
if ($whyWork) { Write-Host "ERROR: -Work: $whyWork"; exit 2 }
try {
    Get-ProtectedDir $Work
    $Work = Get-LongPath $Work
    $run = Join-Path $Work "run-upd-$stamp"
    New-ProtectedDir $run
    $script:RunRoot = $run
    $script:ProbeExe = Copy-Probe $probeSrc $run
    $buildDir = Join-Path $run 'build'; $buildSha = Copy-Package $Build $buildDir
    $relDir = $null
    if ($Release) { $relDir = Join-Path $run 'release'; [void](Copy-Package $Release $relDir) }
    $oldDir = $null
    if ($Installed) { $oldDir = Join-Path $run 'old'; [void](Copy-Package $OldPackage $oldDir) }
    $newDir = $null
    if ($NewBuild) { $newDir = Join-Path $run 'new999'; [void](Copy-Package $NewBuild $newDir) }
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
Set-Content -LiteralPath $Out -Value "== TurkishDPI e2e update $(Get-Date -Format s)" -Encoding UTF8
Out-Line "protected run folder: $run ; probe copy sha256 $(Get-FileSha $script:ProbeExe) ; relabelled build copy sha256 $buildSha"
Show-State $before 'state before the test'

# Does the version in $Dir confirm its start to the version that updated it (--ready-event, 2.1.0 and later)?
function Test-Confirms([string]$Exe) { return (([version](Get-FileVer $Exe)) -ge [version]'2.1.0') }

# After an install started at $r.Mark by process $old from $ExePath, check the outcome:
#   $NewExe confirms  -> the old process exited, a new one runs from the same path, the exe is $NewExe's
#                        bytes, protection is active again, the texts match, leftovers vanish, task and
#                        Program Files copy are not downgraded
#   it does not       -> after the 30 s bound the old process ended it, put its own files back, runs on with
#                        protection, remembers the tag and says so in the banner
# $Quiet: the new process must have started with --tray and shown no window (automatic install).
function Test-UpdateOutcome($r, $old, [string]$ExePath, [string]$NewDir, [string]$OrigHash, [bool]$Quiet, [string]$Tag) {
    $newExe = Join-Path $NewDir 'TurkishDPI.exe'
    $newHash = Get-FileSha $newExe
    $newVer = Get-FileVer $newExe
    $dir = Split-Path $ExePath
    $pfBeforeVer = Get-FileVer $PfExe
    $taskBefore = Get-TaskDesc
    Chk (Wait-Log $r.Mark 'update: installing ' 600) 'log "update: installing ..."'
    Chk (Wait-Log $r.Mark 'update: .* started \(pid \d+\), waiting for its confirmation' 30) 'log "... started (pid N), waiting for its confirmation"'
    if (Test-Confirms $newExe) {
        $script:newProc = $null
        $okSwap = Wait-Until {
            $script:newProc = @(Get-OurApps | Where-Object { $_.ProcessId -ne $old.Id -and $_.ExecutablePath -ieq $ExePath })[0]
            ($old.HasExited -and $script:newProc)
        } 90 500
        $new = $script:newProc
        Chk $okSwap 'the old process exited and a new one runs from the same path (within 90 s)'
        Chk (Wait-Log $r.Mark 'update: .* confirmed its start' 40) 'log "update: ... confirmed its start" (old process)'
        Chk (Wait-Log $r.Mark 'update: start confirmed to the previous version' 40) 'log "update: start confirmed to the previous version" (new process)'
        Chk (Wait-Log $r.Mark 'update: started by version ' 40) 'log "update: started by version X (confirming)"'
        if ($new) {
            $script:ExpectPid = [int]$new.ProcessId
            if ($Quiet) {
                Chk ([string]$new.CommandLine -match '--tray') 'automatic install: the new process runs with --tray'
                Start-Sleep -Seconds 3
                Chk (-not (Test-WindowVisible)) 'automatic install: no window appeared'
            }
        }
        Chk ((Get-FileSha $ExePath) -eq $newHash) 'exe is byte-identical to the installed version'
        Chk ((Get-FileVer $ExePath) -eq $newVer) "exe file version is $newVer"
        $startPat = "TurkishDPI $([regex]::Escape($newVer)) starting"
        Chk (Wait-Log $r.Mark $startPat 30) "the new version logs ""TurkishDPI $newVer starting"""
        $dec = Wait-Until {
            $l = [string[]]@(Get-LogSince $r.Mark)
            $i = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match $startPat })
            ($i -ge 0) -and (@($l[($i + 1)..($l.Length - 1)] | Where-Object { $_ -match 'decision: preset \d+ \(\d+/\d+\)' }).Count -gt 0)
        } 90 500
        Chk $dec 'decision line after the new version''s "starting" line (protection active again)'
        Chk ((@(Get-AppProcs | Where-Object { $_.CommandLine -match '--engine' })).Count -ge 1) 'engine child process runs after the update'
        foreach ($t in $TextFiles) {
            $rt = Join-Path $NewDir $t
            if (-not (Test-Path -LiteralPath $rt)) { continue }
            Chk ((Get-FileSha (Join-Path $dir $t)) -eq (Get-FileSha $rt)) "$t is identical to the package"
        }
        foreach ($w in 'WinDivert.dll', 'WinDivert64.sys') {
            $rw = Join-Path $NewDir $w
            if (Test-Path -LiteralPath $rw) { Chk ((Get-FileSha (Join-Path $dir $w)) -eq (Get-FileSha $rw)) "$w is the package's" }
        }
        Ev ('files right after: ' + ((Get-ChildItem -LiteralPath $dir | ForEach-Object { $_.Name }) -join ', '))
        $clean = Wait-Until { @(Get-ChildItem -LiteralPath $dir -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '\.\d+\.old$|\.upd-new$' }).Count -eq 0 } 60 1000
        Chk $clean 'no "<name>.<n>.old" / ".upd-new" file left 60 s later'
        Chk (@(Get-ChildItem -LiteralPath $StageDir -File -ErrorAction SilentlyContinue).Count -eq 0) 'stage folder emptied'
        Chk ((Get-TaskDesc) -eq $taskBefore) "logon task unchanged ($taskBefore)"
        $pfAfterVer = Get-FileVer $PfExe
        if ($pfBeforeVer -and $pfAfterVer) { Chk (([version]$pfAfterVer) -ge ([version]$pfBeforeVer)) "Program Files copy not downgraded ($pfBeforeVer -> $pfAfterVer)" }
    } else {
        Ev "the package ($newVer) predates the confirmed hand-over: a rollback is expected"
        Chk (Wait-Log $r.Mark 'update: .* (did not confirm in time|exited before confirming): ending it and rolling back' 120) 'log "... exited before confirming / did not confirm in time: ending it and rolling back" (bound 90 s)'
        Chk (Wait-Log $r.Mark 'update: rolled back to ' 30) 'log "update: rolled back to <old version>"'
        Chk (-not $old.HasExited) 'the old process is still running'
        Chk ((Get-FileSha $ExePath) -eq $OrigHash) 'the exe is the old one again (same SHA-256)'
        Chk (@(Get-OurApps | Where-Object { $_.ProcessId -ne $old.Id }).Count -eq 0) 'the new process was ended (no second app)'
        Chk ((Get-IniString 'UpdateFailedTag') -eq $Tag) "UpdateFailedTag=$Tag in the ini"
        $strikes = Get-IniInt 'UpdateFailedCount' -1
        $early = (Select-LogSince $r.Mark 'exited before confirming').Count -gt 0
        Chk ($strikes -eq $(if ($early) { 2 } else { 1 })) "UpdateFailedCount=$strikes (2 after an early exit, 1 after a timeout)"
        Chk ((@(Get-OurApps)).Count -eq 1) 'exactly one app instance (the instance lock never disappeared)'
        $dec = Wait-Log $r.Mark 'decision: preset \d+ \(\d+/\d+\) reason=update' 120
        Chk $dec 'protection restarted after the rollback (decision reason=update)'
        Chk ((@(Get-AppProcs | Where-Object { $_.CommandLine -match '--engine' })).Count -ge 1) 'engine child process runs again'
        if (-not $Quiet) {   # an automatic install leaves the window closed: the banner is checked when it is open
            $pat = Tr ([regex]::Escape($Tag) + ' açılmadı')
            Chk (Wait-Until { [void](Press (Tr 'Durum')); (Get-UiDump) -match $pat } 15 1000) 'banner: "<tag> acilmadi; eski surume donuldu"'
        }
    }
    Get-LogSince $r.Mark | Where-Object { $_ -match 'update|starting$|decision|autostart|exit' } | ForEach-Object { Ev "log: $_" }
}

# one update attempt in one-click mode (AutoUpdate=0): the banner "Yeni surum hazir" is pressed
function Invoke-UpdateOnce([string]$ExePath, [string]$RelDir) {
    $relExe = Join-Path $RelDir 'TurkishDPI.exe'
    $relVer = Get-FileVer $relExe
    $startVer = Get-FileVer $ExePath
    $origHash = Get-FileSha $ExePath
    Ev "start exe: version $startVer ; release exe: version $relVer sha256 $(Get-FileSha $relExe)"
    Chk (([version]$startVer) -lt ([version]$relVer)) "the test build ($startVer) is older than the release ($relVer)"
    [void](Stop-AllApp)
    Set-IniValue 'AutoUpdate' '0'
    $r = Start-AppAndWait $ExePath @() 20 60
    Chk (-not $r.Exited) 'the test build keeps running (it did not just raise another instance)'
    Chk $r.Window 'window of the test build appeared'
    Chk $r.Decision 'first decision (protection active before the update)'
    $old = $r.Proc
    Chk (Wait-Log $r.Mark 'update: v[\d.]+ available' 300) 'log "update: vX available" (first check 2 min after the decision)'
    Start-Sleep -Seconds 2
    $clicked = $false
    for ($i = 0; $i -lt 20 -and -not $clicked; $i++) {
        [void](Press (Tr 'Durum'))
        if ((Press 'Yeni s') -eq 0) { $clicked = $true } else { Start-Sleep -Seconds 2 }
    }
    Chk $clicked 'update banner pressed ("Yeni surum hazir")'
    if (-not $clicked) { return }
    Chk (Wait-Log $r.Mark 'update: download requested' 10) 'log "update: download requested"'
    Chk (Wait-Log $r.Mark 'update: v[\d.]+ downloaded, verified and staged' 240) 'log "... downloaded, verified and staged"'
    Test-UpdateOutcome $r $old $ExePath $RelDir $origHash $false "v$relVer"
    if (Test-Confirms $relExe) { Chk (Close-AppByUi) 'the new version exits through its window' }
    else { Chk (Close-AppByUi) 'the old version exits through its window' }
}
$finished = $false
try {
    $needPrepare = @($AllSteps | Where-Object { $_ -ne 'task-roundtrip' -and ($_ -ne 'update-installed' -or $Installed) -and (Test-Selected $_ $Only $Skip) }).Count -gt 0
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

    if ($Fetch -and $needPrepare) {
        Invoke-Step 'fetch-release' {
            $rel = Get-LatestRelease (Join-Path $run 'fetched')
            $script:relDir = Join-Path $rel.Dir $Arch
            $script:KnownExes += (Join-Path $script:relDir 'TurkishDPI.exe')
            Ev "release $($rel.Tag): $($script:relDir) version $(Get-FileVer (Join-Path $script:relDir 'TurkishDPI.exe')) sha256 $(Get-FileSha (Join-Path $script:relDir 'TurkishDPI.exe'))"
        } $Only $Skip $false $true
    }

    Invoke-Step 'update-relabelled' {
        $dir = Join-Path $run 'upd'
        [void](Copy-Package $buildDir $dir)
        Invoke-UpdateOnce (Join-Path $dir 'TurkishDPI.exe') $script:relDir
    } $Only $Skip $false

    Invoke-Step 'update-failure' {
        $dir = Join-Path $run 'upd_fail'
        [void](Copy-Package $buildDir $dir)
        $exe = Join-Path $dir 'TurkishDPI.exe'
        $origHash = Get-FileSha $exe
        [void](Stop-AllApp)
        Set-IniValue 'AutoUpdate' '0'
        $r = Start-AppAndWait $exe @() 20 60
        Chk (-not $r.Exited) 'the test build keeps running'
        Chk $r.Window 'window of the test build appeared'
        Chk (Wait-Log $r.Mark 'update: v[\d.]+ available' 300) 'log "update: vX available"'
        Start-Sleep -Seconds 2
        # held open for reading, deletes and renames refused (no FILE_SHARE_DELETE)
        $hold = [IO.File]::Open($exe, 'Open', 'Read', 'Read')
        try {
            $m = Get-LogMark
            $clicked = $false
            for ($i = 0; $i -lt 20 -and -not $clicked; $i++) {
                [void](Press (Tr 'Durum'))
                if ((Press 'Yeni s') -eq 0) { $clicked = $true } else { Start-Sleep -Seconds 2 }
            }
            Chk $clicked 'update banner pressed'
            Chk (Wait-Log $m 'update: failed \(' 300) 'log "update: failed (...)" (after the download)'
            Start-Sleep -Seconds 2
            Select-LogSince $m 'update' | ForEach-Object { Ev "log: $_" }
            Chk (-not $r.Proc.HasExited) 'the same app process is still running'
            Chk (Test-WindowVisible) 'window still visible'
            Chk (((Get-UiDump) -match (Tr 'G\u00fcncelleme kurulamad\u0131'))) 'banner says "Guncelleme kurulamadi" with "Yeniden dene"'
            Chk ((Select-LogSince $m 'started \(pid \d+\), waiting').Count -eq 0) 'no new version was started'
            Chk ((Select-LogSince $m 'explorer|releases').Count -eq 0) 'no browser / releases page'
            Chk (Wait-Log $m 'decision: preset \d+ \(\d+/\d+\) reason=update' 120) 'protection back on (reason=update)'
        } finally { $hold.Dispose() }
        Chk ((Get-FileSha $exe) -eq $origHash) 'exe unchanged (same SHA-256)'
        Ev ('files: ' + ((Get-ChildItem -LiteralPath $dir | ForEach-Object { $_.Name }) -join ', '))
        Chk (@(Get-ChildItem -LiteralPath $dir | Where-Object { $_.Name -match '\.\d+\.old$' }).Count -eq 0) 'no moved-aside ".old" file'
        Chk (Close-AppByUi) 'the app still exits through its window'
    } $Only $Skip $false

    if ($Installed) {
        Invoke-Step 'update-installed' {
            [void](Stop-AllApp)
            Copy-Item -LiteralPath (Join-Path $oldDir 'TurkishDPI.exe') -Destination $PfExe -Force
            foreach ($t in $TextFiles) { $src = Join-Path $oldDir $t; if (Test-Path -LiteralPath $src) { Copy-Item -LiteralPath $src -Destination (Join-Path $PfDir $t) -Force } }
            Ev "installed copy replaced by the old package: version $(Get-FileVer $PfExe) (restored from the verified backup at the end)"
            Invoke-UpdateOnce $PfExe $script:relDir
        } $Only $Skip $false
    }

    Invoke-Step 'switch-autoupdate' {
        # the switch through the UI (UIA Invoke = what Space/Enter/click do), read back from the ini
        $dir = Join-Path $run 'upd_switch'
        [void](Copy-Package $buildDir $dir)
        [void](Stop-AllApp)
        Set-IniValue 'AutoUpdate' '1'
        $r = Start-AppAndWait (Join-Path $dir 'TurkishDPI.exe') @() 20 60
        Chk $r.Window 'window appeared'
        [void](Press (Tr 'Ayarlar')); Start-Sleep -Milliseconds 600
        Chk ((Get-UiDump) -match "CheckBox name='Otomatik g") 'settings page has the "Otomatik guncelle" switch'
        Chk ((Press 'Otomatik g') -eq 0) 'switch invoked (off)'
        Chk (Wait-Until { (Get-IniInt 'AutoUpdate' -1) -eq 0 } 10 250) 'ini AutoUpdate=0 after the click'
        Chk (Wait-Log $r.Mark 'update: automatic updates off' 10) 'log "update: automatic updates off"'
        Chk ((Press 'Otomatik g') -eq 0) 'switch invoked (on)'
        Chk (Wait-Until { (Get-IniInt 'AutoUpdate' -1) -eq 1 } 10 250) 'ini AutoUpdate=1 after the second click'
        Chk (Close-AppByUi) 'the app exits through its window'
    } $Only $Skip $false

    Invoke-Step 'update-auto' {
        $dir = Join-Path $run 'upd_auto'
        [void](Copy-Package $buildDir $dir)
        $exe = Join-Path $dir 'TurkishDPI.exe'
        $origHash = Get-FileSha $exe
        $relVer = Get-FileVer (Join-Path $script:relDir 'TurkishDPI.exe')
        [void](Stop-AllApp)
        Set-IniValue 'AutoUpdate' '1'
        Set-IniValue 'UpdateFailedTag' ''; Set-IniValue 'UpdateFailedCount' ''; Set-IniValue 'UpdateFailedKind' ''
        $r = Start-AppAndWait $exe @() 20 60
        Chk ($r.Window -and $r.Decision) 'the test build runs, protection decided'
        Chk (Hide-AppWindow) 'window closed to the tray (the user is not in it)'
        Chk (Wait-Log $r.Mark 'update: v[\d.]+ downloaded, verified and staged' 420) 'staged by itself (no click): "... downloaded, verified and staged"'
        Ev "SHQueryUserNotificationState = $(Get-QunsState) (5 = accepts notifications)"
        Chk (Wait-Log $r.Mark 'update: moment: waiting: the user is present' 60) 'while the user is there: only waiting'
        Start-Sleep -Seconds 60
        Chk ((Select-LogSince $r.Mark 'update: .*installing').Count -eq 0) 'no install while the user is present (a minute later)'
        Write-Host '   locking the workstation now: log on again once the install has happened (about 1-2 minutes)'
        & (Join-Path $env:SystemRoot 'System32\rundll32.exe') user32.dll,LockWorkStation
        Chk (Wait-Log $r.Mark 'update: nobody at the screen for a minute, installing' 300) 'installed after a minute of locked screen''
        Test-UpdateOutcome $r $r.Proc $exe $script:relDir $origHash $true "v$relVer"
        [void](Stop-AllApp)
    } $Only $Skip $false

    Invoke-Step 'update-staged-start' {
        if (-not $newDir) { Skip-Step 'needs -NewBuild (a build labelled 9.9.9)' }
        $dir = Join-Path $run 'upd_start'
        [void](Copy-Package $buildDir $dir)
        $exe = Join-Path $dir 'TurkishDPI.exe'
        [void](Stop-AllApp)
        Set-IniValue 'AutoUpdate' '1'
        Set-IniValue 'UpdateFailedTag' ''; Set-IniValue 'UpdateFailedCount' ''; Set-IniValue 'UpdateFailedKind' ''
        Chk (New-StagedUpdate $newDir 'v9.9.9') 'staged update v9.9.9 written (admin-only stage folder)'
        $m = Get-LogMark
        $p = Start-Process -FilePath $exe -ArgumentList '--tray' -PassThru -WorkingDirectory $dir
        $r = @{ Proc = $p; Mark = $m }
        Chk (Wait-Log $m 'update: v9\.9\.9 is staged: installed before the engine starts' 30) 'installed at start'
        $l = [string[]]@(Get-LogSince $m)
        $iInst = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match 'is staged: installed before the engine starts' })
        $iEng = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match 'engine|decision' })
        Chk ($iInst -ge 0 -and ($iEng -lt 0 -or $iEng -gt $iInst)) 'before any engine start of the old version'
        Test-UpdateOutcome $r $p $exe $newDir '' $true 'v9.9.9'
        [void](Stop-AllApp)
        Remove-StagedUpdate
    } $Only $Skip $false

    Invoke-Step 'update-windivert' {
        if (-not $newDir) { Skip-Step 'needs -NewBuild (a build labelled 9.9.9)' }
        $dir = Join-Path $run 'upd_wd'
        [void](Copy-Package $buildDir $dir)
        $exe = Join-Path $dir 'TurkishDPI.exe'
        $dll = Join-Path $dir 'WinDivert.dll'
        $f = [IO.File]::Open($dll, 'Append', 'Write'); $f.WriteByte(0); $f.Dispose()   # differs from the package's now
        Chk ((Get-FileSha $dll) -ne (Get-FileSha (Join-Path $newDir 'WinDivert.dll'))) 'the folder''s WinDivert.dll differs'
        [void](Stop-AllApp)
        Set-IniValue 'AutoUpdate' '1'
        Set-IniValue 'UpdateFailedTag' ''; Set-IniValue 'UpdateFailedCount' ''; Set-IniValue 'UpdateFailedKind' ''
        Chk (New-StagedUpdate $newDir 'v9.9.9') 'staged update v9.9.9 written'
        $m = Get-LogMark
        $p = Start-Process -FilePath $exe -ArgumentList '--tray' -PassThru -WorkingDirectory $dir
        Test-UpdateOutcome @{ Proc = $p; Mark = $m } $p $exe $newDir '' $true 'v9.9.9'
        Chk ((Get-FileSha $dll) -eq (Get-FileSha (Join-Path $newDir 'WinDivert.dll'))) 'WinDivert.dll replaced by the package''s'
        [void](Stop-AllApp)
        Remove-StagedUpdate
    } $Only $Skip $false

    Invoke-Step 'update-rollback' {
        $relExe = Join-Path $script:relDir 'TurkishDPI.exe'
        $relVer = Get-FileVer $relExe
        if (Test-Confirms $relExe) { Skip-Step "the published release $relVer confirms its start: no natural rollback (build a 2.0.2-like exe or use an older release)" }
        $dir = Join-Path $run 'upd_rb'
        [void](Copy-Package $buildDir $dir)
        $exe = Join-Path $dir 'TurkishDPI.exe'
        $origHash = Get-FileSha $exe
        [void](Stop-AllApp)
        Set-IniValue 'AutoUpdate' '1'
        Set-IniValue 'UpdateFailedTag' ''; Set-IniValue 'UpdateFailedCount' ''; Set-IniValue 'UpdateFailedKind' ''
        Chk (New-StagedUpdate $script:relDir "v$relVer") "staged update v$relVer (a version without the confirmation)"
        $m = Get-LogMark
        $p = Start-Process -FilePath $exe -ArgumentList '--tray' -PassThru -WorkingDirectory $dir
        Test-UpdateOutcome @{ Proc = $p; Mark = $m } $p $exe $script:relDir $origHash $true "v$relVer"
        Chk (Wait-Log $m 'update: v[\d.]+ is not installed automatically|rolled back to' 5) 'the tag is remembered'
        [void](Stop-AllApp)
        Remove-StagedUpdate
    } $Only $Skip $false
    $finished = $true
}
finally {
    Remove-StagedUpdate
    $script:ExitCode = Complete-Run $before 'e2e_update' $Json $Work $finished ([bool]$KeepWork) @{ machineBefore = @{ pfVersion = $before.PfVersion; task = $before.TaskDesc } }
    Out-Line "result file: $Out"
}
exit $script:ExitCode
