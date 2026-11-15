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

(Get-Item $t).Attributes = 'Directory'
cmd /c "rmdir `"$j`"" | Out-Null
Remove-Item $t -Recurse -Force
"failures: $fail"
exit $(if ($fail) { 1 } else { 0 })
