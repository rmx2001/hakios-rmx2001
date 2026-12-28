# RMX2001 (MT6785T / Helio G90T) Verified Hardware Map

Every address and pin below was verified on a real **Realme 6 (`RMX2001`, RUI 1.0 bootloader, 6 GB RAM)** running Android 11 / Nusantara ROM and XNU `22.5.0` (`xnu-8796.121.2`).

## Partitions & Reserved Memory
- **Boot partition**: `/dev/block/sdc43` (`32 MiB`)
- **Userdata (`ext4`)**: `/dev/block/sdc51` (`system.apfs` stored at `/data/hakios/system.apfs`, unencrypted plaintext)
- **`pstore` (`mblock-10-pstore`)**: `0x4d010000`, size `0x000e0000`
  - Console zone: `0x4d09f000` (`0x40000` bytes)
  - Pmsg zone: `0x4d0e0000` (`0x10000` bytes)
- **`ram_console` (`mblock-9-ram_console`)**: `0x4d000000` (`0x10000` bytes)
- **Display**: `1080×2400` Tianma incell (`lcm=1-nt36672c_tianma-fps=6006`), `OVL0` `0x14008000`

## Touch (`NT36672C_NF`, `HW SPI3`)
- **Controller**: `SPI3` at `0x11013000`, `PAD_SEL = 0` (`SPI3_A`), `INFRACFG_AO_SPI3_CG = infra + 0xa8` bit `10`
- **Pins** (verified from `/sys/devices/platform/pinctrl/mt_gpio`):
  - `MO` = `GPIO 150` (func 1)
  - `CS` = `GPIO 153` (func 1)
  - `CLK` = `GPIO 165` (func 1)
  - `MI` = `GPIO 166` (func 1, `iocfg_rt 0x11ea0000` `IES+0x60` bit 5)
  - `IRQ` = `GPIO 1` (func 0, input, active-low, `iocfg_lt 0x11f20000` `IES+0x40 / PD+0x60 / PU+0x80` bit 4)
  - `RST` = `GPIO 2` (func 0, **kept HIGH** to protect incell LCD; `lcd-reset-gpio = GPIO 44`)
- **Silicon ID (`0x1F64E`)**: `0C 00 00 72 66 03` (verified on all 6 probe modes)
- **Memory map (`NT36675_memory_map`, `support_hw_crc = 2`)**:
  - `EVENT_BUF = 0x22D00` (`HOST_CMD = 0x50`, `RESET_COMPLETE = 0x60`, `FWINFO = 0x78`, `PROJECTID = 0x9A`)
  - `SWRST_N8 = 0x3F0FE`, `SPI_READ_FAST = 0x3F310` (write `0x69`), `BOOT_RDY = 0x3F10D`, `BLD_CRC_EN = 0x3F30E`
  - 3-byte `ILM_LEN = 0x3F118`, `DLM_LEN = 0x3F130`
- **Important warning**: `0x13` is **`CMD_OPEN_BLACK_GESTURE`**, NOT wake! (`0x11` is `CMD_ENTER_SLEEP`.)
- **Firmware blobs in `/vendor/firmware/tp/19661/`**:
  - `FW_NT36672C_NF_TIANMA.bin` (`0x0b / 0xf4`, `ILM 0x1209b crc 0x161929f5`, `DLM 0x430f crc 0x094204d2`)
  - `FW_NT36672C_NF_JDI.bin` (`0x0a / 0xf5`, `ILM 0x11b5b crc 0x99fff1aa`, `DLM 0x430f crc 0x675ce2df`) — **matches live Android `FW:0xa` and `touch2` `fw=0xa/0xf5`**

## GPU (`Mali-G76 MC4`, `0x7211`)
- `MALI_PHYS = 0x13040000`, `MFGCFG_PHYS = 0x13fbf000`, `SPM_PHYS = 0x10006000`
- `PWR_STATUS = 0x160`, `PWR_STATUS_2ND = 0x164`
- 6 SPM domains:
  - `MFG_ASYNC` (`0x328`, bit 4, 0 sram)
  - `MFG` (`0x32c`, bit 7, 2 sram)
  - `MFG_CORE0` (`0x330`, bit 20, 1 sram)
  - `MFG_CORE1` (`0x334`, bit 22, 1 sram)
  - `MFG_CORE2` (`0x338`, bit 23, 1 sram)
  - `MFG_CORE3` (`0x350`, bit 13, 1 sram)
- `MMU_FEATURES = 0x2830`: **48-bit VA, 4-level AArch64 4K page tables** (`TRANSCFG = 6 | (7 << 6)`)
- G76 config writes before power-on: `0xf04 |= (1 << 17)`, `0xf00 = (0xf00 & ~(0x3f << 16)) | (15 << 16)`
- **Live Android `/proc/gpufreq/` OPPs**:
  - Boot (OPP 30): `270 MHz` @ `VGPU 612.5 mV` / `VSRAM_GPU 850 mV`
  - OPP 08: `735 MHz` @ `750 mV` / `850 mV`
  - OPP 00: `850 MHz` @ `800 mV` / `900 mV`

## Buttons (`MT6359` + `kp@10010000`)
- `PWRAP = 0x1000d000` (**ALWAYS** take `redwood_pwrap_lock()` / `redwood_pwrap_unlock()` around `WACS2`!)
- `MT6359_TOPSTATUS = 0x2a`:
  - `PWRKEY_DEB` (bit 1, active-low) — Power button (verified)
  - `HOMEKEY_DEB` (bit 3, active-low) — Volume Up (verified: `PMIC 0x6`)
- `KP_MEM1` (`0x10010004`):
  - Volume Down seen at `0xfbfd` (bit 1 active-low)
- Live `mt_gpio`:
  - `059: 1001001111 (0 1)` (`MODE 1` keypad, pull-up)
  - `060: 0001001100 (0 0)` (`MODE 0` GPIO, pull-down, `DIN=1`)

## Battery & PMIC (`MT6359`)
- `CHR_CON0 = 0x0a88`: bit `0` (`RGS_CHRDET`) detects charger plug/unplug (`500 ms` edge poll)
- `HWCID = 0x5920`
- `VSRAM_GPU`: `0x14a6` / `0x14a8`
- `VGPU11`: `0x15a6` / `0x15a8` / `0x15ac`
- `BATADC` conversion still uses `MT6358` divider (reports `0.00%` by voltage; RTC handoff % works)

## DualCore RTC Reboot Flags (`MT6359`, from `wd_api.c` / `mtk_rtc_hal.c`)
- `MT6359_RTC_BBPU = 0x0588` (`CBUSY` bit `6`), `RTC_PROT = 0x05bc` (unlock `0x586a`, `0x9136`), `RTC_WRTGR = 0x05c2`
- `MT6359_RTC_PDN1 = 0x05b4`:
  - **Recovery**: bits `[5:4] = 0x1` (`0x0010`) + `WRTGR` → `wdt_reset()`
  - **Fastboot**: bit `13 = 1` (`0x2000`) + `WRTGR` → `wdt_reset()`

## USB 2.0/3.0 Device Controller (`MTU3` / `SSUSB`)
- `SSUSB MAC`: `0x11200000` (`DEV +0x1000`, `EPCTL_CSR +0x1800`, `USB2_CSR +0x3400`)
- `SSUSB IPPC`: `0x11203e00`
- `U2PHY` (`usbphy0 @ 0x11e40000`, `COM_BASE = +0x300`): `0x11e40300` (`ACR6 +0x18`, `ACR4 +0x20`, `DTM0 +0x68`, `DTM1 +0x6c`)
- Clock gate: `INFRACFG_AO_USB_CG` = `0x100010a8` (`MODULE_SW_CG_2_CLR`) bit `1`
