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
$AllSteps = @('task-roundtrip', 'update-relabelled', 'update-failure', 'update-installed')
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

# one update attempt of the exe at $ExePath (older build); returns after the new version runs or the wait ran out
function Invoke-UpdateOnce([string]$ExePath, [string]$RelDir) {
    $relExe = Join-Path $RelDir 'TurkishDPI.exe'
    $relHash = Get-FileSha $relExe
    $relVer = Get-FileVer $relExe
    $startVer = Get-FileVer $ExePath
    $dir = Split-Path $ExePath
    Ev "start exe: version $startVer ; release exe: version $relVer sha256 $relHash"
    Chk (([version]$startVer) -lt ([version]$relVer)) "the test build ($startVer) is older than the release ($relVer)"
    $pfBeforeVer = Get-FileVer $PfExe
    $taskBefore = Get-TaskDesc
    [void](Stop-AllApp)
    $r = Start-AppAndWait $ExePath @() 20 60
    Chk (-not $r.Exited) 'the test build keeps running (it did not just raise another instance)'
    Chk $r.Window 'window of the test build appeared'
    Chk $r.Decision 'first decision (protection active before the update)'
    $old = $r.Proc
    Chk (Wait-Log $r.Mark 'update available' 90) 'log "update available" within 90 s (GitHub reachable?)'
    Start-Sleep -Seconds 2
    $clicked = $false
    for ($i = 0; $i -lt 20 -and -not $clicked; $i++) {
        [void](Press (Tr 'Durum'))
        if ((Press 'Yeni s') -eq 0) { $clicked = $true } else { Start-Sleep -Seconds 2 }
    }
    Chk $clicked 'update banner pressed ("Yeni surum hazir")'
    if (-not $clicked) { return }
    $script:newProc = $null
    $okSwap = Wait-Until {
        $script:newProc = @(Get-OurApps | Where-Object { $_.ProcessId -ne $old.Id -and $_.ExecutablePath -ieq $ExePath })[0]
        ($old.HasExited -and $script:newProc)
    } 90 500
    $new = $script:newProc
    Chk $okSwap 'the old process exited and a new one runs from the same path (within 90 s)'
    Ev "old pid $($old.Id) exited: $($old.HasExited) ; new pid: $(if ($new) { $new.ProcessId })"
    if ($new) { $script:ExpectPid = [int]$new.ProcessId }
    Chk ((Get-FileSha $ExePath) -eq $relHash) 'exe is byte-identical to the published release exe'
    Chk ((Get-FileVer $ExePath) -eq $relVer) "exe file version is $relVer"
    Chk (Wait-Log $r.Mark 'update: installing' 5) 'log "update: installing"'
    Chk (Wait-Log $r.Mark 'update: .* is in place, restarting' 5) 'log "update: ... is in place, restarting"'
    Chk (Wait-Log $r.Mark 'update: new version started' 10) 'log "update: new version started"'
    $startPat = "TurkishDPI $([regex]::Escape($relVer)) starting"
    Chk (Wait-Log $r.Mark $startPat 30) "the new version logs ""TurkishDPI $relVer starting"""
    # protection active again: a decision logged AFTER the new version's own "starting" line (not the old process's)
    $dec = Wait-Until {
        $l = [string[]]@(Get-LogSince $r.Mark)
        $i = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match $startPat })
        ($i -ge 0) -and (@($l[($i + 1)..($l.Length - 1)] | Where-Object { $_ -match 'decision: preset \d+ \(\d+/\d+\)' }).Count -gt 0)
    } 60 500
    Chk $dec 'decision line after the new version''s "starting" line (new version rescans)'
    Chk ((@(Get-AppProcs | Where-Object { $_.CommandLine -match '--engine' })).Count -ge 1) 'engine child process runs after the update'
    # texts
    foreach ($t in $TextFiles) {
        $rt = Join-Path $RelDir $t
        if (-not (Test-Path -LiteralPath $rt)) { continue }
        Chk ((Get-FileSha (Join-Path $dir $t)) -eq (Get-FileSha $rt)) "$t is identical to the release"
    }
    $b = $null
    try { $b = [IO.File]::ReadAllBytes((Join-Path $dir 'BENIOKU.txt')) } catch { }
    if ($b) { Chk ($b.Length -ge 3 -and $b[0] -eq 0xEF -and $b[1] -eq 0xBB -and $b[2] -eq 0xBF) 'BENIOKU.txt starts with the UTF-8 BOM' }
    # leftovers are removed by the new version about 20 s after its start
    Ev ('files right after: ' + ((Get-ChildItem -LiteralPath $dir | ForEach-Object { $_.Name }) -join ', '))
    $clean = Wait-Until { @(Get-ChildItem -LiteralPath $dir -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '\.\d+\.old$|\.upd-new$' }).Count -eq 0 } 45 1000
    Chk $clean 'no "<name>.<tick>.old" / ".upd-new" file left after 45 s'
    Ev ('files after: ' + ((Get-ChildItem -LiteralPath $dir | ForEach-Object { $_.Name }) -join ', '))
    # task and installed copy
    Chk ((Get-TaskDesc) -eq $taskBefore) "logon task unchanged ($taskBefore)"
    $pfAfterVer = Get-FileVer $PfExe
    if ($pfBeforeVer -and $pfAfterVer) { Chk (([version]$pfAfterVer) -ge ([version]$pfBeforeVer)) "Program Files copy not downgraded ($pfBeforeVer -> $pfAfterVer)" }
    Get-LogSince $r.Mark | Where-Object { $_ -match 'update|starting$|decision|autostart' } | ForEach-Object { Ev "log: $_" }
    Chk (Close-AppByUi) 'the new version exits through its window'
}

$finished = $false
try {
    $needPrepare = @($AllSteps | Where-Object { $_ -ne 'task-roundtrip' -and ($_ -ne 'update-installed' -or $Installed) -and (Test-Selected $_ $Only $Skip) }).Count -gt 0
    Invoke-Step 'task-roundtrip' { Invoke-TaskRoundtrip $before } $Only $Skip $false $needPrepare
    if ($needPrepare) {
        Invoke-Step 'prepare' {
            $before.Touched = $true
            Chk (Stop-AllApp) 'the installed app and its engine are stopped'
            Save-Ini $before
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
        $r = Start-AppAndWait $exe @() 20 60
        Chk (-not $r.Exited) 'the test build keeps running'
        Chk $r.Window 'window of the test build appeared'
        Chk (Wait-Log $r.Mark 'update available' 90) 'log "update available"'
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
            Chk (Wait-Log $m 'update: failed \(' 90) 'log "update: failed (...)"'
            Start-Sleep -Seconds 2
            Select-LogSince $m 'update' | ForEach-Object { Ev "log: $_" }
            Chk (-not $r.Proc.HasExited) 'the same app process is still running'
            Chk (Test-WindowVisible) 'window still visible'
            Chk (((Get-UiDump) -match (Tr 'G\u00fcncelleme yap\u0131lamad\u0131'))) 'banner says "Guncelleme yapilamadi"'
            Chk ((Select-LogSince $m 'update: new version started|is in place, restarting').Count -eq 0) 'no restart was attempted'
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
    $finished = $true
}
finally {
    $script:ExitCode = Complete-Run $before 'e2e_update' $Json $Work $finished ([bool]$KeepWork) @{ machineBefore = @{ pfVersion = $before.PfVersion; task = $before.TaskDesc } }
    Out-Line "result file: $Out"
}
exit $script:ExitCode
