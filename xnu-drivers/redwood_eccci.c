/*
 * MT6785T (Realme 6 / RMX2001) cellular modem (MD1 / MOLY.LR13) ECCCI probe.
 *
 * Step 1 (read-only): checks SPM power domain status, bus-protect flags,
 * infrastructure reset/clock state, and — only if MD1 is already powered and
 * unprotected — reads AP_CCIF0 handshake registers and MD1 boot stats.
 * Never writes any register in step 1, so it cannot hang or abort the bus.
 *
 * Register map verified against RMX2001 kernel sources:
 *   drivers/clk/mediatek/clk-mt6785-pg.c
 *   drivers/misc/mediatek/eccci/mt6785/{modem_reg_base.h,md_sys1_platform.c}
 *   arch/arm64/boot/dts/mediatek/mt6785.dts
 *
 * Boot-arg: ccci_step=0 disables, ccci_step=1 runs read-only probe (default 1).
 */
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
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

#define MD1_CFG_PAGE_PHYS               0x1020E000u
#define MD1_CFG_BOOT_STATS_OFF          0x0300u
#define MD1_BOOT_STATS_SELECT_OFF       0x0700u

static inline uint32_t
ccci_rd(vm_offset_t base, uint32_t off)
{
	return *(volatile uint32_t *)(base + off);
}

void redwood_eccci_init(void);

void
redwood_eccci_init(void)
{
	uint32_t step = 1;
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

	if (!powered || !unprotected) {
		redwood_keep("eccci: MD1 is %s; skipping CCIF0/boot_stats reads safely",
		    !powered ? "powered OFF" : "bus-protected");
		return;
	}

	vm_offset_t ccif0 = ml_io_map(AP_CCIF0_PHYS, 0x1000u);
	vm_offset_t md1_cfg = ml_io_map(MD1_CFG_PAGE_PHYS, 0x1000u);
	if (ccif0 == 0 || md1_cfg == 0) {
		redwood_keep("eccci: ccif0/md1_cfg io_map failed");
		return;
	}

	redwood_keep("eccci: CCIF0 con=%#x busy=%#x start=%#x tch=%#x rch=%#x ack=%#x",
	    ccci_rd(ccif0, APCCIF_CON), ccci_rd(ccif0, APCCIF_BUSY),
	    ccci_rd(ccif0, APCCIF_START), ccci_rd(ccif0, APCCIF_TCHNUM),
	    ccci_rd(ccif0, APCCIF_RCHNUM), ccci_rd(ccif0, APCCIF_ACK));
	redwood_keep("eccci: MD1 boot_stats=%#x sel=%#x",
	    ccci_rd(md1_cfg, MD1_CFG_BOOT_STATS_OFF),
	    ccci_rd(md1_cfg, MD1_BOOT_STATS_SELECT_OFF));
}
