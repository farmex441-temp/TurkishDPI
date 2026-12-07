<#
  Smoke test of the release zips exactly as shipped (run by the "smoke" job on
  windows-latest, never elevated-driver work):

    smoke.ps1 -Dist <folder with TurkishDPI-<tag>-x64.zip / -x86.zip> -Work <scratch> -Shots <out>

  Per architecture:
    - the text files in the zip have CRLF line endings (Notepad on Windows
      7/8.1), BENIOKU.txt starts with a UTF-8 BOM
    - TurkishDPI.exe --engine --help prints the usage and exits 0
    - TurkishDPI.exe --engine --check-args <preset> exits 0 for every preset
      of src/app/presets.h with every clean DNS server substituted for {DNS}
      (hybrid race on and off; payment protection off once per preset): the
      filter compiles in the shipped WinDivert.dll and diverts exactly the
      synthetic packets the engine reads (src/engine/filtercase.c). It loads
      the DLL but never opens the driver.
    - every --ui-preview scenario of tools/ui_shots.ps1 exits 0 and writes a
      non-empty BMP (2.2.0 added managed, captive, clock there), and so does
      the "Tanı raporu" window (--ui-preview active --report --shot)
    - H5: pages built lazily (--lazy, as a --tray start builds them on the
      first show) give the same picture and children as built at once; the
      tray menu works before the page exists; --realize-report shows a
      tray-only window without GDI+, controls or fonts; a 1 s slower
      build-up changes nothing; an unknown argument list ("--lazy
      --ui-preview active") exits 2 (10 s limit)
  Not run on purpose: --help (message box), --selftest and --engine with real
  arguments (they would open the WinDivert driver on the elevated runner).
#>
param(
    [Parameter(Mandatory)][string]$Dist,
    [Parameter(Mandatory)][string]$Work,
    [Parameter(Mandatory)][string]$Shots
)
$ErrorActionPreference = 'Stop'
$env:__COMPAT_LAYER = 'RunAsInvoker'   # the manifest asks for admin; preview needs none
# absolute paths once (child processes and relative -Shots would otherwise
# depend on the current directory)
$Dist  = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Dist)
$Work  = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Work)
$Shots = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Shots)
$failures = New-Object System.Collections.Generic.List[string]
function Fail([string]$msg) { Write-Host "::error::$msg"; $failures.Add($msg) }

# Runs a process with a time limit; a hang fails the job instead of blocking it.
# The arguments are ONE command-line string, so the quoting is ours and the
# same in Windows PowerShell 5.1 and PowerShell 7.
function Invoke-Timed([string]$Exe, [string]$ArgLine, [int]$Seconds, [string]$StdOutFile) {
    if (-not $ArgLine) { throw 'Invoke-Timed: empty argument line' }
    $sp = @{ FilePath = $Exe; ArgumentList = $ArgLine; PassThru = $true; NoNewWindow = $true }
    if ($StdOutFile) {
        $sp.RedirectStandardOutput = $StdOutFile
        $sp.RedirectStandardError = "$StdOutFile.err"
    }
    $p = Start-Process @sp
    $null = $p.Handle                  # keeps ExitCode readable after WaitForExit
    if (-not $p.WaitForExit($Seconds * 1000)) {
        try { $p.Kill() } catch { }
        return -9999                   # timeout
    }
    return $p.ExitCode
}

# The scenario list of tools/ui_shots.ps1 (its -Scenarios default), so a new
# scenario is smoke-tested without touching this script.
$shotsScript = Join-Path $PSScriptRoot '..\..\tools\ui_shots.ps1'
$ast = [System.Management.Automation.Language.Parser]::ParseFile((Resolve-Path $shotsScript), [ref]$null, [ref]$null)
$param = $ast.ParamBlock.Parameters | Where-Object { $_.Name.VariablePath.UserPath -eq 'Scenarios' }
$scenarios = @($param.DefaultValue.FindAll({ param($n) $n -is [System.Management.Automation.Language.StringConstantExpressionAst] }, $true) |
               ForEach-Object { $_.Value })
if ($scenarios.Count -lt 10) { throw "could not read the scenario list from tools/ui_shots.ps1 (got $($scenarios.Count))" }
Write-Host "scenarios ($($scenarios.Count)): $($scenarios -join ', ')"

# The engine argument lines the app builds from src/app/presets.h (its
# build_args: {DNS} = the clean resolver of DNS_SERVERS, the hybrid race with
# a block-page address, " --no-payment-exclude" when protection is off).
$presetsH = Get-Content -Raw (Join-Path $PSScriptRoot '..\..\src\app\presets.h')
$pBlock = [regex]::Match($presetsH, 'PRESETS\[\]\s*=\s*\{(.*?)\n\};', 'Singleline').Groups[1].Value
$presetArgs = @([regex]::Matches($pBlock, '"(--[^"]*)"') | ForEach-Object { $_.Groups[1].Value })
$dBlock = [regex]::Match($presetsH, 'DNS_SERVERS\[\]\s*=\s*\{(.*?)\n\};', 'Singleline').Groups[1].Value
$dnsServers = @([regex]::Matches($dBlock, '\{\s*"([0-9.]+)",\s*"([0-9a-fA-F:.]+)",\s*(\d+)\s*(?:,\s*L"[^"]*"\s*)?\}') |
                ForEach-Object { [pscustomobject]@{ V4 = $_.Groups[1].Value; V6 = $_.Groups[2].Value; Port = $_.Groups[3].Value } })
if ($presetArgs.Count -lt 10 -or $dnsServers.Count -lt 1) {
    throw "could not read the presets from src/app/presets.h (got $($presetArgs.Count) presets, $($dnsServers.Count) DNS servers)"
}
$engineLines = New-Object System.Collections.Generic.List[string]
# every DNS server for the first preset (the address/port clauses), the
# first server for the others (tests/presets_test.c covers the whole
# product without the DLL); about 1.5 s per line
foreach ($p in $presetArgs) {
    $servers = if ($p -eq $presetArgs[0]) { $dnsServers } else { @($dnsServers[0]) }
    foreach ($d in $servers) {
        foreach ($hybrid in '', ' --dns-hybrid --dns-block-ip 195.175.254.2') {
            $dns = "--resolver $($d.V4) --resolver-port $($d.Port) --resolver6 $($d.V6) --resolver6-port $($d.Port)$hybrid"
            $engineLines.Add($p.Replace('{DNS}', $dns))
        }
    }
    $engineLines.Add($p.Replace('{DNS}', "--resolver $($dnsServers[0].V4) --resolver-port $($dnsServers[0].Port) " +
                                         "--resolver6 $($dnsServers[0].V6) --resolver6-port $($dnsServers[0].Port)") + ' --no-payment-exclude')
}
$engineLines = @($engineLines | Select-Object -Unique)
Write-Host "engine argument lines: $($engineLines.Count) ($($presetArgs.Count) presets, $($dnsServers.Count) DNS servers)"

foreach ($w in 'x64', 'x86') {
    Write-Host "::group::$w"
    $zip = Get-ChildItem -Path $Dist -Filter "TurkishDPI-*-$w.zip" | Select-Object -First 1
    if (-not $zip) { Fail "${w}: zip not found in $Dist"; Write-Host '::endgroup::'; continue }
    $dir = Join-Path $Work $w
    Expand-Archive -Path $zip.FullName -DestinationPath $dir -Force
    $pkg = Get-ChildItem -Path $dir -Directory | Select-Object -First 1
    $exe = Join-Path $pkg.FullName 'TurkishDPI.exe'
    Write-Host "$($zip.Name) -> $($pkg.FullName)"
    Get-ChildItem $pkg.FullName | Format-Table Name, Length | Out-String | Write-Host

    foreach ($f in 'TurkishDPI.exe', 'WinDivert.dll', 'LICENSE', 'NOTICE', 'THIRD_PARTY_LICENSES.txt',
                   'WinDivert-LICENSE.txt', 'BENIOKU.txt') {
        if (-not (Test-Path (Join-Path $pkg.FullName $f))) { Fail "${w}: $f missing from the zip" }
    }
    if (-not (Test-Path $exe)) { Write-Host '::endgroup::'; continue }

    # text files: CRLF only (as many LFs as CRLFs), BENIOKU.txt with UTF-8 BOM
    foreach ($f in 'BENIOKU.txt', 'LICENSE', 'NOTICE', 'THIRD_PARTY_LICENSES.txt', 'WinDivert-LICENSE.txt') {
        $path = Join-Path $pkg.FullName $f
        if (-not (Test-Path $path)) { continue }
        $b = [IO.File]::ReadAllBytes($path)
        $lf = 0; $crlf = 0
        for ($i = 0; $i -lt $b.Length; $i++) {
            if ($b[$i] -eq 10) { $lf++; if ($i -gt 0 -and $b[$i - 1] -eq 13) { $crlf++ } }
        }
        if ($lf -ne $crlf) { Fail "${w}: $f has $($lf - $crlf) line(s) with a bare LF" }
        if ($f -eq 'BENIOKU.txt' -and -not ($b.Length -ge 3 -and $b[0] -eq 0xEF -and $b[1] -eq 0xBB -and $b[2] -eq 0xBF)) {
            Fail "${w}: BENIOKU.txt has no UTF-8 BOM"
        }
    }

    # engine usage
    $out = Join-Path $Work "$w-engine-help.txt"
    $code = Invoke-Timed $exe '--engine --help' 30 $out
    $text = if (Test-Path $out) { Get-Content -Raw $out } else { '' }
    Write-Host "--engine --help: exit $code, $($text.Length) chars of output"
    if ($code -ne 0) { Fail "${w}: --engine --help exit code $code (expected 0; -9999 = timeout)" }
    elseif ($text -notmatch 'TurkishDPI engine') { Fail "${w}: --engine --help printed no usage text" }

    # every preset line: the filter compiles in the shipped DLL and diverts
    # exactly what the engine reads (exit 0); 2 = bad options, 3 = filter
    # syntax, 4 = DLL not usable, 5 = a packet class diverted wrongly
    $ok = 0
    $i = 0
    foreach ($line in $engineLines) {
        $i++
        $out = Join-Path $Work "$w-check-$i.txt"
        $code = Invoke-Timed $exe "--engine --check-args $line" 30 $out
        $text = if (Test-Path $out) { Get-Content -Raw $out } else { '' }
        if ($code -ne 0 -or $text -notmatch 'Filter check: ok') {
            Fail "${w}: --engine --check-args $line -> exit $code (-9999 = timeout)"
            Write-Host $text
        } else { $ok++ }
        if ($i -eq 1) { Write-Host ($text -split "`n" | Where-Object { $_ -match '^(Diverted|Filter check):' }) }
    }
    Write-Host "--engine --check-args: $ok of $($engineLines.Count) preset lines ok"

    # every UI preview scenario on home (+ the pushed pages for some of them)
    $shotDir = Join-Path $Shots $w
    New-Item -ItemType Directory -Force $shotDir | Out-Null
    $jobs = New-Object System.Collections.Generic.List[object]
    foreach ($s in $scenarios) { $jobs.Add([pscustomobject]@{ Scenario = $s; Page = 'home'; Report = $false }) }
    $jobs.Add([pscustomobject]@{ Scenario = 'active'; Page = 'status'; Report = $false })            # 2.x name of home
    $jobs.Add([pscustomobject]@{ Scenario = 'active'; Page = 'details'; Report = $false })
    $jobs.Add([pscustomobject]@{ Scenario = 'notices-several'; Page = 'details'; Report = $false }) # the notice list
    $jobs.Add([pscustomobject]@{ Scenario = 'notices-all'; Page = 'details'; Report = $false })     # six rows, the page scrolls
    $jobs.Add([pscustomobject]@{ Scenario = 'details-notices-many'; Page = 'details'; Report = $false; Extra = ' --scroll end' })   # scrolled to the end
    $jobs.Add([pscustomobject]@{ Scenario = 'details-long-net'; Page = 'details'; Report = $false })  # two-line names
    $jobs.Add([pscustomobject]@{ Scenario = 'notices-several'; Page = 'settings'; Report = $false })
    $jobs.Add([pscustomobject]@{ Scenario = 'active'; Page = 'site'; Report = $false })
    $jobs.Add([pscustomobject]@{ Scenario = 'active-long'; Page = 'site'; Report = $false })       # a long result
    $jobs.Add([pscustomobject]@{ Scenario = 'site-step1'; Page = 'site'; Report = $false })        # U3e: searching card, bar, "Iptal"
    $jobs.Add([pscustomobject]@{ Scenario = 'site-blocked'; Page = 'site'; Report = $false })      # U3e: blocked card + next hint
    $jobs.Add([pscustomobject]@{ Scenario = 'site-invalid'; Page = 'site'; Report = $false })      # U3e: the field's error line
    $jobs.Add([pscustomobject]@{ Scenario = 'active'; Page = 'settings'; Report = $false })
    $jobs.Add([pscustomobject]@{ Scenario = 'updated'; Page = 'settings'; Report = $false })          # four switches + the update line
    $jobs.Add([pscustomobject]@{ Scenario = 'autoupdate-off'; Page = 'settings'; Report = $false })
    $jobs.Add([pscustomobject]@{ Scenario = 'managed'; Page = 'settings'; Report = $false })          # "Tanı raporu" row
    $jobs.Add([pscustomobject]@{ Scenario = 'active'; Page = 'settings'; Report = $true })            # the report window alone
    foreach ($j in $jobs) {
        $s = $j.Scenario; $page = $j.Page
        if (-not $s -or -not $page) { Fail "${w}: internal error, empty scenario/page in the job list"; continue }
        $name = if ($j.Report) { "$s-report" } elseif ($page -eq 'home') { $s } else { "$s-$page" }
        $rep = if ($j.Report) { ' --report' } else { '' }
        if ($j.PSObject.Properties['Extra']) { $rep += $j.Extra; $name += '-scrolled' }
        $bmp = Join-Path $shotDir "$name.bmp"
        $code = Invoke-Timed $exe "--ui-preview $s --page $page$rep --shot `"$bmp`"" 60 $null
        if ($code -ne 0) { Fail "${w}: --ui-preview $s --page $page$rep exit code $code (-9999 = timeout)"; continue }
        if (-not (Test-Path $bmp) -or (Get-Item $bmp).Length -lt 1000) { Fail "${w}: --ui-preview $s --page $page$rep wrote no/empty BMP"; continue }
        $hdr = [IO.File]::ReadAllBytes($bmp)[0..1]
        if ($hdr[0] -ne 0x42 -or $hdr[1] -ne 0x4D) { Fail "${w}: $name.bmp is not a BMP" }
        else { Write-Host "ok  $w $name ($((Get-Item $bmp).Length) bytes)" }
    }

    # Without visual styles (Windows 7 Classic / High Contrast) the switches
    # must look exactly as with them: the app paints them itself. The page
    # pairs below hold no edit control (its cue text is the system's own drawing).
    foreach ($u in @(@('active', 'settings', ''), @('active', 'home', ''), @('autostart-unknown', 'settings', ''),
                     @('active', 'settings', 'black'), @('banner-update', 'home', 'white'),
                     @('notices-several', 'home', ''), @('active', 'details', ''),
                     @('details-many', 'details', ''))) {
        $s = $u[0]; $page = $u[1]; $hc = $u[2]
        $name = "$s-$page-$(if ($hc) { $hc } else { 'dark' })"
        $t = Join-Path $shotDir "$name-themed.bmp"
        $un = Join-Path $shotDir "$name-unthemed.bmp"
        $hcArg = if ($hc) { " --hc $hc" } else { '' }
        $c1 = Invoke-Timed $exe "--ui-preview $s --page $page$hcArg --shot `"$t`"" 60 $null
        $c2 = Invoke-Timed $exe "--ui-preview $s --page $page$hcArg --sim-unthemed --shot `"$un`"" 60 $null
        if ($c1 -ne 0 -or $c2 -ne 0) { Fail "${w}: unthemed check $name exit codes $c1 / $c2"; continue }
        if ((Get-FileHash $t).Hash -ne (Get-FileHash $un).Hash) { Fail "${w}: $name differs without visual styles" }
        else { Write-Host "ok  $w ${name}: same picture with and without visual styles" }
    }

    # Ayrintilar' scrolling content (V3-SPEC section 7): after a wheel step, a
    # page key or a new activation the focus is never on a content control that
    # is not fully in view, and a key never runs a control that is not fully in
    # view. Focus without the mouse (FOCUS: UI Automation's SetFocus) and
    # Invoke (CLICK: BM_CLICK) on a hidden control scroll it into view first;
    # a mouse click on a partly visible one (MOUSE, with a view refresh while
    # pressed) keeps the focus and runs; a wheel scroll while pressed
    # (MOUSEWHEEL) hands the focus on only after the button-up; Invoke while
    # the page is not shown is refused. The preview wheel is 3 lines per notch
    # whatever the machine says; --wheel-lines page covers one page per notch.
    # Per case: scenario, keys, extra arguments, lines that must appear, lines
    # that must not.
    foreach ($k in @(@('details-notices-many', 'TAB,TAB,STAB,WHEELDN,WHEELHR,WHEELHR,ENTER', '', @(), @()),
                     @('details-notices-many', 'TAB,PGDN,PGDN,PGUP,PGUP,END,HOME', '', @(), @()),
                     @('details-notices-many', 'TAB,DEACT,WHEELDN,WHEELDN,WHEELDN,ACT,ENTER', '',
                       @('^ACT .*focus id=228 .*scroll=180/.* in-view'), @()),
                     @('details-notices-many', 'CLICK223', ' --scroll end',
                       @('^CLICK223 .* scroll=0/', 'click: ran id=223'), @('click: BLOCKED')),
                     @('details-notices-many', 'FOCUS223,ENTER', ' --scroll end',
                       @('^FOCUS223 .*focus id=223 .* in-view', 'click: ran id=223'), @('click: BLOCKED')),
                     @('details-notices-many', 'MOUSE224', ' --scroll 60',
                       @('^MOUSE224 .*focus id=224 .* scroll=60/.* PARTLY', 'click: ran id=224'), @()),
                     @('details-notices-many', 'P0,CLICK223', ' --scroll end',
                       @('click: BLOCKED id=223'), @('click: ran')),
                     @('details-notices-many', 'MOUSEWHEEL223', '',
                       @('pressed, after the wheel: focus id=223 scroll=180', '^MOUSEWHEEL223 .*focus id=228 .*scroll=180/.* in-view'), @('click: ran')),
                     @('details-notices-many', 'TAB,WHEELDN,WHEELDN', ' --wheel-lines page',
                       @('^WHEELDN .*focus id=210 .*scroll=337/.* in-view', '^WHEELDN .*scroll=376/'), @()))) {
        $out = Join-Path $shotDir ("keys-" + ($k[1] -replace '[^A-Z0-9]', '') + ".txt")
        $code = Invoke-Timed $exe "--ui-preview $($k[0]) --page details$($k[2]) --sim-keys $($k[1]) `"$out`"" 60 $null
        if ($code -ne 0 -or -not (Test-Path $out)) { Fail "${w}: --sim-keys $($k[1]) exit code $code"; continue }
        $lines = @(Get-Content $out)
        $prev = ''
        $bad = 0
        foreach ($l in $lines) {
            if ($l -match '^(WHEEL|PGUP|PGDN|HOME|END|ACT|DEACT|CLICK|FOCUS)\S*\s' -and $l -match 'PARTLY|OUT-OF-VIEW') { $bad++ }
            if ($l -match 'click: ran' -and $prev -notmatch '^MOUSE' -and $prev -match 'PARTLY|OUT-OF-VIEW') { $bad++ }
            $prev = $l
        }
        foreach ($m in $k[3]) { if (-not ($lines -match $m)) { $bad++; Write-Host "missing: $m" } }
        foreach ($m in $k[4]) { if ($lines -match $m) { $bad++; Write-Host "unexpected: $m" } }
        if ($bad) { Fail "${w}: --sim-keys $($k[1]): focus or action not as V3-SPEC section 7 says"; $lines | Write-Host }
        else { Write-Host "ok  $w sim-keys $($k[1])" }
    }

    # Ayarlar, Sitelerim, the Kaldir confirmation (U3d, V3-SPEC 4-4.2, 7): a
    # control of another page (hidden) runs nothing; a second quick Enter on
    # Sitelerim removes no second site; "Kaldir" is armed only after its page
    # has been shown for one double-click time; a held Backspace goes back one
    # page; a busy version button keeps the focus and runs nothing. Per case:
    # scenario, keys, lines that must appear, lines that must not.
    foreach ($k in @(@('mysites-5', 'P2,CLICK412', @('click: BLOCKED id=412'), @('click: ran')),
                     @('mysites-5', 'P0,CLICK412', @('click: BLOCKED id=412'), @('click: ran')),
                     @('mysites-5', 'P4,TAB,ENTER,ENTER,ENTER,WAIT1500',
                       @('^WAIT1500 .* rows=4 ', 'ignored=2'), @()),
                     @('mysites-5', 'P2,CLICK220,CLICK412,WAIT800,CLICK412',
                       @('click: BLOCKED id=412 \(not armed yet\)', 'click: ran id=412',
                         '^CLICK412 .*un_ok_look=disabled', '^WAIT800 .*un_ok_look=armed'), @()),
                     @('mysites-5', 'P4,BKSP,RBKSP', @('^RBKSP +page=2 '), @('^RBKSP +page=0 ')),
                     @('settings-upd-current', 'P2,FOCUS401,ENTER,ENTER',
                       @('^ENTER .*focus id=401 .*, bekleyin.* ver_stale=1'), @('^ENTER +page=0 ')),
                     # U3f (V3-SPEC 16.26): a page opened from the keyboard shows the
                     # focus ring on its first control, one opened by a mouse click
                     # does not ("always": the user keeps the cues on); a page opened
                     # while the window is not active gets its focus on activation
                     @('mysites-5', 'P2,TAB,TAB,TAB,TAB,TAB,TAB,TAB,TAB,ENTER',
                       @('^ENTER +page=5 focus id=411 .*cues=(on|always)'), @()),
                     @('mysites-5', 'P2,MOUSE220,MOUSE200,ENTER',
                       @('^MOUSE220 +page=5 focus id=411 .*cues=(off|always)', '^MOUSE200 +page=2 focus id=220 .*cues=(off|always)',
                         '^ENTER +page=5 focus id=411 .*cues=(on|always)'), @()),
                     @('mysites-5', 'P2,MOUSE220,ESC', @('^ESC +page=2 focus id=220 .*cues=(on|always)'), @()),
                     @('mysites-5', 'P0,MOUSE208,ENTER,ENTER',
                       @('^MOUSE208 +page=2 focus id=200 .*cues=(off|always)', '^ENTER +page=0 focus id=208 .*cues=(on|always)',
                         '^ENTER +page=2 focus id=200 .*cues=(on|always)'), @()),
                     @('mysites-5', 'P2,DEACT,CLICK220,ACT', @('^DEACT +page=2 focus id=0 ', '^ACT +page=5 focus id=411 '), @()),
                     # Bug hunt of 2026-12-07 (B1, B4, B5): every arrival on the uninstall
                     # confirmation starts on Vazgec (411), never on Kaldir (412); a Sitelerim
                     # trash button never gets the focus back; the second and third press of a
                     # multiple click that changed the page are ignored; held Esc / Alt+Left
                     # go back one page.
                     @('mysites-5', 'P5,TAB,CTRLK,ESC,WAIT,ENTER', @('^ESC +page=5 focus id=411 ', 'click: ran id=411'), @('click: ran id=412')),
                     @('mysites-5', 'P5,TAB,CTRLK,BACK,WAIT,ENTER', @('^BACK +page=5 focus id=411 ', 'click: ran id=411'), @('click: ran id=412')),
                     @('mysites-5', 'P5,WAIT,ENTER', @('^P5 +page=5 focus id=411 ', 'click: ran id=411'), @('click: ran id=412')),
                     @('mysites-5', 'P4,TAB,CTRLK,ESC,ENTER,WAIT1500', @('^ESC +page=4 focus id=200 ', '^WAIT1500 +page=2 '), @('\(removing\)')),
                     @('mysites-5', 'P4,TAB,TAB,CTRLK,ESC', @('^ESC +page=4 focus id=200 '), @('^ESC .*focus id=40[2-9] ')),
                     @('notices-several', 'P0,DBL205', @('^DBL205 .*ignored after the page change', '^DBL205 +page=1 '), @('^DBL205 +page=3 ')),
                     @('notices-several', 'P0,TRIPLE205', @('^TRIPLE205 .*ignored=2', '^TRIPLE205 +page=1 '), @('^TRIPLE205 +page=3 ')),
                     @('mysites-5', 'P4,DBL200', @('^DBL200 +page=2 '), @('^DBL200 +page=0 ')),
                     @('mysites-5', 'P4,TRIPLE200', @('^TRIPLE200 +page=2 '), @('^TRIPLE200 +page=0 ')),
                     @('mysites-5', 'P0,CLICK207,CLICK229,BACK,RBACK', @('^RBACK +page=1 '), @('^RBACK +page=0 ')),
                     @('mysites-5', 'P0,CLICK207,CLICK229,ESC,RESC', @('^RESC +page=1 '), @('^RESC +page=0 ')),
                     @('active', 'P1,CTRLCOMMA,CTRLK,ESC,RESC,ESC', @('^RESC +page=2 ', '^ESC +page=1 '), @('^RESC +page=[01] ')),
                     @('active', 'P1,CTRLCOMMA,CTRLK,RBACK,BACK,RBACK', @('^RBACK +page=3 ', '^BACK +page=2 ', '^RBACK +page=2 '), @('^RBACK +page=[01] ')))) {
        $out = Join-Path $shotDir ("keys-u3d-" + ($k[1] -replace '[^A-Z0-9]', '') + ".txt")
        $code = Invoke-Timed $exe "--ui-preview $($k[0]) --sim-keys $($k[1]) `"$out`"" 60 $null
        if ($code -ne 0 -or -not (Test-Path $out)) { Fail "${w}: --sim-keys $($k[1]) exit code $code"; continue }
        $lines = @(Get-Content $out -Encoding UTF8)
        $bad = 0
        foreach ($m in $k[2]) { if (-not ($lines -match $m)) { $bad++; Write-Host "missing: $m" } }
        foreach ($m in $k[3]) { if ($lines -match $m) { $bad++; Write-Host "unexpected: $m" } }
        if ($bad) { Fail "${w}: --sim-keys $($k[1]): not as V3-SPEC sections 4 and 7 say"; $lines | Write-Host }
        else { Write-Host "ok  $w sim-keys $($k[1])" }
    }

    # Site kontrolu (U3e, V3-SPEC 5 and 7): Esc cancels a running check, a
    # second Esc goes back; a blocked / certificate result selects an untouched
    # field and leaves a field being typed in alone; a refused name keeps the
    # focus in the field with its error line; Backspace in the field never
    # leaves the page; a busy "Kontrol et" keeps the focus and Enter on it
    # stays on the page; "Iptal" hands its focus to the field; Sitelerim's
    # "Site ekle..." opens the page with the field focused and back returns.
    # Per case: scenario, page argument, keys, lines that must appear, lines
    # that must not.
    foreach ($k in @(@('site-empty', ' --page site', 'T=discord.com,ENTER,ESC,RESC',
                       @('^ESC +page=3 .*busy=0', '^RESC +page=3 '), @('^RESC +page=0 ')),
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,ESC,ESC',
                       @('^ENTER .*busy=1 .*checkbtn=inert', '^ESC +page=3 .*card=none busy=0', '^ESC +page=0 '), @()),
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,TAB,ENDB',
                       @('^ENDB .*focus id=100 .*sel=0-11 '), @()),
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,T=rob,ENDC',
                       @("^ENDC .*field='rob' sel=0-0 "), @()),
                     @('site-empty', ' --page site', 'T=discord,ENTER',
                       @("^ENTER .*focus id=100 .*card=none .*err='Bu bir site adresi"), @()),
                     @('site-empty', ' --page site', 'T=ab,BKSP,RBKSP', @('^RBKSP +page=3 focus id=100 '), @('^R?BKSP +page=0 ')),
                     @('site-empty', ' --page site', 'T=discord.com,TAB,ENTER,ENTER',
                       @('^ENTER +page=3 focus id=222 .*checkbtn=inert'), @('^ENTER +page=0 ')),
                     @('site-step1', ' --page site', 'CLICK231', @('^CLICK231 +page=3 focus id=100 .*card=none'), @()),
                     @('mysites-5', '', 'P4,CLICK410,ESC',
                       @('^CLICK410 +page=3 focus id=100 ', '^ESC +page=4 '), @()),
                     # U3f: a blocked result while the window is not active selects the
                     # field on the next activation; a busy "Kontrol et" is named so
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,TAB,DEACT,ENDB,ACT',
                       @('^ENDB .*focus id=0 ', '^ACT .*focus id=100 .*sel=0-11 '), @()),
                     @('site-empty', ' --page site', 'T=discord.com,TAB,ENTER',
                       @("^ENTER +page=3 focus id=222 .*'Kontrol et, bekleyin'"), @()),
                     # U3f: while the window itself holds the mouse (caption drag,
                     # a menu) a focus move waits and runs at the end; the user's own
                     # focus move meanwhile drops it; Ayrintilar' hand-on likewise
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,FOCUS231,DRAG,ENDB,DROP,FOCUS200,WAIT',
                       @('^FOCUS231 .*focus id=231 ', '^DROP .*focus id=100 .*sel=0-11 ', '^WAIT .*focus id=200 '),
                       @('^ENDB .*focus id=100 ')),
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,FOCUS231,MENU,ENDB,UNMENU',
                       @('^FOCUS231 .*focus id=231 ', '^UNMENU .*focus id=100 .*sel=0-11 '), @('^ENDB .*focus id=100 ')),
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,FOCUS231,DRAG,ENDB,FOCUS200,DROP',
                       @('^FOCUS231 .*focus id=231 ', '^FOCUS200 .*focus id=200 ', '^DROP .*focus id=200 '),
                       @('^DROP .*focus id=100 ')),
                     @('details-notices-many', ' --page details', 'TAB,DRAG,WHEELDN,WHEELDN,WHEELDN,DROP',
                       @('^DROP .*focus id=228 .*scroll=180/.* in-view'), @()))) {
        $out = Join-Path $shotDir ("keys-u3e-" + ($k[2] -replace '[^A-Z0-9]', '') + ".txt")
        $code = Invoke-Timed $exe "--ui-preview $($k[0])$($k[1]) --sim-keys $($k[2]) `"$out`"" 60 $null
        if ($code -ne 0 -or -not (Test-Path $out)) { Fail "${w}: --sim-keys $($k[2]) exit code $code"; continue }
        $lines = @(Get-Content $out -Encoding UTF8)
        $bad = 0
        foreach ($m in $k[3]) { if (-not ($lines -match $m)) { $bad++; Write-Host "missing: $m" } }
        foreach ($m in $k[4]) { if ($lines -match $m) { $bad++; Write-Host "unexpected: $m" } }
        if ($bad) { Fail "${w}: --sim-keys $($k[2]): not as V3-SPEC sections 5 and 7 say"; $lines | Write-Host }
        else { Write-Host "ok  $w sim-keys $($k[2])" }
    }
    # U3g (V3-SPEC 16.27): a window hidden to the tray or minimized that is still
    # the active one (its tray menu dismissed with Esc) holds no control focus
    # and runs nothing - keys, shortcuts, Invoke (CLICK); shown again it starts
    # on the safe control. The uninstall confirmation does not survive a hide
    # (back on Ayarlar), and every show / restore arms "Kaldir" anew (its name
    # says ", bekleyin" until then). Per case: scenario, keys, lines that must
    # appear, lines that must not.
    foreach ($k in @(@('active', 'P0,HIDE,TAB,SPACE,STAB,ENTER,BACK,CTRLK,CTRLCOMMA,BKSP,ESC,SHOW',
                       @('^HIDE +page=0 focus id=0 .*win=hidden', '^SHOW +page=0 focus id=207 '),
                       @('click: ran', 'activated:', '^(TAB|SPACE|STAB|ENTER|BACK|CTRLK|CTRLCOMMA|BKSP|ESC) +page=[1-5] ',
                         'focus id=[1-9].*win=hidden')),
                     @('active', 'P0,HIDEF,TAB,SPACE,TAB,ENTER,CTRLK,CLICK206,SHOW',
                       @('click: BLOCKED id=206 \(window not shown\)', '^SHOW +page=0 focus id=207 '),
                       @('click: ran', 'activated:', '^CTRLK +page=3 ')),
                     @('uninstall-armed', 'P5,HIDE,TAB,ENTER,SPACE,SHOW',
                       @('^HIDE +page=2 focus id=0 ', '^SHOW +page=2 focus id=200 '), @('click: ran', '^SHOW +page=5 ')),
                     @('uninstall-armed', 'P5,HIDEF,TAB,TAB,ENTER,SPACE,CLICK412,SHOW',
                       @('^HIDEF +page=2 ', '^SHOW +page=2 focus id=200 '), @('click: ran')),
                     @('active', 'P0,MIN,TAB,SPACE,CTRLK,BACK,RESTORE',
                       @('^MIN +page=0 focus id=0 .*win=min', '^RESTORE +page=0 focus id=207 '),
                       @('click: ran', 'activated:', '^(TAB|SPACE|CTRLK|BACK) +page=[1-5] ')),
                     @('mysites-5', 'P2,CLICK220,WAIT800,MIN,CLICK412,RESTORE,CLICK412,WAIT800,CLICK412',
                       @('click: BLOCKED id=412 \(window not shown\)', '^RESTORE +page=5 focus id=411 .*un_ok_look=disabled',
                         "^CLICK412 .*focus id=412 .*'Kald.r, bekleyin'", 'click: BLOCKED id=412 \(not armed yet\)',
                         "^WAIT800 .*focus id=412 .*'Kald.r' .*un_ok_look=armed", 'click: ran id=412'), @()),
                     @('mysites-5', 'P2,CLICK220,WAIT800,SHOW,CLICK412',
                       @('^SHOW +page=5 focus id=411 .*un_ok_look=disabled', 'click: BLOCKED id=412 \(not armed yet\)'),
                       @('click: ran id=412')),
                     # a long press (MOUSEX: a status update while the button is held)
                     # runs only what the control meant at the press: home's slot
                     # re-mapped from "Devam et" runs nothing; a trash button whose row
                     # now shows another site removes nothing (controls: unchanged state)
                     @('paused', 'P0,MOUSEX201=active', @('press: STALE id=201', '^MOUSEX +page=0 '), @('^MOUSEX +page=3 ')),
                     @('active', 'P0,MOUSEX201=active', @('^MOUSEX +page=3 '), @('press: STALE')),
                     @('mysites-5', 'P4,MOUSEX402=mysites-4,WAIT300',
                       @('press: STALE id=402', '^WAIT300 .* rows=4 '), @('\(removing\)')),
                     @('mysites-5', 'P4,MOUSEX403=mysites-5', @('\(removing\)'), @('press: STALE')),
                     # the page stack: "Site ekle..." on Sitelerim always comes back to
                     # Sitelerim (an older Site kontrolu below leaves the stack); a
                     # shortcut (Ctrl+K) to a page below still goes back down to it
                     @('mysites-5', 'P0,CLICK207,CLICK229,CTRLCOMMA,CLICK400,CLICK410,BACK,BACK,BACK,BACK',
                       @('^CLICK410 +page=3 focus id=100 ', '^BACK +page=4 focus id=410 ', '^BACK +page=2 focus id=400 ',
                         '^BACK +page=1 focus id=229 ', '^BACK +page=0 focus id=207 '), @()),
                     @('mysites-5', 'P0,CLICK207,CLICK229,CTRLCOMMA,CLICK400,CTRLK,BACK',
                       @('^CTRLK +page=3 ', '^BACK +page=1 focus id=229 '), @()),
                     # the "Surum x yuklendi" note's hold pauses on another page and runs
                     # on with the rest back on home (6 s hold: 2 s + 1.5 s on home)
                     @('updated', 'WAIT2000,P1,WAIT6500,P0,WAIT1500',
                       @('^WAIT6500 +page=1 .*note=paused', '^WAIT1500 +page=0 .*note=held'), @('note=gone')))) {
        $out = Join-Path $shotDir ("keys-u3g-" + ($k[1] -replace '[^A-Z0-9]', '') + ".txt")
        $code = Invoke-Timed $exe "--ui-preview $($k[0]) --sim-keys $($k[1]) `"$out`"" 60 $null
        if ($code -ne 0 -or -not (Test-Path $out)) { Fail "${w}: --sim-keys $($k[1]) exit code $code"; continue }
        $lines = @(Get-Content $out -Encoding UTF8)
        $bad = 0
        foreach ($m in $k[2]) { if (-not ($lines -match $m)) { $bad++; Write-Host "missing: $m" } }
        foreach ($m in $k[3]) { if ($lines -match $m) { $bad++; Write-Host "unexpected: $m" } }
        if ($bad) { Fail "${w}: --sim-keys $($k[1]): not as V3-SPEC 16.27 says"; $lines | Write-Host }
        else { Write-Host "ok  $w sim-keys $($k[1])" }
    }
    # the tray menu (U3e): its items for a running and a timed-pause state
    foreach ($t in @(@('active', @('Duraklat +id=1008', '1 saat duraklat +id=1015', 'id=1007 +default', 'id=1016')),
                     @('paused-1h', @('olunca devam eder id=0 +grayed', 'Devam et +id=1008', 'resume item: Devam et')),
                     # L2: nothing verifies the method - home's headline in the tooltip (ASCII pattern: this file has no BOM)
                     @('active-unverified', @('^tooltip: TurkishDPI . Do.rulanam.yor . ', 'Duraklat +id=1008')))) {
        $out = Join-Path $shotDir "tray-$($t[0]).txt"
        $code = Invoke-Timed $exe "--ui-preview $($t[0]) --sim-tray `"$out`"" 60 $null
        if ($code -ne 0 -or -not (Test-Path $out)) { Fail "${w}: --sim-tray $($t[0]) exit code $code"; continue }
        $lines = @(Get-Content $out -Encoding UTF8)
        $bad = 0
        foreach ($m in $t[1]) { if (-not ($lines -match $m)) { $bad++; Write-Host "missing: $m" } }
        if ($bad) { Fail "${w}: --sim-tray $($t[0]): menu not as V3-SPEC section 10 says"; $lines | Write-Host }
        else { Write-Host "ok  $w sim-tray $($t[0])" }
    }
    # U3h: a DPI change (WM_DPICHANGED through the real handlers) re-picks the
    # tray icon's frame and rescales the "Tani raporu" window (fonts, controls);
    # while the report's modal loop runs, tray clicks, a second start, the tray
    # menu and a second report bring it forward (no second window, no page
    # behind it), an exit closes it first. Per case: argument line, wanted patterns.
    foreach ($d in @(@("--sim-keys DPI150,DPI200,DPI100", 'dpi-keys.txt',
                       @('^DPI150 +scale=1\.50 .*tray_px=24$', '^DPI200 +scale=2\.00 .*tray_px=32$',
                         '^DPI100 +scale=1\.00 client=400x520 tray_px=16$')),
                     @("--sim-report", 'report-modal.txt',
                       @('^report at 96 dpi +scale=1\.00 font=12 .*edit=16,52 568x328 close=480,394 104x30$',
                         '^report WM_DPICHANGED 144 +scale=1\.50 font=18 .*edit=24,78 852x492 close=720,591 156x45$',
                         '^report WM_DPICHANGED 192 +scale=2\.00 font=24 .*edit=32,104 1136x656 close=960,788 208x60$',
                         '^report WM_DPICHANGED 96 +scale=1\.00 font=12 .*edit=16,52 568x328 close=480,394 104x30$',
                         '^tray click +reports=1 main_enabled=0 page=0 fronted=1$',
                         '\(ui_show\) +reports=1 main_enabled=0 page=0 fronted=2$',
                         'kontrol et +reports=1 main_enabled=0 page=0 fronted=3$',
                         '^tray menu over the modal report: shown=1 command=0$',
                         '^tray menu closed with Esc +reports=1 main_enabled=0 page=0 fronted=4$',
                         '^second report \(WM_REPORT\) +reports=1 main_enabled=0 page=0 fronted=4$',
                         '^exit request +reports=0 main_enabled=1 ', '^modal loop returned +reports=0 main_enabled=1 ',
                         # B2: a report that arrives while a confirmation box is open waits for it
                         '^report arrived while a box is open +reports=0 main_enabled=0 ', '^confirmation box closed +reports=0 main_enabled=1 ',
                         '^held report after the box +reports=1 main_enabled=0 ', '^held report closed +reports=0 main_enabled=1 ')))) {
        $out = Join-Path $shotDir $d[1]
        $code = Invoke-Timed $exe "--ui-preview active $($d[0]) `"$out`"" 60 $null
        if ($code -ne 0 -or -not (Test-Path $out)) { Fail "${w}: $($d[0]) exit code $code"; continue }
        $lines = @(Get-Content $out -Encoding UTF8)
        $bad = 0
        foreach ($m in $d[2]) { if (-not ($lines -match $m)) { $bad++; Write-Host "missing: $m" } }
        if ($bad) { Fail "${w}: $($d[0]): DPI change / report window not as V3-SPEC 16.28 says"; $lines | Write-Host }
        else { Write-Host "ok  $w $($d[0])" }
    }

    # B3 (bug hunt of 2026-12-07): a click that was queued before a confirmation
    # box opened runs nothing; two queued clicks on the payment-protection switch,
    # each box answered Evet, show ONE box and leave the switch where the user
    # confirmed it.
    foreach ($s in 'active', 'payment-off') {
        $out = Join-Path $shotDir "paygate-$s.txt"
        $code = Invoke-Timed $exe "--ui-preview $s --sim-paygate `"$out`"" 60 $null
        $lines = if (Test-Path $out) { @(Get-Content $out -Encoding UTF8) } else { @() }
        if ($code -ne 0 -or -not ($lines -match '^two queued clicks, Evet +boxes=1 switch=0$')) { Fail "${w}: --sim-paygate ${s}: two queued clicks not as B3 says"; $lines | Write-Host }
        else { Write-Host "ok  $w sim-paygate $s" }
    }

    # H5 (lazy window): a --tray start builds the page only on its first show.
    # --lazy builds the preview that way after feeding the mock state while
    # there is nothing to show (first state, the scenario, the theme, the
    # page); the picture and the children (reading order, texts, focus) must
    # equal the ones built in WM_CREATE. Per case: scenario, page, extra args.
    foreach ($z in @(@('active', 'home', ''), @('active', 'home', ' --theme light'), @('scanning-indeterminate', 'home', ''),
                     @('banner-update', 'home', ' --theme light'), @('conflict', 'home', ''),
                     @('error-driver', 'home', ' --scale 1.5'), @('active', 'home', ' --hc black'),
                     @('notices-several', 'details', ''), @('details-notices-many', 'details', ' --theme light --scroll end'),
                     @('updated', 'settings', ' --theme light'), @('active', 'settings', ''),
                     @('site-blocked', 'site', ''), @('site-invalid', 'site', ' --theme light'),
                     @('mysites-5', 'mysites', ''), @('uninstall', 'uninstall', ' --theme light'))) {
        $name = "lazy-$($z[0])-$($z[1])" + ($z[2] -replace '[^a-z0-9.]', '')
        $n = Join-Path $shotDir "$name-normal.bmp"; $l = Join-Path $shotDir "$name-lazy.bmp"
        $nt = Join-Path $shotDir "$name-normal.txt"; $lt = Join-Path $shotDir "$name-lazy.txt"
        $c1 = Invoke-Timed $exe "--ui-preview $($z[0]) --page $($z[1])$($z[2]) --shot `"$n`" --tree `"$nt`"" 60 $null
        $c2 = Invoke-Timed $exe "--ui-preview $($z[0]) --page $($z[1])$($z[2]) --lazy --shot `"$l`" --tree `"$lt`"" 60 $null
        if ($c1 -ne 0 -or $c2 -ne 0) { Fail "${w}: $name exit codes $c1 / $c2"; continue }
        if ((Get-FileHash $n).Hash -ne (Get-FileHash $l).Hash) { Fail "${w}: $name picture differs when built lazily" }
        elseif ((Get-FileHash $nt).Hash -ne (Get-FileHash $lt).Hash) { Fail "${w}: $name children differ when built lazily" }
        else { Write-Host "ok  $w ${name}: same picture and children built lazily" }
    }
    # a slow first show (1 s longer build-up): what counts from the page's
    # first show ("Kaldır" armed a double-click time later) counts from the
    # end of the build-up, so the picture is still the one built at once
    $n = Join-Path $shotDir 'lazy-uninstall-uninstallthemelight-normal.bmp'
    $l = Join-Path $shotDir 'lazy-uninstall-slow.bmp'
    $c2 = Invoke-Timed $exe "--ui-preview uninstall --page uninstall --theme light --lazy --realize-delay 1000 --shot `"$l`"" 60 $null
    if ($c2 -ne 0 -or -not (Test-Path $n)) { Fail "${w}: lazy uninstall with a slow build-up: exit code $c2" }
    elseif ((Get-FileHash $n).Hash -ne (Get-FileHash $l).Hash) { Fail "${w}: lazy uninstall differs after a slow build-up" }
    else { Write-Host "ok  $w lazy uninstall after a slow build-up" }
    # the tray's menu and tooltip before the page exists (exit 5: something built it)
    foreach ($s in 'active', 'paused-1h', 'error-driver') {
        $n = Join-Path $shotDir "lazy-tray-$s-normal.txt"; $l = Join-Path $shotDir "lazy-tray-$s-lazy.txt"
        $c1 = Invoke-Timed $exe "--ui-preview $s --sim-tray `"$n`"" 60 $null
        $c2 = Invoke-Timed $exe "--ui-preview $s --lazy --sim-tray `"$l`"" 60 $null
        if ($c1 -ne 0 -or $c2 -ne 0) { Fail "${w}: lazy sim-tray $s exit codes $c1 / $c2"; continue }
        if ((Get-FileHash $n).Hash -ne (Get-FileHash $l).Hash) { Fail "${w}: lazy sim-tray $s differs" }
        else { Write-Host "ok  $w lazy sim-tray $s" }
    }
    # U3f + H5: the focus sims give the same lines when the page is built on
    # the first show (no want is made before it exists; the replayed page
    # switch and ui_show's want give a normal start's focus)
    foreach ($s in @(@('mysites-5', '', 'P2,DEACT,CLICK220,ACT'),
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,FOCUS231,DRAG,ENDB,DROP,FOCUS200,WAIT'),
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,FOCUS231,MENU,ENDB,UNMENU'),
                     @('site-empty', ' --page site', 'T=discord.com,ENTER,WAIT,FOCUS231,DRAG,ENDB,FOCUS200,DROP'),
                     @('details-notices-many', ' --page details', 'TAB,DRAG,WHEELDN,WHEELDN,WHEELDN,DROP'),
                     # U3g: hidden / minimized while active, shown again
                     @('active', '', 'P0,HIDE,TAB,SPACE,ENTER,CTRLK,SHOW'),
                     @('uninstall-armed', '', 'P5,HIDE,TAB,ENTER,SHOW'),
                     @('active', '', 'P0,MIN,TAB,SPACE,RESTORE'))) {
        $name = "lazy-keys-$($s[0])-" + ($s[2] -replace '[^A-Z0-9]', '')
        $n = Join-Path $shotDir "$name-normal.txt"; $l = Join-Path $shotDir "$name-lazy.txt"
        $c1 = Invoke-Timed $exe "--ui-preview $($s[0])$($s[1]) --sim-keys $($s[2]) `"$n`"" 60 $null
        $c2 = Invoke-Timed $exe "--ui-preview $($s[0])$($s[1]) --lazy --sim-keys $($s[2]) `"$l`"" 60 $null
        if ($c1 -ne 0 -or $c2 -ne 0 -or -not (Test-Path $n) -or -not (Test-Path $l)) { Fail "${w}: $name exit codes $c1 / $c2"; continue }
        if ((Get-FileHash $n).Hash -ne (Get-FileHash $l).Hash) { Fail "${w}: $name differs when built lazily"; Get-Content $l | Write-Host }
        else { Write-Host "ok  $w ${name}: same focus lines built lazily" }
    }
    # what the tray-only window holds: no GDI+, no controls, no fonts; all of it once built
    $out = Join-Path $shotDir 'realize-report.txt'
    $code = Invoke-Timed $exe '--ui-preview active --lazy --realize-report' 60 $out
    $rr = if (Test-Path $out) { @(Get-Content $out) } else { @() }
    $rr | Write-Host
    $tray = @($rr -match '^realize-report stage=tray ')
    $real = @($rr -match '^realize-report stage=realized ')
    if ($code -ne 0 -or $tray.Count -ne 1 -or $real.Count -ne 1) { Fail "${w}: --realize-report exit $code, lines missing" }
    elseif ($tray[0] -notmatch ' realized=0 gdiplus_started=0 gdiplus_dll=0 controls=0 mirrors=0 edit=0 tip=0 fonts=0 ') {
        Fail "${w}: the tray-only window already holds page content: $($tray[0])"
    } elseif ($real[0] -notmatch ' realized=1 gdiplus_started=1 gdiplus_dll=1 controls=[1-9]') {
        Fail "${w}: the realized window lacks its content: $($real[0])"
    } else { Write-Host "ok  $w realize-report" }
    # an argument list none of our callers writes is refused before anything
    # starts (startplan_args): exit 2 at once, never a real start - here a
    # preview flag put before --ui-preview
    $out = Join-Path $shotDir 'refused-args.txt'
    $code = Invoke-Timed $exe '--lazy --ui-preview active' 10 $out
    if ($code -ne 2) { Fail "${w}: '--lazy --ui-preview active' exit code $code (want 2; limit 10 s)" }
    else { Write-Host "ok  $w unknown arguments refused" }
    Write-Host '::endgroup::'
}

if ($failures.Count) {
    Write-Host "::error::smoke test: $($failures.Count) failure(s)"
    exit 1
}
Write-Host 'smoke test passed'
