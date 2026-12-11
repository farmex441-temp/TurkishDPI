<#
  Pure helpers of tools\e2e_v30.ps1 (dot-sourced; no admin, no system state, no network). Tested by
  tools\e2e_helpers_test.ps1. Names differ from e2e_updtest_lib.ps1 on purpose (both may be loaded).

  Published-files mode (-Published <folder>): the folder holds what a GitHub release offers -
  TurkishDPI-<tag>-x64.zip, TurkishDPI-<tag>-x86.zip and SHA256SUMS.txt (the CI format "<hex>  <name>").
#>

# SHA256SUMS.txt text -> @{ Map = @{ <name> = <UPPER hex> }; Problems = @() } ("*name" allowed; a name
# listed twice with different sums is a problem, never silently resolved)
function Read-PubSums([string]$Text) {
    $r = @{ Map = @{}; Problems = @() }
    foreach ($l in ($Text -split "`r?`n")) {
        if (-not $l.Trim()) { continue }
        if ($l -cnotmatch '^([0-9a-fA-F]{64}) [ *]?(\S.*)$') { $r.Problems += "SHA256SUMS.txt: unreadable line '$l'"; continue }
        $n = $Matches[2].Trim(); $h = $Matches[1].ToUpperInvariant()
        if ($r.Map.ContainsKey($n) -and $r.Map[$n] -ne $h) { $r.Problems += "SHA256SUMS.txt lists $n twice with different sums" }
        $r.Map[$n] = $h
    }
    return $r
}

# 'v3.0.0' / 'v3.0.0-rc2' -> '3.0.0' (the suffix after '-' is ignored, as by CI's tag guard); $null otherwise
function Get-PubTagVersion([string]$Tag) {
    if ($Tag -cnotmatch '^v(\d{1,5})\.(\d{1,5})\.(\d{1,5})(-[A-Za-z0-9.]+)?$') { return $null }
    return ('{0}.{1}.{2}' -f [int]$Matches[1], [int]$Matches[2], [int]$Matches[3])
}

# a FileVersion string -> 'X.Y.Z' ('3.0.0' and '3.0.0.0' both give '3.0.0'); $null for anything else,
# including a fourth part other than 0 (the exe's version resource has exactly three numbers + 0)
function ConvertTo-Ver3([string]$FileVersion) {
    if (-not $FileVersion) { return $null }
    if ($FileVersion.Trim() -cnotmatch '^(\d{1,5})\.(\d{1,5})\.(\d{1,5})(\.0+)?$') { return $null }
    return ('{0}.{1}.{2}' -f [int]$Matches[1], [int]$Matches[2], [int]$Matches[3])
}

# The published folder: exactly one tag with both zips, SHA256SUMS.txt listing both with matching sums.
# Returns @{ Ok; Problems; Notes; Tag; Version; Zips = @{ x64; x86 }; ZipSha = @{ x64; x86 }; Sums }.
function Find-PublishedSet([string]$Dir) {
    $r = @{ Ok = $false; Problems = @(); Notes = @(); Tag = $null; Version = $null; Zips = @{}; ZipSha = @{}; Sums = $null }
    if (-not $Dir -or -not (Test-Path -LiteralPath $Dir -PathType Container)) { $r.Problems += "-Published: folder '$Dir' not found"; return $r }
    $files = @(Get-ChildItem -LiteralPath $Dir -File -Force -ErrorAction SilentlyContinue)
    $tags = @{}
    foreach ($f in $files) {
        if ($f.Name -cmatch '^TurkishDPI-(v\d{1,5}\.\d{1,5}\.\d{1,5}(?:-[A-Za-z0-9.]+)?)-(x64|x86)\.zip$') {
            if (-not $tags.ContainsKey($Matches[1])) { $tags[$Matches[1]] = @{} }
            $tags[$Matches[1]][$Matches[2]] = $f.FullName
        } elseif ($f.Name -ne 'SHA256SUMS.txt') { $r.Notes += "-Published: $($f.Name) is not used" }
    }
    if ($tags.Count -ne 1) { $r.Problems += "-Published: expected the zips of exactly one tag, found $($tags.Count) ($(@($tags.Keys) -join ', '))"; return $r }
    $r.Tag = @($tags.Keys)[0]
    $r.Version = Get-PubTagVersion $r.Tag
    foreach ($a in 'x64', 'x86') {
        if ($tags[$r.Tag].ContainsKey($a)) { $r.Zips[$a] = $tags[$r.Tag][$a] } else { $r.Problems += "-Published: TurkishDPI-$($r.Tag)-$a.zip missing" }
    }
    $sf = Join-Path $Dir 'SHA256SUMS.txt'
    if (-not (Test-Path -LiteralPath $sf -PathType Leaf)) { $r.Problems += '-Published: SHA256SUMS.txt missing'; return $r }
    $r.Sums = Read-PubSums ([IO.File]::ReadAllText($sf))
    $r.Problems += $r.Sums.Problems
    foreach ($a in @($r.Zips.Keys)) {
        $n = Split-Path -Leaf $r.Zips[$a]
        $got = (Get-FileHash -Algorithm SHA256 -LiteralPath $r.Zips[$a]).Hash
        $r.ZipSha[$a] = $got
        if (-not $r.Sums.Map.ContainsKey($n)) { $r.Problems += "-Published: $n is not listed in SHA256SUMS.txt" }
        elseif ($r.Sums.Map[$n] -ne $got) { $r.Problems += "-Published: $n has SHA-256 $got, SHA256SUMS.txt says $($r.Sums.Map[$n])" }
    }
    foreach ($n in @($r.Sums.Map.Keys)) { if ($n -notmatch '^TurkishDPI-.*-(x64|x86)\.zip$') { $r.Notes += "SHA256SUMS.txt also lists $n (not used)" } }
    $r.Ok = ($r.Problems.Count -eq 0)
    return $r
}

# Extracts a release zip into $Dest (must not exist, or be empty) without trusting entry names: every
# entry must be "<one top folder>/<plain file name>" (no "..", drive, backslash or deeper folder - the CI
# zips look exactly like that). Returns the package folder; throws otherwise. Case-SENSITIVE matching: a
# Turkish culture folds "I" to a dotless i under -match.
function Expand-PubZip([string]$Zip, [string]$Dest) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if ((Test-Path -LiteralPath $Dest) -and @(Get-ChildItem -LiteralPath $Dest -Force).Count -gt 0) { throw "$Dest is not empty" }
    [void][IO.Directory]::CreateDirectory($Dest)
    $z = [IO.Compression.ZipFile]::OpenRead($Zip)
    try {
        $top = $null
        foreach ($e in $z.Entries) {
            $n = $e.FullName
            if ($n.EndsWith('/') -and $n -cmatch '^[A-Za-z0-9._-]+/$') { continue }
            if ($n -cnotmatch '^([A-Za-z0-9._-]+)/([A-Za-z0-9._-]+)$' -or $n.Contains('..')) { throw "unexpected entry in $(Split-Path -Leaf $Zip): $n" }
            $t = $Matches[1]; $f = $Matches[2]
            if ($null -eq $top) { $top = $t } elseif ($top -cne $t) { throw "more than one top folder in $(Split-Path -Leaf $Zip)" }
            $out = Join-Path (Join-Path $Dest $t) $f
            [void][IO.Directory]::CreateDirectory((Split-Path $out))
            [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $out, $false)
        }
        if (-not $top) { throw "$(Split-Path -Leaf $Zip) holds no files" }
        return (Join-Path $Dest $top)
    } finally { $z.Dispose() }
}

# The WinDivert files a package of this architecture must carry (as CI packs them).
function Get-PubNeed([string]$Arch) {
    if ($Arch -eq 'x86') { return @('WinDivert.dll', 'WinDivert32.sys', 'WinDivert64.sys') }
    return @('WinDivert.dll', 'WinDivert64.sys')
}

# An extracted package: TurkishDPI.exe with file version = the tag's version, the WinDivert files this
# architecture needs, and every WinDivert* file byte-identical (SHA-256) to <PinDir>\<arch>\<name> (the
# checksum-pinned archive the builds are made from). Returns @{ Ok; Problems; Files = [ordered] name ->
# path (exe + WinDivert, the set the run copies); All = [ordered] name -> SHA-256 (every file); Version }.
function Test-PubPackage([string]$PkgDir, [string]$Arch, [string]$TagVersion, [string]$PinDir) {
    $r = @{ Ok = $false; Problems = @(); Files = [ordered]@{}; All = [ordered]@{}; Version = $null }
    foreach ($f in @(Get-ChildItem -LiteralPath $PkgDir -File -Force -ErrorAction SilentlyContinue | Sort-Object Name)) {
        $r.All[$f.Name] = (Get-FileHash -Algorithm SHA256 -LiteralPath $f.FullName).Hash
    }
    $exe = Join-Path $PkgDir 'TurkishDPI.exe'
    if (-not $r.All.Contains('TurkishDPI.exe')) { $r.Problems += "${Arch}: TurkishDPI.exe missing in the zip" }
    else {
        $r.Files['TurkishDPI.exe'] = $exe
        $fv = $null; try { $fv = [Diagnostics.FileVersionInfo]::GetVersionInfo($exe).FileVersion } catch { }
        $r.Version = ConvertTo-Ver3 $fv
        if (-not $r.Version) { $r.Problems += "${Arch}: TurkishDPI.exe file version '$fv' is not X.Y.Z" }
        elseif ($r.Version -ne $TagVersion) { $r.Problems += "${Arch}: TurkishDPI.exe is version $($r.Version), the tag says $TagVersion" }
    }
    foreach ($n in (Get-PubNeed $Arch)) {
        if ($r.All.Contains($n)) { $r.Files[$n] = Join-Path $PkgDir $n } else { $r.Problems += "${Arch}: $n missing in the zip" }
    }
    foreach ($n in @($r.All.Keys | Where-Object { $_ -like 'WinDivert*' -and $_ -notlike '*.txt' })) {
        $pin = Join-Path (Join-Path $PinDir $Arch) $n
        if (-not (Test-Path -LiteralPath $pin -PathType Leaf)) { $r.Problems += "${Arch}: $n has no pinned copy at $pin (-WinDivertDir must be the checksum-pinned WinDivert folder: include\, x64\, x86\)"; continue }
        $ps = (Get-FileHash -Algorithm SHA256 -LiteralPath $pin).Hash
        if ($ps -ne $r.All[$n]) { $r.Problems += "${Arch}: $n SHA-256 $($r.All[$n]) differs from the pinned $ps" }
    }
    $r.Ok = ($r.Problems.Count -eq 0)
    return $r
}

# Owner check before the installed app starts again: the app's sys_secure_dir DELETES data-folder entries
# that are not owned by Administrators or SYSTEM. $Entries: @{ Path; Sid; Reparse } (Sid '' = unreadable,
# Reparse = a link / junction / mount point, never followed and a problem by itself).
# Returns one problem line per entry that fails, each saying what to do (empty = fine).
# $Roots: the two root folders; a root with another owner may have been created by another process while it
# was absent (BUILTIN\Users may create folders in %ProgramData%), so its message says to delete it.
function Get-OwnerProblems($Entries, [string[]]$Roots = @()) {
    $bad = @()
    $rootSet = @($Roots | Where-Object { $_ } | ForEach-Object { $_.TrimEnd('\') })
    foreach ($e in @($Entries | Where-Object { $null -ne $_ })) {
        $isRoot = [bool](@($rootSet | Where-Object { $_ -ieq ([string]$e.Path).TrimEnd('\') }).Count)
        if ($e.Reparse) { $bad += "$($e.Path): a reparse point (link)$(if ($isRoot) { ' as the folder itself' } else { ' inside the folder' }) - not followed; check where it points and remove it"; continue }
        if (-not $e.Sid) { $bad += "$($e.Path): owner unreadable - check its permissions, give it to Administrators or remove it"; continue }
        if ($e.Sid -in @('S-1-5-32-544', 'S-1-5-18')) { continue }
        if ($isRoot) { $bad += "$($e.Path): the folder ITSELF is owned by $($e.Sid), neither Administrators nor SYSTEM - it may have been created by another process while it was absent; never re-owned: inspect it and delete it from an elevated console" }
        else { $bad += "$($e.Path): owner $($e.Sid), neither Administrators nor SYSTEM, and not written by this restore - inspect it; give it to Administrators (icacls `"$($e.Path)`" /setowner *S-1-5-32-544) only if you know where it comes from, else remove it" }
    }
    return $bad
}

# The entries the owner gate gives to Administrators before it checks: only the exact paths this restore
# itself wrote in this invocation ($Written: Restore-File destinations, files restored after an uninstall),
# and only while they are owned by the kit's own (elevated) token user (a restored file carries the token's
# default owner). Never a root folder, a reparse point, an unreadable owner, Administrators, SYSTEM or any
# other SID; any other user-owned entry is a failure for Get-OwnerProblems, not a fix.
function Select-OwnerFixes($Entries, [string]$UserSid, [string[]]$Written = @(), [string[]]$Roots = @()) {
    if (-not $UserSid) { return @() }
    $w = @($Written | Where-Object { $_ } | ForEach-Object { $_.TrimEnd('\') })
    $r = @($Roots | Where-Object { $_ } | ForEach-Object { $_.TrimEnd('\') })
    return @(@($Entries | Where-Object { $null -ne $_ }) | Where-Object {
        $p = ([string]$_.Path).TrimEnd('\')
        -not $_.Reparse -and $_.Sid -and $_.Sid -eq $UserSid -and
        @($w | Where-Object { $_ -ieq $p }).Count -gt 0 -and @($r | Where-Object { $_ -ieq $p }).Count -eq 0 })
}

# What the uninstall re-creation does with one recorded folder (pure):
#   'skip'   it did not exist before the run;
#   'create' it is absent: created atomically with the recorded security descriptor;
#   'keep'   only the Program Files folder ($Key 'pf'), only when its owner is Administrators or SYSTEM and its
#            SDDL equals the recorded one exactly (leftovers of a driver file in use; BUILTIN\Users cannot
#            create folders in Program Files);
#   'refuse' anything else that exists: never adopted (for 'data' always: BUILTIN\Users may create folders in
#            %ProgramData%, so a same-user process can plant it while it is absent).
function Get-UnFolderDecision([string]$Key, [bool]$Existed, [bool]$Exists, [string]$OwnerSid, [string]$Sddl, [string]$RecordedSddl) {
    if (-not $Existed) { return 'skip' }
    if (-not $Exists) { return 'create' }
    if ($Key -eq 'pf' -and $OwnerSid -in @('S-1-5-32-544', 'S-1-5-18') -and $Sddl -and $Sddl -ceq $RecordedSddl) { return 'keep' }
    return 'refuse'
}

# PendingFileRenameOperations (REG_MULTI_SZ: source, destination pairs; an empty destination = delete at
# reboot) -> the entries whose source or destination lies in one of $Dirs (case-insensitive), as
# "<source> -> <destination or (delete)>".
function Select-PendingUnder([string[]]$Values, [string[]]$Dirs) {
    $hits = @()
    $roots = @($Dirs | Where-Object { $_ } | ForEach-Object { $_.TrimEnd('\') + '\' })
    $v = @($Values | ForEach-Object {
        $p = [string]$_
        if ($p.StartsWith('!')) { $p = $p.Substring(1) }
        if ($p.StartsWith('\??\')) { $p = $p.Substring(4) }
        $p
    })
    for ($i = 0; $i -lt $v.Count; $i += 2) {
        $src = $v[$i]
        $dst = $(if ($i + 1 -lt $v.Count) { $v[$i + 1] } else { '' })
        $in = $false
        foreach ($r in $roots) {
            foreach ($p in @($src, $dst)) { if ($p -and ($p + '\').StartsWith($r, [StringComparison]::OrdinalIgnoreCase)) { $in = $true } }
        }
        if ($in) { $hits += "$src -> $(if ($dst) { $dst } else { '(delete)' })" }
    }
    return $hits
}

# One line per file for the result file: "<arch> <name> sha256 <hex>"
function Format-PubFiles([string]$Arch, $All) {
    return @($All.Keys | ForEach-Object { '{0} {1} sha256 {2}' -f $Arch, $_, $All[$_] })
}
