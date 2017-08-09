/*
 * Rockchip driver for rkisp1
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
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <linux/of_platform.h>
#include <linux/pagemap.h>
#include <linux/platform_device.h>
#include <linux/platform_data/rkisp1-platform.h>
#include <linux/pm_runtime.h>
#include <linux/slab.h>
#include <media/v4l2-event.h>
#include "mipiphy.h"
#include "regs.h"
#include "rkisp1.h"

struct isp_clk_data {
	const char * const *clks;
	int size;
};

static int rkisp1_create_links(struct rkisp1_device *dev)
{
	int ret;
	unsigned int flags = 0;
	struct media_entity *source, *sink;

	/*
	* note: entities source pad link should be
	* established prior to sink pad link.
	* isp sink links shoud be established first.
	*/
	flags = MEDIA_LNK_FL_ENABLED | MEDIA_LNK_FL_IMMUTABLE;
	source = &dev->subdevs[RKISP1_SD_SENSOR]->entity;
	sink = &dev->subdevs[RKISP1_SD_PHY_CSI]->entity;
	ret = media_entity_create_link(source, 0,
				       sink, MIPIPHY_PAD_SINK, flags);
	if (ret < 0)
		return ret;

	source = &dev->subdevs[RKISP1_SD_PHY_CSI]->entity;
	sink = &dev->isp_sdev.sd.entity;
	ret = media_entity_create_link(source, MIPIPHY_PAD_SOURCE,
				       sink, RKISP1_ISP_PAD_SINK, flags);
	if (ret < 0)
		return ret;

	ret = media_entity_call(sink, link_setup,
				&sink->pads[RKISP1_ISP_PAD_SINK],
				&source->pads[MIPIPHY_PAD_SOURCE], flags);
	if (ret < 0 && ret != -ENOIOCTLCMD)
		return ret;

	/* create isp internal links */
	/* SP links */
	source = &dev->isp_sdev.sd.entity;
	sink = &dev->path_sdevs.sp_sdev.subdev.entity;
	ret = media_entity_create_link(source, RKISP1_ISP_PAD_SOURCE_PATH,
				       sink, 0, flags);
	if (ret < 0)
		return ret;

	source = &dev->path_sdevs.sp_sdev.subdev.entity;
	sink = &dev->strm_vdevs.sp_vdev.vnode.vdev.entity;
	ret = media_entity_create_link(source, 1, sink, 0, flags);
	if (ret < 0)
		return ret;

	/* MP links */
	source = &dev->isp_sdev.sd.entity;
	sink = &dev->path_sdevs.mp_sdev.subdev.entity;
	ret = media_entity_create_link(source, RKISP1_ISP_PAD_SOURCE_PATH,
				       sink, 0, flags);
	if (ret < 0)
		return ret;

	source = &dev->path_sdevs.mp_sdev.subdev.entity;
	sink = &dev->strm_vdevs.mp_vdev.vnode.vdev.entity;
	ret = media_entity_create_link(source, 1, sink, 0, flags);
	if (ret < 0)
		return ret;
	/* TODO: params links*/
	/* 3A stats links */
	source = &dev->isp_sdev.sd.entity;
	sink = &dev->stats_vdev.vnode.vdev.entity;
	return media_entity_create_link(source, RKISP1_ISP_PAD_SOURCE_STATS,
					sink, 0, flags);
}

static int subdev_notifier_complete(struct v4l2_async_notifier *notifier)
{
	struct rkisp1_device *dev;
	int ret;

	dev = container_of(notifier, struct rkisp1_device, notifier);

	mutex_lock(&dev->media_dev.graph_mutex);
	ret = rkisp1_create_links(dev);
	if (ret < 0)
		goto unlock;
	ret = v4l2_device_register_subdev_nodes(&dev->v4l2_dev);
	if (ret < 0)
		goto unlock;

	v4l2_info(&dev->v4l2_dev, "Async subdev notifier completed\n");

unlock:
	mutex_unlock(&dev->media_dev.graph_mutex);
	return ret;
}

static int subdev_notifier_bound(struct v4l2_async_notifier *notifier,
				 struct v4l2_subdev *subdev,
				 struct v4l2_async_subdev *asd)
{
	struct rkisp1_device *isp_dev;

	isp_dev = container_of(asd, struct rkisp1_device, asd);

	if (isp_dev->subdevs[RKISP1_SD_SENSOR]) {
		v4l2_err(subdev, "Only one sensor is supported now\n");
		return -EINVAL;
	}
	isp_dev->subdevs[RKISP1_SD_SENSOR] = subdev;
	subdev->grp_id = GRP_ID_SENSOR;
	isp_dev->num_sensors++;
	v4l2_info(subdev, "Async registered subdev\n");

	return 0;
}

static int isp_subdev_notifier(struct rkisp1_device *isp_dev,
			       struct device_node *parent)
{
	struct v4l2_async_notifier *notifier = &isp_dev->notifier;
	struct v4l2_async_subdev *asd = &isp_dev->asd;
	struct device *dev = isp_dev->dev;
	struct device_node *node, *remote = NULL;

	node = of_graph_get_next_endpoint(parent, NULL);
	if (!node) {
		dev_err(dev, "Can't find the sensor endpoint\n");
		return -EINVAL;
	}

	notifier->subdevs = devm_kzalloc(dev, sizeof(*notifier->subdevs),
					 GFP_KERNEL);
	if (!notifier->subdevs)
		return -ENOMEM;

	asd->match_type = V4L2_ASYNC_MATCH_FWNODE;
	remote = of_graph_get_remote_port_parent(node);
	asd->match.fwnode.fwnode = of_fwnode_handle(remote);
	of_node_put(node);
	if (!asd->match.fwnode.fwnode) {
		dev_err(dev, "Can't get remote endpoint parent\n");
		return -EINVAL;
	}
	notifier->subdevs[0] = asd;
	notifier->num_subdevs = 1;
	notifier->bound = subdev_notifier_bound;
	notifier->complete = subdev_notifier_complete;

	return v4l2_async_notifier_register(&isp_dev->v4l2_dev, notifier);
}

static int register_mipiphy_subdev(struct rkisp1_device *isp_dev)
{
	struct media_entity *me;
	struct v4l2_subdev *sd;
	struct device *dev = isp_dev->dev;
	struct platform_device *mipi_pdev;
	struct device_node *of_mipi;
	int ret;

	ret = of_platform_populate(dev->of_node, NULL, NULL, dev);
	if (ret < 0) {
		dev_err(dev, "Failed to populate child mipiphy(%d)\n", ret);
		return ret;
	}

	of_mipi = of_get_next_available_child(dev->of_node, NULL);
	if (!of_mipi) {
		dev_err(dev, "Failed to get mipiphy node\n");
		return -EINVAL;
	}
	mipi_pdev = of_find_device_by_node(of_mipi);
	if (!mipi_pdev) {
		dev_err(dev, "Failed to get mipiphy device\n");
		ret = -EINVAL;
		goto err_put_node;
	}

	me = platform_get_drvdata(mipi_pdev);
	if (!me) {
		dev_err(dev, "Defer for mipiphy device is not probed\n");
		ret = -EPROBE_DEFER;
		goto err_put_node;
	}

	sd = media_entity_to_v4l2_subdev(me);
	ret = v4l2_device_register_subdev(&isp_dev->v4l2_dev, sd);
	if (ret < 0) {
		v4l2_err(&isp_dev->v4l2_dev, "Failed to register phy subdev\n");
		goto err_put_node;
	}

	isp_dev->subdevs[RKISP1_SD_PHY_CSI] = sd;
	sd->grp_id = GRP_ID_MIPIPHY;

	ret = isp_subdev_notifier(isp_dev, of_mipi);
	if (ret < 0) {
		v4l2_err(&isp_dev->v4l2_dev,
			 "Failed to register subdev notifier(%d)\n", ret);
		goto err_unreg_v4l2_subdev;
	}
	of_node_put(of_mipi);

	return 0;
err_unreg_v4l2_subdev:
	v4l2_device_unregister_subdev(sd);
err_put_node:
	of_node_put(of_mipi);
	isp_dev->subdevs[RKISP1_SD_PHY_CSI] = NULL;
	return ret;
}

/*TODO: maybe renamed*/
static int rkisp1_register_platform_subdevs(struct rkisp1_device *dev)
{
	int ret;

	/* register isp v4l2 subdev */
	ret = register_cifisp_isp_subdev(dev, &dev->v4l2_dev);
	if (ret < 0)
		return ret;
pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	ret = rkisp1_register_stream_subdevs(dev);
	if (ret < 0)
		goto err_unreg_isp_subdev;
pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	/* register 3A stats vdev */
	ret = rkisp1_register_stats_vdev(&dev->stats_vdev, &dev->v4l2_dev,
					 dev->config.base_addr);
	if (ret < 0)
		goto err_unreg_stream_subdev;
pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	/* register mipi dev */
	ret = register_mipiphy_subdev(dev);
	if (ret < 0)
		goto err_unreg_stats_dev;
pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	return 0;
err_unreg_stats_dev:
	rkisp1_unregister_stats_vdev(&dev->stats_vdev);
err_unreg_stream_subdev:
	rkisp1_unregister_stream_subdevs(dev);
err_unreg_isp_subdev:
	unregister_cifisp_isp_subdev(dev);
	return ret;
}

static void unregister_sensor_subdevs(struct rkisp1_device *dev)
{

}

static void unregister_mipiphy_subdev(struct rkisp1_device *dev)
{

}

static const char * const rk3399_isp_clks[] = {
	"clk-isp",
	"aclk-isp-noc",
	"aclk-isp-wrapper",
	"hclk-isp-noc",
	"hclk-isp-wrapper",
};

static const char * const rk3288_isp_clks[] = {
	"clk-isp",
	"hclk_isp",
	"sclk_isp",
	"sclk_isp_jpe",
	"mipi_csi",
	"pclk_isp_in",
	"sclk_mipidsi_24m",
};

const struct isp_clk_data rk3288_isp_clk_data = {
	.clks = rk3288_isp_clks,
	.size = ARRAY_SIZE(rk3288_isp_clks),
};

const struct isp_clk_data rk3399_isp_clk_data = {
	.clks = rk3399_isp_clks,
	.size = ARRAY_SIZE(rk3399_isp_clks),
};

static const struct of_device_id rkisp1_plat_of_match[] = {
	{
		.compatible = "rockchip,rk3288-cif-isp",
		.data = &rk3288_isp_clk_data,
	}, {
		.compatible = "rockchip,rk3399-cif-isp",
		.data = &rk3399_isp_clk_data,
	},
	{},
};

static irqreturn_t rkisp1_irq_handler(int irq, void *cntxt)
{
	struct device *dev = cntxt;
	struct rkisp1_device *rkisp1_dev = dev_get_drvdata(dev);
	unsigned int mis_val;

	if (irq != rkisp1_dev->irq)
		return IRQ_NONE;

	mis_val = readl(rkisp1_dev->base_addr + CIF_ISP_MIS);
	if (mis_val) {
		rkisp1_isp_isr(mis_val, rkisp1_dev);
		return IRQ_HANDLED;
	}

	mis_val = readl(rkisp1_dev->base_addr + CIF_MIPI_MIS);
	if (mis_val) {
		rkisp1_mipi_isr(mis_val, rkisp1_dev);
		return IRQ_HANDLED;
	}

	mis_val = readl(rkisp1_dev->base_addr + CIF_MI_MIS);
	if (mis_val) {
		rkisp1_mi_isr(mis_val, rkisp1_dev);
		return IRQ_HANDLED;
	}

	return IRQ_NONE;
}

void rkisp1_disable_sys_clk(struct rkisp1_device *rkisp1_dev)
{
	struct clk *clk;
	int i;
pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	for (i = RKISP1_MAX_BUS_CLK - 1; i >= 0; i--) {
		clk = rkisp1_dev->clks[i];

		if (IS_ERR(clk))
			continue;
		clk_disable_unprepare(clk);
	}
}

int rkisp1_enable_sys_clk(struct rkisp1_device *rkisp1_dev)
{
	struct clk *clk;
	int i, ret = -EINVAL;
pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	for (i = 0; i < RKISP1_MAX_BUS_CLK; i++) {
		clk = rkisp1_dev->clks[i];
		if (IS_ERR(clk))
			return 0;

		ret = clk_prepare_enable(clk);
		if (ret < 0)
			goto err;

	}
	return 0;
err:
	while (i--)
		clk_disable_unprepare(rkisp1_dev->clks[i]);
	return ret;
}

void rkisp1_v4l2_event(struct rkisp1_device *dev, __u32 frame_sequence)
{
	struct v4l2_event ev = {
		.type = V4L2_EVENT_FRAME_SYNC,
		.u.frame_sync.frame_sequence = frame_sequence,
	};

	v4l2_event_queue(&dev->strm_vdevs.sp_vdev.vnode.vdev, &ev);
}

static int rkisp1_plat_probe(struct platform_device *pdev)
{
	const struct of_device_id *match;
	struct device_node *node = pdev->dev.of_node;
	struct device *dev = &pdev->dev;
	struct v4l2_device *v4l2_dev;
	struct rkisp1_device *isp_dev;
	struct isp_clk_data *clk_data;
	struct resource *res;
	int i, ret, irq;
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	match = of_match_node(rkisp1_plat_of_match, node);
	isp_dev = devm_kzalloc(dev, sizeof(*isp_dev), GFP_KERNEL);
	if (!isp_dev)
		return -ENOMEM;
	isp_dev->sof_event = rkisp1_v4l2_event;
	dev_set_drvdata(dev, isp_dev);
	isp_dev->dev = dev;
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	isp_dev->base_addr = devm_ioremap_resource(dev, res);
	if (IS_ERR(isp_dev->base_addr))
		return PTR_ERR(isp_dev->base_addr);
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	isp_dev->config.base_addr = isp_dev->base_addr;
	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	ret = devm_request_threaded_irq(dev, irq, rkisp1_irq_handler,
					NULL, 0, dev_driver_string(dev), dev);
	if (ret < 0) {
		dev_err(dev, "request irq failed: %d\n", ret);
		return ret;
	}
	isp_dev->irq = irq;
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	clk_data = (struct isp_clk_data *)match->data;
	for (i = 0; i < clk_data->size; i++) {
		struct clk *clk = devm_clk_get(dev, clk_data->clks[i]);

		if (IS_ERR(clk)) {
			dev_err(dev, "failed to get %s\n", clk_data->clks[i]);
			return PTR_ERR(clk);
		}
		isp_dev->clks[i] = clk;
	}
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	isp_dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_DISABLED;
	isp_dev->strm_vdevs.sp_vdev.id = RKISP1_STREAM_SP;
	isp_dev->strm_vdevs.sp_vdev.ispdev = isp_dev;
	isp_dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_DISABLED;
	isp_dev->strm_vdevs.mp_vdev.id = RKISP1_STREAM_MP;
	isp_dev->strm_vdevs.mp_vdev.ispdev = isp_dev;
	isp_dev->strm_vdevs.mi_config.async_updt = 0;
	init_waitqueue_head(&isp_dev->strm_vdevs.sp_vdev.done);
	init_waitqueue_head(&isp_dev->strm_vdevs.mp_vdev.done);
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	rkisp1_stream_init(&isp_dev->strm_vdevs.sp_vdev, RKISP1_STREAM_SP);
	rkisp1_stream_init(&isp_dev->strm_vdevs.mp_vdev, RKISP1_STREAM_MP);
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	spin_lock_init(&isp_dev->strm_vdevs.vbq_lock);
	spin_lock_init(&isp_dev->writel_verify_lock);
	strlcpy(isp_dev->media_dev.model, "rkisp1",
		sizeof(isp_dev->media_dev.model));
	isp_dev->media_dev.dev = &pdev->dev;
	v4l2_dev = &isp_dev->v4l2_dev;
	v4l2_dev->mdev = &isp_dev->media_dev;
	strlcpy(v4l2_dev->name, "rkisp1", sizeof(v4l2_dev->name));
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	/* 2.  register v4l2 dev, register media dev */
	ret = v4l2_device_register(isp_dev->dev, &isp_dev->v4l2_dev);
	if (ret < 0) {
		pr_err("Failed to register v4l2 device\n");
		return ret;
	}
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	ret = media_device_register(&isp_dev->media_dev);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "Failed to register media device: %d\n",
			 ret);
		goto err_unreg_v4l2_dev;
	}
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	isp_dev->num_sensors = 0;

	/* 3.  create & register platefom subdev (from of_node) */
	ret = rkisp1_register_platform_subdevs(isp_dev);
	if (ret < 0)
		goto err_unreg_media_dev;
	pr_err("%s:%d\n", __FUNCTION__, __LINE__);
	pm_runtime_enable(&pdev->dev);
	return 0;

err_unreg_media_dev:
	media_device_unregister(&isp_dev->media_dev);
err_unreg_v4l2_dev:
	v4l2_device_unregister(&isp_dev->v4l2_dev);
	return ret;
}

static int rkisp1_plat_remove(struct platform_device *pdev)
{
	struct rkisp1_device *isp_dev = platform_get_drvdata(pdev);

	rkisp1_stream_release(&isp_dev->strm_vdevs.sp_vdev);
	rkisp1_stream_release(&isp_dev->strm_vdevs.mp_vdev);
	unregister_sensor_subdevs(isp_dev);
	unregister_mipiphy_subdev(isp_dev);
	rkisp1_unregister_stats_vdev(&isp_dev->stats_vdev);
	rkisp1_unregister_stream_subdevs(isp_dev);
	unregister_cifisp_isp_subdev(isp_dev);
	media_device_unregister(&isp_dev->media_dev);
	v4l2_device_unregister(&isp_dev->v4l2_dev);
	return 0;
}

static int rkisp1_pm_suspend(struct device *dev)
{
	struct rkisp1_device *isp_dev = dev_get_drvdata(dev);
	struct rkisp1_stream_vdevs *strm = &isp_dev->strm_vdevs;
	int ret = 0;

	if (pm_runtime_suspended(isp_dev->dev))
		return 0;

	strm->sp_vdev.saved_state = strm->sp_vdev.state;
	strm->mp_vdev.saved_state = strm->mp_vdev.state;
	ret = rkisp1_streamoff(&strm->sp_vdev);
	if (ret < 0)
		return ret;
	ret = rkisp1_streamoff(&strm->mp_vdev);
	if (ret < 0)
		return ret;

	return pinctrl_pm_select_sleep_state(dev);
}

static int rkisp1_pm_resume(struct device *dev)
{
	struct rkisp1_device *isp_dev = dev_get_drvdata(dev);
	struct rkisp1_stream *mp_vdev = &isp_dev->strm_vdevs.mp_vdev;
	struct rkisp1_stream *sp_vdev = &isp_dev->strm_vdevs.sp_vdev;
	int ret = 0;

	if (isp_dev->num_sensors == 0) {
		v4l2_err(&isp_dev->v4l2_dev, "no sensor\n");
		return -EINVAL;
	}

	ret = pinctrl_pm_select_default_state(dev);
	if (ret < 0)
		return ret;

	if ((sp_vdev->saved_state == RKISP1_STATE_READY) ||
	    (sp_vdev->saved_state == RKISP1_STATE_STREAMING)) {
		sp_vdev->updt_cfg = true;
		sp_vdev->state = RKISP1_STATE_READY;
		if (sp_vdev->saved_state == RKISP1_STATE_STREAMING)
			ret = rkisp1_streamon(sp_vdev);
	}
	if ((mp_vdev->saved_state == RKISP1_STATE_READY) ||
	    (mp_vdev->saved_state == RKISP1_STATE_STREAMING)) {
		mp_vdev->updt_cfg = true;
		mp_vdev->state = RKISP1_STATE_READY;
		if (mp_vdev->saved_state == RKISP1_STATE_STREAMING)
			ret = rkisp1_streamon(mp_vdev);
	}

	return ret;
}

static int rkisp1_runtime_suspend(struct device *dev)
{
	struct rkisp1_device *isp_dev = dev_get_drvdata(dev);

	rkisp1_disable_sys_clk(isp_dev);
	return 0;
}

static int rkisp1_runtime_resume(struct device *dev)
{
	struct rkisp1_device *isp_dev = dev_get_drvdata(dev);

	return rkisp1_enable_sys_clk(isp_dev);
}

static const struct dev_pm_ops rkisp1_plat_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(rkisp1_pm_suspend, rkisp1_pm_resume)
	SET_RUNTIME_PM_OPS(rkisp1_runtime_suspend, rkisp1_runtime_resume, NULL)
};

static struct platform_driver rkisp1_plat_drv = {
	.driver = {
		   .name = DRIVER_NAME,
		   .of_match_table = of_match_ptr(rkisp1_plat_of_match),
		   .pm = &rkisp1_plat_pm_ops,
	},
	.probe = rkisp1_plat_probe,
	.remove = rkisp1_plat_remove,
};

module_platform_driver(rkisp1_plat_drv);

MODULE_DESCRIPTION("Rockchip ISP1 platform driver");
MODULE_LICENSE("GPL");
