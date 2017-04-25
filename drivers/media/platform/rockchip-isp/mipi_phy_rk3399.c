/*
 * Rockchip MIPI PHY driver
 *
 * Copyright (C) 2016 Fuzhou Rockchip Electronics Co., Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/bitops.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

enum reg_name {
	LANES_ENALBE = 0,
	FORCE_RX_MODE,
	FORCE_TX_STOP_MODE,
	TURN_AROUND_DISABLE,
	TURN_AROUND_REQUEST,
	TEST_DIN,
	TEST_ENABLE,
	TEST_CLOCK,
	TEST_CLEAR,
	TEST_DOUT,
};

struct phy_reg {
	u32 name;	/* enum reg_name */
	u32 reg;	/* reg offset addr */
	u32 bitmask;
	u32 shift;
};

struct phy_reg rk3399_rx0_regs[] = {
	{
		.name		= LANES_ENALBE,
		.reg		= 0x6254, 	/* SOC_CON21 */
		.bitmask	= GENMASK(3, 0),
		.shift		= 0,
	}, {
		.name		= FORCE_RX_MODE,
		.reg		= 0x6254, 	/* SOC_CON21 */
		.bitmask	= GENMASK(7, 4),
		.shift		= 4,
	}, {
		.name		= FORCE_TX_STOP_MODE,
		.reg		= 0x6254, 	/* SOC_CON21 */
		.bitmask	= GENMASK(11, 8),
		.shift		= 8,
	}, {
		.name		= TURN_AROUND_DISABLE,
		.reg		= 0x6254, 	/* SOC_CON21 */
		.bitmask	= GENMASK(15, 12),
		.shift		= 12,
	}, {
		.name		= TURN_AROUND_REQUEST,
		.reg		= 0x6224, 	/* SOC_CON9 */
		.bitmask	= GENMASK(3, 0),
		.shift		= 0,
	}, {
		.name		= TEST_DIN,
		.reg		= 0x6264, 	/* SOC_CON25 */
		.bitmask	= GENMASK(7, 0),
		.shift		= 0,
	}, {
		.name		= TEST_ENABLE,
		.reg		= 0x6264, 	/* SOC_CON25 */
		.bitmask	= GENMASK(8, 8),
		.shift		= 8,
	}, {
		.name		= TEST_CLOCK,
		.reg		= 0x6264, 	/* SOC_CON25 */
		.bitmask	= GENMASK(9, 9),
		.shift		= 9,
	}, {
		.name		= TEST_CLEAR,
		.reg		= 0x6264, 	/* SOC_CON25 */
		.bitmask	= GENMASK(10, 10),
		.shift		= 10,
	}, {
		.name		= TEST_DOUT,
		.reg		= 0xe2a4, 	/* SOC_STATUS1 */
		.bitmask	= GENMASK(7, 0),
		.shift		= 0,
	},
};

struct mipi_phy_hsfreqrange {
	u32 range_l;
	u32 range_h;
	u8 cfg_bit;
};

static struct mipi_phy_hsfreqrange mipi_phy_hsfreq_range[] = {
	{80 , 90 , 0x00}, {90 , 100, 0x10}, {100, 110, 0x20},
	{110, 130, 0x01}, {130, 140, 0x11}, {140, 150, 0x21},
	{150, 170, 0x02}, {170, 180, 0x12}, {180, 200, 0x22},
	{200, 220, 0x03}, {220, 240, 0x13}, {240, 250, 0x23},
	{250, 270, 0x04}, {270, 300, 0x14}, {300, 330, 0x05},
	{330, 360, 0x15}, {360, 400, 0x25}, {400, 450, 0x06},
	{450, 500, 0x16}, {500, 550, 0x07}, {550, 600, 0x17},
	{600, 650, 0x08}, {650, 700, 0x18}, {700, 750, 0x09},
	{750, 800, 0x19}, {800, 850, 0x29}, {850, 900, 0x39},
	{900, 950, 0x0a}, {950, 1000, 0x1a}, {1000, 1050, 0x2a},
	{1100, 1150, 0x3a}, {1150, 1200, 0x0b}, {1200, 1250, 0x1b},
	{1250, 1300, 0x2b}, {1300, 1350, 0x0c}, {1350, 1400, 0x1c},
	{1400, 1450, 0x2c}, {1450, 1500, 0x3c},
};

struct mipiphy_priv {
	struct regmap	*regmap_grf;
	struct phy_reg	*regs;
	struct clk	*clk_phy_ref;
	struct clk	*clk_phy_cfg;
	u32		lanes;
	u32		bit_rate;
};

static inline void write_reg(struct regmap *base, struct phy_reg *preg, u8 val)
{
	regmap_write(base, preg->reg, val << preg->shift | preg->bitmask << 16);
}

static int mipi_phy_wr_reg(struct mipiphy_priv *priv,
			     u8 test_code, u8 test_data)
{
	struct phy_reg *regs = priv->regs;
	struct regmap *grf = priv->regmap_grf;

	write_reg(grf, &regs[TEST_CLOCK], 1);
	write_reg(grf, &regs[TEST_DIN], test_code);
	write_reg(grf, &regs[TEST_ENABLE], 1);
	write_reg(grf, &regs[TEST_CLOCK], 0);
	/*
	 * With the falling edge on TESTCLK, the TESTDIN[7:0] signal content
	 * is latched internally as the current test code. Test data is
	 * programmed internally by rising edge on TESTCLK.
	 */
	write_reg(grf, &regs[TEST_ENABLE], 0);

	write_reg(grf, &regs[TEST_DIN], test_data);
	write_reg(grf, &regs[TEST_CLOCK], 1);

	return 0;
}

static int mipiphy_init(struct mipiphy_priv *priv)
{
	struct regmap *grf = priv->regmap_grf;
	struct phy_reg *regs = priv->regs;
	struct mipi_phy_hsfreqrange *hsfreqrange_p;
	int hsfreqrange, i;
	int lanes = priv->lanes;
	int bit_rate = priv->bit_rate;

	hsfreqrange = 0;
	hsfreqrange_p = mipi_phy_hsfreq_range;
	for (i = 0; i < ARRAY_SIZE(mipi_phy_hsfreq_range); i++) {
		if (bit_rate > hsfreqrange_p->range_l &&
		    bit_rate <= hsfreqrange_p->range_h) {
			hsfreqrange = hsfreqrange_p->cfg_bit;
			break;
		}
		hsfreqrange_p++;
	}
	hsfreqrange <<= 1;

	write_reg(grf, &regs[FORCE_RX_MODE], 0);
	write_reg(grf, &regs[FORCE_TX_STOP_MODE], 0);
	write_reg(grf, &regs[FORCE_RX_MODE], 0);
	/* Disable lan turn around, which is ignored in receive mode */
	write_reg(grf, &regs[TURN_AROUND_REQUEST], 0);
	write_reg(grf, &regs[TURN_AROUND_DISABLE], 0xf);

	write_reg(grf, &regs[LANES_ENALBE], GENMASK(lanes - 1, 0));

	/* phy start */
	write_reg(grf, &regs[TEST_CLOCK], 1);
	write_reg(grf, &regs[TEST_CLEAR], 1);
	usleep_range(100, 150);
	write_reg(grf, &regs[TEST_CLEAR], 0);
	usleep_range(100, 150);

	/* set clock lane */
	/* HS hsfreqrange & lane 0  settle bypass */
	mipi_phy_wr_reg(priv, 0x34, 0);
	mipi_phy_wr_reg(priv, 0x44, hsfreqrange); // HS RX lane0
	mipi_phy_wr_reg(priv, 0x54, 0); // HS RX lane1
	mipi_phy_wr_reg(priv, 0x84, 0); // HS RX lane2
	mipi_phy_wr_reg(priv, 0x94, 0); // HS RX lane3
	mipi_phy_wr_reg(priv, 0x75, 0x04); //TODO: 0x04 seems wrong

	/* Normal operation */
	mipi_phy_wr_reg(priv, 0x0, -1);
	write_reg(grf, &regs[TEST_CLOCK], 1);
	write_reg(grf, &regs[TEST_ENABLE], 0);

	return 0;
}

static int mipiphy_power_on(struct phy *phy)
{
	struct mipiphy_priv *priv = phy_get_drvdata(phy);
	int ret;

	priv->lanes = 2; // TODO: how to associate with sensor?
	priv->bit_rate = 500; // TODO: as above

	ret = clk_prepare_enable(priv->clk_phy_cfg);
	if (ret) {
		dev_err(&phy->dev, "Fail to enable phy_cfg clock\n");
		return ret;
	}
	ret = clk_prepare_enable(priv->clk_phy_ref);
	if (ret) {
		dev_err(&phy->dev, "Fail to enable phy_ref clock\n");
		clk_disable_unprepare(priv->clk_phy_cfg);
		return ret;
	}

	return mipiphy_init(priv);
}

static int mipiphy_power_off(struct phy *phy)
{
	struct mipiphy_priv *priv = phy_get_drvdata(phy);

	clk_disable_unprepare(priv->clk_phy_ref);
	clk_disable_unprepare(priv->clk_phy_cfg);

	// TODO power down sequence

	return 0;
}

static const struct phy_ops ops = {
	.power_on	= mipiphy_power_on,
	.power_off	= mipiphy_power_off,
	.owner		= THIS_MODULE,
};

static const struct of_device_id rockchip_mipiphy_match_id[] = {
	{
		.compatible = "rockchip,rk3399-isp-mipi-phy",
		.data = &rk3399_rx0_regs,
	},
	{ }
};
MODULE_DEVICE_TABLE(of, rockchip_mipiphy_match_id);

static int rockchip_mipiphy_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mipiphy_priv *priv;
	struct regmap *grf;
	const struct of_device_id *of_id;
	struct phy *phy;
	struct phy_provider *phy_provider;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv) {
		return -ENOMEM;
	}

	grf = syscon_node_to_regmap(dev->parent->of_node);
	if (IS_ERR(grf)) {
		dev_err(dev, "Can't find GRF syscon\n");
		return -ENODEV;
	}
	priv->regmap_grf = grf;

	priv->clk_phy_ref = devm_clk_get(dev, "phy-ref");
	if (IS_ERR(priv->clk_phy_ref)) {
		dev_err(dev, "Unable to get phy-ref(%ld) clock\n",
			PTR_ERR(priv->clk_phy_ref));
		return -EINVAL;
	}
	priv->clk_phy_cfg = devm_clk_get(dev, "phy-cfg");
	if (IS_ERR(priv->clk_phy_cfg)) {
		dev_err(dev, "Unable to phy-cfg(%ld) clock\n",
			PTR_ERR(priv->clk_phy_cfg));
		return -EINVAL;
	}

	of_id = of_match_device(rockchip_mipiphy_match_id, dev);
	if (!of_id)
		return -EINVAL;
	priv->regs = (struct phy_reg *)of_id->data;

	phy = devm_phy_create(dev, dev->of_node, &ops);
	if (IS_ERR(phy)) {
		dev_err(dev, "Failed to create phy\n");
		return PTR_ERR(phy);
	}

	phy_set_drvdata(phy, priv);
	phy_provider = devm_of_phy_provider_register(dev, of_phy_simple_xlate);
	if (IS_ERR(phy_provider))
		return PTR_ERR(phy_provider);

	dev_info(dev, "RK3399 mipiphy rx0 registered\n");

	return 0;
}

static struct platform_driver rockchip_isp_mipiphy_driver = {
	.probe		= rockchip_mipiphy_probe,
	//TODO remove
	.driver		= {
		.name	= "rockchip-isp-mipi-phy",
		.of_match_table = rockchip_mipiphy_match_id,
	},
};

module_platform_driver(rockchip_isp_mipiphy_driver);

MODULE_AUTHOR("Rockchip Camera/ISP team");
MODULE_DESCRIPTION("Rockchip ISP MIPI PHY driver");
MODULE_LICENSE("GPL v2");
