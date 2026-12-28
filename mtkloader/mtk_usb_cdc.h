/*
 * Minimal bare-metal USB 2.0 CDC-ACM Serial Console for RMX2001 (MT6785T SSUSB / MTU3).
 *
 * Register map verified directly from RMX2001 kernel-public.tar.gz (mu3d/hal/) and live DT:
 *   - SSUSB MAC  : 0x11200000 (DEV +0x1000, EPCTL_CSR +0x1800, USB2_CSR +0x3400)
 *   - SSUSB IPPC : 0x11203e00
 *   - U2/U3 PHY  : 0x11e40000 (left powered by LK/Preloader; U3 port disabled for simple U2 HS/FS)
 *
 * Pure polled PIO mode (no DMA, no QMU, no IRQs, no heap, no SIMD, strictly aligned).
 * Shows up automatically on Windows (usbser.sys) / Linux (cdc_acm) / macOS as a COM / ttyACM port.
 */
#ifndef MTK_USB_CDC_H
#define MTK_USB_CDC_H

#include <stdint.h>
#include "mtkdbg.h"

#define U3_BASE             0x11200000ULL
#define U3_IPPC_BASE        0x11203e00ULL
#define U3_DEV_BASE         (U3_BASE + 0x1000ULL)
#define U3_EPCTL_BASE       (U3_BASE + 0x1800ULL)
#define U3_USB2_BASE        (U3_BASE + 0x3400ULL)

/* MT6785 U2PHY (usbphy0 @ 0x11e40000, COM_BASE = +0x300) & INFRACFG_AO USB CG */
#define U2PHY_BASE          0x11e40300ULL
#define U2PHY_ACR6          (U2PHY_BASE + 0x18u)
#define U2PHY_ACR4          (U2PHY_BASE + 0x20u)
#define U2PHY_DTM0          (U2PHY_BASE + 0x68u)
#define U2PHY_DTM1          (U2PHY_BASE + 0x6cu)
#define INFRACFG_CG2_CLR    (0x10001000ULL + 0xa8u)
#define INFRA_USB_CG_BIT    (1u << 1)

/* IPPC registers */
#define U3_IP_PW_CTRL0      (U3_IPPC_BASE + 0x00u)
#define U3_IP_PW_CTRL1      (U3_IPPC_BASE + 0x04u)
#define U3_IP_PW_CTRL2      (U3_IPPC_BASE + 0x08u)
#define U3_IP_PW_STS1       (U3_IPPC_BASE + 0x10u)
#define U3_U3_CTRL_0P       (U3_IPPC_BASE + 0x30u)
#define U3_U2_CTRL_0P       (U3_IPPC_BASE + 0x50u)
#define U3_REF_CK_CTRL      (U3_IPPC_BASE + 0x8cu)

/* DEV registers */
#define U3_EPISR            (U3_DEV_BASE + 0x080u)
#define U3_EP0CSR           (U3_DEV_BASE + 0x100u)
#define U3_RXCOUNT0         (U3_DEV_BASE + 0x108u)
#define U3_TXCSR0(ep)       (U3_DEV_BASE + 0x100u + (uint64_t)(ep) * 0x10u)
#define U3_TXCSR1(ep)       (U3_DEV_BASE + 0x104u + (uint64_t)(ep) * 0x10u)
#define U3_TXCSR2(ep)       (U3_DEV_BASE + 0x108u + (uint64_t)(ep) * 0x10u)
#define U3_RXCSR0(ep)       (U3_DEV_BASE + 0x200u + (uint64_t)(ep) * 0x10u)
#define U3_RXCSR1(ep)       (U3_DEV_BASE + 0x204u + (uint64_t)(ep) * 0x10u)
#define U3_RXCSR2(ep)       (U3_DEV_BASE + 0x208u + (uint64_t)(ep) * 0x10u)
#define U3_RXCSR3(ep)       (U3_DEV_BASE + 0x20cu + (uint64_t)(ep) * 0x10u)
#define U3_FIFO(ep)         (U3_DEV_BASE + 0x300u + (uint64_t)(ep) * 0x10u)

/* EPCTL registers */
#define U3_DEVICE_CONF      (U3_EPCTL_BASE + 0x00u)
#define U3_EP_RST           (U3_EPCTL_BASE + 0x04u)

/* USB2 CSR registers */
#define U3_POWER_MGMT       (U3_USB2_BASE + 0x04u)
#define U3_COMMON_INTR_EN   (U3_USB2_BASE + 0x18u)
#define U3_COMMON_INTR      (U3_USB2_BASE + 0x1cu)
#define U3_USB20_TIMING     (U3_USB2_BASE + 0x40u)

/* Bit definitions (from mu3d/hal/) */
#define U3_EP0_MAXP_MASK    0x3ffu
#define U3_EP0_RXPKTRDY     (1u << 16)
#define U3_EP0_SETUPPKTRDY  (1u << 17)
#define U3_EP0_TXPKTRDY     (1u << 18)
#define U3_EP0_DATAEND      (1u << 19)
#define U3_EP0_DPHTX        (1u << 20)
#define U3_EP0_SENTSTALL    (1u << 22)
#define U3_EP0_SENDSTALL    (1u << 25)
#define U3_EP0_W1C_MASK     (U3_EP0_RXPKTRDY | U3_EP0_SETUPPKTRDY | U3_EP0_SENTSTALL)

#define U3_TX_TXPKTRDY      (1u << 16)
#define U3_TX_SENTSTALL     (1u << 22)
#define U3_TX_AUTOSET       (1u << 30)
#define U3_RX_RXPKTRDY      (1u << 16)
#define U3_RX_SENTSTALL     (1u << 22)

#define U3_PM_SUSPENDM_EN   (1u << 0)
#define U3_PM_HS_ENABLE     (1u << 5)
#define U3_PM_SOFT_CONN     (1u << 6)
#define U3_INTR_RESET       (1u << 2)
#define U3_INTR_DISCONN     (1u << 5)

#define U3_FIFOSZ_16        4u
#define U3_FIFOSZ_64        6u
#define U3_FIFOSZ_512       9u

#define CDC_TX_RING_SIZE    4096u

struct cdc_state {
	int inited;
	int configured;
	int dtr_open;
	int is_hs;
	uint8_t addr;
	uint8_t pending_addr;
	uint8_t line_coding[7];
	uint32_t tx_head;
	uint32_t tx_tail;
	uint8_t tx_ring[CDC_TX_RING_SIZE];
	uint32_t resets;
	uint32_t setups;
	uint32_t tx_bytes;
	uint16_t last_req;          /* (bmReq << 8) | bReq */
	uint16_t last_wval;
	uint32_t ep0_wait_setaddr;
	/* Pending EP0 IN multi-packet transfer (MTU3D requires TXPKTRDY first, then DATAEND after clear) */
	const uint8_t *ep0_buf;
	uint32_t ep0_len;
	int ep0_need_dataend;
	int ep0_in_active;
};

static struct cdc_state g_cdc;

/* ---- Standard USB 2.0 CDC-ACM Descriptors (VID 0x1209 / PID 0xDC01) ---- */
static const uint8_t cdc_dev_desc[18] = {
	18, 0x01, 0x00, 0x02,       /* bLength, DEVICE, USB 2.00 */
	0x02, 0x02, 0x00, 64,       /* Class CDC, Subclass ACM, Proto none, EP0 maxp 64 */
	0x09, 0x12, 0x01, 0xdc,     /* VID 0x1209, PID 0xDC01 */
	0x00, 0x01,                 /* bcdDevice 1.00 */
	1, 2, 3,                    /* iManufacturer, iProduct, iSerialNumber */
	1                           /* bNumConfigurations */
};

static uint8_t cdc_cfg_desc[67] = {
	/* Configuration Descriptor */
	9, 0x02, 67, 0, 2, 1, 0, 0x80, 250,
	/* Interface 0: CDC Communication (ACM) */
	9, 0x04, 0, 0, 1, 0x02, 0x02, 0x01, 0,
	/* Header Functional Descriptor */
	5, 0x24, 0x00, 0x10, 0x01,
	/* Call Management Functional Descriptor */
	5, 0x24, 0x01, 0x00, 1,
	/* ACM Functional Descriptor */
	4, 0x24, 0x02, 0x02,
	/* Union Functional Descriptor (ctrl=0, data=1) */
	5, 0x24, 0x06, 0, 1,
	/* EP2 IN: Interrupt Notification (maxp 16) */
	7, 0x05, 0x82, 0x03, 16, 0, 16,
	/* Interface 1: CDC Data */
	9, 0x04, 1, 0, 2, 0x0a, 0x00, 0x00, 0,
	/* EP1 OUT: Bulk (maxp patched at reset: 64 FS / 512 HS) */
	7, 0x05, 0x01, 0x02, 0x40, 0x00, 0,
	/* EP1 IN: Bulk (maxp patched at reset: 64 FS / 512 HS) */
	7, 0x05, 0x81, 0x02, 0x40, 0x00, 0,
};

static const uint8_t cdc_str0[4] = { 4, 0x03, 0x09, 0x04 };
static const uint8_t cdc_str1[] = { 18, 0x03, 'D',0,'u',0,'a',0,'l',0,'C',0,'o',0,'r',0,'e',0 };
static const uint8_t cdc_str2[] = { 30, 0x03, 'R',0,'M',0,'X',0,'2',0,'0',0,'0',0,'1',0,' ',0,'S',0,'e',0,'r',0,'i',0,'a',0,'l',0 };
static const uint8_t cdc_str3[] = { 16, 0x03, 'D',0,'C',0,'-',0,'0',0,'0',0,'0',0,'1',0 };

/* ---- FIFO helpers (exact access width matters: MU3D counts bytes per store width!) ---- */
static inline void cdc_fifo_write(uint32_t ep, const uint8_t *buf, uint32_t len)
{
	uint64_t addr = U3_FIFO(ep);
	uint32_t i = 0;
	while (len - i >= 4u) {
		uint32_t w = (uint32_t)buf[i] |
		             ((uint32_t)buf[i + 1u] << 8) |
		             ((uint32_t)buf[i + 2u] << 16) |
		             ((uint32_t)buf[i + 3u] << 24);
		*(volatile uint32_t *)addr = w;
		i += 4u;
	}
	uint32_t rem = len - i;
	if (rem >= 2u) {
		uint16_t h = (uint16_t)buf[i] | ((uint16_t)buf[i + 1u] << 8);
		*(volatile uint16_t *)addr = h;
		i += 2u;
		rem -= 2u;
	}
	if (rem == 1u) {
		*(volatile uint8_t *)addr = buf[i];
	}
}

static inline void cdc_fifo_read(uint32_t ep, uint8_t *buf, uint32_t len)
{
	uint32_t i = 0;
	while (i < len) {
		uint32_t w = rd32(U3_FIFO(ep));
		for (uint32_t k = 0; k < 4u && i < len; k++, i++) {
			if (buf) {
				buf[i] = (uint8_t)((w >> (k * 8u)) & 0xffu);
			}
		}
	}
}

static inline void cdc_ep0_write_csr(uint32_t set_bits)
{
	uint32_t v = rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK;
	wr32(U3_EP0CSR, v | set_bits);
}

static inline void cdc_ep0_send_next(void)
{
	uint32_t chunk = g_cdc.ep0_len > 64u ? 64u : g_cdc.ep0_len;
	if (chunk) {
		cdc_fifo_write(0u, g_cdc.ep0_buf, chunk);
		g_cdc.ep0_buf += chunk;
		g_cdc.ep0_len -= chunk;
	}
	/* MTU3D rule (musb_gadget_ep0.c): write FIFO + TXPKTRDY first; send DATAEND only AFTER TXPKTRDY clears */
	g_cdc.ep0_need_dataend = (g_cdc.ep0_len == 0u) ? 1 : 0;
	g_cdc.ep0_in_active = 1;
	cdc_ep0_write_csr(U3_EP0_TXPKTRDY);
}

static inline void cdc_ep0_stall(void)
{
	cdc_ep0_write_csr(U3_EP0_SENDSTALL);
}

static inline void cdc_config_endpoints(void)
{
	uint32_t spd = rd32(U3_DEVICE_CONF) & 7u;
	g_cdc.is_hs = (spd == 3u);
	uint32_t maxp = g_cdc.is_hs ? 512u : 64u;
	uint32_t fifosz = g_cdc.is_hs ? U3_FIFOSZ_512 : U3_FIFOSZ_64;

	cdc_cfg_desc[57] = (uint8_t)(maxp & 0xffu);
	cdc_cfg_desc[58] = (uint8_t)(maxp >> 8);
	cdc_cfg_desc[64] = (uint8_t)(maxp & 0xffu);
	cdc_cfg_desc[65] = (uint8_t)(maxp >> 8);

	/* Reset EP0, EP1 IN/OUT, EP2 IN */
	wr32(U3_EP_RST, 0x1u | (0x1u << 1) | (0x3u << 17));
	dbg_delay_us(10);
	wr32(U3_EP_RST, 0u);

	/* EP0 maxp = 64 */
	wr32(U3_EP0CSR, 64u);

	/* EP1 IN: Bulk, FIFO addr 0, segsize maxp */
	wr32(U3_TXCSR0(1u), maxp);
	wr32(U3_TXCSR1(1u), 0x00u);
	wr32(U3_TXCSR2(1u), (fifosz << 16) | 0u);

	/* EP1 OUT: Bulk, FIFO addr 0, segsize maxp */
	wr32(U3_RXCSR0(1u), maxp);
	wr32(U3_RXCSR1(1u), 0x00u);
	wr32(U3_RXCSR2(1u), (fifosz << 16) | 0u);

	/* EP2 IN: Interrupt, maxp 16, FIFO addr 512 (>> 4 = 32), interval 16 */
	wr32(U3_TXCSR0(2u), 16u);
	wr32(U3_TXCSR1(2u), 0x10u);
	wr32(U3_TXCSR2(2u), (16u << 24) | (U3_FIFOSZ_16 << 16) | (512u >> 4));
}

static inline void cdc_handle_setup(void)
{
	uint8_t req[8];
	uint32_t cnt = rd32(U3_RXCOUNT0) & 0x3ffu;
	if (cnt < 8u) {
		cdc_fifo_read(0u, req, cnt);
		cdc_ep0_write_csr(U3_EP0_SETUPPKTRDY);
		return;
	}
	cdc_fifo_read(0u, req, 8u);
	if (cnt > 8u) {
		cdc_fifo_read(0u, 0, cnt - 8u);
	}
	g_cdc.setups++;

	uint8_t bmReq = req[0];
	uint8_t bReq  = req[1];
	uint16_t wVal = (uint16_t)req[2] | ((uint16_t)req[3] << 8);
	uint16_t wLen = (uint16_t)req[6] | ((uint16_t)req[7] << 8);
	g_cdc.last_req = (uint16_t)(((uint16_t)bmReq << 8) | bReq);
	g_cdc.last_wval = wVal;

	/* Clear SETUPPKTRDY right after reading setup packet */
	uint32_t clr = U3_EP0_SETUPPKTRDY;

	if ((bmReq & 0x60u) == 0x20u) {
		/* CDC Class requests */
		if (bReq == 0x20u) {
			/* SET_LINE_CODING (host sends 7 bytes in DATA OUT: clear DPHTX per musb_gadget_ep0.c) */
			wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~(U3_EP0_W1C_MASK | U3_EP0_DPHTX)) | clr);
			for (uint32_t t = 0; t < 20000u; t++) {
				if (rd32(U3_EP0CSR) & U3_EP0_RXPKTRDY) {
					uint32_t n = rd32(U3_RXCOUNT0) & 0x3ffu;
					if (n > 7u) n = 7u;
					cdc_fifo_read(0u, g_cdc.line_coding, n);
					cdc_ep0_write_csr(U3_EP0_RXPKTRDY | U3_EP0_DATAEND);
					return;
				}
				dbg_delay_us(2);
			}
			return;
		} else if (bReq == 0x21u) {
			/* GET_LINE_CODING */
			wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_DPHTX);
			g_cdc.ep0_buf = g_cdc.line_coding;
			g_cdc.ep0_len = wLen < 7u ? wLen : 7u;
			cdc_ep0_send_next();
			return;
		} else if (bReq == 0x22u) {
			/* SET_CONTROL_LINE_STATE (DTR = bit 0) */
			g_cdc.dtr_open = (wVal & 1u) ? 1 : 0;
			wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_DATAEND);
			return;
		}
		wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_DATAEND);
		return;
	}

	/* Standard requests */
	switch (bReq) {
	case 0x05u: /* SET_ADDRESS: MU3D requires writing DEV_ADDR BEFORE DATAEND|SETUPPKTRDY */
		g_cdc.addr = (uint8_t)(wVal & 0x7fu);
		g_cdc.pending_addr = g_cdc.addr;
		g_cdc.ep0_wait_setaddr = 0u;
		wr32(U3_DEVICE_CONF, (rd32(U3_DEVICE_CONF) & ~(0x7fu << 24)) | ((uint32_t)g_cdc.addr << 24));
		wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_DATAEND);
		return;
	case 0x06u: { /* GET_DESCRIPTOR */
		uint8_t dtype = (uint8_t)(wVal >> 8);
		uint8_t didx  = (uint8_t)(wVal & 0xffu);
		const uint8_t *p = 0;
		uint32_t plen = 0;
		if (dtype == 0x01u) {
			p = cdc_dev_desc; plen = sizeof(cdc_dev_desc);
		} else if (dtype == 0x02u) {
			p = cdc_cfg_desc; plen = sizeof(cdc_cfg_desc);
		} else if (dtype == 0x06u) {
			static const uint8_t cdc_qual[10] = { 10, 0x06, 0x00, 0x02, 0x02, 0x02, 0x00, 64, 1, 0 };
			p = cdc_qual; plen = sizeof(cdc_qual);
		} else if (dtype == 0x03u) {
			if (didx == 0u)      { p = cdc_str0; plen = sizeof(cdc_str0); }
			else if (didx == 1u) { p = cdc_str1; plen = sizeof(cdc_str1); }
			else if (didx == 2u) { p = cdc_str2; plen = sizeof(cdc_str2); }
			else if (didx == 3u) { p = cdc_str3; plen = sizeof(cdc_str3); }
		}
		if (!p) {
			wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_SENDSTALL);
			return;
		}
		if (plen > wLen) plen = wLen;
		wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_DPHTX);
		g_cdc.ep0_buf = p;
		g_cdc.ep0_len = plen;
		cdc_ep0_send_next();
		return;
	}
	case 0x09u: /* SET_CONFIGURATION */
		cdc_config_endpoints();
		g_cdc.configured = (wVal & 0xffu) ? 1 : 0;
		wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_DATAEND);
		return;
	case 0x08u: { /* GET_CONFIGURATION */
		static uint8_t cfg_val;
		cfg_val = (uint8_t)g_cdc.configured;
		wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_DPHTX);
		g_cdc.ep0_buf = &cfg_val;
		g_cdc.ep0_len = 1u;
		cdc_ep0_send_next();
		return;
	}
	case 0x00u: { /* GET_STATUS */
		static const uint8_t zero2[2] = { 0, 0 };
		wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_DPHTX);
		g_cdc.ep0_buf = zero2;
		g_cdc.ep0_len = 2u;
		cdc_ep0_send_next();
		return;
	}
	default:
		wr32(U3_EP0CSR, (rd32(U3_EP0CSR) & ~U3_EP0_W1C_MASK) | clr | U3_EP0_SENDSTALL);
		return;
	}
}

static inline void usb_cdc_init(void)
{
	if (g_cdc.inited) {
		return;
	}
	g_cdc.configured = 0;
	g_cdc.dtr_open = 0;
	g_cdc.addr = 0;
	g_cdc.pending_addr = 0;
	g_cdc.ep0_wait_setaddr = 0;
	g_cdc.ep0_buf = 0;
	g_cdc.ep0_len = 0;
	/* Default 115200 8N1 */
	g_cdc.line_coding[0] = 0x00u;
	g_cdc.line_coding[1] = 0xc2u;
	g_cdc.line_coding[2] = 0x01u;
	g_cdc.line_coding[3] = 0x00u;
	g_cdc.line_coding[4] = 0x00u;
	g_cdc.line_coding[5] = 0x00u;
	g_cdc.line_coding[6] = 0x08u;

	/* Ungate INFRACFG_AO_USB_CG (bit 1 of MODULE_SW_CG_2_CLR, clk-mt6785.c) */
	wr32(INFRACFG_CG2_CLR, INFRA_USB_CG_BIT);
	dbg_delay_us(50);

	/* MT6785 U2PHY recover (from mt6785/mtk-phy-asic.c usb_phy_recover) */
	/* Disable UART mux & GPIO mode, clear suspendm / pulldowns / force overrides */
	wr32(U2PHY_ACR4, rd32(U2PHY_ACR4) & ~((1u << 9) | (1u << 8)));
	wr32(U2PHY_DTM0, rd32(U2PHY_DTM0) & ~((1u << 26) | (1u << 23) | (1u << 21) | (1u << 20) |
	     (1u << 19) | (1u << 18) | (1u << 17) | (0xfu << 10) | (1u << 7) | (1u << 6) |
	     (0x3u << 4) | (1u << 2)));
	/* Clear BC1.1 switch, enable OTG VBUS comparator */
	wr32(U2PHY_ACR6, (rd32(U2PHY_ACR6) & ~(1u << 23)) | (1u << 20));
	dbg_delay_us(800);
	/* Force device-mode VBUS valid / B-valid / A-valid / IDDIG=1 (B-device), SESSEND=0 */
	wr32(U2PHY_DTM1, (rd32(U2PHY_DTM1) & ~((1u << 16) | (1u << 4))) |
	     (1u << 13) | (1u << 12) | (1u << 11) | (1u << 10) | (1u << 9) |
	     (1u << 5) | (1u << 3) | (1u << 2) | (1u << 1));
	dbg_delay_us(200);

	/* Enable SSUSB IP + U2 port in device mode, keep U3 port off for clean U2 HS/FS */
	wr32(U3_IP_PW_CTRL0, rd32(U3_IP_PW_CTRL0) | 1u);
	dbg_delay_us(50);
	wr32(U3_IP_PW_CTRL0, rd32(U3_IP_PW_CTRL0) & ~1u);
	wr32(U3_IP_PW_CTRL2, rd32(U3_IP_PW_CTRL2) & ~1u);
	/* U3 port disabled + powered down */
	wr32(U3_U3_CTRL_0P, rd32(U3_U3_CTRL_0P) | 0x3u);
	/* U2 port enabled in device mode */
	wr32(U3_U2_CTRL_0P, (rd32(U3_U2_CTRL_0P) & ~0x7u));
	/* Ref clocks */
	wr32(U3_REF_CK_CTRL, rd32(U3_REF_CK_CTRL) | 0x7u);
	/* Wait briefly for SYS125 / U2 MAC clocks to come out of reset (non-fatal) */
	for (uint32_t i = 0; i < 500u; i++) {
		uint32_t sts = rd32(U3_IP_PW_STS1);
		if ((sts & ((1u << 10) | (1u << 24))) == ((1u << 10) | (1u << 24))) {
			break;
		}
		dbg_delay_us(10);
	}

	/* Force U2 device selection + clear MISC_CTRL */
	wr32(U3_DEV_BASE + 0xc84u, 0u);
	wr32(U3_DEVICE_CONF, (rd32(U3_DEVICE_CONF) & ~((1u << 18) | (1u << 16))) | (1u << 17));
	wr32(U3_DEVICE_CONF, rd32(U3_DEVICE_CONF) & ~(0x7fu << 24));
	wr32(U3_EP0CSR, 64u);

	/* Clear pending interrupts (we poll directly) */
	wr32(U3_COMMON_INTR_EN, 0u);
	wr32(U3_COMMON_INTR, 0xffffffffu);
	wr32(U3_EPISR, 0xffffffffu);

	/* Soft-disconnect briefly so host cleanly re-enumerates, then connect */
	wr32(U3_POWER_MGMT, (rd32(U3_POWER_MGMT) & ~U3_PM_SOFT_CONN) | U3_PM_HS_ENABLE);
	dbg_delay_ms(20);
	wr32(U3_POWER_MGMT, rd32(U3_POWER_MGMT) | U3_PM_HS_ENABLE | U3_PM_SOFT_CONN | U3_PM_SUSPENDM_EN);

	g_cdc.inited = 1;
}

static inline void usb_cdc_putc(char c)
{
	uint32_t next = (g_cdc.tx_head + 1u) % CDC_TX_RING_SIZE;
	if (next != g_cdc.tx_tail) {
		g_cdc.tx_ring[g_cdc.tx_head] = (uint8_t)c;
		g_cdc.tx_head = next;
	}
}

static inline void usb_cdc_puts(const char *s)
{
	while (*s) {
		if (*s == '\n') {
			usb_cdc_putc('\r');
		}
		usb_cdc_putc(*s++);
	}
}

static inline void usb_cdc_disconnect(void)
{
	if (!g_cdc.inited) {
		return;
	}
	wr32(U3_POWER_MGMT, rd32(U3_POWER_MGMT) & ~U3_PM_SOFT_CONN);
	dbg_delay_ms(5);
}

static inline void usb_cdc_poll(void)
{
	if (!g_cdc.inited) {
		return;
	}

	/* 1. Common USB2 events (bus reset / disconnect) */
	uint32_t cmn = rd32(U3_COMMON_INTR);
	if (cmn) {
		wr32(U3_COMMON_INTR, cmn);
		if (cmn & U3_INTR_RESET) {
			g_cdc.resets++;
			g_cdc.configured = 0;
			g_cdc.dtr_open = 0;
			g_cdc.addr = 0;
			g_cdc.pending_addr = 0;
			g_cdc.ep0_wait_setaddr = 0;
			g_cdc.ep0_buf = 0;
			g_cdc.ep0_len = 0;
			g_cdc.ep0_need_dataend = 0;
			g_cdc.ep0_in_active = 0;
			wr32(U3_DEVICE_CONF, rd32(U3_DEVICE_CONF) & ~(0x7fu << 24));
			cdc_config_endpoints();
		}
		if (cmn & U3_INTR_DISCONN) {
			g_cdc.configured = 0;
			g_cdc.dtr_open = 0;
		}
	}

	/* 2. EP0 state machine */
	uint32_t csr0 = rd32(U3_EP0CSR);
	if (csr0 & U3_EP0_SENTSTALL) {
		wr32(U3_EP0CSR, (csr0 & ~U3_EP0_W1C_MASK) | U3_EP0_SENTSTALL);
	}
		/* Handle USB 2.0 SET_CONFIGURATION/etc. clean; leave pending SET_ADDR already applied */
		g_cdc.ep0_wait_setaddr = 0u;
	if (csr0 & U3_EP0_SETUPPKTRDY) {
		g_cdc.ep0_in_active = 0;
		g_cdc.ep0_need_dataend = 0;
		cdc_handle_setup();
	} else if (g_cdc.ep0_in_active && !(csr0 & U3_EP0_TXPKTRDY)) {
		if (g_cdc.ep0_len) {
			cdc_ep0_send_next();
		} else if (g_cdc.ep0_need_dataend) {
			g_cdc.ep0_need_dataend = 0;
			g_cdc.ep0_in_active = 0;
			cdc_ep0_write_csr(U3_EP0_DATAEND);
		} else {
			g_cdc.ep0_in_active = 0;
		}
	} else if (csr0 & U3_EP0_RXPKTRDY) {
		uint32_t n = rd32(U3_RXCOUNT0) & 0x3ffu;
		if (n) cdc_fifo_read(0u, 0, n);
		cdc_ep0_write_csr(U3_EP0_RXPKTRDY);
	}

	if (!g_cdc.configured) {
		return;
	}

	/* 3. Drain EP1 OUT so host writes never block */
	uint32_t rxcsr = rd32(U3_RXCSR0(1u));
	if (rxcsr & U3_RX_RXPKTRDY) {
		uint32_t n = (rd32(U3_RXCSR3(1u)) >> 16) & 0x7ffu;
		if (n) cdc_fifo_read(1u, 0, n);
		wr32(U3_RXCSR0(1u), (rxcsr & ~U3_RX_SENTSTALL) | U3_RX_RXPKTRDY);
	}

	/* 4. Flush pending TX ring out EP1 IN */
	if (g_cdc.tx_head != g_cdc.tx_tail) {
		uint32_t txcsr = rd32(U3_TXCSR0(1u));
		if (!(txcsr & U3_TX_TXPKTRDY)) {
			uint32_t maxp = g_cdc.is_hs ? 512u : 64u;
			uint8_t pkt[64];
			uint32_t n = 0;
			uint32_t limit = maxp < sizeof(pkt) ? maxp : sizeof(pkt);
			while (n < limit && g_cdc.tx_tail != g_cdc.tx_head) {
				pkt[n++] = g_cdc.tx_ring[g_cdc.tx_tail];
				g_cdc.tx_tail = (g_cdc.tx_tail + 1u) % CDC_TX_RING_SIZE;
			}
			if (n) {
				cdc_fifo_write(1u, pkt, n);
				wr32(U3_TXCSR0(1u), (txcsr & ~U3_TX_SENTSTALL) | U3_TX_TXPKTRDY);
				g_cdc.tx_bytes += n;
			}
		}
	}
}

#endif /* MTK_USB_CDC_H */
