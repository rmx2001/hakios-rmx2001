/*
 * MT6785T (Realme 6 / RMX2001) cellular modem (MD1 / MOLY.LR13) ECCCI probe.
 *
 * Step 1 (read-only): checks SPM power domain status, bus-protect flags,
 * infrastructure reset/clock state, and — only if MD1 is already powered and
 * unprotected — reads AP_CCIF0 handshake registers and MD1 boot stats.
 *
 * Step 2 (read-only): parses LK's mblock-17-ccci_tag_mem (0xBFFEF000, 64 KiB)
 * tag table and peeks the first 16 words of mblock-20-ccci (0x8C000000) to
 * discover exact MD1 image layout, SMEM offsets, and whether MD1 is running.
 * Never writes any register in step 1 or step 2.
 *
 * Register map verified against RMX2001 kernel sources:
 *   drivers/clk/mediatek/clk-mt6785-pg.c
 *   drivers/misc/mediatek/eccci/mt6785/{modem_reg_base.h,md_sys1_platform.c}
 *   arch/arm64/boot/dts/mediatek/mt6785.dts
 * Live DT mblock reservations (RMX2001 Android):
 *   mblock-17-ccci_tag_mem: 0xBFFEF000 (0x00010000)
 *   mblock-18-ccci:         0xAC000000 (0x10000000)
 *   mblock-19-md_smem_nc:   0x8E000000 (0x00170000)
 *   mblock-20-ccci:         0x8C000000 (0x00D00000, no-map)
 *
 * Boot-arg: ccci_step=0 disables, 1=step1, 2=step1+step2 read-only (default 2).
 */
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <sys/sysctl.h>
#include <sys/systm.h>
#include <vm/vm_kern.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void redwood_keep(const char *format, ...) __printflike(1, 2);

#define SPM_PHYS                        0x10006000u
#define SPM_PWR_STATUS                  0x0160u
#define SPM_PWR_STATUS_2ND              0x0164u
#define SPM_MD1_PWR_CON                 0x0318u
#define SPM_MD_EXT_BUCK_ISO_CON         0x03B0u
#define MD1_PWR_STA_MASK                (1u << 0)

#define INFRACFG_AO_PHYS                0x10001000u
#define INFRA_MODULE_RESET_STATUS       0x0148u
#define INFRA_TOPAXI_PROTECTEN          0x0220u
#define INFRA_TOPAXI_PROTECTEN_STA1     0x0228u
#define INFRA_TOPAXI_PROTECTEN_1        0x0250u
#define INFRA_TOPAXI_PROTECTEN_STA1_1   0x0258u
#define INFRA_AO_MD_SRCCLKENA           0x0F0Cu

#define MD1_PROT_STEP1_0_MASK           (1u << 7)
#define MD1_PROT_STEP2_0_MASK           ((1u << 3) | (1u << 4))
#define MD1_PROT_STEP2_1_MASK           (1u << 6)

#define AP_CCIF0_PHYS                   0x10209000u
#define APCCIF_CON                      0x00u
#define APCCIF_BUSY                     0x04u
#define APCCIF_START                    0x08u
#define APCCIF_TCHNUM                   0x0Cu
#define APCCIF_RCHNUM                   0x10u
#define APCCIF_ACK                      0x14u
#define APCCIF_CHDATA                   0x100u

#define MD1_CFG_PAGE_PHYS               0x1020E000u
#define MD1_CFG_BOOT_STATS_OFF          0x0300u
#define MD1_BOOT_STATS_SELECT_OFF       0x0700u
#define MD_CCIF0_PHYS                   0x1020A000u

static char md1_status_buf[256] = "not probed";
static unsigned md1_tags_found;

/* LK reserved-memory regions from RMX2001 live DT */
#define CCCI_TAG_MEM_PHYS               0xBFFEF000u
#define CCCI_TAG_MEM_SIZE               0x00010000u
#define CCCI_MD1_RSV_PHYS               0x8C000000u
#define CCCI_MD1_SMEM_NC_PHYS           0x8E000000u

/* MediaTek LK ccci tag header: char name[16]; uint32_t size; uint32_t pad; */
struct ccci_lk_tag_hdr {
	char name[16];
	uint32_t size;
	uint32_t reserved;
};

static inline uint32_t
ccci_rd(vm_offset_t base, uint32_t off)
{
	return *(const volatile uint32_t *)(base + off);
}

static void
ccci_dump_tags(void)
{
	vm_offset_t tag_va = ml_io_map(CCCI_TAG_MEM_PHYS, 0x2000u);
	if (tag_va == 0) {
		redwood_keep("eccci: step2 tag_mem io_map failed");
		return;
	}

	/* Dump first 256 B using strictly 32-bit volatile reads (Device-nGnRnE safe). */
	for (unsigned row = 0; row < 8; row++) {
		uint32_t off_r = row * 32u;
		uint32_t a0 = ccci_rd(tag_va, off_r + 0);
		uint32_t a1 = ccci_rd(tag_va, off_r + 4);
		uint32_t a2 = ccci_rd(tag_va, off_r + 8);
		uint32_t a3 = ccci_rd(tag_va, off_r + 12);
		uint32_t a4 = ccci_rd(tag_va, off_r + 16);
		uint32_t a5 = ccci_rd(tag_va, off_r + 20);
		uint32_t a6 = ccci_rd(tag_va, off_r + 24);
		uint32_t a7 = ccci_rd(tag_va, off_r + 28);
		redwood_keep("eccci: tag+%#02x: %08x %08x %08x %08x %08x %08x %08x %08x",
		    off_r, a0, a1, a2, a3, a4, a5, a6, a7);
	}

	/* Walk up to 24 LK tags using strictly 32-bit volatile reads. */
	uint32_t off = 0;
	unsigned found = 0;
	while (off + sizeof(struct ccci_lk_tag_hdr) <= 0x2000u && found < 24) {
		uint32_t h[4];
		char nm[17];
		uint32_t sz, rsv;
		bool printable = true;

		h[0] = ccci_rd(tag_va, off + 0);
		h[1] = ccci_rd(tag_va, off + 4);
		h[2] = ccci_rd(tag_va, off + 8);
		h[3] = ccci_rd(tag_va, off + 12);
		memcpy(nm, h, 16);
		nm[16] = '\0';
		if (nm[0] == '\0' || (uint8_t)nm[0] < 0x20 || (uint8_t)nm[0] > 0x7e) {
			break;
		}
		for (int i = 0; i < 16 && nm[i] != '\0'; i++) {
			if ((uint8_t)nm[i] < 0x20 || (uint8_t)nm[i] > 0x7e) {
				printable = false;
				break;
			}
		}
		if (!printable) {
			break;
		}
		sz = ccci_rd(tag_va, off + 16);
		rsv = ccci_rd(tag_va, off + 20);
		if (sz > 0x1000u || off + sizeof(struct ccci_lk_tag_hdr) + sz > 0x2000u) {
			redwood_keep("eccci: tag '%s' bad sz=%#x rsv=%#x", nm, sz, rsv);
			break;
		}
		uint32_t voff = off + (uint32_t)sizeof(struct ccci_lk_tag_hdr);
		uint32_t v0 = sz >= 4 ? ccci_rd(tag_va, voff + 0) : 0;
		uint32_t v1 = sz >= 8 ? ccci_rd(tag_va, voff + 4) : 0;
		uint32_t v2 = sz >= 12 ? ccci_rd(tag_va, voff + 8) : 0;
		uint32_t v3 = sz >= 16 ? ccci_rd(tag_va, voff + 12) : 0;
		redwood_keep("eccci: tag[%u] '%s' sz=%u: %08x %08x %08x %08x",
		    found, nm, sz, v0, v1, v2, v3);
		off += (uint32_t)sizeof(struct ccci_lk_tag_hdr) + ((sz + 3u) & ~3u);
		found++;
	}
	redwood_keep("eccci: step2 parsed %u tags (next off=%#x)", found, off);
	md1_tags_found = found;

	/* Peek first words of mblock-20 (MD1 img/reserved) & mblock-19 (SMEM non-cache) */
	vm_offset_t md_va = ml_io_map(CCCI_MD1_RSV_PHYS, 0x1000u);
	if (md_va != 0) {
		redwood_keep("eccci: md1_rsv @%#x: %08x %08x %08x %08x",
		    CCCI_MD1_RSV_PHYS,
		    ccci_rd(md_va, 0), ccci_rd(md_va, 4),
		    ccci_rd(md_va, 8), ccci_rd(md_va, 12));
	}
	vm_offset_t sm_va = ml_io_map(CCCI_MD1_SMEM_NC_PHYS, 0x1000u);
	if (sm_va != 0) {
		redwood_keep("eccci: smem_nc @%#x: %08x %08x %08x %08x",
		    CCCI_MD1_SMEM_NC_PHYS,
		    ccci_rd(sm_va, 0), ccci_rd(sm_va, 4),
		    ccci_rd(sm_va, 8), ccci_rd(sm_va, 12));
	}
}

static int
sysctl_md1_status(__unused struct sysctl_oid *oidp, __unused void *arg1, __unused int arg2, struct sysctl_req *req)
{
	return SYSCTL_OUT(req, md1_status_buf, strlen(md1_status_buf) + 1);
}

SYSCTL_DECL(_kern_redwood);
SYSCTL_PROC(_kern_redwood, OID_AUTO, md1_status, CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED | CTLFLAG_ANYBODY,
    NULL, 0, sysctl_md1_status, "A", "MT6785 MD1 MOLY.LR13 ECCCI status");

void redwood_eccci_init(void);

void
redwood_eccci_init(void)
{
	uint32_t step = 2;
	vm_offset_t spm, infra;
	uint32_t pwr1, pwr2, md1_con, buck_iso;
	uint32_t rst_sta, prot0, prot0_sta, prot1, prot1_sta, srcck;
	bool powered, unprotected;

	(void)PE_parse_boot_argn("ccci_step", &step, sizeof(step));
	if (step == 0) {
		return;
	}

	spm = ml_io_map(SPM_PHYS, 0x1000u);
	infra = ml_io_map(INFRACFG_AO_PHYS, 0x1000u);
	if (spm == 0 || infra == 0) {
		redwood_keep("eccci: io_map failed (spm=%#lx infra=%#lx)",
		    (unsigned long)spm, (unsigned long)infra);
		return;
	}

	pwr1 = ccci_rd(spm, SPM_PWR_STATUS);
	pwr2 = ccci_rd(spm, SPM_PWR_STATUS_2ND);
	md1_con = ccci_rd(spm, SPM_MD1_PWR_CON);
	buck_iso = ccci_rd(spm, SPM_MD_EXT_BUCK_ISO_CON);

	rst_sta = ccci_rd(infra, INFRA_MODULE_RESET_STATUS);
	prot0 = ccci_rd(infra, INFRA_TOPAXI_PROTECTEN);
	prot0_sta = ccci_rd(infra, INFRA_TOPAXI_PROTECTEN_STA1);
	prot1 = ccci_rd(infra, INFRA_TOPAXI_PROTECTEN_1);
	prot1_sta = ccci_rd(infra, INFRA_TOPAXI_PROTECTEN_STA1_1);
	srcck = ccci_rd(infra, INFRA_AO_MD_SRCCLKENA);

	powered = ((pwr1 & MD1_PWR_STA_MASK) != 0) && ((pwr2 & MD1_PWR_STA_MASK) != 0);
	unprotected = ((prot0_sta & (MD1_PROT_STEP1_0_MASK | MD1_PROT_STEP2_0_MASK)) == 0) &&
	    ((prot1_sta & MD1_PROT_STEP2_1_MASK) == 0);

	redwood_keep("eccci: step1 pwr=%#x/%#x md1_con=%#x buck_iso=%#x rst=%#x srcck=%#x",
	    pwr1, pwr2, md1_con, buck_iso, rst_sta, srcck);
	redwood_keep("eccci: prot0=%#x(sta=%#x) prot1=%#x(sta=%#x) on=%d unprot=%d",
	    prot0, prot0_sta, prot1, prot1_sta, powered ? 1 : 0, unprotected ? 1 : 0);

	if (powered && unprotected) {
		vm_offset_t ccif0 = ml_io_map(AP_CCIF0_PHYS, 0x1000u);
		vm_offset_t md_ccif0 = ml_io_map(MD_CCIF0_PHYS, 0x1000u);
		vm_offset_t md1_cfg = ml_io_map(MD1_CFG_PAGE_PHYS, 0x1000u);
		if (ccif0 != 0 && md1_cfg != 0) {
			uint32_t bs = ccci_rd(md1_cfg, MD1_CFG_BOOT_STATS_OFF);
			uint32_t bsel = ccci_rd(md1_cfg, MD1_BOOT_STATS_SELECT_OFF);
			uint32_t busy = ccci_rd(ccif0, APCCIF_BUSY);
			uint32_t rch = ccci_rd(ccif0, APCCIF_RCHNUM);
			uint32_t md_busy = md_ccif0 ? ccci_rd(md_ccif0, APCCIF_BUSY) : 0;
			uint32_t md_rch = md_ccif0 ? ccci_rd(md_ccif0, APCCIF_RCHNUM) : 0;
			redwood_keep("eccci: AP_CCIF0 con=%#x busy=%#x start=%#x tch=%#x rch=%#x ack=%#x",
			    ccci_rd(ccif0, APCCIF_CON), busy,
			    ccci_rd(ccif0, APCCIF_START), ccci_rd(ccif0, APCCIF_TCHNUM),
			    rch, ccci_rd(ccif0, APCCIF_ACK));
			if (md_ccif0 != 0) {
				redwood_keep("eccci: MD_CCIF0 con=%#x busy=%#x start=%#x tch=%#x rch=%#x ack=%#x",
				    ccci_rd(md_ccif0, APCCIF_CON), md_busy,
				    ccci_rd(md_ccif0, APCCIF_START), ccci_rd(md_ccif0, APCCIF_TCHNUM),
				    md_rch, ccci_rd(md_ccif0, APCCIF_ACK));
			}
			redwood_keep("eccci: MD1 boot_stats=%#x sel=%#x ch0=%#x %#x %#x %#x",
			    bs, bsel,
			    ccci_rd(ccif0, APCCIF_CHDATA + 0),
			    ccci_rd(ccif0, APCCIF_CHDATA + 4),
			    ccci_rd(ccif0, APCCIF_CHDATA + 8),
			    ccci_rd(ccif0, APCCIF_CHDATA + 12));
			snprintf(md1_status_buf, sizeof(md1_status_buf),
			    "on=%d unprot=%d boot_stats=%#x sel=%#x ap_ccif=%#x/%#x md_ccif=%#x/%#x tags=%u",
			    1, 1, bs, bsel, busy, rch, md_busy, md_rch, md1_tags_found);
		}
	} else {
		redwood_keep("eccci: MD1 is %s; skipping CCIF0/boot_stats reads safely",
		    !powered ? "powered OFF" : "bus-protected");
		snprintf(md1_status_buf, sizeof(md1_status_buf),
		    "on=%d unprot=%d pwr=%#x/%#x", powered ? 1 : 0, unprotected ? 1 : 0, pwr1, pwr2);
	}

	if (step >= 2) {
		ccci_dump_tags();
		if (powered && unprotected) {
			vm_offset_t md1_cfg = ml_io_map(MD1_CFG_PAGE_PHYS, 0x1000u);
			vm_offset_t ccif0 = ml_io_map(AP_CCIF0_PHYS, 0x1000u);
			vm_offset_t md_ccif0 = ml_io_map(MD_CCIF0_PHYS, 0x1000u);
			uint32_t bs = md1_cfg ? ccci_rd(md1_cfg, MD1_CFG_BOOT_STATS_OFF) : 0;
			uint32_t busy = ccif0 ? ccci_rd(ccif0, APCCIF_BUSY) : 0;
			uint32_t rch = ccif0 ? ccci_rd(ccif0, APCCIF_RCHNUM) : 0;
			uint32_t md_busy = md_ccif0 ? ccci_rd(md_ccif0, APCCIF_BUSY) : 0;
			uint32_t md_rch = md_ccif0 ? ccci_rd(md_ccif0, APCCIF_RCHNUM) : 0;
			snprintf(md1_status_buf, sizeof(md1_status_buf),
			    "on=1 unprot=1 boot_stats=%#x ap_ccif=%#x/%#x md_ccif=%#x/%#x tags=%u",
			    bs, busy, rch, md_busy, md_rch, md1_tags_found);
		}
	}
}
