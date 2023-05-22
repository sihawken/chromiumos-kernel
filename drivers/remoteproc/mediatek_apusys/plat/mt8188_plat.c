// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/cpumask.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/sched/clock.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>
#include <linux/kernel.h>

#include <linux/soc/mediatek/mtk_apu_secure.h>
#include <linux/remoteproc/mediatek_apusys/mtk_apu.h>
#include <linux/remoteproc/mediatek_apusys/mtk_apu_config.h>

/* for IPI IRQ affinity tuning*/
static struct cpumask perf_cpus, normal_cpus;

static uint32_t apusys_rv_smc_call(struct device *dev, uint32_t smc_id,
	uint32_t a2)
{
	struct arm_smccc_res res;

	dev_info(dev, "%s: smc call %d\n", __func__, smc_id);

	arm_smccc_smc(MTK_SIP_APUSYS_CONTROL, smc_id, a2, 0, 0, 0, 0, 0, &res);
	if (((int) res.a0) < 0)
		dev_info(dev, "%s: smc call %d return error(%ld)\n",
			__func__, smc_id, res.a0);

	return res.a0;
}

static int mt8188_rproc_init(struct mtk_apu *apu)
{
	return 0;
}

static int mt8188_rproc_exit(struct mtk_apu *apu)
{
	return 0;
}

static void apu_setup_reviser(struct mtk_apu *apu, int boundary, int ns, int domain)
{
	struct device *dev = apu->dev;

	if (apu->platdata->flags & F_SECURE_BOOT) {
		apusys_rv_smc_call(dev, MTK_APUSYS_KERNEL_OP_APUSYS_RV_SETUP_REVISER, 0);
	} else {
		dev_info(dev, "%s: not support non-secure boot, skip setup reviser\n",
				__func__);
	}
}

static void apu_setup_devapc(struct mtk_apu *apu)
{
	int32_t ret;
	struct device *dev = apu->dev;

	ret = (int32_t)apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_DEVAPC_INIT_RCX, 0);

	dev_info(dev, "%s: %d\n", __func__, ret);
}

static void apu_reset_mp(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;

	if (apu->platdata->flags & F_SECURE_BOOT) {
		apusys_rv_smc_call(dev, MTK_APUSYS_KERNEL_OP_APUSYS_RV_RESET_MP, 0);
	} else {
		dev_err(dev, "%s: not support non-secure boot, skip reset mp\n", __func__);
	}
}

static void apu_setup_boot(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	int boot_from_tcm;

	if (TCM_OFFSET == 0)
		boot_from_tcm = 1;
	else
		boot_from_tcm = 0;

	if (apu->platdata->flags & F_SECURE_BOOT) {
		apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_APUSYS_RV_SETUP_BOOT, 0);
	} else {
		dev_err(dev, "%s: not support non-secure boot, skip setup boot\n", __func__);
	}
}

static void apu_start_mp(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;

	if (apu->platdata->flags & F_SECURE_BOOT) {
		apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_APUSYS_RV_START_MP, 0);
	} else {
		dev_err(dev, "%s: not support non-secure boot, skip start mp\n", __func__);
	}
}

static int mt8188_rproc_start(struct mtk_apu *apu)
{
	int ns = 1; /* Non Secure */
	int domain = 0;
	int boundary = (u32) upper_32_bits(apu->code_da);

	apu_setup_devapc(apu);

	apu_setup_reviser(apu, boundary, ns, domain);

	apu_reset_mp(apu);

	apu_setup_boot(apu);

	apu_start_mp(apu);

	return 0;
}

static int mt8188_rproc_stop(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;

	/* Hold runstall */
	if (apu->platdata->flags & F_SECURE_BOOT) {
		apusys_rv_smc_call(dev,
			MTK_APUSYS_KERNEL_OP_APUSYS_RV_STOP_MP, 0);
	}
	else {
		dev_err(dev, "%s: not support non-secure boot, skip rproc stop\n", __func__);
	}

	return 0;
}

static int mt8188_apu_power_on(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	int ret;

	ret = pm_runtime_get_sync(dev);
	if (ret < 0) {
		dev_info(dev,
			 "%s: pm_runtime_get_sync(dev) failed, ret=%d\n",
			 __func__, ret);
		return ret;
	}

	return 0;
}

static int mt8188_apu_power_off(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	int ret, timeout;

	ret = pm_runtime_put_sync(dev);
	if (ret) {
		dev_info(dev, "%s: pm_runtime_put_sync(dev) failed, ret=%d\n",
			 __func__, ret);
		goto error_genpd;
	}

	/* polling APU TOP rpm state till suspended */
	dev_info(dev, "start polling power off\n");
	timeout = 500;
	while (apu->top_genpd && timeout-- > 0)
		msleep(20);

	if (timeout <= 0) {
		dev_info(dev, "%s: polling power off timeout!!\n",
			 __func__);
		apu_ipi_unlock(apu);
		WARN_ON(0);
		ret = -ETIMEDOUT;
		goto error_genpd;
	}

	dev_info(dev, "polling power done\n");

	return 0;

error_genpd:
	pm_runtime_get_sync(dev);

	return ret;
}

static int mt8188_irq_affin_init(struct mtk_apu *apu)
{
	int i;

	/* init perf_cpus mask 0x80, CPU7 only */
	cpumask_clear(&perf_cpus);
	cpumask_set_cpu(7, &perf_cpus);

	/* init normal_cpus mask 0x0f, CPU0~CPU4 */
	cpumask_clear(&normal_cpus);
	for (i = 0; i < 4; i++)
		cpumask_set_cpu(i, &normal_cpus);

	irq_set_affinity_hint(apu->mbox0_irq_number, &normal_cpus);

	return 0;
}

static int mt8188_irq_affin_set(struct mtk_apu *apu)
{
	irq_set_affinity_hint(apu->mbox0_irq_number, &perf_cpus);

	return 0;
}

static int mt8188_irq_affin_unset(struct mtk_apu *apu)
{
	irq_set_affinity_hint(apu->mbox0_irq_number, &normal_cpus);

	return 0;
}

static int mt8188_apu_memmap_init(struct mtk_apu *apu)
{
	struct platform_device *pdev = apu->pdev;
	struct device *dev = apu->dev;
	struct resource *res;

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "apu_mbox");
	if (res == NULL) {
		dev_info(dev, "%s: apu_mbox get resource fail\n", __func__);
		return -ENODEV;
	}
	apu->apu_mbox = ioremap(res->start, res->end - res->start + 1);
	if (IS_ERR((void const *)apu->apu_mbox)) {
		dev_info(dev, "%s: apu_mbox remap base fail\n", __func__);
		return -ENOMEM;
	}

	apu->md32_tcm = NULL;

	return 0;
}

static void mt8188_apu_memmap_remove(struct mtk_apu *apu)
{
}

const struct mtk_apu_platdata mt8188_platdata = {
	.flags		= F_PRELOAD_FIRMWARE | F_AUTO_BOOT
				| F_KERNALLOAD_IMAGE | F_MAP_IOVA | F_SECURE_BOOT,
	.ops		= {
		.init	= mt8188_rproc_init,
		.exit	= mt8188_rproc_exit,
		.start	= mt8188_rproc_start,
		.stop	= mt8188_rproc_stop,
		.apu_memmap_init = mt8188_apu_memmap_init,
		.apu_memmap_remove = mt8188_apu_memmap_remove,
		.power_on = mt8188_apu_power_on,
		.power_off = mt8188_apu_power_off,
		.irq_affin_init = mt8188_irq_affin_init,
		.irq_affin_set = mt8188_irq_affin_set,
		.irq_affin_unset = mt8188_irq_affin_unset,
	},
};
