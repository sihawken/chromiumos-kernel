// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#include <linux/clk.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/pm_domain.h>
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_scp.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk-mdp3-core.h"
#include "mtk-mdp3-debug.h"
#include "mtk-mdp3-m2m.h"

/* MDP debug log level (0-3). 3 shows all the logs. */
int mtk_mdp_debug;
EXPORT_SYMBOL(mtk_mdp_debug);
module_param_named(debug, mtk_mdp_debug, int, 0644);

static struct of_device_id mdp_of_ids[] = {
	{ .compatible = "mediatek,mt8195-mdp3", },
	{},
};
MODULE_DEVICE_TABLE(of, mdp_of_ids);

struct platform_device *mdp_get_plat_device(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *mdp_node;
	struct platform_device *mdp_pdev;

	mdp_node = of_parse_phandle(dev->of_node, "mediatek,mdp3", 0);
	if (!mdp_node) {
		dev_err(dev, "can't get mdp node\n");
		return NULL;
	}

	mdp_pdev = of_find_device_by_node(mdp_node);
	of_node_put(mdp_node);
	if (WARN_ON(!mdp_pdev)) {
		dev_err(dev, "mdp pdev failed\n");
		return NULL;
	}

	return mdp_pdev;
}
EXPORT_SYMBOL_GPL(mdp_get_plat_device);

int mdp_vpu_get_locked(struct mdp_dev *mdp)
{
	int ret = 0;

	if (mdp->vpu_count++ == 0) {
		ret = rproc_boot(mdp->rproc_handle);
		if (ret) {
			dev_err(&mdp->pdev->dev,
				"vpu_load_firmware failed %d\n", ret);
			goto err_load_vpu;
		}
		ret = mdp_vpu_register(mdp);
		if (ret) {
			dev_err(&mdp->pdev->dev,
				"mdp_vpu register failed %d\n", ret);
			goto err_reg_vpu;
		}
		ret = mdp_vpu_dev_init(&mdp->vpu, mdp->scp, &mdp->vpu_lock);
		if (ret) {
			dev_err(&mdp->pdev->dev,
				"mdp_vpu device init failed %d\n", ret);
			goto err_init_vpu;
		}
	}
	return 0;

err_init_vpu:
	mdp_vpu_unregister(mdp);
err_reg_vpu:
err_load_vpu:
	mdp->vpu_count--;
	return ret;
}

void mdp_vpu_put_locked(struct mdp_dev *mdp)
{
	if (--mdp->vpu_count == 0) {
		mdp_vpu_dev_deinit(&mdp->vpu);
		mdp_vpu_unregister(mdp);
	}
}

static const char * const gce_event_names[MDP_MAX_EVENT_COUNT] = {
    [RDMA0_SOF]         = "RDMA0_SOF",
    [RDMA0_FRAME_DONE]  = "RDMA0_FRAME_DONE",
    [WROT0_SOF]         = "WROT0_SOF",
    [WROT0_FRAME_DONE]  = "WROT0_FRAME_DONE",
    [RDMA1_SOF]         = "RDMA1_SOF",
    [RDMA2_SOF]         = "RDMA2_SOF",
    [RDMA3_SOF]         = "RDMA3_SOF",
    [WROT1_SOF]         = "WROT1_SOF",
    [WROT2_SOF]         = "WROT2_SOF",
    [WROT3_SOF]         = "WROT3_SOF",
    [RDMA1_FRAME_DONE]  = "RDMA1_FRAME_DONE",
    [RDMA2_FRAME_DONE]  = "RDMA2_FRAME_DONE",
    [RDMA3_FRAME_DONE]  = "RDMA3_FRAME_DONE",
    [WROT1_FRAME_DONE]  = "WROT1_FRAME_DONE",
    [WROT2_FRAME_DONE]  = "WROT2_FRAME_DONE",
    [WROT3_FRAME_DONE]  = "WROT3_FRAME_DONE",
};

static const enum mdp_comp_event mt8195_mtk_mdp_event[] = {
    RDMA0_SOF,
    WROT0_SOF,
    RDMA0_FRAME_DONE,
    WROT0_FRAME_DONE,
    RDMA1_SOF,
    RDMA2_SOF,
    RDMA3_SOF,
    WROT1_SOF,
    WROT2_SOF,
    WROT3_SOF,
    RDMA1_FRAME_DONE,
    RDMA2_FRAME_DONE,
    RDMA3_FRAME_DONE,
    WROT1_FRAME_DONE,
    WROT2_FRAME_DONE,
    WROT3_FRAME_DONE
};

static const struct mtk_mmsys_mdp_driver_data mt8195_vppsys0_driver_data = {
    .type = MDP_MMSYS_TYPE_VPPSYS0,
	.event = mt8195_mtk_mdp_event,
	.event_len = ARRAY_SIZE(mt8195_mtk_mdp_event),
};

static const struct mtk_mmsys_mdp_driver_data mt8195_vppsys1_driver_data = {
    .type = MDP_MMSYS_TYPE_VPPSYS1,
};

static const struct mtk_mmsys_mdp_driver_data mt8195_mutex0_driver_data = {
    .type = MDP_MMSYS_TYPE_MUTEX0,
};

static const struct mtk_mmsys_mdp_driver_data mt8195_mutex1_driver_data = {
    .type = MDP_MMSYS_TYPE_MUTEX1,
};

static const struct of_device_id mdp_mmsys_dt_ids[] = {
	{
		.compatible = "mediatek,mt8195-vppsys0",
		.data = &mt8195_vppsys0_driver_data,
	}, {
		.compatible = "mediatek,mt8195-vppsys1",
		.data = &mt8195_vppsys1_driver_data,
	}, {
		.compatible = "mediatek,vpp0_mutex",
		.data = &mt8195_mutex0_driver_data,
	}, {
		.compatible = "mediatek,vpp1_mutex",
		.data = &mt8195_mutex1_driver_data,
	},
	{}
};
static const struct of_device_id mdp_comp_dt_ids[] = {
	{
		.compatible = "mediatek,mt8195-mdp-rdma",
		.data = (void *)MDP_COMP_TYPE_RDMA,
	},  {
	    .compatible = "mediatek,mt8195-mdp-stitch",
		.data = (void *)MDP_COMP_TYPE_STITCH,
	},{
		.compatible = "mediatek,mt8195-mdp-fg",
		.data = (void *)MDP_COMP_TYPE_FG,
	}, {
	    .compatible = "mediatek,mt8195-mdp-hdr",
		.data = (void *)MDP_COMP_TYPE_HDR,
	}, {
	    .compatible = "mediatek,mt8195-mdp-aal",
		.data = (void *)MDP_COMP_TYPE_AAL,
	}, {
		.compatible = "mediatek,mt8195-mdp-rsz",
		.data = (void *)MDP_COMP_TYPE_RSZ,
	},  {
		.compatible = "mediatek,mt8195-mdp-merge",
		.data = (void *)MDP_COMP_TYPE_MERGE,
	}, {
		.compatible = "mediatek,mt8195-mdp-tdshp",
		.data = (void *)MDP_COMP_TYPE_TDSHP,
	}, {
		.compatible = "mediatek,mt8195-mdp-color",
		.data = (void *)MDP_COMP_TYPE_COLOR,
	},{
		.compatible = "mediatek,mt8195-mdp-ovl",
		.data = (void *)MDP_COMP_TYPE_OVL,
	}, {
		.compatible = "mediatek,mt8195-mdp-pad",
		.data = (void *)MDP_COMP_TYPE_PAD,
	}, {
		.compatible = "mediatek,mt8195-mdp-tcc",
		.data = (void *)MDP_COMP_TYPE_TCC,
	}, {
		.compatible = "mediatek,mt8195-mdp-wrot",
		.data = (void *)MDP_COMP_TYPE_WROT,
	}, {
		.compatible = "mediatek,mt8195-mdp-dl",
		.data = (void *)MDP_COMP_TYPE_DL_PATH,
	},
	{}
};

static int mdp_probe(struct platform_device *pdev)
{
	struct platform_device *mmsys_pdev;
	struct device *dev = &pdev->dev;
	struct device *mmsys_dev;
	struct mdp_dev *mdp;
	int ret = 0, i, id = 0;

	struct device_node *parent, *node;

////////////////////////////////////////////////////////////////////////////////////////
	parent = dev->parent->of_node;

 	mmsys_pdev = of_find_device_by_node(parent);
	mmsys_dev = &mmsys_pdev->dev;
	//mmsys_pdev: vdosys

////////////////////////////////////////////////////////////////////////////////////////

	mdp = devm_kzalloc(mmsys_dev, sizeof(*mdp), GFP_KERNEL);
	if (!mdp)
		return -ENOMEM;

 	mdp->pdev = mmsys_pdev;

	parent = dev->parent->of_node->parent;
	for_each_child_of_node(parent, node) {
		const struct of_device_id *of_id;
		struct mdp_comp		*mmsys = NULL;
		enum mdp_mmsys_type type;
		const struct mtk_mmsys_mdp_driver_data *mdp_data = NULL;
		int i = 0;

		of_id = of_match_node(mdp_mmsys_dt_ids, node);
		if (!of_id)
			continue;

		if (!of_device_is_available(node)) {
			dev_info(dev, "Skipping disabled component %pOF\n",
				 node);
			continue;
		}

		mdp_data = (struct mtk_mmsys_mdp_driver_data *)of_id->data;
		type = mdp_data->type;

		if(type == MDP_MMSYS_TYPE_VPPSYS0) {
			mmsys = &mdp->mmsys;

			for (i = 0; i < mdp_data->event_len; i++) {
				s32 event_id;

				if (of_property_read_u32_index(node,
							       "mediatek,gce-events",
							       i, &event_id)) {
					dev_err(dev, "can't parse gce-events property");

					return -ENODEV;
				}
				mdp->event[i] = (event_id < 0) ? -i : event_id;
				dev_info(dev, "Get event %s id:%d\n",
					 gce_event_names[mdp_data->event[i]], mdp->event[i]);
			}
		}
		if(type == MDP_MMSYS_TYPE_VPPSYS1)
			mmsys = &mdp->vppsys;
		if(type == MDP_MMSYS_TYPE_MUTEX0)
			mmsys = &mdp->mm_mutex;
		if(type == MDP_MMSYS_TYPE_MUTEX1)
			mmsys = &mdp->vpp_mutex;

		ret = mdp_mmsys_init(dev, mdp, node, mmsys);
		if (ret) {
			dev_info(dev, "%s mdp_mmsys_init fail\n",
				 of_id->compatible);
			goto err_return;
		}
	}

	/* Iterate over sibling MDP function blocks */
	for_each_child_of_node(parent, node) {
		const struct of_device_id *of_id;
		enum mdp_comp_type type;
		int id, alias_id;
		struct mdp_comp *comp;

		of_id = of_match_node(mdp_comp_dt_ids, node);
		if (!of_id)
			continue;

		if (!of_device_is_available(node)) {
			dev_info(dev, "Skipping disabled component %pOF\n",
				 node);
			continue;
		}

		type = (enum mdp_comp_type)of_id->data;
		id = mdp_comp_get_id(dev, node, type);
		if (id < 0) {
			dev_warn(dev, "Skipping unknown component %pOF\n",
				 node);
			continue;
		}

		ret = of_property_read_u32(node, "mediatek,mdp-id", &alias_id);
		if (ret) {
			dev_err(dev, "Failed to get mdp-id\n");
			break;
		}

		comp = devm_kzalloc(mmsys_dev, sizeof(*comp), GFP_KERNEL);
		if (!comp) {
			ret = -ENOMEM;
			goto err_return;
		}
		mdp->comp[id] = comp;

		ret = mdp_comp_init(dev, mdp, node, comp, id);
		if (ret)
			goto err_return;

		/* Assign VPPSYS base addr and subsys id */
		comp->aux_base = 0;
		comp->aux_subsys_id = 0;
		comp->vpp0_base = mdp->mmsys.reg_base;
		comp->vpp0_subsys_id = mdp->mmsys.subsys_id;
		comp->vpp1_base = mdp->vppsys.reg_base;
		comp->vpp1_subsys_id = mdp->vppsys.subsys_id;

		dev_info(dev, "%s type:%d alias:%d id:%d base:%#x regs:%p\n",
			 of_id->compatible, type, comp->alias_id, id,
			(u32)comp->reg_base, comp->regs);
	}

	mdp->job_wq = alloc_workqueue(MDP_MODULE_NAME, WQ_FREEZABLE, 0);
	if (!mdp->job_wq) {
		dev_err(dev, "Unable to create job workqueue\n");
		ret = -ENOMEM;
		goto err_return;
	}

	mdp->clock_wq = alloc_workqueue(MDP_MODULE_NAME "-clock", WQ_FREEZABLE,
					0);
	if (!mdp->clock_wq) {
		dev_err(dev, "Unable to create clock workqueue\n");
		ret = -ENOMEM;
		goto err_destroy_job_wq;
	}

	mutex_init(&mdp->vpu_lock);
	mutex_init(&mdp->m2m_lock);

	init_waitqueue_head(&mdp->callback_wq);
	ida_init(&mdp->mdp_ida);
	platform_set_drvdata(mmsys_pdev, mdp);

#ifdef MDP_DEBUG
	mdp_debug_init(mdp->pdev);
#endif

	dev_dbg(dev, "mdp-%d registered successfully\n", mdp->pdev->id);
	return 0;

err_destroy_job_wq:
	destroy_workqueue(mdp->job_wq);
err_return:
	dev_dbg(dev, "Errno %d\n", ret);

	return ret;
}

static int mdp_remove(struct platform_device *pdev)
{
	struct mdp_dev *mdp = platform_get_drvdata(pdev);

	mdp_m2m_device_unregister(mdp);
	v4l2_device_unregister(&mdp->v4l2_dev);

	scp_put(mdp->scp);

	destroy_workqueue(mdp->job_wq);
	destroy_workqueue(mdp->clock_wq);

	pm_runtime_disable(&pdev->dev);

	vb2_dma_contig_clear_max_seg_size(&pdev->dev);
	mdp_component_deinit(mdp);

#ifdef MDP_DEBUG
	mdp_debug_deinit();
#endif

	mdp_vpu_shared_mem_free(&mdp->vpu);

	dev_dbg(&pdev->dev, "%s driver unloaded\n", pdev->name);
	return 0;
}

static int __maybe_unused mdp_suspend(struct device *dev)
{
	struct mdp_dev *mdp = dev_get_drvdata(dev);
	int ret;

	atomic_set(&mdp->suspended, 1);

	if (atomic_read(&mdp->job_count)) {
		ret = wait_event_timeout(mdp->callback_wq,
					 !atomic_read(&mdp->job_count),
					 2 * HZ);
		if (ret == 0) {
			dev_err(dev,
				"%s:flushed cmdq task incomplete, count=%d\n",
				__func__, atomic_read(&mdp->job_count));
			return -EBUSY;
		}
	}

	return 0;
}

static int __maybe_unused mdp_resume(struct device *dev)
{
	struct mdp_dev *mdp = dev_get_drvdata(dev);

	atomic_set(&mdp->suspended, 0);

	return 0;
}

static const struct dev_pm_ops mdp_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mdp_suspend, mdp_resume)
};

static struct platform_driver mdp_driver3 = {
	.probe		= mdp_probe,
	.remove		= mdp_remove,
	.driver = {
		.name	= MDP_MODULE_NAME,
		.pm	= &mdp_pm_ops,
		//.of_match_table = mdp_of_ids,
	},
};
//module_platform_driver(mdp_driver3);


static struct platform_driver * const mtk_mdp_drivers[] = {
	&mdp_driver3,
	&mtk_mdp_rdma_driver,
};

static int __init mtk_mdp_init(void)
{
	return platform_register_drivers(mtk_mdp_drivers,
					 ARRAY_SIZE(mtk_mdp_drivers));
}

static void __exit mtk_mdp_exit(void)
{
	platform_unregister_drivers(mtk_mdp_drivers,
				    ARRAY_SIZE(mtk_mdp_drivers));
}

module_init(mtk_mdp_init);
module_exit(mtk_mdp_exit);


MODULE_AUTHOR("Ping-Hsun Wu <ping-hsun.wu@mediatek.com>");
MODULE_DESCRIPTION("Mediatek image processor 3 driver");
MODULE_LICENSE("GPL v2");

