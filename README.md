<div align="center">

<img src="docs/dualcore-banner.jpg" alt="DualCore · iOS 16.5 & UEFI for Realme 6" width="100%" />

# hakios-rmx2001

iOS 16.5 (XNU `22.5.0`) + DualCore boot manager for Realme 6 (`RMX2001` / `MT6785T`).

[![Release](https://img.shields.io/github/v/release/rmx2001/hakios-rmx2001?style=flat-square&label=release)](https://github.com/rmx2001/hakios-rmx2001/releases/latest)
[![License](https://img.shields.io/badge/license-MIT-64748B?style=flat-square)](LICENSE)

</div>

---

## Status

| Subsystem | Status | Notes |
|---|---|---|
| DualCore boot manager | ✅ | Android / iOS / Recovery / Fastboot inside `boot` (`sdc43`) |
| XNU / iOS 16.5 | ✅ | 7-core SMP, SpringBoard, persistent `/private/var` (`varstore.img`) |
| Display (`1080×2400`) | ✅ | `fbscale=2 fbfit=2`, `60 Hz` |
| Mali-G76 MC4 + DVFS | ✅ | Panfrost/Metal, `850 MHz` GPU, `1.9 GHz` CPU boost, adaptive `wait_job()` |
| Touch (`NT36672C`) | ✅ | `SPI3` `EVENT_BUF` polling |
| Buttons / Battery / RTC | ✅ | `MT6359` keys, `BATADC` (`COUNT_NV=192261`), `VBUS`/`BAT_TEMP`, UTC clock |
| Speaker Audio | ✅ | `MT6785 AFE` + `AW87339` |
| Wi-Fi (`MT6631`) | ✅ | 5 GHz WPA2, multicast RX, `wifid` + `mDNSResponder` |
| Bluetooth | ✅ | Working (`aks_restore` + `keybagd`) |
| Sensors (`SCP`) | 🟡 | Accel live; gyro/mag/ALS/prox/orient queued in `redwood_scp.c` |
| Vibrator / Torch / HW | 🟡 | `MT6359` vibr, `MT6360` torch, `ACCDET`, `DISP_PWM0`, `therm_ctrl` queued |
| USB-C Serial (`SSUSB`) | ✅ | CDC-ACM console (`VID_1209:PID_DC01`) + screenshot snap |
| Sideloading | 🟡 | `lockdownd` (`62078`) running; TrollStore `persona 99` (`tsboot`) path identified |
| Control Center icons | 🟡 | 7 `CAShapeLayer` icons missing under Metal |
| Cameras (`S5KGW1`/`S5K3P9SP`) | 🟡 | Live `WL2864C` power sequence + IDs verified; `redwood_cam.c` probe queued |
| Cellular (`eccci` / `MD1`) | 🟡 | `MD1` `on=1 unprot=1 boot_stats=0x5443000c`; `step2` tag dump + `MD_CCIF0` queued |

## Quick Setup

Requires Android with USB debugging + root.

```powershell
# Windows (PowerShell)
irm https://raw.githubusercontent.com/rmx2001/hakios-rmx2001/main/tools/setup-ios165/setup-ios165.ps1 -OutFile setup-ios165.ps1
.\setup-ios165.ps1
```

```bash
# Linux / macOS
curl -fsSLO https://raw.githubusercontent.com/rmx2001/hakios-rmx2001/main/tools/setup-ios165/setup-ios165.sh
chmod +x setup-ios165.sh && ./setup-ios165.sh
```

Flash `DualCore-v21-RMX2001-AnyKernel.zip` from [Releases](https://github.com/rmx2001/hakios-rmx2001/releases/latest) in TWRP (keeps your own Android kernel/ramdisk/dtb).

## Structure

- `mtkloader/` — ARM64 loader, DualCore UI, SSUSB CDC-ACM
- `xnu-drivers/` — RMX2001 XNU drivers
- `patches/` — diffs against upstream `hakios-lancelot`
- `tools/` — setup, AnyKernel, firmware header generator
- `docs/` — [`HARDWARE_MAP.md`](docs/HARDWARE_MAP.md) & assets

## Build

Requires `hakios-lancelot` (`xnu-8796.121.2`) and `clang` + `ld.lld` (or `zig ld.lld`).

```bash
python3 tools/gen_nvtfw.py <FW_NT36672C_NF_JDI.bin> mtkloader/nvtfw.h
./xnu-build.sh
cd mtkloader && ./build.sh -DXNU_CORES=7 -DXNU_RETURN_AFTER='"0"'
```

## License

MIT — built on `hakios`, `hakios-lancelot`, `hakios-rmx2042`, and `ios-begonia`. Experimental; keep a backup of your stock `boot` image.
