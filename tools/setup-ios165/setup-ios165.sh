#!/usr/bin/env bash
# DualCore / hakios-rmx2001 — Automated iOS 16.5 (20F66) Setup Tool (Linux/macOS)
# Max-speed aria2c download with live speed/ETA/progress, SHA-256 verification,
# DMG extraction, rooted-ADB /data/hakios deployment, and optional my_custom setup.
#
# Usage:
#   ./setup-ios165.sh [options]
#
# Options:
#   --work-dir DIR       Working folder (default: ./ios165-work)
#   --system-apfs FILE   Path to already-built system.apfs (skips download/extract)
#   --hakios-root DIR    Path to hakios-lancelot checkout for building system.apfs
#   --serial SERIAL      ADB device serial (optional when one device is attached)
#   --skip-download      Do not download/extract IPSW
#   --skip-push          Do not push to Android device
#   --stage-my-custom    Copy device's own /vendor/firmware blobs to /mnt/my_custom/fw
#                        and install BakaSU/KernelSU/Magisk service.d auto-mount
set -euo pipefail

# ANSI colors (auto-disabled if piped)
if [ -t 1 ]; then
    C_RST='\033[0m'; C_CYN='\033[1;36m'; C_GRN='\033[1;32m'
    C_YLW='\033[1;33m'; C_RED='\033[1;31m'; C_GRY='\033[0;37m'; C_WHT='\033[1;37m'
else
    C_RST=''; C_CYN=''; C_GRN=''; C_YLW=''; C_RED=''; C_GRY=''; C_WHT=''
fi

WORK_DIR="$PWD/ios165-work"
SYSTEM_APFS=""
HAKIOS_ROOT=""
SERIAL=""
SKIP_DOWNLOAD=0
SKIP_PUSH=0
STAGE_MY_CUSTOM=0

while [ $# -gt 0 ]; do
    case "$1" in
        --work-dir) WORK_DIR="$2"; shift 2 ;;
        --system-apfs) SYSTEM_APFS="$2"; shift 2 ;;
        --hakios-root) HAKIOS_ROOT="$2"; shift 2 ;;
        --serial) SERIAL="$2"; shift 2 ;;
        --skip-download) SKIP_DOWNLOAD=1; shift ;;
        --skip-push) SKIP_PUSH=1; shift ;;
        --stage-my-custom) STAGE_MY_CUSTOM=1; shift ;;
        -h|--help) sed -n '2,18p' "$0"; exit 0 ;;
        *) printf "%bERROR: Unknown option: %s%b\n" "$C_RED" "$1" "$C_RST" >&2; exit 1 ;;
    esac
done

START_TS="$(date +%s)"
IPSW_NAME="iPhone10,3,iPhone10,6_16.5_20F66_Restore.ipsw"
URL1="https://updates.cdn-apple.com/2023SpringFCS/fullrestores/032-85130/6AB0D10A-8AF9-4F6C-8CF5-A1B315CABE88/${IPSW_NAME}"
URL2="http://updates-http.cdn-apple.com/2023SpringFCS/fullrestores/032-85130/6AB0D10A-8AF9-4F6C-8CF5-A1B315CABE88/${IPSW_NAME}"
EXPECTED_SHA256="c1091c401f67e3aa7cdfeb2cc19e6c79be3c957aae4e097a019e9ccea07d52f2"

step() {
    printf "\n%b[%s/%s] %s%b\n" "$C_CYN" "$1" "$2" "$3" "$C_RST"
    printf "%b--------------------------------------------------------------%b\n" "$C_GRY" "$C_RST"
}
ok()   { printf "  %b[ OK ]%b %s\n" "$C_GRN" "$C_RST" "$*"; }
info() { printf "  %b[ .. ]%b %s\n" "$C_GRY" "$C_RST" "$*"; }
warn() { printf "  %b[WARN]%b %s\n" "$C_YLW" "$C_RST" "$*"; }
die()  { printf "  %b[FAIL]%b %s\n" "$C_RED" "$C_RST" "$*" >&2; exit 1; }

sha256_file() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | awk '{print tolower($1)}'
    else
        shasum -a 256 "$1" | awk '{print tolower($1)}'
    fi
}

file_size() {
    stat -c %s "$1" 2>/dev/null || stat -f %z "$1"
}

fmt_bytes() {
    awk -v b="$1" 'BEGIN {
        if (b >= 1073741824) printf "%.2f GiB", b/1073741824;
        else if (b >= 1048576) printf "%.1f MiB", b/1048576;
        else printf "%.0f KiB", b/1024;
    }'
}

adb_cmd() {
    if [ -n "$SERIAL" ]; then adb -s "$SERIAL" "$@"; else adb "$@"; fi
}

printf "\n"
printf "%b  +------------------------------------------------------------+%b\n" "$C_CYN" "$C_RST"
printf "%b  |   ____              _  ____                                |%b\n" "$C_CYN" "$C_RST"
printf "%b  |  |  _ \\ _   _  __ _| |/ ___|___  _ __ ___                  |%b\n" "$C_CYN" "$C_RST"
printf "%b  |  | | | | | | |/ _' | | |   / _ \\| '__/ _ \\                 |%b\n" "$C_CYN" "$C_RST"
printf "%b  |  | |_| | |_| | (_| | | |__| (_) | | |  __/                 |%b\n" "$C_CYN" "$C_RST"
printf "%b  |  |____/ \\__,_|\\__,_|_|\\____\\___/|_|  \\___|  RMX2001        |%b\n" "$C_CYN" "$C_RST"
printf "%b  |                                                            |%b\n" "$C_CYN" "$C_RST"
printf "%b  |   %biOS 16.5 (20F66) Auto Downloader & Rooted ADB Installer%b  |%b\n" "$C_CYN" "$C_WHT" "$C_CYN" "$C_RST"
printf "%b  +------------------------------------------------------------+%b\n" "$C_CYN" "$C_RST"
printf "  %bWorkspace :%b %s\n" "$C_GRY" "$C_RST" "$WORK_DIR"
printf "  %bTarget    :%b Realme 6 (RMX2001 / MT6785T) -> /data/hakios/\n" "$C_GRY" "$C_RST"

TOTAL_STEPS=4
[ "$STAGE_MY_CUSTOM" -eq 1 ] && TOTAL_STEPS=5

mkdir -p "$WORK_DIR/ios165"
IPSW_PATH="$WORK_DIR/$IPSW_NAME"
DMG_DIR="$WORK_DIR/ios165"

# ---- Step 1: Download IPSW with aria2c (max speed, live speed & ETA) ----
step 1 "$TOTAL_STEPS" "Download iOS 16.5 (20F66) IPSW from Apple CDN (~5.74 GiB)"

if [ "$SKIP_DOWNLOAD" -eq 1 ] || [ -n "$SYSTEM_APFS" ]; then
    info "Skipping IPSW download."
else
    NEED_DL=1
    if [ -f "$IPSW_PATH" ]; then
        info "Verifying existing IPSW SHA-256 ($(fmt_bytes "$(file_size "$IPSW_PATH")"))..."
        if [ "$(sha256_file "$IPSW_PATH")" = "$EXPECTED_SHA256" ]; then
            ok "IPSW already present and verified."
            NEED_DL=0
        else
            warn "Existing IPSW incomplete or corrupt; resuming with aria2c..."
        fi
    fi

    if [ "$NEED_DL" -eq 1 ]; then
        DL_START="$(date +%s)"
        if command -v aria2c >/dev/null 2>&1; then
            ok "Using aria2c (IPv4, 16 connections, dual Apple CDN mirrors)"
            info "Live speed, progress %, downloaded size, and ETA shown below:"
            echo ""
            aria2c --disable-ipv6=true \
                -x 16 -s 16 -j 1 -k 4M -c \
                --file-allocation=none \
                --max-tries=0 --retry-wait=2 \
                --summary-interval=1 \
                --console-log-level=notice \
                --download-result=full \
                -d "$WORK_DIR" -o "$IPSW_NAME" "$URL1" "$URL2"
        elif command -v curl >/dev/null 2>&1; then
            warn "aria2c not found (install aria2 for up to 10x faster downloads). Falling back to curl."
            curl -4 -L -C - --progress-bar --retry 5 --retry-delay 2 -o "$IPSW_PATH" "$URL1" || \
            curl -4 -L -C - --progress-bar --retry 5 --retry-delay 2 -o "$IPSW_PATH" "$URL2"
        else
            die "Install aria2 (apt/pacman/brew install aria2) or curl first."
        fi
        DL_END="$(date +%s)"
        DL_SECS=$(( DL_END - DL_START )); [ "$DL_SECS" -lt 1 ] && DL_SECS=1
        SZ="$(file_size "$IPSW_PATH")"
        AVG_MB="$(awk -v s="$SZ" -v t="$DL_SECS" 'BEGIN { printf "%.1f", (s/1048576)/t }')"
        ok "Download finished in ${DL_SECS}s (avg ${AVG_MB} MB/s)"

        info "Verifying SHA-256 of $(fmt_bytes "$SZ")..."
        ACTUAL="$(sha256_file "$IPSW_PATH")"
        if [ "$ACTUAL" != "$EXPECTED_SHA256" ]; then
            warn "Expected: $EXPECTED_SHA256"
            warn "Actual:   $ACTUAL"
            die "SHA-256 mismatch!"
        fi
        ok "SHA-256 verified (${ACTUAL:0:16}...)"
    fi
fi

# ---- Step 2: Extract DMGs ----
step 2 "$TOTAL_STEPS" "Extract iOS 16.5 system DMGs"

if [ "$SKIP_DOWNLOAD" -eq 1 ] || [ -n "$SYSTEM_APFS" ]; then
    info "Skipping DMG extraction."
else
    command -v unzip >/dev/null 2>&1 || die "unzip not installed."
    extract_dmg() {
        local idx="$1" inner="$2" out="$3"
        if [ -s "$DMG_DIR/$out" ]; then
            ok "($idx/3) $out already extracted ($(fmt_bytes "$(file_size "$DMG_DIR/$out")"))"
            return 0
        fi
        info "($idx/3) Extracting $inner -> $out ..."
        local t0="$(date +%s)"
        unzip -o -j "$IPSW_PATH" "$inner" -d "$WORK_DIR"
        mv -f "$WORK_DIR/$inner" "$DMG_DIR/$out"
        local dt=$(( $(date +%s) - t0 ))
        ok "($idx/3) $out ready ($(fmt_bytes "$(file_size "$DMG_DIR/$out")") in ${dt}s)"
    }
    extract_dmg 1 "096-04088-077.dmg" "rootfs.dmg"
    extract_dmg 2 "096-04666-078.dmg" "cryptex.dmg"
    extract_dmg 3 "096-03536-083.dmg" "cryptex-app.dmg"
fi

# ---- Step 3: Prepare system.apfs ----
step 3 "$TOTAL_STEPS" "Prepare system.apfs image"

if [ -z "$SYSTEM_APFS" ] && [ -f "$WORK_DIR/system.apfs" ]; then
    SYSTEM_APFS="$WORK_DIR/system.apfs"
fi
if [ -n "$SYSTEM_APFS" ] && [ -f "$SYSTEM_APFS" ]; then
    ok "Found system.apfs: $SYSTEM_APFS ($(fmt_bytes "$(file_size "$SYSTEM_APFS")"))"
elif [ -n "$HAKIOS_ROOT" ] && [ -f "$HAKIOS_ROOT/tools/apfs/mkapfs.py" ]; then
    warn "DMGs ready in $DMG_DIR. Build system.apfs using $HAKIOS_ROOT, then re-run with --system-apfs <file>."
else
    warn "DMGs extracted to $DMG_DIR."
    info "Build system.apfs using the hakios-lancelot APFS builder, then run:"
    printf "    %b./setup-ios165.sh --system-apfs <path-to-system.apfs>%b\n" "$C_WHT" "$C_RST"
fi

if [ "$SKIP_PUSH" -eq 1 ]; then
    ok "Done (--skip-push set). Elapsed: $(( $(date +%s) - START_TS ))s"
    exit 0
fi

# ---- Step 4: Connected rooted Android ADB setup + push ----
step 4 "$TOTAL_STEPS" "Prepare /data/hakios on rooted Android device (ADB)"

command -v adb >/dev/null 2>&1 || die "adb not found on PATH."
if [ -z "$SERIAL" ]; then
    SERIAL="$(adb devices | awk 'NR>1 && $2=="device"{print $1; exit}')"
fi
[ -n "$SERIAL" ] || die "No authorized Android device found. Boot Android with USB debugging enabled."
MODEL="$(adb_cmd shell "getprop ro.product.model" | tr -d '\r')"
UID_OUT="$(adb_cmd shell "su -c id" | tr -d '\r')"
case "$UID_OUT" in
    *uid=0*) ok "Device connected: $MODEL ($SERIAL) — root verified" ;;
    *) die "Root shell required (got: $UID_OUT). Grant root to ADB shell (BakaSU / KernelSU / Magisk)." ;;
esac

adb_cmd shell "su -c 'mkdir -p /data/hakios && chmod 755 /data/hakios'"
AVAIL_KB="$(adb_cmd shell "su -c 'df -k /data | tail -n 1'" | awk '{print $4}' | tr -d '\r')"
ok "/data/hakios/ ready ($(fmt_bytes "$((AVAIL_KB * 1024))") free on /data)"

if [ -n "$SYSTEM_APFS" ] && [ -f "$SYSTEM_APFS" ]; then
    LOCAL_SIZE="$(file_size "$SYSTEM_APFS")"
    NEED_KB="$(( LOCAL_SIZE / 1024 + 524288 ))"
    [ "${AVAIL_KB:-0}" -ge "$NEED_KB" ] || die "Insufficient /data space: need $(fmt_bytes "$((NEED_KB * 1024))"), have $(fmt_bytes "$((AVAIL_KB * 1024))")"
    LOCAL_SHA="$(sha256_file "$SYSTEM_APFS")"
    info "Pushing system.apfs ($(fmt_bytes "$LOCAL_SIZE")) over USB..."
    P0="$(date +%s)"
    adb_cmd push "$SYSTEM_APFS" /data/local/tmp/system.apfs
    adb_cmd shell "su -c 'mv -f /data/local/tmp/system.apfs /data/hakios/system.apfs && chown root:root /data/hakios/system.apfs && chmod 644 /data/hakios/system.apfs && sync'"
    P_SECS=$(( $(date +%s) - P0 )); [ "$P_SECS" -lt 1 ] && P_SECS=1
    P_MB="$(awk -v s="$LOCAL_SIZE" -v t="$P_SECS" 'BEGIN { printf "%.1f", (s/1048576)/t }')"
    ok "Pushed in ${P_SECS}s (${P_MB} MB/s) — verifying on device..."
    DEV_SHA="$(adb_cmd shell "su -c 'sha256sum /data/hakios/system.apfs'" | awk '{print tolower($1)}' | tr -d '\r')"
    [ "$DEV_SHA" = "$LOCAL_SHA" ] || die "On-device SHA-256 mismatch! local=$LOCAL_SHA device=$DEV_SHA"
    ok "/data/hakios/system.apfs verified (${DEV_SHA:0:16}...)"
else
    info "No system.apfs passed yet; /data/hakios/ is created and ready."
fi

# ---- Step 5 (optional): stage device's own /vendor/firmware to my_custom ----
if [ "$STAGE_MY_CUSTOM" -eq 1 ]; then
    step 5 "$TOTAL_STEPS" "Mount my_custom (/mnt/my_custom) & copy device firmware"
    adb_cmd shell "su -mm -c '
set -e
DEV=/dev/block/by-name/my_custom
[ -b \"\$DEV\" ] || { echo \"my_custom partition not found\"; exit 1; }
mkdir -p /mnt/my_custom
grep -q \" /mnt/my_custom \" /proc/mounts || mount -t ext4 -o rw,noatime \"\$DEV\" /mnt/my_custom
mkdir -p /mnt/my_custom/fw /mnt/my_custom/logs /mnt/my_custom/dualcore
COUNT=0
for f in WIFI_RAM_CODE_soc1_0_2a_1.bin soc1_0_patch_mcu_2a_1_hdr.bin soc1_0_ram_mcu_2a_1_hdr.bin \
         soc1_0_ram_wifi_2a_1_hdr.bin soc1_0_ram_bt_2a_1_hdr.bin WMT_SOC.cfg wifi.cfg \
         aw87339_kspk.bin aw87339_voicespk.bin; do
    if [ -f \"/vendor/firmware/\$f\" ]; then
        cp -f \"/vendor/firmware/\$f\" \"/mnt/my_custom/fw/\$f\"
        COUNT=\$((COUNT + 1))
    fi
done
chmod 644 /mnt/my_custom/fw/* 2>/dev/null || true
chmod 755 /mnt/my_custom/fw /mnt/my_custom/logs /mnt/my_custom/dualcore
if [ -d /data/adb ]; then
    mkdir -p /data/adb/service.d
    cat <<\"EOS\" > /data/adb/service.d/99-dualcore-mycustom.sh
#!/system/bin/sh
if [ -b /dev/block/by-name/my_custom ]; then
    mkdir -p /mnt/my_custom
    grep -q \" /mnt/my_custom \" /proc/mounts || mount -t ext4 -o rw,noatime /dev/block/by-name/my_custom /mnt/my_custom
fi
EOS
    chmod 755 /data/adb/service.d/99-dualcore-mycustom.sh
fi
sync
echo \"Staged \$COUNT firmware files -> /mnt/my_custom/fw/\"
'"
    ok "my_custom mounted at /mnt/my_custom (auto-mounts on boot via service.d)"
fi

ELAPSED=$(( $(date +%s) - START_TS ))
printf "\n%b  +------------------------------------------------------------+%b\n" "$C_GRN" "$C_RST"
printf "%b  |  ALL DONE in %5ds  —  Ready to flash DualCore & boot!    |%b\n" "$C_GRN" "$ELAPSED" "$C_RST"
printf "%b  +------------------------------------------------------------+%b\n\n" "$C_GRN" "$C_RST"
