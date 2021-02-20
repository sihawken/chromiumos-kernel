// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/remoteproc.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/firmware.h>
#include <linux/delay.h>
#include <linux/pagemap.h>
#include <linux/dma-mapping.h>
#include <linux/iommu.h>
#include <linux/time64.h>
#include <linux/interrupt.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>
#include <linux/pm_domain.h>

#include <apu.h>
#include <apu_map.h>
#include <apu_excep.h>

#include "apu_config.h"

static struct mtk_apu *g_apu;

static void *apu_da_to_va(struct rproc *rproc, u64 da, size_t len)
{
	void *ptr = NULL;
	struct mtk_apu *apu = (struct mtk_apu *)rproc->priv;

	if (da >= DRAM_OFFSET && da < DRAM_OFFSET + DRAM_SIZE) {
		ptr = apu->code_buf + (da - DRAM_OFFSET);
		pr_info("%s(DRAM): da = 0x%llx, len = 0x%x\n",
			__func__, da, len);
	} else if (da >= TCM_OFFSET && da < TCM_OFFSET + TCM_SIZE) {
		ptr = apu->md32_tcm + (da - TCM_OFFSET);
		pr_info("%s(TCM): da = 0x%llx, len = 0x%x\n",
			__func__, da, len);
	}
	return ptr;
}

static int apu_buf_flush(struct mtk_apu *apu)
{
	dma_sync_single_for_device(
		apu->dev, apu->code_da, DRAM_SIZE, DMA_TO_DEVICE);
	dma_sync_single_for_device(
		apu->dev, apu->conf_da, CONFIG_SIZE, DMA_TO_DEVICE);
	return 0;
}

static int apu_start(struct rproc *rproc)
{
	struct mtk_apu *apu = (struct mtk_apu *)rproc->priv;
	struct device *dev = apu->dev;
	struct apu_run *run = &apu->run;
	struct timespec64 begin, end, delta;
	int ns = 1; /* Non Secure */
	int domain = 0;
	int boundary = APU_IOMMU_BOUNDARY;
	int ret;

	apu_buf_flush(apu);

	apu_setup_iommu(apu, boundary, ns, domain);
	apu_reset_mp(apu);
	apu_setup_boot(apu);
	apu_start_mp(apu);

	/* check if boot success */

	ktime_get_ts64(&begin);

	ret = wait_event_interruptible_timeout(
					run->wq,
					run->signaled,
					msecs_to_jiffies(2000));

	ktime_get_ts64(&end);

	if (ret == 0) {
		dev_err(dev, "APU initialization timeout!!\n");
		ret = -ETIME;
		goto stop;
	}
	if (ret == -ERESTARTSYS) {
		dev_err(dev, "wait APU interrupted by a signal!!\n");
		goto stop;
	}

	delta = timespec64_sub(end, begin);
	_dev_info(dev, "APU uP boot success. boot time: %ld s, %ld ns\n",
		delta.tv_sec, delta.tv_nsec);

	return 0;

 stop:
	apu_wdt_disable(apu);
	apu_stop_mp(apu);
	return ret;
}

static int apu_stop(struct rproc *rproc)
{
	struct mtk_apu *apu = (struct mtk_apu *)rproc->priv;

	apu_stop_mp(apu);
	return 0;
}

static const struct rproc_ops apu_ops = {
	.start		= apu_start,
	.stop		= apu_stop,
	.da_to_va	= apu_da_to_va,
};

static void apu_dram_boot_remove(struct mtk_apu *apu)
{
	void *domain = iommu_get_domain_for_dev(apu->dev);

	iommu_unmap(domain, DRAM_IOVA_ADDR, DRAM_SIZE);
	dma_free_coherent(apu->dev, DRAM_SIZE, apu->code_buf, apu->code_da);
}

static int apu_dram_boot_init(struct mtk_apu *apu)
{
	int ret = 0;
	int map_sg_sz = 0;
	void *domain = iommu_get_domain_for_dev(apu->dev);
	struct sg_table sgt;
	phys_addr_t pa;

	if (domain == NULL) {
		pr_err("%s: iommu_get_domain_for_dev fail\n", __func__);
		return -ENOMEM;
	}

	/* Allocate code buffer */
	apu->code_buf = dma_alloc_coherent(apu->dev, DRAM_SIZE,
					&apu->code_da, GFP_KERNEL);
	if (apu->code_buf == NULL || apu->code_da == 0) {
		pr_err("%s: dma_alloc_coherent fail\n", __func__);
		return -ENOMEM;
	}
	memset(apu->code_buf, 0, DRAM_SIZE);

	sgt.sgl = NULL;
	/* Convert IOVA to sgtable */
	ret = dma_get_sgtable(apu->dev, &sgt, apu->code_buf,
		apu->code_da, DRAM_SIZE);
	if (ret < 0 || sgt.sgl == NULL) {
		pr_err("get sgtable fail\n");
		return -EINVAL;
	}

	pr_info("%s: sgt.nents = %d, sgt.orig_nents = %d\n",
		__func__, sgt.nents, sgt.orig_nents);
	/* Map sg_list to MD32_BOOT_ADDR */
	map_sg_sz = iommu_map_sg(domain, DRAM_IOVA_ADDR, sgt.sgl,
		sgt.nents, IOMMU_READ|IOMMU_WRITE);
	pr_info("%s: sgt.nents = %d, sgt.orig_nents = %d\n",
		__func__, sgt.nents, sgt.orig_nents);
	pr_info("%s: map_sg_sz = %d\n", __func__, map_sg_sz);
	if (map_sg_sz != DRAM_SIZE)
		pr_err("%s: iommu_map_sg fail(%d)\n", __func__, ret);

	pa = iommu_iova_to_phys(domain, DRAM_IOVA_ADDR + DRAM_SIZE - SZ_4K);
	pr_info("%s: pa = 0x%llx\n", __func__, pa);
	if (!pa) // pa should not be null
		pr_err("%s: check pa fail(%d)\n", __func__, pa);

	pr_info("%s: apu->code_buf = 0x%llx, apu->code_da = 0x%llx\n",
		__func__, apu->code_buf, apu->code_da);

	return ret;
}

static int mtk_apu_genpd_notifier(struct notifier_block *nb,
		unsigned long event, void *data)
{
	switch (event) {
	case GENPD_NOTIFY_PRE_OFF:
		pr_info("%s: apu top  off\n", __func__);
		apu_stop_mp(g_apu);
		//pr_info("%s: md32_sys_ctrl=0x%08x\n", __func__,
		//	ioread32(g_apu->md32_sysctrl));
		//pr_info("%s: md32_boot_ctrl=0x%08x\n", __func__,
		//	ioread32(g_apu->apu_ao_ctl + 0x4));
		pr_info("%s: runstall=0x%08x\n", __func__,
			ioread32(g_apu->apu_ao_ctl + 0x8));
		//pr_info("%s: reviser=0x%08x, 0x%08x\n", __func__,
		//	ioread32(g_apu->apu_sctrl_reviser + 0x300),
		//	ioread32(g_apu->apu_sctrl_reviser + 0x304));
		break;
	case GENPD_NOTIFY_ON:
		pr_info("%s: apu top on\n", __func__);
		break;
	default:
		break;
	}

	return NOTIFY_OK;
}

static struct notifier_block mtk_apu_genpd_nb = {
	.notifier_call = mtk_apu_genpd_notifier,
};

static int apu_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct rproc *rproc;
	struct mtk_apu *apu;
	char *fw_name = "mrv.elf";
	int ret = 0;
	struct device_node *apupower_node;
	struct platform_device *apupower_pdev;
	struct device_link *link;

	pr_info("%s: dev=%p, np=%p\n", __func__, dev, np);

	apupower_node = of_parse_phandle(np, "mediatek,apusys_power", 0);
	if (!apupower_node)
		return -EINVAL;

	/* check if apusys power is available */
	if (!of_device_is_available(apupower_node)) {
		of_node_put(apupower_node);
		dev_err(dev, "unable to find apupower node\n");
		return -ENODEV;
	}

	apupower_pdev = of_find_device_by_node(apupower_node);
	if (!apupower_pdev) {
		of_node_put(apupower_node);
		dev_err(dev, "apupower device is not ready\n");
		return -EPROBE_DEFER;
	}

	link = device_link_add(&apupower_pdev->dev, dev,
			       DL_FLAG_STATELESS | DL_FLAG_PM_RUNTIME);
	if (!link)
		dev_err(dev, "unable to link %s\n", apupower_pdev->name);

	of_node_put(apupower_node);

	ret = pm_runtime_get_sync(&apupower_pdev->dev);
	if (ret < 0) {
		dev_err(dev, "pm_runtime_get_sync() failed\n");
		return ret;
	}

	rproc = rproc_alloc(dev,
						np->name,
						&apu_ops,
						fw_name,
						sizeof(struct mtk_apu));

	if (!rproc) {
		dev_err(dev, "unable to allocate remoteproc\n");
		pm_runtime_put(&apupower_pdev->dev);
		return -ENOMEM;
	}

	rproc->auto_boot = true;

	apu = (struct mtk_apu *)rproc->priv;
	dev_info(dev, "%s: apu=%p\n", __func__, apu);
	apu->rproc = rproc;
	apu->dev = dev;
	apu->power_dev = &apupower_pdev->dev;
	platform_set_drvdata(pdev, apu);

	ret = apu_memmap_init(pdev, apu);
	if (ret)
		goto remove_apu_memmap;

	ret = apu_mem_init(apu);
	if (ret)
		goto remove_apu_mem;

	ret = apu_config_setup(apu);
	if (ret)
		goto remove_apu_config_setup;

	ret = apu_coredump_init(apu);
	if (ret)
		goto remove_apu_coredump;

	ret = apu_dram_boot_init(apu);
	if (ret)
		goto remove_apu_dram_boot;

	ret = apu_ipi_init(pdev, apu);
	if (ret)
		goto remove_apu_ipi;

	ret = apu_sysfs_init(pdev);
	if (ret)
		goto remove_apu_sysfs;

	ret = apu_excep_init(pdev, apu);
	if (ret < 0)
		goto remove_apu_excep;

	ret = rproc_add(rproc);
	if (ret < 0) {
		dev_err(dev, "boot fail ret:%d\n", ret);
		rproc_del(rproc);
		goto remove_apu_excep;
	}

	dev_pm_genpd_add_notifier(dev, &mtk_apu_genpd_nb);
	pm_runtime_enable(dev);
	g_apu = apu;

	goto out;

remove_apu_excep:
	apu_excep_remove(pdev, apu);

remove_apu_sysfs:
	apu_sysfs_remove(pdev);

remove_apu_ipi:
	apu_ipi_remove(apu);

remove_apu_dram_boot:
	apu_dram_boot_remove(apu);

remove_apu_coredump:
	apu_coredump_remove(apu);

remove_apu_config_setup:
	apu_config_remove(apu);

remove_apu_mem:
	apu_mem_remove(apu);

remove_apu_memmap:
	apu_memmap_remove(apu);
	pm_runtime_put(&apu->apupower_pdev->dev);

out:
	return ret;
}

static int apu_remove(struct platform_device *pdev)
{
	struct mtk_apu *apu = platform_get_drvdata(pdev);

	rproc_del(apu->rproc);

	apu_excep_remove(pdev, apu);
	apu_sysfs_remove(pdev);
	apu_coredump_remove(apu);
	apu_memmap_remove(apu);
	apu_ipi_remove(apu);
	apu_dram_boot_remove(apu);
	apu_config_remove(apu);
	apu_mem_remove(apu);

	rproc_free(apu->rproc);

	return 0;
}

static const struct of_device_id mtk_apu_of_match[] = {
	{ .compatible = "mediatek,apusys_rv"},
	{},
};

MODULE_DEVICE_TABLE(of, mtk_apu_of_match);

int mtk_apu_runtime_suspend(struct device *dev)
{
	pr_info("%s: enter\n", __func__);
	return 0;
}

int mtk_apu_runtime_resume(struct device *dev)
{
	pr_info("%s: enter\n", __func__);

	apu_setup_iommu(g_apu, 0, 1, 0);
	iowrite32(0, g_apu->apu_ao_ctl + 0x4);
	iowrite32(0xAB, g_apu->apu_ao_ctl);
	iowrite32(0xEA9, g_apu->md32_sysctrl);
	iowrite32(0x0, g_apu->apu_ao_ctl + 8);

	pr_info("%s: md32_sys_ctrl=0x%08x\n", __func__,
		ioread32(g_apu->md32_sysctrl));
	pr_info("%s: md32_boot_ctrl=0x%08x\n", __func__,
		ioread32(g_apu->apu_ao_ctl + 0x4));
		pr_info("%s: runstall=0x%08x\n", __func__,
			ioread32(g_apu->apu_ao_ctl + 0x8));
	pr_info("%s: reviser=0x%08x, 0x%08x\n", __func__,
		ioread32(g_apu->apu_sctrl_reviser + 0x300),
		ioread32(g_apu->apu_sctrl_reviser + 0x304));

	return 0;
}

static const struct dev_pm_ops mtk_apu_pm_ops = {
	SET_RUNTIME_PM_OPS(mtk_apu_runtime_suspend, mtk_apu_runtime_resume, NULL)
};

static struct platform_driver mtk_apu_driver = {
	.probe = apu_probe,
	.remove = apu_remove,
	.driver = {
		.name = "mtk-apu",
		.of_match_table = of_match_ptr(mtk_apu_of_match),
		.pm = &mtk_apu_pm_ops,
	},
};


module_platform_driver(mtk_apu_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek APU control driver");
