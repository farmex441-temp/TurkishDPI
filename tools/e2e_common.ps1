<#
  Shared helpers of the elevated end-to-end tools (dot-sourced, not run):
    tools\e2e.ps1  tools\e2e_update.ps1  tools\measure.ps1

  They work on the real machine: find the app's processes BY PATH (only the
  installed Program Files exe and exes inside the run folder are ever stopped),
  read the log through a shared handle (also across a rotation), drive the window
  through a prebuilt uia_probe.exe (native UI Automation, tests\uia_probe.c),
  record the state of the installed copy (Program Files files, logon task, data
  folder ini, running app) in a PROTECTED run folder (SYSTEM + Administrators
  only) and restore it from there. ASCII-only source: Turkish UI words are
  written as \uXXXX escapes and converted by Tr().

  Callers set script-scope variables before using the helpers:
    $Probe    path of the (copied) uia_probe.exe
    $RunRoot  the protected run folder
#>

# ---------- constants of the installed app ----------
$script:TaskName = 'TurkishDPI'
$script:PfDir    = Join-Path $(if ($env:ProgramW6432) { $env:ProgramW6432 } else { $env:ProgramFiles }) 'TurkishDPI'
$script:PfExe    = Join-Path $script:PfDir 'TurkishDPI.exe'
$script:DataDir  = Join-Path $env:ProgramData 'TurkishDPI'
$script:LogFile  = Join-Path $script:DataDir 'TurkishDPI.log'
$script:IniFile  = Join-Path $script:DataDir 'TurkishDPI.ini'
$script:WinClass = 'TurkishDPI_main'
$script:SidSy    = 'S-1-5-18'
$script:SidBa    = 'S-1-5-32-544'
$script:RunRoot  = $null
$script:KnownExes = @()
$script:ExpectPid = 0
$script:Probe    = $null
$script:OldConsoleEnc = $null
$script:Abort    = $false

if (-not ('E2E.U' -as [type])) {
    Add-Type -Namespace E2E -Name U -MemberDefinition @'
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string c, string t);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
[DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr w, IntPtr l);
[DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr h, int cmd);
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
    if ($script:OutFile) { try { Add-Content -LiteralPath $script:OutFile -Value $s -Encoding UTF8 } catch { } }
}

# -Out must be a file path inside an existing folder; no wildcards. Returns the full path or throws.
function Resolve-OutFile([string]$Path) {
    if ([WildcardPattern]::ContainsWildcardCharacters($Path)) { throw "-Out must not contain wildcard characters: $Path" }
    $full = [IO.Path]::GetFullPath($Path)
    if (Test-Path -LiteralPath $full -PathType Container) { throw "-Out is a folder: $full" }
    $dir = Split-Path -Parent $full
    if (-not (Test-Path -LiteralPath $dir -PathType Container)) { throw "-Out: the folder does not exist: $dir" }
    return $full
}

function Test-Admin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    return (New-Object Security.Principal.WindowsPrincipal $id).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

# Refuses (exit 2) when not elevated. -DryRun only warns: nothing is stopped or started then.
function Assert-Elevated([bool]$DryRun) {
    if (Test-Admin) { return }
    if ($DryRun) { Out-Line 'NOTE: not elevated - a real run would refuse here (exit code 2). The machine state below is INCOMPLETE (process paths, the admin-only data folder and the log are not readable).'; return }
    Write-Host 'ERROR: this tool must run in an elevated (Administrator) PowerShell. It never elevates itself.'
    exit 2
}

# Names given to -Only / -Skip must each match a known step (exit 2 otherwise).
function Assert-StepNames([string[]]$Names, [string[]]$Known, [string]$What) {
    foreach ($n in $Names) {
        $hit = $false
        foreach ($k in $Known) { if ($k -like $n) { $hit = $true } }
        if (-not $hit) { Write-Host "ERROR: $What names no known step: '$n'. Known steps: $($Known -join ', ')"; exit 2 }
    }
}

# ---------- protected folder (SYSTEM + Administrators only) ----------
# '' when the folder is as the tools need it, otherwise the reason.
function Test-ProtectedDir([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    if (-not $item -or -not $item.PSIsContainer) { return 'not a folder' }
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { return 'is a reparse point (link)' }
    $acl = Get-Acl -LiteralPath $Path
    $owner = $acl.GetOwner([Security.Principal.SecurityIdentifier]).Value
    if ($owner -ne $script:SidSy -and $owner -ne $script:SidBa) { return "owner is $owner, not SYSTEM/Administrators" }
    if (-not $acl.AreAccessRulesProtected) { return 'inherits permissions from its parent' }
    foreach ($r in $acl.GetAccessRules($true, $true, [Security.Principal.SecurityIdentifier])) {
        $sid = $r.IdentityReference.Value
        if ($sid -ne $script:SidSy -and $sid -ne $script:SidBa) { return "grants access to $sid" }
        if ($r.AccessControlType -ne 'Allow') { return 'has a deny rule' }
    }
    return ''
}
# Creates a NEW folder with a protected DACL (SYSTEM + Administrators full control, owner
# Administrators, inheritance off), atomically through the security descriptor.
function New-ProtectedDir([string]$Path) {
    if (Test-Path -LiteralPath $Path) { throw "$Path already exists" }
    $sec = New-Object Security.AccessControl.DirectorySecurity
    $sec.SetOwner((New-Object Security.Principal.SecurityIdentifier $script:SidBa))
    $sec.SetAccessRuleProtection($true, $false)
    foreach ($sid in $script:SidSy, $script:SidBa) {
        $rule = New-Object Security.AccessControl.FileSystemAccessRule((New-Object Security.Principal.SecurityIdentifier $sid), 'FullControl', 'ContainerInherit,ObjectInherit', 'None', 'Allow')
        $sec.AddAccessRule($rule)
    }
    [void][IO.Directory]::CreateDirectory($Path, $sec)
    $why = Test-ProtectedDir $Path
    if ($why) { throw "$Path was created but is not protected: $why" }
}
# Existing folder: must already be protected (refused otherwise). Missing: created protected.
function Get-ProtectedDir([string]$Path) {
    if (Test-Path -LiteralPath $Path) {
        $why = Test-ProtectedDir $Path
        if ($why) { throw "$Path exists but $why - refusing to use it (remove it, or pick another -Work)" }
    } else { New-ProtectedDir $Path }
}

# ---------- probe (UI Automation) ----------
# A prebuilt probe is required (nothing is compiled by the elevated scripts).
function Find-Probe([string]$Given, [string]$Repo) {
    if ($Given) { if (Test-Path -LiteralPath $Given -PathType Leaf) { return (Resolve-Path -LiteralPath $Given).Path } else { return $null } }
    $c = Join-Path $Repo 'build\uia_probe.exe'
    if (Test-Path -LiteralPath $c) { return $c }
    return $null
}

# runs the probe, returns its exit code; output lines in $script:ProbeOut (decoded as UTF-8).
# Refuses (rc 98) when the window it would drive does not belong to the process we started.
function Invoke-Probe {
    $a0 = [string]$args[0]
    if ($script:ExpectPid -gt 0 -and $a0 -in @('invoke', 'dump', 'focus', 'tray')) {
        $wp = Get-WindowPid
        if ($wp -ne $script:ExpectPid) { $script:ProbeOut = @("the window belongs to pid $wp, not to the process we started ($($script:ExpectPid))"); return 98 }
    }
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { if (-not $script:OldConsoleEnc) { $script:OldConsoleEnc = [Console]::OutputEncoding }; [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }
    $script:ProbeOut = @(& $script:Probe @args 2>&1 | ForEach-Object { "$_" })
    $rc = $LASTEXITCODE
    $ErrorActionPreference = $old
    return $rc
}
function Restore-Console { if ($script:OldConsoleEnc) { try { [Console]::OutputEncoding = $script:OldConsoleEnc } catch { } } }
# presses the first invokable/toggleable control whose name starts with $Name (static texts are skipped)
function Press([string]$Name) { return (Invoke-Probe invoke $Name button) }
function Get-UiDump { [void](Invoke-Probe dump); return ($script:ProbeOut -join "`n") }

# ---------- window ----------
function Get-WindowPid {
    $h = [E2E.U]::FindWindowW($script:WinClass, $null)
    if ($h -eq [IntPtr]::Zero) { return 0 }
    [uint32]$p = 0
    [void][E2E.U]::GetWindowThreadProcessId($h, [ref]$p)
    return [int]$p
}
# the main window, only if it belongs to the process we expect (else Zero)
function Get-AppWindow {
    $h = [E2E.U]::FindWindowW($script:WinClass, $null)
    if ($h -eq [IntPtr]::Zero) { return $h }
    if ($script:ExpectPid -gt 0 -and (Get-WindowPid) -ne $script:ExpectPid) { return [IntPtr]::Zero }
    return $h
}
function Test-WindowVisible { $h = Get-AppWindow; return ($h -ne [IntPtr]::Zero -and [E2E.U]::IsWindowVisible($h)) }
function Test-WindowMinimized { $h = Get-AppWindow; return ($h -ne [IntPtr]::Zero -and [E2E.U]::IsIconic($h)) }
# "close" button of the window (the app hides to the tray): WM_CLOSE, independent of the UI language
function Hide-AppWindow { $h = Get-AppWindow; if ($h -eq [IntPtr]::Zero) { return $false }; return [E2E.U]::PostMessageW($h, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) }
function Minimize-AppWindow { $h = Get-AppWindow; if ($h -eq [IntPtr]::Zero) { return $false }; return [E2E.U]::ShowWindowAsync($h, 6) }

function Wait-Until([scriptblock]$Cond, [double]$Sec, [int]$PollMs = 250) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($true) {
        if (& $Cond) { return $true }
        if ($sw.Elapsed.TotalSeconds -ge $Sec) { return $false }
        Start-Sleep -Milliseconds $PollMs
    }
}
function Wait-Window([double]$Sec) { return (Wait-Until { (Get-AppWindow) -ne [IntPtr]::Zero } $Sec 250) }

# ---------- log ----------
# A mark remembers the length AND the creation time of the current file: the app rotates the log at
# 1 MB by renaming it to TurkishDPI.log.old, so lines between the mark and the rotation live in the .old file.
function Get-LogMark {
    try { $i = Get-Item -LiteralPath $script:LogFile -ErrorAction Stop; return @{ Len = [long]$i.Length; Created = $i.CreationTimeUtc.Ticks } }
    catch { return @{ Len = 0; Created = 0 } }
}
function Read-LogTail([string]$File, [long]$From) {
    try {
        $fs = [IO.File]::Open($File, 'Open', 'Read', 'ReadWrite')
        try {
            if ($From -gt $fs.Length) { $From = 0 }
            [void]$fs.Seek($From, 'Begin')
            $sr = New-Object IO.StreamReader($fs, [Text.Encoding]::UTF8)
            return $sr.ReadToEnd()
        } finally { $fs.Dispose() }
    } catch { return '' }
}
function Get-LogSince($Mark) {
    $m = $Mark; if ($m -isnot [hashtable]) { $m = @{ Len = [long]$Mark; Created = 0 } }
    $text = ''
    $cur = Get-Item -LiteralPath $script:LogFile -ErrorAction SilentlyContinue
    $old = Get-Item -LiteralPath ($script:LogFile + '.old') -ErrorAction SilentlyContinue
    if ($cur -and ($m.Created -eq 0 -or $cur.CreationTimeUtc.Ticks -eq $m.Created)) {
        $text = Read-LogTail $cur.FullName $m.Len
    } else {
        # rotated since the mark: the old file from the mark (all of it if it is not the marked one), then the new file
        if ($old) { if ($old.CreationTimeUtc.Ticks -eq $m.Created) { $text = Read-LogTail $old.FullName $m.Len } else { $text = Read-LogTail $old.FullName 0 } }
        if ($cur) { $text += "`n" + (Read-LogTail $cur.FullName 0) }
    }
    return @($text -split "`r?`n" | Where-Object { $_ })
}
function Select-LogSince($Mark, [string]$Pattern) { return @(Get-LogSince $Mark | Where-Object { $_ -match $Pattern }) }
function Wait-Log($Mark, [string]$Pattern, [double]$Sec, [int]$PollMs = 200) {
    return (Wait-Until { (Select-LogSince $Mark $Pattern).Count -gt 0 } $Sec $PollMs)
}
function Get-LogTime([string]$Line) {
    if ($Line -match '^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)') { return [datetime]::ParseExact($Matches[1], 'yyyy-MM-dd HH:mm:ss', $null) }
    return $null
}
# the argument line of the last "starting engine: preset 0:" in the log (and the rotated .old), or $null
function Get-Preset0Args {
    foreach ($f in $script:LogFile, ($script:LogFile + '.old')) {
        if (-not (Test-Path -LiteralPath $f -ErrorAction SilentlyContinue)) { continue }
        $m = @(Select-String -LiteralPath $f -Pattern 'starting engine: preset 0: (.*)$' -ErrorAction SilentlyContinue | Select-Object -Last 1)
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

# ---------- processes: by PATH, never machine-wide by name ----------
function Get-AllTdpi { return @(Get-CimInstance Win32_Process -Filter "Name='TurkishDPI.exe'" -ErrorAction SilentlyContinue) }
# ours = the installed exe, exes inside the protected run folder, exes recorded at the snapshot
function Test-OurProc($p) {
    $path = [string]$p.ExecutablePath
    if (-not $path) { return $false }
    if ($path -ieq $script:PfExe) { return $true }
    if ($script:RunRoot -and $path.StartsWith($script:RunRoot.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) { return $true }
    foreach ($k in $script:KnownExes) { if ($path -ieq $k) { return $true } }
    return $false
}
function Test-PreviewProc($p) { return ([string]$p.CommandLine -match '--ui-preview') }
# our processes (apps, engines, our own selftests); --ui-preview windows are never touched
function Get-AppProcs { return @(Get-AllTdpi | Where-Object { (Test-OurProc $_) -and -not (Test-PreviewProc $_) }) }
function Get-OurApps { return @(Get-AppProcs | Where-Object { $_.CommandLine -notmatch '--engine' -and $_.CommandLine -notmatch '--selftest' }) }
# real app instances that are NOT ours (they hold the single-instance mutex and would be tested instead of the candidate)
function Get-ForeignApps { return @(Get-AllTdpi | Where-Object { -not (Test-OurProc $_) -and -not (Test-PreviewProc $_) -and $_.CommandLine -notmatch '--engine' -and $_.CommandLine -notmatch '--selftest' }) }

# The app first, then whatever is left (its engine): killing the engine first
# would make the app start a new one that is orphaned when the app is killed.
# Returns $true when none of OUR processes is left.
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
function Get-TaskXmlText { try { return ((Export-ScheduledTask -TaskName $script:TaskName -ErrorAction Stop) | Out-String) } catch { return $null } }
# hash of the task XML without the registration date / URI (they change when a task is re-created)
function Get-TaskNormSha([string]$XmlText) {
    try {
        $x = New-Object Xml.XmlDocument
        $x.LoadXml($XmlText)
        foreach ($n in @($x.DocumentElement.ChildNodes | Where-Object { $_.LocalName -eq 'RegistrationInfo' })) {
            foreach ($c in @($n.ChildNodes | Where-Object { $_.LocalName -in @('Date', 'URI') })) { [void]$n.RemoveChild($c) }
        }
        $b = [Text.Encoding]::UTF8.GetBytes($x.DocumentElement.OuterXml)
        return ([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($b))).Replace('-', '')
    } catch { return $null }
}
function Get-CurrentTaskNorm { $t = Get-TaskXmlText; if ($t) { return (Get-TaskNormSha $t) }; return $null }

# ---------- state snapshot and restore ----------
# Everything is copied into <RunDir>\backup (protected folder) and VERIFIED by SHA-256; the hashes are
# also kept in memory and in <RunDir>\manifest.json. $s.Errors lists whatever could not be saved.
function Save-State([string]$RunDir) {
    $bk = Join-Path $RunDir 'backup'
    New-Item -ItemType Directory -Force (Join-Path $bk 'pf') | Out-Null
    $s = @{ BackupDir = $bk; RunDir = $RunDir; Errors = @() }
    $s.Procs = @(Get-OurApps | ForEach-Object { @{ Path = $_.ExecutablePath; Cmd = $_.CommandLine } })
    $s.PfDirExisted = Test-Path -LiteralPath $script:PfDir
    $s.PfFiles = @{}
    if ($s.PfDirExisted) {
        foreach ($f in (Get-ChildItem -LiteralPath $script:PfDir -File -ErrorAction SilentlyContinue)) {
            $sha = Get-FileSha $f.FullName
            if (-not $sha) { $s.Errors += "cannot hash $($f.FullName)"; continue }
            $s.PfFiles[$f.Name] = $sha
            try { Copy-Item -LiteralPath $f.FullName -Destination (Join-Path $bk 'pf') -Force -ErrorAction Stop } catch { $s.Errors += "cannot copy $($f.FullName): $($_.Exception.Message)" }
            if ((Get-FileSha (Join-Path $bk "pf\$($f.Name)")) -ne $sha) { $s.Errors += "backup copy of $($f.Name) does not match" }
        }
    }
    $s.PfVersion = Get-FileVer $script:PfExe
    $t = Get-LogonTask
    $s.TaskPresent = [bool]$t
    $s.TaskDesc = Get-TaskDesc
    $s.TaskXmlSha = $null; $s.TaskNormSha = $null
    if ($t) {
        $xml = Get-TaskXmlText
        $s.TaskXmlFile = Join-Path $bk 'task.xml'
        if (-not $xml) { $s.Errors += 'the logon task exists but its XML could not be exported' }
        else {
            [IO.File]::WriteAllText($s.TaskXmlFile, $xml, [Text.Encoding]::Unicode)   # UTF-16, closed: schtasks /Create /XML needs that
            $s.TaskXmlSha = Get-FileSha $s.TaskXmlFile
            $s.TaskNormSha = Get-TaskNormSha $xml
            if (-not $s.TaskNormSha) { $s.Errors += 'task.xml is not parsable XML' }
        }
    }
    Save-Ini $s
    return $s
}
# (re)copies the ini into the backup; called again after the app is stopped (no torn copy)
function Save-Ini($s) {
    $s.IniBackup = Join-Path $s.BackupDir 'TurkishDPI.ini'
    $s.IniExisted = Test-Path -LiteralPath $script:IniFile
    $s.IniSha = $null
    if ($s.IniExisted) {
        # the app may write the ini while it runs: copy until the source and the copy agree (3 tries)
        $sha = $null
        for ($i = 0; $i -lt 3 -and -not $sha; $i++) {
            try { [IO.File]::Copy($script:IniFile, $s.IniBackup, $true) } catch { $s.Errors += "cannot copy the ini: $($_.Exception.Message)"; break }
            $c = Get-FileSha $s.IniBackup
            if ($c -and $c -eq (Get-FileSha $script:IniFile)) { $sha = $c }
        }
        if (-not $sha) { $s.Errors += 'the ini could not be copied consistently (is the app still writing it?)' }
        $s.IniSha = $sha
    }
}
function Save-Manifest($s) {
    $m = @{ pfDirExisted = $s.PfDirExisted; pfFiles = $s.PfFiles; pfVersion = $s.PfVersion; taskPresent = $s.TaskPresent; taskDesc = $s.TaskDesc
            taskXmlSha = $s.TaskXmlSha; taskNormSha = $s.TaskNormSha; iniExisted = $s.IniExisted; iniSha = $s.IniSha
            procs = @($s.Procs | ForEach-Object { @{ path = $_.Path; cmd = $_.Cmd } }); saved = (Get-Date -Format s) }
    $m | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $s.RunDir 'manifest.json') -Encoding UTF8
}
# the in-memory state of a run folder written by Save-Manifest (for -RestoreFrom)
function Read-Manifest([string]$RunDir) {
    $why = Test-ProtectedDir $RunDir
    if ($why) { throw "$RunDir is not a protected run folder: $why" }
    $j = Get-Content -LiteralPath (Join-Path $RunDir 'manifest.json') -Raw | ConvertFrom-Json
    $s = @{ RunDir = $RunDir; BackupDir = (Join-Path $RunDir 'backup'); Errors = @() }
    $s.PfDirExisted = [bool]$j.pfDirExisted
    $s.PfFiles = @{}
    if ($j.pfFiles) { foreach ($p in $j.pfFiles.PSObject.Properties) { $s.PfFiles[$p.Name] = [string]$p.Value } }
    $s.PfVersion = $j.pfVersion; $s.TaskPresent = [bool]$j.taskPresent; $s.TaskDesc = [string]$j.taskDesc
    $s.TaskXmlSha = $j.taskXmlSha; $s.TaskNormSha = $j.taskNormSha; $s.TaskXmlFile = Join-Path $s.BackupDir 'task.xml'
    $s.IniExisted = [bool]$j.iniExisted; $s.IniSha = $j.iniSha; $s.IniBackup = Join-Path $s.BackupDir 'TurkishDPI.ini'
    $s.Procs = @($j.procs | Where-Object { $_ } | ForEach-Object { @{ Path = [string]$_.path; Cmd = [string]$_.cmd } })
    return $s
}

function Show-State($s, [string]$Title) {
    Out-Line "-- $Title"
    Out-Line ("   Program Files copy: version " + $s.PfVersion + ", files: " + (($s.PfFiles.Keys | Sort-Object | ForEach-Object { $_ + ' ' + ([string]$s.PfFiles[$_]).Substring(0, [Math]::Min(12, ([string]$s.PfFiles[$_]).Length)) }) -join ', '))
    Out-Line ("   logon task: " + $s.TaskDesc)
    Out-Line ("   app running: " + (($s.Procs | ForEach-Object { $_.Path }) -join '; '))
    Out-Line ("   ini present: " + $s.IniExisted)
}

# Copies a verified backup file over $Dst: hash of the backup checked BEFORE the copy, the copy goes to a
# temporary name next to the destination, is verified, then renamed over it. Returns $null or the problem.
function Restore-File([string]$Src, [string]$Dst, [string]$Sha) {
    if (-not $Sha) { return "no recorded hash for $Dst" }
    if ((Get-FileSha $Src) -ne $Sha) { return "the backup copy of $Dst does not match its recorded hash: NOT restored" }
    $tmp = "$Dst.e2e-" + [guid]::NewGuid().ToString('N').Substring(0, 8) + '.tmp'
    try {
        [IO.File]::Copy($Src, $tmp, $false)
        if ((Get-FileSha $tmp) -ne $Sha) { throw 'the temporary copy does not match' }
        if (Test-Path -LiteralPath $Dst) { [IO.File]::Replace($tmp, $Dst, [NullString]::Value) } else { [IO.File]::Move($tmp, $Dst) }
    } catch {
        Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
        return "could not restore ${Dst}: $($_.Exception.Message)"
    }
    if ((Get-FileSha $Dst) -ne $Sha) { return "$Dst differs from the recorded copy after the restore" }
    return $null
}

function Restore-Task($s, [ref]$problems) {
    $now = Get-CurrentTaskNorm
    if ($s.TaskPresent) {
        if ($now -and $now -eq $s.TaskNormSha) { return }
        if ((Get-FileSha $s.TaskXmlFile) -ne $s.TaskXmlSha) { $problems.Value += 'the task.xml backup does not match its recorded hash: logon task NOT restored'; return }
        # schtasks /Create /XML is what the app itself uses (UTF-16 file, closed); it keeps the XML's principal and settings
        $out = & "$env:SystemRoot\System32\schtasks.exe" /Create /F /TN $script:TaskName /XML $s.TaskXmlFile 2>&1
        if ($LASTEXITCODE -ne 0) { $problems.Value += "schtasks /Create failed ($LASTEXITCODE): $($out -join ' ')"; return }
        Out-Line '   restored: logon task (schtasks /Create /XML from the verified backup)'
        if ((Get-CurrentTaskNorm) -ne $s.TaskNormSha) { $problems.Value += ('logon task differs from the recorded XML after the restore (now: ' + (Get-TaskDesc) + ')') }
    } elseif (Get-LogonTask) {
        & "$env:SystemRoot\System32\schtasks.exe" /Delete /F /TN $script:TaskName 2>&1 | Out-Null
        Out-Line '   removed: logon task created during the test (there was none before)'
        if (Get-LogonTask) { $problems.Value += 'logon task created by the test could not be removed' }
    }
}

# Restores the snapshot. Returns an array of problem strings (empty = restored).
function Restore-State($s) {
    $problems = @()
    foreach ($p in $s.Procs) { if ($p.Path) { $script:KnownExes += $p.Path } }
    if (-not (Stop-AllApp)) { $problems += 'could not stop all our TurkishDPI processes' }
    # Program Files copy: put back every file that changed or vanished (never deletes there)
    foreach ($name in @($s.PfFiles.Keys)) {
        $dst = Join-Path $script:PfDir $name
        if ((Get-FileSha $dst) -ne $s.PfFiles[$name]) {
            if (-not (Test-Path -LiteralPath $script:PfDir)) { New-Item -ItemType Directory -Path $script:PfDir -Force | Out-Null }
            $r = Restore-File (Join-Path $s.BackupDir "pf\$name") $dst $s.PfFiles[$name]
            if ($r) { $problems += $r } else { Out-Line "   restored: $dst" }
        }
    }
    if (-not $s.PfDirExisted -and (Test-Path -LiteralPath $script:PfDir)) {
        $problems += ("$($script:PfDir) did not exist before the run; it now holds: " + ((Get-ChildItem -LiteralPath $script:PfDir -Force -ErrorAction SilentlyContinue | ForEach-Object { $_.Name }) -join ', ') + ". NOT deleted - decide yourself.")
    }
    # ini
    if ($s.IniExisted -and (Get-FileSha $script:IniFile) -ne $s.IniSha) {
        $r = Restore-File $s.IniBackup $script:IniFile $s.IniSha
        if ($r) { $problems += $r } else { Out-Line '   restored: TurkishDPI.ini' }
    }
    $pr = @(); Restore-Task $s ([ref]$pr); $problems += $pr
    # the app that was running, started again the way it was, checked by path
    if ($s.Procs.Count -gt 0 -and $s.Procs[0].Path) {
        $want = $s.Procs[0].Path
        $viaTask = ($s.TaskPresent -and ($want -ieq $script:PfExe) -and (Get-LogonTask))
        if ($viaTask) { & "$env:SystemRoot\System32\schtasks.exe" /Run /TN $script:TaskName 2>&1 | Out-Null }
        else {
            $cmd = [string]$s.Procs[0].Cmd
            $argLine = ''
            if ($cmd -match '^\s*"[^"]*"\s*(.*)$') { $argLine = $Matches[1] } elseif ($cmd -match '^\s*\S+\s*(.*)$') { $argLine = $Matches[1] }
            $sp = @{ FilePath = $want; PassThru = $true; WorkingDirectory = (Split-Path $want) }
            if ($argLine) { $sp.ArgumentList = $argLine }
            try { Start-Process @sp | Out-Null } catch { $problems += "could not start $want : $($_.Exception.Message)" }
        }
        $ok = Wait-Until { @(Get-OurApps | Where-Object { $_.ExecutablePath -ieq $want }).Count -ge 1 } 25 500
        if ($ok) { Out-Line ('   app running again: ' + ((Get-OurApps | Where-Object { $_.ExecutablePath -ieq $want } | ForEach-Object { "$($_.ProcessId) $($_.ExecutablePath)" }) -join '; ')) }
        else { $problems += "the app that was running before ($want) is not running again" }
    }
    return $problems
}

# Read-only report of the machine state for -DryRun, marked when it is incomplete.
function Write-DryState {
    $adm = Test-Admin
    $mark = $(if ($adm) { '' } else { '  [incomplete: not elevated]' })
    Write-Host "installed copy: $($script:PfExe) version $(Get-FileVer $script:PfExe)$mark"
    Write-Host "logon task: $(Get-TaskDesc)"
    if ($adm) {
        Write-Host ("our app instances: " + ((Get-OurApps | ForEach-Object { "$($_.ProcessId) $($_.ExecutablePath)" }) -join '; '))
        $f = Get-ForeignApps
        if ($f.Count -gt 0) { Write-Host ("WARNING: other TurkishDPI app instances run (a real run would refuse): " + (($f | ForEach-Object { "$($_.ProcessId) $($_.ExecutablePath)" }) -join '; ')) }
        Write-Host "PaymentProtection in the ini: $(Get-IniInt 'PaymentProtection')"
        Write-Host "preset-0 arguments found in the log: $(if (Get-Preset0Args) { 'yes' } else { 'no (a plain fallback is used)' })"
    } else {
        Write-Host 'our app instances: (not shown: process paths need elevation)  [incomplete: not elevated]'
        Write-Host 'ini / log: (not readable: admin-only data folder)  [incomplete: not elevated]'
    }
}

# informational: where the WinDivert service's driver file is (a deleted run folder must not be the answer)
function Get-WinDivertInfo {
    try {
        $o = & "$env:SystemRoot\System32\sc.exe" qc WinDivert 2>&1
        $line = @($o | Where-Object { $_ -match 'BINARY_PATH_NAME' })[0]
        if (-not $line) { return 'no WinDivert service is installed' }
        $p = ($line -replace '^.*BINARY_PATH_NAME\s*:\s*', '').Trim().Trim('"') -replace '^\\\?\?\\', ''
        $inRun = ($script:RunRoot -and $p.StartsWith($script:RunRoot, [StringComparison]::OrdinalIgnoreCase))
        return ("WinDivert service ImagePath: $p ; file exists: $(Test-Path -LiteralPath $p)" + $(if ($inRun) { ' ; WARNING: inside the run folder' } else { '' }))
    } catch { return 'could not query the WinDivert service' }
}

# ---------- release assets (optional download, verified against SHA256SUMS.txt) ----------
function Assert-GithubUrl([string]$Url) {
    $u = [Uri]$Url
    if ($u.Scheme -ne 'https' -or -not ($u.Host -eq 'github.com' -or $u.Host -eq 'api.github.com' -or $u.Host.EndsWith('.githubusercontent.com'))) { throw "refusing to download from $Url" }
}
# Downloads the latest release of the repo into $Dest (x64\, x86\ folders like the extracted zips).
# Returns @{ Tag; Dir }. Only https on github.com / api.github.com / *.githubusercontent.com.
function Get-LatestRelease([string]$Dest, [string]$Repo = 'farmex441-temp/TurkishDPI') {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    New-Item -ItemType Directory -Force $Dest | Out-Null
    $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/latest" -UserAgent 'TurkishDPI-e2e' -TimeoutSec 30
    $tag = [string]$rel.tag_name
    if ($tag -notmatch '^v\d+\.\d+\.\d+$') { throw "unexpected release tag '$tag'" }
    $sumsAsset = @($rel.assets | Where-Object { $_.name -eq 'SHA256SUMS.txt' })[0]
    if (-not $sumsAsset) { throw "release $tag has no SHA256SUMS.txt" }
    Assert-GithubUrl $sumsAsset.browser_download_url
    $sums = (Invoke-WebRequest -Uri $sumsAsset.browser_download_url -UserAgent 'TurkishDPI-e2e' -TimeoutSec 60 -UseBasicParsing).Content
    if ($sums -is [byte[]]) { $sums = [Text.Encoding]::ASCII.GetString($sums) }
    foreach ($a in 'x64', 'x86') {
        $name = "TurkishDPI-$tag-$a.zip"
        $asset = @($rel.assets | Where-Object { $_.name -eq $name })[0]
        if (-not $asset) { throw "release $tag has no $name" }
        Assert-GithubUrl $asset.browser_download_url
        $zip = Join-Path $Dest $name
        Invoke-WebRequest -Uri $asset.browser_download_url -UserAgent 'TurkishDPI-e2e' -OutFile $zip -TimeoutSec 300 -UseBasicParsing
        $want = $null
        foreach ($l in ($sums -split "`r?`n")) { if ($l -match '^([0-9a-fA-F]{64})\s+\*?(.+)$' -and $Matches[2].Trim() -eq $name) { $want = $Matches[1] } }
        if (-not $want) { throw "$name is not listed in SHA256SUMS.txt" }
        if ((Get-FileSha $zip) -ne $want.ToUpper()) { throw "$name does not match SHA256SUMS.txt" }
        $tmp = Join-Path $Dest "unz-$a"
        Expand-Archive -LiteralPath $zip -DestinationPath $tmp -Force
        $pkg = @(Get-ChildItem -LiteralPath $tmp -Directory)[0]
        $target = Join-Path $Dest $a
        New-Item -ItemType Directory -Force $target | Out-Null
        Copy-Item -Path (Join-Path $pkg.FullName '*') -Destination $target -Recurse -Force
    }
    return @{ Tag = $tag; Dir = $Dest }
}

# Copies a package folder (exe + WinDivert files + texts) into a fresh folder INSIDE the protected run
# folder and returns the SHA-256 of the copied exe; the copy is what gets started, never the source.
function Copy-Package([string]$From, [string]$To, [switch]$NoDriver) {
    New-Item -ItemType Directory -Force $To | Out-Null
    foreach ($f in (Get-ChildItem -LiteralPath $From -File)) {
        if ($NoDriver -and $f.Name -match '^WinDivert(32|64)\.sys$') { continue }
        Copy-Item -LiteralPath $f.FullName -Destination $To -Force
    }
    $exe = Join-Path $To 'TurkishDPI.exe'
    $src = Join-Path $From 'TurkishDPI.exe'
    $sha = Get-FileSha $exe
    if ($sha -and (Get-FileSha $src) -ne $sha) { throw "$src changed while it was copied" }
    $script:KnownExes += $exe
    return $sha
}
# the prebuilt probe, copied into the protected run folder; returns the path to use
function Copy-Probe([string]$Src, [string]$RunDir) {
    $dst = Join-Path $RunDir 'uia_probe.exe'
    Copy-Item -LiteralPath $Src -Destination $dst -Force
    if ((Get-FileSha $dst) -ne (Get-FileSha $Src)) { throw 'the probe changed while it was copied' }
    return $dst
}

# Removes the run folder (it holds the backups, also the ini copy) - only inside $Base.
function Remove-RunFolder([string]$Path, [string]$Base) {
    if (-not $Path -or -not (Test-Path -LiteralPath $Path)) { return }
    $p = (Resolve-Path -LiteralPath $Path).Path.TrimEnd('\')
    $b = (Resolve-Path -LiteralPath $Base).Path.TrimEnd('\')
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

# -Always: a step that runs whatever -Only/-Skip say (preparation); its failure aborts the other steps
function Invoke-Step([string]$Name, [scriptblock]$Body, [string[]]$Only, [string[]]$Skip, [bool]$DryRun, [bool]$Always = $false) {
    if (-not $Always -and -not (Test-Selected $Name $Only $Skip)) { return }
    if ($DryRun) { Out-Line "   [dry-run] would run step: $Name"; return }
    $r = New-Object PSObject -Property @{ Name = $Name; Status = 'PASS'; Evidence = (New-Object System.Collections.ArrayList); Failed = $false; Seconds = 0; Error = ''; Always = $Always }
    $script:Cur = $r
    Out-Line "== step $Name"
    $sw = [Diagnostics.Stopwatch]::StartNew()
    if ($script:Abort) { $r.Status = 'SKIP'; $r.Error = 'aborted: an earlier preparation step failed' }
    else {
        try { & $Body } catch {
            $m = [string]$_.Exception.Message
            if ($m -like 'SKIP:*') { $r.Status = 'SKIP'; $r.Error = $m.Substring(5) }
            else { $r.Failed = $true; $r.Error = $m; Ev ("EXCEPTION: " + $m + " at line " + $_.InvocationInfo.ScriptLineNumber) }
        }
    }
    $sw.Stop(); $r.Seconds = [Math]::Round($sw.Elapsed.TotalSeconds, 1)
    if ($r.Status -ne 'SKIP' -and $r.Failed) { $r.Status = 'FAIL'; if ($Always) { $script:Abort = $true } }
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
        try { $obj | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $JsonFile -Encoding UTF8 } catch { Out-Line "   could not write $JsonFile" }
    }
    return $fail
}

# The common tail of a run: restore, WinDivert info, summary, run folder kept when anything went wrong.
# Returns the exit code (0 good, 1 failed / restore problem, 2 aborted before the first step).
function Complete-Run($before, [string]$Title, [string]$JsonFile, [string]$Work, [bool]$Finished, [bool]$KeepWork, $Extra) {
    Out-Line ''
    Out-Line '== restore'
    $problems = @()
    try { $problems = @(Restore-State $before) } catch { $problems += "restore threw: $($_.Exception.Message)" }
    if (-not $Finished) { $problems += 'the run was interrupted' }
    $rr = New-Object PSObject -Property @{ Name = 'restore'; Status = $(if ($problems.Count -eq 0) { 'PASS' } else { 'FAIL' }); Evidence = (New-Object System.Collections.ArrayList); Failed = $false; Seconds = 0; Error = '' }
    if ($problems.Count -eq 0) { [void]$rr.Evidence.Add('ok: Program Files copy, logon task, ini and the running app are as before') }
    foreach ($pr in $problems) { [void]$rr.Evidence.Add("FAIL: $pr"); Out-Line "   PROBLEM: $pr" }
    [void]$rr.Evidence.Add('info: ' + (Get-WinDivertInfo))
    Out-Line ('   ' + (Get-WinDivertInfo))
    [void]$script:Results.Add($rr)
    $fails = Write-Summary $Title $JsonFile $Extra
    $steps = @($script:Results | Where-Object { $_.Name -ne 'restore' -and -not $_.Always }).Count
    if ($problems.Count -gt 0 -or $KeepWork) {
        Out-Line "the run folder was KEPT (admin-only, holds the backups): $($before.RunDir)"
        if ($problems.Count -gt 0) { Out-Line "to finish the restore later: <this script> -RestoreFrom `"$($before.RunDir)`"" }
    } else { Remove-RunFolder $before.RunDir $Work }
    Restore-Console
    if ($steps -eq 0) { Out-Line 'no step was executed'; return 2 }
    if ($script:Abort) { return 2 }
    if ($fails -gt 0) { return 1 }
    return 0
}

# -RestoreFrom <run folder>: the same restore code path, from the manifest in the protected folder.
function Invoke-RestoreFromFolder([string]$Dir, [string]$Work, [bool]$DryRun) {
    $Dir = (Resolve-Path -LiteralPath $Dir -ErrorAction Stop).Path
    $s = Read-Manifest $Dir
    Show-State $s 'recorded state'
    if ($DryRun) { Write-Host 'dry run: nothing restored'; return 0 }
    Assert-Elevated $false
    $problems = @(Restore-State $s)
    foreach ($p in $problems) { Write-Host "PROBLEM: $p" }
    if ($problems.Count -eq 0) { Write-Host 'restore complete'; Remove-RunFolder $Dir (Split-Path -Parent $Dir); return 0 }
    Write-Host "restore incomplete; the folder is kept: $Dir"
    return 1
}

# ---------- UI actions ----------
function Close-AppByUi {
    [void](Press (Tr 'Ayarlar')); Start-Sleep -Milliseconds 600
    [void](Press ([string][char]0xC7 + [char]0x131 + 'k'))
    [void](Wait-Until { (Get-AppProcs).Count -eq 0 } 25 500)
    return ((Get-AppProcs).Count -eq 0)
}

# Starts the app from $Exe (no argument = normal start with window) and waits for its first decision.
# The window checks are bound to the PID of the process started here.
function Start-AppAndWait([string]$Exe, [string[]]$AppArgs, [double]$WindowSec = 20, [double]$DecisionSec = 60) {
    $mark = Get-LogMark
    $sp = @{ FilePath = $Exe; PassThru = $true; WorkingDirectory = (Split-Path $Exe) }
    if ($AppArgs -and $AppArgs.Count -gt 0) { $sp.ArgumentList = $AppArgs }
    $p = Start-Process @sp
    $script:ExpectPid = $p.Id
    $w = $false
    if (-not ($AppArgs -contains '--tray')) { $w = Wait-Until { (Get-AppWindow) -ne [IntPtr]::Zero -or $p.HasExited } $WindowSec 250; if ($p.HasExited) { $w = $false } }
    $d = $false
    if (-not $p.HasExited) { $d = Wait-Log $mark 'decision: preset|driver error' $DecisionSec }
    return @{ Proc = $p; Mark = $mark; Window = $w; Decision = $d; Exited = $p.HasExited }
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
    if (-not (Test-Path -LiteralPath $File)) { return $null }
    $l = @(Get-Content -LiteralPath $File -ErrorAction SilentlyContinue | Where-Object { $_ -match '^STATS ' } | Select-Object -Last 1)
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
    Remove-Item -LiteralPath $OutFile, "$OutFile.err" -ErrorAction SilentlyContinue
    $p = Start-Process -FilePath $Exe -ArgumentList "--engine $a" -PassThru -WindowStyle Hidden -WorkingDirectory (Split-Path $Exe) -RedirectStandardOutput $OutFile -RedirectStandardError "$OutFile.err"
    $ready = Wait-Until { (Test-Path -LiteralPath $OutFile) -and ((Get-Content -LiteralPath $OutFile -ErrorAction SilentlyContinue | Where-Object { $_ -match 'Filter activated|Error opening filter' }).Count -gt 0) } 15 250
    return @{ Proc = $p; Ready = $ready; Args = $a }
}
