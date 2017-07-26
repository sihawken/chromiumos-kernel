/*
 * Rockchip driver for CIF ISP 1.0
 * (Based on Intel driver for sofiaxxx)
 *
 * Copyright (C) 2015 Intel Mobile Communications GmbH
 * Copyright (C) 2017 Fuzhou Rockchip Electronics Co., Ltd.
 *
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/clk.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/platform_data/rk_isp10_platform.h>

#include "cif_isp10.h"
#include "cif_isp10_regs.h"

struct cif_isp10_pltfrm_data {
	struct pinctrl *pinctrl;
	struct pinctrl_state *pins_default;
	struct pinctrl_state *pins_sleep;
	struct pinctrl_state *pins_inactive;
	void __iomem *base_addr;
	int irq;
	struct {
		int mis;
		int (*isr) (unsigned int mis, void *cntxt);
	} irq_handlers[4];
};

static irqreturn_t cif_isp10_pltfrm_irq_handler(int irq, void *cntxt)
{
	unsigned int i, mis_val;
	int ret;
	struct device *dev = cntxt;
	struct cif_isp10_pltfrm_data *pdata = dev_get_platdata(dev);
	struct rkisp1_device *rkisp1_dev = dev_get_drvdata(dev);

	if (irq != pdata->irq)
		return IRQ_NONE;

	for (i = 0; i < ARRAY_SIZE(pdata->irq_handlers); i++) {
		if (pdata->irq_handlers[i].mis < 0)
			break;

		if (IS_ERR_OR_NULL(pdata->irq_handlers[i].isr)) {
			v4l2_err(&rkisp1_dev->v4l2_dev,
				 "ISR for IRQ #%d not set\n", irq);
			break;
		}

		mis_val = ioread32(pdata->base_addr +
				   pdata->irq_handlers[i].mis);
		if (mis_val == 0)
			continue;

		ret = pdata->irq_handlers[i].isr(mis_val, (void *)rkisp1_dev);
		if (ret < 0) {
			v4l2_err(&rkisp1_dev->v4l2_dev,
				 "ISR for IRQ #%d failed with error %d\n",
				 irq, ret);
		}
		return IRQ_HANDLED;
	}

	return IRQ_NONE;
}

const char *cif_isp10_pltfrm_pm_state_string(enum rkisp1_pm_state pm_state)
{
	switch (pm_state) {
	case RKISP1_PM_STATE_OFF:
		return "RKISP1_PM_STATE_OFF";
	case RKISP1_PM_STATE_SUSPENDED:
		return "RKISP1_PM_STATE_SUSPENDED";
	case RKISP1_PM_STATE_SW_STNDBY:
		return "RKISP1_PM_STATE_SW_STNDBY";
	case RKISP1_PM_STATE_STREAMING:
		return "RKISP1_PM_STATE_STREAMING";
	default:
		return "PM_STATE_UNKNOWN";
	}
}

int cif_isp10_pltfrm_dev_init(struct rkisp1_device *rkisp1_dev,
			      struct device **_dev,
			      void __iomem ** reg_base_addr)
{
	struct cif_isp10_pltfrm_data *pdata;
	struct device *dev = *_dev;
	struct platform_device *pdev =
	    container_of(dev, struct platform_device, dev);
	struct resource *res;
	void __iomem *base_addr;
	int i, irq, ret;

	dev_set_drvdata(dev, rkisp1_dev);
	rkisp1_dev->dev = dev;

	pdata = devm_kzalloc(dev, sizeof(*pdata), GFP_KERNEL);
	if (!pdata) {
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "could not allocate memory for platform data\n");
		return -ENOMEM;
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res) {
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "platform_get_resource(IO) failed\n");
		return -ENODEV;
	}
	base_addr = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR_OR_NULL(base_addr)) {
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "devm_ioremap_resource failed\n");
		return IS_ERR(base_addr) ? PTR_ERR(base_addr) : -ENODEV;
	}
	*reg_base_addr = base_addr;
	pdata->base_addr = base_addr;

	irq = platform_get_irq(pdev, 0);
	if (irq < 0) {
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "platform_get_irq(IRQ) failed\n");
		return irq;
	}

	ret = devm_request_threaded_irq(dev,
					irq,
					cif_isp10_pltfrm_irq_handler,
					NULL, 0, dev_driver_string(dev), dev);
	if (ret < 0) {
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "devm_request_threaded_irq failed\n");
		return ret;
	}
	pdata->irq = irq;

	pdata->pinctrl = devm_pinctrl_get(dev);
	if (!IS_ERR_OR_NULL(pdata->pinctrl)) {
		pdata->pins_default = pinctrl_lookup_state(pdata->pinctrl,
							   PINCTRL_STATE_DEFAULT);
		if (IS_ERR(pdata->pins_default))
			v4l2_err(&rkisp1_dev->v4l2_dev,
				 "fail to get default pinstate\n");

		pdata->pins_sleep = pinctrl_lookup_state(pdata->pinctrl,
							 PINCTRL_STATE_SLEEP);
		if (IS_ERR(pdata->pins_sleep))
			v4l2_err(&rkisp1_dev->v4l2_dev,
				 "fail to get sleep pinstate\n");

		pdata->pins_inactive = pinctrl_lookup_state(pdata->pinctrl,
							    "inactive");
		if (IS_ERR(pdata->pins_inactive))
			v4l2_err(&rkisp1_dev->v4l2_dev,
				 "fail to get inactive pinstate\n");

		if (!IS_ERR_OR_NULL(pdata->pins_default))
			pinctrl_select_state(pdata->pinctrl,
					     pdata->pins_default);
	}

	for (i = 0; i < ARRAY_SIZE(pdata->irq_handlers); i++)
		pdata->irq_handlers[i].mis = -EINVAL;

	dev->platform_data = pdata;
	return 0;
}

int cif_isp10_pltfrm_soc_init(struct rkisp1_device *rkisp1_dev)
{
	struct device *dev = rkisp1_dev->dev;
	int i, ret = 0;

	rkisp1_dev->isp_clk = devm_clk_get(dev, "clk-isp");
	if (IS_ERR(rkisp1_dev->isp_clk)) {
		v4l2_err(&rkisp1_dev->v4l2_dev, "failed to get clk-isp\n");
		return PTR_ERR(rkisp1_dev->isp_clk);
	}
	/* Assuming clk-isp be the first clock in dt */
	for (i = 0; i < RKISP1_MAX_BUS_CLK; i++) {
		struct clk *clk;
		clk = of_clk_get(dev->of_node, i + 1);
		if (IS_ERR(clk)) {
			rkisp1_dev->bus_clk[i] = ERR_PTR(-EINVAL);
			break;
		} else {
			rkisp1_dev->bus_clk[i] = clk;
		}
	}

	return ret;
}

static int cif_isp10_disable_sys_clk(struct rkisp1_device *rkisp1_dev)
{
	struct clk *clk;
	int i;

	clk_disable_unprepare(rkisp1_dev->isp_clk);

	/* TODO(bug?): Revert disable sequence.
	 * That is disable hclk before aclk, or system would hung.
	 * See dtsi for the clk order.
	 */
	for (i = RKISP1_MAX_BUS_CLK - 1; i >= 0; i--) {
		clk = rkisp1_dev->bus_clk[i];

		if (IS_ERR(clk))
			break;
		clk_disable_unprepare(clk);
	}

	return 0;
}

static int cif_isp10_enable_sys_clk(struct rkisp1_device *rkisp1_dev)
{
	struct clk *clk;
	int i, ret;

	/* Enable all bus clk for ISP */
	for (i = 0; i < RKISP1_MAX_BUS_CLK; i++) {
		clk = rkisp1_dev->bus_clk[i];
		if (IS_ERR(clk))
			break;

		ret = clk_prepare_enable(clk);
		if (ret < 0)
			goto disable_clk;
	}

	/* Enable ISP clk */
	ret = clk_prepare_enable(rkisp1_dev->isp_clk);
	if (ret < 0)
		goto disable_clk;

	return 0;

disable_clk:
	v4l2_err(&rkisp1_dev->v4l2_dev, "failed to enable clk, %d\n", ret);
	cif_isp10_disable_sys_clk(rkisp1_dev);

	return ret;
}

int cif_isp10_pltfrm_pm_set_state(struct device *dev,
				  enum rkisp1_pm_state pm_state)
{
	int ret = 0;
	struct rkisp1_device *rkisp1_dev = dev_get_drvdata(dev);

	switch (pm_state) {
	case RKISP1_PM_STATE_OFF:
	case RKISP1_PM_STATE_SUSPENDED:
		cif_isp10_disable_sys_clk(rkisp1_dev);
		break;
	case RKISP1_PM_STATE_SW_STNDBY:
	case RKISP1_PM_STATE_STREAMING:
		ret = cif_isp10_enable_sys_clk(rkisp1_dev);
		break;
	default:
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "unknown or unsupported PM state %d\n", pm_state);
		return -EINVAL;
	}

	if (ret < 0) {
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "setting pm state to %s failed with error %d\n",
			 cif_isp10_pltfrm_pm_state_string(pm_state), ret);
		return ret;
	}

	v4l2_info(&rkisp1_dev->v4l2_dev,
		  "successfully changed pm state to %s\n",
		  cif_isp10_pltfrm_pm_state_string(pm_state));
	return 0;
}

int cif_isp10_pltfrm_pinctrl_set_state(struct device *dev,
				       enum rkisp1_pinctrl_state pinctrl_state)
{
	struct cif_isp10_pltfrm_data *pdata = dev_get_platdata(dev);
	struct rkisp1_device *rkisp1_dev = dev_get_drvdata(dev);
	int ret = 0;

	v4l2_info(&rkisp1_dev->v4l2_dev, "set pinctrl state to %d\n",
		  pinctrl_state);

	if (!pdata) {
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "unable to retrieve CIF platform data\n");
		return -EINVAL;
	}
	if (IS_ERR_OR_NULL(pdata->pinctrl))
		return 0;

	switch (pinctrl_state) {
	case RKISP1_PINCTRL_STATE_SLEEP:
		if (!IS_ERR_OR_NULL(pdata->pins_sleep))
			ret = pinctrl_select_state(pdata->pinctrl,
						   pdata->pins_sleep);
		break;
	case RKISP1_PINCTRL_STATE_ACTIVE:
	case RKISP1_PINCTRL_STATE_DEFAULT:
		if (!IS_ERR_OR_NULL(pdata->pins_default))
			ret = pinctrl_select_state(pdata->pinctrl,
						   pdata->pins_default);
		break;
	case RKISP1_PINCTRL_STATE_INACTIVE:
		if (!IS_ERR_OR_NULL(pdata->pins_inactive))
			ret = pinctrl_select_state(pdata->pinctrl,
						   pdata->pins_inactive);
		break;
	default:
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "unknown or unsupported pinctrl state %d\n",
			 pinctrl_state);
		return -EINVAL;
	}

	if (ret < 0) {
		v4l2_err(&rkisp1_dev->v4l2_dev, "failed with error %d\n", ret);
		return ret;
	}

	return 0;
}

int cif_isp10_pltfrm_irq_register_isr(struct device *dev,
				      unsigned int mis,
				      int (*isr) (unsigned int mis,
						  void *cntxt), void *cntxt)
{
	struct platform_device *pdev =
	    container_of(dev, struct platform_device, dev);
	struct cif_isp10_pltfrm_data *pdata = dev_get_platdata(&pdev->dev);
	struct rkisp1_device *rkisp1_dev = dev_get_drvdata(dev);
	int ret = 0, i, slot = -EINVAL;
	const char *irq_name;

	switch (mis) {
	case CIF_MIPI_MIS:
		irq_name = "RKISP1_MIPI_IRQ";
		break;
	case CIF_ISP_MIS:
		irq_name = "RKISP1_ISP_IRQ";
		break;
	case CIF_MI_MIS:
		irq_name = "RKISP1_MI_IRQ";
		break;
	default:
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "unknown or unsupported IRQ %d\n", mis);
		ret = -EINVAL;
		goto err;
	}
	v4l2_info(&rkisp1_dev->v4l2_dev, "registering ISR for IRQ %s\n",
		  irq_name);

	for (i = 0; i < ARRAY_SIZE(pdata->irq_handlers); i++) {
		if (slot < 0 && pdata->irq_handlers[i].mis < 0)
			slot = (int)i;
		if (pdata->irq_handlers[i].mis == mis) {
			v4l2_err(&rkisp1_dev->v4l2_dev,
				 "overwriting ISR for IRQ %s\n", irq_name);
			slot = (int)i;
			break;
		}
	}
	if (slot < 0) {
		if (!isr)
			return 0;
		v4l2_err(&rkisp1_dev->v4l2_dev,
			 "cannot register ISR for IRQ %s, too many ISRs already registered\n",
			 irq_name);
		ret = -EINVAL;
		goto err;
	}
	pdata->irq_handlers[slot].isr = isr;
	pdata->irq_handlers[slot].mis = isr ? mis : -EINVAL;

	return 0;
err:
	v4l2_err(&rkisp1_dev->v4l2_dev, "failed with error %d\n", ret);
	return ret;
}
