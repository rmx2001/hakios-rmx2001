/*
 * Realme 6 (RMX2001, MT6785T) Novatek NT36672C_NF touch screen driver using HW SPI3 (0x11013000).
 * Activated with boot-arg touchscreen=4. Firmware is uploaded to SRAM by mtkloader (nvt.h).
 * Never resets the chip (GPIO2 stays HIGH). Coordinates mapped for fbfit=1/2/3 on 1080x2400.
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <sys/redwood_input.h>
#include <sys/systm.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern kern_return_t thread_terminate(thread_t thread);
extern void redwood_keep(const char *format, ...) __printflike(1, 2);

#define SPI3_PHYS       0x11013000
#define GPIO_PHYS       0x10005000
#define TOP_PHYS        0x10000000
#define INFRA_PHYS      0x10001000
#define IOCFG_RT_PHYS   0x11EA0000
#define IOCFG_LT_PHYS   0x11F20000

static vm_offset_t spi, gpio, top, infra, iocfg_rt, iocfg_lt;

static inline uint32_t rd(vm_offset_t base, uint32_t at)
{
	return *(volatile uint32_t *)(base + at);
}

static inline void wr(vm_offset_t base, uint32_t at, uint32_t value)
{
	*(volatile uint32_t *)(base + at) = value;
	__asm__ volatile ("dsb sy" ::: "memory");
}

#define CMD             0x18u
#define STATUS          0x1cu
#define STATUS1         0x20u
#define CMD_BASE        ((1u << 12) | (1u << 13))

#define PIN_IRQ         1u
#define PIN_MO          150u
#define PIN_CS          153u
#define PIN_CLK         165u
#define PIN_MI          166u

static inline void pin_mode(unsigned pin, uint32_t func)
{
	uint32_t off = 0x300u + (pin / 8u) * 0x10u;
	uint32_t sh = (pin % 8u) * 4u;
	wr(gpio, off, (rd(gpio, off) & ~(0xfu << sh)) | ((func & 0xfu) << sh));
}

static inline bool irq_level(void)
{
	return ((rd(gpio, 0x200u) >> PIN_IRQ) & 1u) != 0;
}

static void hw_spi3_setup(void)
{
	wr(iocfg_rt, 0x60u, rd(iocfg_rt, 0x60u) | (1u << 5));
	wr(iocfg_lt, 0x40u, rd(iocfg_lt, 0x40u) | (1u << 4));
	wr(iocfg_lt, 0x60u, rd(iocfg_lt, 0x60u) & ~(1u << 4));
	wr(iocfg_lt, 0x80u, rd(iocfg_lt, 0x80u) | (1u << 4));
	pin_mode(PIN_IRQ, 0);
	wr(gpio, 0x008u, 1u << PIN_IRQ); /* input */

	pin_mode(PIN_MO, 1);
	pin_mode(PIN_CS, 1);
	pin_mode(PIN_CLK, 1);
	pin_mode(PIN_MI, 1);

	wr(top, 0x78u, (3u << 8) | (1u << 15));
	wr(top, 0x04u, 1u << 21);          /* 26MHz spi_sel */
	wr(infra, 0xa8u, 1u << 10);        /* ungate SPI3 */
	wr(spi, CMD, 4u);
	wr(spi, CMD, 0u);
	wr(spi, 0x28u, 12u | (12u << 16)); /* 26MHz / 26 = 1MHz (proven nvt.h) */
	wr(spi, 0x00u, 5u | (5u << 16));
	wr(spi, 0x24u, 0u);                /* PAD_SEL = 0 (SPI3_A) */
}

static int transfer_atomic(const uint8_t *tx, uint8_t *rx, unsigned len)
{
	unsigned done = 0;
	int paused = 0;
	if (!len || len > 256u) return -1;
	wr(spi, CMD, CMD_BASE | 4u);
	delay(1);
	wr(spi, CMD, CMD_BASE);
	(void)rd(spi, STATUS);
	while (done < len) {
		unsigned count = (len - done) > 32u ? 32u : (len - done);
		uint32_t cmd = CMD_BASE;
		wr(spi, 0x04u, ((count - 1u) << 16) | 5u);
		for (unsigned i = 0; i < count; i += 4) {
			uint32_t word = 0;
			for (unsigned j = 0; j < 4 && i + j < count; j++)
				word |= (uint32_t)(tx ? tx[done + i + j] : 0u) << (8u * j);
			wr(spi, 0x10u, word);
		}
		if (done + count < len) cmd |= (1u << 4);
		wr(spi, CMD, cmd | (paused ? 2u : 1u));
		delay(count * 8u + 14u); /* 1MHz */
		unsigned timeout;
		for (timeout = 0; timeout < 2000; timeout++) {
			if (rd(spi, STATUS1) & 1u) break;
			delay(10);
		}
		if (timeout == 2000) {
			wr(spi, CMD, CMD_BASE | 4u);
			wr(spi, CMD, CMD_BASE);
			return -1;
		}
		(void)rd(spi, STATUS);
		paused = (done + count < len);
		for (unsigned i = 0; i < count; i += 4) {
			uint32_t word = rd(spi, 0x14u);
			for (unsigned j = 0; j < 4 && i + j < count; j++)
				if (rx) rx[done + i + j] = (uint8_t)(word >> (8u * j));
		}
		done += count;
	}
	delay(5);
	return paused ? -1 : 0;
}

static int transfer(const uint8_t *tx, uint8_t *rx, unsigned len)
{
	boolean_t intr = ml_set_interrupts_enabled(FALSE);
	int err = transfer_atomic(tx, rx, len);
	ml_set_interrupts_enabled(intr);
	return err;
}

/* NT36672C_NF register map (NT36675_memory_map) */
#define EVENT_BUF       0x22D00u
#define EVENT_FWINFO    0x78u
#define EVENT_RESET     0x60u
#define REPORT_LEN      65u
#define MAX_FINGERS     10u

static int nvt_set_page(uint32_t addr)
{
	uint8_t buf[3] = { 0xffu, (uint8_t)((addr >> 15) & 0xffu), (uint8_t)((addr >> 7) & 0xffu) };
	return transfer(buf, NULL, 3);
}

static int nvt_write8(uint32_t addr, uint8_t value)
{
	uint8_t buf[2] = { (uint8_t)((addr & 0x7fu) | 0x80u), value };
	if (nvt_set_page(addr)) return -1;
	return transfer(buf, NULL, 2);
}

static int nvt_read(uint32_t addr, uint8_t *data, uint32_t length)
{
	uint8_t tx[128] = { 0 }, rx[128] = { 0 };
	if (length > 126u) return -1;
	if (nvt_set_page(addr)) return -1;
	tx[0] = (uint8_t)(addr & 0x7fu);
	if (transfer(tx, rx, length + 2u)) return -1;
	for (uint32_t i = 0; i < length; i++) data[i] = rx[2 + i];
	return 0;
}

#define PANEL_W         1080u
#define PANEL_H         2400u
#define FB_W            750u
#define FB_H            1624u

static uint32_t fit;

#define FIT1_H          ((PANEL_W * FB_H) / FB_W)   /* 2338 */
#define FIT1_Y0         (PANEL_H - FIT1_H)          /* 62: matches MiniIOMobileFramebuffer punch-hole shift */
#define FIT2_W          ((PANEL_H * FB_W) / FB_H)   /* 1108 */
#define FIT2_CROPX      ((FIT2_W - PANEL_W) / 2u)   /* 14 */
#define FIT3_X0         ((PANEL_W - FB_W) / 2u)
#define FIT3_Y0         ((PANEL_H - FB_H) / 2u)

static uint32_t picture_x(uint32_t x)
{
	if (fit == 3) {
		int32_t v = (int32_t)x - (int32_t)FIT3_X0;
		if (v < 0) v = 0;
		if ((uint32_t)v >= FB_W) v = FB_W - 1u;
		return (uint32_t)v * 65535u / (FB_W - 1u);
	}
	if (fit == 2) {
		return (x + FIT2_CROPX) * 65535u / (FIT2_W - 1u);
	}
	return x * 65535u / (PANEL_W - 1u);
}

static uint32_t picture_y(uint32_t y)
{
	if (fit == 3) {
		int32_t v = (int32_t)y - (int32_t)FIT3_Y0;
		if (v < 0) v = 0;
		if ((uint32_t)v >= FB_H) v = FB_H - 1u;
		return (uint32_t)v * 65535u / (FB_H - 1u);
	}
	if (fit == 1) {
		int32_t v = (int32_t)y - (int32_t)FIT1_Y0;
		if (v < 0) v = 0;
		if ((uint32_t)v >= FIT1_H) v = FIT1_H - 1u;
		return (uint32_t)v * 65535u / (FIT1_H - 1u);
	}
	return y * 65535u / (PANEL_H - 1u);
}

static uint8_t d_hw16[6], d_hw65[6], d_bb16[6], d_fw16[6], d_rw[8], d_il1[6], d_21c[4], d_p60;
static uint8_t d_hw16_64;

static int bb_xfer(const uint8_t *tx, uint8_t *rx, unsigned len)
{
	boolean_t intr = ml_set_interrupts_enabled(FALSE);
	/* Switch MO(150), CS(153), CLK(165), MI(166) to GPIO mode 0 */
	pin_mode(PIN_MO, 0); pin_mode(PIN_CS, 0); pin_mode(PIN_CLK, 0); pin_mode(PIN_MI, 0);
	wr(gpio, 0x044u, 1u << (PIN_MO - 128u)); /* OUT */
	wr(gpio, 0x044u, 1u << (PIN_CS - 128u)); /* OUT */
	wr(gpio, 0x054u, 1u << (PIN_CLK - 160u)); /* OUT */
	wr(gpio, 0x058u, 1u << (PIN_MI - 160u)); /* IN */
	wr(gpio, 0x158u, 1u << (PIN_CLK - 160u)); /* CLK low */
	wr(gpio, 0x148u, 1u << (PIN_CS - 128u)); /* CS low */
	delay(4);
	for (unsigned i = 0; i < len; i++) {
		uint8_t outb = tx ? tx[i] : 0u, inb = 0u;
		for (int b = 7; b >= 0; b--) {
			wr(gpio, ((outb >> b) & 1u) ? 0x144u : 0x148u, 1u << (PIN_MO - 128u));
			delay(2);
			wr(gpio, 0x154u, 1u << (PIN_CLK - 160u)); /* CLK high */
			delay(2);
			inb = (uint8_t)((inb << 1) | ((rd(gpio, 0x250u) >> (PIN_MI - 160u)) & 1u));
			wr(gpio, 0x158u, 1u << (PIN_CLK - 160u)); /* CLK low */
		}
		if (rx) rx[i] = inb;
	}
	delay(4);
	wr(gpio, 0x144u, 1u << (PIN_CS - 128u)); /* CS high */
	delay(4);
	/* Restore HW SPI3_A func 1 */
	pin_mode(PIN_MO, 1); pin_mode(PIN_CS, 1); pin_mode(PIN_CLK, 1); pin_mode(PIN_MI, 1);
	ml_set_interrupts_enabled(intr);
	return 0;
}

static void bb_read_22d00(uint8_t *out6)
{
	uint8_t pg[3] = { 0xffu, 0x04u, 0x5au };
	uint8_t tx[18] = { 0u }, rx[18] = { 0u };
	(void)bb_xfer(pg, NULL, 3);
	(void)bb_xfer(tx, rx, 10);
	for (unsigned i = 0; i < 6; i++) out6[i] = rx[2 + i];
}

static bool down[MAX_FINGERS];
static unsigned reports, touches, bad_checksums, esd_reports, nvt_dn, nvt_up, nvt_irq_lo;
static uint8_t nvt_nz[65];
static unsigned nvt_nz_cnt;
static uint32_t last_x[MAX_FINGERS], last_y[MAX_FINGERS];

static void report(const uint8_t *buffer)
{
	bool seen[MAX_FINGERS] = { false };
	uint32_t nx[MAX_FINGERS] = { 0 }, ny[MAX_FINGERS] = { 0 };
	bool recover = true, wdt = true;

	for (unsigned i = 0; i < 6; i++) {
		if (buffer[i] != 0x77u) recover = false;
		if (buffer[i] != 0xfdu && buffer[i] != 0xfeu) wdt = false;
	}
	if (recover || wdt) {
		esd_reports++;
		return;
	}
	/* Match begonia_touch_report.h: validate id/duplicate/bounds instead of dropping on byte-64 checksum */
	for (unsigned i = 0; i < MAX_FINGERS; i++) {
		uint32_t at = 6u * i;
		uint32_t which = buffer[at] >> 3;
		uint32_t kind = buffer[at] & 0x07u;
		uint32_t x, y;
		if (kind != 1 && kind != 2) continue;
		if (which == 0 || which > MAX_FINGERS) { bad_checksums++; return; }
		which--;
		if (seen[which]) { bad_checksums++; return; }
		x = ((uint32_t)buffer[at + 1] << 4) | (buffer[at + 3] >> 4);
		y = ((uint32_t)buffer[at + 2] << 4) | (buffer[at + 3] & 0x0fu);
		if (x > PANEL_W || y > PANEL_H) { bad_checksums++; return; }
		if (x >= PANEL_W) x = PANEL_W - 1u;
		if (y >= PANEL_H) y = PANEL_H - 1u;
		seen[which] = true;
		nx[which] = x;
		ny[which] = y;
	}
	for (unsigned which = 0; which < MAX_FINGERS; which++) {
		if (seen[which]) {
			/* Only emit DOWN or MOVE when position actually changed (prevents 512-slot queue flooding!) */
			if (!down[which] || nx[which] != last_x[which] || ny[which] != last_y[which]) {
				touches++;
				if (!down[which]) nvt_dn++;
				redwood_touch_post(down[which] ? REDWOOD_TOUCH_MOVE : REDWOOD_TOUCH_DOWN, which,
				    picture_x(nx[which]), picture_y(ny[which]));
			}
			last_x[which] = nx[which];
			last_y[which] = ny[which];
			down[which] = true;
		} else if (down[which]) {
			nvt_up++;
			redwood_touch_post(REDWOOD_TOUCH_UP, which,
			    picture_x(last_x[which]), picture_y(last_y[which]));
			down[which] = false;
		}
	}
	reports++;
}

static void nvt_thread(__unused void *parameter, __unused wait_result_t result)
{
	uint8_t buffer[REPORT_LEN] = { 0 }, info[16] = { 0 }, rst = 0;
	uint32_t poll_us = 8000, force = 1;
	unsigned errors = 0;

	PE_parse_boot_argn("touch_poll_us", &poll_us, sizeof(poll_us));
	PE_parse_boot_argn("fbfit", &fit, sizeof(fit));
	PE_parse_boot_argn("touch_force", &force, sizeof(force));
	if (poll_us < 250 || poll_us > 100000) poll_us = 8000;

	spi = ml_io_map(SPI3_PHYS, 0x1000);
	gpio = ml_io_map(GPIO_PHYS, 0x1000);
	top = ml_io_map(TOP_PHYS, 0x1000);
	infra = ml_io_map(INFRA_PHYS, 0x1000);
	iocfg_rt = ml_io_map(IOCFG_RT_PHYS, 0x1000);
	iocfg_lt = ml_io_map(IOCFG_LT_PHYS, 0x1000);
	if (!spi || !gpio || !top || !infra || !iocfg_rt || !iocfg_lt) {
		thread_terminate(current_thread());
		return;
	}
	hw_spi3_setup();
	delay_for_interval(10, NSEC_PER_MSEC);
	/* NEVER send 0x13 on RMX2001 NT36672C_NF: 0x13 is CMD_OPEN_BLACK_GESTURE (kills normal touch!) */
	(void)nvt_read(EVENT_BUF | EVENT_RESET, &rst, 1);
	(void)nvt_read(EVENT_BUF | EVENT_FWINFO, info, sizeof(info));
	{
		uint8_t p16[16] = {0}, p30[30] = {0}, p65[65] = {0}, p21[16] = {0}, pr[18] = {0}, ptx[18] = {0};
		uint8_t p60 = 0;
		(void)nvt_read(EVENT_BUF | EVENT_RESET, &p60, 1);
		(void)nvt_read(0x22D00u, p16, 16);
		(void)nvt_read(0x22D00u, p30, 30);
		(void)nvt_read(0x22D00u, p65, 65);
		(void)nvt_read(0x21C00u, p21, 16);
		/* Raw transfer without skipping rx[2] */
		(void)nvt_set_page(0x22D00u);
		ptx[0] = 0x00u;
		(void)transfer(ptx, pr, 12);
		redwood_keep("nvt: A_22d00_16 %02x%02x%02x%02x%02x%02x", p16[0],p16[1],p16[2],p16[3],p16[4],p16[5]);
		redwood_keep("nvt: A_22d00_30 %02x%02x%02x%02x%02x%02x", p30[0],p30[1],p30[2],p30[3],p30[4],p30[5]);
		redwood_keep("nvt: A_22d00_65 %02x%02x%02x%02x%02x%02x/%02x", p65[0],p65[1],p65[2],p65[3],p65[4],p65[5],p65[64]);
		redwood_keep("nvt: A_22d00_rw %02x%02x.%02x%02x%02x%02x%02x%02x", pr[0],pr[1],pr[2],pr[3],pr[4],pr[5],pr[6],pr[7]);
		bb_read_22d00(d_bb16);
		for (unsigned z = 0; z < 6; z++) { d_hw16[z]=p16[z]; d_hw65[z]=p65[z]; d_fw16[z]=info[z]; }
		for (unsigned z = 0; z < 8; z++) d_rw[z]=pr[z];
		for (unsigned z = 0; z < 4; z++) d_21c[z]=p21[z];
		d_p60 = p60; d_hw16_64 = p65[64];
		redwood_keep("nvt: A_22d60=%02x fw=%02x%02x%02x%02x%02x%02x 21c=%02x%02x%02x%02x", p60, info[0],info[1],info[2],info[3],info[4],info[5], p21[0],p21[1],p21[2],p21[3]);
	}
	/* Now test reading 0x22D00 in 24-byte chunks (NO PAUSE_EN >32B!) inside loop too! */
	(void)nvt_set_page(EVENT_BUF);
	redwood_keep("nvt: init rst=%#x fw=%#x/%#x %ux%u irq=%u",
	    rst, info[0], info[1], ((uint32_t)info[4] << 8) | info[5],
	    ((uint32_t)info[6] << 8) | info[7], irq_level() ? 1u : 0u);
	printf("nvt: HW SPI3 rst=%#x fw=%#x/%#x panel=%ux%u fbfit=%u irq=%u\n",
	    rst, info[0], info[1], ((uint32_t)info[4] << 8) | info[5],
	    ((uint32_t)info[6] << 8) | info[7], fit, irq_level() ? 1u : 0u);

	unsigned bad_before = 0, esd_before = 0, stale_cnt = 0, reinits = 0, idle_ticks = 0;
	for (;;) {
		bool irq_low = !irq_level();
		if (irq_low) {
			idle_ticks = 0;
			nvt_irq_lo++;
			if (nvt_irq_lo == 1 || nvt_irq_lo == 5 || nvt_irq_lo == 15) {
				uint8_t q16[16] = {0}, qc[30] = {0};
				(void)nvt_read(0x22D00u, q16, 16);
				(void)nvt_read(0x22D00u, qc, 30);
				if (nvt_irq_lo == 1) for (unsigned z = 0; z < 6; z++) d_il1[z] = q16[z];
				redwood_keep("nvt: IL#%u q16=%02x%02x%02x%02x%02x%02x q30=%02x%02x%02x%02x%02x%02x",
				    nvt_irq_lo, q16[0],q16[1],q16[2],q16[3],q16[4],q16[5], qc[0],qc[1],qc[2],qc[3],qc[4],qc[5]);
			}
		} else { idle_ticks++; }
		if (irq_low || (force != 0 && idle_ticks >= 4)) {
			if (!irq_low) idle_ticks = 0;
			if (nvt_read(EVENT_BUF, buffer, REPORT_LEN)) {
				errors++;
			} else {
				errors = 0;
				bad_before = bad_checksums;
				esd_before = esd_reports;
				if (buffer[0] || buffer[1] || buffer[2] || buffer[3] || buffer[4] || buffer[5]) { nvt_nz_cnt++; for (unsigned z = 0; z < 65; z++) nvt_nz[z] = buffer[z]; }
				report(buffer);
				if (bad_checksums != bad_before || esd_reports != esd_before) {
					stale_cnt++;
				} else {
					stale_cnt = 0;
				}
			}
			/* Only reinit SPI on real transport errors, not idle/non-zero packets */
			if (errors >= 10) {
				for (unsigned w = 0; w < MAX_FINGERS; w++) {
					if (down[w]) {
						redwood_touch_post(REDWOOD_TOUCH_UP, w,
						    picture_x(last_x[w]), picture_y(last_y[w]));
						down[w] = false;
					}
				}
				reinits++;
				if (reinits <= 10 || (reinits % 50) == 0) {
					printf("nvt: recover #%u (err=%u stale=%u reports=%u touches=%u bad=%u esd=%u)\n",
					    reinits, errors, stale_cnt, reports, touches, bad_checksums, esd_reports);
				}
				hw_spi3_setup();
				delay_for_interval(5, NSEC_PER_MSEC);
				(void)nvt_set_page(EVENT_BUF); /* NEVER send 0x13 (CMD_OPEN_BLACK_GESTURE)! */
				errors = 0;
				stale_cnt = 0;
			}
		}
		static unsigned tick_cnt; if ((++tick_cnt % 1000) == 0) {
			redwood_keep("nvt: h16=%02x%02x%02x%02x%02x%02x h65=%02x%02x%02x%02x%02x%02x/%02x", d_hw16[0],d_hw16[1],d_hw16[2],d_hw16[3],d_hw16[4],d_hw16[5], d_hw65[0],d_hw65[1],d_hw65[2],d_hw65[3],d_hw65[4],d_hw65[5], d_hw16_64);
			redwood_keep("nvt: bb16=%02x%02x%02x%02x%02x%02x fw=%02x%02x%02x%02x%02x%02x 60=%02x 21c=%02x%02x%02x%02x", d_bb16[0],d_bb16[1],d_bb16[2],d_bb16[3],d_bb16[4],d_bb16[5], d_fw16[0],d_fw16[1],d_fw16[2],d_fw16[3],d_fw16[4],d_fw16[5], d_p60, d_21c[0],d_21c[1],d_21c[2],d_21c[3]);
			redwood_keep("nvt: rw=%02x%02x.%02x%02x%02x%02x il1=%02x%02x%02x%02x%02x%02x il=%u r=%u d=%u", d_rw[0],d_rw[1],d_rw[2],d_rw[3],d_rw[4],d_rw[5], d_il1[0],d_il1[1],d_il1[2],d_il1[3],d_il1[4],d_il1[5], nvt_irq_lo, reports, nvt_dn);
		} delay_for_interval(2u, NSEC_PER_MSEC);
	}
	thread_terminate(current_thread());
}

void redwood_nvt_init(void)
{
	uint32_t which = 0;
	thread_t thread;
	if (!PE_parse_boot_argn("touchscreen", &which, sizeof(which)) || which != 4) return;
	if (kernel_thread_start(nvt_thread, NULL, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}
