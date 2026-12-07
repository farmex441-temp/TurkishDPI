<#
  Takes --ui-preview screenshots of TurkishDPI without administrator rights.

    powershell -ExecutionPolicy Bypass -File tools\ui_shots.ps1 -Out docs\design\screenshots\after

  Every scenario is captured at 100 %, plus -FullScaleScenarios at every
  scale in -Scales. Output: <scenario>[-<page>]@<percent>.png

  -HighContrast black|white|system adds "--hc <value>" (the forced high-contrast
  palette; the Windows theme is not touched) and "-hc-<value>" to every name:

    powershell -ExecutionPolicy Bypass -File tools\ui_shots.ps1 -HighContrast black -Pages home,details,settings,site,mysites,uninstall

  The U3d pages (Ayarlar, Sitelerim, the uninstall confirmation) with their scenarios:

    powershell -ExecutionPolicy Bypass -File tools\ui_shots.ps1 -Pages settings,mysites,uninstall -Scenarios settings-upd-offer,mysites-5,mysites-removing,uninstall

  -Unthemed adds "--sim-unthemed" (visual styles off for the preview process only, as
  on Windows 7 Classic / High Contrast) and "-unthemed" to every name; the pictures
  must equal the themed ones.

  -Scroll N|end adds "--scroll N|end" (the details page scrolled; ignored by the
  other pages) and "-scroll-<N|end>" to every name:

    powershell -ExecutionPolicy Bypass -File tools\ui_shots.ps1 -Pages details -Scroll end -Scenarios details-many

  -SiteScenarios: the Site kontrolü page (--page site) for each "site-*" scenario at
  100 % (and at every scale in -Scales for those in -FullScaleScenarios), named
  <scenario>-site[-hc-..][-unthemed]@<percent>.png; -SiteScenarios "" takes none:

    powershell -ExecutionPolicy Bypass -File tools\ui_shots.ps1 -Scenarios "" -SiteScenarios site-step1,site-blocked -FullScaleScenarios site-blocked

  -ReportScenarios: for each, the "Tanı raporu" window alone ("--report --shot", a
  sample report_build text) at 100 %, named <scenario>-report[-hc-..][-unthemed]@100.png.
  -ReportScenarios "" takes none.

  -Lazy adds "--lazy" (H5: the window built on its first show after the mock state was
  fed, as a --tray start builds it) and "-lazy" to every page name (not to the report
  window); the pictures must equal the ones without it.
#>
param(
    [string]$Exe = "build\x86_64\TurkishDPI.exe",
    [string]$Out = "docs\design\screenshots\after",
    [double[]]$Scales = @(1, 1.25, 1.5, 2),
    [string[]]$Scenarios = @("active", "active-long", "active-new-method", "active-learned", "active-unverified", "partial",
                             "scanning", "scanning-indeterminate", "scanning-long", "starting",
                             "restarting", "site-search",
                             "first-run", "first-run-later", "first-run-done", "first-run-offered", "standby",
                             "paused", "paused-1h", "offline", "captive", "clock", "managed",
                             "error-driver", "error-av", "error-engine", "error-engine-start", "error-engine-loop", "error-retrying",
                             "error-engine-fatal", "error-noprofile",
                             "error-driver-126", "error-driver-193", "error-driver-1006", "error-driver-1920",
                             "error-driver-5", "error-driver-577", "error-driver-1753", "error-driver-4242",
                             "notices-several", "notices-all", "conflict-named", "conflict-nobox",
                             "banner-update", "banner-updating", "banner-update-failed", "banner-update-staged",
                             "banner-update-rolledback", "banner-update-package", "banner-update-checking", "banner-proxy",
                             "banner-rival", "banner-multi", "manual", "payment-off", "conflict",
                             "autostart-unknown", "updated", "autoupdate-off",
                             "details-many", "details-notices-many", "details-long-net", "details-unknown",
                             # U3d: Ayarlar, Sitelerim, the uninstall confirmation
                             "autostart-on", "autostart-off", "settings-all-off",
                             "settings-upd-current", "settings-upd-checking", "settings-upd-downloading",
                             "settings-upd-offer", "settings-upd-staged", "settings-upd-failed", "settings-upd-checkfail",
                             "mysites-0", "mysites-1", "mysites-5", "mysites-removing", "mysites-untried",
                             "mysites-max", "uninstall", "uninstall-armed",
                             # U3f: every notice text not shown above (one line, else two)
                             "notice-upd-saved", "notice-upd-verify", "notice-upd-start", "notice-upd-install",
                             "notice-upd-generic", "notice-proxy-managed", "notice-rival-warp", "notice-rival-winws"),
    [string[]]$Pages = @("home"),
    [string[]]$FullScaleScenarios = @("active", "active-long"),
    [string[]]$ReportScenarios = @("active"),
    [string[]]$SiteScenarios = @("site-empty", "site-checking", "site-step1", "site-step9", "site-ok", "site-fixed",
                                 "site-full", "site-blocked", "site-noaddr", "site-notfound", "site-cert",
                                 "site-held", "site-longname", "site-longname-busy", "site-invalid",
                                 "site-empty-error", "site-paused", "site-too-long", "site-typed", "site-gated"),
    [string]$Scroll = "",
    [ValidateSet("", "black", "white", "system")][string]$HighContrast = "",
    [switch]$Unthemed,
    [switch]$Lazy
)
$ErrorActionPreference = "Stop"
# "powershell -File" passes "a,b" as one string: split lists ourselves
$Scenarios = @($Scenarios | ForEach-Object { $_ -split "," } | Where-Object { $_ })
$Pages = @($Pages | ForEach-Object { $_ -split "," } | Where-Object { $_ })
$FullScaleScenarios = @($FullScaleScenarios | ForEach-Object { $_ -split "," } | Where-Object { $_ })
$ReportScenarios = @($ReportScenarios | ForEach-Object { $_ -split "," } | Where-Object { $_ })
$SiteScenarios = @($SiteScenarios | ForEach-Object { $_ -split "," } | Where-Object { $_ })
$Scales = @($Scales | ForEach-Object { "$_" -split "," } | Where-Object { $_ } |
            ForEach-Object { [double]::Parse($_, [Globalization.CultureInfo]::InvariantCulture) })
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
New-Item -ItemType Directory -Force $Out | Out-Null
$tmp = Join-Path ([IO.Path]::GetTempPath()) ("tdpi_shots_" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force $tmp | Out-Null
$env:__COMPAT_LAYER = "RunAsInvoker"   # preview needs no elevation
$failed = 0
try {
    $jobs = @()
    foreach ($s in $Scenarios) { foreach ($p in $Pages) { $jobs += ,@($s, $p) } }
    foreach ($s in $SiteScenarios) { $jobs += ,@($s, "site") }
    foreach ($j in $jobs) {
        $s = $j[0]; $p = $j[1]
        $sc = if ($FullScaleScenarios -contains $s) { $Scales } else { @(1) }
        foreach ($k in $sc) {
            $pct = [int][math]::Round($k * 100)
            $hcTag = $(if ($HighContrast) { "-hc-$HighContrast" } else { "" }) + $(if ($Unthemed) { "-unthemed" } else { "" }) +
                     $(if ($Scroll) { "-scroll-$Scroll" } else { "" }) + $(if ($Lazy) { "-lazy" } else { "" })
            $name = if ($p -eq "home" -or $p -eq "status") { "$s$hcTag@$pct" } else { "$s-$p$hcTag@$pct" }
            $bmp = Join-Path $tmp "$name.bmp"
            $kArg = $k.ToString([Globalization.CultureInfo]::InvariantCulture)
            $a = @("--ui-preview", $s, "--scale", $kArg, "--page", $p, "--shot", "`"$bmp`"")
            if ($HighContrast) { $a += @("--hc", $HighContrast) }
            if ($Unthemed) { $a += "--sim-unthemed" }
            if ($Scroll) { $a += @("--scroll", $Scroll) }
            if ($Lazy) { $a += "--lazy" }
            $proc = Start-Process -FilePath $Exe -Wait -PassThru -NoNewWindow -ArgumentList $a
            if ($proc.ExitCode -ne 0) { Write-Warning "$name exit $($proc.ExitCode)"; $failed++; continue }
            & python -I tools\bmp_to_png.py $bmp (Join-Path $Out "$name.png")
            if ($LASTEXITCODE -ne 0) { Write-Warning "$name convert failed"; $failed++ }
            else { Write-Host "ok  $name" }
        }
    }
    # the diagnostic report window (--report with --shot captures only that window)
    foreach ($s in $ReportScenarios) {
        $hcTag = $(if ($HighContrast) { "-hc-$HighContrast" } else { "" }) + $(if ($Unthemed) { "-unthemed" } else { "" })
        $name = "$s-report$hcTag@100"
        $bmp = Join-Path $tmp "$name.bmp"
        $a = @("--ui-preview", $s, "--scale", "1", "--report", "--shot", "`"$bmp`"")
        if ($HighContrast) { $a += @("--hc", $HighContrast) }
        if ($Unthemed) { $a += "--sim-unthemed" }
        $proc = Start-Process -FilePath $Exe -Wait -PassThru -NoNewWindow -ArgumentList $a
        if ($proc.ExitCode -ne 0) { Write-Warning "$name exit $($proc.ExitCode)"; $failed++; continue }
        & python -I tools\bmp_to_png.py $bmp (Join-Path $Out "$name.png")
        if ($LASTEXITCODE -ne 0) { Write-Warning "$name convert failed"; $failed++ }
        else { Write-Host "ok  $name" }
    }
} finally {
    Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
}
if ($failed) { Write-Error "$failed screenshot(s) failed" }
