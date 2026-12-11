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
# The roots come from the known folders, not from %ProgramData% / %ProgramW6432% / %ProgramFiles(x86)%: a
# same-user process can override those through HKCU\Environment. On a healthy system the values are the same
# as the environment's. The 64-bit Program Files of a 32-bit host comes from the 64-bit registry view
# (GetFolderPath('ProgramFiles') would give Program Files (x86) there).
function Get-KnownPf64 {
    if ([Environment]::Is64BitProcess -or -not [Environment]::Is64BitOperatingSystem) { return [Environment]::GetFolderPath('ProgramFiles') }
    $k = [Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::LocalMachine, [Microsoft.Win32.RegistryView]::Registry64).OpenSubKey('SOFTWARE\Microsoft\Windows\CurrentVersion')
    try { $v = [string]$k.GetValue('ProgramFilesDir') } finally { if ($k) { $k.Close() } }
    if (-not $v) { throw 'the 64-bit Program Files folder could not be read' }
    return $v
}
$script:PfDir    = Join-Path (Get-KnownPf64) 'TurkishDPI'
$script:PfExe    = Join-Path $script:PfDir 'TurkishDPI.exe'
$script:DataDir  = Join-Path ([Environment]::GetFolderPath('CommonApplicationData')) 'TurkishDPI'
# opt-in: when a caller sets this to an ArrayList, Restore-File adds every destination it wrote (tools\e2e_v30.ps1
# re-owns exactly those); $null = not recorded (the other scripts)
$script:WrittenPaths = $null
$script:LogFile  = Join-Path $script:DataDir 'TurkishDPI.log'
$script:IniFile  = Join-Path $script:DataDir 'TurkishDPI.ini'
$script:WinClass = 'TurkishDPI_main'
# a 32-bit process (x86 candidate) installs into Program Files (x86)
$script:PfDir86  = $null; $script:PfExe86 = $null
$pf86root = $(if ([Environment]::Is64BitOperatingSystem) { [Environment]::GetFolderPath('ProgramFilesX86') } else { '' })
if ($pf86root -and ((Join-Path $pf86root 'TurkishDPI') -ine $script:PfDir)) {
    $script:PfDir86 = Join-Path $pf86root 'TurkishDPI'
    $script:PfExe86 = Join-Path $script:PfDir86 'TurkishDPI.exe'
}
$script:PfSets = @(@{ Key = 'pf'; Dir = $script:PfDir })
if ($script:PfDir86) { $script:PfSets += @{ Key = 'pf86'; Dir = $script:PfDir86 } }
$script:TaskMethod = $null
$script:SidSy    = 'S-1-5-18'
$script:SidBa    = 'S-1-5-32-544'
$script:RunRoot  = $null
$script:KnownExes = @()
$script:ExpectPid = 0
$script:DiagPid = 0
$script:ProbeExe = $null   # NOT named like the -Probe parameter of the scripts (dot-sourcing would overwrite it)
$script:OldConsoleEnc = $null
$script:Abort    = $false
# The calling script sets this to its own $PSCommandPath: the recovery lines below then print a command that can
# be pasted as it stands (quoted, so a path with spaces or non-ASCII letters works); '' = a placeholder is printed
$script:KitScript = ''
function Get-RestoreCmd([string]$RunDir) {
    if ($script:KitScript) { return ('powershell -NoProfile -ExecutionPolicy Bypass -File "' + $script:KitScript + '" -RestoreFrom "' + $RunDir + '"') }
    return ('<script> -RestoreFrom "' + $RunDir + '"')
}

if (-not ('E2E.U' -as [type])) {
    Add-Type -Namespace E2E -Name U -MemberDefinition @'
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string c, string t);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
[DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr w, IntPtr l);
[DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr h, int cmd);
[DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
[DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
[DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern bool WritePrivateProfileStringW(string s, string k, string v, string f);
[DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern uint GetPrivateProfileIntW(string s, string k, int d, string f);
[DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern uint GetLongPathNameW(string s, System.Text.StringBuilder b, uint n);
'@
}

# Top-level windows of one process (diagnostics only, nothing is changed): class | visible | title | for a
# dialog (#32770) the texts of its child controls. Titles and texts are masked by the caller (Hide-Sensitive).
if (-not ('E2E.D' -as [type])) {
    Add-Type -Namespace E2E -Name D -MemberDefinition @'
public delegate bool EnumProc(IntPtr h, IntPtr l);
[DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
[DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr p, EnumProc f, IntPtr l);
[DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, System.Text.StringBuilder s, int n);
[DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, System.Text.StringBuilder s, int n);
[DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
[DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
static string Cls(IntPtr h) { var b = new System.Text.StringBuilder(256); GetClassNameW(h, b, 256); return b.ToString(); }
static string Txt(IntPtr h) { var b = new System.Text.StringBuilder(1024); GetWindowTextW(h, b, 1024); return b.ToString(); }
public static string[] OwnedBy(uint pid) {
    var res = new System.Collections.Generic.List<string>();
    EnumWindows(delegate(IntPtr h, IntPtr l) {
        uint p; GetWindowThreadProcessId(h, out p);
        if (p != pid) return true;
        string c = Cls(h);
        string line = c + " | visible=" + IsWindowVisible(h) + " | title=[" + Txt(h) + "]";
        if (c == "#32770") {
            var texts = new System.Collections.Generic.List<string>();
            EnumChildWindows(h, delegate(IntPtr ch, IntPtr l2) {
                string t = Txt(ch);
                if (t.Length > 0) texts.Add(Cls(ch) + ":[" + t.Replace("\r", " ").Replace("\n", " ") + "]");
                return true;
            }, IntPtr.Zero);
            line += " | texts: " + string.Join(" ", texts.ToArray());
        }
        res.Add(line);
        return true;
    }, IntPtr.Zero);
    return res.ToArray();
}
'@
}
# writes (masked) which top-level windows a process owns: the first thing to know when "the window" is not found
function Write-WindowDiag([int]$ProcId, [string]$Why) {
    $lines = @()
    try { $lines = @([E2E.D]::OwnedBy([uint32]$ProcId)) } catch { $lines = @("enumeration failed: $($_.Exception.Message)") }
    $alive = [bool](Get-Process -Id $ProcId -ErrorAction SilentlyContinue)
    Out-Line ("   window diagnostics ($Why): pid $ProcId alive=$alive, top-level windows owned: $($lines.Count)")
    foreach ($l in $lines) { Out-Line ('      ' + (Hide-Sensitive $l)) }
    $mainSeen = [E2E.U]::FindWindowW($script:WinClass, 'TurkishDPI') -ne [IntPtr]::Zero
    Out-Line ("      FindWindow(class $($script:WinClass), title TurkishDPI) finds a window: $mainSeen")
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
# result files must not carry network identity: [net_<id>] ini section names and MAC addresses are masked
# Every IPv4 and IPv6 address becomes <ip> (a port after it stays; no allowlist), and a path under a user
# profile or holding the user name gets <user> for that part. Called by every Hide-Sensitive AFTER the MAC
# masking (a MAC would otherwise look like an IPv6 address). Not touched: times (17:29:50: two colons, no
# "::"), versions with three parts (2.0.99, 10.0.26300). A four-part version (1.2.3.4) IS masked: no allowlist.
function Hide-Addresses([string]$s) {
    if (-not $s) { return $s }
    $s = [regex]::Replace($s, '(?<![\d.])(?:(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)(?!\.?\d)', '<ip>')
    # IPv6 with "::" (2620:119:53::53, ::1, fe80::1%12) and the full eight-group form
    $s = [regex]::Replace($s, '(?<![\w:.])(?=[0-9A-Fa-f:]*::)[0-9A-Fa-f]{0,4}(?::[0-9A-Fa-f]{0,4}){2,7}(?:%\w+)?(?![\w:])', '<ip>')
    $s = [regex]::Replace($s, '(?<![\w:.])[0-9A-Fa-f]{1,4}(?::[0-9A-Fa-f]{1,4}){7}(?:%\w+)?(?![\w:])', '<ip>')
    $s = [regex]::Replace($s, '(?i)(\\Users\\)[^\\/\r\n\t"'':*?<>|]+', '${1}<user>')
    $s = [regex]::Replace($s, '(?i)(/Users/|/home/)[^\\/\r\n\t"'':*?<>|]+', '${1}<user>')
    if ($env:USERNAME -and $env:USERNAME.Length -ge 3) { $s = [regex]::Replace($s, [regex]::Escape($env:USERNAME), '<user>', 'IgnoreCase') }
    return $s
}
function Hide-Sensitive([string]$s) {
    $s = [regex]::Replace($s, '\[net_[0-9A-Za-z]+\]', '[net_****]')
    $s = [regex]::Replace($s, '(?i)\b[0-9a-f]{2}([:-])[0-9a-f]{2}(\1[0-9a-f]{2}){4}\b', 'xx:xx:xx:xx:xx:xx')
    return (Hide-Addresses $s)
}
function Out-Line([string]$s) {
    $s = Hide-Sensitive $s
    Write-Host $s
    if ($script:OutFile) { try { Add-Content -LiteralPath $script:OutFile -Value $s -Encoding UTF8 } catch { } }
}
# A fresh, uniquely named result file (and its .json) in a folder under the user's TEMP. CreateNew never
# follows or reuses an existing path, so a planted link cannot redirect what the elevated script writes.
function New-ResultFile([string]$Prefix) {
    $dir = Join-Path $env:TEMP 'TurkishDPI-e2e-results'
    if (Test-Path -LiteralPath $dir) {
        if ((Get-Item -LiteralPath $dir -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "$dir is a link" }
    } else { [void][IO.Directory]::CreateDirectory($dir) }
    $base = Join-Path $dir ("$Prefix-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
    foreach ($ext in '.txt', '.json') { [IO.File]::Open($base + $ext, 'CreateNew', 'Write', 'None').Dispose() }
    return ($base + '.txt')
}
# -Work: a custom folder must sit directly in ProgramData / Program Files / the Windows folder or inside
# another protected folder (the folder itself is checked or created protected by Get-ProtectedDir). '' = fine.
function Test-WorkLocation([string]$Work) {
    $parent = (Split-Path -Parent ([IO.Path]::GetFullPath($Work))).TrimEnd('\')
    foreach ($ok in $env:ProgramData, $env:ProgramFiles, $env:ProgramW6432, $env:SystemRoot) {
        if ($ok -and $parent -ieq $ok.TrimEnd('\')) { return '' }
    }
    if ((Test-Path -LiteralPath $parent) -and -not (Test-ProtectedDir $parent)) { return '' }
    return "the parent folder $parent is neither ProgramData / Program Files / the Windows folder nor a protected folder"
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
        if ($wp -ne $script:ExpectPid) {
            if ($script:DiagPid -ne $script:ExpectPid) { $script:DiagPid = $script:ExpectPid; Write-WindowDiag $script:ExpectPid 'probe refused' }
            $script:ProbeOut = @("the window belongs to pid $wp, not to the process we started ($($script:ExpectPid))"); return 98
        }
    }
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { if (-not $script:OldConsoleEnc) { $script:OldConsoleEnc = [Console]::OutputEncoding }; [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }
    $script:ProbeOut = @(& $script:ProbeExe @args 2>&1 | ForEach-Object { "$_" })
    $rc = $LASTEXITCODE
    $ErrorActionPreference = $old
    return $rc
}
function Restore-Console { if ($script:OldConsoleEnc) { try { [Console]::OutputEncoding = $script:OldConsoleEnc } catch { } } }
# presses the first invokable/toggleable control whose name starts with $Name (static texts are skipped)
function Press([string]$Name) { return (Invoke-Probe invoke $Name button) }
function Get-UiDump { [void](Invoke-Probe dump); return ($script:ProbeOut -join "`n") }

# ---------- window ----------
# NOTE: PowerShell 5.1 turns $null into "" for a string parameter of a P/Invoke method, and FindWindowW then
# only matches windows with an EMPTY title (the app's window is titled "TurkishDPI": never found). A real
# NULL title (match any) needs [NullString]::Value.
function Find-MainWindow { return [E2E.U]::FindWindowW($script:WinClass, [NullString]::Value) }
function Get-WindowPid {
    $h = Find-MainWindow
    if ($h -eq [IntPtr]::Zero) { return 0 }
    [uint32]$p = 0
    [void][E2E.U]::GetWindowThreadProcessId($h, [ref]$p)
    return [int]$p
}
# the main window, only if it belongs to the process we expect (else Zero)
function Get-AppWindow {
    $h = Find-MainWindow
    if ($h -eq [IntPtr]::Zero) { return $h }
    if ($script:ExpectPid -gt 0 -and (Get-WindowPid) -ne $script:ExpectPid) { return [IntPtr]::Zero }
    return $h
}
# A minimized or hidden window is not laid out by the app (2.x/3.0 apply_view returns while the window is not
# visible: no update banner button exists until it is shown again). As a user would: restore / show the window
# of OUR pid (Get-AppWindow keeps the pid rule), bring it forward, give it a moment. $true when it had to act.
function Ensure-WindowReady([string]$Why = '') {
    $h = Get-AppWindow
    if ($h -eq [IntPtr]::Zero) { return $false }
    $min = [E2E.U]::IsIconic($h); $vis = [E2E.U]::IsWindowVisible($h)
    if ($vis -and -not $min) { return $false }
    Out-Line ("   WARN: the app window was " + $(if ($min) { 'minimized' } else { 'hidden' }) + " before $Why : restoring it as a user would")
    [void][E2E.U]::ShowWindow($h, $(if ($min) { 9 } else { 5 }))
    [void][E2E.U]::SetForegroundWindow($h)
    Start-Sleep -Milliseconds 1500
    return $true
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
    try {
        $i = Get-Item -LiteralPath $script:LogFile -ErrorAction Stop
        $fs = [IO.File]::Open($script:LogFile, 'Open', 'Read', 'ReadWrite')
        try {
            $len = $fs.Length
            $n = [int][Math]::Min(64, $len)
            $tail = ''
            if ($n -gt 0) { [void]$fs.Seek($len - $n, 'Begin'); $b = New-Object byte[] $n; [void]$fs.Read($b, 0, $n); $tail = [BitConverter]::ToString($b) }
        } finally { $fs.Dispose() }
        return @{ Len = [long]$len; Created = $i.CreationTimeUtc.Ticks; Tail = $tail }
    } catch { return @{ Len = 0; Created = 0; Tail = '' } }
}
# does $File still hold the same content up to $Mark.Len (length and the 64 bytes before it)?
function Test-LogTail([string]$File, $Mark) {
    if ($Mark.Len -le 0) { return $true }
    try {
        $fs = [IO.File]::Open($File, 'Open', 'Read', 'ReadWrite')
        try {
            if ($fs.Length -lt $Mark.Len) { return $false }
            $n = [int][Math]::Min(64, $Mark.Len)
            [void]$fs.Seek($Mark.Len - $n, 'Begin'); $b = New-Object byte[] $n; [void]$fs.Read($b, 0, $n)
            return ([BitConverter]::ToString($b) -eq $Mark.Tail)
        } finally { $fs.Dispose() }
    } catch { return $false }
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
    $m = $Mark; if ($m -isnot [hashtable]) { $m = @{ Len = [long]$Mark; Created = 0; Tail = '' } }
    if (-not $m.ContainsKey('Tail')) { $m.Tail = '' }
    $text = ''
    $cur = Get-Item -LiteralPath $script:LogFile -ErrorAction SilentlyContinue
    $old = Get-Item -LiteralPath ($script:LogFile + '.old') -ErrorAction SilentlyContinue
    # the file continues if its length is not below the mark and the bytes before the mark are the same
    # (a same-named file re-created within seconds inherits the creation time: NTFS tunnelling)
    $continues = $cur -and ($m.Created -eq 0 -or $cur.CreationTimeUtc.Ticks -eq $m.Created) -and ($cur.Length -ge $m.Len) -and (Test-LogTail $cur.FullName $m)
    if ($continues) {
        $text = Read-LogTail $cur.FullName $m.Len
    } else {
        # rotated since the mark: the old file from the mark (all of it if it is not the marked one), then the new file
        if ($old) {
            if (($m.Len -gt 0 -and (Test-LogTail $old.FullName $m)) -or ($m.Created -ne 0 -and $old.CreationTimeUtc.Ticks -eq $m.Created)) { $text = Read-LogTail $old.FullName $m.Len }
            else { $text = Read-LogTail $old.FullName 0 }
        }
        if ($cur) { $text += "`n" + (Read-LogTail $cur.FullName 0) }
    }
    return @($text -split "`r?`n" | Where-Object { $_ })
}
function Select-LogSince($Mark, [string]$Pattern) { return @(Get-LogSince $Mark | Where-Object { $_ -match $Pattern }) }
function Wait-Log($Mark, [string]$Pattern, [double]$Sec, [int]$PollMs = 200) {
    return (Wait-Until { @(Select-LogSince $Mark $Pattern).Count -gt 0 } $Sec $PollMs)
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
    if ($script:PfExe86 -and $path -ieq $script:PfExe86) { return $true }
    if ($script:RunRoot -and $path.StartsWith($script:RunRoot.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) { return $true }
    foreach ($k in $script:KnownExes) { if ($path -ieq $k) { return $true } }
    return $false
}
function Test-PreviewProc($p) { return ([string]$p.CommandLine -match '--ui-preview') }
# elevation of another process: $true / $false, $null when its token cannot be read
function Test-ProcElevated([int]$ProcId) {
    if (-not ('E2E.Tok' -as [type])) {
        Add-Type -Namespace E2E -Name Tok -MemberDefinition @'
[DllImport("kernel32.dll", SetLastError=true)] public static extern IntPtr OpenProcess(uint a, bool i, uint p);
[DllImport("kernel32.dll")] public static extern bool CloseHandle(IntPtr h);
[DllImport("advapi32.dll", SetLastError=true)] public static extern bool OpenProcessToken(IntPtr p, uint a, out IntPtr t);
[DllImport("advapi32.dll", SetLastError=true)] public static extern bool GetTokenInformation(IntPtr t, int c, out int v, int l, out int r);
public static int Elevated(uint pid) {
    IntPtr p = OpenProcess(0x1000, false, pid);   // PROCESS_QUERY_LIMITED_INFORMATION
    if (p == IntPtr.Zero) return -1;
    IntPtr t; int r = -1;
    if (OpenProcessToken(p, 8, out t)) {          // TOKEN_QUERY
        int v, n;
        if (GetTokenInformation(t, 20, out v, 4, out n)) r = (v != 0) ? 1 : 0;   // TokenElevation
        CloseHandle(t);
    }
    CloseHandle(p);
    return r;
}
'@
    }
    $r = [E2E.Tok]::Elevated([uint32]$ProcId)
    if ($r -lt 0) { return $null }
    return ($r -eq 1)
}
# TurkishDPI processes that are neither ours nor --ui-preview windows, each with Blocks/Why. One blocks the
# restore when it could interfere: elevated (or its elevation unreadable), its image in a Program Files
# TurkishDPI folder or in an e2e run folder, or its path unreadable. An UNELEVATED process from another folder
# cannot: the app's single-instance mutex lives in a private namespace whose boundary holds the Administrators
# SID (only an elevated token can create or open it; DACL BA/SY), and the data folder is admin-only - so it is
# only noted (e.g. another tool's unelevated --help or --engine argument check).
function Get-ForeignTdpi {
    $out = @()
    foreach ($p in @(Get-AllTdpi | Where-Object { -not (Test-PreviewProc $_) -and -not (Test-OurProc $_) })) {
        $path = [string]$p.ExecutablePath
        $why = @()
        if (-not $path) { $why += 'path unreadable' }
        else {
            foreach ($set in $script:PfSets) { if ($path.StartsWith($set.Dir.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) { $why += "image in $($set.Dir)" } }
            if ($path -match '(?i)\\TurkishDPI-e2e\\run-[^\\]+\\') { $why += 'image in an e2e run folder' }
        }
        $el = Test-ProcElevated $p.ProcessId
        if ($el -eq $true) { $why += 'elevated' } elseif ($null -eq $el) { $why += 'elevation unreadable' }
        $out += New-Object PSObject -Property @{ Proc = $p; Blocks = ($why.Count -gt 0); Why = ($why -join ', ') }
    }
    return $out
}
# our processes (apps, engines, our own selftests); --ui-preview windows are never touched
function Get-AppProcs { return @(Get-AllTdpi | Where-Object { (Test-OurProc $_) -and -not (Test-PreviewProc $_) }) }
function Get-OurApps { return @(Get-AppProcs | Where-Object { $_.CommandLine -notmatch '--engine' -and $_.CommandLine -notmatch '--selftest' }) }
# real app instances that are NOT ours (they hold the single-instance mutex and would be tested instead of the candidate)
function Get-ForeignApps { return @(Get-AllTdpi | Where-Object { -not (Test-OurProc $_) -and -not (Test-PreviewProc $_) -and $_.CommandLine -notmatch '--engine' -and $_.CommandLine -notmatch '--selftest' }) }

# elevated engines of other checkouts would divert traffic during the run (neither ours nor the installed app's child)
function Get-ForeignEngines { return @(Get-AllTdpi | Where-Object { -not (Test-OurProc $_) -and -not (Test-PreviewProc $_) -and $_.CommandLine -match '--engine' }) }

# ---------- counting the output of a function / script block (PowerShell 5.1) ----------
# A function or script block that returns ONE object hands back that object, not a one-element array,
# and in PowerShell 5.1 a single PSCustomObject or CimInstance has NO .Count (it is $null): so
# "(Get-AppProcs).Count -gt 0" is FALSE while exactly one process runs. Every count, "any?" and
# "first item" taken on such output goes through these helpers (or @(...)); tools\e2e_helpers_test.ps1
# feeds them one-element results of both kinds.
function Get-CountOf([scriptblock]$List) { return @(& $List | Where-Object { $null -ne $_ }).Count }
function Test-AnyIn([scriptblock]$List) { return (@(& $List | Where-Object { $null -ne $_ }).Count -gt 0) }
# $true when the list's FIRST element has the property $Prop equal to $Want (no element: $false)
function Test-FirstIs([scriptblock]$List, [string]$Prop, $Want) {
    $a = @(& $List | Where-Object { $null -ne $_ })
    return ($a.Count -gt 0 -and $a[0].$Prop -eq $Want)
}
# throws $Message when $List yields anything (a safety guard: "none of ours may run now")
function Assert-NoneIn([scriptblock]$List, [string]$Message) {
    $a = @(& $List | Where-Object { $null -ne $_ })
    if ($a.Count -gt 0) { throw ($Message + ' (' + (@($a | ForEach-Object { [string]$_.ProcessId }) -join ', ') + ')') }
}
# the engines among $Procs (Win32_Process objects) whose parent is $AppPid
function Select-EngineOf($Procs, [int]$AppPid) {
    return @(@($Procs) | Where-Object { $_ -and [int]$_.ParentProcessId -eq $AppPid -and [string]$_.CommandLine -match '--engine' })
}
# every TurkishDPI.exe (no parent filter), one line each: pid, parent, ours or not, engine or not, start time
function Get-TdpiListing {
    $all = @(Get-AllTdpi)
    if ($all.Count -eq 0) { return @('TurkishDPI processes: none') }
    return @($all | ForEach-Object {
        $kind = $(if ([string]$_.CommandLine -match '--engine') { 'engine' } elseif ([string]$_.CommandLine -match '--selftest') { 'selftest' } elseif (Test-PreviewProc $_) { 'preview' } else { 'app' })
        $st = $(if ($_.CreationDate) { $_.CreationDate.ToString('HH:mm:ss') } else { '?' })
        ('TurkishDPI process pid={0} parent={1} {2} {3} started={4}' -f $_.ProcessId, $_.ParentProcessId, $(if (Test-OurProc $_) { 'ours' } else { 'not-ours' }), $kind, $st)
    })
}

# exit 2 when anything foreign would disturb the run
function Assert-NoForeignProcs {
    $f = @(Get-ForeignApps) + @(Get-ForeignEngines)
    if ($f.Count -gt 0) {
        Write-Host 'ERROR: TurkishDPI processes that this script does not own are running (an app holds the single-instance mutex, an engine diverts traffic):'
        $f | ForEach-Object { Write-Host "   $($_.ProcessId) $($_.ExecutablePath) $($_.CommandLine)" }
        exit 2
    }
}

# The app first, then whatever is left (its engine): killing the engine first
# would make the app start a new one that is orphaned when the app is killed.
# Returns $true when none of OUR processes is left.
function Stop-AllApp {
    foreach ($p in @(Get-AppProcs | Where-Object { $_.CommandLine -notmatch '--engine' })) {
        Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue
    }
    Start-Sleep -Seconds 2
    foreach ($p in @(Get-AppProcs)) { Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }
    [void](Wait-Until { -not (Test-AnyIn { Get-AppProcs }) } 8 250)
    return (-not (Test-AnyIn { Get-AppProcs }))
}
function Get-FileSha([string]$Path) {
    try { return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path -ErrorAction Stop).Hash } catch { return $null }
}
# Like Get-FileSha, but reads with FileShare ReadWrite+Delete and says WHY it failed. The running app keeps its
# exe open with DELETE access (and, after an update rollback, that same handle IS its lock), which makes a
# FileShare.Read open (Get-FileHash) fail with a sharing violation although the bytes are fine. Read access
# only: nothing is ever written. Returns @{ Sha = <upper hex or $null>; Error = <text or ''> }.
function Get-FileShaEx([string]$Path) {
    $fs = $null
    try {
        $fs = New-Object IO.FileStream($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, ([IO.FileShare]'ReadWrite, Delete'))
        $h = [Security.Cryptography.SHA256]::Create()
        try { $b = $h.ComputeHash($fs) } finally { $h.Dispose() }
        return @{ Sha = ([BitConverter]::ToString($b)).Replace('-', ''); Error = '' }
    } catch {
        $m = [string]$_.Exception.Message
        if ($_.Exception.InnerException) { $m = [string]$_.Exception.InnerException.Message }
        return @{ Sha = $null; Error = ($m -replace '\s+', ' ') }
    } finally { if ($fs) { $fs.Dispose() } }
}
# Pure: the verdict text of a hash comparison that tells "could not read" from "different bytes".
# Returns @{ Ok; Unreadable; Text } - Text is for the check line (an error text, or the first 16 hex of both).
function Compare-ShaResult([string]$Got, [string]$Expected, [string]$Err = '') {
    if (-not $Got) { return @{ Ok = $false; Unreadable = $true; Text = "could not be read: $(if ($Err) { $Err } else { 'no error text' })" } }
    if (-not $Expected) { return @{ Ok = $false; Unreadable = $false; Text = 'no expected hash recorded' } }
    $g = $Got.ToUpperInvariant(); $e = $Expected.ToUpperInvariant()
    if ($g -eq $e) { return @{ Ok = $true; Unreadable = $false; Text = "same hash $($g.Substring(0, [Math]::Min(16, $g.Length)))" } }
    return @{ Ok = $false; Unreadable = $false; Text = "different hash: got $($g.Substring(0, [Math]::Min(16, $g.Length))) expected $($e.Substring(0, [Math]::Min(16, $e.Length)))" }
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
function Get-TaskXmlText([string]$Name = $script:TaskName) { try { return ((Export-ScheduledTask -TaskName $Name -ErrorAction Stop) | Out-String) } catch { return $null } }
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
function Get-CurrentTaskNorm([string]$Name = $script:TaskName) { $t = Get-TaskXmlText $Name; if ($t) { return (Get-TaskNormSha $t) }; return $null }

# ---------- state snapshot and restore ----------
# Everything is copied into <RunDir>\backup (protected folder) and VERIFIED by SHA-256; the hashes are
# also kept in memory and in <RunDir>\manifest.json. $s.Errors lists whatever could not be saved.
function Save-State([string]$RunDir) {
    $bk = Join-Path $RunDir 'backup'
    New-Item -ItemType Directory -Force $bk | Out-Null
    $s = @{ BackupDir = $bk; RunDir = $RunDir; Errors = @(); Touched = $false }
    $s.Procs = @(Get-OurApps | ForEach-Object { @{ Path = $_.ExecutablePath; Cmd = $_.CommandLine } })
    $s.Pf = @{}
    foreach ($set in $script:PfSets) {
        $e = @{ Dir = $set.Dir; Existed = (Test-Path -LiteralPath $set.Dir); Files = @{} }
        $dest = Join-Path $bk $set.Key
        New-Item -ItemType Directory -Force $dest | Out-Null
        if ($e.Existed) {
            foreach ($f in (Get-ChildItem -LiteralPath $set.Dir -File -ErrorAction SilentlyContinue)) {
                $sha = Get-FileSha $f.FullName
                if (-not $sha) { $s.Errors += "cannot hash $($f.FullName)"; continue }
                $e.Files[$f.Name] = $sha
                try { Copy-Item -LiteralPath $f.FullName -Destination $dest -Force -ErrorAction Stop } catch { $s.Errors += "cannot copy $($f.FullName): $($_.Exception.Message)" }
                if ((Get-FileSha (Join-Path $dest $f.Name)) -ne $sha) { $s.Errors += "backup copy of $($f.FullName) does not match" }
            }
        }
        $s.Pf[$set.Key] = $e
    }
    $s.PfVersion = Get-FileVer $script:PfExe
    $t = Get-LogonTask
    $s.TaskPresent = [bool]$t
    $s.TaskDesc = Get-TaskDesc
    $s.TaskXmlSha = $null; $s.TaskNormSha = $null
    $s.TaskXmlFile = Join-Path $bk 'task.xml'
    if ($t) {
        $xml = Get-TaskXmlText
        if (-not $xml) { $s.Errors += 'the logon task exists but its XML could not be exported' }
        else {
            [IO.File]::WriteAllText($s.TaskXmlFile, $xml, [Text.Encoding]::Unicode)   # UTF-16, closed
            $s.TaskXmlSha = Get-FileSha $s.TaskXmlFile
            $s.TaskNormSha = Get-TaskNormSha $xml
            if (-not $s.TaskNormSha) { $s.Errors += 'task.xml is not parsable XML' }
        }
    }
    [void](Save-Ini $s 'prestop')
    return $s
}
# Copies the ini into the backup: the first time before anything is stopped ('prestop'), again after
# the app stopped ('afterstop': no torn copy). Every copy gets its OWN file (TurkishDPI.ini.<tag>), a
# good earlier copy is never overwritten. The restore uses the newest GOOD copy ($s.IniBackup,
# $s.IniSha); when two good copies differ, both are kept and that is said. Returns $true when this
# copy is good (also when there is no ini at all).
function Save-Ini($s, [string]$Tag = '') {
    if (-not $s.ContainsKey('IniCopies')) { $s.IniCopies = @() }
    if (-not $Tag) { $Tag = 'copy' + ($s.IniCopies.Count + 1) }
    $file = Join-Path $s.BackupDir ("TurkishDPI.ini.$Tag")
    if (Test-Path -LiteralPath $file) { $file = Join-Path $s.BackupDir ("TurkishDPI.ini.$Tag-" + [guid]::NewGuid().ToString('N').Substring(0, 6)) }
    $exists = Test-Path -LiteralPath $script:IniFile
    if ($s.IniCopies.Count -eq 0 -and -not $s.ContainsKey('IniSha')) { $s.IniExisted = $exists; $s.IniSha = $null; $s.IniBackup = $null }
    if (-not $exists) {
        if ($s.IniExisted) { $s.Errors += "the ini vanished before the $Tag copy"; return $false }
        return $true
    }
    if (-not $s.IniExisted) { $s.Errors += "the ini appeared after the first copy ($Tag): not restored"; return $false }
    # the app may write the ini while it runs: copy until the source and the copy agree (3 tries)
    $sha = $null
    for ($i = 0; $i -lt 3 -and -not $sha; $i++) {
        try { [IO.File]::Copy($script:IniFile, $file, $true) } catch { $s.Errors += "cannot copy the ini ($Tag): $($_.Exception.Message)"; break }
        $c = Get-FileSha $file
        if ($c -and $c -eq (Get-FileSha $script:IniFile)) { $sha = $c }
    }
    if (-not $sha) {
        $s.Errors += "the ini could not be copied consistently ($Tag; is the app still writing it?)"
        if ($s.IniBackup) { Out-Line "   the $Tag copy of the ini failed: the restore keeps the earlier good copy $(Split-Path -Leaf $s.IniBackup)" }
        return $false
    }
    if ($s.IniSha -and $s.IniSha -ne $sha) {
        Out-Line "   the ini changed between $(Split-Path -Leaf $s.IniBackup) and the $Tag copy: both are kept, the restore uses the $Tag copy"
    }
    $s.IniCopies += @{ Tag = $Tag; File = $file; Sha = $sha }
    $s.IniBackup = $file
    $s.IniSha = $sha
    return $true
}
function Save-Manifest($s) {
    $pf = @{}
    foreach ($k in $s.Pf.Keys) { $pf[$k] = @{ dir = $s.Pf[$k].Dir; existed = $s.Pf[$k].Existed; files = $s.Pf[$k].Files } }
    $m = @{ pf = $pf; pfVersion = $s.PfVersion; taskPresent = $s.TaskPresent; taskDesc = $s.TaskDesc
            taskXmlSha = $s.TaskXmlSha; taskNormSha = $s.TaskNormSha; iniExisted = $s.IniExisted; iniSha = $s.IniSha
            iniBackupName = $(if ($s.IniBackup) { Split-Path -Leaf $s.IniBackup } else { $null })
            procs = @($s.Procs | ForEach-Object { @{ path = $_.Path; cmd = $_.Cmd } }); saved = (Get-Date -Format s) }
    # opt-in (tools\e2e_updtest.ps1 only): the restore also empties the stage folder and puts back the data
    # folder's other files, and starts the installed app only when both are verified (Restore-State)
    if ($s.ContainsKey('UpdateRehearsal') -and $s.UpdateRehearsal) {
        $m.updateRehearsal = $true
        $m.dataFiles = $(if ($s.ContainsKey('DataFiles')) { $s.DataFiles } else { @{} })
    }
    $file = Join-Path $s.RunDir 'manifest.json'
    try {
        $m | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $file -Encoding UTF8
        $j = Get-Content -LiteralPath $file -Raw | ConvertFrom-Json
        return ($j -and $j.saved -eq $m.saved -and $j.pf)
    } catch { return $false }
}
# the in-memory state of a run folder written by Save-Manifest (for -RestoreFrom)
function Read-Manifest([string]$RunDir) {
    if ((Split-Path -Leaf $RunDir) -notlike 'run-*') { throw "$RunDir is not a run-* folder" }
    $why = Test-ProtectedDir $RunDir
    if ($why) { throw "$RunDir is not a protected run folder: $why" }
    $j = Get-Content -LiteralPath (Join-Path $RunDir 'manifest.json') -Raw | ConvertFrom-Json
    $s = @{ RunDir = $RunDir; BackupDir = (Join-Path $RunDir 'backup'); Errors = @(); Touched = $true; Saved = [string]$j.saved }
    $s.Pf = @{}
    foreach ($p in $j.pf.PSObject.Properties) {
        $e = @{ Dir = [string]$p.Value.dir; Existed = [bool]$p.Value.existed; Files = @{} }
        if ($p.Value.files) { foreach ($f in $p.Value.files.PSObject.Properties) { $e.Files[$f.Name] = [string]$f.Value } }
        $s.Pf[$p.Name] = $e
    }
    $s.PfVersion = $j.pfVersion; $s.TaskPresent = [bool]$j.taskPresent; $s.TaskDesc = [string]$j.taskDesc
    $s.TaskXmlSha = $j.taskXmlSha; $s.TaskNormSha = $j.taskNormSha; $s.TaskXmlFile = Join-Path $s.BackupDir 'task.xml'
    $s.IniExisted = [bool]$j.iniExisted; $s.IniSha = $j.iniSha
    $bn = $(if ($j.iniBackupName) { [string]$j.iniBackupName } else { 'TurkishDPI.ini' })   # older run folders: one copy named TurkishDPI.ini
    if ($bn -match '[\\/]' -or $bn -notlike 'TurkishDPI.ini*') { throw "manifest names an odd ini backup: $bn" }
    $s.IniBackup = Join-Path $s.BackupDir $bn
    $s.Procs = @($j.procs | Where-Object { $_ } | ForEach-Object { @{ Path = [string]$_.path; Cmd = [string]$_.cmd } })
    if ($j.updateRehearsal) {
        $s.UpdateRehearsal = $true
        $s.DataFiles = @{}
        if ($j.dataFiles) { foreach ($f in $j.dataFiles.PSObject.Properties) { $s.DataFiles[$f.Name] = [string]$f.Value } }
    }
    return $s
}

# ---------- update rehearsal (opt-in: $s.UpdateRehearsal, set only by tools\e2e_updtest.ps1) ----------
# The data folder's files other than the ini, the log and the stage folder, relative path -> SHA-256, each
# copied to backup\data\<relative path>. Taken after the installed app stopped. Links are refused.
function Test-DataRel([string]$Rel) {
    return -not ($Rel -match '(^|\\)\.\.(\\|$)' -or $Rel -match '^[\\/]|:' -or $Rel -ieq 'TurkishDPI.ini' -or $Rel -like 'TurkishDPI.log*' -or $Rel -like 'update\*' -or $Rel -ieq 'update')
}
function Save-DataFiles($s) {
    $s.DataFiles = @{}
    $root = $script:DataDir.TrimEnd('\')
    $dest = Join-Path $s.BackupDir 'data'
    New-Item -ItemType Directory -Force $dest | Out-Null
    foreach ($f in @(Get-ChildItem -LiteralPath $root -Recurse -Force -File -ErrorAction Stop)) {
        $rel = $f.FullName.Substring($root.Length + 1)
        if (-not (Test-DataRel $rel)) { continue }
        if ($f.Attributes -band [IO.FileAttributes]::ReparsePoint) { $s.Errors += "data folder entry is a link: $rel"; continue }
        $sha = Get-FileSha $f.FullName
        $to = Join-Path $dest $rel
        New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
        Copy-Item -LiteralPath $f.FullName -Destination $to -Force
        if (-not $sha -or (Get-FileSha $to) -ne $sha) { $s.Errors += "data folder file $rel could not be backed up consistently"; continue }
        $s.DataFiles[$rel] = $sha
    }
}
# Empties the stage folder (%ProgramData%\TurkishDPI\update): files directly in it are deleted (never a
# link is followed, no sub-folder is entered), retried $Tries times. '' when the folder is verifiably empty
# or absent afterwards, else the reason.
function Clear-StageVerified([int]$Tries = 10) {
    $why = ''
    for ($i = 0; $i -lt $Tries; $i++) {
        if (-not (Test-Path -LiteralPath $script:StageDir)) { return '' }
        try { $items = @(Get-ChildItem -LiteralPath $script:StageDir -Force -ErrorAction Stop) }
        catch { $why = "cannot list the stage folder: $($_.Exception.Message)"; Start-Sleep -Milliseconds 500; continue }
        if ($items.Count -eq 0) { return '' }
        foreach ($it in $items) {
            if ($it.PSIsContainer -or ($it.Attributes -band [IO.FileAttributes]::ReparsePoint)) { continue }
            try { $it.Attributes = 'Normal'; $it.Delete() } catch { }
        }
        $why = 'still holds: ' + ((@(Get-ChildItem -LiteralPath $script:StageDir -Force -ErrorAction SilentlyContinue) | ForEach-Object { $_.Name }) -join ', ')
        Start-Sleep -Milliseconds 500
    }
    return "the stage folder $($script:StageDir) is not empty after $Tries attempts ($why)"
}
# Puts back the backed-up data files; returns the problems (files added during the run are only noted).
function Restore-DataFiles($s) {
    $problems = @()
    foreach ($rel in @($s.DataFiles.Keys)) {
        if (-not (Test-DataRel $rel)) { $problems += "manifest names an odd data file: $rel"; continue }
        $dst = Join-Path $script:DataDir $rel
        if ((Get-FileSha $dst) -ne $s.DataFiles[$rel]) {
            New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null
            $r = Restore-File (Join-Path (Join-Path $s.BackupDir 'data') $rel) $dst $s.DataFiles[$rel]
            if ($r) { $problems += $r } else { Out-Line "   restored: data folder $rel" }
        }
    }
    return $problems
}
# The checks that must hold before the owner's app may start after an update rehearsal: stage folder empty,
# ini and data files equal to the snapshot. Returns the reasons (empty = fine).
function Get-RehearsalGate($s) {
    $bad = @()
    $st = Clear-StageVerified 3
    if ($st) { $bad += $st }
    if ($s.IniExisted -and (Get-FileSha $script:IniFile) -ne $s.IniSha) { $bad += 'the ini is not the snapshot''s' }
    # a test exe left in Program Files would be what the logon task starts
    foreach ($k in @($s.Pf.Keys)) {
        foreach ($n in @($s.Pf[$k].Files.Keys)) {
            if ((Get-FileSha (Join-Path $s.Pf[$k].Dir $n)) -ne $s.Pf[$k].Files[$n]) { $bad += "$(Join-Path $s.Pf[$k].Dir $n) is not the snapshot's" }
        }
    }
    foreach ($rel in @($s.DataFiles.Keys)) {
        if ((Get-FileSha (Join-Path $script:DataDir $rel)) -ne $s.DataFiles[$rel]) { $bad += "data folder $rel is not the snapshot's" }
    }
    return $bad
}

function Show-State($s, [string]$Title) {
    Out-Line "-- $Title"
    foreach ($k in ($s.Pf.Keys | Sort-Object)) {
        $e = $s.Pf[$k]
        Out-Line ("   {0}: {1}; files: {2}" -f $e.Dir, $(if ($e.Existed) { 'exists' } else { 'did not exist' }), (($e.Files.Keys | Sort-Object | ForEach-Object { $_ + ' ' + ([string]$e.Files[$_]).Substring(0, [Math]::Min(16, ([string]$e.Files[$_]).Length)) }) -join ', '))
    }
    Out-Line "   installed version (64-bit location): $($s.PfVersion)"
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
    $err = $null
    try {
        [IO.File]::Copy($Src, $tmp, $false)
        if ((Get-FileSha $tmp) -ne $Sha) { throw 'the temporary copy does not match' }
        if (Test-Path -LiteralPath $Dst) { [IO.File]::Replace($tmp, $Dst, [NullString]::Value) } else { [IO.File]::Move($tmp, $Dst) }
    } catch { $err = $_.Exception.Message }
    $note = Resolve-Temp $tmp $Dst $Sha
    if ((Get-FileSha $Dst) -eq $Sha) {
        if ($null -ne $script:WrittenPaths) { [void]$script:WrittenPaths.Add($Dst) }
        return $null
    }
    if ($err) { return "could not restore ${Dst}: $err $note" }
    return "$Dst differs from the recorded copy after the restore $note"
}
# A verified temporary copy is NEVER deleted while the destination is missing (File.Replace can fail after
# the original was moved away): it is moved into place instead. Returns a note or $null.
function Resolve-Temp([string]$Tmp, [string]$Dst, [string]$Sha) {
    if (-not (Test-Path -LiteralPath $Tmp)) { return $null }
    if (Test-Path -LiteralPath $Dst) { Remove-Item -LiteralPath $Tmp -Force -ErrorAction SilentlyContinue; return $null }
    if ((Get-FileSha $Tmp) -eq $Sha) {
        try { [IO.File]::Move($Tmp, $Dst); return '(the verified temporary copy was moved into place)' }
        catch { return "(the verified copy is KEPT at $Tmp : $($_.Exception.Message))" }
    }
    return "(the destination is missing; the temporary file $Tmp is KEPT, its hash is not the recorded one)"
}

function Restore-Task($s, [ref]$problems) {
    $now = Get-CurrentTaskNorm
    if ($s.TaskPresent) {
        if ($now -and $now -eq $s.TaskNormSha) { return }
        if ((Get-FileSha $s.TaskXmlFile) -ne $s.TaskXmlSha) { $problems.Value += 'the task.xml backup does not match its recorded hash: logon task NOT restored'; return }
        $xml = [IO.File]::ReadAllText($s.TaskXmlFile)
        $r = New-TaskFromXml $script:TaskName $xml $s.TaskNormSha $s.BackupDir $script:TaskMethod
        foreach ($l in $r.Log) { Out-Line "   task restore: $l" }
        if ($r.Method) { Out-Line "   restored: logon task (method: $($r.Method))" }
        else { $problems.Value += ('the logon task could not be re-created by any method (' + ($r.Log -join ' | ') + ')') }
    } elseif (Get-LogonTask) {
        & "$env:SystemRoot\System32\schtasks.exe" /Delete /F /TN $script:TaskName 2>&1 | Out-Null
        Out-Line '   removed: logon task created during the test (there was none before)'
        if (Get-LogonTask) { $problems.Value += 'logon task created by the test could not be removed' }
    }
}
# Creates task $Name from exported XML; tries, in order, schtasks /Create /XML (what the app uses), the same XML
# with account SIDs replaced by DOMAIN\user (the app notes that a bare SID is rejected in that form) and
# Register-ScheduledTask -Xml. After each attempt the normalised export must equal $ExpectNorm; the first
# that matches wins. Returns @{ Method; Log }.
function New-TaskFromXml([string]$Name, [string]$XmlText, [string]$ExpectNorm, [string]$WorkDir, [string]$Prefer) {
    $methods = @('schtasks-xml', 'schtasks-xml-account-names', 'register-scheduledtask')
    if ($Prefer -and ($methods -contains $Prefer)) { $methods = @($Prefer) + @($methods | Where-Object { $_ -ne $Prefer }) }
    $log = @()
    foreach ($m in $methods) {
        $file = Join-Path $WorkDir ('task-' + [guid]::NewGuid().ToString('N').Substring(0, 8) + '.xml')
        try {
            if ($m -eq 'register-scheduledtask') {
                Register-ScheduledTask -TaskName $Name -Xml $XmlText -Force -ErrorAction Stop | Out-Null
            } else {
                $text = $XmlText
                if ($m -eq 'schtasks-xml-account-names') { $text = Convert-TaskXmlUsers $XmlText }
                [IO.File]::WriteAllText($file, $text, [Text.Encoding]::Unicode)   # UTF-16, closed before schtasks reads it
                $o = & "$env:SystemRoot\System32\schtasks.exe" /Create /F /TN $Name /XML $file 2>&1
                if ($LASTEXITCODE -ne 0) { throw "schtasks exit $LASTEXITCODE $($o -join ' ')" }
            }
            $got = Get-CurrentTaskNorm $Name
            if ($got -and $got -eq $ExpectNorm) { $log += "${m}: worked"; return @{ Method = $m; Log = $log } }
            $log += "${m}: created, but the exported XML differs from the recorded one"
        } catch { $log += "${m}: failed ($($_.Exception.Message))" }
        finally { Remove-Item -LiteralPath $file -Force -ErrorAction SilentlyContinue }
    }
    return @{ Method = $null; Log = $log }
}
function Convert-TaskXmlUsers([string]$XmlText) {
    $x = New-Object Xml.XmlDocument
    $x.LoadXml($XmlText)
    foreach ($n in @($x.GetElementsByTagName('UserId'))) {
        if ($n.InnerText -match '^S-1-') {
            try { $n.InnerText = (New-Object Security.Principal.SecurityIdentifier $n.InnerText).Translate([Security.Principal.NTAccount]).Value } catch { }
        }
    }
    return $x.OuterXml
}
# the step body of 'task-roundtrip': a THROWAWAY task is created from the live task's XML with the same function
# the restore uses, compared, deleted. A machine where this fails cannot restore the real task: stop before any change.
function Invoke-TaskRoundtrip($before) {
    if (-not $before.TaskPresent) { Skip-Step 'there is no logon task, nothing to round-trip' }
    $xml = Get-TaskXmlText
    $norm = Get-TaskNormSha $xml
    Chk ($norm -and $norm -eq $before.TaskNormSha) 'the live task equals the snapshot'
    $name = 'TurkishDPI-e2e-roundtrip-' + [guid]::NewGuid().ToString('N').Substring(0, 6)
    try {
        $r = New-TaskFromXml $name $xml $norm $before.BackupDir $null
        foreach ($l in $r.Log) { Ev "task round-trip: $l" }
        Chk ([bool]$r.Method) "a method re-created the task identically (method: $($r.Method))"
        if ($r.Method) { $script:TaskMethod = $r.Method }
    } finally {
        & "$env:SystemRoot\System32\schtasks.exe" /Delete /F /TN $name 2>&1 | Out-Null
        Chk (-not (Get-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue)) 'the throwaway task is deleted'
    }
}
# field checks of the app's logon task against an EXPORTED XML (the export shows the principal as a SID, the
# trigger user as DOMAIN\user, and omits default values such as <Enabled>true</Enabled>).
# Returns objects with Ok and What; no user identifiers are put into the text.
function Get-TaskFieldResults([string]$Xml, [string]$UserSid, [string]$UserName, [string[]]$Commands) {
    $t = ([xml]$Xml).Task
    $isUser = { param($u) ([string]$u -ieq $UserSid) -or ([string]$u -ieq $UserName) }
    $r = @()
    $en = $t.Triggers.LogonTrigger.Enabled
    $cmd = ([string]$t.Actions.Exec.Command).Trim('"')
    $okCmd = $false; foreach ($c in $Commands) { if ($c -and $cmd -ieq $c) { $okCmd = $true } }
    $r += New-Object PSObject -Property @{ Ok = [bool](& $isUser $t.Principals.Principal.UserId); What = 'task principal is the current user (SID or DOMAIN\user)' }
    $r += New-Object PSObject -Property @{ Ok = ($t.Principals.Principal.RunLevel -eq 'HighestAvailable'); What = 'RunLevel HighestAvailable' }
    $r += New-Object PSObject -Property @{ Ok = ($t.Principals.Principal.LogonType -eq 'InteractiveToken'); What = 'LogonType InteractiveToken' }
    $r += New-Object PSObject -Property @{ Ok = ([bool](& $isUser $t.Triggers.LogonTrigger.UserId) -and ($null -eq $en -or $en -eq 'true')); What = 'logon trigger for the current user, enabled (a missing <Enabled> means true)' }
    $r += New-Object PSObject -Property @{ Ok = ($t.Settings.DisallowStartIfOnBatteries -eq 'false' -and $t.Settings.StopIfGoingOnBatteries -eq 'false'); What = 'no battery restrictions' }
    $r += New-Object PSObject -Property @{ Ok = ($t.Settings.ExecutionTimeLimit -eq 'PT0S'); What = 'ExecutionTimeLimit PT0S (no 72 h limit)' }
    $r += New-Object PSObject -Property @{ Ok = $okCmd; What = 'task command is the installed copy of the candidate''s architecture' }
    $r += New-Object PSObject -Property @{ Ok = (([string]$t.Actions.Exec.Arguments).Trim() -eq '--tray'); What = 'task arguments are --tray' }
    return $r
}

# Restores the snapshot. Returns an array of problem strings (empty = restored).
function Restore-State($s) {
    $problems = @()
    # opt-in ($s.Refuse, set only by tools\e2e_v30.ps1): reasons why NOTHING may be restored or started (e.g. a
    # folder the uninstall removed exists again and is not ours). Absent: behaviour unchanged.
    if ($s.ContainsKey('Refuse') -and @($s.Refuse).Count -gt 0) {
        return @(@($s.Refuse) + @('NOTHING was restored and the installed app was NOT started; the run folder is kept: ' + $s.RunDir))
    }
    foreach ($p in $s.Procs) { if ($p.Path) { $script:KnownExes += $p.Path } }
    if (-not (Stop-AllApp)) { $problems += 'could not stop all our TurkishDPI processes' }
    # nothing is restored while another TurkishDPI process that could interfere runs (Get-ForeignTdpi: it could
    # hold the instance mutex, rewrite the restored ini, or be raised by schtasks /Run instead of the installed
    # copy). Such a process may be on its way out: re-checked for up to 30 s before refusing.
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $ours = @(Get-AppProcs)
    while ($true) {
        $foreign = @(Get-ForeignTdpi)
        $block = @($foreign | Where-Object { $_.Blocks })
        $ours = @(Get-AppProcs)
        if (($block.Count -eq 0 -and $ours.Count -eq 0) -or $sw.Elapsed.TotalSeconds -ge 30) { break }
        Start-Sleep -Seconds 2
    }
    foreach ($f in @($foreign | Where-Object { -not $_.Blocks })) {
        Out-Line "   NOTE: TurkishDPI process $($f.Proc.ProcessId) ($($f.Proc.ExecutablePath)) is not ours and is left alone: unelevated, outside Program Files and the run folders - it cannot take the instance mutex (Administrators-bounded private namespace) or write the admin-only data folder"
    }
    $desc = @($block | ForEach-Object { "$($_.Proc.ProcessId) $(if ($_.Proc.ExecutablePath) { $_.Proc.ExecutablePath } else { '(path unreadable)' }) [$($_.Why)]" }) + @($ours | ForEach-Object { "$($_.ProcessId) $($_.ExecutablePath) [ours, did not stop]" })
    if ($desc.Count -gt 0) {
        $problems += ('refusing to restore (nothing restored, nothing restarted) while these TurkishDPI processes run after 30 s: ' + ($desc -join '; ') +
                      ' - stop them, then run -RestoreFrom again; if they cannot be stopped, restart Windows (the logon task starts the installed copy), then run -RestoreFrom "' + $s.RunDir + '" from an elevated console')
        return $problems
    }
    # Program Files copies (64-bit and, for an x86 candidate, Program Files (x86)): put back every file that
    # changed or vanished (never deletes there)
    foreach ($set in $script:PfSets) {
        $e = $s.Pf[$set.Key]
        if (-not $e) { continue }
        if ($e.Existed -and -not (Test-Path -LiteralPath $set.Dir)) {
            # never re-created here: a folder made by this script would inherit Program Files' permissions
            # instead of the protected ones the app gives it - reinstall from the release instead
            $problems += "$($set.Dir) has vanished: NOT re-created (its files are in $($s.BackupDir)\$($set.Key); reinstall from the release, or start the release exe and turn autostart on)"
            continue
        }
        foreach ($name in @($e.Files.Keys)) {
            $dst = Join-Path $set.Dir $name
            if ((Get-FileSha $dst) -ne $e.Files[$name]) {
                $r = Restore-File (Join-Path $s.BackupDir "$($set.Key)\$name") $dst $e.Files[$name]
                if ($r) { $problems += $r } else { Out-Line "   restored: $dst" }
            }
        }
        if (-not $e.Existed -and (Test-Path -LiteralPath $set.Dir)) {
            $problems += ("$($set.Dir) did not exist before the run; it now holds: " + ((Get-ChildItem -LiteralPath $set.Dir -Force -ErrorAction SilentlyContinue | ForEach-Object { $_.Name }) -join ', ') + ". NOT deleted - decide yourself.")
        }
    }
    # ini
    if ($s.IniExisted -and (Get-FileSha $script:IniFile) -ne $s.IniSha) {
        $r = Restore-File $s.IniBackup $script:IniFile $s.IniSha
        if ($r) { $problems += $r } else { Out-Line '   restored: TurkishDPI.ini' }
    }
    $pr = @(); Restore-Task $s ([ref]$pr); $problems += $pr
    # update rehearsal (opt-in): the stage folder is emptied and verified, the data files put back; the
    # owner's app is started only when stage, ini and data files are verified (a staged test build would be
    # installed by the real app at its next start). Each part in its own try.
    $gate = @()
    if ($s.ContainsKey('UpdateRehearsal') -and $s.UpdateRehearsal) {
        try { $st = Clear-StageVerified 10; if ($st) { $problems += $st } else { Out-Line "   stage folder empty: $($script:StageDir)" } } catch { $problems += "emptying the stage folder threw: $($_.Exception.Message)" }
        try { $problems += @(Restore-DataFiles $s) } catch { $problems += "restoring the data files threw: $($_.Exception.Message)" }
        try { $gate = @(Get-RehearsalGate $s) } catch { $gate = @("the pre-start check threw: $($_.Exception.Message)") }
    }
    # optional hook of the caller: compare the restored state BEFORE the installed app starts and writes again
    if ($s.ContainsKey('PreRestart') -and $s.PreRestart) { try { & $s.PreRestart } catch { $problems += "pre-restart check threw: $($_.Exception.Message)" } }
    if ($gate.Count -gt 0) {
        $problems += ('THE INSTALLED APP WAS NOT STARTED: ' + ($gate -join '; ') + '. Do NOT start TurkishDPI. In an elevated console run ' + (Get-RestoreCmd $s.RunDir) + ' again; if that keeps failing, empty ' + $script:StageDir + ' by hand and see docs\E2E-UPDTEST.md "If the run dies".')
        Out-Line '   !!! the installed app is NOT started: the stage folder / data folder could not be verified (see PROBLEM lines) !!!'
        return $problems
    }
    # optional gate of the caller ($s.StartGate, set only by tools\e2e_v30.ps1): returns the reasons the
    # installed app must NOT be started (empty = start it; called with the run folder, the reasons say what to
    # do and name the script). Absent: behaviour unchanged.
    if ($s.ContainsKey('StartGate') -and $s.StartGate) {
        $sg = @()
        try { $sg = @(& $s.StartGate $s.RunDir) } catch { $sg = @("the start check threw: $($_.Exception.Message)") }
        if ($sg.Count -gt 0) {
            $problems += ('THE INSTALLED APP WAS NOT STARTED: ' + ($sg -join '; '))
            Out-Line '   !!! the installed app is NOT started (see PROBLEM lines) !!!'
            return $problems
        }
    }
    # the app that was running, started again the way it was, checked by path
    $procs0 = @($s.Procs)
    if ($procs0.Count -gt 0 -and $procs0[0].Path) {
        $want = $procs0[0].Path
        $viaTask = ($s.TaskPresent -and ($want -ieq $script:PfExe) -and (Get-LogonTask))
        if ($viaTask) { & "$env:SystemRoot\System32\schtasks.exe" /Run /TN $script:TaskName 2>&1 | Out-Null }
        else {
            $cmd = [string]$procs0[0].Cmd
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
    if ($s.ContainsKey('PostRestart') -and $s.PostRestart) { try { & $s.PostRestart } catch { Out-Line "   post-restart check threw: $($_.Exception.Message)" } }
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
        $f = @(Get-ForeignApps) + @(Get-ForeignEngines)
        if ($f.Count -gt 0) { Write-Host ("WARNING: other TurkishDPI processes run (a real run would refuse): " + (($f | ForEach-Object { "$($_.ProcessId) $($_.ExecutablePath)" }) -join '; ')) }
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
    # manifest.json goes FIRST (without it the folder is no longer a run folder; if it cannot be removed,
    # nothing else is: the folder stays complete), the restored marker LAST - a half-deleted folder is
    # therefore either complete or carries no manifest, never "NOT restored without backups"
    $why = Remove-TreeNoLinks $p 'manifest.json' $script:RestoredMarker
    if ($why) { Out-Line "   not removing ${p}: $why" }
}
# Deletes a folder tree WITHOUT ever following a link: the whole tree is listed first (a directory is
# entered only when it is not a reparse point) and nothing is deleted when any entry is a link (junction,
# symlink, mount point). Then files and folders one by one, deepest first. $First (a file directly in
# $Root) is deleted before anything else and, if that fails, nothing else is deleted; $Last (a file
# directly in $Root) is deleted after everything except $Root itself. '' or the reason.
function Remove-TreeNoLinks([string]$Root, [string]$First = '', [string]$Last = '') {
    $top = New-Object IO.DirectoryInfo $Root
    if (-not $top.Exists) { return '' }
    if ($top.Attributes -band [IO.FileAttributes]::ReparsePoint) { return 'it is a link itself' }
    $files = New-Object Collections.ArrayList; $dirs = New-Object Collections.ArrayList
    $todo = New-Object Collections.Stack; $todo.Push($top)
    while ($todo.Count -gt 0) {
        $d = $todo.Pop(); [void]$dirs.Add($d)
        foreach ($e in $d.GetFileSystemInfos()) {
            if ($e.Attributes -band [IO.FileAttributes]::ReparsePoint) { return "it holds a link ($($e.FullName)): nothing deleted" }
            if ($e -is [IO.DirectoryInfo]) { $todo.Push($e) } else { [void]$files.Add($e) }
        }
    }
    $rootPath = $top.FullName.TrimEnd('\')
    $isRootFile = { param($f, $n) $n -and $f.Name -ieq $n -and $f.DirectoryName.TrimEnd('\') -ieq $rootPath }
    $firstF = @($files | Where-Object { & $isRootFile $_ $First })
    $lastF = @($files | Where-Object { & $isRootFile $_ $Last })
    foreach ($f in $firstF) {
        try { $f.Attributes = 'Normal'; $f.Delete() }
        catch { return "$First could not be removed ($($_.Exception.Message)): nothing else was removed, the folder is complete" }
        if (Test-Path -LiteralPath $f.FullName) { return "$First is still there (pending delete?): nothing else was removed" }
    }
    foreach ($f in $files) { if ($firstF -contains $f -or $lastF -contains $f) { continue }; try { $f.Attributes = 'Normal'; $f.Delete() } catch { } }
    for ($i = $dirs.Count - 1; $i -ge 1; $i--) { try { $dirs[$i].Delete($false) } catch { } }
    # $Last only when everything else is gone (a folder that keeps anything keeps its marker too)
    $rest = @($top.GetFileSystemInfos() | Where-Object { -not ($_ -is [IO.FileInfo] -and $Last -and $_.Name -ieq $Last) })
    if ($rest.Count -eq 0) { foreach ($f in $lastF) { try { $f.Attributes = 'Normal'; $f.Delete() } catch { } } }
    try { $dirs[0].Delete($false) } catch { }
    if (Test-Path -LiteralPath $Root) { return 'some entries could not be deleted' }
    return ''
}
# the backup files a manifest's restore needs, checked BEFORE anything is stopped: missing files or hash
# mismatches (a list of strings; empty = complete)
function Get-MissingBackups($s) {
    $miss = @()
    foreach ($k in $s.Pf.Keys) {
        foreach ($n in $s.Pf[$k].Files.Keys) {
            $f = Join-Path $s.BackupDir "$k\$n"
            if (-not (Test-Path -LiteralPath $f)) { $miss += "backup\$k\$n missing" }
            elseif ((Get-FileSha $f) -ne $s.Pf[$k].Files[$n]) { $miss += "backup\$k\$n does not match its recorded hash" }
        }
    }
    if ($s.TaskPresent) {
        if (-not (Test-Path -LiteralPath $s.TaskXmlFile)) { $miss += 'backup\task.xml missing' }
        elseif ((Get-FileSha $s.TaskXmlFile) -ne $s.TaskXmlSha) { $miss += 'backup\task.xml does not match its recorded hash' }
    }
    if ($s.IniExisted) {
        if (-not $s.IniBackup -or -not (Test-Path -LiteralPath $s.IniBackup)) { $miss += "the ini backup ($(Split-Path -Leaf ([string]$s.IniBackup))) missing" }
        elseif ((Get-FileSha $s.IniBackup) -ne $s.IniSha) { $miss += 'the ini backup does not match its recorded hash' }
    }
    if ($s.ContainsKey('UpdateRehearsal') -and $s.UpdateRehearsal) {
        foreach ($rel in @($s.DataFiles.Keys)) {
            $f = Join-Path (Join-Path $s.BackupDir 'data') $rel
            if (-not (Test-DataRel $rel)) { $miss += "manifest names an odd data file: $rel" }
            elseif ((Get-FileSha $f) -ne $s.DataFiles[$rel]) { $miss += "backup\data\$rel missing or not matching its recorded hash" }
        }
    }
    return $miss
}
$script:IncompleteAdvice = 'this run folder is incomplete and cannot be restored from; nothing was stopped or changed. If the installed copy is running and intact (Program Files files, logon task), delete the folder by hand from an elevated console; otherwise reinstall from the release.'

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
function Ev([string]$Text) { if ($script:Cur) { [void]$script:Cur.Evidence.Add((Hide-Sensitive $Text)) } }
# a check inside a step: records "ok:" or "FAIL:" evidence, a FAIL fails the step
function Chk($Cond, [string]$What) {
    if ($Cond) { Ev "ok: $What" } else { Ev "FAIL: $What"; $script:Cur.Failed = $true }
}
function Skip-Step([string]$Reason) { throw "SKIP:$Reason" }
# a check that could not be made because what it depends on did not happen (a tray choice that was refused,
# no engine seen before a "stopped" check): neither ok nor FAIL; the summary counts these lines
function NotTested([string]$What, [string]$Why) { Ev "NOT TESTED: $What ($Why)" }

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
    $warn = @($script:Results | Where-Object { $_.Status -eq 'WARN' }).Count
    Out-Line ''
    Out-Line "== summary: $Title"
    foreach ($r in $script:Results) { Out-Line ('   {0,-5} {1}{2}' -f $r.Status, $r.Name, $(if ($r.Status -eq 'SKIP') { '  (' + $r.Error + ')' } else { '' })) }
    $nt = @($script:Results | ForEach-Object { @($_.Evidence) } | Where-Object { [string]$_ -like 'NOT TESTED:*' }).Count
    Out-Line ("   PASS=$pass FAIL=$fail SKIP=$skip" + $(if ($warn) { " WARN=$warn" } else { '' }) + $(if ($nt) { " (checks NOT TESTED: $nt, listed in the steps)" } else { '' }))
    if ($JsonFile) {
        $obj = @{ title = (Hide-Sensitive "$Title"); finished = (Get-Date -Format s); pass = $pass; fail = $fail; skip = $skip; warn = $warn; not_tested = $nt
                  steps = @($script:Results | ForEach-Object { @{ name = $_.Name; status = $_.Status; seconds = $_.Seconds; reason = $(if ($_.Error) { Hide-Sensitive "$($_.Error)" } else { $_.Error }); evidence = @($_.Evidence) } }) }
        if ($Extra) { foreach ($k in $Extra.Keys) { $obj[$k] = $(if ($Extra[$k] -is [string]) { Hide-Sensitive $Extra[$k] } else { $Extra[$k] }) } }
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
    if ($before.Touched) {
        try { $problems = @(Restore-State $before) } catch { $problems += "restore threw: $($_.Exception.Message)" }
    } else { Out-Line '   nothing was stopped or changed: nothing to restore' }
    if (-not $Finished) { $problems += 'the run was interrupted' }
    $rr = New-Object PSObject -Property @{ Name = 'restore'; Status = $(if ($problems.Count -eq 0) { 'PASS' } else { 'FAIL' }); Evidence = (New-Object System.Collections.ArrayList); Failed = $false; Seconds = 0; Error = '' }
    if ($problems.Count -eq 0) { [void]$rr.Evidence.Add('ok: Program Files copy, logon task, ini and the running app are as before') }
    foreach ($pr in $problems) { [void]$rr.Evidence.Add("FAIL: $pr"); Out-Line "   PROBLEM: $pr" }
    [void]$rr.Evidence.Add('info: ' + (Get-WinDivertInfo))
    Out-Line ('   ' + (Get-WinDivertInfo))
    [void]$script:Results.Add($rr)
    if ($problems.Count -eq 0 -and $before.RunDir) { [void](Set-RestoredMarker $before.RunDir) }
    $fails = Write-Summary $Title $JsonFile $Extra
    $steps = @($script:Results | Where-Object { $_.Name -ne 'restore' -and -not $_.Always }).Count
    if ($problems.Count -gt 0 -or $KeepWork) {
        Out-Line "the run folder was KEPT (admin-only, holds the backups): $($before.RunDir)"
        if ($problems.Count -gt 0) { Out-Line "to finish the restore later: $(Get-RestoreCmd $before.RunDir)" }
    } else { Remove-RunFolder $before.RunDir $Work }
    Restore-Console
    if ($steps -eq 0) { Out-Line 'no step was executed'; return 2 }
    if ($script:Abort) { return 2 }
    if ($fails -gt 0) { return 1 }
    return 0
}

# -RestoreFrom <run folder>: the same restore code path, from the manifest in the protected folder.
# '' when $Dir is a run-* folder directly under a protected work folder and holds a manifest, else the reason
function Test-DeletableRunFolder([string]$Dir) {
    $Dir = $Dir.TrimEnd('')
    if ((Split-Path -Leaf $Dir) -notlike 'run-*') { return 'its name is not run-*' }
    $parent = Split-Path -Parent $Dir
    $why = Test-ProtectedDir $parent
    if ($why) { return "its parent folder is not a protected work folder: $why" }
    if (-not (Test-Path -LiteralPath (Join-Path $Dir 'manifest.json'))) { return 'it holds no manifest.json' }
    return ''
}
# A run folder whose restore completed holds this marker (written before the folder is removed, so a folder
# that could not be removed is still known as restored). A run-* folder with a manifest and WITHOUT it is an
# unrestored run: a new run refuses to start over it (its snapshot would record the state that run left).
$script:RestoredMarker = 'restored.txt'
function Set-RestoredMarker([string]$RunDir) {
    try { [IO.File]::WriteAllText((Join-Path $RunDir $script:RestoredMarker), "restore complete $(Get-Date -Format s)`r`n"); return $true }
    catch { Out-Line "   could not write the restored marker into ${RunDir}: $($_.Exception.Message)"; return $false }
}
# the run-* folders with a manifest under $Work: @{ Ok; Why; Runs = @(@{ Dir; Name; Saved; PfVersion; Restored }) }.
# Ok is $false when the work folder cannot be listed (not elevated: it is admin-only).
function Get-RunFolders([string]$Work) {
    $res = @{ Ok = $true; Why = ''; Runs = @() }
    if (-not $Work -or -not (Test-Path -LiteralPath $Work -ErrorAction SilentlyContinue)) { return $res }
    try { $dirs = @(Get-ChildItem -LiteralPath $Work -Directory -Filter 'run-*' -Force -ErrorAction Stop | Sort-Object Name) }
    catch { $res.Ok = $false; $res.Why = $_.Exception.Message; return $res }
    foreach ($d in $dirs) {
        if ($d.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
        $m = Join-Path $d.FullName 'manifest.json'
        try { if (-not (Test-Path -LiteralPath $m -ErrorAction Stop)) { continue } } catch { $res.Ok = $false; $res.Why = "cannot look into $($d.Name)"; continue }
        $saved = '?'; $ver = '?'
        try { $j = Get-Content -LiteralPath $m -Raw -ErrorAction Stop | ConvertFrom-Json; $saved = [string]$j.saved; $ver = [string]$j.pfVersion } catch { }
        $res.Runs += @{ Dir = $d.FullName; Name = $d.Name; Saved = $saved; PfVersion = $ver
                        Restored = (Test-Path -LiteralPath (Join-Path $d.FullName $script:RestoredMarker)) }
    }
    return $res
}
function Format-RunFolder($r) { return ("{0}: saved {1}, installed version then {2}, {3}" -f $r.Name, $r.Saved, $r.PfVersion, $(if ($r.Restored) { 'RESTORED' } else { 'NOT restored' })) }

# $Dir: a run-* folder, or the work folder - then it must hold exactly ONE run-* folder with a manifest;
# with more, they are listed and the exact folder must be named (the newest is not always the original state).
# $Hooks (optional, tools\e2e_updtest.ps1): @{ PreRestart; PostRestart } handed to Restore-State
function Invoke-RestoreFromFolder([string]$Dir, [string]$Work, [bool]$DryRun, [hashtable]$Hooks = $null) {
    $Dir = (Resolve-Path -LiteralPath $Dir -ErrorAction Stop).Path.TrimEnd('\')
    if ((Split-Path -Leaf $Dir) -notlike 'run-*') {
        $rf = Get-RunFolders $Dir
        if (-not $rf.Ok) { Write-Host "ERROR: cannot list $Dir ($($rf.Why)) - run elevated"; return 2 }
        $runs = @($rf.Runs)
        if ($runs.Count -eq 0) { Write-Host "ERROR: $Dir is not a run-* folder and holds none with a manifest"; return 2 }
        foreach ($r in $runs) { Write-Host "   $(Format-RunFolder $r)" }
        if ($runs.Count -gt 1) {
            Write-Host "ERROR: $Dir holds $($runs.Count) run folders. A later snapshot may have been taken AFTER an earlier failed run changed the machine, so none is taken automatically: name the exact folder, normally the OLDEST one that is NOT restored, e.g. -RestoreFrom `"$((@($runs | Where-Object { -not $_.Restored }) + @($runs))[0].Dir)`""
            return 2
        }
        $Dir = $runs[0].Dir
        Write-Host "the only run folder: $Dir"
    }
    $s = Read-Manifest $Dir
    Write-Host "manifest saved at $($s.Saved); installed version then: $($s.PfVersion)"
    # every backup the manifest names must be there and match BEFORE anything is stopped
    $miss = @(Get-MissingBackups $s)
    if ($miss.Count -gt 0) {
        $miss | ForEach-Object { Write-Host "   $_" }
        Write-Host "ERROR: ${Dir}: $($script:IncompleteAdvice)"
        return 2
    }
    Show-State $s 'recorded state'
    # the test builds of THAT run (any exe below the run folder) are ours: Restore-State stops them, app first
    $script:RunRoot = $Dir
    if ($Hooks) { foreach ($k in 'PreRestart', 'PostRestart', 'StartGate') { if ($Hooks.ContainsKey($k)) { $s[$k] = $Hooks[$k] } } }
    if ($s.ContainsKey('UpdateRehearsal') -and $s.UpdateRehearsal) { Write-Host "update rehearsal run folder: the stage folder $($script:StageDir) is emptied and verified; the installed app starts only if stage, ini and data files are verified" }
    if ($DryRun) { Write-Host 'dry run: nothing restored'; return 0 }
    Assert-Elevated $false
    $problems = @(Restore-State $s)
    foreach ($p in $problems) { Write-Host "PROBLEM: $p" }
    if ($problems.Count -gt 0) { Write-Host "restore incomplete; the folder is kept: $Dir"; return 1 }
    Write-Host 'restore complete'
    [void](Set-RestoredMarker $Dir)
    # delete only a run-* folder directly under a protected work folder that holds a manifest
    $parent = Split-Path -Parent $Dir
    $why = Test-DeletableRunFolder $Dir
    if (-not $why) { Remove-RunFolder $Dir $parent } else { Write-Host "the folder was NOT deleted ($why): $Dir" }
    return 0
}

# ---------- UI actions ----------
function Close-AppByUi {
    [void](Press (Tr 'Ayarlar')); Start-Sleep -Milliseconds 600
    [void](Press ([string][char]0xC7 + [char]0x131 + 'k'))
    [void](Wait-Until { -not (Test-AnyIn { Get-AppProcs }) } 25 500)
    return (-not (Test-AnyIn { Get-AppProcs }))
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
    if (-not ($AppArgs -contains '--tray') -and -not $w) { Write-WindowDiag $p.Id 'no main window of the started process' }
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
    $ready = Wait-Until { (Test-Path -LiteralPath $OutFile) -and (@(Get-Content -LiteralPath $OutFile -ErrorAction SilentlyContinue | Where-Object { $_ -match 'Filter activated|Error opening filter' }).Count -gt 0) } 15 250
    return @{ Proc = $p; Ready = $ready; Args = $a }
}

# ---------- staged updates (tools\e2e_update.ps1) ----------
# The app's stage folder (admin-only, inside the data folder).
$script:StageDir = Join-Path $script:DataDir 'update'

# Writes a staged update by hand, exactly as the app's stage 1 would: the files of $From (exe, WinDivert
# files, texts that exist) and "staged.txt" (format: src/app/updplan.h; LF, no BOM). Every entry is made
# Administrators-owned (sys_secure_dir removes anything else). $Tag must equal the exe's file version.
# Returns $true when the folder holds the manifest afterwards.
function New-StagedUpdate([string]$From, [string]$Tag) {
    $names = @('TurkishDPI.exe', 'WinDivert.dll', 'WinDivert64.sys', 'WinDivert32.sys', 'LICENSE', 'NOTICE',
               'THIRD_PARTY_LICENSES.txt', 'WinDivert-LICENSE.txt', 'BENIOKU.txt')
    Remove-StagedUpdate
    if (-not (Test-Path -LiteralPath $script:StageDir)) { New-Item -ItemType Directory -Path $script:StageDir | Out-Null }
    $lines = New-Object System.Collections.Generic.List[string]
    $lines.Add('TurkishDPI staged update 1')
    $lines.Add("tag $Tag")
    foreach ($n in $names) {
        $src = Join-Path $From $n
        if (-not (Test-Path -LiteralPath $src)) { continue }
        $dst = Join-Path $script:StageDir $n
        Copy-Item -LiteralPath $src -Destination $dst -Force
        $len = (Get-Item -LiteralPath $dst).Length
        $lines.Add("file $n $len $((Get-FileSha $dst).ToLowerInvariant())")
    }
    $lines.Add('end')
    $text = ($lines -join "`n") + "`n"
    [IO.File]::WriteAllBytes((Join-Path $script:StageDir 'staged.txt'), [Text.Encoding]::ASCII.GetBytes($text))
    & icacls.exe $script:StageDir /setowner '*S-1-5-32-544' /T /C /Q | Out-Null
    return (Test-Path -LiteralPath (Join-Path $script:StageDir 'staged.txt'))
}

# A string value of the app's [TurkishDPI] section ("" when missing).
function Get-IniString([string]$Key) {
    $sec = $false
    foreach ($line in @(Get-Content -LiteralPath $script:IniFile -ErrorAction SilentlyContinue)) {
        if ($line -match '^\s*\[(.+)\]\s*$') { $sec = $Matches[1] -eq 'TurkishDPI'; continue }
        if ($sec -and $line -match ('^\s*' + [regex]::Escape($Key) + '\s*=(.*)$')) { return $Matches[1].Trim() }
    }
    return ''
}

# Empties the stage folder (only the files directly in it; the folder itself is the app's).
function Remove-StagedUpdate {
    if (-not (Test-Path -LiteralPath $script:StageDir)) { return }
    Get-ChildItem -LiteralPath $script:StageDir -Force -ErrorAction SilentlyContinue |
        Where-Object { -not $_.PSIsContainer } | Remove-Item -Force -ErrorAction SilentlyContinue
}

# Windows' answer to "may I bother the user now?" (QUNS_*: 5 accepts notifications; 0 unknown)
function Get-QunsState {
    if (-not ('E2E.Quns' -as [type])) {
        Add-Type -Namespace E2E -Name Quns -MemberDefinition '[DllImport("shell32.dll")] public static extern int SHQueryUserNotificationState(out int state);'
    }
    $s = 0
    if ([E2E.Quns]::SHQueryUserNotificationState([ref]$s) -ne 0) { return 0 }
    return $s
}
