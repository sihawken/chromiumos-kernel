// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/of_irq.h>
#include <linux/interrupt.h>
#include <linux/workqueue.h>
#include <linux/iommu.h>
#include <linux/delay.h>

#include <linux/remoteproc/mediatek_apusys/mtk_apu.h>
#include <linux/remoteproc/mediatek_apusys/mtk_apu_excep.h>
#include <linux/remoteproc/mediatek_apusys/mtk_apu_config.h>
#include <linux/soc/mediatek/mtk_apu_secure.h>
#include <linux/soc/mediatek/mtk_apu_hw_logger.h>

static const uint32_t TaskContext[] = {
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // GPR
	0x0, // PC
	0x0, // SP
	0x300, // CSR
	0x341, // CSR
	0x301, // CSR
	0x315, // CSR
	0x7c0, // CSR
	0xb00, // CSR
	0xc01, // CSR
	0xb02, // CSR
	0xb80, // CSR
	0xc81, // CSR
	0xb82, // CSR
	0xbc0, // CSR
	0xbd0, // CSR
	0xf11, // CSR
	0xf12, // CSR
	0xf13, // CSR
	0xf14, // CSR
	0xfc1, // CSR
	0xfc2, // CSR
	0xfc3, // CSR
	0xfc4, // CSR
	0x5c0, // CSR
	0x5d0, // CSR
	0x5d1, // CSR
	0x5d2, // CSR
	0x5d3, // CSR
	0x5d4, // CSR
	0x5d5, // CSR
	0x5d6, // CSR
	0x5d7, // CSR
	0x5d8, // CSR
	0x5d9, // CSR
	0x5da, // CSR
	0x5db, // CSR
	0x5dc, // CSR
	0x5dd, // CSR
	0x5de, // CSR
	0x5df, // CSR
	0x5e0, // CSR
	0x5e1, // CSR
	0x5e2, // CSR
	0x5e3, // CSR
	0x5e4, // CSR
	0x5e5, // CSR
	0x5e6, // CSR
	0x5e7, // CSR
	0x5e8, // CSR
	0x5e9, // CSR
	0x5ea, // CSR
	0x5eb, // CSR
	0x5ec, // CSR
	0x5ed, // CSR
	0x5ee, // CSR
	0x5ef, // CSR
	0x5f0, // CSR
	0x5f1, // CSR
	0x5f2, // CSR
	0x5f3, // CSR
	0x5f4, // CSR
	0x5f5, // CSR
	0x5f6, // CSR
	0x5f7, // CSR
	0x302, // CSR
	0x303, // CSR
	0x304, // CSR
	0x344, // CSR
	0x9c0, // CSR
	0x9dc, // CSR
	0x9dd, // CSR
	0x9de, // CSR
	0x9df, // CSR
	0x9e0, // CSR
	0x9e1, // CSR
	0x9e2, // CSR
	0x9e3, // CSR
	0x9e4, // CSR
	0x9e5, // CSR
	0x9e6, // CSR
	0x9e7, // CSR
	0x9e8, // CSR
	0x9e9, // CSR
	0x9ea, // CSR
	0x9eb, // CSR
	0x9ec, // CSR
	0x9ed, // CSR
	0x9ee, // CSR
	0x9ef, // CSR
	0x9f0, // CSR
	0x9f1, // CSR
	0x9f2, // CSR
	0x9f3, // CSR
	0x9f4, // CSR
	0x9f5, // CSR
	0x9f6, // CSR
	0x9f7, // CSR
	0x9f8, // CSR
	0x9f9, // CSR
	0x9fa, // CSR
	0x9fb, // CSR
	0x9fc, // CSR
	0x9fd, // CSR
	0x9fe, // CSR
	0x9ff, // CSR
	0x7d0, // CSR
	0x7d1, // CSR
	0x7d2, // CSR
	0x7d3, // CSR
	0x7d4, // CSR
	0x7d8, // CSR
	0x7d9, // CSR
	0x7da, // CSR
	0x7db, // CSR
	0x340, // CSR
	0x342, // CSR
	0x343, // CSR
	0x7c5, // CSR
	0x7c6, // CSR
};

enum apusys_assert_module {
	assert_apusys_rv = 0,
	assert_apusys_power,
	assert_apusys_middleware,
	assert_apusys_edma,
	assert_apusys_mdla,
	assert_apusys_mvpu,
	assert_apusys_reviser,
	assert_apusys_devapc,
	assert_apusys_mnoc,
	assert_apusys_qos,
	assert_apusys_aps,

	assert_module_max,
};

static const char * const apusys_assert_module_name[assert_module_max] = {
	"APUSYS_RV",
	"APUSYS_POWER",
	"APUSYS_MIDDLEWARE",
	"APUSYS_EDMA",
	"APUSYS_MDLA",
	"APUSYS_MVPU",
	"APUSYS_REVISER",
	"APUSYS_DEVAPC",
	"APUSYS_MNOC",
	"APUSYS_QOS",
	"APUSYS_APS",
};

struct apu_coredump_work_struct {
	struct mtk_apu *apu;
	struct work_struct work;
};

static struct apu_coredump_work_struct apu_coredump_work;

static uint32_t apusys_rv_smc_call(struct device *dev, uint32_t smc_id,
	uint32_t a2)
{
	struct arm_smccc_res res;

	dev_info(dev, "%s: smc call %d\n",
			__func__, smc_id);

	arm_smccc_smc(MTK_SIP_APUSYS_CONTROL, smc_id,
				a2, 0, 0, 0, 0, 0, &res);
	if (((int) res.a0) < 0)
		dev_info(dev, "%s: smc call %d return error(%lx)\n",
			__func__, smc_id, res.a0);

	return res.a0;
}

static irqreturn_t apu_wdt_isr(int irq, void *private_data)
{
	unsigned long flags;
	struct mtk_apu *apu = (struct mtk_apu *) private_data;
	struct device *dev = apu->dev;
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;
	uint32_t val;

	if ((apu->platdata->flags & F_SECURE_BOOT)) {
		apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_APUSYS_RV_CG_GATING, 0);

		apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_APUSYS_RV_DISABLE_WDT_ISR, 0);

		apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_APUSYS_RV_CLEAR_WDT_ISR, 0);
	} else {
		val = ioread32(apu->apu_wdt);
		if (val != 0x1) {
			dev_info(dev, "%s: skip abnormal isr call(status = 0x%x)\n",
				__func__, val);
			return IRQ_HANDLED;
		}
		spin_lock_irqsave(&apu->reg_lock, flags);
		/* freeze md32 by turn off cg */
		if (!hw_ops->cg_gating) {
			spin_unlock_irqrestore(&apu->reg_lock, flags);
			WARN_ON(1);
			return -EINVAL;
		}
		hw_ops->cg_gating(apu);
		/* disable apu wdt */
		iowrite32(ioread32(apu->apu_wdt + 4) &
			(~(0x1U << 31)), apu->apu_wdt + 4);
		/* clear wdt interrupt */
		iowrite32(0x1, apu->apu_wdt);
		spin_unlock_irqrestore(&apu->reg_lock, flags);
	}

	disable_irq_nosync(apu->wdt_irq_number);
	dev_info(dev, "%s: disable wdt_irq(%d)\n", __func__,
		apu->wdt_irq_number);

	dev_info(dev, "%s +\n", __func__);

	/* since exception is triggered, so bypass power off timeout check */
	apu->bypass_pwr_off_chk = true;

	return IRQ_HANDLED;
}

static int apu_wdt_irq_register(struct platform_device *pdev,
	struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	int ret = 0;

	apu->wdt_irq_number = platform_get_irq_byname(pdev, "apu_wdt");
	dev_info(dev, "%s: wdt_irq_number = %d\n", __func__, apu->wdt_irq_number);

	ret = devm_request_irq(&pdev->dev, apu->wdt_irq_number, apu_wdt_isr,
			irq_get_trigger_type(apu->wdt_irq_number),
			"apusys_wdt", apu);
	if (ret < 0)
		dev_info(dev, "%s: devm_request_irq Failed to request irq %d: %d\n",
				__func__, apu->wdt_irq_number, ret);

	return ret;
}

int apu_excep_init(struct platform_device *pdev, struct mtk_apu *apu)
{
	int ret = 0;

	apu_coredump_work.apu = apu;
	ret = apu_wdt_irq_register(pdev, apu);
	if (ret < 0)
		return ret;

	return ret;
}

void apu_excep_remove(struct platform_device *pdev, struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	unsigned long flags;

	if ((apu->platdata->flags & F_SECURE_BOOT)) {
		apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_APUSYS_RV_DISABLE_WDT_ISR, 0);
		apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_APUSYS_RV_CLEAR_WDT_ISR, 0);
	} else {
		spin_lock_irqsave(&apu->reg_lock, flags);
		/* disable apu wdt */
		iowrite32(ioread32(apu->apu_wdt + 4) &
			(~(0x1U << 31)), apu->apu_wdt + 4);
		/* clear wdt interrupt */
		iowrite32(0x1, apu->apu_wdt);
		spin_unlock_irqrestore(&apu->reg_lock, flags);
	}

	disable_irq(apu->wdt_irq_number);
	dev_info(dev, "%s: disable wdt_irq(%d)\n", __func__,
		apu->wdt_irq_number);
}
