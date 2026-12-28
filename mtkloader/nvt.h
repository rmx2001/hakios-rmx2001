/*
 * Realme 6 (RMX2001, MT6785T) Novatek NT36672C_NF loader using HW SPI3 (0x11013000).
 * Verified on live hardware: chipID(0x1F64E) = 0C 00 00 72 66 03 over SPI3_A (func 1).
 * Register map: NT36675_memory_map (EVENT_BUF=0x22D00, support_hw_crc=2 3-byte lengths).
 * Never programs controller flash; uploads Header + ILM + DLM to SRAM only.
 */
#ifndef NVT_H
#define NVT_H

#include <stdint.h>
#include "mtkspi.h"
#include "nvtfw.h"

#define NVT_EVENT_BUF        0x22D00u
#define NVT_HOST_CMD         0x50u
#define NVT_RESET_COMPLETE   0x60u
#define NVT_FWINFO           0x78u
#define NVT_PROJECTID        0x9Au

#define NVT_SWRST_N8         0x03F0FEu
#define NVT_SPI_READ_FAST    0x03F310u
#define NVT_BOOT_RDY         0x3F10Du
#define NVT_BLD_CRC_EN       0x3F30Eu

#define NVT_ILM_DES          0x3F128u
#define NVT_ILM_LEN          0x3F118u  /* 3 bytes for support_hw_crc=2 */
#define NVT_G_ILM_CRC        0x3F100u
#define NVT_DLM_DES          0x3F12Cu
#define NVT_DLM_LEN          0x3F130u  /* 3 bytes for support_hw_crc=2 */
#define NVT_G_DLM_CRC        0x3F104u

#define NVT_R_ILM_CRC        0x3F120u
#define NVT_R_DLM_CRC        0x3F124u
#define NVT_DMA_CRC_FLAG     0x3F134u

#define NVT_RESET_INIT       0xA0u
#define NVT_RESET_MAX        0xAFu

#define RMX_SPI3_BASE        0x11013000ULL
#define RMX_TOP_BASE         0x10000000ULL
#define RMX_INFRA_BASE       0x10001000ULL
#define RMX_IOCFG_RT         0x11EA0000ULL
#define RMX_IOCFG_LT         0x11F20000ULL

#define NVT_PIN_IRQ          1u
#define NVT_PIN_RESET        2u
#define NVT_PIN_MO           150u
#define NVT_PIN_CS           153u
#define NVT_PIN_CLK          165u
#define NVT_PIN_MI           166u

static inline void rmx_gpio_dir(unsigned pin, int out_mode)
{
	uint32_t off = (pin / 32u) * 0x10u + (out_mode ? 0x004u : 0x008u);
	wr32(GPIO_BASE + off, 1u << (pin % 32u));
}
static inline void rmx_gpio_set(unsigned pin, int high)
{
	uint32_t off = 0x100u + (pin / 32u) * 0x10u + (high ? 0x004u : 0x008u);
	wr32(GPIO_BASE + off, 1u << (pin % 32u));
}
static inline int rmx_gpio_get(unsigned pin)
{
	uint32_t off = 0x200u + (pin / 32u) * 0x10u;
	return (int)((rd32(GPIO_BASE + off) >> (pin % 32u)) & 1u);
}
static inline void rmx_gpio_mode(unsigned pin, uint32_t func)
{
	uint32_t off = 0x300u + (pin / 8u) * 0x10u;
	uint32_t sh = (pin % 8u) * 4u;
	wr32(GPIO_BASE + off, (rd32(GPIO_BASE + off) & ~(0xfu << sh)) | ((func & 0xfu) << sh));
}

static int nvt_xfer(const uint8_t *tx, uint8_t *rx, unsigned len)
{
	const uint32_t CMD_BASE = (1u << 12) | (1u << 13);
	unsigned done = 0;
	int paused = 0;
	if (!len || len > 256u) return -1;
	wr32(RMX_SPI3_BASE + 0x18u, CMD_BASE | 4u);
	dbg_delay_us(1);
	wr32(RMX_SPI3_BASE + 0x18u, CMD_BASE);
	(void)rd32(RMX_SPI3_BASE + 0x1cu);
	while (done < len) {
		unsigned count = (len - done) > 32u ? 32u : (len - done);
		uint32_t cmd = CMD_BASE;
		/* Packet length must be written BEFORE TX FIFO words. */
		wr32(RMX_SPI3_BASE + 0x04u, ((count - 1u) << 16) | 5u);
		for (unsigned i = 0; i < count; i += 4) {
			uint32_t word = 0;
			for (unsigned j = 0; j < 4 && i + j < count; j++)
				word |= (uint32_t)(tx ? tx[done + i + j] : 0u) << (8u * j);
			wr32(RMX_SPI3_BASE + 0x10u, word);
		}
		if (done + count < len) cmd |= (1u << 4);
		wr32(RMX_SPI3_BASE + 0x18u, cmd | (paused ? 2u : 1u));
		/* At 1MHz: 8us/byte + margin before polling non-destructive STATUS1 idle bit. */
		dbg_delay_us(count * 8u + 14u);
		unsigned t;
		for (t = 0; t < 4000; t++) {
			if (rd32(RMX_SPI3_BASE + 0x20u) & 1u) break;
			dbg_delay_us(10);
		}
		if (t == 4000) {
			wr32(RMX_SPI3_BASE + 0x18u, CMD_BASE | 4u);
			wr32(RMX_SPI3_BASE + 0x18u, CMD_BASE);
			return -1;
		}
		(void)rd32(RMX_SPI3_BASE + 0x1cu);
		paused = (done + count < len);
		for (unsigned i = 0; i < count; i += 4) {
			uint32_t word = rd32(RMX_SPI3_BASE + 0x14u);
			for (unsigned j = 0; j < 4 && i + j < count; j++)
				if (rx) rx[done + i + j] = (uint8_t)(word >> (8u * j));
		}
		done += count;
	}
	dbg_delay_us(6);
	return paused ? -1 : 0;
}

static void nvt_hw_init(void)
{
	/* Enable input buffers & IRQ pull-up */
	wr32(RMX_IOCFG_RT + 0x60u, rd32(RMX_IOCFG_RT + 0x60u) | (1u << 5));
	wr32(RMX_IOCFG_LT + 0x40u, rd32(RMX_IOCFG_LT + 0x40u) | (1u << 4));
	wr32(RMX_IOCFG_LT + 0x60u, rd32(RMX_IOCFG_LT + 0x60u) & ~(1u << 4));
	wr32(RMX_IOCFG_LT + 0x80u, rd32(RMX_IOCFG_LT + 0x80u) | (1u << 4));

	rmx_gpio_mode(NVT_PIN_IRQ, 0);
	rmx_gpio_dir(NVT_PIN_IRQ, 0);
	rmx_gpio_mode(NVT_PIN_RESET, 0);
	rmx_gpio_set(NVT_PIN_RESET, 1); /* keep HIGH (verified safe for incell LCD) */
	rmx_gpio_dir(NVT_PIN_RESET, 1);

	/* SPI3_A pins to func 1 */
	rmx_gpio_mode(NVT_PIN_MO, 1);
	rmx_gpio_mode(NVT_PIN_CS, 1);
	rmx_gpio_mode(NVT_PIN_CLK, 1);
	rmx_gpio_mode(NVT_PIN_MI, 1);
	__asm__ volatile("dsb sy");
	dbg_delay_ms(5);

	/* 26MHz spi_sel, ungate SPI3 (infra+0xa8 bit 10), configure 1MHz mode 0 */
	wr32(RMX_TOP_BASE + 0x78u, (3u << 8) | (1u << 15));
	wr32(RMX_TOP_BASE + 0x04u, 1u << 21);
	wr32(RMX_INFRA_BASE + 0xa8u, 1u << 10);
	wr32(RMX_SPI3_BASE + 0x18u, 4u);
	wr32(RMX_SPI3_BASE + 0x18u, 0u);
	wr32(RMX_SPI3_BASE + 0x28u, 12u | (12u << 16)); /* 26MHz / 26 = 1MHz */
	wr32(RMX_SPI3_BASE + 0x00u, 5u | (5u << 16));
	wr32(RMX_SPI3_BASE + 0x24u, 0u); /* PAD_SEL = 0 (SPI3_A) */
	__asm__ volatile("dsb sy");
	dbg_delay_ms(2);
}

static int nvt_set_page(uint32_t addr)
{
	uint8_t buf[3] = { 0xffu, (uint8_t)((addr >> 15) & 0xffu), (uint8_t)((addr >> 7) & 0xffu) };
	return nvt_xfer(buf, NULL, 3);
}

static int nvt_write8(uint32_t addr, uint8_t value)
{
	uint8_t buf[2] = { (uint8_t)((addr & 0x7fu) | 0x80u), value };
	if (nvt_set_page(addr)) return -1;
	return nvt_xfer(buf, NULL, 2);
}

static int nvt_write_buf(uint32_t addr, const uint8_t *data, uint32_t len)
{
	uint8_t buf[32];
	while (len) {
		uint32_t page_rem = 128u - (addr & 127u);
		uint32_t want = len > page_rem ? page_rem : len;
		if (want > 28u) want = 28u; /* single 32-byte FIFO transfer, matches begonia_touch.c */
		if (nvt_set_page(addr)) return -1;
		buf[0] = (uint8_t)((addr & 0x7fu) | 0x80u);
		for (uint32_t i = 0; i < want; i++) buf[1 + i] = data[i];
		if (nvt_xfer(buf, NULL, want + 1u)) return -1;
		addr += want;
		data += want;
		len -= want;
	}
	return 0;
}

static int nvt_read(uint32_t addr, uint8_t *data, uint32_t len)
{
	uint8_t tx[128], rx[128];
	if (len > 126u) len = 126u;
	tx[0] = (uint8_t)(addr & 0x7fu);
	for (uint32_t i = 1; i < len + 2u; i++) tx[i] = 0;
	if (nvt_set_page(addr)) return -1;
	if (nvt_xfer(tx, rx, len + 2u)) return -1;
	for (uint32_t i = 0; i < len; i++) data[i] = rx[2 + i];
	return 0;
}

struct nvt_info {
	uint8_t ver, ver_bar, x_num, y_num, buttons, type;
	uint16_t max_x, max_y, pid;
	uint8_t reset_state;
};

static void nvt_read_info(struct nvt_info *info)
{
	uint8_t buf[16] = { 0 };
	(void)nvt_read(NVT_EVENT_BUF | NVT_FWINFO, buf, sizeof(buf));
	info->ver = buf[0];
	info->ver_bar = buf[1];
	info->x_num = buf[2];
	info->y_num = buf[3];
	info->max_x = (uint16_t)((buf[4] << 8) | buf[5]);
	info->max_y = (uint16_t)((buf[6] << 8) | buf[7]);
	info->buttons = buf[10];
	info->type = buf[13];
	info->reset_state = 0;
	(void)nvt_read(NVT_EVENT_BUF | NVT_RESET_COMPLETE, &info->reset_state, 1);
	buf[0] = buf[1] = 0;
	(void)nvt_read(NVT_EVENT_BUF | NVT_PROJECTID, buf, 2);
	info->pid = (uint16_t)((buf[1] << 8) | buf[0]);
}

static int nvt_awake(const struct nvt_info *info)
{
	return (uint8_t)(info->ver + info->ver_bar) == 0xffu && info->ver != 0 &&
	    info->reset_state >= NVT_RESET_INIT && info->reset_state <= NVT_RESET_MAX;
}

static int nvt_crc_bank(uint32_t des, uint32_t sram, uint32_t len_reg, uint32_t size,
    uint32_t crc_reg, uint32_t crc)
{
	uint8_t buf[5];
	if (nvt_set_page(des)) return -1;
	buf[0] = (uint8_t)((des & 0x7fu) | 0x80u);
	buf[1] = (uint8_t)(sram & 0xffu);
	buf[2] = (uint8_t)((sram >> 8) & 0xffu);
	buf[3] = (uint8_t)((sram >> 16) & 0xffu);
	if (nvt_xfer(buf, NULL, 4)) return -1;

	/* support_hw_crc == 2: 3-byte length */
	buf[0] = (uint8_t)((len_reg & 0x7fu) | 0x80u);
	buf[1] = (uint8_t)(size & 0xffu);
	buf[2] = (uint8_t)((size >> 8) & 0xffu);
	buf[3] = (uint8_t)((size >> 16) & 0x01u);
	if (nvt_xfer(buf, NULL, 4)) return -1;

	buf[0] = (uint8_t)((crc_reg & 0x7fu) | 0x80u);
	buf[1] = (uint8_t)(crc & 0xffu);
	buf[2] = (uint8_t)((crc >> 8) & 0xffu);
	buf[3] = (uint8_t)((crc >> 16) & 0xffu);
	buf[4] = (uint8_t)((crc >> 24) & 0xffu);
	return nvt_xfer(buf, NULL, 5);
}

static struct {
	uint8_t sram_match, sram_total;
	uint8_t sram0[4];
	uint8_t bld_before, bld_after;
	uint8_t crc_ack_tries, crc_ack_val;
	uint8_t dma_flag, state_last;
	uint32_t r_ilm, r_dlm;
} nvt_diag;

static uint8_t nvt_pre_id[6];
static uint8_t nvt_pre_irq, nvt_pre_rst;
static int nvt_was_awake, nvt_attempts;

static uint32_t nvt_read32(uint32_t addr)
{
	uint8_t b[4] = { 0 };
	(void)nvt_read(addr, b, 4);
	return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void nvt_check_sram(uint32_t sram, uint32_t bin, uint32_t n)
{
	uint8_t b[16] = { 0 };
	if (n > sizeof(b)) n = sizeof(b);
	if (nvt_read(sram, b, n) == 0) {
		for (uint32_t i = 0; i < n; i++) {
			nvt_diag.sram_match += (b[i] == nvt_fw[bin + i]);
			nvt_diag.sram_total++;
		}
	} else {
		nvt_diag.sram_total += (uint8_t)n;
	}
}

static uint8_t nvt_download(void)
{
	uint8_t state = 0;
	for (uint32_t i = 0; i < sizeof(nvt_diag); i++) ((uint8_t *)&nvt_diag)[i] = 0;

	(void)nvt_write8(NVT_SWRST_N8, 0xAAu); /* hakios-xaga sw_reset_idle */
	dbg_delay_ms(2);
	if (nvt_write8(NVT_SWRST_N8, 0x69u)) return 0;
	dbg_delay_ms(10);
	if (nvt_write8(NVT_SPI_READ_FAST, 0x00u)) return 0; /* hakios-xaga & hakios-apollo: fast read OFF */
	dbg_delay_ms(2);

	for (uint32_t i = 0; i < NVT_PART_COUNT; i++) {
		uint32_t len = nvt_part[i].size + 1u;
		if (nvt_part[i].bin + len > NVT_FW_SIZE) len = NVT_FW_SIZE - nvt_part[i].bin;
		if (nvt_write_buf(nvt_part[i].sram, nvt_fw + nvt_part[i].bin, len)) return 0;
	}

	(void)nvt_read(nvt_part[0].sram, nvt_diag.sram0, 4);
	for (uint32_t i = 0; i < NVT_PART_COUNT; i++) {
		nvt_check_sram(nvt_part[i].sram, nvt_part[i].bin, 16);
	}

	if (nvt_crc_bank(NVT_ILM_DES, nvt_part[0].sram, NVT_ILM_LEN, nvt_part[0].size,
	    NVT_G_ILM_CRC, nvt_part[0].crc)) return 0;
	if (nvt_crc_bank(NVT_DLM_DES, nvt_part[1].sram, NVT_DLM_LEN, nvt_part[1].size,
	    NVT_G_DLM_CRC, nvt_part[1].crc)) return 0;

	{
		uint8_t v = 0;
		(void)nvt_read(NVT_BLD_CRC_EN, &v, 1);
		nvt_diag.bld_before = v;
		(void)nvt_write8(NVT_BLD_CRC_EN, (uint8_t)(v | 0x80u));
		(void)nvt_read(NVT_BLD_CRC_EN, &nvt_diag.bld_after, 1);
	}

	for (int i = 0; i < 10; i++) {
		uint8_t buf[2];
		(void)nvt_set_page(NVT_EVENT_BUF);
		buf[0] = (uint8_t)(NVT_RESET_COMPLETE | 0x80u); buf[1] = 0x00u;
		(void)nvt_xfer(buf, NULL, 2);
		buf[0] = (uint8_t)(NVT_HOST_CMD | 0x80u); buf[1] = 0xaeu;
		(void)nvt_xfer(buf, NULL, 2);
		buf[0] = 0xffu;
		(void)nvt_read(NVT_EVENT_BUF | NVT_RESET_COMPLETE, buf, 1);
		nvt_diag.crc_ack_tries = (uint8_t)(i + 1);
		nvt_diag.crc_ack_val = buf[0];
		if (buf[0] == 0x00u) break;
	}

	(void)nvt_write8(NVT_BOOT_RDY, 1u);
	dbg_delay_ms(5);
	(void)nvt_set_page(NVT_EVENT_BUF);

	for (int i = 0; i < 100; i++) {
		dbg_delay_ms(10);
		if (nvt_read(NVT_EVENT_BUF | NVT_RESET_COMPLETE, &state, 1) == 0) {
			nvt_diag.state_last = state;
			if (state >= NVT_RESET_INIT && state <= NVT_RESET_MAX) return state;
		}
	}
	nvt_diag.r_ilm = nvt_read32(NVT_R_ILM_CRC);
	nvt_diag.r_dlm = nvt_read32(NVT_R_DLM_CRC);
	(void)nvt_read(NVT_DMA_CRC_FLAG, &nvt_diag.dma_flag, 1);
	return 0;
}

static int nvt_bring_up(struct nvt_info *info)
{
	nvt_hw_init();
	nvt_pre_irq = (uint8_t)rmx_gpio_get(NVT_PIN_IRQ);
	nvt_pre_rst = (uint8_t)rmx_gpio_get(NVT_PIN_RESET);
	(void)nvt_read(0x1F64Eu, nvt_pre_id, 6);

	nvt_read_info(info);
	nvt_was_awake = nvt_awake(info);
	for (int attempt = 1; attempt <= 3; attempt++) {
		uint8_t state = nvt_download();
		nvt_attempts = attempt;
		nvt_read_info(info);
		if (state && nvt_awake(info)) return 1;
		dbg_delay_ms(20u * (uint32_t)attempt);
	}
	return 0;
}

#endif /* NVT_H */
