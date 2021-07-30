// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/pm_domain.h>
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_scp.h>
#include "mtk-mdp3-core.h"
#include "mtk-mdp3-m2m.h"

static const struct of_device_id mtk_mmsys_dt_ids[] = {
	{ .compatible = "mediatek,mt8195-vdosys", },
	{},
};

static int mtk_mdp_rdma_probe(struct platform_device *pdev)
{
	struct platform_device *mmsys_pdev;
	struct device *dev = &pdev->dev;
	struct device_node *parent, *node;
	struct mdp_dev *mdp;
	int ret = 0, id = 0, i;

	ret = of_property_read_u32(dev->of_node, "mediatek,mdp-id", &id);
	if (ret) {
		dev_err(dev, "Failed to get mdp-id\n");
		goto err_return;
	}

	if(id != 0)
	{
		goto err_return;
	}

	parent = dev->parent->of_node;
	// parent: soc

	for_each_child_of_node(parent, node) {
		const struct of_device_id *of_id;
		of_id = of_match_node(mtk_mmsys_dt_ids, node);

		if (!of_id)
			continue;

		if (!of_device_is_available(node)) {
			dev_info(dev, "Skipping disabled component %pOF\n",
				 node);
			continue;
		}

	 	mmsys_pdev = of_find_device_by_node(node);
	}

	mdp = dev_get_drvdata(&mmsys_pdev->dev);
	pr_info("%s, %d: ROY 0x%p\n\n",__FUNCTION__,__LINE__,mdp);


	mdp->pwr_domain_num = of_count_phandle_with_args(dev->of_node,
						"power-domains","#power-domain-cells");

	if(mdp->pwr_domain_num > 0)
	{
		for (i = 0; i < mdp->pwr_domain_num; i++) {
			mdp->pwr_devs[i] = dev_pm_domain_attach_by_id(dev, i);
		}
	}

	mdp->scp = scp_get(pdev);
	if (!mdp->scp) {
		dev_err(dev, "Could not get scp device\n");
		ret = -ENODEV;
		goto err_return;
	}

	mdp->rproc_handle = scp_get_rproc(mdp->scp);
	dev_info(dev, "MDP rproc_handle: %pK", mdp->rproc_handle);

	mdp->cmdq_clt = cmdq_mbox_create(dev, 0, 1200);
	if (IS_ERR(mdp->cmdq_clt)) {
		ret = PTR_ERR(mdp->cmdq_clt);
		goto err_put_scp;
	}

	mdp->cmdq_s_clt = cmdq_mbox_create(dev, 1, 1200);
	if (IS_ERR(mdp->cmdq_s_clt)) {
		ret = PTR_ERR(mdp->cmdq_s_clt);
		goto err_mbox_destroy;
	}

	vb2_dma_contig_set_max_seg_size(dev, DMA_BIT_MASK(32));

	ret = v4l2_device_register(dev, &mdp->v4l2_dev);
	if (ret) {
		dev_err(dev, "Failed to register v4l2 device\n");
		ret = -EINVAL;
		goto err_dual_mbox_destroy;
	}

	ret = mdp_m2m_device_register(mdp);
	if (ret) {
		v4l2_err(&mdp->v4l2_dev, "Failed to register m2m device\n");
		goto err_unregister_device;
	}

	dev_set_drvdata(&mmsys_pdev->dev, mdp);
	return 0;

err_unregister_device:
	v4l2_device_unregister(&mdp->v4l2_dev);
err_dual_mbox_destroy:
	cmdq_mbox_destroy(mdp->cmdq_s_clt);
err_mbox_destroy:
	cmdq_mbox_destroy(mdp->cmdq_clt);
err_put_scp:
	scp_put(mdp->scp);

err_return:
	dev_dbg(dev, "Errno %d\n", ret);

	return ret;
}

static int mtk_mdp_rdma_remove(struct platform_device *pdev)
{
	//pm_runtime_disable(&pdev->dev);

	return 0;
}

static const struct of_device_id mtk_mdp_rdma_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8195-mdp-rdma",},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_mdp_rdma_driver_dt_match);

struct platform_driver mtk_mdp_rdma_driver = {
	.probe		= mtk_mdp_rdma_probe,
	.remove		= mtk_mdp_rdma_remove,
	.driver		= {
		.name	= "mediatek-mdp-rdma",
		.owner	= THIS_MODULE,
		.of_match_table = mtk_mdp_rdma_driver_dt_match,
	},
};

