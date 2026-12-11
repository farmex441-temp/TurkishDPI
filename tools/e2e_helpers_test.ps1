# Unit-style check of the helper functions of e2e_common.ps1 (no admin, touches only a temp folder):
# restore with hash checks, log reading across a rotation, task XML normalisation, process ownership by
# path, -Out / step-name validation, protected-folder detection, download URL guard. Exit code 1 on a failure.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\e2e_helpers_test.ps1
param([string]$Tools = $PSScriptRoot)
. (Join-Path $Tools 'e2e_common.ps1')
$t = Join-Path $env:TEMP ('e2e-unit-' + [guid]::NewGuid().ToString('N').Substring(0, 6))
New-Item -ItemType Directory $t | Out-Null
$fail = 0
function Is($cond, $what) { if ($cond) { "ok   $what" } else { "FAIL $what"; $script:fail++ } }

# --- Restore-File: hash checked BEFORE the copy, temp name, rename
$src = Join-Path $t 'backup.bin'; $dst = Join-Path $t 'dest.bin'
[IO.File]::WriteAllBytes($src, [byte[]](1..200)); $sha = Get-FileSha $src
[IO.File]::WriteAllBytes($dst, [byte[]](9, 9, 9))
$r = Restore-File $src $dst $sha
Is ($r -eq $null -and (Get-FileSha $dst) -eq $sha) ("restore over an existing file: [$r]")
Remove-Item $dst
$r = Restore-File $src $dst $sha
Is ($r -eq $null -and (Get-FileSha $dst) -eq $sha) 'restore to a missing destination'
[IO.File]::WriteAllBytes($src, [byte[]](5, 5, 5))   # the backup is tampered with
[IO.File]::WriteAllBytes($dst, [byte[]](9, 9, 9)); $dstSha = Get-FileSha $dst
$r = Restore-File $src $dst $sha
Is ($r -match 'does not match' -and (Get-FileSha $dst) -eq $dstSha) ('tampered backup refused, destination untouched: ' + $r)
Is (@(Get-ChildItem $t -Filter '*.tmp').Count -eq 0) 'no temporary file left'
$r = Restore-File $src $dst $null
Is ($r -match 'no recorded hash') 'missing recorded hash refused'

# --- log across a rotation
$script:LogFile = Join-Path $t 'x.log'
Set-Content $script:LogFile -Value @('2026-01-01 10:00:00 [app] line1') -Encoding ASCII
$m = Get-LogMark
Add-Content $script:LogFile -Value '2026-01-01 10:00:01 [app] before-rotation' -Encoding ASCII
Is ((Get-LogSince $m).Count -eq 1) 'no rotation: one new line'
# rotate the way the app does (MoveFileEx to .old), then write into a NEW file
[IO.File]::Move($script:LogFile, $script:LogFile + '.old')
Start-Sleep -Milliseconds 50
Set-Content $script:LogFile -Value @('2026-01-01 10:00:02 [app] after-rotation') -Encoding ASCII
(Get-Item $script:LogFile).CreationTimeUtc = [datetime]::UtcNow.AddSeconds(5)   # distinct creation time even on coarse clocks
$l = @(Get-LogSince $m)
Is ($l.Count -eq 2 -and $l[0] -match 'before-rotation' -and $l[1] -match 'after-rotation') ('rotation: lines before and after both returned: ' + ($l -join ' / '))
Is ((Select-LogSince $m 'line1').Count -eq 0) 'lines before the mark are not returned'
# new file grown past the old mark length must still be read from its start
Add-Content $script:LogFile -Value ('2026-01-01 10:00:03 [app] ' + ('x' * 300)) -Encoding ASCII
Is ((Get-LogSince $m).Count -eq 3) 'rotation: a new file longer than the mark is read from its start'

# --- task XML normalisation ignores Date / URI only
$x1 = '<Task xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task"><RegistrationInfo><Date>2026-01-01T00:00:00</Date><URI>\TurkishDPI</URI><Description>TurkishDPI</Description></RegistrationInfo><Actions><Exec><Command>a</Command></Exec></Actions></Task>'
$x2 = $x1.Replace('2026-01-01T00:00:00', '2027-02-02T00:00:00')
$x3 = $x1.Replace('<Command>a</Command>', '<Command>b</Command>')
Is ((Get-TaskNormSha $x1) -eq (Get-TaskNormSha $x2)) 'task XML: a different registration date is the same task'
Is ((Get-TaskNormSha $x1) -ne (Get-TaskNormSha $x3)) 'task XML: a different command is a different task'
Is ((Get-TaskNormSha 'not xml') -eq $null) 'task XML: unparsable gives $null'

# --- process ownership by path
$script:RunRoot = 'C:\Run\folder'
$script:KnownExes = @('D:\other\TurkishDPI.exe')
function P($path, $cmd) { New-Object PSObject -Property @{ ExecutablePath = $path; CommandLine = $cmd } }
Is (Test-OurProc (P $script:PfExe '"x"')) 'ours: the installed exe'
Is (Test-OurProc (P 'C:\Run\folder\x64\TurkishDPI.exe' 'x')) 'ours: inside the run folder'
Is (-not (Test-OurProc (P 'C:\Run\folder2\TurkishDPI.exe' 'x'))) 'not ours: a folder with the same prefix'
Is (-not (Test-OurProc (P 'C:\dev\checkout\build\TurkishDPI.exe' '--engine x'))) 'not ours: another checkout'
Is (-not (Test-OurProc (P $null 'x'))) 'not ours: path unknown'
Is (Test-OurProc (P 'D:\other\TurkishDPI.exe' 'x')) 'ours: recorded exe'
Is (Test-PreviewProc (P 'C:\Run\folder\TurkishDPI.exe' '"x" --ui-preview active')) 'preview windows are recognised'

# --- -Out validation, step names
foreach ($bad in @('C:\nonexistent-dir\x.txt', (Join-Path $t 'a*b.txt'), $t)) { $e = $null; try { [void](Resolve-OutFile $bad) } catch { $e = $_.Exception.Message }; Is ($e) ("-Out refused: $bad") }
Is ((Split-Path -Leaf (Resolve-OutFile (Join-Path $t 'ok.txt'))) -eq 'ok.txt') '-Out accepted'
Is (-not (Test-Selected 'a' @('b') @()) -and (Test-Selected 'ab' @('a*') @()) -and -not (Test-Selected 'ab' @() @('a*'))) 'Test-Selected'

# --- protected folder checks (a plain temp folder must be refused; a junction too)
Is ((Test-ProtectedDir $t) -match 'owner|inherits|grants') ('a normal temp folder is not protected: ' + (Test-ProtectedDir $t))
$j = Join-Path $t 'junction'; cmd /c "mklink /J `"$j`" `"$env:SystemRoot`"" | Out-Null
Is ((Test-ProtectedDir $j) -match 'reparse') 'a junction is refused'
$e = $null; try { New-ProtectedDir (Join-Path $t 'prot') } catch { $e = $_.Exception.Message }
"info: New-ProtectedDir without elevation: " + $(if ($e) { "refused ($e)" } else { 'created; ' + (Test-ProtectedDir (Join-Path $t 'prot')) })

# --- Get-LatestRelease URL guard
$bad = 0
foreach ($u in 'http://github.com/x', 'https://evil.example/x', 'https://github.com.evil.example/x', 'https://notgithubusercontent.com/x') { try { Assert-GithubUrl $u; $bad++ } catch { } }
foreach ($u in 'https://github.com/a/b/releases/download/v1/x.zip', 'https://objects.githubusercontent.com/x') { try { Assert-GithubUrl $u } catch { $bad++ } }
Is ($bad -eq 0) 'download URL guard'


# --- N1: no script-scope variable of e2e_common.ps1 may collide with a parameter of the three scripts
$ast = [System.Management.Automation.Language.Parser]::ParseFile((Join-Path $Tools 'e2e_common.ps1'), [ref]$null, [ref]$null)
$top = @($ast.EndBlock.Statements | Where-Object { $_ -is [System.Management.Automation.Language.AssignmentStatementAst] })
$anyScript = @($ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.AssignmentStatementAst] }, $true))
$assigned = @(($top + $anyScript) | ForEach-Object { $_.Left } | Where-Object { $_ -is [System.Management.Automation.Language.VariableExpressionAst] } |
    Where-Object { $_.VariablePath.UserPath -like 'script:*' -or $top.Left -contains $_ } |
    ForEach-Object { $_.VariablePath.UserPath -replace '^script:', '' } | Sort-Object -Unique)
$params = @()
foreach ($sn in 'e2e.ps1', 'e2e_update.ps1', 'measure.ps1') {
    $a = [System.Management.Automation.Language.Parser]::ParseFile((Join-Path $Tools $sn), [ref]$null, [ref]$null)
    $params += @($a.ParamBlock.Parameters | ForEach-Object { $_.Name.VariablePath.UserPath })
}
$clash = @($assigned | Where-Object { $params -contains $_ -and $_ -notin @('Only', 'Skip') })
Is ($clash.Count -eq 0) ('no script-scope variable of the helpers shares a name with a script parameter: ' + ($clash -join ','))
Is ($assigned -notcontains 'Probe') 'the helpers never assign $Probe (the -Probe parameter)'

# --- N2: task field checks against an export-shaped XML (placeholders only)
$sid = 'S-1-5-21-1111111111-2222222222-3333333333-1001'; $user = 'TESTHOST\tester'; $exe = 'C:\Program Files\TurkishDPI\TurkishDPI.exe'
function TaskXml($princ, $trig, $enabledXml, $cmd, $arg) {
    '<?xml version="1.0" encoding="UTF-16"?><Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task"><RegistrationInfo><Description>TurkishDPI</Description><URI>\TurkishDPI</URI></RegistrationInfo>' +
    "<Principals><Principal id=`"Author`"><UserId>$princ</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></Principal></Principals>" +
    '<Settings><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries><StopIfGoingOnBatteries>false</StopIfGoingOnBatteries><ExecutionTimeLimit>PT0S</ExecutionTimeLimit><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy><StartWhenAvailable>true</StartWhenAvailable></Settings>' +
    "<Triggers><LogonTrigger>$enabledXml<Delay>PT10S</Delay><UserId>$trig</UserId></LogonTrigger></Triggers>" +
    "<Actions Context=`"Author`"><Exec><Command>$cmd</Command><Arguments>$arg</Arguments></Exec></Actions></Task>"
}
$good = TaskXml $sid $user '' $exe '--tray'
$rs = Get-TaskFieldResults $good $sid $user @($exe)
Is (@($rs | Where-Object { -not $_.Ok }).Count -eq 0) ('export-shaped task (SID principal, DOMAIN\user trigger, no <Enabled>) passes every field check: ' + (($rs | Where-Object { -not $_.Ok } | ForEach-Object { $_.What }) -join '; '))
Is (@(Get-TaskFieldResults (TaskXml $user $sid '' $exe '--tray') $sid $user @($exe) | Where-Object { -not $_.Ok }).Count -eq 0) 'either form of the user is accepted'
Is (@(Get-TaskFieldResults (TaskXml $sid $user '<Enabled>true</Enabled>' $exe '--tray') $sid $user @($exe) | Where-Object { -not $_.Ok }).Count -eq 0) 'explicit <Enabled>true</Enabled> passes'
Is (@(Get-TaskFieldResults (TaskXml $sid $user '<Enabled>false</Enabled>' $exe '--tray') $sid $user @($exe) | Where-Object { -not $_.Ok }).Count -eq 1) 'a disabled trigger fails exactly one check'
Is (@(Get-TaskFieldResults (TaskXml $sid $user '' 'C:\x\y.exe' '--tray') $sid $user @($exe) | Where-Object { -not $_.Ok }).Count -eq 1) 'a wrong command fails exactly one check'
Is (@(Get-TaskFieldResults (TaskXml 'S-1-5-21-9-9-9-9' $user '' $exe '--tray') $sid $user @($exe) | Where-Object { -not $_.Ok }).Count -eq 1) 'a foreign principal fails exactly one check'
Is (@(Get-TaskFieldResults (TaskXml $sid $user '' ('"' + $exe + '"') '--tray') $sid $user @($exe) | Where-Object { -not $_.Ok }).Count -eq 0) 'a quoted command is accepted'
Is ((Get-TaskNormSha $good) -eq (Get-TaskNormSha $good.Replace('<RegistrationInfo>', '<RegistrationInfo><Date>2020-01-01T00:00:00</Date>'))) 'normaliser ignores a registration date in an export-shaped XML'
# the real task of this machine (read-only; skipped when there is none): its own fields must pass the same checks
$real = Get-TaskXmlText
if ($real) {
    $cmdReal = ([string](([xml]$real).Task.Actions.Exec.Command)).Trim('"')
    $rr = Get-TaskFieldResults $real ([Security.Principal.WindowsIdentity]::GetCurrent().User.Value) ([Security.Principal.WindowsIdentity]::GetCurrent().Name) @($cmdReal)
    Is (@($rr | Where-Object { -not $_.Ok }).Count -eq 0) ('the real logon task of this machine passes the field checks: ' + (($rr | Where-Object { -not $_.Ok } | ForEach-Object { $_.What }) -join '; '))
    Is ($null -ne (Get-TaskNormSha $real)) 'the real export is normalised'
} else { 'info: no TurkishDPI task on this machine, real-export checks skipped' }

# --- N3: the task re-creation chain against the real Task Scheduler with a throwaway limited task
$cur = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$fx = '<?xml version="1.0" encoding="UTF-16"?><Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task"><RegistrationInfo><Description>e2e helpers test</Description></RegistrationInfo><Principals><Principal id="Author"><UserId>' + $cur + '</UserId><LogonType>InteractiveToken</LogonType><RunLevel>LeastPrivilege</RunLevel></Principal></Principals><Settings><ExecutionTimeLimit>PT0S</ExecutionTimeLimit><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy></Settings><Triggers><LogonTrigger><UserId>' + $cur + '</UserId><Delay>PT10S</Delay></LogonTrigger></Triggers><Actions Context="Author"><Exec><Command>C:\Windows\System32\cmd.exe</Command><Arguments>/c exit</Arguments></Exec></Actions></Task>'
$n0 = 'TurkishDPI-e2e-helpertest-' + [guid]::NewGuid().ToString('N').Substring(0, 6)
$n1 = $n0 + '-b'
try {
    $f0 = Join-Path $t 'fx.xml'; [IO.File]::WriteAllText($f0, $fx, [Text.Encoding]::Unicode)
    & "$env:SystemRoot\System32\schtasks.exe" /Create /F /TN $n0 /XML $f0 *> $null
    if ($LASTEXITCODE -eq 0) {
        $x0 = Get-TaskXmlText $n0; $norm0 = Get-TaskNormSha $x0
        Is ([bool]$norm0) 'throwaway task created and exported'
        $r = New-TaskFromXml $n1 $x0 $norm0 $t $null
        Is ($r.Method) ('task re-created from its own export, method: ' + $r.Method + ' | ' + ($r.Log -join ' | '))
        $r2 = New-TaskFromXml ($n1 + 'x') $x0 'WRONGHASH' $t $null
        Is (-not $r2.Method -and $r2.Log.Count -eq 3) 'a mismatching expected hash is reported as failure after all three methods'
        Is (-not (Get-Item -LiteralPath $t -ErrorAction SilentlyContinue).Name -eq '') 'work folder still there'
    } else { 'info: could not create a throwaway task here, chain test skipped' }
} finally {
    foreach ($n in $n0, $n1, ($n1 + 'x')) { & "$env:SystemRoot\System32\schtasks.exe" /Delete /F /TN $n *> $null }
}
Is (-not (Get-ScheduledTask -TaskName $n0 -ErrorAction SilentlyContinue) -and -not (Get-ScheduledTask -TaskName $n1 -ErrorAction SilentlyContinue)) 'throwaway tasks deleted'

# --- N4: a verified temporary copy is never deleted while the destination is missing
$d4 = Join-Path $t 'x4.bin'; $tmp4 = $d4 + '.e2e-aaaaaaaa.tmp'
[IO.File]::WriteAllBytes($tmp4, [byte[]](7, 7, 7)); $sha4 = Get-FileSha $tmp4
$note = Resolve-Temp $tmp4 $d4 $sha4
Is ((Test-Path $d4) -and -not (Test-Path $tmp4) -and (Get-FileSha $d4) -eq $sha4) ('destination missing: the verified temp file is moved into place ' + $note)
[IO.File]::WriteAllBytes($tmp4, [byte[]](1));
$note = Resolve-Temp $tmp4 $d4 $sha4
Is (-not (Test-Path $tmp4) -and (Test-Path $d4)) 'destination present: the temp file is removed'
Remove-Item $d4; [IO.File]::WriteAllBytes($tmp4, [byte[]](1, 2))
$note = Resolve-Temp $tmp4 $d4 $sha4
Is ((Test-Path $tmp4) -and -not (Test-Path $d4) -and $note -match 'KEPT') 'destination missing and temp hash wrong: temp file KEPT and reported'
Remove-Item $tmp4

# --- N5: which folders may be deleted after -RestoreFrom
Is ((Test-DeletableRunFolder $t) -match 'run-\*') 'a folder that is not named run-* is never deleted'
$rf = Join-Path $t 'run-1'; New-Item -ItemType Directory $rf | Out-Null
Is ((Test-DeletableRunFolder $rf) -match 'not a protected work folder') 'a run-* folder under an unprotected parent is never deleted'

# --- N6: removing a run folder after a good restore: manifest.json first (stop if it cannot go), restored.txt last
function New-FakeRun([string]$Path) {
    New-Item -ItemType Directory -Force (Join-Path $Path 'backup\pf') | Out-Null
    Set-Content (Join-Path $Path 'manifest.json') '{}' -Encoding ASCII
    Set-Content (Join-Path $Path 'restored.txt') 'restore complete' -Encoding ASCII
    [IO.File]::WriteAllBytes((Join-Path $Path 'backup\pf\TurkishDPI.exe'), [byte[]](1, 2, 3))
    [IO.File]::WriteAllBytes((Join-Path $Path 'backup\task.xml'), [byte[]](4, 5))
    [IO.File]::WriteAllBytes((Join-Path $Path 'backup\TurkishDPI.ini.afterstop'), [byte[]](6))
}
$rn = Join-Path $t 'run-lock'; New-FakeRun $rn
$lock = [IO.File]::Open((Join-Path $rn 'manifest.json'), 'Open', 'Read', 'Read')   # no delete sharing: as an AV scan or an editor
try { $why = Remove-TreeNoLinks $rn 'manifest.json' 'restored.txt' } finally { $lock.Close() }
$left = @(Get-ChildItem $rn -Recurse -File | ForEach-Object { $_.Name } | Sort-Object)
Is ($why -match 'nothing else was removed' -and $left.Count -eq 5) ("locked manifest: nothing else removed, the folder stays complete ($($left -join ', '); $why)")
$why = Remove-TreeNoLinks $rn 'manifest.json' 'restored.txt'
Is ($why -eq '' -and -not (Test-Path $rn)) 'unlocked: the whole run folder is removed'
$rn = Join-Path $t 'run-lastlock'; New-FakeRun $rn
$lock = [IO.File]::Open((Join-Path $rn 'backup\task.xml'), 'Open', 'Read', 'Read')   # a backup that cannot go
try { $why = Remove-TreeNoLinks $rn 'manifest.json' 'restored.txt' } finally { $lock.Close() }
Is ($why -ne '' -and -not (Test-Path (Join-Path $rn 'manifest.json')) -and (Test-Path (Join-Path $rn 'restored.txt'))) 'a locked backup: manifest gone, restored.txt kept (the rest is no longer a run folder)'
Remove-Item $rn -Recurse -Force
# the backups a manifest names are checked before anything is stopped
$rn = Join-Path $t 'run-miss'; New-FakeRun $rn
$sm = @{ BackupDir = (Join-Path $rn 'backup'); Pf = @{ pf = @{ Files = @{ 'TurkishDPI.exe' = (Get-FileSha (Join-Path $rn 'backup\pf\TurkishDPI.exe')) } } }
         TaskPresent = $true; TaskXmlFile = (Join-Path $rn 'backup\task.xml'); TaskXmlSha = (Get-FileSha (Join-Path $rn 'backup\task.xml'))
         IniExisted = $true; IniBackup = (Join-Path $rn 'backup\TurkishDPI.ini.afterstop'); IniSha = (Get-FileSha (Join-Path $rn 'backup\TurkishDPI.ini.afterstop')) }
Is (@(Get-MissingBackups $sm).Count -eq 0) 'complete backups: nothing missing'
Remove-Item (Join-Path $rn 'backup\pf\TurkishDPI.exe'); [IO.File]::WriteAllBytes((Join-Path $rn 'backup\task.xml'), [byte[]](9))
$mb = @(Get-MissingBackups $sm)
Is ($mb.Count -eq 2 -and ($mb -join ' ') -match 'TurkishDPI.exe missing' -and ($mb -join ' ') -match 'task.xml does not match') ("missing / altered backups are reported: $($mb -join '; ')")
Remove-Item $rn -Recurse -Force

# --- M3: -Work location rule
Is ((Test-WorkLocation (Join-Path $env:ProgramData 'TurkishDPI-e2e')) -eq '') 'default work folder location accepted'
Is ((Test-WorkLocation (Join-Path $env:TEMP 'foo')) -match 'neither') 'a work folder directly in TEMP is refused'
Is ((Test-WorkLocation 'C:\Users\Public\foo') -match 'neither') 'a work folder in a public folder is refused'

# --- S1: rotation and NTFS tunnelling (re-created file keeps the creation time)
$script:LogFile = Join-Path $t 'tun.log'
Set-Content $script:LogFile -Value @('2026-01-01 10:00:00 [app] aaaaaaaaaaaaaaaaaaaa') -Encoding ASCII
$m = Get-LogMark
[IO.File]::Move($script:LogFile, $script:LogFile + '.old')
Add-Content ($script:LogFile + '.old') -Value '2026-01-01 10:00:01 [app] tail-of-old-file' -Encoding ASCII
Set-Content $script:LogFile -Value @('2026-01-01 10:00:02 [app] bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb', '2026-01-01 10:00:03 [app] second') -Encoding ASCII
(Get-Item $script:LogFile).CreationTimeUtc = [datetime]::FromFileTimeUtc($m.Created)   # tunnelled: same creation time, longer than the mark
$l = @(Get-LogSince $m)
Is ($l.Count -eq 3 -and $l[0] -match 'tail-of-old' -and $l[2] -match 'second') ('tunnelled rotation (same creation time, longer file) is detected: ' + ($l -join ' / '))
Set-Content $script:LogFile -Value @('x') -Encoding ASCII
(Get-Item $script:LogFile).CreationTimeUtc = [datetime]::FromFileTimeUtc($m.Created)
Is (@(Get-LogSince $m).Count -ge 1) 'tunnelled rotation (same creation time, shorter file) is detected'

# --- N7: masking
Is ((Hide-Sensitive 'x [net_A1B2C3D4E5F6] y 00:1a:2B:3c:4d:5e z') -eq 'x [net_****] y xx:xx:xx:xx:xx:xx z') 'network ids and MAC addresses are masked'
Is ((Hide-Sensitive 'decision: preset 0 (3/3) reason=startup') -eq 'decision: preset 0 (3/3) reason=startup') 'ordinary log lines are untouched'
# addresses and user paths in the masked output (log lines, engine command lines)
$cases = @(
    @('2026-12-07 17:29:50 [app] DNS -> 208.67.220.220:443', '2026-12-07 17:29:50 [app] DNS -> <ip>:443'),
    @('starting engine: preset 0: --dns-block-ip 195.175.254.2 --split-pos 2', 'starting engine: preset 0: --dns-block-ip <ip> --split-pos 2'),
    @('--dnsv6-addr 2620:119:53::53 --dnsv6-port 443', '--dnsv6-addr <ip> --dnsv6-port 443'),
    @('[2620:119:35::35]:443 and ::1 and fe80::1c2b:3a4d%12', '[<ip>]:443 and <ip> and <ip>'),
    @('full 2001:0db8:0000:0000:0000:ff00:0042:8329 end', 'full <ip> end'),
    @(('engine: started from C:\Users\' + $env:USERNAME + '\Desktop\TurkishDPI\build\TurkishDPI.exe'), 'engine: started from C:\Users\<user>\Desktop\TurkishDPI\build\TurkishDPI.exe'),
    @('cmd "C:\Users\someone else\AppData\Local\x.exe" --tray', 'cmd "C:\Users\<user>\AppData\Local\x.exe" --tray'),
    @('2026-12-07 17:29:50 [app] decision: preset 0 (3/3) at 17:29:50.123', '2026-12-07 17:29:50 [app] decision: preset 0 (3/3) at 17:29:50.123'),
    @('TurkishDPI 2.0.99 on Windows 10.0.26300, installed 2.1.0', 'TurkishDPI 2.0.99 on Windows 10.0.26300, installed 2.1.0'),
    @('mac 00:1a:2B:3c:4d:5e, net [net_A1B2C3D4E5F6]', 'mac xx:xx:xx:xx:xx:xx, net [net_****]'),
    @('sha 4AE6A813577975028B12B5B0689E891A6E81C191B37C76CC02818154DEAC745D', 'sha 4AE6A813577975028B12B5B0689E891A6E81C191B37C76CC02818154DEAC745D')
)
foreach ($c in $cases) {
    $got = Hide-Sensitive $c[0]
    "   mask: $got"
    Is ($got -ceq $c[1]) ("masking: expected '" + $c[1] + "'")
}
$rf1 = New-ResultFile 'helpertest'
$rd = Split-Path $rf1
Is ((Test-Path $rf1) -and (Test-Path ([IO.Path]::ChangeExtension($rf1, '.json')))) ("result files created uniquely under TEMP: $rd")
Remove-Item $rf1, ([IO.Path]::ChangeExtension($rf1, '.json')) -ErrorAction SilentlyContinue

# --- one-element results (PowerShell 5.1: a single PSCustomObject / CimInstance from a function or script
# block has NO .Count). Each case below is counted with the helpers the kit now uses; the old form
# "(<call>).Count -gt 0" is shown as a note (it is $null-based in 5.1, so it would have said "none").
$oneCim = { Get-CimInstance Win32_Process -Filter "ProcessId=$PID" }
$onePso = { @(New-Object PSObject -Property @{ ProcessId = 4242; ParentProcessId = 1; CommandLine = 'x' }) }
"note old form: (one CimInstance).Count -gt 0 = $(((& $oneCim).Count -gt 0)), (one PSCustomObject).Count -gt 0 = $(((& $onePso).Count -gt 0)) (False = the 5.1 fault the helpers avoid)"
Is (Test-AnyIn $oneCim) 'Test-AnyIn: one CimInstance from a script block counts as one'
Is ((Get-CountOf $oneCim) -eq 1) 'Get-CountOf: one CimInstance = 1'
Is (Test-AnyIn $onePso) 'Test-AnyIn: one PSCustomObject from a script block counts as one'
Is (-not (Test-AnyIn { @() })) 'Test-AnyIn: nothing is nothing'
Is (-not (Test-AnyIn { $null })) 'Test-AnyIn: $null is nothing'
# Seed-SitesOnce's guard ("none of ours may run while Sites= is seeded"): ONE running process must stop it
$threw = $false; try { Assert-NoneIn $oneCim 'refusing to seed' } catch { $threw = ($_.Exception.Message -match "refusing to seed \($PID\)") }
Is $threw 'Assert-NoneIn (Seed-SitesOnce guard): exactly ONE running process (CimInstance) refuses'
$threw = $false; try { Assert-NoneIn $onePso 'refusing to seed' } catch { $threw = $true }
Is $threw 'Assert-NoneIn: exactly one PSCustomObject refuses'
$threw = $false; try { Assert-NoneIn { @() } 'refusing to seed' } catch { $threw = $true }
Is (-not $threw) 'Assert-NoneIn: no process, no refusal'
# Get-EngineOf: a real child process whose command line carries --engine, found through a FUNCTION that
# returns one CimInstance (as Get-EngineOf does: Select-EngineOf over Get-AllTdpi)
function Get-EngineOfT([int]$AppPid) { return (Select-EngineOf @(Get-CimInstance Win32_Process -Filter "ParentProcessId=$AppPid") $AppPid) }
$child = Start-Process -FilePath "$env:SystemRoot\System32\cmd.exe" -ArgumentList '/c', 'ping -n 3 127.0.0.1 >nul & rem --engine' -WindowStyle Hidden -PassThru
Start-Sleep -Milliseconds 400
"note old form: (Get-EngineOfT `$PID).Count -gt 0 = $(((Get-EngineOfT $PID).Count -gt 0))"
Is (Test-AnyIn { Get-EngineOfT $PID }) 'engine check (Test-AnyIn { Get-EngineOf }): one engine child (CimInstance) is seen'
Is ((Get-CountOf { Get-EngineOfT $PID }) -eq 1) 'engine count: exactly one'
Is (-not (Test-AnyIn { Get-EngineOfT ($PID + 1) })) 'engine check: another parent pid sees none'
& "$env:SystemRoot\System32\taskkill.exe" /PID $child.Id /T /F 2>&1 | Out-Null   # the whole tree (cmd and its ping)
Is (-not (Test-AnyIn { Select-EngineOf @((& $onePso)) 1 })) 'Select-EngineOf: a child without --engine is not an engine'
Is (Test-AnyIn { Select-EngineOf @(New-Object PSObject -Property @{ ProcessId = 7; ParentProcessId = 5; CommandLine = '"C:\x\TurkishDPI.exe" --engine --stop-on-stdin-eof' }) 5 }) 'Select-EngineOf: one PSCustomObject engine of parent 5'
# Get-PageEls: ONE element on the page (a PSCustomObject from a function), first element's name
function Get-PageElsT { return @(@(New-Object PSObject -Property @{ Depth = 1; Type = 'Button'; Id = '206'; Name = 'Devam et' }) | Where-Object { $_.Depth -eq 1 }) }
"note old form: `$x = & { @(Get-PageElsT) }; `$x.Count -and `$x[0].Name -eq 'Devam et' = $(& { $x = & { @(Get-PageElsT | Where-Object { $_.Id -eq '206' }) }; [bool]($x.Count -and $x[0].Name -eq 'Devam et') })"
Is (Test-FirstIs { Get-PageElsT | Where-Object { $_.Id -eq '206' } } 'Name' 'Devam et') 'Test-FirstIs: the one element on the page is read ("Devam et")'
Is (-not (Test-FirstIs { Get-PageElsT | Where-Object { $_.Id -eq '206' } } 'Name' 'Duraklat')) 'Test-FirstIs: another name is not taken for it'
Is (-not (Test-FirstIs { Get-PageElsT | Where-Object { $_.Id -eq '999' } } 'Name' 'Devam et')) 'Test-FirstIs: no element is not a match'
Is ((Get-CountOf { Get-PageElsT }) -eq 1) 'Get-CountOf: one page element = 1'
# the scripts hold no ".Count" taken directly on a call's output any more
$bad = @()
foreach ($sf in @('e2e_v30.ps1', 'e2e_v30_lib.ps1', 'e2e_common.ps1', 'e2e_updtest.ps1', 'e2e_updtest_lib.ps1', 'e2e_updtest_all.ps1') | Where-Object { Test-Path -LiteralPath (Join-Path $Tools $_) }) {
    $n = 0
    foreach ($line in [IO.File]::ReadAllLines((Join-Path $Tools $sf))) {
        $n++
        if ($line -match '^\s*#') { continue }
        if ($line -match '(?<![@\w])\((Get-[A-Za-z]+|Select-[A-Za-z]+|& \$[\w:]+)\b[^()]*(\([^()]*\))?[^()]*\)\.Count') { $bad += "${sf}:$n" }
        # ($newSession / $toggle return ONE hashtable on purpose: they are records, not lists)
        if ($line -match '\$\w+ = & \$[\w:]+' -and $line -notmatch '& \$(newSession|toggle)\b') { $bad += "${sf}:$n (script block result kept without @())" }
    }
}
Is ($bad.Count -eq 0) ('no ".Count" on a bare call result in the kit scripts' + $(if ($bad.Count) { ': ' + ($bad -join ', ') } else { '' }))
# NOT TESTED evidence is counted by the summary (and is no FAIL)
$saveRes = $script:Results
$script:Results = New-Object Collections.ArrayList
$fr = New-Object PSObject -Property @{ Name = 'x'; Status = 'WARN'; Evidence = (New-Object Collections.ArrayList); Failed = $false; Seconds = 0; Error = '' }
$script:Cur = $fr; NotTested 'a tray choice' 'refused'; $script:Cur = $null
[void]$script:Results.Add($fr)
$sj = Join-Path $t 'sum.json'
$fails = Write-Summary 'helper test' $sj $null 6>$null
$sjo = Get-Content -LiteralPath $sj -Raw | ConvertFrom-Json
Is ($fails -eq 0 -and $sjo.not_tested -eq 1 -and @($fr.Evidence)[0] -like 'NOT TESTED: a tray choice (refused)') 'NotTested: recorded, counted in the summary, not a failure'
$script:Results = $saveRes
# the process listing has one line per TurkishDPI.exe or says none
$lst = @(Get-TdpiListing)
Is ($lst.Count -ge 1 -and ($lst[0] -match '^TurkishDPI process') ) ("Get-TdpiListing: $($lst[0])")

# --- e2e_v30_lib.ps1: published-files mode (-Published)
. (Join-Path $Tools 'e2e_v30_lib.ps1')
Is ((Get-PubTagVersion 'v3.0.0') -eq '3.0.0' -and (Get-PubTagVersion 'v3.0.0-rc2') -eq '3.0.0' -and (Get-PubTagVersion 'v03.10.7') -eq '3.10.7') 'tag version: vX.Y.Z and a -rcN suffix (ignored)'
Is ($null -eq (Get-PubTagVersion '3.0.0') -and $null -eq (Get-PubTagVersion 'v3.0') -and $null -eq (Get-PubTagVersion 'v3.0.0-') -and $null -eq (Get-PubTagVersion 'v3.0.0/x')) 'tag version: no v, two parts, empty suffix, odd characters refused'
Is ((ConvertTo-Ver3 '3.0.0') -eq '3.0.0' -and (ConvertTo-Ver3 '3.0.0.0') -eq '3.0.0' -and $null -eq (ConvertTo-Ver3 '3.0.0.1') -and $null -eq (ConvertTo-Ver3 '10.0.26100.1 (WinBuild)') -and $null -eq (ConvertTo-Ver3 '')) 'file version: X.Y.Z(.0) only'
$hA = 'A' * 64; $hB = 'b' * 64
$ps = Read-PubSums "$hA  TurkishDPI-v3.0.0-x64.zip`r`n$hB *TurkishDPI-v3.0.0-x86.zip`n`n"
Is ($ps.Problems.Count -eq 0 -and $ps.Map['TurkishDPI-v3.0.0-x86.zip'] -eq $hB.ToUpper() -and $ps.Map.Count -eq 2) 'sums: CI format and "*name", upper-case'
$ps = Read-PubSums "$hA  x.zip`n$hB  x.zip`ngarbage"
Is ($ps.Problems.Count -eq 2) "sums: a name twice with different sums and an unreadable line are problems ($($ps.Problems -join ' / '))"
# a fake release folder: zips like CI's (one top folder), pins in a separate folder
Add-Type -AssemblyName System.IO.Compression.FileSystem
$pub = Join-Path $t 'pub'; $pin = Join-Path $t 'pin'; New-Item -ItemType Directory -Force $pub, (Join-Path $pin 'x64'), (Join-Path $pin 'x86') | Out-Null
$drv = @{ 'WinDivert.dll' = [byte[]](1..50); 'WinDivert64.sys' = [byte[]](51..90); 'WinDivert32.sys' = [byte[]](91..99) }
foreach ($n in $drv.Keys) { [IO.File]::WriteAllBytes((Join-Path (Join-Path $pin 'x86') $n), $drv[$n]); if ($n -ne 'WinDivert32.sys') { [IO.File]::WriteAllBytes((Join-Path (Join-Path $pin 'x64') $n), $drv[$n]) } }
function New-TestZip([string]$Path, [hashtable]$Entries) {
    $z = [IO.Compression.ZipFile]::Open($Path, 'Create')
    try { foreach ($k in $Entries.Keys) { $e = $z.CreateEntry($k); $s = $e.Open(); try { $s.Write($Entries[$k], 0, $Entries[$k].Length) } finally { $s.Dispose() } } } finally { $z.Dispose() }
}
$exeBytes = [IO.File]::ReadAllBytes((Join-Path $env:SystemRoot 'System32\where.exe'))
foreach ($a in 'x64', 'x86') {
    $d = "TurkishDPI-v3.0.0-$a"
    $en = @{ "$d/TurkishDPI.exe" = $exeBytes; "$d/LICENSE.txt" = [byte[]](65, 66); "$d/WinDivert.dll" = $drv['WinDivert.dll']; "$d/WinDivert64.sys" = $drv['WinDivert64.sys'] }
    if ($a -eq 'x86') { $en["$d/WinDivert32.sys"] = $drv['WinDivert32.sys'] }
    New-TestZip (Join-Path $pub "$d.zip") $en
}
$sl = @('x64', 'x86' | ForEach-Object { "$((Get-FileHash -Algorithm SHA256 (Join-Path $pub "TurkishDPI-v3.0.0-$_.zip")).Hash.ToLower())  TurkishDPI-v3.0.0-$_.zip" })
[IO.File]::WriteAllLines((Join-Path $pub 'SHA256SUMS.txt'), [string[]]$sl)
$set = Find-PublishedSet $pub
Is ($set.Ok -and $set.Tag -eq 'v3.0.0' -and $set.Version -eq '3.0.0' -and $set.Zips.Count -eq 2) "published folder: one tag, both zips, sums match ($($set.Problems -join ' / '))"
$pk = Expand-PubZip $set.Zips['x86'] (Join-Path $t 'ex86')
$tp = Test-PubPackage $pk 'x86' '3.0.0' $pin
Is (@($tp.Problems).Count -eq 1 -and $tp.Problems[0] -match 'file version' -and $tp.Files.Count -eq 4 -and $tp.All.Count -eq 5) "package: WinDivert files equal the pins; only the (system exe's) version is refused ($($tp.Problems -join ' / '))"
Is (@(Format-PubFiles 'x86' $tp.All).Count -eq 5 -and (Format-PubFiles 'x86' $tp.All)[0] -match '^x86 \S+ sha256 [0-9A-F]{64}$') 'package: one result line per file with its SHA-256'
[IO.File]::WriteAllBytes((Join-Path (Join-Path $pin 'x86') 'WinDivert64.sys'), [byte[]](1, 2, 3))
$tp = Test-PubPackage $pk 'x86' '3.0.0' $pin
Is (@($tp.Problems | Where-Object { $_ -match 'WinDivert64.sys SHA-256 .* differs from the pinned' }).Count -eq 1) 'package: a WinDivert file that differs from the pin is refused'
$pk64 = Expand-PubZip $set.Zips['x64'] (Join-Path $t 'ex64')
Remove-Item (Join-Path $pk64 'WinDivert64.sys')
$tp = Test-PubPackage $pk64 'x64' '3.0.0' $pin
Is (@($tp.Problems | Where-Object { $_ -match 'WinDivert64.sys missing' }).Count -eq 1) 'package: a missing driver is refused'
$thrown = ''; try { [void](Expand-PubZip $set.Zips['x64'] (Join-Path $t 'ex64')) } catch { $thrown = $_.Exception.Message }
Is ($thrown -match 'not empty') 'extract: a non-empty destination is refused'
# hostile entry names and two top folders
foreach ($bad in @(@{ 'a/../x.exe' = [byte[]](1) }, @{ 'a/b/c.exe' = [byte[]](1) }, @{ 'x.exe' = [byte[]](1) }, @{ 'a/x.exe' = [byte[]](1); 'b/y.exe' = [byte[]](1) }, @{ 'a/x y.exe' = [byte[]](1) })) {
    $bz = Join-Path $t ('bad' + [guid]::NewGuid().ToString('N').Substring(0, 6) + '.zip'); New-TestZip $bz $bad
    $thrown = ''; try { [void](Expand-PubZip $bz (Join-Path $t ('xb' + [guid]::NewGuid().ToString('N').Substring(0, 6)))) } catch { $thrown = $_.Exception.Message }
    Is ($thrown -match 'unexpected entry|more than one top folder') "extract: refused $(@($bad.Keys) -join ', ') ($thrown)"
}
# folder problems: a changed zip, a second tag, a missing sums file
[IO.File]::AppendAllText($set.Zips['x64'], 'x')
$set2 = Find-PublishedSet $pub
Is (-not $set2.Ok -and @($set2.Problems | Where-Object { $_ -match 'x64.zip has SHA-256' }).Count -eq 1) 'published folder: a zip that does not match SHA256SUMS.txt is refused'
Copy-Item $set.Zips['x86'] (Join-Path $pub 'TurkishDPI-v3.0.1-x86.zip')
Is (-not (Find-PublishedSet $pub).Ok) 'published folder: zips of two tags are refused'
Remove-Item (Join-Path $pub 'TurkishDPI-v3.0.1-x86.zip'); Remove-Item (Join-Path $pub 'SHA256SUMS.txt')
Is (@((Find-PublishedSet $pub).Problems | Where-Object { $_ -match 'SHA256SUMS.txt missing' }).Count -eq 1) 'published folder: no SHA256SUMS.txt is refused'

# owner check before the restart, pending renames under the two folders
$op = @(Get-OwnerProblems @(@{ Path = 'C:\D\a.ini'; Sid = 'S-1-5-32-544' }, @{ Path = 'C:\D\b.log'; Sid = 'S-1-5-18' }, @{ Path = 'C:\D\c'; Sid = 'S-1-5-21-1-2-3-1000' }, @{ Path = 'C:\D\d'; Sid = '' }, $null))
Is ($op.Count -eq 2 -and $op[0] -match 'c: owner S-1-5-21-.*neither Administrators nor SYSTEM.*setowner \*S-1-5-32-544' -and $op[1] -match 'd: owner unreadable') "owner check: Administrators / SYSTEM pass, a user SID and an unreadable owner fail ($($op -join ' / '))"
Is (@(Get-OwnerProblems @()).Count -eq 0) 'owner check: nothing to check is fine'
$or = @(Get-OwnerProblems @(@{ Path = 'C:\D\link'; Sid = 'S-1-5-32-544'; Reparse = $true }, @{ Path = 'C:\D\f'; Sid = 'S-1-5-18'; Reparse = $false }))
Is ($or.Count -eq 1 -and $or[0] -match '^C:\\D\\link: a reparse point') "owner check: a reparse point is a problem even when Administrators own it ($($or -join ' / '))"
$me = 'S-1-5-21-9-9-9-1001'
$oe = @(@{ Path = 'C:\D\ba'; Sid = 'S-1-5-32-544' }, @{ Path = 'C:\D\sy'; Sid = 'S-1-5-18' }, @{ Path = 'C:\D\mine'; Sid = $me }, @{ Path = 'C:\D\other'; Sid = 'S-1-5-21-9-9-9-1002' },
        @{ Path = 'C:\D\unread'; Sid = '' }, @{ Path = 'C:\D\mylink'; Sid = $me; Reparse = $true }, $null)
$allw = @('C:\D\ba', 'C:\D\sy', 'C:\D\MINE', 'C:\D\other', 'C:\D\unread', 'C:\D\mylink')
$of = @(Select-OwnerFixes $oe $me $allw @('C:\D'))
Is ($of.Count -eq 1 -and $of[0].Path -eq 'C:\D\mine') "owner fixes: only the kit user's own written entries are re-owned (not BA/SY, a foreign SID, unreadable, a link) ($(@($of | ForEach-Object { $_.Path }) -join ' / '))"
Is (@(Select-OwnerFixes $oe '' $allw).Count -eq 0 -and @(Select-OwnerFixes @() $me $allw).Count -eq 0) 'owner fixes: no user SID or no entries -> nothing'
$ow = @(@{ Path = 'C:\D'; Sid = $me }, @{ Path = 'C:\D\ini'; Sid = $me }, @{ Path = 'C:\D\update'; Sid = $me }, @{ Path = 'C:\D\update\x.exe'; Sid = $me })
$of2 = @(Select-OwnerFixes $ow $me @('C:\D\', 'C:\D\ini') @('C:\D\'))
Is ($of2.Count -eq 1 -and $of2[0].Path -eq 'C:\D\ini') "owner fixes: only listed paths, never a root even when listed ($(@($of2 | ForEach-Object { $_.Path }) -join ' / '))"
Is (@(Select-OwnerFixes $ow $me @()).Count -eq 0) 'owner fixes: nothing written by this restore -> nothing re-owned'
$op2 = @(Get-OwnerProblems $ow @('C:\D'))
Is ($op2.Count -eq 4 -and $op2[0] -match '^C:\\D: the folder ITSELF is owned by .*delete it' -and $op2[2] -match 'update: owner .*not written by this restore') "owner check: a user-owned root is a failure with its own message, unlisted user entries fail ($($op2[0]))"
# uninstall re-creation: what happens to a recorded folder
$rs = 'O:BAG:SYD:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)'
Is ((Get-UnFolderDecision 'data' $false $true 'S-1-5-32-544' $rs $rs) -eq 'skip') 'uninstall folder: did not exist before -> skip'
Is ((Get-UnFolderDecision 'data' $true $false '' '' $rs) -eq 'create') 'uninstall folder: absent -> created with the recorded security'
Is ((Get-UnFolderDecision 'data' $true $true 'S-1-5-32-544' $rs $rs) -eq 'refuse') 'uninstall folder: a data folder that exists again is refused even with the recorded owner and SDDL'
Is ((Get-UnFolderDecision 'data' $true $true $me 'O:S-1-5-21-9-9-9-1001G:x' $rs) -eq 'refuse') 'uninstall folder: a planted data folder (user owner) is refused'
Is ((Get-UnFolderDecision 'pf' $true $true 'S-1-5-32-544' $rs $rs) -eq 'keep') 'uninstall folder: Program Files leftovers with the recorded owner and SDDL are kept'
Is ((Get-UnFolderDecision 'pf' $true $true 'S-1-5-32-544' ($rs + '(A;;FA;;;BU)') $rs) -eq 'refuse' -and (Get-UnFolderDecision 'pf' $true $true $me $rs $rs) -eq 'refuse') 'uninstall folder: Program Files with another SDDL or owner is refused'
$pv = @('\??\C:\Program Files\TurkishDPI\WinDivert64.sys.123.old', '', '\??\C:\Other\x.tmp', '', '\??\C:\ProgramData\TurkishDPI2\y', '\??\C:\ProgramData\TurkishDPI2\z', '!\??\C:\Temp\a', '\??\C:\ProgramData\TurkishDPI\b')
$ph = @(Select-PendingUnder $pv @('C:\Program Files\TurkishDPI', 'C:\ProgramData\TurkishDPI\'))
Is ($ph.Count -eq 2 -and $ph[0] -match 'WinDivert64.sys.123.old -> \(delete\)' -and $ph[1] -match 'C:\\Temp\\a -> C:\\ProgramData\\TurkishDPI\\b') "pending renames: entries under the folders (source or target), not a look-alike folder ($($ph -join ' / '))"
Is (@(Select-PendingUnder @() @('C:\X')).Count -eq 0 -and @(Select-PendingUnder @('\??\c:\program files\turkishdpi', '') @('C:\Program Files\TurkishDPI')).Count -eq 1) 'pending renames: empty list; the folder itself, any case'

# --- e2e_updtest_lib.ps1 (update rehearsal against the test repo; updtest/v3.0 branch only)
$lib = Join-Path $Tools 'e2e_updtest_lib.ps1'
if (Test-Path -LiteralPath $lib) {
    . $lib
    foreach ($s in 'S1', 'S2', 'S3', 'S4', 'S5', 'S6') {
        $p = Get-UpdtestPlan $s
        Is ($p -and (ConvertFrom-Tag $p.To) -gt (ConvertFrom-Tag $p.From) -and @(Get-ScenarioSteps $s).Count -gt 5) "updtest plan $s`: $($p.From) -> $($p.To), steps listed"
    }
    Is ((Get-UpdtestPlan 'S3').Broken -and (Get-UpdtestPlan 'S4').Broken -and -not (Get-UpdtestPlan 'S5').Broken) 'updtest: S3/S4 expect the broken build, S5 not'
    Is ($null -eq (Get-UpdtestPlan 'S9')) 'updtest: unknown scenario gives $null'
    Is ((ConvertFrom-Tag 'v2.98.10') -gt (ConvertFrom-Tag 'v2.98.9')) 'tag compare is numeric (2.98.10 > 2.98.9)'
    Is ($null -eq (ConvertFrom-Tag 'v3.0.0-rc1') -and $null -eq (ConvertFrom-Tag '2.1.0')) 'tag parse: pre-release and missing v refused'
    $sm = Read-SumsText ("{0}  a.zip`r`n{1} *b.zip`nnoise" -f ('ab' * 32), ('CD' * 32))
    Is ($sm['a.zip'] -eq ('AB' * 32) -and $sm['b.zip'] -eq ('CD' * 32) -and $sm.Count -eq 2) 'SHA256SUMS.txt: both forms read, upper case, noise ignored'
    # a release folder with a real zip
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $rel = Join-Path $t 'rel'; $rd = Join-Path $rel 'v9.9.1'; New-Item -ItemType Directory $rd | Out-Null
    $zp = Join-Path $rd 'TurkishDPI-v9.9.1-x64.zip'
    $za = [IO.Compression.ZipFile]::Open($zp, 'Create')
    foreach ($n in 'TurkishDPI.exe', 'WinDivert.dll') { $e = $za.CreateEntry("TurkishDPI-v9.9.1-x64/$n"); $w = New-Object IO.StreamWriter($e.Open()); $w.Write("x$n"); $w.Dispose() }
    $za.Dispose()
    [IO.File]::WriteAllText((Join-Path $rd 'SHA256SUMS.txt'), ((Get-FileSha $zp).ToLower() + "  TurkishDPI-v9.9.1-x64.zip`n"))
    $tr = Test-ReleaseDir $rel 'v9.9.1'
    Is ($tr.Ok) ('release folder: zip matches its sum ' + (@($tr.Problems) -join '; '))
    $pkg = Expand-ReleaseZip $zp (Join-Path $t 'x1')
    Is ((Test-Path (Join-Path $pkg 'TurkishDPI.exe')) -and (Split-Path -Leaf $pkg) -ceq 'TurkishDPI-v9.9.1-x64') 'zip extracted into its one top folder (names with capital I under any culture)'
    [IO.File]::WriteAllText((Join-Path $rd 'SHA256SUMS.txt'), (('0' * 64) + "  TurkishDPI-v9.9.1-x64.zip`n"))
    Is (-not (Test-ReleaseDir $rel 'v9.9.1').Ok) 'release folder: a wrong sum is refused'
    Is (-not (Test-ReleaseDir $rel 'v9.9.2').Ok) 'release folder: a missing tag folder is refused'
    foreach ($bad in @('TurkishDPI-x/../evil.exe', 'a/b/c.exe', '../x.exe', 'C:/x.exe')) {
        $zb = Join-Path $t ('bad-' + [guid]::NewGuid().ToString('N').Substring(0, 6) + '.zip')
        $za = [IO.Compression.ZipFile]::Open($zb, 'Create'); $e = $za.CreateEntry($bad); $w = New-Object IO.StreamWriter($e.Open()); $w.Write('x'); $w.Dispose(); $za.Dispose()
        $threw = $false; try { [void](Expand-ReleaseZip $zb (Join-Path $t ('xb-' + [guid]::NewGuid().ToString('N').Substring(0, 6)))) } catch { $threw = $true }
        Is $threw "zip entry '$bad' refused"
    }
    # what an exe names: test repo (UTF-16 and ASCII), the real repo, the broken marker
    $fx = Join-Path $t 'fake.exe'
    $bytes = [Text.Encoding]::Unicode.GetBytes('x/repos/farmex441-temp/TurkishDPI-updtest/releases/latest') + [Text.Encoding]::ASCII.GetBytes('/farmex441-temp/TurkishDPI-updtest/releases/download')
    [IO.File]::WriteAllBytes($fx, [byte[]]$bytes)
    $fa = Get-ExeRepoFacts $fx
    Is ($fa.Updtest -eq 2 -and $fa.Real -eq 0 -and -not $fa.Broken) "exe facts: test repo twice, real repo never ($($fa.Updtest)/$($fa.Real))"
    $bytes2 = $bytes + [Text.Encoding]::Unicode.GetBytes('https://github.com/farmex441-temp/TurkishDPI/releases/latest') + [Text.Encoding]::ASCII.GetBytes('TEST ONLY: broken update-test build (mode %d)')
    [IO.File]::WriteAllBytes($fx, [byte[]]$bytes2)
    $fa = Get-ExeRepoFacts $fx
    Is ($fa.Updtest -eq 2 -and $fa.Real -eq 1 -and $fa.Broken) "exe facts: a real-repo address is found, the broken marker too ($($fa.Updtest)/$($fa.Real)/$($fa.Broken))"
    $ns = @(Get-NetSections "[TurkishDPI]`r`nA=1`r`n[net_0a1b2c3d4e5f]`r`nbt=1`r`n [net_ff]`r`n[netx]")
    Is ($ns.Count -eq 2 -and $ns[0] -eq 'net_0a1b2c3d4e5f') 'ini: [net_*] sections found'
    # rehearsal restore helpers of e2e_common.ps1 (stage folder pointed at a temp folder)
    Is ((Test-DataRel 'sub\x.txt') -and -not (Test-DataRel 'TurkishDPI.ini') -and -not (Test-DataRel 'TurkishDPI.log.1') -and -not (Test-DataRel 'update\staged.txt') -and -not (Test-DataRel '..\x') -and -not (Test-DataRel 'C:\x')) 'data files: ini, logs, stage folder and odd paths are excluded'
    $oldStage = $script:StageDir
    $script:StageDir = Join-Path $t 'stage'
    Is ((Clear-StageVerified 2) -eq '') 'stage: an absent folder counts as empty'
    New-Item -ItemType Directory -Force $script:StageDir | Out-Null
    'x' | Set-Content (Join-Path $script:StageDir 'staged.txt'); 'y' | Set-Content (Join-Path $script:StageDir 'journal.txt')
    (Get-Item (Join-Path $script:StageDir 'journal.txt')).Attributes = 'ReadOnly'
    Is (((Clear-StageVerified 2) -eq '') -and @(Get-ChildItem -LiteralPath $script:StageDir -Force).Count -eq 0) 'stage: files (read-only too) are deleted and the folder verified empty'
    New-Item -ItemType Directory -Force (Join-Path $script:StageDir 'sub') | Out-Null
    $why = Clear-StageVerified 2
    Is ($why -match 'not empty after 2 attempts' -and $why -match 'sub') "stage: what cannot be removed is reported, never ignored ($why)"
    Remove-Item -Recurse -Force $script:StageDir
    $script:StageDir = $oldStage
    # e2e_updtest_all.ps1: phase table, selection, API answers, decisions
    $seq = @(Get-UpdtestSequence)
    Is ((($seq | ForEach-Object { "$($_.Id)=$($_.Phase)/$($_.Latest)" }) -join ' ') -eq 'S1=A/v2.98.0 S2=A/v2.98.0 S3=B/v2.98.1 S4=B/v2.98.1 S5=C/v2.98.2 S6=C/v2.98.2 S6b=C/v2.98.2') 'all: phase table A S1 S2 / B S3 S4 / C S5 S6 S6b'
    $s6b = @($seq | Where-Object { $_.Id -eq 'S6b' })[0]
    Is (($s6b.Args -join ' ') -eq '-From v2.98.0' -and $s6b.Scenario -eq 'S6') 'all: S6b is S6 -From v2.98.0'
    Is (((@(Select-UpdtestRuns $seq @() '') | ForEach-Object { $_.Id }) -join ',') -eq 'S1,S2,S3,S4,S5,S6,S6b') 'all: no selection = the whole sequence'
    Is (((@(Select-UpdtestRuns $seq @('S6', 'S1') '') | ForEach-Object { $_.Id }) -join ',') -eq 'S1,S6') 'all: -Scenarios keeps the sequence order'
    Is (((@(Select-UpdtestRuns $seq @() 'S4') | ForEach-Object { $_.Id }) -join ',') -eq 'S4,S5,S6,S6b') 'all: -StartAt S4 resumes there'
    $thrown = 0
    foreach ($bad in @(@(@('S9'), ''), @(@('S1', 'S2'), 'S5'), @(@(), 'S7'))) { try { [void](Select-UpdtestRuns $seq $bad[0] $bad[1]) } catch { $thrown++ } }
    Is ($thrown -eq 3) 'all: unknown id, -StartAt outside the selection and an unknown -StartAt are refused'
    $ok = ConvertFrom-LatestAnswer 200 '{"tag_name":"v2.98.1","name":"x"}' '57' '1765000000'
    Is ($ok.Ok -and $ok.Tag -eq 'v2.98.1' -and $ok.Remaining -eq 57 -and $ok.Reset -eq 1765000000) 'api: 200 with tag_name parsed, quota headers read'
    $rl = ConvertFrom-LatestAnswer 403 '{"message":"API rate limit exceeded for <ip>. (But here''s the good news...)","documentation_url":"x"}' '0' '1765000000'
    Is (-not $rl.Ok -and $rl.Kind -eq 'ratelimit') 'api: 403 rate limit body -> ratelimit, not ok'
    Is ((ConvertFrom-LatestAnswer 429 '' '0' '').Kind -eq 'ratelimit') 'api: 429 with no quota left -> ratelimit'
    $nf = ConvertFrom-LatestAnswer 404 '{"message":"Not Found"}'
    Is (-not $nf.Ok -and $nf.Kind -eq 'error' -and $nf.Why -match '404.*Not Found') 'api: 404 Not Found -> error'
    Is (-not (ConvertFrom-LatestAnswer 200 '<html>oops</html>').Ok) 'api: 200 with an HTML body -> not ok'
    Is (-not (ConvertFrom-LatestAnswer 200 '{"tag_name":"latest"}').Ok -and -not (ConvertFrom-LatestAnswer 200 '{"name":"v2.98.1"}').Ok) 'api: odd or missing tag_name -> not ok'
    Is (-not (ConvertFrom-LatestAnswer 0 'The remote name could not be resolved').Ok) 'api: network error -> not ok'
    Is ((Get-TagDecision $ok 'v2.98.1') -eq 'reached' -and (Get-TagDecision $ok 'v2.98.2') -eq 'other' -and (Get-TagDecision $ok 'V2.98.1') -eq 'other') 'decision: exact tag reached, another tag waits (case-sensitive)'
    Is ((Get-TagDecision $rl 'v2.98.1') -eq 'retry' -and (Get-TagDecision $nf 'v2.98.1') -eq 'retry' -and (Get-TagDecision $null 'v2.98.1') -eq 'retry') 'decision: errors and rate limits never count as reached'
    Is ((Get-TagDecision (ConvertFrom-LatestAnswer 200 '{"tag_name":"v2.98.1"}' '3' '') 'v2.98.1' 10) -eq 'low-quota') 'decision: right tag but too few API requests left -> low-quota'
    Is ((Get-TagDecision (ConvertFrom-LatestAnswer 200 '{"tag_name":"v2.98.1"}') 'v2.98.1' 10) -eq 'reached') 'decision: no quota header -> reached'
    Is ((Get-PollDelay $ok 1764999000 10 20) -eq 20 -and (Get-PollDelay $rl 1764999000 10 20) -eq 1005 -and (Get-PollDelay $nf 0 10 20) -eq 20) 'poll delay: 20 s normally, until the reset when the quota is used up'
    # review round: ETag/304, flip line, exit-2 classification, %TEMP% paths
    $u1 = ConvertFrom-LatestAnswer 304 '' '40' '' $ok
    Is ($u1.Ok -and $u1.Kind -eq 'unchanged' -and $u1.Tag -eq 'v2.98.1' -and $u1.Remaining -eq 40) '304: unchanged = the last parsed tag'
    Is ((Get-TagDecision $u1 'v2.98.1') -eq 'reached' -and (Get-TagDecision $u1 'v2.98.2') -eq 'other') '304: reached only when the last tag is the wanted one'
    Is (-not (ConvertFrom-LatestAnswer 304 '' '' '' $null).Ok -and -not (ConvertFrom-LatestAnswer 304 '' '' '' $nf).Ok) '304 without an earlier usable answer: not ok (retry)'
    Is ((Get-TagDecision (ConvertFrom-LatestAnswer 304 '' '' '' $null) 'v2.98.1') -eq 'retry') '304 without an earlier answer never counts as reached'
    Is ((Get-FlipLine 'running' 'S3') -eq 'state=running scenario=S3 flip=NO (wait for state=waiting)') 'flip line: running says flip=NO'
    Is ((Get-FlipLine 'waiting' '' 'v2.98.1') -eq 'state=waiting want=v2.98.1 flip=YES') 'flip line: waiting says flip=YES'
    Is (@('settling', 'lowquota', 'finished', 'dry-run' | Where-Object { (Get-FlipLine $_ '' 'v2.98.1') -notmatch 'flip=NO' }).Count -eq 0) 'flip line: settling, low quota, finished, dry run say flip=NO'
    $jPass = '{"steps":[{"name":"S1","status":"PASS"},{"name":"restore","status":"PASS"}]}'
    $jFail = '{"steps":[{"name":"S1","status":"FAIL"},{"name":"restore","status":"FAIL"}]}'
    Is ((Get-ScenarioOutcome 0 $jPass).Kind -eq 'pass') 'outcome: exit 0 + restore PASS = pass'
    Is ((Get-ScenarioOutcome 2 '').Kind -eq 'refused' -and (Get-ScenarioOutcome 2 $null).Kind -eq 'refused' -and (Get-ScenarioOutcome 2 "  `r`n").Kind -eq 'refused') 'outcome: exit 2 with an empty/absent .json = refused before touching anything'
    Is ((Get-ScenarioOutcome 2 $jFail).Kind -eq 'fail' -and (Get-ScenarioOutcome 2 $jFail).Restore -eq 'FAIL') 'outcome: exit 2 with a .json = fail (restore status kept)'
    Is ((Get-ScenarioOutcome 1 '').Kind -eq 'fail' -and (Get-ScenarioOutcome 0 '').Kind -eq 'fail' -and (Get-ScenarioOutcome 0 '{x').Kind -eq 'fail' -and (Get-ScenarioOutcome 1 $jPass).Kind -eq 'fail') 'outcome: exit 1, exit 0 without/with a broken .json, exit 1 with restore PASS = fail'
    Is ((Get-ScenarioOutcome 0 '{"steps":[{"name":"S1","status":"PASS"}]}').Restore -eq 'no restore step') 'outcome: no restore step reported'
    Is ((Test-KeepGoing $true 1 'PASS') -and -not (Test-KeepGoing $false 1 'PASS')) 'keep going: only with the switch, exit 1 and restore PASS'
    Is (-not (Test-KeepGoing $true 2 'PASS') -and -not (Test-KeepGoing $true 1 'FAIL') -and -not (Test-KeepGoing $true 1 'no .json') -and -not (Test-KeepGoing $true 1 'unreadable .json') -and -not (Test-KeepGoing $true 1 'no restore step') -and -not (Test-KeepGoing $true 0 'PASS')) 'keep going: never after exit 2, an unconfirmed restore, or exit 0 (nothing to continue from)'
    Is ((Get-ScenarioOutcome 1 $jPass).Restore -eq 'PASS' -and (Test-KeepGoing $true 1 (Get-ScenarioOutcome 1 $jPass).Restore)) 'keep going: fed by the outcome the wrapper reads (exit 1 + restore PASS)'
    $cm1 = Compare-ShaResult 'ABCDEF0123456789AABBCCDD' 'abcdef0123456789aabbccdd'
    $cm2 = Compare-ShaResult 'ABCDEF0123456789AABBCCDD' '0000000000000000AABBCCDD'
    $cm3 = Compare-ShaResult $null 'ABCD' 'The process cannot access the file'
    Is ($cm1.Ok -and -not $cm1.Unreadable) 'sha compare: same hash, case-insensitive'
    Is (-not $cm2.Ok -and -not $cm2.Unreadable -and $cm2.Text -match 'different hash: got ABCDEF0123456789 expected 0000000000000000') ('sha compare: different hash shows the first 16 hex of both: ' + $cm2.Text)
    Is (-not $cm3.Ok -and $cm3.Unreadable -and $cm3.Text -match 'could not be read: The process cannot access') ('sha compare: unreadable is not "different": ' + $cm3.Text)
    # the S3 situation: a handle with DELETE access and share Read only (the app's lock after a rollback)
    $lf = [IO.Path]::GetTempFileName()
    [IO.File]::WriteAllBytes($lf, [byte[]](1..50))
    $want = (Get-FileHash -Algorithm SHA256 -LiteralPath $lf).Hash
    $holder = New-Object IO.FileStream($lf, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read, 4096, [IO.FileOptions]::DeleteOnClose)
    $viaHash = Get-FileSha $lf
    $viaEx = Get-FileShaEx $lf
    $holder.Dispose()
    Is ($viaHash -eq $null) 'documented trap: Get-FileSha cannot read a file held with DELETE access and share Read'
    Is ($viaEx.Sha -eq $want -and -not $viaEx.Error) 'Get-FileShaEx reads it (FileShare ReadWrite+Delete) and gets the right hash'
    $miss = Get-FileShaEx (Join-Path ([IO.Path]::GetTempPath()) ('no-such-' + [guid]::NewGuid().ToString('N')))
    Is (-not $miss.Sha -and $miss.Error) ('Get-FileShaEx on a missing file returns an error text: ' + $miss.Error)
    Remove-Item -LiteralPath $lf -Force -ErrorAction SilentlyContinue
    Is ((Format-TempPath 'C:\Users\x\AppData\Local\Temp\TurkishDPI-e2e-results\a.txt' 'C:\Users\x\AppData\Local\Temp\') -eq '%TEMP%\TurkishDPI-e2e-results\a.txt') 'temp path: shown as %TEMP%\...'
    Is ((Format-TempPath 'C:\ProgramData\TurkishDPI-e2e\out' 'C:\Users\x\AppData\Local\Temp') -eq 'C:\ProgramData\TurkishDPI-e2e\out' -and (Format-TempPath 'C:\Users\x\AppData\Local\Temp2\a' 'C:\Users\x\AppData\Local\Temp') -eq 'C:\Users\x\AppData\Local\Temp2\a') 'temp path: other paths (and a look-alike prefix) unchanged'
} else { 'note: e2e_updtest_lib.ps1 not present (not the updtest branch)' }

# --- window lookup: a titled window must be found by class alone (PowerShell turns $null into "" for a
# string P/Invoke parameter, which only matches EMPTY titles - the S1 failure); needs a desktop
$savedClass = $script:WinClass
$script:WinClass = 'Progman'   # title "Program Manager"
if ([E2E.U]::FindWindowW('Progman', 'Program Manager') -ne [IntPtr]::Zero) {
    Is ((Find-MainWindow) -ne [IntPtr]::Zero) 'window lookup by class finds a window that has a title'
    Is ([E2E.U]::FindWindowW('Progman', $null) -eq [IntPtr]::Zero) 'documented trap: a plain $null title finds nothing'
} else { 'note: no desktop window here, window lookup test skipped' }
$script:WinClass = $savedClass
$diagOut = @(Write-WindowDiag $PID 'self test' 6>&1 | ForEach-Object { "$_" })
Is (($diagOut -join "`n") -match 'window diagnostics \(self test\): pid \d+ alive=True') 'window diagnostics run and name the process'

(Get-Item $t).Attributes = 'Directory'
cmd /c "rmdir `"$j`"" | Out-Null
Remove-Item $t -Recurse -Force
"failures: $fail"
exit $(if ($fail) { 1 } else { 0 })
