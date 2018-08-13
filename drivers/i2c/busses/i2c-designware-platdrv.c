/*
 * Synopsys DesignWare I2C adapter driver (master only).
 *
 * Based on the TI DAVINCI I2C adapter driver.
 *
 * Copyright (C) 2006 Texas Instruments.
 * Copyright (C) 2007 MontaVista Software Inc.
 * Copyright (C) 2009 Provigent Ltd.
 *
 * ----------------------------------------------------------------------------
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * ----------------------------------------------------------------------------
 *
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/delay.h>
#include <linux/dmi.h>
#include <linux/i2c.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/errno.h>
#include <linux/sched.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm.h>
#include <linux/pm_runtime.h>
#include <linux/property.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/acpi.h>
#include <linux/platform_data/i2c-designware.h>
#include "i2c-designware-core.h"

/* MOVE TO i2c-designware-core.h */
#if 1
u32 dw_readl(struct dw_i2c_dev *dev, int offset);
void dw_writel(struct dw_i2c_dev *dev, u32 b, int offset);

#define DW_IC_SS_SCL_HCNT       0x14
#define DW_IC_SS_SCL_LCNT       0x18
#define DW_IC_FS_SCL_HCNT       0x1c
#define DW_IC_FS_SCL_LCNT       0x20
#define DW_IC_FP_SCL_HCNT       DW_IC_FS_SCL_HCNT+1
#define DW_IC_FP_SCL_LCNT       DW_IC_FS_SCL_LCNT+1
#define DW_IC_HS_SCL_HCNT       DW_IC_FS_SCL_HCNT+2
#define DW_IC_HS_SCL_LCNT       DW_IC_FS_SCL_LCNT+2

#define DW_IC_SDA_HOLD          0x7c

#endif

#define DW_I2C_ATTR(_name) \
static ssize_t dw_i2c_show_##_name(struct device *dev, \
				struct device_attribute *attr, char *buf) { \
	struct platform_device *pdev = to_platform_device(dev); \
	struct dw_i2c_dev *idev = platform_get_drvdata(pdev); \
	u32 val = dw_readl(idev, DW_IC_##_name); \
	/* compiler will hardcode the right one */ \
	switch(DW_IC_##_name) { \
	case DW_IC_SS_SCL_HCNT: val = dw_readl(idev, DW_IC_SS_SCL_LCNT); break; \
	case DW_IC_SS_SCL_LCNT: val = dw_readl(idev, DW_IC_SS_SCL_LCNT); break; \
\
	case DW_IC_FS_SCL_HCNT: val = dw_readl(idev, DW_IC_FS_SCL_HCNT); break; \
	case DW_IC_FS_SCL_LCNT: val = dw_readl(idev, DW_IC_FS_SCL_LCNT); break; \
\
	case DW_IC_FP_SCL_HCNT: val = dw_readl(idev, DW_IC_FS_SCL_HCNT); break; \
	case DW_IC_FP_SCL_LCNT: val = dw_readl(idev, DW_IC_FS_SCL_LCNT); break; \
\
	case DW_IC_HS_SCL_HCNT: val = dw_readl(idev, DW_IC_FS_SCL_HCNT); break; \
	case DW_IC_HS_SCL_LCNT: val = dw_readl(idev, DW_IC_FS_SCL_LCNT); break; \
\
	case DW_IC_SDA_HOLD: dw_readl(idev, DW_IC_SDA_HOLD); break; \
	} \
	i2c_dw_disable(idev); \
	return sprintf(buf, "0x%02x\n", val); \
} \
static ssize_t dw_i2c_store_##_name(struct device *dev, \
				struct device_attribute *attr, \
				const char *buf, size_t count) { \
	struct platform_device *pdev = to_platform_device(dev); \
	struct dw_i2c_dev *idev = platform_get_drvdata(pdev); \
	u32 val; \
	int res = kstrtou32(buf, 10, &val); \
        if (res < 1) { \
		dev_err(dev, "Error (%d) parsing \"%s\" for " #_name "\n", res, buf); \
                return -EINVAL; \
        } \
	/* compiler will hardcode the right one */ \
	switch(DW_IC_##_name) { \
	case DW_IC_SS_SCL_HCNT: idev->ss_hcnt = val; break; \
	case DW_IC_SS_SCL_LCNT: idev->ss_hcnt = val; break; \
\
	case DW_IC_FS_SCL_HCNT: idev->fs_hcnt = val; break; \
	case DW_IC_FS_SCL_LCNT: idev->fs_hcnt = val; break; \
\
	case DW_IC_FP_SCL_HCNT: idev->fp_hcnt = val; break; \
	case DW_IC_FP_SCL_LCNT: idev->fp_hcnt = val; break; \
\
	case DW_IC_HS_SCL_HCNT: idev->hs_hcnt = val; break; \
	case DW_IC_HS_SCL_LCNT: idev->hs_hcnt = val; break; \
\
	case DW_IC_SDA_HOLD: idev->sda_hold_time = val; break; \
	} \
	i2c_dw_disable(idev); \
	/* dw_writel(idev, val, DW_IC_##_name); */ \
	i2c_dw_init(idev); \
	return 0; \
} \
static DEVICE_ATTR(_name, 0644, dw_i2c_show_##_name, dw_i2c_store_##_name);

DW_I2C_ATTR(SS_SCL_HCNT);
DW_I2C_ATTR(SS_SCL_LCNT);
DW_I2C_ATTR(FS_SCL_HCNT);
DW_I2C_ATTR(FS_SCL_LCNT);
DW_I2C_ATTR(FP_SCL_HCNT);
DW_I2C_ATTR(FP_SCL_LCNT);
DW_I2C_ATTR(HS_SCL_HCNT);
DW_I2C_ATTR(HS_SCL_LCNT);
DW_I2C_ATTR(SDA_HOLD);

static ssize_t show_accessor_flags(struct device *dev,
				struct device_attribute *attr, char *buf) {
	struct platform_device *pdev = to_platform_device(dev);
	struct dw_i2c_dev *idev = platform_get_drvdata(pdev);
	return sprintf(buf, "0x%02x\n", idev->accessor_flags);
}
static DEVICE_ATTR(mmio_accessor_flags, 0444, show_accessor_flags, NULL);

static u32 i2c_dw_get_clk_rate_khz(struct dw_i2c_dev *dev)
{
	return clk_get_rate(dev->clk)/1000;
}

#ifdef CONFIG_ACPI
/*
 * The HCNT/LCNT information coming from ACPI should be the most accurate
 * for given platform. However, some systems get it wrong. On such systems
 * we get better results by calculating those based on the input clock.
 */
static const struct dmi_system_id dw_i2c_no_acpi_params[] = {
	{
		.ident = "Dell Inspiron 7348",
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "Dell Inc."),
			DMI_MATCH(DMI_PRODUCT_NAME, "Inspiron 7348"),
		},
	},
	{ }
};

static void dw_i2c_acpi_params(struct platform_device *pdev, char method[],
			       u16 *hcnt, u16 *lcnt, u32 *sda_hold)
{
	struct acpi_buffer buf = { ACPI_ALLOCATE_BUFFER };
	acpi_handle handle = ACPI_HANDLE(&pdev->dev);
	union acpi_object *obj;

	if (dmi_check_system(dw_i2c_no_acpi_params))
		return;

	if (ACPI_FAILURE(acpi_evaluate_object(handle, method, NULL, &buf)))
		return;

	obj = (union acpi_object *)buf.pointer;
	if (obj->type == ACPI_TYPE_PACKAGE && obj->package.count == 3) {
		const union acpi_object *objs = obj->package.elements;

		*hcnt = (u16)objs[0].integer.value;
		*lcnt = (u16)objs[1].integer.value;
		*sda_hold = (u32)objs[2].integer.value;
	}

	kfree(buf.pointer);
}

static int dw_i2c_acpi_configure(struct platform_device *pdev)
{
	struct dw_i2c_dev *dev = platform_get_drvdata(pdev);
	u32 ss_ht = 0, fp_ht = 0, hs_ht = 0, fs_ht = 0;
	const struct acpi_device_id *id;

	dev->adapter.nr = -1;
	dev->tx_fifo_depth = 32;
	dev->rx_fifo_depth = 32;

	/*
	 * Try to get SDA hold time and *CNT values from an ACPI method for
	 * selected speed modes.
	 */
	dw_i2c_acpi_params(pdev, "SSCN", &dev->ss_hcnt, &dev->ss_lcnt, &ss_ht);
	dw_i2c_acpi_params(pdev, "FPCN", &dev->fp_hcnt, &dev->fp_lcnt, &fp_ht);
	dw_i2c_acpi_params(pdev, "HSCN", &dev->hs_hcnt, &dev->hs_lcnt, &hs_ht);
	dw_i2c_acpi_params(pdev, "FMCN", &dev->fs_hcnt, &dev->fs_lcnt, &fs_ht);

	switch (dev->clk_freq) {
	case 100000:
		dev->sda_hold_time = ss_ht;
		break;
	case 1000000:
		dev->sda_hold_time = fp_ht;
		break;
	case 3400000:
		dev->sda_hold_time = hs_ht;
		break;
	case 400000:
	default:
		dev->sda_hold_time = fs_ht;
		break;
	}

printk(KERN_WARNING "dw_i2c_acpi_cfg: SSCN %x %x %x\n", dev->ss_hcnt, dev->ss_lcnt, ss_ht);
printk(KERN_WARNING "dw_i2c_acpi_cfg: FMCN %x %x %x\n", dev->fs_hcnt, dev->fs_lcnt, fs_ht);
printk(KERN_WARNING "dw_i2c_acpi_cfg: FPCN %x %x %x\n", dev->fp_hcnt, dev->fp_lcnt, fp_ht);
printk(KERN_WARNING "dw_i2c_acpi_cfg: HSCN %x %x %x\n", dev->hs_hcnt, dev->hs_lcnt, hs_ht);

	id = acpi_match_device(pdev->dev.driver->acpi_match_table, &pdev->dev);
	if (id && id->driver_data)
		dev->accessor_flags |= (u32)id->driver_data;

	return 0;
}

static const struct acpi_device_id dw_i2c_acpi_match[] = {
	{ "INT33C2", 0 },
	{ "INT33C3", 0 },
	{ "INT3432", 0 },
	{ "INT3433", 0 },
	{ "80860F41", 0 },
	{ "808622C1", 0 },
	{ "AMD0010", ACCESS_INTR_MASK },
	{ }
};
MODULE_DEVICE_TABLE(acpi, dw_i2c_acpi_match);
#else
static inline int dw_i2c_acpi_configure(struct platform_device *pdev)
{
	return -ENODEV;
}
#endif

static int dw_i2c_plat_probe(struct platform_device *pdev)
{
	struct dw_i2c_platform_data *pdata = dev_get_platdata(&pdev->dev);
	struct dw_i2c_dev *dev;
	struct i2c_adapter *adap;
	struct resource *mem;
	int irq, r;
	u32 acpi_speed, ht = 0;

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;

	dev = devm_kzalloc(&pdev->dev, sizeof(struct dw_i2c_dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;

	mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	dev->base = devm_ioremap_resource(&pdev->dev, mem);
	if (IS_ERR(dev->base))
		return PTR_ERR(dev->base);

	dev->dev = &pdev->dev;
	dev->irq = irq;
	platform_set_drvdata(pdev, dev);

	/* fast mode by default because of legacy reasons */
	dev->clk_freq = 400000;

	if (pdata) {
		dev->clk_freq = pdata->i2c_scl_freq;
printk(KERN_WARNING "i2c %s clk_freq %d (from pdata)", pdev->name, dev->clk_freq);

	} else {
		device_property_read_u32(&pdev->dev, "i2c-sda-hold-time-ns",
					 &ht);
		device_property_read_u32(&pdev->dev, "i2c-sda-falling-time-ns",
					 &dev->sda_falling_time);
		device_property_read_u32(&pdev->dev, "i2c-scl-falling-time-ns",
					 &dev->scl_falling_time);
		device_property_read_u32(&pdev->dev, "clock-frequency",
					 &dev->clk_freq);
printk(KERN_WARNING "i2c %s clk_freq %d (from property)", pdev->name, dev->clk_freq);
	}

	acpi_speed = i2c_acpi_find_bus_speed(&pdev->dev);
	if (acpi_speed) {
		dev->clk_freq = acpi_speed;
printk(KERN_WARNING "i2c %s clk_freq %d (from acpi)", pdev->name, dev->clk_freq);
	}

	if (has_acpi_companion(&pdev->dev))
		dw_i2c_acpi_configure(pdev);

	/*
	 * Only standard mode at 100kHz, fast mode at 400kHz,
	 * fast mode plus at 1MHz and high speed mode at 3.4MHz are supported.
	 */
	if (dev->clk_freq != 100000 && dev->clk_freq != 400000
	    && dev->clk_freq != 1000000 && dev->clk_freq != 3400000) {
		dev_err(&pdev->dev,
			"Only 100kHz, 400kHz, 1MHz and 3.4MHz supported");
		return -EINVAL;
	}

	r = i2c_dw_eval_lock_support(dev);
	if (r)
		return r;

	dev->functionality =
		I2C_FUNC_I2C |
		I2C_FUNC_10BIT_ADDR |
		I2C_FUNC_SMBUS_BYTE |
		I2C_FUNC_SMBUS_BYTE_DATA |
		I2C_FUNC_SMBUS_WORD_DATA |
		I2C_FUNC_SMBUS_I2C_BLOCK;

	dev->master_cfg = DW_IC_CON_MASTER | DW_IC_CON_SLAVE_DISABLE |
			  DW_IC_CON_RESTART_EN;

	switch (dev->clk_freq) {
	case 100000:
		dev->master_cfg |= DW_IC_CON_SPEED_STD;
		break;
	case 3400000:
		dev->master_cfg |= DW_IC_CON_SPEED_HIGH;
		break;
	default:
		dev->master_cfg |= DW_IC_CON_SPEED_FAST;
	}

	dev->clk = devm_clk_get(&pdev->dev, NULL);
	dev->get_clk_rate_khz = i2c_dw_get_clk_rate_khz;
	if (IS_ERR(dev->clk))
		return PTR_ERR(dev->clk);
	clk_prepare_enable(dev->clk);

	if (!dev->sda_hold_time && ht) {
		u32 ic_clk = dev->get_clk_rate_khz(dev);

		dev->sda_hold_time = div_u64((u64)ic_clk * ht + 500000,
					     1000000);
	}

	if (!dev->tx_fifo_depth) {
		u32 param1 = i2c_dw_read_comp_param(dev);

		dev->tx_fifo_depth = ((param1 >> 16) & 0xff) + 1;
		dev->rx_fifo_depth = ((param1 >> 8)  & 0xff) + 1;
		dev->adapter.nr = pdev->id;
	}

	adap = &dev->adapter;
	adap->owner = THIS_MODULE;
	adap->class = I2C_CLASS_DEPRECATED;
	ACPI_COMPANION_SET(&adap->dev, ACPI_COMPANION(&pdev->dev));
	adap->dev.of_node = pdev->dev.of_node;

	if (dev->pm_runtime_disabled) {
		pm_runtime_forbid(&pdev->dev);
	} else {
		pm_runtime_set_autosuspend_delay(&pdev->dev, 1000);
		pm_runtime_use_autosuspend(&pdev->dev);
		pm_runtime_set_active(&pdev->dev);
		pm_runtime_enable(&pdev->dev);
	}

	r = i2c_dw_probe(dev);
	if (r)
		goto err_pm_runtime_disable;

	device_create_file(&pdev->dev, &dev_attr_SS_SCL_HCNT);
	device_create_file(&pdev->dev, &dev_attr_SS_SCL_LCNT);
	device_create_file(&pdev->dev, &dev_attr_FS_SCL_HCNT);
	device_create_file(&pdev->dev, &dev_attr_FS_SCL_LCNT);
	device_create_file(&pdev->dev, &dev_attr_FP_SCL_HCNT);
	device_create_file(&pdev->dev, &dev_attr_FP_SCL_LCNT);
	device_create_file(&pdev->dev, &dev_attr_HS_SCL_HCNT);
	device_create_file(&pdev->dev, &dev_attr_HS_SCL_LCNT);
	device_create_file(&pdev->dev, &dev_attr_SDA_HOLD);
	device_create_file(&pdev->dev, &dev_attr_mmio_accessor_flags);

err_pm_runtime_disable:
	if (!dev->pm_runtime_disabled)
		pm_runtime_disable(&pdev->dev);


	return r;
}

static int dw_i2c_plat_remove(struct platform_device *pdev)
{
	struct dw_i2c_dev *dev = platform_get_drvdata(pdev);

	pm_runtime_get_sync(&pdev->dev);

	device_remove_file(&pdev->dev, &dev_attr_SS_SCL_HCNT);
	device_remove_file(&pdev->dev, &dev_attr_SS_SCL_LCNT);
	device_remove_file(&pdev->dev, &dev_attr_FS_SCL_HCNT);
	device_remove_file(&pdev->dev, &dev_attr_FS_SCL_LCNT);
	device_remove_file(&pdev->dev, &dev_attr_FP_SCL_HCNT);
	device_remove_file(&pdev->dev, &dev_attr_FP_SCL_LCNT);
	device_remove_file(&pdev->dev, &dev_attr_HS_SCL_HCNT);
	device_remove_file(&pdev->dev, &dev_attr_HS_SCL_LCNT);
	device_remove_file(&pdev->dev, &dev_attr_SDA_HOLD);
	device_remove_file(&pdev->dev, &dev_attr_mmio_accessor_flags);

	i2c_del_adapter(&dev->adapter);

	i2c_dw_disable(dev);

	pm_runtime_dont_use_autosuspend(&pdev->dev);
	pm_runtime_put_sync(&pdev->dev);
	if (!dev->pm_runtime_disabled)
		pm_runtime_disable(&pdev->dev);

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id dw_i2c_of_match[] = {
	{ .compatible = "snps,designware-i2c", },
	{},
};
MODULE_DEVICE_TABLE(of, dw_i2c_of_match);
#endif

#ifdef CONFIG_PM_SLEEP
static int dw_i2c_plat_prepare(struct device *dev)
{
	return pm_runtime_suspended(dev);
}

static void dw_i2c_plat_complete(struct device *dev)
{
	if (dev->power.direct_complete)
		pm_request_resume(dev);
}
#else
#define dw_i2c_plat_prepare	NULL
#define dw_i2c_plat_complete	NULL
#endif

#ifdef CONFIG_PM
static int dw_i2c_plat_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct dw_i2c_dev *i_dev = platform_get_drvdata(pdev);

	if (i_dev->suspended) {
		i_dev->skip_resume = true;
		return 0;
	}

	i2c_dw_disable(i_dev);
	clk_disable_unprepare(i_dev->clk);

	i_dev->suspended = true;

	return 0;
}

static int dw_i2c_plat_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct dw_i2c_dev *i_dev = platform_get_drvdata(pdev);

	if (!i_dev->suspended)
		return 0;

	if (i_dev->skip_resume) {
		i_dev->skip_resume = false;
		return 0;
	}

	clk_prepare_enable(i_dev->clk);

	if (!i_dev->pm_runtime_disabled)
		i2c_dw_init(i_dev);

	i_dev->suspended = false;
	return 0;
}

static const struct dev_pm_ops dw_i2c_dev_pm_ops = {
	.prepare = dw_i2c_plat_prepare,
	.complete = dw_i2c_plat_complete,
	SET_LATE_SYSTEM_SLEEP_PM_OPS(dw_i2c_plat_suspend, dw_i2c_plat_resume)
	SET_RUNTIME_PM_OPS(dw_i2c_plat_suspend, dw_i2c_plat_resume, NULL)
};

#define DW_I2C_DEV_PMOPS (&dw_i2c_dev_pm_ops)
#else
#define DW_I2C_DEV_PMOPS NULL
#endif

/* work with hotplug and coldplug */
MODULE_ALIAS("platform:i2c_designware");

static struct platform_driver dw_i2c_driver = {
	.probe = dw_i2c_plat_probe,
	.remove = dw_i2c_plat_remove,
	.driver		= {
		.name	= "i2c_designware",
		.of_match_table = of_match_ptr(dw_i2c_of_match),
		.acpi_match_table = ACPI_PTR(dw_i2c_acpi_match),
		.pm	= DW_I2C_DEV_PMOPS,
	},
};

static int __init dw_i2c_init_driver(void)
{
	return platform_driver_register(&dw_i2c_driver);
}
subsys_initcall(dw_i2c_init_driver);

static void __exit dw_i2c_exit_driver(void)
{
	platform_driver_unregister(&dw_i2c_driver);
}
module_exit(dw_i2c_exit_driver);

MODULE_AUTHOR("Baruch Siach <baruch@tkos.co.il>");
MODULE_DESCRIPTION("Synopsys DesignWare I2C bus adapter");
MODULE_LICENSE("GPL");
