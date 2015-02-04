/*
 * PCIe support for Pegmatite platforms.
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 *
 */
#include <linux/kernel.h>
#include <linux/pci.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/interrupt.h>
#include <linux/init.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/version.h>
#include "pcie.h"

static inline struct pegmatite_pcie_controller *sys_to_controller(struct pci_sys_data *sys)
{
	return sys->private_data;
}

static u32 pcie_read(void * addr)
{
	u32 val;

	__asm__ __volatile__(
		"ldr	%0, [%1]\n\t"
		"mov	%0, %0\n\t"
		: "=r" (val)
		: "r" (addr));

	return val;
}

int pcie_link_up(struct pegmatite_pcie_controller *controller)
{
	u32 app_link_status, cap_link_status;
	pci_cfg_t *cfgRegs = (pci_cfg_t *)controller->pcie_lclcfg_base;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;
	int rc = 0;

	if ((app_link_status = (readl(&appRegs->AStat) & PCIE_APP_STATUS_REG_LINK_UP) == PCIE_APP_STATUS_REG_LINK_UP) &&
	(cap_link_status = (readl(&cfgRegs->LLinkContStatus) & PCIE_CAP_LINK_STATUS_LINK_UP_MASK) == PCIE_CAP_LINK_STATUS_LINK_UP)) {
		rc = 1;
	}

	return (rc);
}

static int pegmatite_pcie_read_conf(struct pci_bus *bus, unsigned int devfn,
				int where, int size, u32 *val)
{
	struct pegmatite_pcie_controller *controller = sys_to_controller(bus->sysdata);
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;
	void * addr;
	unsigned long flags;

	/*
	 * this is local config space
	 */
	if ((bus->number == 0) && (PCI_SLOT(devfn) == 0)) {
		addr = controller->pcie_lclcfg_base;
	} else {
		addr = controller->pcie_core_base;
	}

	/*
	 * look for downstream device
	 */
	if (!pcie_link_up(controller))
	{
 		PCIE_PRINTK(DBG_LINK, "%s:%d, No Link, bus: %d, dev: %d\n", __func__, __LINE__, bus->number, PCI_SLOT(devfn));
		*val = 0xffffffff;
		return PCIBIOS_DEVICE_NOT_FOUND;
 	}

	spin_lock_irqsave(&controller->pcie_lock, flags);
	// fix up cfg control reg to issue correct cfg type
	if (bus->number <= 1)
		writel((1 << PCIE_CFG_CTRL_BUS_NUM_SH), &appRegs->CfgControl);
	else
		writel(PCIE_CFG_CTRL_TYPE_1 |
			(bus->number << PCIE_CFG_CTRL_BUS_NUM_SH) |
			devfn,
			&appRegs->CfgControl);

	*val = pcie_read(addr + (where & ~3));

	/* check for UR */
	if (__raw_readl(&appRegs->AIntP) & (1 << 9))
	{
		__raw_writel((1 << 9), &appRegs->AIntAck);
		*val = 0xffffffff;
		spin_unlock_irqrestore(&controller->pcie_lock, flags);
		return PCIBIOS_SUCCESSFUL;
	}

	if (size == 1)
		*val = (*val >> (8 * (where & 3))) & 0xff;
	else if (size == 2)
		*val = (*val >> (8 * (where & 3))) & 0xffff;
	spin_unlock_irqrestore(&controller->pcie_lock, flags);

	return PCIBIOS_SUCCESSFUL;
}

static int pegmatite_pcie_write_conf(struct pci_bus *bus, unsigned int devfn,
				 int where, int size, u32 val)
{
	struct pegmatite_pcie_controller *controller = sys_to_controller(bus->sysdata);
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;
	void * addr;
	unsigned long flags;
	int ret = PCIBIOS_SUCCESSFUL;

	/*
	 * this is local config space
	 */
	if ((bus->number == 0) && (PCI_SLOT(devfn) == 0)) {
		addr = controller->pcie_lclcfg_base;
	} else {
		addr = controller->pcie_core_base;
	}

	/*
	 * look for downstream device
	 */
	if (!pcie_link_up(controller))
	{
 		PCIE_PRINTK(DBG_LINK, "%s:%d, No Link, bus: %d, dev: %d\n", __func__, __LINE__, bus->number, PCI_SLOT(devfn));
		return PCIBIOS_DEVICE_NOT_FOUND;
 	}

	spin_lock_irqsave(&controller->pcie_lock, flags);
    // fix up cfg control reg to issue correct cfg type
	if (bus->number <= 1)
		writel((1 << PCIE_CFG_CTRL_BUS_NUM_SH), &appRegs->CfgControl);
	else
		writel(PCIE_CFG_CTRL_TYPE_1 |
			(bus->number << PCIE_CFG_CTRL_BUS_NUM_SH) |
			devfn,
			&appRegs->CfgControl);

	if (size == 4) {
		writel(val, addr + (where & ~3));
	} else if (size == 2) {
		writew(val, addr + (where & ~3) + (where & 3));
	} else if (size == 1) {
		writeb(val, addr + (where & ~3) + (where & 3));
	} else {
		ret = PCIBIOS_BAD_REGISTER_NUMBER;
	}
	spin_unlock_irqrestore(&controller->pcie_lock, flags);
	return ret;
}

static struct pci_ops pegmatite_pcie_ops = {
	.read	= pegmatite_pcie_read_conf,
	.write	= pegmatite_pcie_write_conf,
};

void pcie_enable_msi_int(struct pegmatite_pcie_controller *controller)
{
	int i;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	for (i=0; i<4; i++) {
		writel(0xffffffff, &appRegs->RC_MSI_IRQ[i].Mask);
	}
}

void pcie_set_class_revid(struct pegmatite_pcie_controller *controller)
{
	pci_cfg_t *cfgRegs = (pci_cfg_t *)controller->pcie_lclcfg_base;
	u32 class;

	class = readl(&cfgRegs->ClassRevID);
	class |= (PCI_CLASS_SYSTEM_OTHER << 16);
	writel(class, &cfgRegs->ClassRevID);
}

void pegmatite_endpoint_enable(struct pegmatite_pcie_controller *controller)
{
	u32 i;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;
	pci_cfg_t *cfgRegs = (pci_cfg_t *)controller->pcie_lclcfg_base;

	/*
	 * enable the LTSSM in the core to start Link training sequences
	 */
	writel(PCIE_APP_CTRL_REG_LTSSM_EN, &appRegs->ACtrl);

	/*
	 * fix up the class register
	 */
	pcie_set_class_revid(controller);

	/*
	 * fix up BAR0 mask register (it's write only) to set size
	 */
	//writel(controller->pcie_mem_size - 1, &cfgRegs->LCfgBAR0Mask);
	writel(0x2000000 - 1, &cfgRegs->LCfgBAR0Mask);
	writel(0xffffffff, &cfgRegs->LCfgBAR1Mask);

	for (i=0; i<PCIE_INBOUND_APPERATURES; i++)
		writel(0xd0000000 + (i*PCIE_APPERATURE_SIZE), &appRegs->InAddrXlt[i]);

	writel(controller->pcie_mem_space, &appRegs->BAR0);
	writel(controller->pcie_mem_space, &cfgRegs->BAR0);

	/* Set bits 19:17 to 111 to enable up to 128 MSI interrupts */
	writel((0x000e0000 | readl(&cfgRegs->LMsiCtrl)), &cfgRegs->LMsiCtrl);

	/* setup the outbound address translate regs for APB accesses */
	for (i=0; i<PCIE_OUTBOUND_APPERATURES; i++)
		writel(0xd0000000 + (i*PCIE_APPERATURE_SIZE), &appRegs->OutAddrXlt[i]);
}

/*
 * Take the phy out of reset if in reset.
 * If not in reset, do nothing.
 * Returns 0 if already in reset, 1 if initialization
 * needs to be performed.
 */
static int pcie_phy_exit_reset(void)
{
	/*
	 * We need to check PCIeRstCtl in the APMU.  Not in fpga
	 */
	return 1;
}

int pcie_cal_done_check(struct pegmatite_pcie_controller *controller)
{
	u16 data=0;
	int rc=0;
	int i=0;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	data = readw(&appRegs->CAL_REG0);
	while (((data & (0x4000)) != 0x4000) && (i < 5))
	{
		i++;
		msleep(10);
		data = readw(&appRegs->CAL_REG0);
	}

	if ((data & (0x4000)) != 0x4000)
		rc = -1;

	return(rc);
}

int pcie_pll_lock_check(struct pegmatite_pcie_controller *controller)
{
	u16 data=0;
	int rc=0;
	int i=0;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	data = readw(&appRegs->POWER_REG0);
	while (((data & (0x100)) != 0x100) && (i < 5))
	{
		i++;
		msleep(10);
		data = readw(&appRegs->POWER_REG0);
	}

	if ((data & (0x100)) != 0x100)
		rc = -1;

	return(rc);
}

int pcie_pclk_check(struct pegmatite_pcie_controller *controller)
{
	u16 data=0;
	int rc=0;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	data = readw(&appRegs->LANE_STATUS1);
	if ((data & (0x1)) != 0x1)
		rc = -1;

	return(rc);
}

int pcie_ref_clock_check(struct pegmatite_pcie_controller *controller)
{
	u16 data=0;
	int rc=0;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	data = readw(&appRegs->LANE_STATUS0);
	if ((data & (0x6)) != 0x6)
		rc = -1;

	return(rc);
}

int pcie_rx_term_enb(struct pegmatite_pcie_controller *controller)
{
	u16 data=0;
	int rc=0;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	data = readw(&appRegs->GLOB_MISC_CTRL);
	data &= (1<<5);
	writew(data, &appRegs->GLOB_MISC_CTRL);

	return(rc);
}

int pcie_init_phy(struct pegmatite_pcie_controller *controller)
{
	int rc=0;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	if (pcie_phy_exit_reset()) {
#if 0
		/* set ClkDiv to 3 per Marvell */
		writel(3, &appRegs->PhyRegAccess);
#endif

		/* 8-bit, 250MHz PIPE */
		writew(0x0025, &appRegs->GLOB_CLK_CTRL);
		writew(0x0005, &appRegs->GLOB_DP_CFG);
		writew(0x0101, &appRegs->LANE_CFG0);
		writew(0x3001, &appRegs->LANE_CFG1);
		writew(0x011f, &appRegs->GLOB_TRIGGER);
		writew(0x1000, &appRegs->LANE_CFG0);
		writew(0x0011, &appRegs->LANE_CFG1);
		writew(0xfc60, &appRegs->POWER_REG0);
		writew(0x0240, &appRegs->CAL_REG0);
		writew(0x0024, &appRegs->GLOB_CLK_CTRL);

		/* wait 10ms for PHY clock to lock */
		msleep(10);

		/* check for ref clock */
		PCIE_PRINTK(DBG_INFO, "PCIe checking for Ref Clock\n");
		rc = pcie_ref_clock_check(controller);
		if (rc < 0)
		{
			PCIE_PRINTK(DBG_ERROR, "PCIe Ref Clock not detected\n");
			goto fail;
		}

		/* check for PLL lock */
		PCIE_PRINTK(DBG_INFO, "PCIe checking for PLL lock\n");
		rc = pcie_pll_lock_check(controller);
		if (rc < 0)
		{
			PCIE_PRINTK(DBG_ERROR, "PCIe PLL not locked\n");
			goto fail;
		}

		/* check for pclk */
		PCIE_PRINTK(DBG_INFO, "PCIe checking for PCLK\n");
		rc = pcie_pclk_check(controller);
		if (rc < 0)
		{
			PCIE_PRINTK(DBG_ERROR, "PCIe PCLK not detected\n");
			goto fail;
		}

		/* check for calibration sequence complete */
		PCIE_PRINTK(DBG_INFO, "PCIe checking for Calibration Complete\n");
		rc = pcie_cal_done_check(controller);
		if (rc < 0)
		{
			PCIE_PRINTK(DBG_ERROR, "PCIe Calibration Not Complete\n");
			goto fail;
		}
		/* enable Rx termination */
		rc = pcie_rx_term_enb(controller);
	}
fail:
	return(rc);
}

static int pegmatite_pcie_setup(int nr, struct pci_sys_data *sys)
{
	struct pegmatite_pcie_controller *controller = sys_to_controller(sys);
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;
	pci_cfg_t *cfgRegs = (pci_cfg_t *)controller->pcie_lclcfg_base;
	struct resource *res;
	u32 i=0, val;
	u16 cmd;

	pcie_init_phy(controller);

	/*
	 * Request resources.
	 */
	res = kcalloc(1, sizeof(struct resource), GFP_KERNEL);
	printk(KERN_ERR "%s:%d, res: 0x%08x, sys: 0x%08x\n", __func__, __LINE__, (int)res, (int)sys);
	if (!res)
		panic("pegmatite_pci_setup unable to alloc resources");

	res->name = "PCIe Memory Space";
	res->flags = IORESOURCE_MEM;
	res->start = controller->pcie_mem_space;
	res->end = res->start + controller->pcie_mem_size - 1;

	request_resource(&iomem_resource, res);
	pci_add_resource_offset(&sys->resources, res, sys->mem_offset);

	/*
	 * Master + slave enable.
	 */
	cmd = readw(&cfgRegs->Cmd);
	cmd &= ~PCI_COMMAND_SERR;
	cmd |= PCI_COMMAND_MEMORY;
	cmd |= PCI_COMMAND_MASTER;
	writew(cmd, &cfgRegs->Cmd);

	pcie_enable_msi_int(controller);

	/*
	 * fix up the class register
	 */
	pcie_set_class_revid(controller);

	/* disable BAR0 for RC */
	writel(0xffffffff, &cfgRegs->LCfgBAR0Mask);
	/* disable BAR1 for RC */
	writel(0xffffffff, &cfgRegs->LCfgBAR1Mask);

	for (i=0; i<PCIE_OUTBOUND_APPERATURES; i++)
		writel(0xd0000000 + (i*PCIE_APPERATURE_SIZE), &appRegs->OutAddrXlt[i]);

	/* fixup the base and limit regs to allow EP's to access DRAM and regs
	 * DRAM -- 0x00000000-0xbfffffff
	 * Regs -- 0xd0000000-0xffffffff
	 */
	writew(0xc000, &cfgRegs->MemBase);
	writew(0xc000, &cfgRegs->PrefMemBase);
	writew(0xcfff, &cfgRegs->MemLimit);
	writew(0xcfff, &cfgRegs->PrefMemLimit);

	/* enable some error reporting */
	val = readl(&cfgRegs->LDevContStatus);
	writel(val | 0xf, &cfgRegs->LDevContStatus);

#ifdef ENABLE_ERROR_IRQS
	val = readl(&cfgRegs->LRootErrCmd);
	writel(val | 0x7, &cfgRegs->LRootErrCmd);

	val = readl(&appRegs->AIntEn);
	writel(PCIE_APP_INT_ERROR_MASK, &appRegs->AIntEn);
#endif

#ifdef ENABLE_PME_IRQS
	/* enable pme */
	val = readl(&appRegs->AIntEn);
	writel(PCIE_APP_INT_PME_MASK, &appRegs->AIntEn);
#endif

	/*
	 * enable the LTSSM in the core to start Link training sequences
	 */
	writel(PCIE_APP_CTRL_REG_LTSSM_EN, &appRegs->ACtrl);
	PCIE_PRINTK(DBG_INFO, "%s:%d, start PCIe Link Training...\n", __func__, __LINE__);

	/*
	 * wait about 4000 msec for link-up
	 */
	while (
		((readl(&appRegs->AStat) & PCIE_APP_STATUS_REG_LINK_UP) != PCIE_APP_STATUS_REG_LINK_UP) &&
		((readl(&cfgRegs->LLinkContStatus) & PCIE_CAP_LINK_STATUS_LINK_UP_MASK) != PCIE_CAP_LINK_STATUS_LINK_UP) &&
		(i<400)) {
		i++;
		msleep(10);
	}

	/*
	 * if a device is detected
	 * then delay for about 200 msec after link is up
	 */
	if (readl(&appRegs->AStat) & PCIE_APP_STATUS_REG_LINK_UP) {
		PCIE_PRINTK(DBG_INFO, "%s:%d, PCIe Link Up...\n", __func__, __LINE__);
		PCIE_PRINTK(DBG_INFO, "%s:%d, link_width = %d\n", __func__, __LINE__, (readl(&cfgRegs->LLinkContStatus) & PCIE_CAP_LINK_STATUS_NEG_WIDTH) >> 20);
		return 1;

	} else {
		PCIE_PRINTK(DBG_INFO, "%s:%d, no PCIe devices detected\n", __func__, __LINE__);
		return 0;
	}
}

static struct pci_bus *pegmatite_pcie_scan_bus(int nr, struct pci_sys_data *sys)
{
	return pci_scan_root_bus(NULL, sys->busnr, &pegmatite_pcie_ops, sys, &sys->resources);
}

static int pcie_error_irq_handler(struct pegmatite_pcie_controller *controller, int bug_on_fatal, struct seq_file *f)
{
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;
	pci_cfg_t *lclCfg         = (pci_cfg_t *)(controller->pcie_lclcfg_base);
	u32 int_enb = 0, int_pend=0, dev=0, dev_stat=0, fatal=0, error=0;

	if (readl(&appRegs->AIntP) & PCIE_APP_INT_ERROR_MASK)
	{
		int_enb = readl(&appRegs->AIntEn);
		writel(0, &appRegs->AIntEn);
		int_pend = readl(&appRegs->AIntP) & PCIE_APP_INT_ERROR_MASK;
		if (int_pend)
			error = 1;
		seq_printf(f, "PCIe Error Interrupt: ");
		seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&appRegs->AIntP, int_pend);
		if (int_pend & (1 << 0))
			seq_printf(f, "\tTraining Reset from Device\n");
		if (int_pend & (1 << 3))
			seq_printf(f, "\tTarget Lookup Empty\n");
		if (int_pend & (1 << 4))
			seq_printf(f, "\tTarget Completion Abort\n");
		if (int_pend & (1 << 8))
			seq_printf(f, "\tRADM Completion Abort\n");
		if (int_pend & (1 << 9))
			seq_printf(f, "\tRADM Completion UR\n");
		if (int_pend & (1 << 11))
			seq_printf(f, "\tRADM Completion Timeout\n");
		if (int_pend & (1 << 13))
			seq_printf(f, "\tRADM Correctable Error\n");
		if (int_pend & (1 << 14))
			seq_printf(f, "\tRADM Non-Fatal Error\n");
		if (int_pend & (1 << 15))
		{
			seq_printf(f, "\tRADM Fatal Error\n");
			fatal=1;
		}
		if (int_pend & (1 << 22))
			seq_printf(f, "\tAER Error MSI -- %x\n", (readl(&appRegs->AIntP) & (0x1f << 16)) >> 16 );
		if (int_pend & (1 << 23))
			seq_printf(f, "\tAER IRQ -- %x\n", (readl(&appRegs->AIntP) & (0x1f << 16)) >> 16 );
		if (int_pend & (1 << 24))
		{
			seq_printf(f, "\tLink Request Reset\n");
			fatal=1;
		}
		if (int_pend & (1 << 28))
			seq_printf(f, "\tInvalid Inbound TLP Type\n");
		if (int_pend & (1 << 29))
		{
			seq_printf(f, "\tSystem Error\n");
			fatal=1;
		}
		if (int_pend & (1 << 30))
		{
			seq_printf(f, "\tRADMx Tag Lookup Error\n");
			fatal=1;
		}
		if (int_pend & (1 << 31))
		{
			seq_printf(f, "\tGM Tag Lookup Error\n");
			fatal=1;
		}

		if (readl(&lclCfg->LDevContStatus) & 0xffff0000)
		{
			seq_printf(f, "Device Status: ");
			dev = readl(&lclCfg->LDevContStatus);
			dev_stat = (dev >> 16) & 0xffff;
			if (dev_stat)
				error = 1;
				seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&lclCfg->LDevContStatus , dev_stat);
			if (dev_stat & (1 << 0))
				seq_printf(f, "\tCorrectable Error\n");
			if (dev_stat & (1 << 1))
				seq_printf(f, "\tNon-Fatal Error\n");
			if (dev_stat & (1 << 2))
			{
				seq_printf(f, "\tFatal Error\n");
				fatal=1;
			}
			if (dev_stat & (1 << 3))
				seq_printf(f, "\tUnsupported Request\n");
			writel(dev | (dev_stat << 16), &lclCfg->LDevContStatus);
			seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&lclCfg->LDevContStatus , readl(&lclCfg->LDevContStatus));
		}

		if (readl(&lclCfg->LCorrStat))
		{
			seq_printf(f, "AER Correctable Status: ");
			dev_stat = readl(&lclCfg->LCorrStat);
			if (dev_stat) error = 1;
				seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&lclCfg->LCorrStat, dev_stat);
			if (dev_stat & (1 << 0))
				seq_printf(f, "\tReceiver Error\n");
			if (dev_stat & (1 << 6))
				seq_printf(f, "\tBad TLP\n");
			if (dev_stat & (1 << 7))
				seq_printf(f, "\tBad DLLP\n");
			if (dev_stat & (1 << 8))
				seq_printf(f, "\tREPLAY_NUM Rollover\n");
			if (dev_stat & (1 << 12))
				seq_printf(f, "\tReplay Timer Timeout\n");
			writel(dev_stat, &lclCfg->LCorrStat);
			seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&lclCfg->LCorrStat, readl(&lclCfg->LCorrStat));
		}

		if (readl(&lclCfg->LUCorrStat))
		{
			seq_printf(f, "AER Uncorrectable Status: ");
			dev_stat = readl(&lclCfg->LUCorrStat);
			if (dev_stat)
				error = 1;
			seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&lclCfg->LUCorrStat, dev_stat);
			if (dev_stat & (1 << 0))
				seq_printf(f, "\tTraining Error\n");
			if (dev_stat & (1 << 4))
				seq_printf(f, "\tData Link Protocol Error\n");
			if (dev_stat & (1 << 12))
				seq_printf(f, "\tPoisoned TLP\n");
			if (dev_stat & (1 << 13))
				seq_printf(f, "\tFlow Control Protocol Error\n");
			if (dev_stat & (1 << 14))
				seq_printf(f, "\tCompletion Timeout\n");
			if (dev_stat & (1 << 15))
				seq_printf(f, "\tCompleter Abort\n");
			if (dev_stat & (1 << 16))
				seq_printf(f, "\tUnexpected Completion\n");
			if (dev_stat & (1 << 17))
				seq_printf(f, "\tReceiver Overflow\n");
			if (dev_stat & (1 << 18))
				seq_printf(f, "\tMalformed TLP\n");
			if (dev_stat & (1 << 19))
				seq_printf(f, "\tECRC Error\n");
			if (dev_stat & (1 << 20))
				seq_printf(f, "\tUnsupported Request Error\n");
			fatal = 1;
			writel(dev_stat, &lclCfg->LUCorrStat);
			seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&lclCfg->LUCorrStat, readl(&lclCfg->LUCorrStat));
		}

		if (readl(&lclCfg->LRootErrStat))
		{
			seq_printf(f, "AER Root Error Status: ");
			dev_stat = readl(&lclCfg->LRootErrStat);
			if (dev_stat)
				error = 1;
			seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&lclCfg->LRootErrStat, dev_stat);
			if (dev_stat & (1 << 0))
				seq_printf(f, "\tCorrectable Error\n");
			if (dev_stat & (1 << 1))
				seq_printf(f, "\tMultiple Correctable Error\n");
			if (dev_stat & (1 << 2))
			{
				seq_printf(f, "\tUncorrectable Error Message\n");
				fatal = 1;
			}
			if (dev_stat & (1 << 3))
			{
				seq_printf(f, "\tMultiple Uncorrectable Error Message\n");
				fatal = 1;
			}
			if (dev_stat & (1 << 4))
			{
				seq_printf(f, "\tFirst Uncorrectable Fatal\n");
				fatal = 1;
			}
			if (dev_stat & (1 << 5))
			{
				seq_printf(f, "\tNon-Fatal Error Messages\n");
				fatal = 1;
			}
			if (dev_stat & (1 << 6))
			{
				seq_printf(f, "\tFatal Error Messages\n");
				fatal = 1;
			}
			seq_printf(f, "\tMessage Number = 0x%x\n", (dev_stat >> 27) & 0xf);
			writel(dev_stat, &lclCfg->LRootErrStat);
			seq_printf(f, "(0x%08x) = 0x%08x\n", (u32)&lclCfg->LRootErrStat, readl(&lclCfg->LRootErrStat));
		}

		seq_printf(f, "Command/Status: ");
		seq_printf(f, "(0x%08x) = 0x%04x\n", (u32)&lclCfg->Stat, readw(&lclCfg->Stat));

		writel(int_pend, &appRegs->AIntAck);
		seq_printf(f, "int_pend(0x%08x) = 0x%08x\n", (u32)&appRegs->AIntP, readl(&appRegs->AIntP));
		writel(int_enb, &appRegs->AIntEn);
	}
	if (fatal && bug_on_fatal) BUG();

	return(error);
}

static int pcie_dump_regs(void __iomem *base, int offset, int max, struct seq_file *f)
{
    u32 i;

    for (i=0; i<max; i+=16) {
        seq_printf(f, "%08x : %08x %08x %08x %08x\n",
                (int)(base + offset + i),
                readl(base + offset + i),
                readl(base+offset+i+4),
                readl(base+offset+i+8),
                readl(base+offset+i+12));
    }
    seq_printf(f, "\n\n");

    return 0;
}

static int pcie_dump_trg_config(struct seq_file *f, void *offset) {
	struct pegmatite_pcie_controller *controller = (struct pegmatite_pcie_controller *)f->private;
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	seq_printf(f, "\n\t\tPCIe Target Cfg Regs\n");
	if (pcie_link_up(controller))
	{
		pcie_dump_regs(controller->pcie_core_base, 0, 0xB0, f);
	}
	else
		seq_printf(f, "\t\t\t...Link Down\n");

	if (readl(&appRegs->AIntP) & (1 << 9))
	{
		writel((1 << 9), &appRegs->AIntAck);
		seq_printf(f, "UR Detected, data is invalid!\n\n");
	}

	return 0;
}

static int pcie_trg_bus_config(struct file *file, const char *buffer, size_t count, loff_t *offset) {
	int rc, bus, dev, func;
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3,10,0))
	struct pegmatite_pcie_controller *controller = PDE(file->f_path.dentry->d_inode)->data;
#else
	struct pegmatite_pcie_controller *controller = PDE_DATA(file_inode(file));
#endif
	pci_app_regs_t *appRegs   = (pci_app_regs_t *)controller->pcie_app_base;

	rc = sscanf(buffer, "%i %i %i", &bus, &dev, &func);

	if (bus == 0)
	{
		printk("\n\nNot changing CfgControl reg due to invalid bus number (0)\n");
		printk("Use pcielclcfg to dump bus 0 cfg regs or try another bus number\n\n");
		return(count);
	}
	else
		printk("\n\nSetting PCIe config cycles to read bus:%d dev:%d func:%d\n\n", bus, dev, func);

// fix up cfg control reg to issue correct cfg type
	if (bus <= 1)
		writel((1 << PCIE_CFG_CTRL_BUS_NUM_SH), &appRegs->CfgControl);
	else
		writel(PCIE_CFG_CTRL_TYPE_1 |
			((bus & 0xff) << PCIE_CFG_CTRL_BUS_NUM_SH) |
			((dev & 0x1f) << PCIE_CFG_CTRL_DEV_NUM_SH) |
			((func & 0x7) << PCIE_CFG_CTRL_FUNC_NUM_SH),
			&appRegs->CfgControl);

	return(count);
}

static int pcie_trgcfg_proc_open(struct inode *inode, struct file *file) {
    void *ctx;

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3,10,0))
    ctx = PDE(inode)->data;
#else
    ctx = PDE_DATA(inode);
#endif

    return single_open(file, pcie_dump_trg_config, ctx);
}

static const struct file_operations pcie_trgcfg_proc_fops = {
    .owner   = THIS_MODULE,
    .open    = pcie_trgcfg_proc_open,
    .read    = seq_read,
    .write   = pcie_trg_bus_config,
    .llseek  = seq_lseek,
    .release = single_release,
};

static int pcie_dump_app_regs(struct seq_file *f, void *offset) {
	struct pegmatite_pcie_controller *controller = (struct pegmatite_pcie_controller *)f->private;

	seq_printf(f, "\n\t\tPCIe Application Regs\n");
	pcie_dump_regs(controller->pcie_app_base, 0, 0x100, f);
	pcie_dump_regs(controller->pcie_app_base, 0x1000, 0x40, f);

    return 0;
}

static int pcie_appreg_proc_open(struct inode *inode, struct file *file) {
    void *ctx;

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3,10,0))
    ctx = PDE(inode)->data;
#else
    ctx = PDE_DATA(inode);
#endif

    return single_open(file, pcie_dump_app_regs, ctx);
}

static const struct file_operations pcie_appreg_proc_fops = {
    .owner   = THIS_MODULE,
    .open    = pcie_appreg_proc_open,
    .read    = seq_read,
    .llseek  = seq_lseek,
    .release = single_release,
};

static int pcie_dump_lcl_config(struct seq_file *f, void *offset) {
	struct pegmatite_pcie_controller *controller = (struct pegmatite_pcie_controller *)f->private;

    pcie_dump_regs(controller->pcie_lclcfg_base, 0, 0x140, f);

	return 0;
}

static int pcie_lclcfg_proc_open(struct inode *inode, struct file *file) {
    void *ctx;

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3,10,0))
    ctx = PDE(inode)->data;
#else
    ctx = PDE_DATA(inode);
#endif

    return single_open(file, pcie_dump_lcl_config, ctx);
}

static const struct file_operations pcie_lclcfg_proc_fops = {
    .owner   = THIS_MODULE,
    .open    = pcie_lclcfg_proc_open,
    .read    = seq_read,
    .llseek  = seq_lseek,
    .release = single_release,
};

static int pcie_proc_error (struct seq_file *f, void *offset) {
	struct pegmatite_pcie_controller *controller = (struct pegmatite_pcie_controller *)f->private;

	seq_printf(f, "\n\nChecking for PCIe Errors...\n");
	if (!pcie_error_irq_handler(controller, 0, f))
		seq_printf(f, "No Errors Detected\n");

    return 0;
}

static int pcie_err_proc_open(struct inode *inode, struct file *file) {
    void *ctx;

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3,10,0))
    ctx = PDE(inode)->data;
#else
    ctx = PDE_DATA(inode);
#endif

    return single_open(file, pcie_proc_error, ctx);
}

static const struct file_operations pcie_err_proc_fops = {
    .owner   = THIS_MODULE,
    .open    = pcie_err_proc_open,
    .read    = seq_read,
    .llseek  = seq_lseek,
    .release = single_release,
};

static void pci_init_proc( struct pegmatite_pcie_controller *controller )
{
	proc_create_data("pcie_err",    S_IRUGO, NULL, &pcie_err_proc_fops, controller);
	proc_create_data("pcielclcfg",  S_IRUGO, NULL, &pcie_lclcfg_proc_fops, controller);
	proc_create_data("pcieappregs", S_IRUGO, NULL, &pcie_appreg_proc_fops, controller);
	proc_create_data("pcietrgcfg",  0, NULL, &pcie_trgcfg_proc_fops, controller);
}

static void pegmatite_root_complex_enable(struct pegmatite_pcie_controller *controller)
{
	struct hw_pci hw;

	memset(&hw, 0, sizeof(hw));
	hw.nr_controllers = 1;
	hw.private_data = (void **)&controller;
	hw.setup = pegmatite_pcie_setup;
	hw.scan = pegmatite_pcie_scan_bus;

	pcibios_setup("no debug");

	pci_common_init(&hw);

	/* this will enable any bridges -- with this allowing memory cycles and bus mastering */
	pci_assign_unassigned_resources();
}

static int pegmatite_pcie_probe(struct platform_device *pdev)
{
	struct pegmatite_pcie_controller *controller;
	struct device_node *np = pdev->dev.of_node;
	int ret = 0;

	controller = devm_kzalloc(&pdev->dev, sizeof(struct pegmatite_pcie_controller), GFP_KERNEL);
	if (!controller) {
		dev_err(&pdev->dev, "%s: memory alloc failed!\n", __func__);
		return  -ENOMEM;
	}
	controller->pdev = pdev;
	platform_set_drvdata(pdev, controller);

	controller->pcie_core_base = of_iomap(np, 0);
	if (!controller->pcie_core_base) {
		dev_err(&pdev->dev, "ioremap failed for pcie core base address\n");
		return -ENODEV;
	}
	controller->pcie_lclcfg_base = controller->pcie_core_base + PCIE_LCL_CFG_OFFSET;
	controller->pcie_app_base = of_iomap(np, 1);
	if (!controller->pcie_app_base) {
		dev_err(&pdev->dev, "ioremap failed for pcie core base address\n");
		ret = -ENODEV;
		goto error_unmap_base;
	}

	controller->irq = irq_of_parse_and_map(np, 0);
	if (!controller->irq) {
		dev_err(&pdev->dev, "failed to map pcie irq\n");
		ret = -ENODEV;
		goto error_unmap_app;
	}

	if (of_property_read_u32(np, "pci_mem_space", &controller->pcie_mem_space)) {
		dev_err(&pdev->dev, "no pcie memory space declared\n");
		ret = -ENODEV;
		goto error_unmap_app;
	}

	if (of_property_read_u32(np, "pci_mem_size", &controller->pcie_mem_size)) {
		dev_err(&pdev->dev, "no pcie memory size declared\n");
		ret = -ENODEV;
		goto error_unmap_app;
	}

	if (of_property_read_u32(np, "fpga", &controller->fpga)) {
		controller->fpga = 0;
	}

	/* On fpga systems you can set endpoint/root complex via an fpgad register*/
	if (controller->fpga) {
		if (of_property_read_u32(np, "endpoint", &controller->endpoint)) {
			controller->endpoint = 0;
		}
	}

	/*
	 * If this is an fpga system we need to set the endpoint mode
	 * via the fpgad pcie config register
	 */
	if(controller->fpga) {
		void __iomem *fpgad_pcie_config = ioremap(FPGAD_PCIE_CONFIG, 4);
		if(fpgad_pcie_config) {
			writel(controller->endpoint, fpgad_pcie_config);
			iounmap(fpgad_pcie_config);
		}
	} else {
		/* If this is real silicon then read the endpoint config from???? */
		controller->endpoint = 0;
	}

	if (controller->endpoint) {
		pegmatite_endpoint_enable(controller);
	} else {
		pegmatite_root_complex_enable(controller);
	}

	controller->pcie_lock = __SPIN_LOCK_UNLOCKED(controller->pcie_lock);
	/*
	 * create proc entries
	 */
	pci_init_proc(controller);
	return 0;

error_unmap_app:
	iounmap(controller->pcie_app_base);
error_unmap_base:
	iounmap(controller->pcie_core_base);
	return ret;
}

static const struct of_device_id of_pcie_table[] = {
	{.compatible = "marvell,pegmatite-pcie"},
	{},
};
MODULE_DEVICE_TABLE(of, of_pcie_table);

static struct platform_driver pegmatite_pcie_driver = {
	.probe  = pegmatite_pcie_probe,
	.driver = {
		.name   = "pegmatite-pcie",
		.of_match_table = of_match_ptr(of_pcie_table),
	},
};

module_platform_driver(pegmatite_pcie_driver);
MODULE_DESCRIPTION("Driver for Pegmatite PCIe Controller");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:" DRIVER_NAME);
