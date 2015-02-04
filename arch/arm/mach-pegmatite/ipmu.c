 /*
 **************************************************************************************
 *
 * (c) Copyright 2015 Marvell International Ltd.
 *
 *               Marvell Confidential
 **************************************************************************************
 *
 * Marvell Commercial License Option
 *
 * If you received this File from Marvell as part of a proprietary software release,
 * the File is considered Marvell Proprietary and Confidential Information, and is
 * licensed to you under the terms of the applicable Commercial License.
 *
 **************************************************************************************
 *
 * Marvell GPL License Option
 *
 * If you received this File from Marvell as part of a Linux distribution, this File
 * is licensed to you in accordance with the terms and conditions of the General Public
 * License Version 2, June 1991 (the "GPL License").  You can redistribute it and/or
 * modify it under the terms of the GPL License; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE.  See the GPL License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this
 * program.  If not, see http://www.gnu.org/licenses/.
 *
 **************************************************************************************
 */
#define DEBUG 1

#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>

#define TIMEOUT 10

static void __iomem *ipmu_regs;

#define IMGPWRISLAND_PICR 0x08
#define IMGPWRISLAND_PISR 0x0C
#define IPMU_MISC_REG_IMGPWRISLAND_PICR_ISOB_MASK 0x1
#define IPMU_MISC_REG_IMGPWRISLAND_PICR_ISOB_SHIFT 0
#define IPMU_MISC_REG_IMGPWRISLAND_PISR_ISOB_MASK 0x1
#define IPMU_MISC_REG_IMGPWRISLAND_PISR_BULKSTATUS_MASK 0x30
#define IPMU_MISC_REG_IMGPWRISLAND_PICR_BULKPWRUP_SHIFT 4
#define IPMU_MISC_REG_IMGPWRISLAND_PICR_BULKPWRUP_MASK 0x30

#define IPSBUSCLK_IMAGINGCONFIG_CLKGENCONFIG 0x160
#define IPSBUSCLK_IMAGINGCONFIG_CLKGENSTATUS 0x164
#define IPMU_CLKRSTGEN_IPSBUSCLK_IMAGINGCONFIG_CLKGENSTATUS_RSTN_MASK 0x1
#define IPMU_CLKRSTGEN_IPSBUSCLK_IMAGINGCONFIG_CLKGENCONFIG_RSTN_SHIFT 0
#define IPMU_CLKRSTGEN_IPSBUSCLK_IMAGINGCONFIG_CLKGENCONFIG_RSTN_MASK 0x1

#define IPMU_CLKRSTGEN_LVDSAFEREFCLKCONFIG_CLKGENCONFIG_RSTN_SHIFT 0
#define IPMU_CLKRSTGEN_LVDSAFEREFCLKCONFIG_CLKGENCONFIG_RSTN_MASK 0x1
#define LVDSAFEREFCLKCONFIG_CLKGENCONFIG 0x130

#define IPMU_CLKRSTGEN_SCANCLKCONFIG_CLKGENCONFIG_RSTN_SHIFT 0
#define IPMU_CLKRSTGEN_SCANCLKCONFIG_CLKGENCONFIG_RSTN_MASK 0x1
#define SCANCLKCONFIG_CLKGENCONFIG 0x138

static unsigned int regRead(volatile unsigned int *regAddr)
{
//  pr_debug("%s: %p\n", __func__, regAddr);
    return(ioread32(regAddr));
};

static void regMaskWrite(volatile unsigned int * address, unsigned int mask, unsigned int pos, unsigned int value)
{
    unsigned int rdata;

    rdata = ioread32(address);
    rdata = ((rdata & ~mask) | ((value << pos) & mask));
    iowrite32(rdata, address);
};

int imagingIslandPowerUp(void)
{
	int i;
	struct clk *imgipsclk = __clk_lookup("ipsbusimagingclkgate");
	struct clk *scanclk = __clk_lookup("scanclkgate");
	struct clk *lvdsclk = __clk_lookup("lvdsafeclkgate");
	struct clk *nssimgclk = __clk_lookup("nssimagingclkgate");

	if (!imgipsclk || !scanclk || !lvdsclk || !nssimgclk) {
		pr_emerg("Unable to get all clocks to power on IMAGING island\n");
		return -1;
	}

	if (!ipmu_regs) {
		pr_emerg("impu_regs not initialized\n");
		return -1;
	}

	pr_debug("%s:  o Assert IMAGING resets\n", __func__);
        regMaskWrite(ipmu_regs + SCANCLKCONFIG_CLKGENCONFIG,
		IPMU_CLKRSTGEN_SCANCLKCONFIG_CLKGENCONFIG_RSTN_MASK,
		IPMU_CLKRSTGEN_SCANCLKCONFIG_CLKGENCONFIG_RSTN_SHIFT,
		0);
	regMaskWrite(ipmu_regs + LVDSAFEREFCLKCONFIG_CLKGENCONFIG,
		IPMU_CLKRSTGEN_LVDSAFEREFCLKCONFIG_CLKGENCONFIG_RSTN_MASK,
		IPMU_CLKRSTGEN_LVDSAFEREFCLKCONFIG_CLKGENCONFIG_RSTN_SHIFT,
		0);
	regMaskWrite(ipmu_regs + IPSBUSCLK_IMAGINGCONFIG_CLKGENCONFIG,
		IPMU_CLKRSTGEN_IPSBUSCLK_IMAGINGCONFIG_CLKGENCONFIG_RSTN_MASK,
		IPMU_CLKRSTGEN_IPSBUSCLK_IMAGINGCONFIG_CLKGENCONFIG_RSTN_SHIFT,
	0);

	/* Poll until the status bit changed */
	i = 0;
	while((regRead(ipmu_regs + IPSBUSCLK_IMAGINGCONFIG_CLKGENSTATUS) & IPMU_CLKRSTGEN_IPSBUSCLK_IMAGINGCONFIG_CLKGENSTATUS_RSTN_MASK) != 0x0) {
		i++;
		if(i == TIMEOUT) {
			pr_debug("%s: IMAGING Timeout reached\n", __func__);
			break;
		}
	}

	udelay(100);
	pr_debug("%s:  o Turn on IMAGING power switches\n", __func__);
	regMaskWrite(ipmu_regs + IMGPWRISLAND_PICR,
		IPMU_MISC_REG_IMGPWRISLAND_PICR_BULKPWRUP_MASK,
		IPMU_MISC_REG_IMGPWRISLAND_PICR_BULKPWRUP_SHIFT,
		0x1);
	udelay(20);
	regMaskWrite(ipmu_regs + IMGPWRISLAND_PICR,
		IPMU_MISC_REG_IMGPWRISLAND_PICR_BULKPWRUP_MASK,
		IPMU_MISC_REG_IMGPWRISLAND_PICR_BULKPWRUP_SHIFT,
		0x3);

	/* Poll until the status bit changed */
	i = 0;
	while((regRead(ipmu_regs + IMGPWRISLAND_PISR) & IPMU_MISC_REG_IMGPWRISLAND_PISR_BULKSTATUS_MASK)
		!= IPMU_MISC_REG_IMGPWRISLAND_PISR_BULKSTATUS_MASK) {
		i++;
		if(i == TIMEOUT) {
			pr_debug("%s: IMAGING Timeout reached\n", __func__);
			break;
		}
	}

	/* Mike's code does not has this delay */
	udelay(100);

	pr_debug("%s:  o Turn IMAGING clocks on/off to propagte resets\n", __func__);

	clk_prepare(imgipsclk);
	clk_prepare(scanclk);
	clk_prepare(lvdsclk);
	clk_prepare(nssimgclk);
	clk_enable(imgipsclk);
	clk_enable(scanclk);
	clk_enable(lvdsclk);
	clk_enable(nssimgclk);
	udelay(10);
	clk_disable(imgipsclk);
	clk_disable(scanclk);
	clk_disable(lvdsclk);
	clk_disable(nssimgclk);

	udelay(100);

	pr_debug("%s:  o Un-iosolate IMAGING outputs\n", __func__);
	regMaskWrite(ipmu_regs + IMGPWRISLAND_PICR,
		IPMU_MISC_REG_IMGPWRISLAND_PICR_ISOB_MASK,
		IPMU_MISC_REG_IMGPWRISLAND_PICR_ISOB_SHIFT,
		0x1);

	/* Poll until the status bit updated */
	i = 0;
	while((regRead(ipmu_regs + IMGPWRISLAND_PISR) & IPMU_MISC_REG_IMGPWRISLAND_PISR_ISOB_MASK)
		!= IPMU_MISC_REG_IMGPWRISLAND_PISR_ISOB_MASK) {
		i++;
		if(i == TIMEOUT) {
			pr_debug("%s: IMAGING Timeout reached\n", __func__);
			break;
		}
	}

        /** enable imaging block by default until a power api exists */
	clk_enable(imgipsclk);
	clk_enable(scanclk);
	clk_enable(lvdsclk);
	clk_enable(nssimgclk);

	return 0;
};

static struct of_device_id of_ipmu_table[] = {
	{.compatible = "marvell,pegmatite-ipmu"},
	{ /* end of list */ },
};

int __init pegmatite_ipmu_init(void)
{
	struct device_node *np;

	np = of_find_matching_node(NULL, of_ipmu_table);
	if (np) {
		pr_info("Initializing Pegmatite IPMU\n");
		ipmu_regs = of_iomap(np, 0);

		pr_info("Forcing IMAGING island power on\n");
		imagingIslandPowerUp();

		iounmap(ipmu_regs);
	}

	return 0;
}

early_initcall(pegmatite_ipmu_init);
