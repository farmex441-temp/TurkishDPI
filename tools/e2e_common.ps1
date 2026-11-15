<#
  Shared helpers of the elevated end-to-end tools (dot-sourced, not run):
    tools\e2e.ps1  tools\e2e_update.ps1  tools\measure.ps1

  Everything here works on the real machine: it finds the app's processes,
  reads the log through a shared handle, drives the window through
  build\uia_probe.exe (native UI Automation, see tests\uia_probe.c), records the
  state of the installed copy (Program Files copy, logon task, data folder ini,
  running app) and restores it. ASCII-only source: Turkish UI words are written
  as \uXXXX escapes and converted by Tr().

  Callers set these script-scope variables before using the helpers:
    $Work   work folder (default under %TEMP%), the run folder is created below it
    $Probe  path of uia_probe.exe
#>

# ---------- constants of the installed app ----------
$script:TaskName = 'TurkishDPI'
$script:PfDir    = Join-Path $(if ($env:ProgramW6432) { $env:ProgramW6432 } else { $env:ProgramFiles }) 'TurkishDPI'
$script:PfExe    = Join-Path $script:PfDir 'TurkishDPI.exe'
$script:DataDir  = Join-Path $env:ProgramData 'TurkishDPI'
$script:LogFile  = Join-Path $script:DataDir 'TurkishDPI.log'
$script:IniFile  = Join-Path $script:DataDir 'TurkishDPI.ini'
$script:WinClass = 'TurkishDPI_main'

if (-not ('E2E.U' -as [type])) {
    Add-Type -Namespace E2E -Name U -MemberDefinition @'
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string c, string t);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern bool WritePrivateProfileStringW(string s, string k, string v, string f);
[DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileIntW(string s, string k, int d, string f);
[DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern uint GetLongPathNameW(string s, System.Text.StringBuilder b, uint n);
'@
}

# "\u0131" escapes in a string -> the characters (keeps this source ASCII)
function Tr([string]$s) {
    return [regex]::Replace($s, '\\u([0-9a-fA-F]{4})', { param($m) [string][char][Convert]::ToInt32($m.Groups[1].Value, 16) })
}

# powershell.exe -File passes -Only a,b as one string: split on commas
function Split-List($v) { return @(@($v) | ForEach-Object { ([string]$_) -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ }) }

# expands 8.3 names (%TEMP% may be a short path): process paths are compared by name later
function Get-LongPath([string]$Path) {
    $sb = New-Object System.Text.StringBuilder 1024
    $n = [E2E.U]::GetLongPathNameW($Path, $sb, 1024)
    if ($n -gt 0 -and $n -lt 1024) { return $sb.ToString() }
    return $Path
}

# ---------- output ----------
$script:OutFile = $null
function Out-Line([string]$s) {
    Write-Host $s
    if ($script:OutFile) { try { Add-Content -Path $script:OutFile -Value $s -Encoding UTF8 } catch { } }
}

function Test-Admin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    return (New-Object Security.Principal.WindowsPrincipal $id).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

# Refuses (exit 2) when not elevated. -DryRun only warns: nothing is stopped or started then.
function Assert-Elevated([bool]$DryRun) {
    if (Test-Admin) { return }
    if ($DryRun) { Out-Line 'NOTE: not elevated - a real run would refuse here (exit code 2).'; return }
    Write-Host 'ERROR: this tool must run in an elevated (Administrator) PowerShell. It never elevates itself.'
    exit 2
}

# ---------- probe (UI Automation) ----------
function Find-Probe([string]$Given, [string]$Repo) {
    if ($Given) { if (Test-Path $Given) { return (Resolve-Path $Given).Path } else { return $null } }
    $c = Join-Path $Repo 'build\uia_probe.exe'
    if (Test-Path $c) { return $c }
    return $null
}

# Builds build\uia_probe.exe with a MinGW gcc found on PATH (or -Gcc); returns the path or $null.
function Build-Probe([string]$Repo, [string]$Gcc) {
    if (-not $Gcc) {
        $g = Get-Command x86_64-w64-mingw32-gcc.exe -ErrorAction SilentlyContinue
        if (-not $g) { $g = Get-Command gcc.exe -ErrorAction SilentlyContinue }
        if (-not $g) { return $null }
        $Gcc = $g.Source
    }
    $out = Join-Path $Repo 'build\uia_probe.exe'
    New-Item -ItemType Directory -Force (Split-Path $out) | Out-Null
    & $Gcc -O1 (Join-Path $Repo 'tests\uia_probe.c') -lole32 -loleaut32 -luuid -o $out 2>&1 | Out-Null
    if (Test-Path $out) { return $out }
    return $null
}

# runs the probe, returns its exit code; output lines in $script:ProbeOut (decoded as UTF-8)
function Invoke-Probe {
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }
    $script:ProbeOut = @(& $script:Probe @args 2>&1 | ForEach-Object { "$_" })
    $rc = $LASTEXITCODE
    $ErrorActionPreference = $old
    return $rc
}
function Get-UiDump { [void](Invoke-Probe dump); return ($script:ProbeOut -join "`n") }

# ---------- window ----------
function Get-AppWindow { return [E2E.U]::FindWindowW($script:WinClass, $null) }
function Test-WindowVisible { $h = Get-AppWindow; return ($h -ne [IntPtr]::Zero -and [E2E.U]::IsWindowVisible($h)) }
function Test-WindowMinimized { $h = Get-AppWindow; return ($h -ne [IntPtr]::Zero -and [E2E.U]::IsIconic($h)) }

function Wait-Until([scriptblock]$Cond, [double]$Sec, [int]$PollMs = 250) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($true) {
        if (& $Cond) { return $true }
        if ($sw.Elapsed.TotalSeconds -ge $Sec) { return $false }
        Start-Sleep -Milliseconds $PollMs
    }
}
function Wait-Window([double]$Sec) { return (Wait-Until { (Get-AppWindow) -ne [IntPtr]::Zero } $Sec 250) }

# ---------- log (byte offsets: a rotation or a half-written line cannot shift them) ----------
function Get-LogMark { try { return (Get-Item $script:LogFile -ErrorAction Stop).Length } catch { return 0 } }
function Get-LogSince([long]$Mark) {
    try {
        $fs = [IO.File]::Open($script:LogFile, 'Open', 'Read', 'ReadWrite')
        try {
            if ($fs.Length -lt $Mark) { $Mark = 0 }   # rotated: read the new file from its start
            [void]$fs.Seek($Mark, 'Begin')
            $sr = New-Object IO.StreamReader($fs, [Text.Encoding]::UTF8)
            $t = $sr.ReadToEnd()
        } finally { $fs.Dispose() }
        return @($t -split "`r?`n" | Where-Object { $_ })
    } catch { return @() }
}
function Select-LogSince([long]$Mark, [string]$Pattern) { return @(Get-LogSince $Mark | Where-Object { $_ -match $Pattern }) }
function Wait-Log([long]$Mark, [string]$Pattern, [double]$Sec, [int]$PollMs = 200) {
    return (Wait-Until { (Select-LogSince $Mark $Pattern).Count -gt 0 } $Sec $PollMs)
}
function Get-LogTime([string]$Line) {
    if ($Line -match '^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)') { return [datetime]::ParseExact($Matches[1], 'yyyy-MM-dd HH:mm:ss', $null) }
    return $null
}
# the argument line of the last "starting engine: preset 0:" in the log (and the rotated .old), or $null
function Get-Preset0Args {
    foreach ($f in $script:LogFile, ($script:LogFile + '.old')) {
        if (-not (Test-Path $f -ErrorAction SilentlyContinue)) { continue }
        $m = @(Select-String -Path $f -Pattern 'starting engine: preset 0: (.*)$' -ErrorAction SilentlyContinue | Select-Object -Last 1)
        if ($m.Count -gt 0) { return $m[0].Matches[0].Groups[1].Value.Trim() }
    }
    return $null
}

# ---------- ini (Win32 profile API: the file's encoding is never changed) ----------
function Get-IniInt([string]$Key, [int]$Default = -1) {
    $v = [long][E2E.U]::GetPrivateProfileIntW('TurkishDPI', $Key, $Default, $script:IniFile)   # unsigned: -1 comes back as 4294967295
    if ($v -gt [int]::MaxValue) { return -1 }
    return [int]$v
}
function Set-IniValue([string]$Key, [string]$Value) { [void][E2E.U]::WritePrivateProfileStringW('TurkishDPI', $Key, $Value, $script:IniFile) }

# ---------- processes ----------
function Get-AppProcs { return @(Get-CimInstance Win32_Process -Filter "Name='TurkishDPI.exe'" -ErrorAction SilentlyContinue) }
# The app first, then whatever is left (its engine): killing the engine first
# would make the app start a new one that is orphaned when the app is killed.
function Stop-AllApp {
    foreach ($p in (Get-AppProcs | Where-Object { $_.CommandLine -notmatch '--engine' })) {
        Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue
    }
    Start-Sleep -Seconds 2
    foreach ($p in (Get-AppProcs)) { Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }
    [void](Wait-Until { (Get-AppProcs).Count -eq 0 } 8 250)
    return ((Get-AppProcs).Count -eq 0)
}
function Get-FileSha([string]$Path) {
    try { return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path -ErrorAction Stop).Hash } catch { return $null }
}
function Get-FileVer([string]$Path) {
    try { return (Get-Item -LiteralPath $Path -ErrorAction Stop).VersionInfo.FileVersion } catch { return $null }
}
function Get-LogonTask { return (Get-ScheduledTask -TaskName $script:TaskName -ErrorAction SilentlyContinue) }
function Get-TaskDesc {
    $t = Get-LogonTask
    if (-not $t) { return 'absent' }
    return ((($t.Actions | ForEach-Object { $_.Execute + ' ' + $_.Arguments }) -join ';').Trim())
}

# ---------- state snapshot and restore ----------
# Snapshot: running app (path, command line), Program Files copy (files + hashes,
# copied to the backup folder), logon task (XML exported), data-folder ini (copied).
function Save-State([string]$BackupDir) {
    New-Item -ItemType Directory -Force (Join-Path $BackupDir 'pf') | Out-Null
    $s = @{}
    $s.BackupDir = $BackupDir
    $s.Procs = @(Get-AppProcs | Where-Object { $_.CommandLine -notmatch '--engine' } | ForEach-Object { @{ Path = $_.ExecutablePath; Cmd = $_.CommandLine } })
    $s.PfFiles = @{}
    if (Test-Path $script:PfDir) {
        foreach ($f in (Get-ChildItem $script:PfDir -File -ErrorAction SilentlyContinue)) {
            $s.PfFiles[$f.Name] = Get-FileSha $f.FullName
            Copy-Item -LiteralPath $f.FullName -Destination (Join-Path $BackupDir 'pf') -Force -ErrorAction SilentlyContinue
        }
    }
    $s.PfVersion = Get-FileVer $script:PfExe
    $t = Get-LogonTask
    $s.TaskPresent = [bool]$t
    $s.TaskDesc = Get-TaskDesc
    $s.TaskXmlFile = $null
    if ($t) {
        $s.TaskXmlFile = Join-Path $BackupDir 'task.xml'
        try { (Export-ScheduledTask -TaskName $script:TaskName) | Set-Content -Path $s.TaskXmlFile -Encoding Unicode } catch { $s.TaskXmlFile = $null }
    }
    $s.IniBackup = Join-Path $BackupDir 'TurkishDPI.ini'
    $s.IniExisted = Test-Path $script:IniFile
    if ($s.IniExisted) { Copy-Item -LiteralPath $script:IniFile -Destination $s.IniBackup -Force }
    $s.IniSha = Get-FileSha $script:IniFile
    return $s
}

function Show-State($s, [string]$Title) {
    Out-Line "-- $Title"
    Out-Line ("   Program Files copy: version " + $s.PfVersion + ", files: " + (($s.PfFiles.Keys | Sort-Object | ForEach-Object { $_ + ' ' + ([string]$s.PfFiles[$_]).Substring(0, [Math]::Min(12, ([string]$s.PfFiles[$_]).Length)) }) -join ', '))
    Out-Line ("   logon task: " + $s.TaskDesc)
    Out-Line ("   app running: " + (($s.Procs | ForEach-Object { $_.Path }) -join '; '))
    Out-Line ("   ini present: " + $s.IniExisted)
}

# Restores the snapshot. Returns an array of problem strings (empty = restored).
function Restore-State($s) {
    $problems = @()
    if (-not (Stop-AllApp)) { $problems += 'could not stop all TurkishDPI processes' }
    # Program Files copy: put back every file that changed or vanished (never deletes there)
    foreach ($name in $s.PfFiles.Keys) {
        $dst = Join-Path $script:PfDir $name
        if ((Get-FileSha $dst) -ne $s.PfFiles[$name]) {
            try {
                Copy-Item -LiteralPath (Join-Path $s.BackupDir "pf\$name") -Destination $dst -Force -ErrorAction Stop
                Out-Line "   restored: $dst"
            } catch { $problems += "could not restore $dst : $($_.Exception.Message)" }
            if ((Get-FileSha $dst) -ne $s.PfFiles[$name]) { $problems += "$dst differs from the recorded copy" }
        }
    }
    # ini: copy the old bytes back over the existing file (its ACL stays)
    if ($s.IniExisted -and (Get-FileSha $script:IniFile) -ne $s.IniSha) {
        try { [IO.File]::Copy($s.IniBackup, $script:IniFile, $true); Out-Line '   restored: TurkishDPI.ini' }
        catch { $problems += "could not restore the ini: $($_.Exception.Message)" }
    }
    # logon task
    if ($s.TaskPresent) {
        if ((Get-TaskDesc) -ne $s.TaskDesc) {
            if ($s.TaskXmlFile -and (Test-Path $s.TaskXmlFile)) {
                try {
                    Register-ScheduledTask -TaskName $script:TaskName -Xml ((Get-Content $s.TaskXmlFile -Raw)) -Force -ErrorAction Stop | Out-Null
                    Out-Line '   restored: logon task (from the exported XML)'
                } catch { $problems += "could not re-register the logon task: $($_.Exception.Message)" }
            } else { $problems += 'logon task changed and no XML backup exists' }
        }
        if ((Get-TaskDesc) -ne $s.TaskDesc) { $problems += ('logon task now: ' + (Get-TaskDesc) + ' (was: ' + $s.TaskDesc + ')') }
    } elseif (Get-LogonTask) {
        & "$env:SystemRoot\System32\schtasks.exe" /Delete /F /TN $script:TaskName 2>&1 | Out-Null
        Out-Line '   removed: logon task created during the test (there was none before)'
        if (Get-LogonTask) { $problems += 'logon task created by the test could not be removed' }
    }
    # app running again, the way it was started
    if ($s.Procs.Count -gt 0) {
        $viaTask = ($s.TaskPresent -and $s.Procs[0].Path -and ($s.Procs[0].Path -ieq $script:PfExe))
        if ($viaTask) {
            & "$env:SystemRoot\System32\schtasks.exe" /Run /TN $script:TaskName 2>&1 | Out-Null
        } else {
            $cmd = [string]$s.Procs[0].Cmd
            $argLine = ''
            if ($cmd -match '^\s*"[^"]*"\s*(.*)$') { $argLine = $Matches[1] } elseif ($cmd -match '^\s*\S+\s*(.*)$') { $argLine = $Matches[1] }
            $sp = @{ FilePath = $s.Procs[0].Path; PassThru = $true; WorkingDirectory = (Split-Path $s.Procs[0].Path) }
            if ($argLine) { $sp.ArgumentList = $argLine }
            Start-Process @sp | Out-Null
        }
        $ok = Wait-Until { (@(Get-AppProcs | Where-Object { $_.CommandLine -notmatch '--engine' })).Count -ge 1 } 20 500
        if ($ok) { Out-Line ('   app running again: ' + ((Get-AppProcs | Where-Object { $_.CommandLine -notmatch '--engine' } | ForEach-Object { "$($_.ProcessId) $($_.ExecutablePath)" }) -join '; ')) }
        else { $problems += 'the app that was running before could not be started again' }
    }
    return $problems
}

# ---------- release assets (optional download, verified against SHA256SUMS.txt) ----------
# Downloads the latest release of the repo into $Dest (x64\, x86\ folders like the extracted zips).
# Returns @{ Tag; Dir }. Only github.com / api.github.com / *.githubusercontent.com are contacted.
function Get-LatestRelease([string]$Dest, [string]$Repo = 'farmex441-temp/TurkishDPI') {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    New-Item -ItemType Directory -Force $Dest | Out-Null
    $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/latest" -UserAgent 'TurkishDPI-e2e' -TimeoutSec 30
    $tag = [string]$rel.tag_name
    if ($tag -notmatch '^v\d+\.\d+\.\d+$') { throw "unexpected release tag '$tag'" }
    $sumsAsset = @($rel.assets | Where-Object { $_.name -eq 'SHA256SUMS.txt' })[0]
    $sums = (Invoke-WebRequest -Uri $sumsAsset.browser_download_url -UserAgent 'TurkishDPI-e2e' -TimeoutSec 60 -UseBasicParsing).Content
    if ($sums -is [byte[]]) { $sums = [Text.Encoding]::ASCII.GetString($sums) }
    foreach ($a in 'x64', 'x86') {
        $name = "TurkishDPI-$tag-$a.zip"
        $asset = @($rel.assets | Where-Object { $_.name -eq $name })[0]
        if (-not $asset) { throw "release $tag has no $name" }
        $zip = Join-Path $Dest $name
        Invoke-WebRequest -Uri $asset.browser_download_url -UserAgent 'TurkishDPI-e2e' -OutFile $zip -TimeoutSec 300 -UseBasicParsing
        $want = $null
        foreach ($l in ($sums -split "`r?`n")) { if ($l -match '^([0-9a-fA-F]{64})\s+\*?(.+)$' -and $Matches[2].Trim() -eq $name) { $want = $Matches[1] } }
        if (-not $want) { throw "$name is not listed in SHA256SUMS.txt" }
        if ((Get-FileSha $zip) -ne $want.ToUpper()) { throw "$name does not match SHA256SUMS.txt" }
        $tmp = Join-Path $Dest "unz-$a"
        Expand-Archive -Path $zip -DestinationPath $tmp -Force
        $pkg = @(Get-ChildItem $tmp -Directory)[0]
        $target = Join-Path $Dest $a
        New-Item -ItemType Directory -Force $target | Out-Null
        Copy-Item -Path (Join-Path $pkg.FullName '*') -Destination $target -Recurse -Force
    }
    return @{ Tag = $tag; Dir = $Dest }
}

# Copies a package folder (exe + WinDivert files + texts) into a fresh test folder.
function Copy-Package([string]$From, [string]$To, [switch]$NoDriver) {
    New-Item -ItemType Directory -Force $To | Out-Null
    foreach ($f in (Get-ChildItem $From -File)) {
        if ($NoDriver -and $f.Name -match '^WinDivert(32|64)\.sys$') { continue }
        Copy-Item -LiteralPath $f.FullName -Destination $To -Force
    }
}

# Removes a folder this run created. Refuses anything that is not inside $Base.
function Remove-RunFolder([string]$Path, [string]$Base) {
    if (-not $Path -or -not (Test-Path $Path)) { return }
    $p = (Resolve-Path $Path).Path.TrimEnd('\')
    $b = (Resolve-Path $Base).Path.TrimEnd('\')
    if ($p.Length -le $b.Length -or -not $p.StartsWith($b + '\', [StringComparison]::OrdinalIgnoreCase)) { Out-Line "   not removing $p (outside the work folder)"; return }
    Remove-Item -LiteralPath $p -Recurse -Force -ErrorAction SilentlyContinue
}

# ---------- steps: named checks with PASS / FAIL / SKIP and evidence ----------
$script:Results = New-Object System.Collections.ArrayList
$script:Cur = $null
function Test-Selected([string]$Name, [string[]]$Only, [string[]]$Skip) {
    if ($Only -and $Only.Count -gt 0) {
        $hit = $false
        foreach ($o in $Only) { if ($Name -like $o) { $hit = $true } }
        if (-not $hit) { return $false }
    }
    foreach ($s in $Skip) { if ($s -and $Name -like $s) { return $false } }
    return $true
}
function Ev([string]$Text) { if ($script:Cur) { [void]$script:Cur.Evidence.Add($Text) } }
# a check inside a step: records "ok:" or "FAIL:" evidence, a FAIL fails the step
function Chk($Cond, [string]$What) {
    if ($Cond) { Ev "ok: $What" } else { Ev "FAIL: $What"; $script:Cur.Failed = $true }
}
function Skip-Step([string]$Reason) { throw "SKIP:$Reason" }

function Invoke-Step([string]$Name, [scriptblock]$Body, [string[]]$Only, [string[]]$Skip, [bool]$DryRun) {
    if (-not (Test-Selected $Name $Only $Skip)) { return }
    if ($DryRun) { Out-Line "   [dry-run] would run step: $Name"; return }
    $r = New-Object PSObject -Property @{ Name = $Name; Status = 'PASS'; Evidence = (New-Object System.Collections.ArrayList); Failed = $false; Seconds = 0; Error = '' }
    $script:Cur = $r
    Out-Line "== step $Name"
    $sw = [Diagnostics.Stopwatch]::StartNew()
    try { & $Body } catch {
        $m = [string]$_.Exception.Message
        if ($m -like 'SKIP:*') { $r.Status = 'SKIP'; $r.Error = $m.Substring(5) }
        else { $r.Failed = $true; $r.Error = $m; Ev ("EXCEPTION: " + $m + " at line " + $_.InvocationInfo.ScriptLineNumber) }
    }
    $sw.Stop(); $r.Seconds = [Math]::Round($sw.Elapsed.TotalSeconds, 1)
    if ($r.Status -ne 'SKIP' -and $r.Failed) { $r.Status = 'FAIL' }
    foreach ($e in $r.Evidence) { Out-Line "   $e" }
    if ($r.Status -eq 'SKIP') { Out-Line "   skipped: $($r.Error)" }
    Out-Line ("   -> {0} ({1} s)" -f $r.Status, $r.Seconds)
    [void]$script:Results.Add($r)
    $script:Cur = $null
}

function Write-Summary([string]$Title, [string]$JsonFile, $Extra) {
    $pass = @($script:Results | Where-Object { $_.Status -eq 'PASS' }).Count
    $fail = @($script:Results | Where-Object { $_.Status -eq 'FAIL' }).Count
    $skip = @($script:Results | Where-Object { $_.Status -eq 'SKIP' }).Count
    Out-Line ''
    Out-Line "== summary: $Title"
    foreach ($r in $script:Results) { Out-Line ('   {0,-5} {1}{2}' -f $r.Status, $r.Name, $(if ($r.Status -eq 'SKIP') { '  (' + $r.Error + ')' } else { '' })) }
    Out-Line "   PASS=$pass FAIL=$fail SKIP=$skip"
    if ($JsonFile) {
        $obj = @{ title = $Title; finished = (Get-Date -Format s); pass = $pass; fail = $fail; skip = $skip
                  steps = @($script:Results | ForEach-Object { @{ name = $_.Name; status = $_.Status; seconds = $_.Seconds; reason = $_.Error; evidence = @($_.Evidence) } }) }
        if ($Extra) { foreach ($k in $Extra.Keys) { $obj[$k] = $Extra[$k] } }
        try { $obj | ConvertTo-Json -Depth 6 | Set-Content -Path $JsonFile -Encoding UTF8 } catch { Out-Line "   could not write $JsonFile" }
    }
    return $fail
}

# ---------- UI actions ----------
function Close-AppByUi {
    [void](Invoke-Probe invoke (Tr 'Ayarlar')); Start-Sleep -Milliseconds 600
    [void](Invoke-Probe invoke (Tr '\u00c7\u0131k'))
    [void](Wait-Until { (Get-AppProcs).Count -eq 0 } 25 500)
    return ((Get-AppProcs).Count -eq 0)
}

# Starts the app from $Exe (no argument = normal start with window) and waits for its first decision.
function Start-AppAndWait([string]$Exe, [string[]]$AppArgs, [double]$WindowSec = 20, [double]$DecisionSec = 60) {
    $mark = Get-LogMark
    $sp = @{ FilePath = $Exe; PassThru = $true; WorkingDirectory = (Split-Path $Exe) }
    if ($AppArgs -and $AppArgs.Count -gt 0) { $sp.ArgumentList = $AppArgs }
    $p = Start-Process @sp
    $w = $false
    if (-not ($AppArgs -contains '--tray')) { $w = Wait-Window $WindowSec }
    $d = Wait-Log $mark 'decision: preset|driver error' $DecisionSec
    return @{ Proc = $p; Mark = $mark; Window = $w; Decision = $d }
}

# One HTTPS GET on a fresh connection (no keep-alive, no proxy). Any HTTP answer, even 4xx, means
# TCP + TLS worked. Returns @{ Ok; Code; Ms; Err }.
function Test-Url([string]$Url, [int]$TimeoutMs = 15000) {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $r = @{ Ok = $false; Code = 0; Ms = 0; Err = '' }
    try {
        $rq = [Net.HttpWebRequest]::Create($Url)
        $rq.Method = 'GET'; $rq.KeepAlive = $false; $rq.Proxy = $null; $rq.AllowAutoRedirect = $false
        $rq.Timeout = $TimeoutMs; $rq.UserAgent = 'Mozilla/5.0 (TurkishDPI-e2e)'
        $rs = $rq.GetResponse(); $r.Code = [int]$rs.StatusCode; $rs.Close(); $r.Ok = $true
    } catch [Net.WebException] {
        if ($_.Exception.Response) { $r.Code = [int]$_.Exception.Response.StatusCode; $r.Ok = $true; $_.Exception.Response.Close() }
        else { $r.Err = [string]$_.Exception.Status }
    } catch { $r.Err = [string]$_.Exception.Message }
    $r.Ms = [int]$sw.ElapsedMilliseconds
    return $r
}

# last STATS line of an engine stdout file as a hashtable of numbers, or $null
function Get-LastStats([string]$File) {
    if (-not (Test-Path $File)) { return $null }
    $l = @(Get-Content $File -ErrorAction SilentlyContinue | Where-Object { $_ -match '^STATS ' } | Select-Object -Last 1)
    if ($l.Count -eq 0) { return $null }
    $h = @{}
    foreach ($m in [regex]::Matches($l[0], '(\w+)=(\d+)')) { $h[$m.Groups[1].Value] = [long]$m.Groups[2].Value }
    return $h
}

# Runs `TurkishDPI.exe --selftest`; returns @{ Exit; Mark; Lines } (kills it after $TimeoutSec)
function Invoke-Selftest([string]$Exe, [int]$TimeoutSec = 180) {
    [void](Stop-AllApp)
    $mark = Get-LogMark
    $p = Start-Process -FilePath $Exe -ArgumentList '--selftest' -PassThru -WorkingDirectory (Split-Path $Exe)
    $null = $p.Handle
    $code = -9999
    if ($p.WaitForExit($TimeoutSec * 1000)) { $code = $p.ExitCode } else { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
    Start-Sleep -Milliseconds 500
    $lines = Get-LogSince $mark
    [void](Stop-AllApp)
    return @{ Exit = $code; Mark = $mark; Lines = $lines }
}

# Starts the engine alone (preset-0 arguments from the log, or a plain fallback) with stdout in $OutFile.
function Start-EngineAlone([string]$Exe, [string]$OutFile) {
    $a = Get-Preset0Args
    if (-not $a) { $a = '--desync none --split disorder --split-pos 2 --drop-rst 1' }
    Remove-Item $OutFile, "$OutFile.err" -ErrorAction SilentlyContinue
    $p = Start-Process -FilePath $Exe -ArgumentList "--engine $a" -PassThru -WindowStyle Hidden -WorkingDirectory (Split-Path $Exe) -RedirectStandardOutput $OutFile -RedirectStandardError "$OutFile.err"
    $ready = Wait-Until { (Test-Path $OutFile) -and ((Get-Content $OutFile -ErrorAction SilentlyContinue | Where-Object { $_ -match 'Filter activated|Error opening filter' }).Count -gt 0) } 15 250
    return @{ Proc = $p; Ready = $ready; Args = $a }
}
