// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2013 - 2019 Intel Corporation
 */

#include <linux/delay.h>
#include <media/ipu-isys.h>
#include "ipu.h"
#include "ipu-buttress.h"
#include "ipu-isys.h"
#include "ipu-isys-csi2.h"
#include "ipu-platform-regs.h"
#include "ipu-platform-isys-csi2-reg.h"
#include "ipu6-isys-csi2.h"
#include "ipu6-isys-phy.h"

#define LOOP (2000)
//#define LOOP (10)
#define ENABLE_DEBUG

struct phy_reg {
	u32 reg;
	u32 val;
};

struct phy_reg common_init_regs[] = {
	{0x00000040, 0x00000000},
	{0x00000044, 0x00a80880},
	{0x00000044, 0x00b80880},
	{0x00000010, 0x0000078c},
	{0x00000344, 0x2f4401e2},
	{0x00000544, 0x924401e2},
	{0x00000744, 0x594401e2},
	{0x00000944, 0x624401e2},
	{0x00000b44, 0xfc4401e2},
	{0x00000d44, 0xc54401e2},
	{0x00000f44, 0x034401e2 },
	{0x00001144, 0x8f4401e2},
	{0x00001344, 0x754401e2},
	{0x00001544, 0xe94401e2},
	{0x00001744, 0xcb4401e2},
	{0x00001944, 0xfa4401e2},
};

struct phy_reg x4x4_config_regs[] = {
	{0x00000694, 0xc80060fa},
	{0x00000680, 0x3d4f78fa},
	{0x00000690, 0x10a0140b},
	{0x000006a8, 0xdf04010a},
	{0x00000700, 0x57050060},
	{0x00000710, 0x0030001c},
	{0x00000738, 0x5f004444},
	{0x0000073c, 0x78464204},
	{0x00000748, 0x7821f940},
	{0x0000074c, 0xb2000433},
	{0x00000494, 0xfe6030fa},
	{0x00000480, 0x29ef5ed8},
	{0x00000490, 0x10a0540b},
	{0x000004a8, 0x7a01010a},
	{0x00000500, 0xef053460},
	{0x00000510, 0xe030001c},
	{0x00000538, 0xdf808444},
	{0x0000053c, 0xc8422204},
	{0x00000540, 0x0180088c},
	{0x00000574, 0x00000004},
	{0x00000294, 0x23e030fa},
	{0x00000280, 0xcb45b950},
	{0x00000290, 0x10a0540b},
	{0x000002a8, 0x8c01010a},
	{0x00000300, 0xef053460},
	{0x00000310, 0x8030001c},
	{0x00000338, 0x41808444},
	{0x0000033c, 0x32422204},
	{0x00000340, 0x0180088c},
	{0x00000374, 0x00000004},
	{0x00000894, 0x5620b0fa},
	{0x00000880, 0x4d4f21dc},
	{0x00000890, 0x10a0540b},
	{0x000008a8, 0x5601010a},
	{0x00000900, 0xef053460},
	{0x00000910, 0x8030001c},
	{0x00000938, 0xdf808444},
	{0x0000093c, 0xc8422204},
	{0x00000940, 0x0180088c},
	{0x00000974, 0x00000004},
	{0x00000a94, 0xc91030fa},
	{0x00000a80, 0x5a166ecc},
	{0x00000a90, 0x10a0540b},
	{0x00000aa8, 0x5d01010a},
	{0x00000b00, 0xef053460},
	{0x00000b10, 0xa030001c},
	{0x00000b38, 0xdf808444},
	{0x00000b3c, 0xc8422204},
	{0x00000b40, 0x0180088c},
	{0x00000b74, 0x00000004},
	{0x00001294, 0x28f000fa},
	{0x00001280, 0x08130cfa},
	{0x00001290, 0x10c0140b},
	{0x000012a8, 0xd704010a},
	{0x00001300, 0x8d050060},
	{0x00001310, 0x0030001c},
	{0x00001338, 0xdf008444},
	{0x0000133c, 0x78422204},
	{0x00001348, 0x7821f940},
	{0x0000134c, 0x5a000433},
	{0x00001094, 0x2d20b0fa},
	{0x00001080, 0xade75dd8},
	{0x00001090, 0x10a0540b},
	{0x000010a8, 0xb101010a},
	{0x00001100, 0x33053460},
	{0x00001110, 0x0030001c},
	{0x00001138, 0xdf808444},
	{0x0000113c, 0xc8422204},
	{0x00001140, 0x8180088c},
	{0x00001174, 0x00000004},
	{0x00000e94, 0xd308d0fa},
	{0x00000e80, 0x0fbf16d0},
	{0x00000e90, 0x10a0540b},
	{0x00000ea8, 0x2c01010a},
	{0x00000f00, 0xf5053460},
	{0x00000f10, 0xc030001c},
	{0x00000f38, 0xdf808444},
	{0x00000f3c, 0xc8422204},
	{0x00000f40, 0x8180088c},
	{0x00000f74, 0x00000004},
	{0x00001494, 0x136850fa},
	{0x00001480, 0xf9d34bdc},
	{0x00001490, 0x10a0540b},
	{0x000014a8, 0x5a01010a},
	{0x00001500, 0x1b053460},
	{0x00001510, 0x0030001c},
	{0x00001538, 0xdf808444},
	{0x0000153c, 0xc8422204},
	{0x00001540, 0x8180088c},
	{0x00001574, 0x00000004},
	{0x00001694, 0x3050d0fa},
	{0x00001680, 0x0ef6d04c},
	{0x00001690, 0x10a0540b},
	{0x000016a8, 0xe301010a},
	{0x00001700, 0x69053460},
	{0x00001710, 0xa030001c},
	{0x00001738, 0xdf808444},
	{0x0000173c, 0xc8422204},
	{0x00001740, 0x0180088c},
	{0x00001774, 0x00000004},
};

static void phy_reg_write(void __iomem *base,
			  void __iomem *reg, u32 val)
{
	pr_info("%s write reg 0x%lx=0x%08x\n", __func__, reg - base, val);
	writel(val, reg);
	usleep_range(10, 20);
	val = readl(reg);
	pr_info("%s verify reg 0x%lx=0x%08x\n", __func__, reg - base, val);
}

static u32 phy_reg_read(void __iomem *base, void __iomem *reg)
{
	u32 val;

	val = readl(reg);
	pr_info("%s read reg 0x%lx=0x%08x\n", __func__, reg - base, val);
	return val;
}

int ipu6_isys_phy_powerup_ack(struct ipu_isys *isys, unsigned int phy_id)
{
	unsigned int i;
	u32 val;
	void __iomem *isys_base = isys->pdata->base;

	val = phy_reg_read(isys_base,
			   isys_base + CSI_REG_HUB_GPREG_PHY_CONTROL(phy_id));
	val |= CSI_REG_HUB_GPREG_PHY_CONTROL_PWR_EN;
	phy_reg_write(isys_base,
		      isys_base + CSI_REG_HUB_GPREG_PHY_CONTROL(phy_id), val);

	for (i = 0; i < LOOP; i++) {
		if (phy_reg_read(isys_base,
				 isys_base +
				 CSI_REG_HUB_GPREG_PHY_STATUS(phy_id)) &
		    CSI_REG_HUB_GPREG_PHY_STATUS_POWER_ACK)
			return 0;
		usleep_range(100, 200);
	}

	dev_warn(&isys->adev->dev, "PHY%d powerup ack timeout", phy_id);
	/* WA for test purpose */
	return 0;
	return -ETIMEDOUT;
}

int ipu6_isys_phy_powerdown_ack(struct ipu_isys *isys, unsigned int phy_id)
{
	unsigned int i;
	u32 val;
	void __iomem *isys_base = isys->pdata->base;

	val = phy_reg_read(isys_base,
			   isys_base + CSI_REG_HUB_GPREG_PHY_CONTROL(phy_id));
	/* val &= ~CSI_REG_HUB_GPREG_PHY_CONTROL_PWR_EN; */
	val = 0;
	phy_reg_write(isys_base,
		      isys_base + CSI_REG_HUB_GPREG_PHY_CONTROL(phy_id), val);
	for (i = 0; i < LOOP; i++) {
		usleep_range(10, 20);
		val = phy_reg_read(isys_base,
				   isys_base +
				   CSI_REG_HUB_GPREG_PHY_STATUS(phy_id));
		if (!(val & CSI_REG_HUB_GPREG_PHY_STATUS_POWER_ACK))
			return 0;
	}

	dev_warn(&isys->adev->dev, "PHY %d poweroff ack timeout!!!\n", phy_id);
	/* WA for test purpose */
	return 0;
	return -ETIMEDOUT;
}

int ipu6_isys_phy_reset(struct ipu_isys *isys, unsigned int phy_id,
			bool assert)
{
	void __iomem *isys_base = isys->pdata->base;
	u32 val;

	val = phy_reg_read(isys_base,
			   isys_base + CSI_REG_HUB_GPREG_PHY_CONTROL(phy_id));
	if (assert)
		val |= CSI_REG_HUB_GPREG_PHY_CONTROL_RESET;
		/* val = CSI_REG_HUB_GPREG_PHY_CONTROL_RESET; */
	else
		val &= ~(CSI_REG_HUB_GPREG_PHY_CONTROL_RESET);
		/* val = 0; */

	phy_reg_write(isys_base,
		      isys_base + CSI_REG_HUB_GPREG_PHY_CONTROL(phy_id), val);

	return 0;
}

int ipu6_isys_phy_ready(struct ipu_isys *isys, unsigned int phy_id)
{
	unsigned int i;
	u32 val;
	void __iomem *isys_base = isys->pdata->base;

	for (i = 0; i < LOOP; i++) {
		val = phy_reg_read(isys_base,
				   isys_base +
				   CSI_REG_HUB_GPREG_PHY_STATUS(phy_id));
		dev_info(&isys->adev->dev, "PHY%d ready status 0x%x\n",
			 phy_id, val);
		if (val & CSI_REG_HUB_GPREG_PHY_STATUS_PHY_READY)
			return 0;
		usleep_range(10, 20);
	}

	dev_warn(&isys->adev->dev, "PHY%d ready timeout\n", phy_id);

	return 0;
	return -ETIMEDOUT;
}

int ipu6_isys_phy_ppi_tinit_done(struct ipu_isys *isys,
				 struct ipu_isys_csi2_config *cfg)
{
	unsigned int i, j;
	unsigned int port, phy_id;
	u32 val;
	void __iomem *phy_base;
	struct ipu_bus_device *adev = to_ipu_bus_device(&isys->adev->dev);
	struct ipu_device *isp = adev->isp;
	void __iomem *isp_base = isp->base;

	port = cfg->port;
	phy_id = port / 4;
	phy_base = isp_base + IPU6_ISYS_PHY_BASE(phy_id);
	for (i = 0; i < 11; i++) {
		/* ignore 5 as it is not needed */
		if (i == 5)
			continue;
		for (j = 0; j < LOOP; j++) {
			val = readl(phy_base + IPU6_ISYS_PHY_DBBS_UDLN(i) +
				    PHY_DBBUDLN_PPI_STATUS);
			if (val & PHY_DBBUDLN_TINIT_DONE) {
				j = 0xffff;
				continue;
			}
			usleep_range(10, 20);
		}
		if (j == LOOP)
			dev_warn(&isys->adev->dev,
				 "phy %d ppi %d tinit NOT done!",
				 phy_id, i);
	}

	/* WA for test purpose */
	return 0;
	return -ETIMEDOUT;
}

int ipu6_isys_phy_common_init(struct ipu_isys *isys,
			      struct ipu_isys_csi2_config *cfg)
{
	unsigned int port, phy_id;
	void __iomem *phy_base;
	struct ipu_bus_device *adev = to_ipu_bus_device(&isys->adev->dev);
	struct ipu_device *isp = adev->isp;
	void __iomem *isp_base = isp->base;
	unsigned int i;

	port = cfg->port;
	phy_id = port / 4;
	phy_base = isp_base + IPU6_ISYS_PHY_BASE(phy_id);

	for (i = 0 ; i < ARRAY_SIZE(common_init_regs); i++) {
		phy_reg_write(isp_base, phy_base + common_init_regs[i].reg,
			      common_init_regs[i].val);
	}

	return 0;
}

int ipu6_isys_phy_x4x4_config(struct ipu_isys *isys,
			      struct ipu_isys_csi2_config *cfg)
{
	unsigned int port, phy_id, nlanes;
	unsigned int i;
	void __iomem *phy_base;
	struct ipu_bus_device *adev = to_ipu_bus_device(&isys->adev->dev);
	struct ipu_device *isp = adev->isp;
	void __iomem *isp_base = isp->base;

	port = cfg->port;
	phy_id = port / 4;
	nlanes = cfg->nlanes;
	phy_base = isp_base + IPU6_ISYS_PHY_BASE(phy_id);

	for (i = 0 ; i < ARRAY_SIZE(x4x4_config_regs); i++) {
		phy_reg_write(isp_base,
			      phy_base + x4x4_config_regs[i].reg,
			      x4x4_config_regs[i].val);
	}

	return 0;
}

int ipu6_isys_phy_dump_status(struct ipu_isys *isys,
			      struct ipu_isys_csi2_config *cfg)
{
	unsigned int port, phy_id, nlanes;
	struct ipu_bus_device *adev = to_ipu_bus_device(&isys->adev->dev);
	struct ipu_device *isp = adev->isp;
	void __iomem *isp_base = isp->base;
	void __iomem *cbbs1_base;

	port = cfg->port;
	phy_id = port / 4;
	nlanes = cfg->nlanes;
	cbbs1_base = isp_base + IPU6_ISYS_PHY_BASE(phy_id) + PHY_CBBS1_BASE;

	phy_reg_read(isp_base, cbbs1_base + PHY_CBBS1_RCOMP_STATUS_REG_1);
	phy_reg_read(isp_base, cbbs1_base + PHY_CBBS1_CBB_STATUS_REG);

	return 0;
}

