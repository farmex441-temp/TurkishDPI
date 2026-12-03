# Builds the fuzz harnesses with MSVC (AddressSanitizer) and either replays the
# seed corpus or fuzzes with libFuzzer for a bounded time. Used by the CI job
# "fuzz-windows" and as the local recipe (Visual Studio with the ASan and
# "fuzzer" components; needs Python 3 only for make_corpus.py).
#
#   pwsh tests/fuzz/run-windows.ps1 -Mode replay                 # every target, the seed corpus
#   pwsh tests/fuzz/run-windows.ps1 -Mode fuzz -Seconds 60       # targets marked "windows"
#   pwsh tests/fuzz/run-windows.ps1 -Mode fuzz -Seconds 30 -Where all -Only fuzz_desync
#
# -Where windows (default): only the targets whose table entry says "windows"
# (dns.c and exclude.c include the Windows headers); "all": every target.
# Output goes to build/fuzz-win (crash reproducers in build/fuzz-win/artifacts).
# Exit code 0: nothing crashed, no invariant failed.
param(
    [ValidateSet('replay', 'fuzz')][string]$Mode = 'replay',
    [int]$Seconds = 60,
    [ValidateSet('windows', 'all')][string]$Where = 'windows',
    [string[]]$Only = @(),
    [string]$Corpus = ''
)
$ErrorActionPreference = 'Stop'
$Seconds = [Math]::Min(180, [Math]::Max(10, $Seconds))   # bounded: a manual run cannot exceed the job timeout
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })   # -File passes "a,b" as one string
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$out = Join-Path $repo 'build\fuzz-win'
$art = Join-Path $out 'artifacts'
New-Item -ItemType Directory -Force $out, $art | Out-Null
if (-not $Corpus) {
    $Corpus = Join-Path $out 'corpus'
    $py = $null
    foreach ($c in 'python', 'python3', 'py') {
        try { & $c -I -c 'import sys' 2>$null; if ($LASTEXITCODE -eq 0) { $py = $c; break } } catch { }
    }
    if (-not $py) { throw 'Python 3 not found (needed for make_corpus.py)' }
    & $py -I (Join-Path $PSScriptRoot 'make_corpus.py') $Corpus | Out-Host
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsdir = & $vswhere -latest -property installationPath
if (-not $vsdir) { throw 'no Visual Studio found' }
$vcvars = Join-Path $vsdir 'VC\Auxiliary\Build\vcvars64.bat'

$common = '/nologo /W3 /std:c17 /experimental:c11atomics /utf-8 /D_CRT_SECURE_NO_WARNINGS /D_WIN32_WINNT=0x0601 /DWINVER=0x0601 /Dssize_t=intptr_t /Zi /MD /fsanitize=address'
$failed = 0
foreach ($line in Get-Content (Join-Path $PSScriptRoot 'targets.txt')) {
    if ($line -match '^\s*(#|$)') { continue }
    $f = $line.Split('|')
    $name = $f[0]; $srcs = $f[1]; $flags = $f[2]; $tw = $f[3]; $maxlen = $f[4]; $share = [int]$f[5]; $dictfile = if ($f.Count -gt 6) { $f[6] } else { '' }
    if ($Only.Count -and ($Only -notcontains $name)) { continue }
    if ($Mode -eq 'fuzz' -and $Where -eq 'windows' -and $tw -ne 'windows') { continue }
    $files = ($srcs.Split(' ') | ForEach-Object { '"' + (Join-Path $repo $_) + '"' }) -join ' '
    $inc = ($flags.Split(' ') | Where-Object { $_ } | ForEach-Object { if ($_ -match '^-I(.+)') { '/I"' + (Join-Path $repo $Matches[1]) + '"' } else { $_ } }) -join ' '
    $inc += ' /I"' + (Join-Path $repo 'tests\fuzz') + '"'
    $exe = Join-Path $out "$name-$Mode.exe"
    $objdir = Join-Path $out "obj-$name-$Mode"
    New-Item -ItemType Directory -Force $objdir | Out-Null
    if ($Mode -eq 'replay') { $files += ' "' + (Join-Path $PSScriptRoot 'replay.c') + '"'; $fz = '' } else { $fz = '/fsanitize=fuzzer' }
    $bat = Join-Path $out "build-$name.cmd"
    $blog = Join-Path $out "build-$name.log"
    "@echo off`r`ncall `"$vcvars`" >nul 2>&1 || exit /b 1`r`ncl $common $fz $inc $files /Fo`"$objdir\\`" /Fd`"$objdir\\`" /Fe`"$exe`" /link ws2_32.lib > `"$blog`" 2>&1" | Set-Content -Encoding ascii $bat
    Write-Host "== build $name ($Mode)"
    & cmd /c "`"$bat`""
    $bcode = $LASTEXITCODE
    Get-Content $blog | Where-Object { $_ -match 'error|warning C4[0-9]{3}|fatal' } | ForEach-Object { "    $_" }
    if ($bcode -ne 0 -or -not (Test-Path $exe)) { Write-Host "::error::$name failed to build"; $failed++; continue }

    $seeds = Join-Path $Corpus $name
    $run = Join-Path $out "run-$name"
    New-Item -ItemType Directory -Force $run | Out-Null
    $log = Join-Path $out "$name-$Mode.log"
    # run inside the VS environment: the ASan runtime DLL is found through PATH
    if ($Mode -eq 'replay') {
        $cmd = "cd /d `"$run`" && `"$exe`" `"$seeds`""
    } else {
        $work = Join-Path $out "work-$name"
        New-Item -ItemType Directory -Force $work | Out-Null
        $cmd = "cd /d `"$run`" && `"$exe`" -max_total_time=$([Math]::Max(5, [int]($Seconds * $share / 100))) -max_len=$maxlen $(if ($dictfile) { '-dict="' + (Join-Path $PSScriptRoot ('dict\' + $dictfile)) + '"' }) -print_final_stats=1 -artifact_prefix=`"$art\$name-`" `"$work`" `"$seeds`""
    }
    "@echo off`r`ncall `"$vcvars`" >nul 2>&1 || exit /b 1`r`n$cmd > `"$log`" 2>&1" | Set-Content -Encoding ascii (Join-Path $out "run-$name.cmd")
    Write-Host "== run $name ($Mode$(if ($Mode -eq 'fuzz') { ", $Seconds s" }))"
    $sw = [Diagnostics.Stopwatch]::StartNew()
    & cmd /c "`"$(Join-Path $out "run-$name.cmd")`"" 
    $code = $LASTEXITCODE
    $sw.Stop()
    Get-Content $log | Where-Object { $_ -match 'replay:|failing input|stat::(number_of_executed_units|average_exec_per_sec|peak_rss_mb)|Done [0-9]+ runs|ERROR|SUMMARY|FUZZ_CHECK|crash-|Test unit written' } | ForEach-Object { "    $_" }
    if ($code -ne 0) { Write-Host "::error::$name exit code $code (log: $log)"; $failed++ }
    else { Write-Host ("  ok $name {0:N1} s" -f $sw.Elapsed.TotalSeconds) }
}
if ($failed) { Write-Host "RESULT: $failed target(s) failed"; exit 1 }
Write-Host 'RESULT: all good'
