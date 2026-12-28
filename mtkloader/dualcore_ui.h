/*
 * DualCore Boot Manager UI for Realme 6 (RMX2001 / MT6785T / MT6359)
 *
 * Renders the bare-metal 1080x2400 boot selector inside mtkloader (MMU off):
 *   0: Android   (direct chain_android(), zero extra reboot)
 *   1: iOS 16.5  (run_xnu() dual-boot)
 *   2: Recovery  (MT6359 RTC_PDN1 bit 4 = 1 -> warm reset)
 *   3: Fastboot  (MT6359 RTC_PDN1 bit 13 = 1 -> warm reset)
 *
 * Hardware verified on RMX2001:
 *   - Vol Up   : MT6359 TOPSTATUS (0x2a) bit 3 active-low (HOMEKEY_DEB)
 *   - Vol Down : KP_MEM1 (0x10010004) bit 1 active-low
 *   - Power    : MT6359 TOPSTATUS (0x2a) bit 1 active-low (PWRKEY_DEB)
 *   - Recovery : MT6359 RTC_PDN1 (0x5b4) [5:4] = 0x1 (from RMX2001 mtk_rtc_hal.c / wd_api.c)
 *   - Fastboot : MT6359 RTC_PDN1 (0x5b4) bit 13 = 1 (from RMX2001 mtk_rtc_hal.c / wd_api.c)
 *
 * Build constraints: -ffreestanding -nostdlib -fno-builtin -mgeneral-regs-only -mstrict-align
 */
#ifndef DUALCORE_UI_H
#define DUALCORE_UI_H

#include <stdint.h>
#include "mtkdbg.h"
#include "dualcore_logos.h"

#define DC_BOOT_ANDROID   0
#define DC_BOOT_IOS       1
#define DC_BOOT_RECOVERY  2
#define DC_BOOT_FASTBOOT  3
#define DC_NUM_ITEMS      4

#ifndef DC_DEFAULT_ITEM
#define DC_DEFAULT_ITEM   DC_BOOT_ANDROID
#endif
#ifndef DC_TIMEOUT_SEC
#define DC_TIMEOUT_SEC    5u
#endif

/* ---- MT6785 / MT6359 hardware registers (single-core bare-metal, no lock needed) ---- */
#define DC_KPD_MEM1           0x10010004ULL
#define DC_PWRAP_BASE         0x1000d000ULL
#define DC_PWRAP_WACS2_CMD    0xc20u
#define DC_PWRAP_WACS2_RDATA  0xc24u
#define DC_PWRAP_WACS2_VLDCLR 0xc28u
#define DC_PWRAP_FSM(v)       (((v) >> 16) & 7u)

#define DC_MT6359_HWCID       0x0008u
#define DC_MT6359_TOPSTATUS   0x002au
#define DC_PWRKEY_DEB         (1u << 1)
#define DC_HOMEKEY_DEB        (1u << 3)

#define DC_RTC_BBPU           0x0588u
#define DC_RTC_BBPU_CBUSY     (1u << 6)
#define DC_RTC_PDN1           0x05b4u
#define DC_RTC_PDN1_REC_MASK  (0x3u << 4)
#define DC_RTC_PDN1_REC_VAL   (0x1u << 4)
#define DC_RTC_PDN1_FAST_BOOT (1u << 13)
#define DC_RTC_PROT           0x05bcu
#define DC_RTC_PROT_UNLOCK1   0x586au
#define DC_RTC_PROT_UNLOCK2   0x9136u
#define DC_RTC_WRTGR          0x05c2u

static inline int dc_pwrap_wait(uint32_t state)
{
	for (uint32_t i = 0; i < 200000u; i++) {
		if (DC_PWRAP_FSM(rd32(DC_PWRAP_BASE + DC_PWRAP_WACS2_RDATA)) == state) {
			return 1;
		}
	}
	return 0;
}

static inline int dc_pmic_read(uint32_t reg, uint16_t *val)
{
	if (!dc_pwrap_wait(0u)) {
		return 0;
	}
	wr32(DC_PWRAP_BASE + DC_PWRAP_WACS2_CMD, (reg >> 1) << 16);
	if (!dc_pwrap_wait(6u)) {
		return 0;
	}
	*val = (uint16_t)rd32(DC_PWRAP_BASE + DC_PWRAP_WACS2_RDATA);
	wr32(DC_PWRAP_BASE + DC_PWRAP_WACS2_VLDCLR, 1u);
	return 1;
}

static inline int dc_pmic_write(uint32_t reg, uint16_t val)
{
	if (!dc_pwrap_wait(0u)) {
		return 0;
	}
	wr32(DC_PWRAP_BASE + DC_PWRAP_WACS2_CMD, (1u << 31) | ((reg >> 1) << 16) | val);
	return dc_pwrap_wait(0u);
}

static inline int dc_rtc_busy_wait(void)
{
	for (uint32_t i = 0; i < 20000u; i++) {
		uint16_t bbpu = 0;
		if (!dc_pmic_read(DC_RTC_BBPU, &bbpu)) {
			return 0;
		}
		if ((bbpu & DC_RTC_BBPU_CBUSY) == 0u) {
			return 1;
		}
		dbg_delay_us(20);
	}
	return 0;
}

static inline int dc_rtc_trigger(void)
{
	if (!dc_pmic_write(DC_RTC_WRTGR, 1u)) {
		return 0;
	}
	return dc_rtc_busy_wait();
}

static inline int dc_rtc_unlock(void)
{
	if (!dc_pmic_write(DC_RTC_PROT, DC_RTC_PROT_UNLOCK1) || !dc_rtc_trigger()) {
		return 0;
	}
	if (!dc_pmic_write(DC_RTC_PROT, DC_RTC_PROT_UNLOCK2) || !dc_rtc_trigger()) {
		return 0;
	}
	return 1;
}

/* Set RMX2001 MT6359 RTC reboot target and warm-reset via TOPRGU (matches wd_api.c). */
static inline void __attribute__((noreturn)) dc_reboot_to_mode(int mode)
{
	uint16_t hwcid = 0, pdn1 = 0;
	if (dc_pmic_read(DC_MT6359_HWCID, &hwcid) && (hwcid & 0xff00u) == 0x5900u) {
		if (dc_rtc_unlock() && dc_pmic_read(DC_RTC_PDN1, &pdn1)) {
			pdn1 &= (uint16_t)~(DC_RTC_PDN1_REC_MASK | DC_RTC_PDN1_FAST_BOOT);
			if (mode == DC_BOOT_RECOVERY) {
				pdn1 |= DC_RTC_PDN1_REC_VAL;
			} else if (mode == DC_BOOT_FASTBOOT) {
				pdn1 |= DC_RTC_PDN1_FAST_BOOT;
			}
			(void)dc_pmic_write(DC_RTC_PDN1, pdn1);
			(void)dc_rtc_trigger();
		}
	}
	dbg_delay_ms(100);
	wdt_reset();
}

/* Read physical buttons as bitmask: bit 0 = Vol Up, bit 1 = Vol Down, bit 2 = Power */
#define DC_KEY_UP     (1u << 0)
#define DC_KEY_DOWN   (1u << 1)
#define DC_KEY_POWER  (1u << 2)

static inline uint32_t dc_read_keys(void)
{
	uint32_t mask = 0;
	uint16_t top = 0xffffu;
	uint32_t kpd = rd32(DC_KPD_MEM1);

	if (dc_pmic_read(DC_MT6359_TOPSTATUS, &top)) {
		if ((top & DC_HOMEKEY_DEB) == 0u) {
			mask |= DC_KEY_UP;
		}
		if ((top & DC_PWRKEY_DEB) == 0u) {
			mask |= DC_KEY_POWER;
		}
	}
	if ((kpd & (1u << 1)) == 0u) {
		mask |= DC_KEY_DOWN;
	}
	return mask;
}

/* ---- Minimal drawing helpers (no heap, 32-bit ARGB8888) ---- */
static inline void dc_border(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t t, uint32_t col)
{
	fb_rect(x, y, w, t, col);
	fb_rect(x, y + h - t, w, t, col);
	fb_rect(x, y, t, h, col);
	fb_rect(x + w - t, y, t, h, col);
}

static inline void dc_str(uint32_t x, uint32_t y, const char *s, uint32_t scale, uint32_t fg, uint32_t bg)
{
	uint32_t saved_scale = fbc.scale, saved_fg = fbc.fg, saved_bg = fbc.bg;
	fbc.scale = scale;
	fbc.fg = fg;
	fbc.bg = bg;
	fbc.x = x;
	fbc.y = y;
	while (*s) {
		fbcon_putc(*s++);
	}
	fbc.scale = saved_scale;
	fbc.fg = saved_fg;
	fbc.bg = saved_bg;
}

static inline uint32_t dc_strlen(const char *s)
{
	uint32_t n = 0;
	while (s[n]) {
		n++;
	}
	return n;
}

static inline void dc_str_center(uint32_t y, const char *s, uint32_t scale, uint32_t fg, uint32_t bg)
{
	uint32_t w = dc_strlen(s) * 8u * scale;
	uint32_t x = w < PANEL_W ? (PANEL_W - w) / 2u : 0u;
	dc_str(x, y, s, scale, fg, bg);
}

struct dc_item {
	const char *title;
	const char *desc;
	const char *boot_msg;
	const uint16_t *icon;
	uint32_t icon_pairs;
	uint32_t accent;
	uint32_t sel_bg;
};

static inline void dc_draw_card(int idx, int selected)
{
	static const struct dc_item items[DC_NUM_ITEMS] = {
		{ "Android",  "Default ROM - Direct boot",    "Booting Android...",       icon_android_rle,  ICON_ANDROID_PAIRS,  0xff3ddc84u, 0xff0c1f16u },
		{ "iOS 16.5", "XNU / Darwin - Dual-boot",     "Booting iOS 16.5...",      icon_ios_rle,      ICON_IOS_PAIRS,      0xffe8f1ffu, 0xff0f1218u },
		{ "Recovery", "TWRP Recovery - Warm reboot",  "Rebooting to Recovery...", icon_recovery_rle, ICON_RECOVERY_PAIRS, 0xffffb020u, 0xff16120au },
		{ "Fastboot", "Bootloader Mode - USB flash",  "Rebooting to Fastboot...", icon_fastboot_rle, ICON_FASTBOOT_PAIRS, 0xff38bdf8u, 0xff0b151eu },
	};
	const struct dc_item *it = &items[idx];
	uint32_t cx = 84u, cw = PANEL_W - 168u, ch = 166u;
	uint32_t cy = 720u + (uint32_t)idx * (ch + 28u);
	uint32_t bg = selected ? it->sel_bg : 0xff0a0d12u;

	fb_rect(cx, cy, cw, ch, bg);
	dc_border(cx, cy, cw, ch, selected ? 4u : 2u, selected ? it->accent : 0xff1c222du);
	if (selected) {
		fb_rect(cx, cy, 12u, ch, it->accent);
	}
	dc_draw_rle(cx + 42u, cy + (ch - DC_ICON_H) / 2u, DC_ICON_W, DC_ICON_H, it->icon, it->icon_pairs, 1);
	dc_str(cx + 150u, cy + 40u, it->title, 4u, selected ? 0xffffffffu : 0xffcbd5e1u, bg);
	dc_str(cx + 150u, cy + 114u, it->desc, 2u, selected ? it->accent : 0xff64748bu, bg);
	if (selected) {
		dc_str(cx + cw - 52u, cy + 62u, "<", 3u, it->accent, bg);
	}
}

static inline void dc_draw_footer(uint32_t remain_ms, uint32_t total_ms, int paused, int sel)
{
	static const char *const names[DC_NUM_ITEMS] = { "Android", "iOS 16.5", "Recovery", "Fastboot" };
	static const uint32_t accents[DC_NUM_ITEMS] = { 0xff3ddc84u, 0xffe8f1ffu, 0xffffb020u, 0xff38bdf8u };
	uint32_t fy = 1610u;

	fb_rect(80u, fy + 56u, PANEL_W - 160u, 80u, 0xff000000u);
	if (paused) {
		dc_str_center(fy + 64u, "Countdown paused - press Power to boot", 2u, accents[sel], 0xff000000u);
		fb_rect(180u, fy + 116u, PANEL_W - 360u, 10u, 0xff1e293bu);
	} else {
		uint32_t secs = (remain_ms + 999u) / 1000u;
		char msg[48];
		const char *p = "Auto-booting ";
		uint32_t n = 0;
		while (*p) msg[n++] = *p++;
		p = names[sel];
		while (*p) msg[n++] = *p++;
		p = " in ";
		while (*p) msg[n++] = *p++;
		if (secs >= 10u) {
			msg[n++] = (char)('0' + ((secs / 10u) % 10u));
		}
		msg[n++] = (char)('0' + (secs % 10u));
		msg[n++] = 's';
		msg[n] = '\0';
		dc_str_center(fy + 64u, msg, 2u, accents[sel], 0xff000000u);

		uint32_t bar_w = PANEL_W - 360u;
		uint32_t fill = total_ms ? (bar_w * remain_ms) / total_ms : 0u;
		if (fill > bar_w) fill = bar_w;
		fb_rect(180u, fy + 116u, bar_w, 10u, 0xff1e293bu);
		if (fill) {
			fb_rect(180u, fy + 116u, fill, 10u, accents[sel]);
		}
	}
}

static inline void dc_show_status(int sel)
{
	static const char *const msgs[DC_NUM_ITEMS] = {
		"Booting Android...",
		"Booting iOS 16.5...",
		"Rebooting to Recovery...",
		"Rebooting to Fastboot...",
	};
	static const uint32_t accents[DC_NUM_ITEMS] = { 0xff3ddc84u, 0xffe8f1ffu, 0xffffb020u, 0xff38bdf8u };
	fb_rect(0, 0, PANEL_W, PANEL_H, 0xff000000u);
	dc_draw_rle((PANEL_W - DC_LOGO_W) / 2u, 900u, DC_LOGO_W, DC_LOGO_H, dc_logo_rle, DC_LOGO_PAIRS, 1);
	dc_str_center(1160u, msgs[sel], 3u, accents[sel], 0xff000000u);
	dbg_delay_ms(350);
}

/* Interactive DualCore boot selector. Returns DC_BOOT_*. */
static inline int dualcore_menu(void)
{
	int sel = DC_DEFAULT_ITEM;
	int paused = (DC_TIMEOUT_SEC == 0u);
	uint32_t total_ms = DC_TIMEOUT_SEC * 1000u;
	uint64_t freq_ms = dbg_freq() / 1000u;
	uint64_t start = dbg_ticks();
	uint32_t prev_keys = dc_read_keys();
	uint32_t stable = prev_keys, seen = prev_keys;
	uint32_t last_sec = 99u;

	if (!fbc.base) {
		return DC_DEFAULT_ITEM;
	}

	/* Initial full render (pure AMOLED black, centered clear of punch-hole) */
	fb_rect(0, 0, PANEL_W, PANEL_H, 0xff000000u);
	dc_draw_rle((PANEL_W - DC_LOGO_W) / 2u, 250u, DC_LOGO_W, DC_LOGO_H, dc_logo_rle, DC_LOGO_PAIRS, 1);
	{
		uint32_t tx = (PANEL_W - 8u * 8u * 5u) / 2u;
		dc_str(tx, 478u, "Dual", 5u, 0xff3ddc84u, 0xff000000u);
		dc_str(tx + 4u * 8u * 5u, 478u, "Core", 5u, 0xffe8f1ffu, 0xff000000u);
	}
	dc_str_center(578u, "BOOT MANAGER - RMX2001", 2u, 0xff6b7280u, 0xff000000u);
	fb_rect(180u, 646u, PANEL_W - 360u, 2u, 0xff1f2937u);
	for (int i = 0; i < DC_NUM_ITEMS; i++) {
		dc_draw_card(i, i == sel);
	}
	dc_str_center(1610u, "Vol Up / Down: Move    Power: Boot", 2u, 0xff94a3b8u, 0xff000000u);
	dc_str_center(2210u, "Press any volume key to pause countdown", 2u, 0xff475569u, 0xff000000u);
	dc_draw_footer(total_ms, total_ms, paused, sel);

	/* Edge-triggered + 2-sample debounce so a held Power key at boot never auto-confirms */
	for (;;) {
		uint32_t raw = dc_read_keys();
		uint32_t next_stable = (raw & seen) | (stable & (raw | seen));
		uint32_t pressed = next_stable & ~stable;
		seen = raw;
		stable = next_stable;

		if (pressed & DC_KEY_UP) {
			int old = sel;
			sel = (sel + DC_NUM_ITEMS - 1) % DC_NUM_ITEMS;
			paused = 1;
			dc_draw_card(old, 0);
			dc_draw_card(sel, 1);
			dc_draw_footer(0u, total_ms, 1, sel);
		} else if (pressed & DC_KEY_DOWN) {
			int old = sel;
			sel = (sel + 1) % DC_NUM_ITEMS;
			paused = 1;
			dc_draw_card(old, 0);
			dc_draw_card(sel, 1);
			dc_draw_footer(0u, total_ms, 1, sel);
		} else if (pressed & DC_KEY_POWER) {
			dc_show_status(sel);
			return sel;
		}

		if (!paused) {
			uint32_t elapsed = (uint32_t)((dbg_ticks() - start) / freq_ms);
			if (elapsed >= total_ms) {
				dc_show_status(sel);
				return sel;
			}
			uint32_t remain = total_ms - elapsed;
			uint32_t sec = (remain + 999u) / 1000u;
			if (sec != last_sec || (elapsed % 100u) < 25u) {
				last_sec = sec;
				dc_draw_footer(remain, total_ms, 0, sel);
			}
		}

		dbg_delay_ms(20);
	}
}

#endif /* DUALCORE_UI_H */
