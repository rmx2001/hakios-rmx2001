# hakios-rmx2001

Experimental **iOS 16.5 / XNU (`xnu-8796.121.2`)** dual-boot port for the **Realme 6 (`RMX2001`, MediaTek MT6785T / Helio G90T, 6 GB RAM)**, built on top of `hakios`, `hakios-lancelot`, and `ios-begonia`.

> **Status: Boots to iOS 16.5 SpringBoard Home Screen on real hardware** — zero wipe, zero GPT repartitioning, Android remains the default silent boot. Looking for contributors to help finish **touch reporting**, **audio**, **Wi-Fi**, **display wake**, and **GPU DVFS**!

## What Works & What Doesn't

| Subsystem | Status | Notes |
|---|---|---|
| **XNU Boot & Dual-Boot** | Working | Chainbooted via `mtkloader` (`32 MiB` boot partition), `system.apfs` read from `/data/hakios/system.apfs` |
| **Display (`1080×2400`)** | Working | `fbscale=2 fbfit=2` fills 100% height (`~14 px` side crop); `fbfit=1` bottom-aligned option clears punch-hole |
| **Mali-G76 MC4 GPU** | Working | Reaches **step 6/6**, 4-level / 48-bit MMU (`TRANSCFG = 6 \| (7 << 6)`), **Mesa 25.0.7 Panfrost** (`libOSMesa.8.dylib`), ~25% busy at `270 MHz` (`86–115 µs/job`) |
| **Hardware Buttons** | Working | Power (`MT6359 TOPSTATUS 0x2a` bit 1), Volume Up (`PMIC 0x6`), Volume Down (`kpd 0xfbfd`) all register in `mtkkeys`; `power_exit=5` returns to Android |
| **Battery & Charging** | Working | `MT6359 CHR_CON0` bit 0 plug/unplug detection (`500 ms` edge poll) + RTC handoff %. Voltage `BATADC` divider still uses `MT6358` math |
| **Touch (`NT36672C_NF`)** | **Help Wanted** | `HW SPI3 (0x11013000)` verified (`chipID = 0C 00 00 72 66 03`, `1080×2400`, `16×36`), `GPIO 1` IRQ fires on every tap (`il=50→165`). Currently `nvt_read(0x22D00, buf, 65)` returns `0af510240438/b5` (`FW_INFO` at `0x22D78` instead of event buffer!) — `v12` is testing `hw16` vs `hw65` vs bit-bang `bb16` |
| **Power-Button Wake** | Broken | Locking blanks the framebuffer (`sid == 0`), waking stays black |
| **GPU DVFS (`270→735/850 MHz`)** | TODO | Earlier attempt forgot `redwood_pwrap_lock()` around `PWRAP WACS2`. Live Android OPP table verified in `docs/HARDWARE_MAP.md` |
| **Audio (`MT6785` + `MT6359`)** | Not Started | `redwood_rmxaudio.c` is `MT6768`/`MT6358` beep-only; real `11210000.mt6785-afe-pcm` driver needed |
| **Wi-Fi (`MT6631` CONNSYS)** | Not Started | Firmware (~9.5 MB) is too large for the `32 MiB` boot partition; needs loading from `/data/hakios/` |
| **Stock iOS 16 Wallpaper** | Black | HEIC wallpaper requires software HEVC decode (`inject_media.c`) |

## Biggest Open Issue (Touch — Great First PR!)

Latest on-device diagnostic (`v10diag` / `v11diag`) showed:
```
nvt: r=0 d=0 u=0 il=165 bad=8570 nz=8570 0af510240438/b5
```
- `il` (`GPIO 1` active-low IRQ) increments every single time the screen is touched.
- `0x0a 0xf5 0x10 0x24 0x04 0x38` is **literally `FW_INFO` (`0x22D78`: `0a f5`, `16×36`, `0x0438 = 1080`)** instead of `EVENT_BUF` (`0x22D00`)!
- On `RMX2001`'s `NT36672C_NF`, `0x13` is `CMD_OPEN_BLACK_GESTURE` (NOT wake!), which we already removed in `v9+`.
- Removing `0x13` cleared `b` briefly to `000000000000/00` (`bad=0 re=0`), then `v10diag` saw `0af510240438/b5` again.
- `v12` checks `hw16` (no `PAUSE_EN`), `hw65` (paused >32 B), and `bb16` (bit-bang `SPI3`) side-by-side.

Also note on firmware blobs: even though `/proc/cmdline` says `lcm=1-nt36672c_tianma-fps=6006`, live Android `/proc/touchpanel/` and `touch2` both report **`FW:0xa`** (`0x0a/0xf5`), which matches `FW_NT36672C_NF_JDI.bin` (`FW_NT36672C_NF_TIANMA.bin` is `0x0b/0xf4`).

## Repository Layout

```
mtkloader/          Bare-metal ARM64 chainloader for RMX2001 (MT6785T)
xnu-drivers/        Modified XNU drivers (touch, Mali-G76, keys, battery, framebuffer)
patches/            Unified diffs against upstream hakios-lancelot
tools/gen_nvtfw.py  Generates mtkloader/nvtfw.h from YOUR OWN phone's firmware blob
docs/HARDWARE_MAP.md  Verified pins, MMIO addresses, GPU OPP table, pstore, and notes
```

## No Proprietary Files Included

This repo contains **no** Apple files (no IPSW, `system.apfs`, `root.apfs`, SDKs), **no** Realme/Novatek firmware blobs (`FW_NT36672C_NF_*.bin`, `nvtfw.h`), **no** device-specific extent tables (`begonia_extents.h`), and **no** boot images.

### Generating `mtkloader/nvtfw.h` from your own device
Pull the matching Novatek firmware from your own `RMX2001` (`/vendor/firmware/tp/19661/FW_NT36672C_NF_JDI.bin` or `FW_NT36672C_NF_TIANMA.bin`), then run:
```bash
python3 tools/gen_nvtfw.py path/to/FW_NT36672C_NF_JDI.bin mtkloader/nvtfw.h
```
You must also generate `mtkloader/begonia_extents.h` for your own `/data/hakios/system.apfs` using your file's `fiemap` extents.

## Building

Requires the upstream `hakios-lancelot` XNU build environment (`xnu-8796.121.2`) and `clang` + `ld.lld` (or `zig ld.lld`) for `mtkloader`:

```bash
# 1. Copy xnu-drivers/* into hakios-lancelot/xnu-src/xnu-8796.121.2/ (or apply patches/)
# 2. Build XNU
./xnu-build.sh

# 3. Build mtkloader (generate mtkloader/nvtfw.h and begonia_extents.h first)
cd mtkloader
./build.sh \
  -DXNU_CORES=4 \
  -DXNU_WDT_SECONDS=0 \
  -DXNU_RETURN_AFTER='"600"' \
  -DXNU_EXTRA_ARGS='"cpus=4 fbscale=2 fbfit=2 touchscreen=4 buttons=4 power_exit=5 mtkbatt=1 mali=1 max_cpumon_percentage=100"'

# 4. Pack payload + chainboot image (using your own Android boot.img as base)
python3 path/to/mkpayload.py -o payload.bin kernel=path/to/mach.development.bcm2837 ramdisk=path/to/root.apfs
python3 path/to/chainboot.py path/to/android-boot.img mtkloader/mtkloader.bin out.img payload.bin
```

> **Note:** Build **Mesa 25.0.7 (`DRIVERS=softpipe,panfrost`)** into `root.apfs` as `libOSMesa.8.dylib` for hardware Mali-G76 MC4 acceleration.

## Contributing

PRs and issues are very welcome! Especially helpful:
- Diagnosing `nvt_read(0x22D00)` returning `FW_INFO` (`0af510240438/b5`) / clean `FW_NT36672C_NF_JDI.bin` SRAM upload
- Adding `redwood_pwrap_lock()`-safe GPU OPP scaling (`270 → 735 / 850 MHz`)
- Fixing `MT6359` `BATADC` voltage-to-percent formula in `redwood_mtkbatt.c`
- Fixing display wake after Power-button lock
- Porting `MT6631` CONNSYS Wi-Fi (loading FW from `/data/hakios/`) and `MT6785` + `MT6359` audio

## Credits

- `hakios` / `hakios-lancelot` / `hakios-rmx2042` / `ios-begonia` projects and contributors
- Realme 6 (`RMX2001`) community kernel sources (`NT36672C_noflash`, `clk-mt6785`)

## Disclaimer

This is an experimental research port. Flash at your own risk and always keep a verified backup of your stock `boot` partition (`/dev/block/sdc43`).

## License

See [LICENSE](LICENSE).
