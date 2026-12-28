<div align="center">

<img src="docs/dualcore-logo.png" alt="DualCore Logo" width="140" />

# DualCore · hakios-rmx2001

**iOS 16.5 (XNU `22.5.0`) + DualCore Boot Manager for Realme 6 (`RMX2001` / MT6785T)**

[![Device](https://img.shields.io/badge/device-Realme%206%20(RMX2001)-3DDC84?style=flat-square)](#hardware-status)
[![SoC](https://img.shields.io/badge/SoC-Helio%20G90T%20(MT6785T)-1F2937?style=flat-square)](#hardware-status)
[![Kernel](https://img.shields.io/badge/XNU-8796.121.2%20%2F%20iOS%2016.5-E8F1FF?style=flat-square&logoColor=black)](#hardware-status)
[![GPU](https://img.shields.io/badge/GPU-Mali--G76%20MC4%20(Panfrost)-38BDF8?style=flat-square)](#hardware-status)
[![License](https://img.shields.io/badge/license-MIT-64748B?style=flat-square)](LICENSE)

*Boots directly to the iOS 16.5 SpringBoard home screen on real hardware — zero wipe, zero repartitioning, with an interactive Android / iOS / Recovery / Fastboot boot selector.*

**[⬇ Download Latest Release (`v0.1.0-alpha`)](https://github.com/itzlalpekhlua/hakios-rmx2001/releases/latest)** — flash `DualCore-v21-RMX2001-AnyKernel.zip` in TWRP on **any** RMX2001 ROM/kernel (keeps your own Android kernel, ramdisk, and dtb!).

</div>

---

## DualCore Boot Manager

Lives safely inside the `32 MiB` `boot` partition (`/dev/block/sdc43`) — never touches MediaTek's signed `preloader` or `lk` partitions.

- **4 boot targets:**
  - **Android** — Direct `chain_android()` handoff (`Default ROM`, zero extra reboot)
  - **iOS 16.5** — XNU kernel + `root.apfs`, mounting `/data/hakios/system.apfs`
  - **Recovery** — `MT6359` `RTC_PDN1` `[5:4] = 0x1` → warm reboot into TWRP
  - **Fastboot** — `MT6359` `RTC_PDN1` `bit 13 = 1` → warm reboot into bootloader
- **Controls:** `Vol Up / Vol Down` moves selection · `Power` boots immediately (auto-boot timeout removed via `loader_return_after=0` since hardware buttons are fully working)
- **Bare-metal UI:** Custom `200×200` DualCore emblem + 4 anti-aliased `72×72` icons (`21.7 KB` RLE RGB565 in [`mtkloader/dualcore_logos.h`](mtkloader/dualcore_logos.h))
- **USB-C Serial Console:** Live polled PIO CDC-ACM driver for `usb3@11200000` (`MTU3`/`SSUSB`) in [`mtkloader/mtk_usb_cdc.h`](mtkloader/mtk_usb_cdc.h) — enumerates natively as `COMx` / `ttyACM` (`VID_1209:PID_DC01`, zero drivers required)

---

## Hardware Status

| Subsystem | Status | Details |
|---|---|---|
| **DualCore Boot Manager** | ✅ Working | Custom logo, debounced buttons, Android / iOS / Recovery / Fastboot (`loader_return_after=0`, no auto-boot timeout) |
| **XNU / iOS 16.5 Boot** | ✅ Working | 7-core SMP (`cpus=7`: 2× A76 + 5× A55); reaches SpringBoard via `/data/hakios/system.apfs` |
| **Display (`1080×2400`)** | ✅ Working | `750×1624` scaled via `fbscale=2 fbfit=2` to fill 100% height (`fbfit=1` clears punch-hole) |
| **Mali-G76 MC4 GPU** | ✅ Working | Step `6/6`, 4-level / 48-bit MMU, Mesa `25.0.7` Panfrost (`7.5 ms/frame` avg at `270 MHz`) |
| **Hardware Buttons** | ✅ Working | Power (`MT6359 0x2a` bit 1), Vol Up (`0x2a` bit 3), Vol Down (`kpd 0xfbfd`); `power_exit=5` returns to Android |
| **Battery & Charging** | ✅ Working | `MT6359 BATADC` (`COUNT_NV=192261`) + `CHR_CON0` plug/unplug (`500 ms` poll) + RTC handoff % |
| **Touch (`NT36672C_NF`)** | ✅ Working | `HW SPI3` (`0x11013000`), `nvt_read_nopage` `EVENT_BUF` polling (`500 µs` IRQ, `TIANMA` panel, CRC-clean) |
| **Speaker Audio** | ✅ Working | `MT6785 AFE` (`0x11210000`) + `MT6359` 3rd DAC + `AW87339@0x58` + `mediaserverd` (`mtkafe=4`); volume slider works |
| **Wi-Fi (`MT6631` CONNSYS)** | ✅ Working | Steps 1–17 live: `wmt_drv`-verified `MT6785` pinmux/AFE/A-die `0x6631`, `WIFI_RXD_SIZE=20`, `CMD_ID_SET_DOMAIN_INFO`, fixed TX rate on mgmt frames, HT/WMM IEs, `wifid` + `configd` + `mDNSResponder` + `trustd` + `securityd`. 5 GHz WPA2 joins in `~381 ms` with encrypted data & IPv4; minor: status bar signal bars inaccurate |
| **RTC / Date & Time** | ✅ Working | `mtkrtc=1` reads real UTC clock from `MT6359` PMIC RTC (`0x0592..0x059e`) at boot + `com.apple.timed`, `tzd`, `tzlinkd`, `sntpd` |
| **Wallpaper (HEIC)** | ✅ Working | `com.apple.PosterBoard` + `com.apple.PaperBoard` LaunchAngels with `libredwood-sb.dylib` (`CollectionsPoster`) and `sb_wallpaper=0` |
| **USB-C Serial (`SSUSB`)** | ✅ Working | Live `mtkloader` + XNU console over polled PIO CDC-ACM (`VID_1209:PID_DC01`, `COMx` / `ttyACM`) |
| **GPU DVFS (`270→735/850 MHz`)** | ⬜ TODO | OPP table verified in [`docs/HARDWARE_MAP.md`](docs/HARDWARE_MAP.md); needs `redwood_pwrap_lock()` around PMIC writes |
| **Power-Button Wake** | ⬜ TODO | Locking blanks framebuffer (`sid == 0`); wake stays black |
| **Wi-Fi Status Bar Icon** | ⬜ Minor | Connectivity & data work cleanly; status bar signal bars do not yet reflect live strength accurately |

---

## Recent Fixes (`v21` → `v34`)

- **Touch (`v21`–`v22`):** Polished `NT36672C_NF` `EVENT_BUF` polling (`redwood_nvt.c`) with clean CRC reads and trimmed debug logging.
- **Speaker Audio (`v26`):** Added `MT6785` AFE PCM (`0x11210000`) + `MT6359` 3rd DAC + `AW87339@0x58` speaker amp (`mtkafe=4`) with `mediaserverd` — sound output and volume slider work.
- **DualCore Timeout Removed:** Switched to `-DXNU_RETURN_AFTER='"0"'` (`loader_return_after=0`) so iOS no longer auto-returns to Android (`power_exit=5` stays enabled).
- **Wi-Fi Bring-Up & Join (`v27`–`v33b`):**
  - Replaced legacy `MT6768` register offsets with verified `MT6785` CONNSYS pinmux (`0x10005430/440`, `0x11ea0000`), EMI remap (`INFRA+0x380/388`), A-die/AFE registers (`0x180b3034`, `0x180c1200/204`, `0x18004160`, `0x180c1600`), `VCN18` (`0x1c2e=0x8001`) + `VCN33_1` only, and `XO_WCN` (`0x0458=1`).
  - Fixed `MT6785` normal RX descriptor size (`WIFI_RXD_SIZE = 20` while keeping `INIT_RXD_SIZE = 16` for FW download).
  - Added `wifid`, `configd`, `mDNSResponder`, `mDNSResponderHelper`, `trustd`, `securityd`, `nsurlsessiond`, and `cfnetworkagent` to `root.apfs`.
  - Fixed **5 GHz auth** & **2.4 GHz assoc** (`v33b`): enabled `TX_DESC_FIXED_RATE` + `wf_lowest_rate()` (`0x4b` OFDM 6M / `0x00` CCK 1M), lifetime (`0x3d`), and force-TX (`0x10`) on management frames; added `CMD_ID_SET_DOMAIN_INFO` (`0x0f`); filled `STA_RECORD` defaults; included HT Capabilities (`IE 45`) and WMM Info (`0xdd`) in Assoc Request.
  - Verified live `5 GHz` (`ch 149`) WPA2 join in `381 ms` with encrypted RX/TX and IPv4.
- **RTC / Date & Time (`v34`):** Enabled `mtkrtc=1` (reads real UTC time from `MT6359` PMIC RTC `0x0592..0x059e` at boot) and added `com.apple.timed`, `com.apple.timezoneupdates.tzd`, `com.apple.tzlinkd`, and `com.apple.sntpd`.
- **iOS 16 HEIC Wallpaper (`v34`):** Added `com.apple.PosterBoard` and `com.apple.PaperBoard` LaunchAngels, injected `libredwood-sb.dylib` into `CollectionsPoster PosterBoard PaperBoard`, and enabled `sb_wallpaper=0`.
- **Wi-Fi Metadata (`v34`):** Answered `COUNTRY_CODE` (`51`), `RATE` (`8`), `PHY_MODE` (`14`), and `MCS` (`57`) in `redwood_apple80211.c`, updated live beacon RSSI in `redwood_mtkwifi.c`, and extended initial `bars refresh` posts (note: status bar icon still displays inaccurately).
- **`my_custom` Storage:** `256 MiB` unused `ext4` partition (`/dev/block/sdc27`) mounted at `/mnt/my_custom` for staging device firmware blobs cleanly.

---

## iOS 16.5 Auto-Setup (Windows & Linux)

Requires a connected Android device with **USB debugging** and a **root shell** (`BakaSU` / `KernelSU` / `Magisk`). Uses **`aria2c`** (16 IPv4 connections across dual Apple CDN mirrors, with live speed, progress %, and ETA) to download `iPhone10,3,iPhone10,6_16.5_20F66_Restore.ipsw`, verifies SHA-256, extracts the 3 DMGs (`rootfs.dmg`, `cryptex.dmg`, `cryptex-app.dmg`), creates `/data/hakios/` on the phone, and pushes/verifies `system.apfs` when present:

**Windows (PowerShell):**
```powershell
irm https://raw.githubusercontent.com/itzlalpekhlua/hakios-rmx2001/main/tools/setup-ios165/setup-ios165.ps1 -OutFile setup-ios165.ps1
.\setup-ios165.ps1
# With an already-built system.apfs (+ optional my_custom firmware staging):
.\setup-ios165.ps1 -SystemApfs .\system.apfs -StageMyCustom
```

**Linux / macOS:**
```bash
curl -fsSLO https://raw.githubusercontent.com/itzlalpekhlua/hakios-rmx2001/main/tools/setup-ios165/setup-ios165.sh
chmod +x setup-ios165.sh
./setup-ios165.sh
# With an already-built system.apfs (+ optional my_custom firmware staging):
./setup-ios165.sh --system-apfs ./system.apfs --stage-my-custom
```

> `system.apfs` is generated locally from Apple's official IPSW (not redistributed here). On Windows, `aria2c` auto-installs via `winget` if missing.

---

## Repository Structure

```text
mtkloader/          Bare-metal ARM64 loader, DualCore UI, RLE logos, SSUSB CDC-ACM driver
xnu-drivers/        RMX2001 XNU drivers (Mali-G76, NT36672C, AFE audio, CONNSYS/MT6631 Wi-Fi, apple80211, keys, battery/RTC, framebuffer)
patches/            Unified diffs against upstream hakios-lancelot
tools/              Helper scripts (setup-ios165, anykernel, gen_nvtfw.py)
docs/               DualCore logo asset & verified MT6785T hardware register map
```

---

## Build

Requires the upstream `hakios-lancelot` XNU tree (`xnu-8796.121.2`) and `clang` + `ld.lld` (or `zig ld.lld`).

```bash
# Generate device-specific headers from your own RMX2001 first:
python3 tools/gen_nvtfw.py path/to/FW_NT36672C_NF_JDI.bin mtkloader/nvtfw.h
# (+ mtkloader/begonia_extents.h from your /data/hakios/system.apfs fiemap extents)

# 1. Build XNU (copy xnu-drivers/* or apply patches/)
./xnu-build.sh

# 2. Build DualCore + mtkloader
cd mtkloader
./build.sh \
  -DXNU_CORES=7 \
  -DXNU_RETURN_AFTER='"0"' \
  -DXNU_EXTRA_ARGS='"cpus=7 fbscale=2 fbfit=2 touchscreen=4 buttons=4 power_exit=5 mtkbatt=1 mtkrtc=1 mali=1 mtkafe=4 connsys_step=17 wifi_file=0 sb_wallpaper=0 usbserial=1 max_cpumon_percentage=100"'

# 3. Pack boot image (pass your stock or rooted Android boot.img)
python3 path/to/mkpayload.py -o payload.bin kernel=path/to/mach.development.bcm2837 ramdisk=path/to/root.apfs
python3 path/to/chainboot.py path/to/android-boot.img mtkloader/mtkloader.bin out.img payload.bin
```

> Mesa `25.0.7` built with `DRIVERS=softpipe,panfrost` (`libOSMesa.8.dylib` inside `root.apfs`) enables hardware Mali-G76 MC4 rendering.

---

## Contributing

PRs and issues welcome! Highest-impact areas right now:
- **Wi-Fi Status Bar Bars:** Investigate why SpringBoard's Wi-Fi signal indicator does not match live RSSI/SNR (`redwood_apple80211.c`)
- **GPU DVFS:** Scale `Mali-G76 MC4` from `270 MHz` to `735 / 850 MHz` safely with `redwood_pwrap_lock()`
- **Power-Button Wake:** Fix black screen on wake after locking blanks the framebuffer (`sid == 0`)
- **MTK Wi-Fi Polish:** Break out IPv6 (`0x86dd`) in `wf_rx_ethernet()` stats, verify 2.4 GHz association live, and wire `COUNTRY_CODE` dynamically to `CMD_ID_SET_DOMAIN_INFO`

See [`docs/HARDWARE_MAP.md`](docs/HARDWARE_MAP.md) for verified MMIO addresses, GPIO pins, OPP tables, and RTC reboot flags.

---

## Credits & License

Built on `hakios`, `hakios-lancelot`, `hakios-rmx2042`, `ios-begonia`, and the Realme 6 (`RMX2001`) community kernel sources. Released under the [MIT License](LICENSE).

*Experimental research port — flash at your own risk and always keep a backup of your stock `boot` partition.*
