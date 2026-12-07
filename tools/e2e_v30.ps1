<#
.SYNOPSIS
  Elevated end-to-end check of an unreleased TurkishDPI 3.0.0 build on the owner's machine,
  with one elevation, that puts the installed copy back exactly as it found it.

.DESCRIPTION
  Steps (select with -Only / -Skip; each writes PASS / FAIL / SKIP and evidence):
    preflight       ALWAYS. Elevated? builds (x64, x86 + WinDivert files), uia_probe.exe, SHA-256 of
                    the installed Program Files copy, logon task, TurkishDPI processes (pid, path,
                    command line, start time); the logon task is re-created once under a throwaway
                    name to prove the restore can rebuild it (tools\e2e_common.ps1 Invoke-TaskRoundtrip)
    h0              read-only: the installed app's TurkishDPI.log (+ .old) is copied and the start
                    timings are extracted (start -> first active, scans, preset trials, engine-start
                    timeouts, "cmd: ... served after", EV lines). Runs BEFORE anything is stopped.
    stop-installed  (whenever a later step runs) the installed app first, then whatever is left
                    (its engine); waits until no TurkishDPI process of ours is left
    selftest-x64, selftest-x86   --selftest of the test builds; SELFTEST lines
    quiet-start     H5: the x64 build with --tray: time to the tray icon, modules (gdiplus.dll must
                    not be loaded), private bytes / working set / GDI / USER objects and no child
                    window before the first show; the window opened by a real click on the tray
                    icon: first-show time; UIA tree
    window-walk     pages by UI Automation Invoke and by keyboard (Tab / Enter / Esc / Backspace /
                    Alt+Left / Ctrl+, / Ctrl+K); every page's UIA names against the tables below
    site-check      a real check of -BlockedSite and -OpenSite, cancel of a running check
                    (-SlowSite), the tray item "Bir siteyi kontrol et...", removal of -SeedSite from
                    Sitelerim (seeded into the ini's Sites= before the app starts)
    pause           pause / resume / "1 saat duraklat" through the tray menu and the window; engine
                    process stops / starts; tooltip; the timed resume is checked by its log line and
                    menu / tooltip text only (nobody waits an hour)
    settings        payment protection (with the confirmation box: No, then Yes) and autostart on/off
                    and back to the ORIGINAL values, task checked after each; uninstall page opened and
                    left with Esc and with "Vazgec" - "Kaldir" (id 412) is never pressed (the probe
                    refuses it too)
    report          the diagnostic report window: text read through UIA, checked for site names,
                    the user / computer / network name, paths, IP and MAC addresses; closed
    exit            exit through the tray menu (the window's "Cikis" if the menu cannot be opened);
                    no process left
    restore         ALWAYS when anything was stopped: Program Files files, ini, logon task put back
                    (hash-checked), compared (SAME/DIFF) BEFORE the installed app is started again
                    with schtasks /Run on its task; "installed-protecting": a decision line or an
                    engine within 90 s; summary.txt

  What it changes and how it is restored: see docs\E2E-V30.md. In short: the installed app is
  stopped and started again through its logon task; the test builds run from copies in a protected
  run folder (%ProgramData%\TurkishDPI-e2e\run-<time>); they share %ProgramData%\TurkishDPI with
  the installed copy, so TurkishDPI.ini is backed up and restored (the log keeps the test run's
  lines); the test builds must carry a LOWER version label than the installed copy (make ...
  VERSION=2.0.99; refused otherwise) so sys_install_copy never replaces it; autostart_migrate may
  re-register the logon task - it is backed up and put back by normalised XML. The ini gets
  AutoUpdate=0 / CheckUpdates=0 for the run. All in try/finally. The real run needs
  -ExpectSha <x64 exe>,<x86 exe>,<probe> (sha256; -DryRun prints the line). Unmasked copies go to
  %ProgramData%\TurkishDPI-e2e\out-<time> (admin-only); the output folder and console are masked.
  -RestoreFrom <run folder | work folder>: the restore alone (work folder: only when it holds exactly
  one run-*). A real run refuses while an earlier run-* folder is not restored (no restored.txt).

  Modes without elevation:
    -DryRun          every step and every precondition, nothing is stopped or started
    -H0From <log>    only the H0 extractor on given log file(s) (e.g. a synthetic one)
    -PreviewExe <exe> the UI steps (window-walk, site-check, pause, settings, report, exit) against
                     a --ui-preview window of that exe (started with RunAsInvoker, argv[1] is always
                     --ui-preview); checks that need the real app are SKIPPED and say so

  PowerShell 5.1, ASCII-only source: Turkish UI words are \uXXXX escapes (Tr in e2e_common.ps1)
  or automation ids (src/app/uictl.h).

.EXAMPLE
  .\tools\e2e_v30.ps1 -X64 build\v30-x64 -X86 build\v30-x86 -WinDivertDir C:\...\third_party\WinDivert -Probe build\e2e-kit\uia_probe.exe -DryRun
#>
param(
    [string]$X64 = '',
    [string]$X86 = '',
    [string]$WinDivertDir = '',
    [string]$Probe = '',
    [string]$OutDir = '',
    [string]$Work = '',
    [string[]]$Only = @(),
    [string[]]$Skip = @(),
    [string]$BlockedSite = 'discord.com',
    [string]$OpenSite = 'example.com',
    [string]$SlowSite = '192.0.2.1.nip.io',
    [string]$SeedSite = 'example.org',
    [string]$WindowClass = 'TurkishDPI_main',
    [string]$PreviewExe = '',
    [string]$PreviewScenario = 'active',
    [string[]]$H0From = @(),
    [string]$RestoreFrom = '',
    [string[]]$ExpectSha = @(),
    [switch]$DryRun
)
$ErrorActionPreference = 'Continue'
[Threading.Thread]::CurrentThread.CurrentCulture = [Globalization.CultureInfo]::InvariantCulture
$Repo = Split-Path -Parent $PSScriptRoot
$WindowClassArg = $WindowClass
. (Join-Path $PSScriptRoot 'e2e_common.ps1')
$Only = Split-List $Only; $Skip = Split-List $Skip; $H0From = Split-List $H0From; $ExpectSha = Split-List $ExpectSha

# Everything this script writes OUTSIDE the admin-only folder (console, e2e-log.txt, summaries, CSVs, UIA
# dumps) goes through Hide-Sensitive. It replaces e2e_common's version (same name: Out-Line / Ev use it):
# network ids and MAC addresses as there, plus the site names (the -*Site parameters and every host of
# the ini's Sites= / Targets=), the network name shown in Ayrintilar, the user / computer / domain name.
$script:MaskWords = New-Object Collections.ArrayList
$script:NetLineRx = (Tr '(A\u011f: )[^\t\r\n]+')
function Add-MaskWord([string]$Word, [string]$Label) {
    if (-not $Word -or $Word.Length -lt 3) { return }
    foreach ($m in $script:MaskWords) { if ($m[0] -eq $Word) { return } }
    [void]$script:MaskWords.Add(@($Word, $Label))
    # longest first: "www.example.com" before "example.com"
    $sorted = @($script:MaskWords | Sort-Object { - $_[0].Length })
    $script:MaskWords.Clear(); foreach ($x in $sorted) { [void]$script:MaskWords.Add($x) }
}
function Hide-Sensitive([string]$s) {
    if (-not $s) { return $s }
    $s = [regex]::Replace($s, '\[net_[0-9A-Za-z]+\]', '[net_****]')
    $s = [regex]::Replace($s, '(?i)\bnet_[0-9A-Fa-f]{6,}\b', 'net_****')
    $s = [regex]::Replace($s, '(?i)\b[0-9a-f]{2}([:-])[0-9a-f]{2}(\1[0-9a-f]{2}){4}\b', 'xx:xx:xx:xx:xx:xx')
    $s = [regex]::Replace($s, '(?i)\b[0-9a-f]{12}\b', '************')   # a MAC without separators (network id); evidence hashes are printed with 16 or 64 characters, never 12
    $s = [regex]::Replace($s, $script:NetLineRx, '${1}<network>')   # "Ag: <name>" of Ayrintilar, whatever the name
    foreach ($m in $script:MaskWords) { $s = [regex]::Replace($s, [regex]::Escape($m[0]), $m[1], 'IgnoreCase') }
    return $s
}
Add-MaskWord $BlockedSite '<blocked-site>'
Add-MaskWord $OpenSite '<open-site>'
Add-MaskWord $SeedSite '<seed-site>'
Add-MaskWord $SlowSite '<slow-site>'
Add-MaskWord $env:USERNAME '<user>'
Add-MaskWord $env:COMPUTERNAME '<computer>'
if ($env:USERDOMAIN -ne $env:COMPUTERNAME) { Add-MaskWord $env:USERDOMAIN '<domain>' }

$AllSteps = @('preflight', 'h0', 'stop-installed', 'selftest-x64', 'selftest-x86', 'quiet-start', 'window-walk',
              'site-check', 'pause', 'settings', 'report', 'exit')
$UiSteps = @('window-walk', 'site-check', 'pause', 'settings', 'report', 'exit')
Assert-StepNames $Only $AllSteps '-Only'
Assert-StepNames $Skip $AllSteps '-Skip'

$script:IsPreview = [bool]$PreviewExe
$script:Cls = $WindowClassArg
if ($script:IsPreview -and $script:Cls -eq 'TurkishDPI_main') { $script:Cls = 'TurkishDPI_preview' }
$script:ReportCls = $(if ($script:Cls -eq 'TurkishDPI_preview') { 'TurkishDPI_preview_report' } else { 'TurkishDPI_report' })
$script:AppPid = 0
$script:AppExe = $null
$script:NetName = ''
$script:KnownVersions = @()   # file versions of the test builds and the installed copy (not IPs in the report check)
$script:WantSeed = $false; $script:IniBackedUp = $false
$script:Cmp = $null           # the post-restore comparison (made inside Restore-State, before schtasks /Run)
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'

# Invoke-Step plus a visible WARN: a step that passed but recorded "WARN: ..." evidence (a check that could
# not be made, a fallback that was used) is listed as WARN in the summary, never as a plain PASS.
function Invoke-V30Step([string]$Name, [scriptblock]$Body) {
    $n = $script:Results.Count
    Invoke-Step $Name $Body $Only $Skip $false
    if ($script:Results.Count -gt $n) {
        $r = $script:Results[$script:Results.Count - 1]
        if ($r.Status -eq 'PASS' -and @($r.Evidence | Where-Object { $_ -like 'WARN:*' }).Count -gt 0) {
            $r.Status = 'WARN'; Out-Line '   -> WARN (passed, but see the WARN lines above: a check was not made or a fallback was used)'
        }
    }
}

# ======================================================================
# Expectations (data). Ids: src/app/uictl.h; names: what the window gives UI Automation (V3-SPEC
# sections 4-7, checked against --ui-preview). Each entry: id ('' = any element), UIA type, name
# regex (\uXXXX escapes), required (0 = only noted when missing: state-dependent).
# ======================================================================
$script:Expect = [ordered]@{
    home      = @(
        @('207', 'Button', '^Ayr\u0131nt\u0131lar$', 1),
        @('208', 'Button', '^Ayarlar$', 1),
        @('206', 'Button', '^(Duraklat|Devam et)$', 0),
        @('201', 'Button', '^Bir site a\u00e7\u0131lm\u0131yor mu\?$', 0),
        @('', 'Text', '^Koruma a\u00e7\u0131k\. ', 0),
        @('', 'Text', '\S.*\.$', 1))
    details   = @(
        @('200', 'Button', '^Geri$', 1),
        @('', 'Text', '^Ayr\u0131nt\u0131lar$', 1),
        @('209', 'Button', '^Y\u00f6ntem: ', 1),
        @('210', 'Button', '^Yeniden tara$', 1),
        @('', 'Text', '^Test siteleri$', 1),
        @('229', 'Button', '^Site kontrol\u00fc$', 1),
        @('230', 'Button', '^G\u00fcnl\u00fc\u011f\u00fc a\u00e7$', 1),
        @('', 'Text', '^A\u011f: ', 0),
        @('', 'Text', '^DNS: ', 0))
    settings  = @(
        @('200', 'Button', '^Geri$', 1),
        @('', 'Text', '^Ayarlar$', 1),
        @('400', 'Button', '^Sitelerim, \d+ site$', 1),
        @('213', 'CheckBox', '^Banka sitelerine dokunma', 1),
        @('212', 'CheckBox', '^Windows a\u00e7\u0131l\u0131\u015f\u0131nda ba\u015flat', 1),
        @('214', 'CheckBox', '^Otomatik g\u00fcncelle', 1),
        @('219', 'Button', '^Tan\u0131 raporu, g\u00f6ster$', 1),
        @('217', 'Button', '^Antivir\u00fcs yard\u0131m\u0131$', 1),
        @('401', 'Button', '(S\u00fcr\u00fcm \d+\.\d+\.\d+|G\u00fcncelle)', 1),
        @('220', 'Button', '^Kald\u0131r\u2026$', 1),
        @('221', 'Button', '^\u00c7\u0131k\u0131\u015f$', 1))
    mysites   = @(
        @('200', 'Button', '^Geri$', 1),
        @('', 'Text', '^Sitelerim$', 1),
        @('410', 'Button', '^Site ekle\u2026$', 1))
    site      = @(
        @('200', 'Button', '^Geri$', 1),
        @('', 'Text', '^Site kontrol\u00fc$', 1),
        @('100', 'Edit', '^Site adresi$', 1),
        @('222', 'Button', '^Kontrol et$', 1))
    uninstall = @(
        @('200', 'Button', '^Geri$', 1),
        @('', 'Text', '^TurkishDPI.\u0131 kald\u0131r$', 1),
        @('411', 'Button', '^Vazge\u00e7$', 1),
        @('412', 'Button', '^Kald\u0131r(, bekleyin)?$', 1))
    report    = @(
        @('102', 'Document', '.', 1),
        @('104', 'Button', '^Panoya kopyala$', 1),
        @('2', 'Button', '^Kapat$', 1))
}
# Focus on entry / after back (V3-SPEC section 7): page -> automation id
$script:FocusOnEntry = @{ details = '200'; settings = '200'; mysites = '200'; uninstall = '411'; site = '100' }
# Keyboard walk: key, page expected afterwards, focus id expected ('' = not checked). TABTO:<id> presses Tab
# until that id has the focus (at most 14 times). SET=<text> puts text into the focused site field with
# ValuePattern.SetValue (no keystrokes). ENTER is sent only with the probe's --expect-focus <id of the step
# before>: the probe reads the focused element right before the key and refuses otherwise. Any step that
# does not reach its page or focus THROWS: the step fails and no further key of the walk is sent.
$script:KeyWalk = @(
    @('CTRLCOMMA', 'settings', '200'),
    @('TABTO:400', 'settings', '400'),
    @('ENTER', 'mysites', '200'),
    @('BKSP', 'settings', '400'),
    @('ALTLEFT', 'home', ''),
    @('CTRLK', 'site', '100'),
    @('SET=abc', 'site', '100'),
    @('BKSP', 'site', '100'),
    @('ESC', 'home', ''),
    @('TABTO:207', 'home', '207'),
    @('ENTER', 'details', '200'),
    @('ESC', 'home', ''),
    @('CTRLCOMMA', 'settings', '200'),
    @('ESC', 'home', ''))
# Invoke walk: automation id to invoke, page expected afterwards
$script:InvokeWalk = @(
    @('207', 'details'), @('200', 'home'), @('208', 'settings'), @('400', 'mysites'), @('410', 'site'),
    @('200', 'mysites'), @('200', 'settings'), @('200', 'home'), @('207', 'details'), @('229', 'site'),
    @('200', 'details'), @('200', 'home'))

# ======================================================================
# small helpers
# ======================================================================
if (-not ('E2EV30.W' -as [type])) {
    Add-Type -Namespace E2EV30 -Name W -MemberDefinition @'
public delegate bool EnumProc(IntPtr h, IntPtr l);
[DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc f, IntPtr l);
[DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr p, EnumProc f, IntPtr l);
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, System.Text.StringBuilder s, int n);
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr hProcess, uint flags);
[DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
[StructLayout(LayoutKind.Sequential)] public struct RECT { public int l, t, r, b; }
[StructLayout(LayoutKind.Sequential)] public struct NID { public uint cbSize; public IntPtr hWnd; public uint uID; public Guid guidItem; }
[DllImport("shell32.dll")] public static extern int Shell_NotifyIconGetRect(ref NID id, out RECT r);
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
public static int Children(IntPtr h) {
    int n = 0;
    EnumChildWindows(h, delegate(IntPtr c, IntPtr l) { n++; return true; }, IntPtr.Zero);
    return n;
}
public static int TrayRect(IntPtr h) {
    NID id = new NID(); RECT r;
    id.cbSize = (uint)Marshal.SizeOf(typeof(NID)); id.hWnd = h; id.uID = 1;
    return Shell_NotifyIconGetRect(ref id, out r);
}
'@
}

function Quote-Arg([string]$s) {
    if ($s -eq '') { return '""' }
    if ($s -notmatch '[\s"]') { return $s }
    return '"' + (($s -replace '(\\*)"', '$1$1\"') -replace '(\\+)$', '$1$1') + '"'
}
function Get-Median($vals) {
    $a = @($vals | Where-Object { $null -ne $_ } | ForEach-Object { [double]$_ } | Sort-Object)
    if ($a.Count -eq 0) { return $null }
    if ($a.Count % 2) { return $a[[int][Math]::Floor($a.Count / 2)] }
    return ($a[$a.Count / 2 - 1] + $a[$a.Count / 2]) / 2
}
function Format-Stat($vals, [string]$unit) {
    $a = @($vals | Where-Object { $null -ne $_ } | ForEach-Object { [double]$_ })
    if ($a.Count -eq 0) { return 'n=0' }
    $m = $a | Measure-Object -Minimum -Maximum
    return ('n={0} median={1}{4} min={2}{4} max={3}{4}' -f $a.Count, (Get-Median $a), $m.Minimum, $m.Maximum, $unit)
}
# a file in the output folder (user-readable): masked. -Private: into the admin-only folder, as it is.
function Write-OutFile([string]$Name, $Lines, [switch]$Private) {
    $dir = $(if ($Private) { $script:Private } else { $script:Out })
    if (-not $dir) { $dir = $script:Out }
    $f = Join-Path $dir $Name
    $sub = Split-Path -Parent $f
    if (-not (Test-Path -LiteralPath $sub)) { New-Item -ItemType Directory -Force $sub | Out-Null }
    $l = @($Lines | ForEach-Object { if ($Private -and $script:Private) { [string]$_ } else { Hide-Sensitive ([string]$_) } })   # no admin-only folder (preview): masked too
    [IO.File]::WriteAllLines($f, [string[]]$l, (New-Object Text.UTF8Encoding($false)))
    return $f
}

# ======================================================================
# H0: start timings from a TurkishDPI.log (line formats of v2.1.0, src/app/app.c / log.c:
# "YYYY-MM-DD HH:MM:SS [app] <message>"; unknown lines are counted, never fatal)
# ======================================================================
function ConvertFrom-LogLine([string]$l) {
    if ($l -match '^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d) \[(\w+)\] (.*)$') {
        $t = [datetime]::ParseExact($Matches[1], 'yyyy-MM-dd HH:mm:ss', [Globalization.CultureInfo]::InvariantCulture)
        return @{ T = $t; Src = $Matches[2]; Msg = $Matches[3].TrimEnd() }
    }
    return $null
}
function Invoke-H0([string[]]$Lines, [string]$Dir, [string]$Label) {
    New-Item -ItemType Directory -Force $Dir | Out-Null
    $sessions = New-Object Collections.ArrayList
    $scans = New-Object Collections.ArrayList; $trials = New-Object Collections.ArrayList
    $fasts = New-Object Collections.ArrayList; $cmds = New-Object Collections.ArrayList
    $evs = New-Object Collections.ArrayList; $touts = New-Object Collections.ArrayList
    $cur = $null; $scan = $null; $trial = $null
    $cnt = @{ total = 0; unparsed = 0; known = 0; other = 0 }
    $newSession = {
        param($t, $ver)
        $s = [ordered]@{ n = $sessions.Count; start = $t; version = $ver; kind = 'app'; phases = [ordered]@{}; first_decision = '';
                         decision_s = $null; active_ms = $null; active_from = ''; scans = 0; trials = 0; lines = 0 }
        [void]$sessions.Add($s)
        return $s
    }
    foreach ($raw in $Lines) {
        $cnt.total++
        $e = ConvertFrom-LogLine $raw
        if (-not $e) { $cnt.unparsed++; continue }
        $m = $e.Msg
        if ($m -match '^TurkishDPI (\S+) starting$') {
            $cur = & $newSession $e.T $Matches[1]; $scan = $null; $trial = $null; $cnt.known++; continue
        }
        if (-not $cur) { $cur = & $newSession $null '(before the first start line)' }
        $cur.lines++
        $known = $true
        if ($m -match '^SELFTEST ') { $cur.kind = 'selftest' }
        elseif ($m -match '^start: (.+) t=(\d+)ms$') { if (-not $cur.phases.Contains($Matches[1])) { $cur.phases[$Matches[1]] = [int]$Matches[2] } }
        elseif ($m -match '^decision: preset (\d+) \((\d+)/(\d+)\) reason=(\S+)') {
            if (-not $cur.first_decision) {
                $cur.first_decision = "preset $($Matches[1]) $($Matches[2])/$($Matches[3]) reason=$($Matches[4])"
                if ($cur.start) { $cur.decision_s = [int]($e.T - $cur.start).TotalSeconds }
            }
            if ($scan) { $scan.end = 'decision'; $scan.seconds = [int]($e.T - $scan.t).TotalSeconds; $scan = $null }
            if ($trial -and $trial.end -eq 'open') { $trial.end = 'decided'; $trial.seconds = [int]($e.T - $trial.t).TotalSeconds }
        }
        elseif ($m -match '^scan: reason=(\S+)') {
            $scan = [ordered]@{ session = $cur.n; t = $e.T; reason = $Matches[1]; end = 'open'; seconds = $null }
            [void]$scans.Add($scan); $cur.scans++
        }
        elseif ($m -match '^(targets reachable without engine; standing by|driver error|engine start error|scan: interrupted)') {
            if ($scan) { $scan.end = ($Matches[1] -replace '[;:].*$', ''); $scan.seconds = [int]($e.T - $scan.t).TotalSeconds; $scan = $null }
            if ($m -match '^(driver error|engine start error)') { [void]$touts.Add([ordered]@{ session = $cur.n; t = $e.T; kind = 'engine-error'; text = $m }) }
        }
        elseif ($m -match '^fast start: preset (\d+) (\d+)/(\d+) avg (-?\d+) ms, control (\d+)/(\d+), (\d+) ms') {
            [void]$fasts.Add([ordered]@{ session = $cur.n; t = $e.T; preset = [int]$Matches[1]; score = "$($Matches[2])/$($Matches[3])"; avg_ms = [int]$Matches[4]; control = "$($Matches[5])/$($Matches[6])"; ms = [int]$Matches[7] })
        }
        elseif ($m -match '^starting engine: preset (\d+):') {
            if ($trial -and $trial.end -eq 'open') { $trial.end = 'superseded' }
            $trial = [ordered]@{ session = $cur.n; t = $e.T; preset = [int]$Matches[1]; end = 'open'; seconds = $null; score = ''; avg_ms = $null }
            [void]$trials.Add($trial); $cur.trials++
        }
        elseif ($m -match '^preset (\d+) score (\d+)/(\d+) avg (-?\d+) ms') {
            if ($trial -and $trial.preset -eq [int]$Matches[1] -and $trial.end -eq 'open') {
                $trial.end = 'scored'; $trial.score = "$($Matches[2])/$($Matches[3])"; $trial.avg_ms = [int]$Matches[4]; $trial.seconds = [int]($e.T - $trial.t).TotalSeconds
            }
        }
        elseif ($m -match "^preset (\d+): result of the fast start's check used") {
            if ($trial -and $trial.preset -eq [int]$Matches[1] -and $trial.end -eq 'open') { $trial.end = 'fast-check'; $trial.seconds = [int]($e.T - $trial.t).TotalSeconds }
        }
        elseif ($m -match '^engine did not start \(wait=(\d+), err=(-?\d+)\)') {
            [void]$touts.Add([ordered]@{ session = $cur.n; t = $e.T; kind = 'engine-did-not-start'; text = "wait=$($Matches[1]) err=$($Matches[2])" })
            if ($trial -and $trial.end -eq 'open') { $trial.end = 'engine-did-not-start'; $trial.seconds = [int]($e.T - $trial.t).TotalSeconds }
        }
        elseif ($m -match '^cmd: (\S+) served after (\d+) ms \(interrupted (.+)\)$') {
            [void]$cmds.Add([ordered]@{ session = $cur.n; t = $e.T; cmd = $Matches[1]; ms = [int]$Matches[2]; interrupted = $Matches[3] })
        }
        elseif ($m -match '^EV (.*)$') {
            $kv = [ordered]@{ session = $cur.n; t = $e.T.ToString('s') }
            foreach ($p in ($Matches[1] -split ' ')) { if ($p -match '^([a-z0-9_]+)=(.*)$') { $kv[$Matches[1]] = $Matches[2] } }
            [void]$evs.Add($kv)
        }
        elseif ($m -match '(?i)timed out|timeout|did not open every target|control sites unreachable|did not start') {
            [void]$touts.Add([ordered]@{ session = $cur.n; t = $e.T; kind = 'other'; text = $m })
        }
        else { $known = $false }
        if ($known) { $cnt.known++ } else { $cnt.other++ }
    }
    foreach ($s in $sessions) {
        if ($s.phases.Contains('verified')) { $s.active_ms = $s.phases['verified']; $s.active_from = 'start: verified' }
        elseif ($s.first_decision -and $s.phases.Contains('decided')) { $s.active_ms = $s.phases['decided']; $s.active_from = 'start: decided' }
    }
    $toCsv = { param($list, $name) if ($list.Count -gt 0) { @($list | ForEach-Object { $row = [ordered]@{}; foreach ($k in $_.Keys) { $v = $_[$k]; if ($v -is [datetime]) { $v = $v.ToString('s') }; if ($v -is [string]) { $v = Hide-Sensitive $v }; $row[$k] = $v }; New-Object PSObject -Property $row }) | Export-Csv -LiteralPath (Join-Path $Dir $name) -NoTypeInformation -Encoding UTF8 } }
    $sessRows = @($sessions | ForEach-Object {
        $s = $_
        [ordered]@{ session = $s.n; start = $(if ($s.start) { $s.start.ToString('s') } else { '' }); version = $s.version; kind = $s.kind
                    active_ms = $s.active_ms; active_from = $s.active_from; first_decision_after_s = $s.decision_s; first_decision = $s.first_decision
                    scans = $s.scans; trials = $s.trials; phases = (($s.phases.Keys | ForEach-Object { "$_=$($s.phases[$_])" }) -join '; ') }
    })
    & $toCsv $sessRows 'h0-sessions.csv'
    & $toCsv $scans 'h0-scans.csv'
    & $toCsv $trials 'h0-trials.csv'
    & $toCsv $fasts 'h0-fast-starts.csv'
    & $toCsv $cmds 'h0-cmd-served.csv'
    & $toCsv $touts 'h0-timeouts.csv'
    if ($evs.Count -gt 0) {
        $keys = New-Object Collections.ArrayList
        foreach ($e in $evs) { foreach ($k in $e.Keys) { if (-not $keys.Contains($k)) { [void]$keys.Add($k) } } }
        @($evs | ForEach-Object { $row = [ordered]@{}; foreach ($k in $keys) { $row[$k] = $(if ($_.Contains($k)) { Hide-Sensitive ([string]$_[$k]) } else { '' }) }; New-Object PSObject -Property $row }) |
            Export-Csv -LiteralPath (Join-Path $Dir 'h0-ev.csv') -NoTypeInformation -Encoding UTF8
    }
    $apps = @($sessions | Where-Object { $_.kind -eq 'app' -and $_.start })
    $sum = New-Object Collections.ArrayList
    [void]$sum.Add("H0 start timings: $Label")
    [void]$sum.Add(("lines: {0} (parsed as known {1}, other {2}, not a log line {3})" -f $cnt.total, $cnt.known, $cnt.other, $cnt.unparsed))
    [void]$sum.Add(("starts: {0} ({1} app, {2} selftest); versions: {3}" -f @($sessions | Where-Object { $_.start }).Count, $apps.Count, @($sessions | Where-Object { $_.kind -eq 'selftest' }).Count, ((@($sessions | Where-Object { $_.start }) | ForEach-Object { $_.version } | Sort-Object -Unique) -join ', ')))
    [void]$sum.Add('app starts, start -> protection active (ms, the "start: verified" / "start: decided" t= value): ' + (Format-Stat @($apps | ForEach-Object { $_.active_ms }) ' ms'))
    [void]$sum.Add('app starts, start line -> first "decision:" line (wall clock, 1 s resolution): ' + (Format-Stat @($apps | ForEach-Object { $_.decision_s }) ' s'))
    $ph = [ordered]@{}
    foreach ($s in $apps) { foreach ($k in $s.phases.Keys) { if (-not $ph.Contains($k)) { $ph[$k] = New-Object Collections.ArrayList }; [void]$ph[$k].Add($s.phases[$k]) } }
    foreach ($k in $ph.Keys) { [void]$sum.Add(("   phase {0,-30} {1}" -f $k, (Format-Stat $ph[$k] ' ms'))) }
    [void]$sum.Add('fast starts ("fast start: ... N ms"): ' + (Format-Stat @($fasts | ForEach-Object { $_.ms }) ' ms'))
    [void]$sum.Add('scans ("scan: reason=" -> end): ' + (Format-Stat @($scans | Where-Object { $null -ne $_.seconds } | ForEach-Object { $_.seconds }) ' s') + ('; still open at the end of a start: {0}' -f @($scans | Where-Object { $_.end -eq 'open' }).Count))
    foreach ($g in ($scans | Group-Object { $_.reason })) { [void]$sum.Add(("   reason {0,-20} {1}" -f $g.Name, (Format-Stat @($g.Group | ForEach-Object { $_.seconds }) ' s'))) }
    [void]$sum.Add('preset trials ("starting engine: preset N" -> "preset N score"): ' + (Format-Stat @($trials | Where-Object { $_.end -eq 'scored' } | ForEach-Object { $_.seconds }) ' s'))
    foreach ($g in ($trials | Group-Object { $_.preset } | Sort-Object { [int]$_.Name })) {
        $ok = @($g.Group | Where-Object { $_.score -match '^(\d+)/(\1)$' }).Count
        [void]$sum.Add(("   preset {0,-3} trials {1,-3} full score {2,-3} {3}" -f $g.Name, $g.Count, $ok, (Format-Stat @($g.Group | Where-Object { $null -ne $_.seconds } | ForEach-Object { $_.seconds }) ' s')))
    }
    [void]$sum.Add(('timeouts / engine errors: {0}' -f $touts.Count))
    foreach ($g in ($touts | Group-Object { $_.kind })) { [void]$sum.Add(("   {0,-22} {1}" -f $g.Name, $g.Count)) }
    [void]$sum.Add('"cmd: ... served after" (interrupted work): ' + (Format-Stat @($cmds | ForEach-Object { $_.ms }) ' ms'))
    [void]$sum.Add(('EV lines: {0}' -f $evs.Count))
    foreach ($g in ($evs | Group-Object { $_['type'] })) { [void]$sum.Add(("   type={0,-10} {1}" -f $g.Name, $g.Count)) }
    [void]$sum.Add('files: h0-sessions.csv h0-scans.csv h0-trials.csv h0-fast-starts.csv h0-cmd-served.csv h0-timeouts.csv h0-ev.csv (only those with rows)')
    [IO.File]::WriteAllLines((Join-Path $Dir 'h0-summary.txt'), [string[]]@($sum | ForEach-Object { Hide-Sensitive $_ }), (New-Object Text.UTF8Encoding($false)))
    return @{ Summary = @($sum); Sessions = $sessions; Scans = $scans; Trials = $trials; Fasts = $fasts; Cmds = $cmds; Evs = $evs; Timeouts = $touts; Count = $cnt }
}

# reads a log file through a shared handle (the app keeps writing)
function Read-SharedLines([string]$File) {
    try {
        $fs = [IO.File]::Open($File, 'Open', 'Read', 'ReadWrite')
        try { $sr = New-Object IO.StreamReader($fs, [Text.Encoding]::UTF8); return @($sr.ReadToEnd() -split "`r?`n" | Where-Object { $_ }) }
        finally { $fs.Dispose() }
    } catch { return @() }
}

# ---------- mode: H0 extractor only ----------
if ($H0From.Count -gt 0) {
    if (-not $OutDir) { $OutDir = Join-Path $Repo "build\e2e\h0-$stamp" }
    $script:Out = $OutDir
    $lines = @()
    foreach ($f in $H0From) {
        if (-not (Test-Path -LiteralPath $f)) { Write-Host "ERROR: $f does not exist"; exit 2 }
        $lines += Read-SharedLines $f
    }
    $r = Invoke-H0 $lines $OutDir ($H0From -join ' + ')
    $r.Summary | ForEach-Object { Write-Host $_ }
    Write-Host "H0 files: $OutDir"
    exit 0
}

# ======================================================================
# probe and window
# ======================================================================
function Uia {
    param([string[]]$A, [string]$Class = $script:Cls, [int]$TimeoutMs = 20000, [switch]$NoPid, [string[]]$Opts = @())
    $al = @('--tsv')
    if ($Class) { $al += '--class', $Class }
    if (-not $NoPid -and $script:AppPid -gt 0) { $al += '--pid', "$($script:AppPid)" }
    $al += $Opts
    $al += $A
    $psi = New-Object Diagnostics.ProcessStartInfo
    $psi.FileName = $script:ProbeExe
    $psi.Arguments = (($al | ForEach-Object { Quote-Arg $_ }) -join ' ')
    $psi.UseShellExecute = $false; $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true; $psi.CreateNoWindow = $true
    $psi.StandardOutputEncoding = [Text.Encoding]::UTF8
    $p = [Diagnostics.Process]::Start($psi)
    $so = $p.StandardOutput.ReadToEndAsync(); $se = $p.StandardError.ReadToEndAsync()
    if (-not $p.WaitForExit($TimeoutMs)) { try { $p.Kill() } catch { }; return @{ Rc = -1; Out = @('probe timed out') } }
    $p.WaitForExit()
    $lines = @((($so.Result + $se.Result) -split "`r?`n") | Where-Object { $_ -ne '' })
    return @{ Rc = $p.ExitCode; Out = $lines }
}
function ConvertFrom-Tsv([string]$l) {
    $f = $l -split "`t"
    if ($f.Count -lt 5 -or $f[0] -notmatch '^\d+$') { return $null }
    return New-Object PSObject -Property @{ Depth = [int]$f[0]; Type = $f[1]; Id = $f[2]; Name = $f[3]; Flags = $f[4]
                                            Value = $(if ($f.Count -gt 5) { $f[5] } else { '' })
                                            Focus = ($f[4] -match 'hasfocus'); Focusable = ($f[4] -match 'focusable')
                                            Toggle = $(if ($f[4] -match 'toggle=(\S+)') { $Matches[1] } else { '' }) }
}
function Get-Els([string]$Class = $script:Cls) {
    $r = Uia @('dump') -Class $Class
    return @($r.Out | ForEach-Object { ConvertFrom-Tsv $_ } | Where-Object { $_ })
}
# the window's own elements (no title bar subtree)
function Get-PageEls { return @(Get-Els | Where-Object { $_.Depth -eq 1 -and $_.Type -ne 'TitleBar' }) }
function Find-PageName($els) {
    $ids = @($els | ForEach-Object { $_.Id })
    if ($ids -contains '411') { return 'uninstall' }
    if ($ids -contains '410') { return 'mysites' }
    if ($ids -contains '222') { return 'site' }
    if ($ids -contains '221' -or $ids -contains '400') { return 'settings' }
    if ($ids -contains '229' -or $ids -contains '230') { return 'details' }
    if ($ids -contains '207' -and $ids -notcontains '200') { return 'home' }
    return 'unknown'
}
# compares $els with the expectations of $page; Chk for required ones, notes for the others
function Test-Expect([string]$page, $els, [string]$tag) {
    foreach ($x in $script:Expect[$page]) {
        $id = $x[0]; $type = $x[1]; $rx = Tr $x[2]; $req = [bool]$x[3]
        $hit = @($els | Where-Object { ($id -eq '' -or $_.Id -eq $id) -and $_.Type -eq $type -and $_.Name -match $rx })
        $what = "$tag ${page}: $type$(if ($id) { " id $id" }) name ~ /$($x[2])/"
        if ($req) { Chk ($hit.Count -gt 0) $what } elseif ($hit.Count -eq 0) { Ev "note: $what not present (state-dependent)" }
    }
    $unnamed = @($els | Where-Object { $_.Focusable -and $_.Type -in @('Button', 'CheckBox', 'Edit', 'RadioButton') -and -not $_.Name })
    Chk ($unnamed.Count -eq 0) "$tag ${page}: no focusable control without a name ($(@($unnamed | ForEach-Object { $_.Id }) -join ','))"
}
function Save-Dump([string]$Name, $els) {
    [void](Write-OutFile "uia\$Name.tsv" @($els | ForEach-Object { "{0}`t{1}`t{2}`t{3}`t{4}`t{5}" -f $_.Depth, $_.Type, $_.Id, $_.Name, $_.Flags, $_.Value }))
}
function Get-Hwnd { return [E2EV30.W]::Find($script:Cls, [uint32]$script:AppPid) }
function Test-Shown { $h = Get-Hwnd; return ($h -ne [IntPtr]::Zero -and [E2EV30.W]::IsWindowVisible($h)) }
function Invoke-Id([string]$Id) { $r = Uia @('invoke-id', $Id); return $r.Rc }
# goes to $page from wherever the window is: back to home first, then the path
function Go-Page([string]$page) {
    for ($i = 0; $i -lt 4; $i++) {
        $p = Find-PageName (Get-PageEls)
        if ($p -eq $page) { return $true }
        if ($p -eq 'home' -or $p -eq 'unknown') { break }
        if ($p -eq 'uninstall') { [void](Invoke-Id '411') } else { [void](Invoke-Id '200') }
        Start-Sleep -Milliseconds 450
    }
    $path = @{ home = @(); details = @('207'); settings = @('208'); mysites = @('208', '400'); uninstall = @('208', '220'); site = @('207', '229') }[$page]
    foreach ($id in $path) { [void](Invoke-Id $id); Start-Sleep -Milliseconds 450 }
    return ((Find-PageName (Get-PageEls)) -eq $page)
}
# One key through the probe; returns the focused element after it. Rules (B2 / item 9 of the review):
#  - ENTER / SPACE only with -ExpectFocus <automation id>: the probe reads the focused element of OUR window
#    (class + pid) right before the key and refuses (rc 11) when it is another one; never for id 412;
#  - on the uninstall page only ESC / BKSP / ALTLEFT;
#  - each key or chord is one SendInput call, the window is checked in front right before and right after.
# rc 9 (nothing sent: another window was in front) is tried once more; every other failure THROWS, so the
# step fails and no further key of it is sent.
function Send-Key([string]$k, [string]$ExpectFocus = '') {
    $page = Find-PageName (Get-PageEls)
    if ($page -eq 'uninstall' -and $k -notin @('ESC', 'BKSP', 'ALTLEFT')) { throw "refusing key $k on the uninstall page" }
    $opts = @()
    if ($k -in @('ENTER', 'SPACE')) {
        if (-not $ExpectFocus) { throw "refusing ${k}: no expected focus given" }
        if ($ExpectFocus -eq '412') { throw "refusing ${k}: never on the uninstall button" }
        $opts = @('--expect-focus', $ExpectFocus)
    }
    $r = Uia @('keys', $k) -Opts $opts
    if ($r.Rc -eq 9) { Start-Sleep -Milliseconds 700; $r = Uia @('keys', $k) -Opts $opts }
    $script:LastKeyRc = $r.Rc
    if ($r.Rc -ne 0) {
        Ev "keys ${k}: probe rc $($r.Rc) $($r.Out -join ' | ')"
        $why = @{ 9 = 'not sent, the window was not in front'; 10 = 'refused (uninstall button)'; 11 = 'not sent, the focus was not on the expected element'; 12 = 'the foreground changed right after the key' }[[int]$r.Rc]
        throw "key ${k}: probe rc $($r.Rc) ($why) - nothing further is sent in this step"
    }
    $line = @($r.Out | Where-Object { $_ -match '-> focus: ' } | Select-Object -Last 1)
    if ($line.Count -eq 0) { return $null }
    return (ConvertFrom-Tsv ($line[0] -replace '^.*-> focus: ', ''))
}
# puts $Text into the field $Id with ValuePattern.SetValue (no keystrokes); throws unless the value read back is $Text
function Set-FieldValue([string]$Id, [string]$Text) {
    $r = Uia @('setvalue-id', $Id, $Text)
    if ($r.Rc -ne 0) { throw "setting the value of $Id failed: probe rc $($r.Rc) $($r.Out -join ' | ')" }
}
function Get-FocusEl {
    $r = Uia @('focus')
    return (ConvertFrom-Tsv (@($r.Out)[0]))
}
# the focused element once it is $Id (up to 2 s), else the last one seen (or $null when the window is not in front)
function Wait-FocusId([string]$Id) {
    $f = $null
    for ($i = 0; $i -lt 8; $i++) {
        $g = Get-FocusEl
        if ($g) { $f = $g } elseif ($i -eq 0) { [void](Uia @('keys', 'WAIT')) }   # after a UIA Invoke the window may be behind: bring it to the front (no key is sent)
        if ($f -and $f.Id -eq $Id) { break }
        Start-Sleep -Milliseconds 250
    }
    return $f
}

# ======================================================================
# processes, log, ini
# ======================================================================
function Get-ProcInfo {
    return @(Get-CimInstance Win32_Process -Filter "Name='TurkishDPI.exe'" -ErrorAction SilentlyContinue | ForEach-Object {
        New-Object PSObject -Property @{ Pid = $_.ProcessId; Parent = $_.ParentProcessId; Path = $_.ExecutablePath; Cmd = $_.CommandLine
                                         Start = $(if ($_.CreationDate) { $_.CreationDate.ToString('s') } else { '' }) } })
}
function Get-EngineOf([int]$AppPid) { return @(Get-CimInstance Win32_Process -Filter "Name='TurkishDPI.exe' AND ParentProcessId=$AppPid" -ErrorAction SilentlyContinue | Where-Object { $_.CommandLine -match '--engine' }) }
function Test-AppAlive { return ($script:AppPid -gt 0 -and [bool](Get-Process -Id $script:AppPid -ErrorAction SilentlyContinue)) }
function Get-ResUse([int]$ProcId) {
    $p = Get-Process -Id $ProcId -ErrorAction SilentlyContinue
    if (-not $p) { return $null }
    $mods = @(); try { $mods = @($p.Modules | ForEach-Object { $_.ModuleName }) } catch { }
    $gdi = [E2EV30.W]::GetGuiResources($p.Handle, 0); $usr = [E2EV30.W]::GetGuiResources($p.Handle, 1)
    return New-Object PSObject -Property @{ Modules = $mods.Count; Gdiplus = [bool]($mods -contains 'gdiplus.dll'); PrivateMB = [Math]::Round($p.PrivateMemorySize64 / 1MB, 2)
                                            WorkingSetMB = [Math]::Round($p.WorkingSet64 / 1MB, 2); Gdi = $gdi; User = $usr }
}
function Format-Res($r) { if (-not $r) { return '(process gone)' }; return ('modules {0}, gdiplus.dll loaded {1}, private {2} MB, working set {3} MB, GDI {4}, USER {5}' -f $r.Modules, $r.Gdiplus, $r.PrivateMB, $r.WorkingSetMB, $r.Gdi, $r.User) }
function Get-IniStr([string]$Key) { return (Get-IniString $Key) }

# -SeedSite goes into the ini's Sites= once, before the first start of the test app for the UI steps
# (only when site-check runs; never before the selftests); the ini is restored at the end.
$script:Seeded = $false
function Seed-SitesOnce {
    if ($script:Seeded -or $script:IsPreview -or -not $script:WantSeed) { return }
    if ((Get-AppProcs).Count -gt 0) { throw 'refusing to seed Sites= while one of our TurkishDPI processes runs' }
    if (-not $script:IniBackedUp) { throw 'refusing to change the ini: no good backup of it' }
    $sites = Get-IniStr 'Sites'
    if ($sites -notmatch [regex]::Escape($SeedSite)) { Set-IniValue 'Sites' $(if ($sites) { "$sites,$SeedSite" } else { $SeedSite }) }
    $script:Seeded = $true
    Out-Line "   ini Sites= seeded with $SeedSite (restored with the ini at the end)"
}
# Starts a test build from the protected run folder (never a selftest). -Tray: the quiet start.
function Start-Candidate([string]$Exe, [switch]$Tray) {
    Seed-SitesOnce
    $sp = @{ FilePath = $Exe; PassThru = $true; WorkingDirectory = (Split-Path $Exe) }
    if ($Tray) { $sp.ArgumentList = '--tray' }
    $p = Start-Process @sp
    $script:AppPid = $p.Id; $script:ExpectPid = $p.Id
    return $p
}
# our app is running with its window shown and a decision made (starts it when needed)
function Ensure-App {
    if ($script:IsPreview) { if (-not (Test-AppAlive)) { throw 'the preview window is gone' }; return }
    if (-not (Test-AppAlive)) {
        [void](Stop-AllApp)
        $m = Get-LogMark
        [void](Start-Candidate $script:AppExe)
        if (-not (Wait-Until { (Get-Hwnd) -ne [IntPtr]::Zero } 20 250)) { throw 'no window of the test build appeared' }
        [void](Wait-Log $m 'decision: preset|driver error|standing by' 90)
    }
    if (-not (Test-Shown)) { Show-ByTray | Out-Null }
    if (-not (Wait-Until { Test-Shown } 8 200)) { throw 'the window could not be shown' }
}
# shows the window with a real click on OUR verified tray icon (probe: exactly one candidate, inside the
# shell's rectangle of our window's icon); when the icon cannot be verified (rc 13) or the click does not
# show the window, a second start of the same exe shows the running window instead - both are logged
function Show-ByTray {
    if ($script:IsPreview) { return 'none' }   # a --ui-preview window has no tray icon (the probe refuses too)
    $r = Uia @('trayclick', 'left')
    $r.Out | ForEach-Object { Ev "trayclick: $_" }
    if ($r.Rc -eq 0 -and (Wait-Until { Test-Shown } 5 100)) { return 'tray' }
    Ev "WARN: the tray click did not show the window (probe rc $($r.Rc)$(if ($r.Rc -eq 13) { ': our icon could not be verified, nothing was clicked' })); a second start shows it instead"
    $p2 = Start-Process -FilePath $script:AppExe -PassThru; [void]$p2.WaitForExit(15000)
    if (Wait-Until { Test-Shown } 5 200) { return 'second-start' }
    return 'none'
}
# opens the tray menu (right click on OUR verified icon) and chooses the item starting with $Label (Down + Enter,
# Enter only while that item is highlighted); $null when the menu could not be used
function Use-TrayMenu([string]$Label, [switch]$DumpOnly) {
    if ($script:IsPreview) { return $null }
    $r = Uia @('trayclick', 'right')
    if ($r.Rc -ne 0) { Ev "tray right click not done: rc $($r.Rc) $($r.Out -join ' | ')"; return $null }
    if (-not (Wait-Until { [E2EV30.W]::Find('#32768', [uint32]$script:AppPid) -ne [IntPtr]::Zero } 4 100)) { Ev 'the tray menu did not open'; return $null }
    Start-Sleep -Milliseconds 300
    $d = Uia @('menu', 'dump') -Class ''
    $items = @($d.Out | ForEach-Object { ConvertFrom-Tsv $_ } | Where-Object { $_ -and $_.Type -eq 'MenuItem' })
    Ev ('tray menu: ' + (($items | ForEach-Object { $_.Name + $(if ($_.Flags -match 'disabled') { ' (grayed)' } else { '' }) }) -join ' | '))
    if ($DumpOnly) { [void](Uia @('menu', 'close') -Class ''); return $items }
    $k = Uia @('menu', 'key', $Label) -Class ''
    Ev ("tray menu '" + $Label + "': rc $($k.Rc) " + ($k.Out -join ' | '))
    if ($k.Rc -ne 0) { [void](Uia @('menu', 'close') -Class ''); return $null }
    return $items
}
# the tooltip of OUR verified icon (same verification as the click); $null when it cannot be verified
function Get-TrayTip {
    if ($script:IsPreview) { return $null }
    $r = Uia @('traytip')
    if ($r.Rc -ne 0) { Ev "traytip: rc $($r.Rc) $($r.Out -join ' | ')"; return $null }
    $l = @($r.Out | Where-Object { $_ -match "^tip='" })
    if ($l.Count -eq 0) { return $null }
    if ($l[0] -match "^tip='(.*)'$") { return $Matches[1] }
    return $null
}

# ======================================================================
# packages: <dir or exe> + WinDivert files (from the folder itself, else -WinDivertDir\<x64|x86>)
# ======================================================================
function Resolve-Pkg([string]$Given, [string]$Arch) {
    $r = @{ Arch = $Arch; Ok = $false; Problems = @(); Files = [ordered]@{} }
    if (-not $Given) { $r.Problems += "no -$($Arch.ToUpper()) given"; return $r }
    $exe = $Given
    if (Test-Path -LiteralPath $Given -PathType Container) { $exe = Join-Path $Given 'TurkishDPI.exe' }
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { $r.Problems += "no TurkishDPI.exe at $exe"; return $r }
    $exe = (Resolve-Path -LiteralPath $exe).Path
    $r.Files['TurkishDPI.exe'] = $exe
    $dir = Split-Path $exe
    $need = @('WinDivert.dll', 'WinDivert64.sys'); if ($Arch -eq 'x86') { $need += 'WinDivert32.sys' }
    foreach ($n in $need) {
        $c = Join-Path $dir $n
        if (-not (Test-Path -LiteralPath $c) -and $WinDivertDir) { $c = Join-Path (Join-Path $WinDivertDir $Arch) $n }
        if (Test-Path -LiteralPath $c) { $r.Files[$n] = (Resolve-Path -LiteralPath $c).Path } else { $r.Problems += "$n for $Arch not found (next to the exe or in -WinDivertDir\$Arch)" }
    }
    $r.Ok = ($r.Problems.Count -eq 0)
    return $r
}
function Copy-Pkg($pkg, [string]$To) {
    New-Item -ItemType Directory -Force $To | Out-Null
    foreach ($n in $pkg.Files.Keys) {
        $src = $pkg.Files[$n]; $dst = Join-Path $To $n
        Copy-Item -LiteralPath $src -Destination $dst -Force
        if ((Get-FileSha $dst) -ne (Get-FileSha $src)) { throw "$src changed while it was copied" }
    }
    $exe = Join-Path $To 'TurkishDPI.exe'
    $script:KnownExes += $exe
    return $exe
}

# ======================================================================
# step bodies (shared by the real run and the preview trial)
# ======================================================================
function Step-WindowWalk {
    Ensure-App
    $w = Get-Els
    $win = @($w | Where-Object { $_.Depth -eq 0 })
    $title = $(if ($script:IsPreview) { '^TurkishDPI \(' } else { '^TurkishDPI$' })
    Chk ($win.Count -gt 0 -and $win[0].Name -match $title) "window name is '$(if ($win.Count) { $win[0].Name })'"
    [void](Go-Page 'home')
    # --- UI Automation Invoke
    $n = 0
    $els = Get-PageEls; Save-Dump ('walk-{0:d2}-home' -f $n) $els
    Chk ((Find-PageName $els) -eq 'home') 'start on home'
    Test-Expect 'home' $els 'invoke'
    $hs = @($els | Where-Object { $_.Type -eq 'Text' } | Select-Object -First 1)
    if ($hs.Count) { Ev "home status text: $($hs[0].Name)" }
    foreach ($s in $script:InvokeWalk) {
        $n++
        $rc = Invoke-Id $s[0]
        Start-Sleep -Milliseconds 450
        $els = Get-PageEls; $pg = Find-PageName $els
        Save-Dump ('walk-{0:d2}-{1}' -f $n, $pg) $els
        Chk ($rc -eq 0 -and $pg -eq $s[1]) "invoke id $($s[0]) -> page $($s[1]) (got $pg, probe rc $rc)"
        if ($pg -eq $s[1]) { Test-Expect $pg $els 'invoke' }
        if ($pg -eq 'details') {
            $net = @($els | Where-Object { $_.Type -eq 'Text' -and $_.Name -match (Tr '^A\u011f: (.+?)\.?$') })
            if ($net.Count -and $net[0].Name -match (Tr '^A\u011f: (.+?)\.?$')) { $script:NetName = $Matches[1]; Add-MaskWord $script:NetName '<network>' }
        }
        $f = Get-FocusEl
        if ($f) { Ev "   focus after invoke: $($f.Type) id=$($f.Id) '$($f.Name)'" }
    }
    # --- keyboard only
    [void](Go-Page 'home')
    $prevFocus = ''
    foreach ($s in $script:KeyWalk) {
        $k = $s[0]; $want = $s[1]; $wantFocus = $s[2]
        $f = $null
        if ($k -like 'TABTO:*') {
            $target = $k.Substring(6)
            for ($i = 0; $i -lt 14; $i++) { $f = Send-Key 'TAB'; if ($f -and $f.Id -eq $target) { break } }
            if (-not ($f -and $f.Id -eq $target)) {
                Chk $false "Tab reaches id $target within 14 presses (last focus: $(if ($f) { "$($f.Type) id=$($f.Id)" } else { 'none' }))"
                throw "the keyboard walk stops: Tab never reached id $target, so no Enter is sent"
            }
        } elseif ($k -like 'SET=*') {
            Set-FieldValue $wantFocus $k.Substring(4)
        } elseif ($k -in @('ENTER', 'SPACE')) {
            $f = Send-Key $k -ExpectFocus $prevFocus
        } else { $f = Send-Key $k }
        Start-Sleep -Milliseconds 400
        if ($wantFocus -and -not ($f -and $f.Id -eq $wantFocus)) { $f = Wait-FocusId $wantFocus }   # the page may move the focus after the key
        $els = Get-PageEls; $pg = Find-PageName $els
        $okPage = ($pg -eq $want)
        $okFocus = (-not $wantFocus) -or ($f -and $f.Id -eq $wantFocus)
        Chk $okPage "key $k -> page $want (got $pg)"
        if ($wantFocus) { Chk $okFocus "key $k -> focus id $wantFocus (got $(if ($f) { "$($f.Type) id=$($f.Id) '$($f.Name)'" } else { 'none' }))" }
        elseif ($f) { Ev "   focus after ${k}: $($f.Type) id=$($f.Id) '$($f.Name)'" }
        if (-not ($okPage -and $okFocus)) { throw "the keyboard walk stops after ${k}: page or focus not as expected, no further key is sent" }
        $prevFocus = $wantFocus
    }
    # the field written by the walk is emptied again (no keystrokes)
    if (Go-Page 'site') { Set-FieldValue '100' '' }
    [void](Go-Page 'home')
}

# card text on Site kontrolu: the texts after "Kontrol et" (222)
function Get-SiteCard {
    $els = Get-PageEls
    $after = $false; $t = @()
    foreach ($e in $els) { if ($e.Id -eq '222') { $after = $true; continue }; if ($after -and $e.Type -eq 'Text' -and $e.Name) { $t += $e.Name } }
    return @{ Text = ($t -join ' / '); Busy = [bool](@($els | Where-Object { $_.Id -eq '231' }).Count) }
}
# the site goes into the field by ValuePattern.SetValue; Enter only after the field (id 100) was read to
# have the focus and to hold exactly $Site (and the probe checks the focus again right before the key)
function Start-SiteCheck([string]$Site) {
    if (-not (Go-Page 'site')) { throw 'Site kontrolu could not be opened' }
    Set-FieldValue '100' $Site
    [void](Uia @('setfocus-id', '100'))
    $f = Wait-FocusId '100'
    if (-not ($f -and $f.Id -eq '100')) { throw "the site field (id 100) does not have the focus (focus: $(if ($f) { "$($f.Type) id=$($f.Id)" } else { 'none' })): Enter not sent" }
    $v = @(Get-PageEls | Where-Object { $_.Id -eq '100' })
    if ($v.Count -eq 0 -or $v[0].Value -ne $Site) { throw "the site field does not hold '$Site' (it holds '$(if ($v.Count) { $v[0].Value })'): Enter not sent" }
    [void](Send-Key 'ENTER' -ExpectFocus '100')
    return $true
}
function Step-SiteCheck {
    Ensure-App
    $results = @{}
    foreach ($site in @($BlockedSite, $OpenSite)) {
        $m = $(if ($script:IsPreview) { $null } else { Get-LogMark })
        Chk (Start-SiteCheck $site) "site page open, '$site' typed, Enter pressed"
        $busy = (Uia @('wait-id', '231', '5000')).Rc -eq 0
        $limit = $(if ($script:IsPreview) { 30000 } else { 90000 })
        $done = (-not $busy) -or ((Uia @('gone-id', '231', "$limit") -TimeoutMs ($limit + 10000)).Rc -eq 0)
        Ev "check of ${site}: busy card seen $busy"
        if (-not $script:IsPreview) { [void](Wait-Log $m '\[app\] EV type=site ' 90) }
        $card = Get-SiteCard
        Ev "card for ${site}: $($card.Text)"
        if ($script:IsPreview -and -not $done) { Ev "note (preview): the mock search for $site still runs after 30 s (scenario-driven, not a fault)" }
        else { Chk $done "the check of $site ended within $($limit / 1000) s" }
        if (-not $script:IsPreview) {
            $ev = @(Select-LogSince $m '\[app\] EV type=site ')
            $diag = @(Select-LogSince $m 'site test: diagnosis')
            $ev | ForEach-Object { Ev "log: $_" }; $diag | ForEach-Object { Ev "log: $_" }
            $out = $(if ($ev.Count -and $ev[-1] -match ' out=(\S+)') { $Matches[1] } else { '' })
            $results[$site] = $out
            Chk ($card.Text -match (Tr '\u00e7\u0131l\u0131yor')) "$site opens (card says '...a\u00e7\u0131l\u0131yor')"
            if ($site -eq $OpenSite) { Chk ($ev.Count -gt 0 -and $ev[-1] -match ' diag=- ' -and $out -eq 'untouched') "$OpenSite opened at once (EV diag=- out=untouched)" }
            else { Chk ($out -in @('untouched', 'settled')) "$BlockedSite opened with the running method or after a search (out=$out)" }
        } else { Ev 'skip (preview): log / EV checks; the mock controller answers' }
    }
    # cancel of a running check
    $m = $(if ($script:IsPreview) { $null } else { Get-LogMark })
    [void](Start-SiteCheck $SlowSite)
    $busy = (Uia @('wait-id', '231', '4000')).Rc -eq 0
    if ($busy) {
        $rc = Invoke-Id '231'
        Chk ($rc -eq 0) "'\u0130ptal' (id 231) pressed while the check of $SlowSite ran"
        Chk ((Uia @('gone-id', '231', '3000')).Rc -eq 0) "the busy card is gone within 3 s"
        if (-not $script:IsPreview) {
            Chk (Wait-Log $m 'site test: (cancel requested|cancelled before it began|interrupted)' 20) 'log: site test cancelled'
            [void](Wait-Log $m '\[app\] EV type=site .*out=interrupted' 20)
            Select-LogSince $m 'site test|EV type=site' | ForEach-Object { Ev "log: $_" }
        }
        # Esc variant: a second slow check, cancelled with Esc (first Esc cancels, the page stays)
        [void](Start-SiteCheck $SlowSite)
        if ((Uia @('wait-id', '231', '4000')).Rc -eq 0) {
            [void](Send-Key 'ESC')
            Chk ((Uia @('gone-id', '231', '3000')).Rc -eq 0) 'Esc cancels the running check'
            Chk ((Find-PageName (Get-PageEls)) -eq 'site') 'the first Esc keeps Site kontrolu open (V3-SPEC 7)'
        } else { Ev 'WARN: the second slow check was not busy long enough: the Esc cancel was NOT exercised' }
    } else {
        Ev "WARN: the check of $SlowSite was never seen busy (ended too fast?): cancel NOT exercised; card: $((Get-SiteCard).Text)"
    }
    # tray item "Bir siteyi kontrol et..." opens the window on Site kontrolu
    if (-not $script:IsPreview) {
        [void](Go-Page 'home')
        [void](Hide-Window)
        $items = Use-TrayMenu (Tr 'Bir siteyi kontrol et')
        if ($items) {
            Chk (Wait-Until { Test-Shown } 5 200) 'tray "Bir siteyi kontrol et..." shows the window'
            $f = Get-FocusEl
            Chk ((Find-PageName (Get-PageEls)) -eq 'site') 'it opens on Site kontrolu'
            Ev "focus: $(if ($f) { "$($f.Type) id=$($f.Id)" })"
        } else { Chk $false 'tray menu opened' }
    } else { Ev 'skip (preview): no tray icon in --ui-preview' }
    # Sitelerim: the seeded site is removed through its trash button
    [void](Go-Page 'mysites')
    $els = Get-PageEls; Save-Dump 'mysites-before' $els
    $rows = @($els | Where-Object { $_.Name -like ((Tr 'Kald\u0131r: ') + '*') })
    Ev ('Sitelerim rows: ' + (($rows | ForEach-Object { $_.Name }) -join ' | '))
    if ($results[$BlockedSite] -eq 'settled') { Chk (@($rows | Where-Object { $_.Name -match [regex]::Escape($BlockedSite) }).Count -gt 0) "$BlockedSite was added to Sitelerim by the search" }
    elseif (-not $script:IsPreview) { Ev "note: adding through the UI happens only when a search fixes a site (out=settled); $BlockedSite opened with the running method, so nothing was added - the seeded row stands in for it" }
    $seedBtn = @($rows | Where-Object { $_.Name -eq ((Tr 'Kald\u0131r: ') + $SeedSite) })
    if ($seedBtn.Count -eq 0) { if ($script:IsPreview) { Ev 'skip (preview): no user site in the scenario' } else { Chk $false "the seeded site $SeedSite has a row in Sitelerim" } }
    else {
        $m = Get-LogMark
        $rc = Invoke-Id $seedBtn[0].Id
        Chk ($rc -eq 0) "trash of $SeedSite (id $($seedBtn[0].Id)) pressed"
        Chk (Wait-Until { @(Get-PageEls | Where-Object { $_.Name -eq ((Tr 'Kald\u0131r: ') + $SeedSite) }).Count -eq 0 } 15 500) "$SeedSite row gone within 15 s"
        if (-not $script:IsPreview) {
            Chk (Wait-Log $m 'site remove: removed' 10) 'log "site remove: removed"'
            Chk ((Get-IniStr 'Sites') -notmatch [regex]::Escape($SeedSite)) "ini Sites= no longer holds $SeedSite"
        }
    }
    [void](Go-Page 'home')
}
function Hide-Window { $h = Get-Hwnd; if ($h -ne [IntPtr]::Zero) { [void][E2EV30.W]::PostMessageW($h, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) }; return (Wait-Until { -not (Test-Shown) } 5 200) }
function Wait-Engine([bool]$Want, [double]$Sec) {
    if ($script:IsPreview) { return $true }
    return (Wait-Until { ((Get-EngineOf $script:AppPid).Count -gt 0) -eq $Want } $Sec 500)
}
function Step-Pause {
    Ensure-App
    [void](Go-Page 'home')
    $pauseBtn = { @(Get-PageEls | Where-Object { $_.Id -eq '206' }) }
    $b = & $pauseBtn
    if ($b.Count -eq 0) { Skip-Step 'home shows no pause toggle (id 206) in this state' }
    if ($script:IsPreview) {
        Chk ((Invoke-Id '206') -eq 0) "window: '$($b[0].Name)' (id 206) can be invoked"
        Skip-Step 'preview: the pause toggle is gated in --ui-preview (preview_action), no controller, no tray icon'
    }
    if ($b[0].Name -ne 'Duraklat') { Ev "the toggle reads '$($b[0].Name)': resumed first"; [void](Invoke-Id '206'); Start-Sleep 2 }
    # --- window
    $m = $(if ($script:IsPreview) { $null } else { Get-LogMark })
    Chk ((Invoke-Id '206') -eq 0) 'window: "Duraklat" pressed'
    Chk (Wait-Until { $x = & $pauseBtn; $x.Count -and $x[0].Name -eq 'Devam et' } 10 300) 'window: the toggle reads "Devam et"'
    if (-not $script:IsPreview) {
        Chk (Wait-Log $m '\[app\] paused$' 10) 'log "paused"'
        Chk (Wait-Engine $false 15) 'engine process stopped'
    }
    $m = $(if ($script:IsPreview) { $null } else { Get-LogMark })
    Chk ((Invoke-Id '206') -eq 0) 'window: "Devam et" pressed'
    Chk (Wait-Until { $x = & $pauseBtn; $x.Count -and $x[0].Name -eq 'Duraklat' } 60 500) 'window: the toggle reads "Duraklat" again'
    if (-not $script:IsPreview) {
        Chk (Wait-Log $m '\[app\] resumed$' 10) 'log "resumed"'
        Chk (Wait-Engine $true 60) 'engine process running again'
        [void](Wait-Log $m 'decision: preset|standing by' 60)
    }
    if ($script:IsPreview) { Ev 'skip (preview): tray menu, tooltip and timed pause need the tray icon'; return }
    # --- tray menu
    [void](Hide-Window)
    $m = Get-LogMark
    $items = Use-TrayMenu 'Duraklat'
    Chk ($items -and @($items | Where-Object { $_.Name -eq '1 saat duraklat' }).Count -eq 1) 'tray menu lists "1 saat duraklat"'
    Chk (Wait-Log $m '\[app\] paused$' 10) 'tray "Duraklat": log "paused"'
    Chk (Wait-Engine $false 15) 'engine stopped'
    Start-Sleep -Seconds 1
    $tip = Get-TrayTip; Ev "tooltip: $tip"
    Chk ($tip -match (Tr 'TurkishDPI \u00b7 Duraklat\u0131ld\u0131')) 'tooltip says "TurkishDPI - Duraklatildi"'
    $m = Get-LogMark
    $items = Use-TrayMenu 'Devam et'
    Chk (Wait-Log $m '\[app\] resumed$' 10) 'tray "Devam et": log "resumed"'
    Chk (Wait-Engine $true 60) 'engine running again'
    [void](Wait-Log $m 'decision: preset|standing by' 60)
    $tip = Get-TrayTip; Ev "tooltip: $tip"
    Chk ($tip -and $tip -notmatch (Tr 'Duraklat\u0131ld\u0131')) 'tooltip no longer says paused'
    # --- 1 saat duraklat (the resume itself is NOT waited for: checked by its log line, menu and tooltip)
    $m = Get-LogMark
    $at = (Get-Date).AddMinutes(60)
    $items = Use-TrayMenu '1 saat duraklat'
    Chk (Wait-Log $m 'paused for 60 minute\(s\)' 10) 'log "paused for 60 minute(s)"'
    Chk (Wait-Log $m '\[app\] EV type=pause act=start min=60' 10) 'log "EV type=pause act=start min=60" (the timer is set)'
    Chk (Wait-Engine $false 15) 'engine stopped'
    $items = Use-TrayMenu '' -DumpOnly
    $info = @($items | Where-Object { $_.Name -match (Tr '^Saat (\d\d):(\d\d) olunca devam eder$') })
    $okAt = $false
    if ($info.Count -and $info[0].Name -match '(\d\d):(\d\d)') {
        $shown = Get-Date -Hour ([int]$Matches[1]) -Minute ([int]$Matches[2]) -Second 0
        if ($shown -lt (Get-Date).AddMinutes(-5)) { $shown = $shown.AddDays(1) }
        $okAt = [Math]::Abs(($shown - $at).TotalMinutes) -le 2
        Ev "menu shows the resume time $($Matches[1]):$($Matches[2]); expected about $($at.ToString('HH:mm'))"
    }
    Chk ($info.Count -eq 1 -and ($info[0].Flags -match 'disabled')) 'tray menu shows the grayed "Saat ss:dd olunca devam eder"'
    Chk $okAt 'the resume time is about 60 minutes from now'
    $tip = Get-TrayTip; Ev "tooltip: $tip"
    Chk ($tip -match (Tr 'Saat \d\d:\d\d olunca devam eder')) 'tooltip carries the resume time'
    Ev 'NOT checked: the timed resume itself (nobody waits an hour); src/app/ctlrules.c ctl_pause_due is unit tested'
    # resume through the window
    Ensure-App   # shown (tray click or second start) and checked visible: a hidden window ignores Invoke
    [void](Go-Page 'home')
    $m = Get-LogMark
    Chk ((Invoke-Id '206') -eq 0) 'window: "Devam et" pressed during the timed pause'
    Chk (Wait-Log $m '\[app\] resumed$' 10) 'log "resumed"'
    Chk (Wait-Engine $true 60) 'engine running again'
    [void](Wait-Log $m 'decision: preset|standing by' 60)
}
function Step-Settings {
    Ensure-App
    Chk (Go-Page 'settings') 'Ayarlar open'
    $els = Get-PageEls; Save-Dump 'settings' $els
    # --- payment protection: No first (nothing changes), then Yes; back to the original
    $pay = @($els | Where-Object { $_.Id -eq '213' })
    $orig = $(if ($pay.Count) { $pay[0].Toggle } else { '' })
    $iniOrig = $(if ($script:IsPreview) { $null } else { Get-IniInt 'PaymentProtection' })
    Ev "payment protection at the start: switch $orig, ini $iniOrig"
    $boxCls = '#32770'
    $toggle = {
        param([string]$answer)
        $m = $(if ($script:IsPreview) { $null } else { Get-LogMark })
        $before = (@(Get-PageEls | Where-Object { $_.Id -eq '213' })[0]).Toggle
        # if UIA Invoke should block while the confirmation box is modal, the probe is given up after 6 s
        # (the box is then answered below all the same)
        $ir = Uia @('invoke-id', '213') -TimeoutMs 6000
        if ($ir.Rc -ne 0) { Ev "invoke of the payment switch: probe rc $($ir.Rc) $($ir.Out -join ' | ')" }
        if ($before -eq 'on' -and -not $script:IsPreview) {
            $box = Wait-Until { [E2EV30.W]::Find($boxCls, [uint32]$script:AppPid) -ne [IntPtr]::Zero } 5 100
            Chk $box 'turning it OFF asks first (message box of our process)'
            if ($box) {
                $d = Uia @('dump') -Class $boxCls
                $texts = @($d.Out | ForEach-Object { (ConvertFrom-Tsv $_) } | Where-Object { $_ -and $_.Type -in 'Text', 'Button' } | ForEach-Object { $_.Name })
                Ev ('box: ' + ($texts -join ' | '))
                # only OUR question is answered: its text names the switch ("Banka sitelerine dokunma", ASCII)
                if (-not (($texts -join ' ') -match 'Banka sitelerine dokunma')) {
                    $script:Abort = $true
                    throw 'a message box of our process that is NOT the payment confirmation is open: not answered; the remaining steps are skipped and the restore runs'
                }
                $id = $(if ($answer -eq 'yes') { '6' } else { '7' })   # IDYES / IDNO
                $r = Uia @('invoke-id', $id) -Class $boxCls
                Chk ($r.Rc -eq 0) "box answered '$answer' (button id $id)"
                [void](Wait-Until { [E2EV30.W]::Find($boxCls, [uint32]$script:AppPid) -eq [IntPtr]::Zero } 5 100)
            }
        }
        Start-Sleep -Milliseconds 800
        $after = (@(Get-PageEls | Where-Object { $_.Id -eq '213' })[0]).Toggle
        return @{ Before = $before; After = $after; Mark = $m }
    }
    if ($orig -eq 'on') {
        if (-not $script:IsPreview) {   # the preview flips the switch without asking (no --sim-paygate)
            $t = & $toggle 'no'
            Chk ($t.After -eq 'on') "answering 'No' keeps it on (now $($t.After))"
        }
        $t = & $toggle 'yes'
        Chk ($t.After -eq 'off') "switch off (now $($t.After))"
        if (-not $script:IsPreview) {
            Chk (Wait-Log $t.Mark 'payment protection off' 10) 'log "payment protection off"'
            Chk ((Get-IniInt 'PaymentProtection') -eq 0) 'ini PaymentProtection=0'
            if (Wait-Log $t.Mark 'starting engine: preset' 30) { Chk (@(Select-LogSince $t.Mark 'starting engine: preset' | Where-Object { $_ -match '--no-payment-exclude' }).Count -gt 0) 'the engine restarted with --no-payment-exclude' }
            else { Ev 'note: no engine restart logged within 30 s' }
        }
        $t = & $toggle 'yes'
        Chk ($t.After -eq 'on') "switch back on (now $($t.After))"
        if (-not $script:IsPreview) { Chk (Wait-Log $t.Mark 'payment protection on' 10) 'log "payment protection on"' }
    } elseif ($orig -eq 'off') {
        $t = & $toggle 'yes'; Chk ($t.After -eq 'on') "switch on (now $($t.After))"
        $t = & $toggle 'yes'; Chk ($t.After -eq 'off') "switch back off (now $($t.After))"
    } else { Chk $false 'payment switch (id 213) found with a toggle state' }
    if (-not $script:IsPreview) { Chk ((Get-IniInt 'PaymentProtection') -eq $iniOrig) "ini PaymentProtection back to $iniOrig" }
    # --- autostart: toggled twice, back to the original; the task checked after each
    if ($script:IsPreview) { Ev 'skip (preview): autostart needs the real app (logon task)' }
    else {
        $had = [bool](Get-LogonTask)
        Ev "logon task at the start: $(Get-TaskDesc)"
        $m = Get-LogMark
        $sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
        $user = [Security.Principal.WindowsIdentity]::GetCurrent().Name
        for ($n = 1; $n -le 2; $n++) {
            $want = $(if ($n -eq 1) { -not $had } else { $had })
            Chk (Wait-Until { $s = @(Get-PageEls | Where-Object { $_.Id -eq '212' }); $s.Count -and $s[0].Toggle -in 'on', 'off' -and $s[0].Name -notmatch 'denetleniyor' } 20 500) 'autostart switch state known'
            Chk ((Invoke-Id '212') -eq 0) "autostart switch pressed ($n of 2)"
            Chk (Wait-Until { [bool](Get-LogonTask) -eq $want } 25 500) "logon task $(if ($want) { 'present' } else { 'absent' }) within 25 s"
            Start-Sleep -Seconds 2
            if (Get-LogonTask) {
                foreach ($f in (Get-TaskFieldResults (Get-TaskXmlText) $sid $user @($PfExe, $PfExe86))) { Chk $f.Ok "task: $($f.What)" }
            }
            $s = @(Get-PageEls | Where-Object { $_.Id -eq '212' })
            Ev "switch now: $(if ($s.Count) { $s[0].Toggle })"
        }
        Chk ([bool](Get-LogonTask) -eq $had) 'logon task presence as at the start'
        Get-LogSince $m | Where-Object { $_ -match 'autostart' } | ForEach-Object { Ev "log: $_" }
        Chk ((Select-LogSince $m 'autostart: .*(could not|failed|exit code)').Count -eq 0) 'no autostart error in the log'
        Ev 'the task XML the app wrote may differ from the original (dates, account form): the restore compares the normalised XML and re-creates it from the backup when needed'
    }
    # --- uninstall page: opened, left with Esc; opened, left with "Vazgec". "Kaldir" (412) is never pressed.
    [void](Go-Page 'settings')
    Chk ((Invoke-Id '220') -eq 0) '"Kaldir..." (id 220) pressed'
    Start-Sleep -Milliseconds 500
    $els = Get-PageEls; Save-Dump 'uninstall' $els
    Chk ((Find-PageName $els) -eq 'uninstall') 'the uninstall confirmation page is shown'
    Test-Expect 'uninstall' $els 'invoke'
    $f = Wait-FocusId '411'
    Chk ($f -and $f.Id -eq '411') "focus on 'Vazgec' (id 411) on entry (got $(if ($f) { $f.Id } else { 'none: window not in the foreground?' }))"
    if (-not ($f -and $f.Id -eq '411')) { throw 'the focus is not on Vazgec: no key is sent on the uninstall page' }
    [void](Send-Key 'ESC')
    Start-Sleep -Milliseconds 400
    Chk ((Find-PageName (Get-PageEls)) -eq 'settings') 'Esc returns to Ayarlar'
    $f = Wait-FocusId '220'
    Chk ($f -and $f.Id -eq '220') "focus back on 'Kaldir...' (got $(if ($f) { $f.Id }))"
    [void](Invoke-Id '220'); Start-Sleep -Milliseconds 500
    Chk ((Invoke-Id '411') -eq 0) "'Vazgec' (id 411) pressed"
    Start-Sleep -Milliseconds 400
    Chk ((Find-PageName (Get-PageEls)) -eq 'settings') "'Vazgec' returns to Ayarlar"
    if (-not $script:IsPreview) { Chk (Test-AppAlive) 'the app is still running (nothing was uninstalled)' }
    [void](Go-Page 'home')
}
function Step-Report {
    Ensure-App
    Chk (Go-Page 'settings') 'Ayarlar open'
    Chk ((Invoke-Id '219') -eq 0) '"Tani raporu" (id 219) pressed'
    $ok = Wait-Until { [E2EV30.W]::Find($script:ReportCls, [uint32]$script:AppPid) -ne [IntPtr]::Zero } 20 250
    Chk $ok "report window ($($script:ReportCls)) of our process within 20 s"
    if (-not $ok) { return }
    Start-Sleep -Milliseconds 500
    $els = @(Get-Els -Class $script:ReportCls | Where-Object { $_.Depth -eq 1 })
    Test-Expect 'report' $els 'report'
    $r = Uia @('text-id', '102') -Class $script:ReportCls
    $text = (($r.Out | Where-Object { $_ -notmatch '^(name|help): ' -and $_ -notmatch '^(value|text):$' }) -join "`n")
    [void](Write-OutFile 'report.txt' @($text) -Private)
    Chk ($text.Length -gt 200) "report text read through UIA ($($text.Length) characters, saved as report.txt $(if ($script:Private) { 'in the admin-only folder' } else { '(masked)' }))"
    $bad = @()
    $words = @($BlockedSite, $OpenSite, $SeedSite, $SlowSite, 'discord', 'roblox', 'wattpad', $env:USERNAME, $env:COMPUTERNAME, $env:USERDOMAIN, $script:NetName)
    foreach ($w in $words) { if ($w -and $w.Length -ge 3 -and $text -match [regex]::Escape($w)) { $bad += "names '$w'" } }
    if ($text -match '(?i)\b[a-z]:\\') { $bad += 'contains a drive path' }
    if ($text -match '(?i)\\users\\|\\programdata\\|%[a-z]+%') { $bad += 'contains a profile/data path' }
    # IPv4: four dotted numbers 0-255 that are not part of a longer dotted run and not a version number
    # (preceded by a version word or 'v', or equal to a file version of the test / installed exe)
    $vers = @($script:KnownVersions | Where-Object { $_ })
    foreach ($mm in [regex]::Matches($text, '(?<![\d.])((?:\d{1,3}\.){3}\d{1,3})(?![\d.]*\d)')) {
        $ip = $mm.Groups[1].Value
        if (@($ip.Split('.') | Where-Object { [int]$_ -gt 255 }).Count) { continue }
        $pre = $text.Substring([Math]::Max(0, $mm.Index - 16), [Math]::Min(16, $mm.Index))
        if ($pre -match (Tr '(?i)(s\u00fcr\u00fcm|version|ver\.?|v)\s*$') -or $vers -contains $ip) { continue }
        $bad += "contains an IPv4 address ($ip)"
        break
    }
    if ($text -match '(?i)\b[0-9a-f]{2}([:-])[0-9a-f]{2}(\1[0-9a-f]{2}){4}\b') { $bad += 'contains a MAC address' }
    if ($text -match '(?i)\b[0-9a-f]{1,4}(:[0-9a-f]{0,4}){3,7}\b' -and $text -match '(?i)[0-9a-f]+::?[0-9a-f]+:[0-9a-f]+') { $bad += 'may contain an IPv6 address' }
    Chk ($bad.Count -eq 0) ('report holds no site / user / computer / network name, path or address' + $(if ($bad.Count) { ': ' + ($bad -join '; ') } else { '' }))
    Ev "network name checked against the report: $(if ($script:NetName) { 'yes (from Ayrintilar)' } else { 'no (window-walk did not run or showed none)' })"
    Chk ((Uia @('invoke-id', '2') -Class $script:ReportCls).Rc -eq 0) 'report closed with "Kapat"'
    Chk (Wait-Until { $h = [E2EV30.W]::Find($script:ReportCls, [uint32]$script:AppPid); $h -eq [IntPtr]::Zero -or -not [E2EV30.W]::IsWindowVisible($h) } 5 200) 'report window hidden'
    [void](Go-Page 'home')
}
function Step-Exit {
    Ensure-App
    $m = $(if ($script:IsPreview) { $null } else { Get-LogMark })
    $via = 'tray'
    if ($script:IsPreview) { $via = 'window' }
    else {
        $items = Use-TrayMenu (Tr '\u00c7\u0131k\u0131\u015f')
        if (-not $items) { $via = 'window' }
    }
    if ($via -eq 'window') {
        [void](Go-Page 'settings')
        Chk ((Invoke-Id '221') -eq 0) '"Cikis" (id 221) pressed'
    }
    Ev "exit through the $via"
    Chk (Wait-Until { -not (Test-AppAlive) } 25 500) 'the app process ended within 25 s'
    if (-not $script:IsPreview) {
        Chk (Wait-Until { (Get-AppProcs).Count -eq 0 } 10 500) 'no TurkishDPI process of ours is left (engine included)'
        $l = [string[]]@(Get-LogSince $m)
        $i1 = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match 'exit: window hidden, stopping' })
        $i2 = [array]::FindIndex($l, [Predicate[string]]{ param($x) $x -match '\[app\] exit$' })
        Chk ($i1 -ge 0 -and $i2 -gt $i1) 'log "exit: window hidden, stopping" then "exit"'
    }
    $script:AppPid = 0
}

# ======================================================================
# mode: preview trial (no elevation, never the real app)
# ======================================================================
function Write-NoTouch {
    Out-Line ''
    Out-Line '!! DO NOT TOUCH KEYBOARD OR MOUSE UNTIL THE SUMMARY: the next steps send keys and clicks to the TurkishDPI window.'
    Out-Line '!! (A key goes out only while that window is in front and the expected control has the focus; if anything'
    Out-Line '!!  else comes to the front, the step FAILS instead of typing into it.)'
    Out-Line ''
}
function Find-ProbeExe {
    $c = Find-Probe $Probe $Repo
    if (-not $c) { $c2 = Join-Path $Repo 'build\e2e-kit\uia_probe.exe'; if (Test-Path -LiteralPath $c2) { $c = $c2 } }
    return $c
}
if ($script:IsPreview) {
    if (-not (Test-Path -LiteralPath $PreviewExe)) { Write-Host "ERROR: $PreviewExe not found"; exit 2 }
    $script:ProbeExe = Find-ProbeExe
    if (-not $script:ProbeExe) { Write-Host 'ERROR: uia_probe.exe not found (-Probe)'; exit 2 }
    if (-not $OutDir) { $OutDir = Join-Path $Repo "build\e2e-kit\preview-$stamp" }
    $script:Out = $OutDir
    New-Item -ItemType Directory -Force (Join-Path $OutDir 'uia') | Out-Null
    $script:OutFile = Join-Path $OutDir 'e2e-log.txt'
    Out-Line "== TurkishDPI 3.0 e2e kit: PREVIEW TRIAL $(Get-Date -Format s) (class $($script:Cls); real-app checks are skipped)"
    $old = $env:__COMPAT_LAYER
    $env:__COMPAT_LAYER = 'RunAsInvoker'
    try { $p = Start-Process -FilePath $PreviewExe -ArgumentList @('--ui-preview', $PreviewScenario) -PassThru } finally { $env:__COMPAT_LAYER = $old }
    $script:AppPid = $p.Id
    Out-Line "preview pid $($p.Id): $PreviewExe --ui-preview $PreviewScenario"
    [void](Wait-Until { (Get-Hwnd) -ne [IntPtr]::Zero } 15 200)
    Start-Sleep -Milliseconds 800
    $steps = @('window-walk', 'site-check', 'pause', 'settings', 'report', 'exit')
    Write-NoTouch
    try {
        foreach ($s in $steps) {
            $body = @{ 'window-walk' = { Step-WindowWalk }; 'site-check' = { Step-SiteCheck }; 'pause' = { Step-Pause }
                       'settings' = { Step-Settings }; 'report' = { Step-Report }; 'exit' = { Step-Exit } }[$s]
            Invoke-V30Step $s $body
        }
    } finally {
        if (Test-AppAlive) { Stop-Process -Id $script:AppPid -Force -ErrorAction SilentlyContinue }
        $fails = Write-Summary 'e2e_v30 preview trial' (Join-Path $OutDir 'summary.json') $null
        [void](Write-OutFile 'summary.txt' @($script:Results | ForEach-Object { '{0,-5} {1,-15} {2,6} s  {3}' -f $_.Status, $_.Name, $_.Seconds, $(if ($_.Status -eq 'SKIP') { $_.Error } else { @($_.Evidence | Where-Object { $_ -like 'FAIL:*' } | Select-Object -First 1) -join '' }) }))
        Restore-Console
        Out-Line "output: $OutDir"
    }
    if ($fails -gt 0) { exit 1 }
    exit 0
}

# ======================================================================
# real run / dry run
# ======================================================================
if ($RestoreFrom) {
    if (-not $Work) { $Work = Join-Path $env:ProgramData 'TurkishDPI-e2e' }
    exit (Invoke-RestoreFromFolder $RestoreFrom $Work ([bool]$DryRun))
}
if (-not $WinDivertDir) { $WinDivertDir = Join-Path $Repo 'third_party\WinDivert' }
if (-not $Work) { $Work = Join-Path $env:ProgramData 'TurkishDPI-e2e' }
if (-not $OutDir) { $OutDir = Join-Path $Repo "build\e2e\$stamp" }
$pkgs = @{ x64 = (Resolve-Pkg $X64 'x64'); x86 = (Resolve-Pkg $X86 'x86') }
$script:ProbeExe = Find-ProbeExe
$wantSteps = @($AllSteps | Where-Object { Test-Selected $_ $Only $Skip })
$needStop = @($wantSteps | Where-Object { $_ -notin @('preflight', 'h0') }).Count -gt 0
$problems = @()
if ($needStop -or $wantSteps -contains 'selftest-x64') { if (-not $pkgs.x64.Ok) { $problems += $pkgs.x64.Problems } }
if ($wantSteps -contains 'selftest-x86' -and -not $pkgs.x86.Ok) { $problems += $pkgs.x86.Problems }
if (-not $script:ProbeExe) { $problems += 'a prebuilt uia_probe.exe is needed (-Probe; build: see tests\uia_probe.c header)' }
if (-not (Test-Path -LiteralPath $DataDir)) { $problems += "$DataDir does not exist" }
# The test builds must carry a version LOWER than the installed copy: the app's sys_install_copy keeps a
# Program Files copy that is newer than the running exe, so a test build started by this kit never
# replaces the installed one (autostart_migrate runs on every UI start while the logon task exists).
$instVer = Get-FileVer $PfExe
$script:KnownVersions = @($instVer)
$verLines = @()
foreach ($a in 'x64', 'x86') {
    if (-not $pkgs[$a].Ok) { continue }
    $tv = Get-FileVer $pkgs[$a].Files['TurkishDPI.exe']
    $script:KnownVersions += $tv
    $lower = $false; try { $lower = ([version]$tv -lt [version]$instVer) } catch { }
    $verLines += "test build ${a}: version $tv, installed $instVer -> $(if ($lower) { 'lower: OK' } else { 'NOT lower' })"
    $used = ($a -eq 'x64' -and $needStop) -or ($wantSteps -contains "selftest-$a")
    if ($used -and -not $lower) {
        $problems += "the $a test build has version $tv, which is not lower than the installed $instVer$(if (-not $instVer) { ' (installed version unreadable)' }): the app could replace the installed copy with it. Build it with a lower label, e.g. make ARCH=$(if ($a -eq 'x64') { 'x86_64' } else { 'i686' }) OUT=build/v30-$a VERSION=2.0.99"
    }
}
# -ExpectSha <x64 exe>,<x86 exe>,<probe>: the elevated run uses exactly the files the owner looked at
function Get-ShaTriple {
    return @($(if ($pkgs.x64.Ok) { Get-FileSha $pkgs.x64.Files['TurkishDPI.exe'] } else { 'none' }),
             $(if ($pkgs.x86.Ok) { Get-FileSha $pkgs.x86.Files['TurkishDPI.exe'] } else { 'none' }),
             $(if ($script:ProbeExe) { Get-FileSha $script:ProbeExe } else { 'none' }))
}
$shaNow = Get-ShaTriple
$shaLine = '-ExpectSha ' + ($shaNow -join ',')
if (-not $DryRun) {
    if ($ExpectSha.Count -ne 3) { $problems += "-ExpectSha <x64 exe sha256>,<x86 exe sha256>,<probe sha256> is required for the real run (-DryRun prints the line to copy)" }
    else {
        $names = @('x64 TurkishDPI.exe', 'x86 TurkishDPI.exe', 'uia_probe.exe')
        for ($i = 0; $i -lt 3; $i++) { if ($ExpectSha[$i] -ne $shaNow[$i]) { $problems += "$($names[$i]) sha256 is $($shaNow[$i]), -ExpectSha says $($ExpectSha[$i])" } }
    }
}

# an earlier run that was not restored: a new snapshot would record the state it left as "original"
$runInfo = Get-RunFolders $Work
$runNote = ''
if (-not $runInfo.Ok) {
    $runNote = "earlier run folders in ${Work}: cannot check without elevation"
    if (-not $DryRun) { $problems += "cannot list the earlier run folders in $Work ($($runInfo.Why))" }
} else {
    $open = @($runInfo.Runs | Where-Object { -not $_.Restored })
    foreach ($r in $open) {
        # only a folder whose backups are complete is offered for -RestoreFrom
        $miss = @('the manifest could not be read')
        try { $miss = @(Get-MissingBackups (Read-Manifest $r.Dir)) } catch { $miss = @("the manifest could not be read: $($_.Exception.Message)") }
        if ($miss.Count -eq 0) { $problems += "an earlier run was NOT restored: $(Format-RunFolder $r). Run -RestoreFrom `"$($r.Dir)`" from an elevated console first (oldest first)" }
        else { $problems += "an earlier run folder is INCOMPLETE: $(Format-RunFolder $r) ($($miss[0])$(if ($miss.Count -gt 1) { ", +$($miss.Count - 1) more" })) - it cannot be restored from; if the installed copy is running and intact, delete it by hand from an elevated console" }
    }
    $runNote = "earlier run folders in ${Work}: $(@($runInfo.Runs).Count) with a manifest, $($open.Count) not restored"
}

function Write-Preflight([bool]$Elevated) {
    $o = New-Object Collections.ArrayList
    [void]$o.Add("elevated: $Elevated")
    foreach ($a in 'x64', 'x86') {
        $p = $pkgs[$a]
        if ($p.Ok) { foreach ($n in $p.Files.Keys) { [void]$o.Add(("build {0}: {1} sha256 {2} {3}" -f $a, $p.Files[$n], (Get-FileSha $p.Files[$n]), $(if ($n -eq 'TurkishDPI.exe') { 'version ' + (Get-FileVer $p.Files[$n]) } else { '' }))) } }
        else { [void]$o.Add("build ${a}: MISSING - $($p.Problems -join '; ')") }
    }
    if ($pkgs.x64.Ok -and $pkgs.x86.Ok) {
        $v64 = Get-FileVer $pkgs.x64.Files['TurkishDPI.exe']; $v86 = Get-FileVer $pkgs.x86.Files['TurkishDPI.exe']
        if ($v64 -ne $v86) { [void]$o.Add("NOTE: the x64 build is version $v64, the x86 build $v86 - are they the same commit?") }
    }
    [void]$o.Add("uia_probe: $(if ($script:ProbeExe) { "$($script:ProbeExe) sha256 $(Get-FileSha $script:ProbeExe)" } else { 'MISSING' })")
    foreach ($set in $PfSets) {
        if (Test-Path -LiteralPath $set.Dir) { foreach ($f in (Get-ChildItem -LiteralPath $set.Dir -File -ErrorAction SilentlyContinue)) { [void]$o.Add(("installed: {0} sha256 {1}" -f $f.FullName, (Get-FileSha $f.FullName))) } }
        else { [void]$o.Add("installed: $($set.Dir) does not exist") }
    }
    [void]$o.Add("installed version: $(Get-FileVer $PfExe)")
    $task = $null; try { $task = Get-LogonTask } catch { }
    if ($task) { [void]$o.Add("logon task: $(Get-TaskDesc) (state $($task.State))") }
    else {
        $q = & "$env:SystemRoot\System32\schtasks.exe" /Query /TN $TaskName 2>&1
        [void]$o.Add("logon task: $(if ($LASTEXITCODE -eq 0) { 'present (schtasks /Query; details need elevation)' } else { 'not visible (' + (($q | Select-Object -First 1) -join '') + ')' })")
    }
    foreach ($p in (Get-ProcInfo)) {
        [void]$o.Add(("process: pid {0} parent {1} started {2} path {3} cmd {4}" -f $p.Pid, $p.Parent, $p.Start, $(if ($p.Path) { $p.Path } else { '(hidden: elevated process, not elevated here)' }), $(if ($p.Cmd) { $p.Cmd } else { '(hidden)' })))
    }
    [void]$o.Add("data folder: $DataDir (log and ini readable: $(Test-Path -LiteralPath $LogFile -ErrorAction SilentlyContinue))")
    [void]$o.Add("WinDivert: $(Get-WinDivertInfo)")
    return $o
}

if ($DryRun) {
    Write-Host '== e2e_v30 DRY RUN: nothing is stopped, started or written outside the console'
    $adm = Test-Admin
    if (-not $adm) { Write-Host 'NOTE: not elevated - a real run refuses here (exit 2); process paths of elevated processes, the log and the ini are not readable now' }
    Write-Preflight $adm | ForEach-Object { Write-Host "   $_" }
    $verLines | ForEach-Object { Write-Host "   $_" }
    Write-Host "   $runNote"
    Write-Host "output folder (a real run creates it; masked, no site/network/user names): $OutDir"
    Write-Host "admin-only folder for the unmasked copies (log, ini, report text): $Work\out-<time>"
    Write-Host "protected run folder: $Work\run-<time> (backups: Program Files files, task XML, ini copies)"
    Write-Host 'the run seeds AutoUpdate=0 and CheckUpdates=0 into the ini (restored with the ini)'
    Write-Host 'for the real run, add this (checked against the files then; any change refuses the run):'
    Write-Host "   $shaLine"
    Write-Host "sites: blocked $BlockedSite, open $OpenSite, slow (cancel) $SlowSite, seeded into Sites= $SeedSite; window class $($script:Cls)"
    $plan = [ordered]@{
        'preflight'      = 'record builds, probe, installed hashes, task, processes; task round-trip (throwaway task, deleted)'
        'h0'             = 'copy TurkishDPI.log(+.old) to the admin-only out-<time> folder, extract start timings (masked) -> h0\'
        'stop-installed' = 'stop the installed app (app first, then its engine), wait for none left; second ini copy (own file); AutoUpdate=0, CheckUpdates=0' + $(if ($wantSteps -contains 'site-check') { "; $SeedSite goes into Sites= right before the first UI start (not before the selftests)" } else { '' })
        'selftest-x64'   = 'TurkishDPI.exe --selftest (x64 copy in the run folder); SELFTEST lines'
        'selftest-x86'   = 'TurkishDPI.exe --selftest (x86 copy)'
        'quiet-start'    = 'x64 copy with --tray: tray time, modules/memory/GDI before show, tray click, first show, UIA tree'
        'window-walk'    = 'Invoke walk (' + $script:InvokeWalk.Count + ' moves) and keyboard walk (' + $script:KeyWalk.Count + ' keys) with expectation tables'
        'site-check'     = "check $BlockedSite and $OpenSite, cancel ($SlowSite, button and Esc), tray item, remove $SeedSite from Sitelerim"
        'pause'          = 'pause/resume by window and tray menu, 1 saat duraklat (log/menu/tooltip only), engine process'
        'settings'       = 'payment switch (box: No, Yes) and back; autostart twice and back (task checked); uninstall page Esc / Vazgec (never Kaldir)'
        'report'         = 'Tani raporu window: text via UIA, privacy pattern check, close'
        'exit'           = 'exit via tray menu (window fallback); no process left'
    }
    Write-Host 'planned steps:'
    foreach ($s in $AllSteps) {
        $sel = ($s -eq 'preflight') -or ($wantSteps -contains $s) -or ($s -eq 'stop-installed' -and $needStop)
        Write-Host ("   {0,-15} {1,-13} {2}" -f $s, $(if ($sel) { 'will run' } else { 'not selected' }), $plan[$s])
    }
    Write-Host '   restore         always when anything was stopped: Program Files files, ini, logon task (hash-checked); SAME/DIFF compared; THEN schtasks /Run; "installed app protecting again" (decision line or engine within 90 s); summary.txt'
    if ($problems.Count -gt 0) { Write-Host 'PRECONDITION PROBLEMS:'; $problems | ForEach-Object { Write-Host "   $_" }; exit 2 }
    Write-Host 'preconditions: OK'
    exit 0
}

# ---------- real run ----------
Assert-Elevated $false
if ($problems.Count -gt 0) { $problems | ForEach-Object { Write-Host "ERROR: $_" }; exit 2 }
Assert-NoForeignProcs
# output folder: new, not a link; "private" inside it is admin-only (ini / log copies)
try {
    if (Test-Path -LiteralPath $OutDir) { throw "$OutDir already exists" }
    [void][IO.Directory]::CreateDirectory($OutDir)
    if ((Get-Item -LiteralPath $OutDir -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "$OutDir is a link" }
    New-Item -ItemType Directory -Force (Join-Path $OutDir 'uia') | Out-Null
} catch { Write-Host "ERROR: output folder: $($_.Exception.Message)"; exit 2 }
$script:Out = $OutDir
$script:OutFile = Join-Path $OutDir 'e2e-log.txt'
Set-Content -LiteralPath $script:OutFile -Value "== TurkishDPI 3.0 e2e kit $(Get-Date -Format s)" -Encoding UTF8
# protected run folder, copies, snapshot - verified before anything is stopped
$whyWork = Test-WorkLocation $Work
if ($whyWork) { Write-Host "ERROR: -Work: $whyWork"; exit 2 }
try {
    Get-ProtectedDir $Work
    $Work = Get-LongPath $Work
    # unmasked copies (log, ini, report text) live in an admin-only folder next to the run folders, never in the repo
    $Private = Join-Path $Work "out-$stamp"
    New-ProtectedDir $Private
    $script:Private = $Private
    $run = Join-Path $Work "run-$stamp"
    New-ProtectedDir $run
    $script:RunRoot = $run
    $script:ProbeExe = Copy-Probe $script:ProbeExe $run
    $cand = @{}
    foreach ($a in 'x64', 'x86') { if ($pkgs[$a].Ok) { $cand[$a] = Copy-Pkg $pkgs[$a] (Join-Path $run $a) } }
    # the copies that will run are the files -ExpectSha names
    $got = @($(if ($cand['x64']) { Get-FileSha $cand['x64'] } else { 'none' }), $(if ($cand['x86']) { Get-FileSha $cand['x86'] } else { 'none' }), (Get-FileSha $script:ProbeExe))
    for ($i = 0; $i -lt 3; $i++) { if ($got[$i] -ne $ExpectSha[$i]) { throw "the copy in the run folder does not match -ExpectSha (item $($i + 1))" } }
    $script:AppExe = $cand['x64']
    $before = Save-State $run
    if ($before.Errors.Count -eq 0 -and -not (Save-Manifest $before)) { $before.Errors += 'manifest.json could not be written and read back' }
} catch { Write-Host "ERROR: $($_.Exception.Message)"; exit 2 }
if ($before.Errors.Count -gt 0) {
    $before.Errors | ForEach-Object { Write-Host "ERROR: snapshot incomplete: $_" }
    Write-Host 'nothing was stopped or changed'
    Remove-RunFolder $run $Work
    exit 2
}
# the data folder's other files: listed before and after (reported, never deleted)
function Get-DataList { return @(Get-ChildItem -LiteralPath $DataDir -Recurse -Force -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -notmatch '^TurkishDPI\.log(\.old)?$' } | ForEach-Object { "{0} {1}" -f $_.FullName.Substring($DataDir.Length), (Get-FileSha $_.FullName) }) }
$dataBefore = Get-DataList
$logStart = Get-LogMark
foreach ($k in 'Sites', 'Targets') { foreach ($h in ((Get-IniStr $k) -split '[,;\s]+')) { Add-MaskWord $h.Trim() '<site>' } }
$script:WantSeed = ($wantSteps -contains 'site-check')
Show-State $before 'state before the test'

# the installation against the snapshot: Program Files hashes, logon task, ini, the data folder's other files
function Get-RestoreCompare {
    $cmp = New-Object Collections.ArrayList
    foreach ($k in $before.Pf.Keys) {
        $e = $before.Pf[$k]
        foreach ($n in $e.Files.Keys) {
            $now = Get-FileSha (Join-Path $e.Dir $n)
            [void]$cmp.Add(('{0,-5} {1} before {2} after {3}' -f $(if ($now -eq $e.Files[$n]) { 'SAME' } else { 'DIFF' }), (Join-Path $e.Dir $n), $e.Files[$n].Substring(0, 16), $(if ($now) { $now.Substring(0, 16) } else { '(missing)' })))
        }
        if (Test-Path -LiteralPath $e.Dir) {
            foreach ($f in (Get-ChildItem -LiteralPath $e.Dir -File -ErrorAction SilentlyContinue)) { if (-not $e.Files.Contains($f.Name)) { [void]$cmp.Add("NEW   $($f.FullName) (not there before; NOT deleted)") } }
        }
    }
    $taskNow = Get-CurrentTaskNorm
    [void]$cmp.Add(('{0,-5} logon task (normalised XML)' -f $(if ((-not $before.TaskPresent -and -not $taskNow) -or ($taskNow -eq $before.TaskNormSha)) { 'SAME' } else { 'DIFF' })))
    $iniNow = Get-FileSha $IniFile
    [void]$cmp.Add(('{0,-5} {1}' -f $(if ((-not $before.IniExisted -and -not $iniNow) -or $iniNow -eq $before.IniSha) { 'SAME' } else { 'DIFF' }), $IniFile))
    if (@($before.IniCopies).Count -gt 1 -and @($before.IniCopies | ForEach-Object { $_.Sha } | Select-Object -Unique).Count -gt 1) {
        [void]$cmp.Add("NOTE  the ini changed between the pre-stop and the after-stop copy: the after-stop copy was restored; both are in the run folder's backup\")
    }
    $dataAfter = Get-DataList
    foreach ($d in (Compare-Object -ReferenceObject @($dataBefore) -DifferenceObject @($dataAfter) -ErrorAction SilentlyContinue)) {
        [void]$cmp.Add(('NOTE  data folder {0} {1}' -f $(if ($d.SideIndicator -eq '=>') { 'now:' } else { 'before:' }), $d.InputObject))
    }
    [void]$cmp.Add("NOTE  TurkishDPI.log keeps the test run's lines (unmasked copy: $Private\test-run-log.txt)")
    return $cmp
}

$finished = $false
try {
    Invoke-Step 'preflight' {
        $lines = Write-Preflight $true
        $lines | ForEach-Object { Ev $_ }
        [void](Write-OutFile 'preflight.txt' $lines)
        Chk $pkgs.x64.Ok 'x64 build complete'
        if ($wantSteps -contains 'selftest-x86') { Chk $pkgs.x86.Ok 'x86 build complete' }
        Chk (Test-Path -LiteralPath $PfExe) 'installed copy present'
        Chk ($before.TaskPresent) 'logon task present'
        Chk (@($before.Procs).Count -ge 1) 'the installed app is running'
        if ($needStop) { Invoke-TaskRoundtrip $before }
    } $Only $Skip $false $true

    Invoke-Step 'h0' {
        $files = @($LogFile, ($LogFile + '.old') | Where-Object { Test-Path -LiteralPath $_ })
        Chk ($files.Count -gt 0) 'the installed app has a log'
        $lines = @()
        foreach ($f in ($files | Sort-Object { $_ -notlike '*.old' })) {   # .old first: it is older
            Copy-Item -LiteralPath $f -Destination (Join-Path $Private ('installed-' + (Split-Path -Leaf $f))) -Force
            $lines += Read-SharedLines $f
        }
        Ev "copied to the admin-only out-$stamp folder: $(($files | ForEach-Object { Split-Path -Leaf $_ }) -join ', ') ($($lines.Count) lines)"
        $r = Invoke-H0 $lines (Join-Path $OutDir 'h0') 'installed app log before the test'
        $r.Summary | ForEach-Object { Ev $_ }
        Chk (@($r.Sessions | Where-Object { $_.start }).Count -gt 0) 'at least one start found'
    } $Only $Skip $false

    if ($needStop) {
        Invoke-Step 'stop-installed' {
            $before.Touched = $true
            Get-ProcInfo | ForEach-Object { Ev ("before: pid {0} {1} {2}" -f $_.Pid, $_.Path, $_.Cmd) }
            $stopped = Stop-AllApp
            Chk $stopped 'the installed app and then its engine are stopped (app first)'
            $none = Wait-Until { (Get-AppProcs).Count -eq 0 } 15 500
            Chk $none 'no TurkishDPI process of ours is left'
            if (-not ($stopped -and $none)) { throw 'the installed app did not stop cleanly: the ini is neither copied again nor changed' }
            # second copy into its OWN file (the pre-stop copy is never overwritten); nothing in the ini changes
            # unless this copy is good - the restore then uses this copy (taken after a clean stop)
            $okIni = Save-Ini $before 'afterstop'
            Chk $okIni 'ini copied again after the app stopped (own file; the pre-stop copy is kept)'
            if (-not $okIni) { throw 'the after-stop copy of the ini failed: nothing in the ini is changed' }
            Ev ('ini copies: ' + (($before.IniCopies | ForEach-Object { "$($_.Tag) $($_.Sha.Substring(0, 16))" }) -join ', ') + "; the restore uses $(Split-Path -Leaf $before.IniBackup)")
            Chk (Save-Manifest $before) 'manifest written'
            $script:IniBackedUp = $true
            # no update check or automatic update while the test builds run (decision 5a); restored with the ini
            Set-IniValue 'AutoUpdate' '0'
            Set-IniValue 'CheckUpdates' '0'
            Chk ((Get-IniStr 'AutoUpdate') -eq '0' -and (Get-IniStr 'CheckUpdates') -eq '0') 'ini seeded with AutoUpdate=0 and CheckUpdates=0 for the run'
            # every host the ini names is masked in everything written outside the admin-only folder
            foreach ($k in 'Sites', 'Targets') { foreach ($h in ((Get-IniStr $k) -split '[,;\s]+')) { Add-MaskWord $h.Trim() '<site>' } }
            Ev ('WinDivert: ' + (Get-WinDivertInfo))
        } $Only $Skip $false $true
    }

    foreach ($a in 'x64', 'x86') {
        $stArch = $a
        Invoke-V30Step "selftest-$stArch" {
            if (-not $cand.ContainsKey($stArch)) { Skip-Step "no $stArch build" }
            $r = Invoke-Selftest $cand[$stArch] 240
            Chk ($r.Exit -eq 0) "exit code 0 (was $($r.Exit))"
            $sl = @($r.Lines | Where-Object { $_ -match 'SELFTEST|starting$|decision|driver error|engine did not' })
            $sl | ForEach-Object { Ev "log: $_" }
            [void](Write-OutFile "selftest-$stArch.txt" @($r.Lines | ForEach-Object { Hide-Sensitive $_ }))
            Chk (@($r.Lines | Where-Object { $_ -match 'SELFTEST PASS' }).Count -eq 1) 'log has "SELFTEST PASS"'
            $t = @($r.Lines | Where-Object { $_ -match 'SELFTEST state=.* targets=(\d+)/(\d+)' })
            if ($t.Count -and $t[0] -match 'targets=(\d+)/(\d+)') { Chk ($Matches[1] -eq $Matches[2] -and [int]$Matches[2] -gt 0) "all blocked targets open ($($Matches[1])/$($Matches[2]))" } else { Chk $false 'targets line present' }
            $p = @($r.Lines | Where-Object { $_ -match 'excluded_after=(\d+)' })
            if ($p.Count -and $p[0] -match 'excluded_after=(\d+)') { Chk ([int]$Matches[1] -gt 0) "payment sites left alone (excluded_after=$($Matches[1]))" } else { Chk $false 'payment line present' }
        }
    }

    if (@($wantSteps | Where-Object { $_ -eq 'quiet-start' -or $UiSteps -contains $_ }).Count) { Write-NoTouch }
    Invoke-V30Step 'quiet-start' {
        [void](Stop-AllApp)
        $m = Get-LogMark
        $sw = [Diagnostics.Stopwatch]::StartNew()
        $p = Start-Candidate $script:AppExe -Tray
        $tWnd = $null; $tTray = $null
        while ($sw.Elapsed.TotalSeconds -lt 30 -and -not $p.HasExited) {
            $h = Get-Hwnd
            if ($h -ne [IntPtr]::Zero) {
                if ($null -eq $tWnd) { $tWnd = $sw.ElapsedMilliseconds }
                if ([E2EV30.W]::TrayRect($h) -eq 0) { $tTray = $sw.ElapsedMilliseconds; break }
            }
            Start-Sleep -Milliseconds 25
        }
        Chk (-not $p.HasExited) 'the --tray start keeps running'
        Chk ($null -ne $tTray) "tray icon registered (window after $tWnd ms, icon after $tTray ms from Start-Process)"
        $h = Get-Hwnd
        $r1 = Get-ResUse $p.Id
        Ev ('right after the icon: ' + (Format-Res $r1) + "; window visible $([E2EV30.W]::IsWindowVisible($h)); child windows $([E2EV30.W]::Children($h))")
        $dec = Wait-Log $m 'decision: preset|driver error|standing by|start: offline' 90
        Chk $dec 'the controller decided within 90 s (decision / standby / offline line)'
        Start-Sleep -Seconds 2
        $r2 = Get-ResUse $p.Id
        $vis = [E2EV30.W]::IsWindowVisible($h); $kids = [E2EV30.W]::Children($h)
        Ev ('after the decision, never shown: ' + (Format-Res $r2) + "; window visible $vis; child windows $kids")
        Chk (-not $vis) 'the window stayed hidden'
        Chk ($kids -eq 0) 'no child window before the first show (content not built: H5)'
        Chk ($r2 -and $r2.Modules -gt 0) "the module list of the test app was read ($(if ($r2) { $r2.Modules } else { 0 }) modules)"
        Chk ($r2 -and $r2.Modules -gt 0 -and -not $r2.Gdiplus) 'gdiplus.dll not loaded before the first show (H5; an empty module list counts as not checked)'
        $h0 = Invoke-H0 ([string[]]@(Get-LogSince $m)) (Join-Path $OutDir 'quiet-start-h0') 'test build --tray start'
        foreach ($s in @($h0.Sessions | Where-Object { $_.start })) { Ev ('start phases (ms): ' + (($s.phases.Keys | ForEach-Object { "$_ $($s.phases[$_])" }) -join '; ') + "; active $($s.active_ms) ms ($($s.active_from))") }
        # first show through a real click on the tray icon
        $sw2 = [Diagnostics.Stopwatch]::StartNew()
        $tc = Uia @('trayclick', 'left')
        $tClick = $sw2.ElapsedMilliseconds
        $tc.Out | ForEach-Object { Ev "trayclick: $_" }
        $viaTray = ($tc.Rc -eq 0)
        if ($viaTray) {
            $shown = Wait-Until { (Test-Shown) -and ([E2EV30.W]::Children((Get-Hwnd)) -gt 0) } 10 20
            $tShow = $sw2.ElapsedMilliseconds
            Chk $shown "window shown with its content $tShow ms after the click began (includes the probe's start-up)"
        } else {
            # rc 13: more than one candidate or the click point is not inside the shell's rectangle of OUR icon:
            # nothing was clicked. The first show then comes from a second start (timing not comparable).
            Chk ($tc.Rc -eq 13) "the probe found exactly our icon or said why not (rc 13); rc $($tc.Rc) means no usable icon"
            Ev "WARN: our tray icon could not be verified (probe rc $($tc.Rc)): nothing was clicked, the tray timing is not measured; a second start shows the window"
            $p2 = Start-Process -FilePath $script:AppExe -PassThru; [void]$p2.WaitForExit(15000)
            $shown = Wait-Until { (Test-Shown) -and ([E2EV30.W]::Children((Get-Hwnd)) -gt 0) } 10 20
            $tShow = $sw2.ElapsedMilliseconds
            Chk $shown 'window shown with its content after a second start (fallback)'
        }
        $w207 = (Uia @('wait-id', '207', '10000')).Rc -eq 0
        $tUi = $sw2.ElapsedMilliseconds
        Chk $w207 "home's buttons visible to UI Automation after $tUi ms"
        $r3 = Get-ResUse $p.Id
        Ev ('after the first show: ' + (Format-Res $r3))
        $els = Get-Els; Save-Dump 'quiet-start-first-show' $els
        Ev "UIA tree saved: uia\quiet-start-first-show.tsv ($($els.Count) elements)"
        $f = Get-FocusEl
        $fdesc = $(if ($f) { "$($f.Type) id=$($f.Id)" } else { 'none' })
        if ($viaTray) { Chk ($f -and $f.Id -eq '207') "focus on 'Ayrintilar' when shown from the tray (decision 16.22; got $fdesc)" }
        else { Ev "WARN: focus after the tray show not checked (shown by a second start; focus $fdesc)" }
        $tip = Get-TrayTip
        if ($null -eq $tip) { Ev 'WARN: tooltip not checked: our tray icon could not be verified' }
        else { Ev "tooltip: $tip"; Chk ($tip -match (Tr 'TurkishDPI \u00b7 ')) 'tooltip has the 3.0 form "TurkishDPI - {durum}..."' }
        [void](Write-OutFile 'quiet-start.txt' @("window_ms=$tWnd", "tray_ms=$tTray", "res_after_icon=$(Format-Res $r1)", "res_before_show=$(Format-Res $r2)", "shown_by=$(if ($viaTray) { 'tray click' } else { 'second start (icon not verified)' })", "click_probe_ms=$tClick", "first_show_ms=$tShow", "ui_ready_ms=$tUi", "res_after_show=$(Format-Res $r3)"))
    }

    Invoke-V30Step 'window-walk' { Step-WindowWalk }
    Invoke-V30Step 'site-check' { Step-SiteCheck }
    Invoke-V30Step 'pause' { Step-Pause }
    Invoke-V30Step 'settings' { Step-Settings }
    Invoke-V30Step 'report' { Step-Report }
    Invoke-V30Step 'exit' { Step-Exit }
    $finished = $true
}
finally {
    # evidence of the test run (admin-only folder): ini as the test builds left it, the log lines since the start
    try {
        if ($before.Touched) {
            [void](Stop-AllApp)
            if (Test-Path -LiteralPath $IniFile) { Copy-Item -LiteralPath $IniFile -Destination (Join-Path $Private 'test-run-TurkishDPI.ini') -Force }
            [IO.File]::WriteAllLines((Join-Path $Private 'test-run-log.txt'), [string[]]@(Get-LogSince $logStart), (New-Object Text.UTF8Encoding($false)))
        }
    } catch { Out-Line "   could not copy the test run's ini/log: $($_.Exception.Message)" }
    # Restore-State calls these: the comparison runs after the files / task / ini are back and BEFORE
    # schtasks /Run (the installed app writes its ini and log again once it runs); the second waits for the
    # restarted installed app to protect again and records that as its own result.
    $before.PreRestart = {
        $script:Cmp = Get-RestoreCompare
        $script:RestartMark = Get-LogMark
        foreach ($c in $script:Cmp) { Out-Line "   $c" }
    }
    $before.PostRestart = {
        $sw = [Diagnostics.Stopwatch]::StartNew()
        $ok = Wait-Until { (@(Select-LogSince $script:RestartMark 'decision: ').Count -gt 0) -or (@(Get-AllTdpi | Where-Object { $_.ExecutablePath -ieq $script:PfExe -and $_.CommandLine -match '--engine' }).Count -gt 0) } 90 1000
        $eng = @(Get-AllTdpi | Where-Object { $_.ExecutablePath -ieq $script:PfExe -and $_.CommandLine -match '--engine' }).Count
        $dec = @(Select-LogSince $script:RestartMark 'decision: ' | Select-Object -Last 1)
        $r = New-Object PSObject -Property @{ Name = 'installed-protecting'; Status = $(if ($ok) { 'PASS' } else { 'FAIL' }); Evidence = (New-Object Collections.ArrayList); Failed = (-not $ok); Seconds = [Math]::Round($sw.Elapsed.TotalSeconds, 1); Error = '' }
        if ($ok) { [void]$r.Evidence.Add("ok: installed app protecting again after $($r.Seconds) s (engine processes $eng; decision line: $(if ($dec.Count) { 'yes' } else { 'not yet' }))") }
        else { [void]$r.Evidence.Add('FAIL: installed app protecting again: no decision line and no engine of the installed copy within 90 s') }
        foreach ($d in $dec) { [void]$r.Evidence.Add('log: ' + (Hide-Sensitive $d)) }
        Out-Line "   installed app protecting again: $($r.Status) ($($r.Seconds) s)"
        [void]$script:Results.Add($r)
    }
    $script:ExitCode = Complete-Run $before 'e2e_v30' (Join-Path $OutDir 'summary.json') $Work $finished $false @{ out = $OutDir }
    if ($null -eq $script:Cmp) { $script:Cmp = Get-RestoreCompare }   # nothing was restored: compare now
    $cmp = New-Object Collections.ArrayList
    foreach ($c in $script:Cmp) { [void]$cmp.Add($c) }
    $apps = @(Get-OurApps | ForEach-Object { "$($_.ProcessId) $($_.ExecutablePath) $($_.CommandLine)" })
    [void]$cmp.Add("app running after the restore: $(if ($apps.Count) { $apps -join '; ' } else { 'NONE' })")
    $sum = New-Object Collections.ArrayList
    [void]$sum.Add("TurkishDPI 3.0 e2e kit - $(Get-Date -Format s) - output $OutDir")
    [void]$sum.Add('')
    [void]$sum.Add('step             status   time  first failure / skip reason')
    foreach ($r in $script:Results) {
        $why = $(if ($r.Status -eq 'SKIP') { $r.Error } elseif ($r.Status -eq 'WARN') { @($r.Evidence | Where-Object { $_ -like 'WARN:*' } | Select-Object -First 1) -join '' } else { @($r.Evidence | Where-Object { $_ -like 'FAIL:*' } | Select-Object -First 1) -join '' })
        [void]$sum.Add(('{0,-20} {1,-6} {2,6} s  {3}' -f $r.Name, $r.Status, $r.Seconds, $why))
    }
    [void]$sum.Add('')
    [void]$sum.Add('installation after the restore (compared before the installed app was started again):')
    $cmp | ForEach-Object { [void]$sum.Add("   $_") }
    [void]$sum.Add('')
    [void]$sum.Add("exit code: $($script:ExitCode) (0 all good, 1 a step failed or the restore did not match, 2 aborted)")
    [void](Write-OutFile 'summary.txt' @($sum | ForEach-Object { Hide-Sensitive $_ }))
    Write-Host ''
    $sum | ForEach-Object { Write-Host (Hide-Sensitive $_) }
    if (@($cmp | Where-Object { $_ -like 'DIFF*' }).Count -gt 0 -and $script:ExitCode -eq 0) { $script:ExitCode = 1 }
}
exit $script:ExitCode
