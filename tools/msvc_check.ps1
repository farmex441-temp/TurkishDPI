<#
.SYNOPSIS
  Compiles every source file and runs all unit tests under AddressSanitizer
  with the Microsoft C compiler (no MinGW needed, no admin needed).

.DESCRIPTION
  1. "compile": cl /c over src\app, src\engine and src\engine\core
     (catches syntax and type errors MSVC sees but clang/GCC do not).
  2. "tests": builds each unit test with /fsanitize=address and runs it.

  The test list is NOT duplicated here: it is parsed from the TESTS table of
  .github\scripts\build-tests.sh (lines name|sources|flags|libs, with $CORE
  expanded). The old "/* MSVC: ... */" first-line comments of the test sources are
  not read any more: every test is in the table. Every cl / test run has a time limit
  (compile 300 s, test 120 s); a hung test is killed and reported as a failure.

  Prerequisites: Visual Studio (or Build Tools) with the C++ x64 tools; it is
  found with vswhere (Installer folder under Program Files (x86)), no path is
  hard-coded.

  Changes on the machine: only writes into <repo>\build\msvc (git-ignored).
  Nothing is installed, no setting is touched.

.PARAMETER Repo
  Checkout to check (default: the repo this script lives in).
.PARAMETER Only
  'compile' or 'tests' (default: both).
.PARAMETER Test
  Run only the named test (e.g. dns_test).
.PARAMETER OutDir
  Output folder (default <repo>\build\msvc).

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File tools\msvc_check.ps1
  powershell -NoProfile -ExecutionPolicy Bypass -File tools\msvc_check.ps1 -Only tests -Test dns_test

  Exit code 0 = everything compiled and every test passed, 1 = something failed,
  2 = Visual Studio not found or the test table could not be read.
#>
param(
    [string]$Repo = '',
    [ValidateSet('', 'compile', 'tests')][string]$Only = '',
    [string]$Test = '',
    [string]$OutDir = ''
)
$ErrorActionPreference = 'Continue'
if (-not $Repo) { $Repo = Split-Path -Parent $PSScriptRoot }
$Repo = (Resolve-Path $Repo).Path
if (-not $OutDir) { $OutDir = Join-Path $Repo 'build\msvc' }
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path

# ---------- find Visual Studio ----------
function Find-VcVars {
    $pf86 = ${env:ProgramFiles(x86)}
    $vswhere = $null
    if ($pf86) { $vswhere = Join-Path $pf86 'Microsoft Visual Studio\Installer\vswhere.exe' }
    if (-not $vswhere -or -not (Test-Path $vswhere)) {
        $cmd = Get-Command vswhere.exe -ErrorAction SilentlyContinue
        if ($cmd) { $vswhere = $cmd.Source } else { return $null }
    }
    $root = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1
    if (-not $root) { return $null }
    $bat = Join-Path $root 'VC\Auxiliary\Build\vcvars64.bat'
    if (Test-Path $bat) { return $bat }
    return $null
}
$vcvars = Find-VcVars
if (-not $vcvars) {
    Write-Output 'ERROR: Visual Studio with the C++ x64 tools was not found (vswhere).'
    exit 2
}
Write-Output "== Visual Studio environment: $vcvars"
# import the build environment of vcvars64.bat into this process
$envDump = & cmd.exe /c "`"$vcvars`" >nul 2>&1 && set"
foreach ($line in $envDump) {
    $i = $line.IndexOf('=')
    if ($i -gt 0) { Set-Item -Path ("env:" + $line.Substring(0, $i)) -Value $line.Substring($i + 1) }
}
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    Write-Output 'ERROR: cl.exe not found after running vcvars64.bat.'
    exit 2
}
Write-Output ("   " + ((& cl.exe 2>&1 | Select-Object -First 1) -join ' '))

# same flags as the earlier ad-hoc script
$common = @('/nologo', '/W3', '/std:c17', '/experimental:c11atomics', '/utf-8', '/D_CRT_SECURE_NO_WARNINGS',
            '/D_WIN32_WINNT=0x0601', '/DWINVER=0x0601', '/Dssize_t=intptr_t')

$script:fail = 0
# runs a native command in $Repo, shows only the lines that matter, counts failures
function Join-Arg([string[]]$a) { return (($a | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' ') }
# runs a native command in $Repo with a time limit (a hung test is killed and counts as a failure),
# shows only the lines that matter, counts failures
function Invoke-Step($what, $exe, $argList, [int]$TimeoutSec = 120) {
    $so = Join-Path $OutDir 'step.out'; $se = Join-Path $OutDir 'step.err'
    Remove-Item -LiteralPath $so, $se -ErrorAction SilentlyContinue
    $sp = @{ FilePath = $exe; WorkingDirectory = $Repo; NoNewWindow = $true; PassThru = $true; RedirectStandardOutput = $so; RedirectStandardError = $se }
    if ($argList -and $argList.Count -gt 0) { $sp.ArgumentList = (Join-Arg $argList) }
    $p = Start-Process @sp
    $null = $p.Handle
    $code = 0
    if (-not $p.WaitForExit($TimeoutSec * 1000)) { try { $p.Kill() } catch { }; $code = -9999 } else { $code = $p.ExitCode }
    $r = @()
    foreach ($f in $so, $se) { if (Test-Path -LiteralPath $f) { $r += Get-Content -LiteralPath $f -Encoding UTF8 } }   # cl writes in the console with /utf-8 (set in the flags) in UTF-8
    $r | ForEach-Object { "$_" } | Where-Object { $_ -match 'error|warning|FAIL|failures|passed|PASSED|AddressSanitizer|SUMMARY' } | ForEach-Object { "    $_" }
    if ($code -eq -9999) { "  !! $what TIMED OUT after $TimeoutSec s"; $script:fail++ }
    elseif ($code -ne 0) { "  !! $what FAILED (exit $code)"; $script:fail++ }
    else { "  ok $what" }
}
function Fix-Flag($f) {
    if ($f -match '^-I(.+)$') { return '/I' + $Matches[1] }
    if ($f -match '^-D(.+)$') { return '/D' + $Matches[1] }
    return $null
}

# ---------- 1. compile everything ----------
if ($Only -ne 'tests') {
    '== compile all sources (cl /c)'
    $objDir = Join-Path $OutDir 'obj'
    New-Item -ItemType Directory -Force $objDir | Out-Null
    $src = @()
    foreach ($d in 'src\app', 'src\engine', 'src\engine\core') {
        $src += Get-ChildItem (Join-Path $Repo "$d\*.c") | ForEach-Object { $_.FullName.Substring($Repo.Length + 1) }
    }
    $a = @('/c') + $common + @('/DWINDIVERTEXPORT=extern', '/Ithird_party\WinDivert\include', '/Isrc\engine', '/Isrc\app', "/Fo$objDir/") + $src
    Invoke-Step 'compile' 'cl.exe' $a 300
}

# ---------- 2. unit tests under ASan ----------
if ($Only -ne 'compile') {
    '== unit tests (ASan), list from .github\scripts\build-tests.sh'
    $bt = Join-Path $Repo '.github\scripts\build-tests.sh'
    if (-not (Test-Path $bt)) { Write-Output "ERROR: $bt not found"; exit 2 }
    $txt = (Get-Content $bt -Raw) -replace "`r", ''
    $core = ''
    if ($txt -match '(?m)^CORE="([^"]*)"') { $core = $Matches[1] }
    if ($txt -notmatch '(?s)\nTESTS="\n(.*?)\n"') { Write-Output 'ERROR: no TESTS table in build-tests.sh'; exit 2 }
    $table = $Matches[1].Replace('$CORE', $core)
    $tests = [ordered]@{}
    foreach ($line in ($table -split "`n")) {
        if (-not $line.Trim()) { continue }
        $p = $line.Split('|')
        if ($p.Count -lt 3) { Write-Output "ERROR: bad TESTS line: $line"; exit 2 }
        $flags = @()
        foreach ($f in ($p[2].Trim() -split '\s+' | Where-Object { $_ })) {
            $x = Fix-Flag $f
            if ($x) { $flags += $x } else { "   note: flag '$f' of $($p[0]) ignored for MSVC" }
        }
        $libs = @()
        if ($p.Count -ge 4 -and $p[3].Trim()) { $l = $p[3].Trim() } else { $l = '-lws2_32' }
        if ($l -ne '-') { foreach ($x in ($l -split '\s+' | Where-Object { $_ })) { if ($x -match '^-l(.+)$') { $libs += $Matches[1] + '.lib' } } }
        $tests[$p[0]] = @{ Args = ($flags + ($p[1].Trim() -split '\s+' | Where-Object { $_ })); Libs = $libs }
    }
    foreach ($n in $tests.Keys) {
        if ($Test -and $n -ne $Test) { continue }
        $exe = Join-Path $OutDir "$n.exe"
        Remove-Item $exe -ErrorAction SilentlyContinue
        $od = Join-Path $OutDir "obj_$n"
        New-Item -ItemType Directory -Force $od | Out-Null
        $a = $common + @('/fsanitize=address', '/Zi', '/MD', "/Fo$od/", "/Fd$OutDir\$n.pdb", "/Fe$exe") + $tests[$n].Args + @('/link') + $tests[$n].Libs
        Invoke-Step "build $n" 'cl.exe' $a 300
        if (Test-Path $exe) { Invoke-Step "run $n" $exe @() }
    }
    if ($Test -and -not $tests.Contains($Test)) { Write-Output "ERROR: no test named $Test"; exit 2 }
}
if ($script:fail) { "RESULT: $($script:fail) step(s) failed"; exit 1 } else { 'RESULT: all good'; exit 0 }
