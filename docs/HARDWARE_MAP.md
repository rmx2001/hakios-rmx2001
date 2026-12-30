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

## Vibrator / Haptics (`MT6359`)
- `LDO_VIBR_CON0 = 0x1d4a` (bit `0`: `RG_LDO_VIBR_EN`)
- `VIBR_ANA_CON0 = 0x1fb0` (bits `[11:8]`: `RG_VIBR_VOSEL`; DT default `0x0b` = `3.0 V`, `vib_timer = 30 ms`)

## Rear LED Torch / Charger PMU (`MT6360`, `I2C5`)
- Bus: `i2c5@11016000` (`SCL = GPIO 28`, `SDA = GPIO 29`, `MODE 1` pull-up)
- Live devices: `5-0034` (`subpmic` / charger / FLED), `5-001a` (`subpmic_pmic`), `5-004e` (`usb_type_c`), `5-0064` (`subpmic_ldo`)
- Torch registers (`0x34`): `DEV_INFO = 0x00` (`(v & 0xf0) == 0x50`), `FLED1_TOR_CTRL = 0x75`, `FLED2_TOR_CTRL = 0x79`, `FLED_EN = 0x7E` (`TORCH = BIT(3)`, `STROBE = BIT(2)`, `CS1 = BIT(1)`, `CS2 = BIT(0)`)

## Backlight / Headset / Thermal
- **LCD Backlight**: `disp_pwm0@1100e000` (`led_mode = 4`, Android `max_brightness = 2047` / 11-bit)
- **3.5 mm Jack (`ACCDET`)**: `MT6359_ACCDET_CON26 = 0x26bc` (`EINT0_MEM_IN = [7:6]`)
- **Thermal**: `therm_ctrl@1100b000`; live zones: `mtktscpu`, `mtktspmic`, `mtktsAP`, `mtktsbtsmdpa`, `mtktswmt`, `mtktspa`, `battery`

## Cameras (Live Verified)
- **External Camera LDO (`WL2864C`)**: `I2C6` (`SCL = GPIO 45`, `SDA = GPIO 46`), slave `0x29`
  - `0x00`: `CHIP_REV`, `0x03..0x09`: `LDO1..7_OUT`, `0x0E`: `LDO_EN`
  - Captured live `s5kgw1` power-on sequence: `0x06 = 0x80` (`LDO4` `AVDD2` `2.8 V`), `0x07 = 0x80` (`LDO5` `VDDAF` `2.8 V`), `0x0E |= 0x18` (bits 3 & 4)
- **Main (`CAM[0]`, `I2C2`, `GPIO 112/113`)**: `s5kgw1_mipi_raw`, ID **`0x0971`**, slave `0x1A` (`AF 0x0C`, `EEPROM 0x50`, `4640×3472`, `24 MHz` MCLK, `cam0_rst = GPIO 119`, `cam0_vcamd = GPIO 123`)
- **Front (`CAM[1]`, `I2C4`, `GPIO 110/111`)**: `s5k3p9sp_mipi_raw`, ID **`0x3109`**, slave `0x2D` (`EEPROM 0x52`, `2320×1744`, `24 MHz` MCLK, 4 MIPI lanes, `cam1_rst = GPIO 124`)
- **Wide (`CAM[2]`, `I2C4`, `GPIO 110/111`)**: slave `0x10` (`AF 0x0C`, `EEPROM 0x50`, `cam2_rst = GPIO 197`)
- **Macro/Depth (`CAM[3/4]`)**: `cam3_pnd = GPIO 125`, `cam4_pnd = GPIO 118`; `VCAMIO` = `MT6359 0x1cb0`

## Cellular Modem (`MD1` / `ECCCI`)
- Firmware: `MOLY.LR13.R1.TC16.Q.G90T.PR1.SP.V1.P43`
- Reserved memory (live DT): `ccci_tag_mem = 0xBFFEF000 (64 KiB)`, `ccci = 0xAC000000 (256 MiB)`, `md_smem_ncache = 0x8E000000 (0x170000)`, `ccci_rsv = 0x8C000000 (13 MiB)`
- Verified XNU `step1` state: `on=1`, `unprot=1`, `boot_stats=0x5443000c`
- Mailboxes: `AP_CCIF0 = 0x10209000`, `MD_CCIF0 = 0x1020A000`, `MD1_CFG = 0x1020E000`

## Sensors (`SCP`)
- 24 active hardware sensors on `scp@10500000` (nanohub `IPI_CHRE=24`, shared FIFO `0x4e000000`):
  - `ACCELEROMETER=1`, `MAGNETIC_FIELD=2`, `ORIENTATION=3`, `GYROSCOPE=4`, `LIGHT/ALS=5`, `PROXIMITY=8`, `STEP_COUNTER=19`
