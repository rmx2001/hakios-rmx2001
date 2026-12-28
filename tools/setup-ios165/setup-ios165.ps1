<#
.SYNOPSIS
    DualCore / hakios-rmx2001 — Automated iOS 16.5 (20F66) Setup Tool (Windows)
    Max-speed aria2c download with live speed/ETA/progress, SHA-256 verification,
    DMG extraction, rooted-ADB /data/hakios deployment, and optional my_custom setup.

.EXAMPLE
    .\setup-ios165.ps1
    .\setup-ios165.ps1 -SystemApfs D:\path\to\system.apfs
    .\setup-ios165.ps1 -StageMyCustom
#>
param(
    [string]$WorkDir = (Join-Path (Get-Location) "ios165-work"),
    [string]$SystemApfs = "",
    [string]$Serial = "",
    [string]$HakiosRoot = "",
    [switch]$SkipDownload,
    [switch]$SkipPush,
    [switch]$StageMyCustom
)

$ErrorActionPreference = "Stop"
$TotalTimer = [System.Diagnostics.Stopwatch]::StartNew()

$IpswName = "iPhone10,3,iPhone10,6_16.5_20F66_Restore.ipsw"
$Url1 = "https://updates.cdn-apple.com/2023SpringFCS/fullrestores/032-85130/6AB0D10A-8AF9-4F6C-8CF5-A1B315CABE88/$IpswName"
$Url2 = "http://updates-http.cdn-apple.com/2023SpringFCS/fullrestores/032-85130/6AB0D10A-8AF9-4F6C-8CF5-A1B315CABE88/$IpswName"
$ExpectedSha256 = "c1091c401f67e3aa7cdfeb2cc19e6c79be3c957aae4e097a019e9ccea07d52f2"

$DmgMap = [ordered]@{
    "096-04088-077.dmg" = "rootfs.dmg"
    "096-04666-078.dmg" = "cryptex.dmg"
    "096-03536-083.dmg" = "cryptex-app.dmg"
}

function Show-Banner {
    Write-Host ""
    Write-Host "  +------------------------------------------------------------+" -ForegroundColor Cyan
    Write-Host "  |   ____              _  ____                                |" -ForegroundColor Cyan
    Write-Host "  |  |  _ \ _   _  __ _| |/ ___|___  _ __ ___                  |" -ForegroundColor Cyan
    Write-Host "  |  | | | | | | |/ _' | | |   / _ \| '__/ _ \                 |" -ForegroundColor Cyan
    Write-Host "  |  | |_| | |_| | (_| | | |__| (_) | | |  __/                 |" -ForegroundColor Cyan
    Write-Host "  |  |____/ \__,_|\__,_|_|\____\___/|_|  \___|  RMX2001        |" -ForegroundColor Cyan
    Write-Host "  |                                                            |" -ForegroundColor DarkCyan
    Write-Host "  |   iOS 16.5 (20F66) Auto Downloader & Rooted ADB Installer  |" -ForegroundColor White
    Write-Host "  +------------------------------------------------------------+" -ForegroundColor Cyan
    Write-Host "  Workspace : $WorkDir" -ForegroundColor DarkGray
    Write-Host "  Target    : Realme 6 (RMX2001 / MT6785T) -> /data/hakios/" -ForegroundColor DarkGray
    Write-Host ""
}

function Write-Step([int]$N, [int]$Total, [string]$Title) {
    Write-Host ""
    Write-Host "[$N/$Total] $Title" -ForegroundColor Cyan
    Write-Host ("-" * 62) -ForegroundColor DarkGray
}

function Write-Ok([string]$Msg)   { Write-Host "  [ OK ] $Msg" -ForegroundColor Green }
function Write-Info([string]$Msg) { Write-Host "  [ .. ] $Msg" -ForegroundColor Gray }
function Write-Warn([string]$Msg) { Write-Host "  [WARN] $Msg" -ForegroundColor Yellow }

function Format-Bytes([int64]$Bytes) {
    if ($Bytes -ge 1GB) { return ("{0:N2} GiB" -f ($Bytes / 1GB)) }
    if ($Bytes -ge 1MB) { return ("{0:N1} MiB" -f ($Bytes / 1MB)) }
    return ("{0:N0} KiB" -f ($Bytes / 1KB))
}

function Invoke-Adb {
    param([Parameter(ValueFromRemainingArguments = $true)][string[]]$ArgsList)
    $full = @()
    if ($Serial) { $full += @("-s", $Serial) }
    $full += $ArgsList
    & adb @full
    if ($LASTEXITCODE -ne 0) {
        throw "adb failed (exit $LASTEXITCODE): adb $($full -join ' ')"
    }
}

function Get-AdbOutput {
    param([Parameter(ValueFromRemainingArguments = $true)][string[]]$ArgsList)
    $full = @()
    if ($Serial) { $full += @("-s", $Serial) }
    $full += $ArgsList
    $out = & adb @full 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "adb failed (exit $LASTEXITCODE): adb $($full -join ' ')`n$out"
    }
    return ($out -join "`n").Trim()
}

function Test-Sha256 {
    param([string]$Path, [string]$Expected)
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $sz = (Get-Item $Path).Length
    Write-Info "Hashing $(Format-Bytes $sz) (SHA-256)..."
    $actual = (Get-FileHash -Algorithm SHA256 -Path $Path).Hash.ToLowerInvariant()
    $sw.Stop()
    if ($actual -ne $Expected.ToLowerInvariant()) {
        Write-Warn "Expected: $($Expected.ToLowerInvariant())"
        Write-Warn "Actual:   $actual"
        throw "SHA-256 mismatch for $Path"
    }
    $mbps = if ($sw.Elapsed.TotalSeconds -gt 0) { [math]::Round(($sz / 1MB) / $sw.Elapsed.TotalSeconds) } else { 0 }
    Write-Ok "SHA-256 verified ($($actual.Substring(0,16))...) in $([math]::Round($sw.Elapsed.TotalSeconds,1))s (~$mbps MB/s)"
}

Show-Banner

$TotalSteps = if ($StageMyCustom) { 5 } else { 4 }
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$DmgDir = Join-Path $WorkDir "ios165"
New-Item -ItemType Directory -Force -Path $DmgDir | Out-Null
$IpswPath = Join-Path $WorkDir $IpswName

# ---- Step 1: Download IPSW with aria2c (max speed, live speed & ETA) ----
Write-Step 1 $TotalSteps "Download iOS 16.5 (20F66) IPSW from Apple CDN (~5.74 GiB)"

if ($SkipDownload -or $SystemApfs) {
    Write-Info "Skipping IPSW download ($(if ($SystemApfs) { 'using -SystemApfs' } else { '-SkipDownload' }))."
} else {
    $needDownload = $true
    if (Test-Path $IpswPath) {
        try {
            Test-Sha256 -Path $IpswPath -Expected $ExpectedSha256
            Write-Ok "IPSW already downloaded and verified."
            $needDownload = $false
        } catch {
            Write-Warn "Existing IPSW is incomplete or corrupted; resuming with aria2c..."
        }
    }

    if ($needDownload) {
        $aria2 = Get-Command aria2c -ErrorAction SilentlyContinue
        if (-not $aria2 -and (Get-Command winget -ErrorAction SilentlyContinue)) {
            Write-Warn "aria2c not found - installing via winget for max download speed..."
            & winget install --id aria2.aria2 --exact --silent --accept-package-agreements --accept-source-agreements 2>$null | Out-Host
            $env:Path = [System.Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [System.Environment]::GetEnvironmentVariable("Path", "User")
            $aria2 = Get-Command aria2c -ErrorAction SilentlyContinue
        }

        $dlSw = [System.Diagnostics.Stopwatch]::StartNew()
        if ($aria2) {
            Write-Ok "Using aria2c (IPv4, 16 connections, dual Apple CDN mirrors)"
            Write-Info "Live speed, progress %, downloaded size, and ETA shown below:"
            Write-Host ""
            & $aria2.Source `
                --disable-ipv6=true `
                -x 16 -s 16 -j 1 -k 4M -c `
                --file-allocation=none `
                --max-tries=0 --retry-wait=2 `
                --summary-interval=1 `
                --console-log-level=notice `
                --download-result=full `
                -d $WorkDir -o $IpswName $Url1 $Url2
            if ($LASTEXITCODE -ne 0) { throw "aria2c failed (exit $LASTEXITCODE)" }
        } elseif (Get-Command curl.exe -ErrorAction SilentlyContinue) {
            Write-Warn "aria2c unavailable; falling back to curl.exe (single-stream resumable)."
            & curl.exe -4 -L -C - --progress-bar --retry 5 --retry-delay 2 -o $IpswPath $Url1
            if ($LASTEXITCODE -ne 0) {
                Write-Warn "HTTPS CDN failed; trying Apple HTTP CDN..."
                & curl.exe -4 -L -C - --progress-bar --retry 5 --retry-delay 2 -o $IpswPath $Url2
                if ($LASTEXITCODE -ne 0) { throw "curl.exe failed (exit $LASTEXITCODE)" }
            }
        } else {
            throw "Install aria2 (winget install aria2.aria2) or curl.exe and re-run."
        }
        $dlSw.Stop()
        $avg = if ($dlSw.Elapsed.TotalSeconds -gt 0) { "{0:N1} MB/s" -f (((Get-Item $IpswPath).Length / 1MB) / $dlSw.Elapsed.TotalSeconds) } else { "n/a" }
        Write-Ok "Download finished in $([math]::Round($dlSw.Elapsed.TotalSeconds,1))s (avg $avg)"
        Test-Sha256 -Path $IpswPath -Expected $ExpectedSha256
    }
}

# ---- Step 2: Extract DMGs ----
Write-Step 2 $TotalSteps "Extract iOS 16.5 system DMGs"

if ($SkipDownload -or $SystemApfs) {
    Write-Info "Skipping DMG extraction."
} else {
    $sevenZip = Get-Command 7z -ErrorAction SilentlyContinue
    if (-not $sevenZip -and (Test-Path "C:\Program Files\7-Zip\7z.exe")) {
        $sevenZip = Get-Item "C:\Program Files\7-Zip\7z.exe"
    }
    $tarExe = Get-Command tar.exe -ErrorAction SilentlyContinue

    $idx = 0
    foreach ($entry in $DmgMap.GetEnumerator()) {
        $idx++
        $inner = $entry.Key
        $destName = $entry.Value
        $destPath = Join-Path $DmgDir $destName
        if ((Test-Path $destPath) -and ((Get-Item $destPath).Length -gt 0)) {
            Write-Ok "($idx/3) $destName already extracted ($(Format-Bytes (Get-Item $destPath).Length))"
            continue
        }
        Write-Info "($idx/3) Extracting $inner -> $destName ..."
        $exSw = [System.Diagnostics.Stopwatch]::StartNew()
        $tmpOut = Join-Path $WorkDir $inner
        if ($sevenZip) {
            & $sevenZip.FullName e -y -bsp1 "-o$WorkDir" $IpswPath $inner
            if ($LASTEXITCODE -ne 0) { throw "7z failed extracting $inner" }
        } elseif ($tarExe) {
            & $tarExe.Source -xf $IpswPath -C $WorkDir $inner
            if ($LASTEXITCODE -ne 0) { throw "tar.exe failed extracting $inner (install 7-Zip: winget install 7zip.7zip)" }
        } else {
            throw "Need 7-Zip (winget install 7zip.7zip) or tar.exe to extract >4 GiB IPSW."
        }
        Move-Item -Force $tmpOut $destPath
        $exSw.Stop()
        Write-Ok "($idx/3) $destName ready ($(Format-Bytes (Get-Item $destPath).Length) in $([math]::Round($exSw.Elapsed.TotalSeconds,1))s)"
    }
}

# ---- Step 3: Check / locate system.apfs ----
Write-Step 3 $TotalSteps "Prepare system.apfs image"

if (-not $SystemApfs) {
    $candidate = Join-Path $WorkDir "system.apfs"
    if (Test-Path $candidate) {
        $SystemApfs = $candidate
    }
}

if ($SystemApfs -and (Test-Path $SystemApfs)) {
    Write-Ok "Found system.apfs: $SystemApfs ($(Format-Bytes (Get-Item $SystemApfs).Length))"
} elseif ($HakiosRoot -and (Test-Path (Join-Path $HakiosRoot "tools\apfs\mkapfs.py"))) {
    Write-Warn "DMGs ready in $DmgDir. Build system.apfs using $HakiosRoot, then re-run with -SystemApfs <file>."
} else {
    Write-Warn "DMGs extracted to $DmgDir."
    Write-Info "Build system.apfs on Linux/WSL via the hakios-lancelot APFS builder, then run:"
    Write-Host "    .\setup-ios165.ps1 -SystemApfs <path-to-system.apfs>" -ForegroundColor White
}

if ($SkipPush) {
    Write-Host ""
    Write-Ok "Done (-SkipPush set). Elapsed: $([math]::Round($TotalTimer.Elapsed.TotalSeconds,1))s"
    exit 0
}

# ---- Step 4: Connected rooted Android ADB setup + push ----
Write-Step 4 $TotalSteps "Prepare /data/hakios on rooted Android device (ADB)"

if (-not (Get-Command adb -ErrorAction SilentlyContinue)) {
    throw "adb not found on PATH. Install Android Platform-Tools and re-run."
}
$devicesOut = & adb devices
$online = @($devicesOut | Where-Object { $_ -match "\tdevice$" })
if ($online.Count -eq 0) {
    throw "No authorized Android device found. Boot Android with USB debugging enabled and re-run."
}
if (-not $Serial) {
    $Serial = ($online[0] -split "\t")[0]
}
$model = Get-AdbOutput shell "getprop ro.product.model"
$uidOut = Get-AdbOutput shell "su -c id"
if ($uidOut -notmatch "uid=0") {
    throw "Root shell required (got: $uidOut). Grant root to ADB shell (BakaSU / KernelSU / Magisk)."
}
Write-Ok "Device connected: $model ($Serial) — root verified"

Invoke-Adb shell "su -c 'mkdir -p /data/hakios && chmod 755 /data/hakios'"
$freeKb = [int64]((Get-AdbOutput shell "su -c 'df -k /data | tail -n 1'") -split "\s+")[3]
Write-Ok "/data/hakios/ ready ($(Format-Bytes ($freeKb * 1024)) free on /data)"

if ($SystemApfs -and (Test-Path $SystemApfs)) {
    $localSize = (Get-Item $SystemApfs).Length
    $needKb = [math]::Ceiling($localSize / 1024) + 524288
    if ($freeKb -lt $needKb) {
        throw "Insufficient /data space: need $(Format-Bytes ($needKb * 1024)), have $(Format-Bytes ($freeKb * 1024))"
    }
    $localSha = (Get-FileHash -Algorithm SHA256 -Path $SystemApfs).Hash.ToLowerInvariant()
    $pushSw = [System.Diagnostics.Stopwatch]::StartNew()
    Write-Info "Pushing system.apfs ($(Format-Bytes $localSize)) over USB..."
    Invoke-Adb push $SystemApfs "/data/local/tmp/system.apfs"
    Invoke-Adb shell "su -c 'mv -f /data/local/tmp/system.apfs /data/hakios/system.apfs && chown root:root /data/hakios/system.apfs && chmod 644 /data/hakios/system.apfs && sync'"
    $pushSw.Stop()
    $pushMbps = if ($pushSw.Elapsed.TotalSeconds -gt 0) { "{0:N1} MB/s" -f (($localSize / 1MB) / $pushSw.Elapsed.TotalSeconds) } else { "n/a" }
    Write-Ok "Pushed in $([math]::Round($pushSw.Elapsed.TotalSeconds,1))s ($pushMbps) — verifying on device..."
    $devSha = (Get-AdbOutput shell "su -c 'sha256sum /data/hakios/system.apfs'").Split(" ")[0].ToLowerInvariant()
    if ($devSha -ne $localSha) {
        throw "On-device SHA-256 mismatch! local=$localSha device=$devSha"
    }
    Write-Ok "/data/hakios/system.apfs verified ($($devSha.Substring(0,16))...)"
} else {
    Write-Info "No system.apfs passed yet; /data/hakios/ is created and ready."
}

# ---- Step 5 (optional): stage device's own /vendor/firmware to my_custom ----
if ($StageMyCustom) {
    Write-Step 5 $TotalSteps "Mount my_custom (/mnt/my_custom) & copy device firmware"
    $sh = @'
set -e
DEV=/dev/block/by-name/my_custom
[ -b "$DEV" ] || { echo "my_custom partition not found"; exit 1; }
mkdir -p /mnt/my_custom
grep -q " /mnt/my_custom " /proc/mounts || mount -t ext4 -o rw,noatime "$DEV" /mnt/my_custom
mkdir -p /mnt/my_custom/fw /mnt/my_custom/logs /mnt/my_custom/dualcore
COUNT=0
for f in WIFI_RAM_CODE_soc1_0_2a_1.bin soc1_0_patch_mcu_2a_1_hdr.bin soc1_0_ram_mcu_2a_1_hdr.bin \
         soc1_0_ram_wifi_2a_1_hdr.bin soc1_0_ram_bt_2a_1_hdr.bin WMT_SOC.cfg wifi.cfg \
         aw87339_kspk.bin aw87339_voicespk.bin; do
    if [ -f "/vendor/firmware/$f" ]; then
        cp -f "/vendor/firmware/$f" "/mnt/my_custom/fw/$f"
        COUNT=$((COUNT + 1))
    fi
done
chmod 644 /mnt/my_custom/fw/* 2>/dev/null || true
chmod 755 /mnt/my_custom/fw /mnt/my_custom/logs /mnt/my_custom/dualcore
if [ -d /data/adb ]; then
    mkdir -p /data/adb/service.d
    cat <<'EOS' > /data/adb/service.d/99-dualcore-mycustom.sh
#!/system/bin/sh
if [ -b /dev/block/by-name/my_custom ]; then
    mkdir -p /mnt/my_custom
    grep -q " /mnt/my_custom " /proc/mounts || mount -t ext4 -o rw,noatime /dev/block/by-name/my_custom /mnt/my_custom
fi
EOS
    chmod 755 /data/adb/service.d/99-dualcore-mycustom.sh
fi
sync
echo "Staged $COUNT firmware files -> /mnt/my_custom/fw/"
'@
    $b64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes(($sh -replace "`r`n", "`n")))
    Invoke-Adb shell "su -mm -c 'echo $b64 | base64 -d | sh'"
    Write-Ok "my_custom mounted at /mnt/my_custom (auto-mounts on boot via service.d)"
}

$TotalTimer.Stop()
Write-Host ""
Write-Host "  +------------------------------------------------------------+" -ForegroundColor Green
Write-Host ("  |  ALL DONE in {0,6:N1}s  —  Ready to flash DualCore & boot!   |" -f $TotalTimer.Elapsed.TotalSeconds) -ForegroundColor Green
Write-Host "  +------------------------------------------------------------+" -ForegroundColor Green
Write-Host ""
