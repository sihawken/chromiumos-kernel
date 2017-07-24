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

#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <linux/of_platform.h>
#include <linux/pagemap.h>
#include <linux/pm_runtime.h>
#include <linux/slab.h>

#include "cif_isp10.h"
#include "cif_isp10_mipiphy.h"
#include "cif_isp10_regs.h"
#include "cif_isp10_version.h"

static unsigned int cif_isp10_v4l2_dev_cnt;

/*
 * pipeline management
 */

static int __isp_pipeline_prepare(struct cif_isp10_pipeline *p,
				  struct media_entity *me)
{
	struct v4l2_subdev *sd;
	struct v4l2_subdev *sensor = NULL;
	int i;

	memset(p->subdevs, 0, sizeof(p->subdevs));

	while (1) {
		struct media_pad *pad = NULL;

		/* Find remote source pad */
		for (i = 0; i < me->num_pads; i++) {
			struct media_pad *spad = &me->pads[i];
			if (!(spad->flags & MEDIA_PAD_FL_SINK))
				continue;
			pad = media_entity_remote_pad(spad);
			if (pad)
				break;
		}

		if (pad == NULL ||
		    media_entity_type(pad->entity) != MEDIA_ENT_T_V4L2_SUBDEV)
			break;
		sd = media_entity_to_v4l2_subdev(pad->entity);
		cif_isp10_pltfrm_pr_dbg(NULL, "%d, %s\n", __LINE__, sd->name);
		switch (sd->grp_id) {
		case GRP_ID_SENSOR:
			sensor = sd;
			p->subdevs[IDX_SENSOR] = sd;
			break;
		case GRP_ID_MIPIPHY:
			p->subdevs[IDX_MIPIPHY] = sd;
			break;
		case GRP_ID_ISP:
			p->subdevs[IDX_ISP] = sd;
			break;
		case GRP_ID_ISP_MP:
		case GRP_ID_ISP_SP:
			p->subdevs[IDX_ISP_PATH] = sd;
			break;
		default:
			break;
		}
		me = &sd->entity;
		if (me->num_pads == 1)
			break;
	}
	return 0;
}

static int __subdev_set_power(struct v4l2_subdev *sd, int on)
{
	int *use_count;
	int ret;

	cif_isp10_pltfrm_pr_dbg(NULL, "%d: name %s,on %d\n",
				__LINE__, sd->name, on);

	if (sd == NULL)
		return -ENXIO;

	use_count = &sd->entity.use_count;
	if (on && (*use_count)++ > 0)
		return 0;
	else if (!on && (*use_count == 0 || --(*use_count) > 0))
		return 0;
	ret = v4l2_subdev_call(sd, core, s_power, on);

	return ret != -ENOIOCTLCMD ? ret : 0;
}

static int isp_pipeline_s_power(struct cif_isp10_pipeline *p, bool on)
{
	static const u8 seq[2][IDX_MAX] = {
		{ IDX_ISP_PATH, IDX_ISP, IDX_SENSOR, IDX_MIPIPHY },
		{ IDX_ISP_PATH, IDX_ISP, IDX_SENSOR, IDX_MIPIPHY },
	};
	int i, ret = 0;

	cif_isp10_pltfrm_pr_dbg(NULL, "%d: %s\n", __LINE__,
				p->subdevs[IDX_ISP_PATH]->name);

	if (p->subdevs[IDX_SENSOR] == NULL)
		return -ENXIO;

	for (i = 0; i < IDX_MAX; i++) {
		unsigned int idx = seq[on][i];

		ret = __subdev_set_power(p->subdevs[idx], on);
		if (ret < 0 && ret != -ENXIO)
			goto error;
	}

	cif_isp10_pltfrm_pr_dbg(NULL, "%d sucess !\n", __LINE__);
	return 0;
error:
	for (; i >= 0; i--) {
		unsigned int idx = seq[on][i];
		__subdev_set_power(p->subdevs[idx], !on);
	}
	return ret;
}

int isp_pipeline_open(struct cif_isp10_pipeline *p, struct media_entity *me,
		      bool prepare)
{
	int ret;
	struct v4l2_subdev *sd;

	cif_isp10_pltfrm_pr_dbg(NULL, "%d\n", __LINE__);

	if (WARN_ON(p == NULL || me == NULL))
		return -EINVAL;

	if (prepare)
		__isp_pipeline_prepare(p, me);

	sd = p->subdevs[IDX_SENSOR];
	if (sd == NULL)
		return -EINVAL;

	ret = isp_pipeline_s_power(p, 1);
	if (!ret)
		return 0;

	cif_isp10_pltfrm_pr_dbg(NULL, "%d\n", __LINE__);
	return ret;
}

int isp_pipeline_close(struct cif_isp10_pipeline *p)
{
	int ret;

	ret = isp_pipeline_s_power(p, 0);

	return ret == -ENXIO ? 0 : ret;
}

int isp_pipeline_set_stream(struct cif_isp10_pipeline *p, bool on)
{
	static const u8 seq[2][IDX_MAX] = {
		{ IDX_MIPIPHY, IDX_SENSOR, IDX_ISP, IDX_ISP_PATH },
		{ IDX_ISP, IDX_ISP_PATH, IDX_MIPIPHY, IDX_SENSOR },
	};
	int i, ret = 0;

	cif_isp10_pltfrm_pr_dbg(NULL, "%d\n", __LINE__);
	if (p->subdevs[IDX_SENSOR] == NULL)
		return -ENODEV;

	for (i = 0; i < IDX_MAX; i++) {
		unsigned int idx = seq[on][i];

		ret = v4l2_subdev_call(p->subdevs[idx], video, s_stream, on);

		if (ret < 0 && ret != -ENOIOCTLCMD && ret != -ENODEV)
			goto error;
	}
	cif_isp10_pltfrm_pr_dbg(NULL, "%d\n", __LINE__);
	return 0;
error:
	for (; i >= 0; i--) {
		unsigned int idx = seq[on][i];
		v4l2_subdev_call(p->subdevs[idx], video, s_stream, !on);
	}
	return ret;
}

static int cif_isp10_create_links(struct rkisp1_device *dev)
{
	int ret;
	unsigned int flags = 0;
	struct media_entity *source, *sink;

	//note: entities source pad link should be established prior to sink pad link.
	//isp sink links shoud be established first.
	flags = MEDIA_LNK_FL_ENABLED | MEDIA_LNK_FL_IMMUTABLE;

	//TODO: create sensor->mipiphy links
	source = &dev->subdevs[RKISP1_SD_SENSOR]->entity;
	sink = &dev->subdevs[RKISP1_SD_PHY_CSI]->entity;
	ret = media_entity_create_link(source, 0,	//TODO(zsq) Find the source pad
				       sink, MIPIPHY_PAD_SINK, flags);
	if (ret)
		return ret;
	//TODO: create sensor->isp links
	//TODO: create mipiphy->isp links
	source = &dev->subdevs[RKISP1_SD_PHY_CSI]->entity;
	sink = &dev->isp_sdev.isp_sub_dev.entity;
	ret = media_entity_create_link(source, MIPIPHY_PAD_SOURCE,
				       sink, RKISP1_ISP_PAD_SINK, flags);
	if (ret)
		return ret;

	ret = media_entity_call(sink, link_setup,
				&sink->pads[RKISP1_ISP_PAD_SINK],
				&source->pads[MIPIPHY_PAD_SOURCE], flags);
	if (ret < 0 && ret != -ENOIOCTLCMD)
		return ret;

	//create isp internal links

	//SP links
	source = &dev->isp_sdev.isp_sub_dev.entity;
	sink = &dev->path_sdevs.sp_sdev.subdev.entity;
	ret = media_entity_create_link(source, RKISP1_ISP_PAD_SOURCE_PATH,
				       sink, 0, flags);
	if (ret)
		return ret;

	source = &dev->path_sdevs.sp_sdev.subdev.entity;
	sink = &dev->strm_vdevs.sp_vdev.vnode.vdev.entity;
	ret = media_entity_create_link(source, 1, sink, 0, flags);
	if (ret)
		return ret;

	//MP links
	source = &dev->isp_sdev.isp_sub_dev.entity;
	sink = &dev->path_sdevs.mp_sdev.subdev.entity;
	ret = media_entity_create_link(source, RKISP1_ISP_PAD_SOURCE_PATH,
				       sink, 0, flags);
	if (ret)
		return ret;

	source = &dev->path_sdevs.mp_sdev.subdev.entity;
	sink = &dev->strm_vdevs.mp_vdev.vnode.vdev.entity;
	ret = media_entity_create_link(source, 1, sink, 0, flags);
	if (ret)
		return ret;

	//3A stats links
	source = &dev->isp_sdev.isp_sub_dev.entity;
	sink = &dev->isp_sdev.isp_dev.vnode.vdev.entity;;
	ret = media_entity_create_link(source, RKISP1_ISP_PAD_SOURCE_STATS,
				       sink, 0, flags);
	return ret;
}

static int subdev_notifier_complete(struct v4l2_async_notifier *notifier)
{
	struct rkisp1_device *dev;
	int ret;

	dev = container_of(notifier, struct rkisp1_device, notifier);

	mutex_lock(&dev->media_dev.graph_mutex);
	// create links first ?
	ret = cif_isp10_create_links(dev);
	if (ret < 0)
		goto unlock;
	ret = v4l2_device_register_subdev_nodes(&dev->v4l2_dev);
	if (ret)
		goto unlock;

	v4l2_info(&dev->v4l2_dev, "Async subdev notifier completed\n");

unlock:
	mutex_unlock(&dev->media_dev.graph_mutex);
	//TODO(zsq): free links

	return ret;
}

static int subdev_notifier_bound(struct v4l2_async_notifier *notifier,
				 struct v4l2_subdev *subdev,
				 struct v4l2_async_subdev *asd)
{
	struct rkisp1_device *isp_dev;

	isp_dev = container_of(asd, struct rkisp1_device, asd);

	/* TODO: Assuming remote sensor is a media entity */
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

	//TODO use v4l2_of_parse_endpoint()
	node = of_graph_get_next_endpoint(parent, NULL);
	if (!node) {
		dev_err(dev, "Can't find the sensor endpoint\n");
		return -EINVAL;
	}

	/* Now only one external subdev supported */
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

//TODO(zsq): for rk3288 isp, two mipiphy can switch on-the-fly
static int register_mipiphy_subdev(struct rkisp1_device *isp_dev)
{
	struct media_entity *me;
	struct v4l2_subdev *sd;
	struct device *dev = isp_dev->dev;
	struct platform_device *mipi_pdev;
	struct device_node *of_mipi;
	int ret;

	ret = of_platform_populate(dev->of_node, NULL, NULL, dev);
	if (ret) {
		dev_err(dev, "Failed to populate child mipiphy(%d)\n", ret);
		return ret;
	}

	of_mipi = of_get_next_available_child(dev->of_node, NULL);
	if (!of_mipi) {
		dev_err(dev, "Mipiphy as child node is expected\n");
		return -EINVAL;
	}
	mipi_pdev = of_find_device_by_node(of_mipi);
	if (!mipi_pdev) {
		dev_err(dev, "Defer for mipiphy device is not ready\n");
		ret = -EPROBE_DEFER;
		goto of_put;
	}

	me = platform_get_drvdata(mipi_pdev);
	BUG_ON(!me);
	sd = media_entity_to_v4l2_subdev(me);
	ret = v4l2_device_register_subdev(&isp_dev->v4l2_dev, sd);
	if (ret) {
		v4l2_err(&isp_dev->v4l2_dev, "Failed to register phy subdev\n");
		goto of_put;
	}

	isp_dev->subdevs[RKISP1_SD_PHY_CSI] = sd;
	sd->grp_id = GRP_ID_MIPIPHY;

	ret = isp_subdev_notifier(isp_dev, of_mipi);
	if (ret) {
		v4l2_err(sd, "Failed to register subdev notifier(%d)\n", ret);
		goto unregister_sd;
	}
	of_node_put(of_mipi);

	return 0;

unregister_sd:
	v4l2_device_unregister_subdev(sd);
of_put:
	of_node_put(of_mipi);

	isp_dev->subdevs[RKISP1_SD_PHY_CSI] = NULL;

	return ret;
}

static inline struct rkisp1_device *isp_to_rkisp1_device(struct
							       cif_isp10_isp_dev
							       *isp_dev)
{
	const struct rkisp1_isp_subdev *isp_sdev =
	    container_of(isp_dev, struct rkisp1_isp_subdev, isp_dev);
	struct rkisp1_device *cif_dev =
	    container_of(isp_sdev, struct rkisp1_device, isp_sdev);

	return cif_dev;
}

static int register_stream_subdevs(struct rkisp1_device *dev)
{
	int ret;

	ret = register_stream_subdev(&dev->path_sdevs.mp_sdev.subdev,
				     &dev->v4l2_dev);
	if (ret)
		return ret;
	ret = cif_isp10_register_videodev(dev, RKISP1_STREAM_MP);
	if (ret < 0)
		goto e_r_mp_subdev;

	ret = register_stream_subdev(&dev->path_sdevs.sp_sdev.subdev,
				     &dev->v4l2_dev);
	if (ret < 0)
		goto e_r_mp_vdev;

	ret = cif_isp10_register_videodev(dev, RKISP1_STREAM_SP);
	if (ret < 0)
		goto e_r_sp_subdev;

	return 0;

e_r_sp_subdev:
	unregister_stream_subdev(&dev->path_sdevs.sp_sdev.subdev);
e_r_mp_vdev:
	cif_isp10_unregister_videodev(dev, RKISP1_STREAM_MP);
e_r_mp_subdev:
	unregister_stream_subdev(&dev->path_sdevs.mp_sdev.subdev);
	return ret;
}

static void unregister_stream_subdevs(struct rkisp1_device *dev)
{
	unregister_stream_subdev(&dev->path_sdevs.mp_sdev.subdev);
	cif_isp10_unregister_videodev(dev, RKISP1_STREAM_MP);
	unregister_stream_subdev(&dev->path_sdevs.sp_sdev.subdev);
	cif_isp10_unregister_videodev(dev, RKISP1_STREAM_SP);
}

static int register_platform_subdevs(struct rkisp1_device *dev)
{
	int ret;
	struct cif_isp10_isp_dev *isp_dev = &dev->isp_sdev.isp_dev;

	//register isp v4l2 subdev
	ret = register_cifisp_isp_subdev(dev, &dev->v4l2_dev);
	if (ret)
		goto err;
	ret = register_stream_subdevs(dev);
	if (ret)
		goto err_isp_subdev;
	// register  ISP(3A stats)dev
	ret = register_cifisp_device(isp_dev,
				     &isp_dev->vnode.vdev,
				     &dev->v4l2_dev, dev->config.base_addr);
	if (ret)
		goto err_stream_subdevs;
	// register mipi dev
	ret = register_mipiphy_subdev(dev);
	if (ret)
		goto err_isp_device;
	return 0;
err_isp_device:
	unregister_cifisp_device(&isp_dev->vnode.vdev);
err_stream_subdevs:
	unregister_stream_subdevs(dev);
err_isp_subdev:
	unregister_cifisp_isp_subdev(dev);
err:
	return ret;
}

static void unregister_sensor_subdevs(struct rkisp1_device *dev)
{
//TODO: subdev and entity
}

static void unregister_mipiphy_subdev(struct rkisp1_device *dev)
{
	//TODO
}

static void unregister_platform_subdevs(struct rkisp1_device *dev)
{
	struct video_device *vdev_cifisp = &dev->isp_sdev.isp_dev.vnode.vdev;

	unregister_mipiphy_subdev(dev);
	if (vdev_cifisp)
		unregister_cifisp_device(vdev_cifisp);
	unregister_stream_subdevs(dev);
	unregister_cifisp_isp_subdev(dev);
}

//TODO(zsq): add soc private data (rk3288 vs rk3399)
static const struct of_device_id cif_isp10_v4l2_of_match[] = {
	{.compatible = "rockchip,rk3288-cif-isp"},
	{.compatible = "rockchip,rk3399-cif-isp"},
	{},
};

static int cif_isp10_register_isrs(struct rkisp1_device *dev)
{
	int ret = 0;

	ret = cif_isp10_pltfrm_irq_register_isr(dev->dev,
						CIF_ISP_MIS, cif_isp10_isp_isr,
						dev);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_warn(dev->dev,
					 "unable to register ISP ISR, some processing errors may go unnoticed\n");
		return ret;
	}

	ret = cif_isp10_pltfrm_irq_register_isr(dev->dev,
						CIF_MIPI_MIS,
						cif_isp10_mipi_isr, dev);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_warn(dev->dev,
					 "unable to register MIPI ISR, MIPI errors may go unnoticed\n");
		return ret;
	}

	ret = cif_isp10_pltfrm_irq_register_isr(dev->dev,
						CIF_MI_MIS,
						cif_isp10_mi_isr, dev);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(dev->dev,
					"unable to register MI ISR, aborting\n");
		return ret;
	}

	return 0;
}

static struct rkisp1_device *cif_isp10_create(struct device *pdev,
						 void (*sof_event) (struct
								    rkisp1_device
								    * dev,
								    __u32
								    frame_sequence))
{
	int ret;
	struct rkisp1_device *dev;

	cif_isp10_pltfrm_pr_dbg(NULL, "\n");

	/* Allocate needed structures */
	dev = kzalloc(sizeof(*dev), GFP_KERNEL);
	if (!dev) {
		cif_isp10_pltfrm_pr_err(dev->dev, "memory allocation failed\n");
		return NULL;
	}
	dev->sof_event = sof_event;

	ret = cif_isp10_pltfrm_dev_init(dev, &pdev, &dev->config.base_addr);
	if (ret < 0)
		goto err;

	cif_isp10_pltfrm_soc_init(dev);

	ret = cif_isp10_register_isrs(dev);
	if (ret < 0)
		goto err;

	dev->pm_state = RKISP1_PM_STATE_OFF;
	dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_DISABLED;
	dev->strm_vdevs.sp_vdev.id = RKISP1_STREAM_SP;
	dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_DISABLED;
	dev->strm_vdevs.mp_vdev.id = RKISP1_STREAM_MP;
	dev->strm_vdevs.mi_config.async_updt = 0;
	cif_isp10_pltfrm_event_init(dev->dev, &dev->strm_vdevs.sp_vdev.done);
	cif_isp10_pltfrm_event_init(dev->dev, &dev->strm_vdevs.mp_vdev.done);

	cif_isp10_stream_init(dev, RKISP1_ALL_STREAMS);

	/* TBD: clean this up */
	cif_isp10_init_video_output_formats();

	return dev;
err:
	cif_isp10_pltfrm_pr_err(NULL, "failed with error %d\n", ret);
	kfree(dev);
	return ERR_PTR(ret);
}

static void cif_isp10_destroy(struct rkisp1_device *dev)
{
	cif_isp10_pltfrm_pr_dbg(NULL, "\n");
	kfree(dev);
}

static int cif_isp10_v4l2_drv_probe(struct platform_device *pdev)
{
	const struct of_device_id *match;
	struct device_node *node = pdev->dev.of_node;
	struct rkisp1_device *dev = NULL;
	struct v4l2_device *v4l2_dev;
	int ret;

	cif_isp10_pltfrm_pr_info(NULL, "probing...\n");

	match = of_match_node(cif_isp10_v4l2_of_match, node);
	dev = cif_isp10_create(&pdev->dev, cif_isp10_v4l2_event);
	if (IS_ERR_OR_NULL(dev))
		return dev ? PTR_ERR(dev) : -ENOMEM;

	dev->dev_id = cif_isp10_v4l2_dev_cnt;
	dev->isp_sdev.isp_dev.dev_id = &dev->dev_id;
	spin_lock_init(&dev->strm_vdevs.vbq_lock);
	spin_lock_init(&iowrite32_verify_lock);

	// 1.  init v4l rkisp1_device->v4l2_dev->mdev, notify
	//      init v4l rkisp1_device->media_dev
	strlcpy(dev->media_dev.model, "ROCKCHIP ISP",
		sizeof(dev->media_dev.model));
	//dev->media_dev.link_notify = cif_isp10_v4l2_md_link_notify;
	dev->media_dev.dev = &pdev->dev;

	v4l2_dev = &dev->v4l2_dev;
	v4l2_dev->mdev = &dev->media_dev;
	//TODO: set v4l2 dev notify, maybe not neccesary.
	v4l2_dev->notify = NULL;
	strlcpy(v4l2_dev->name, "rk-isp10", sizeof(v4l2_dev->name));

	// 2.  register v4l2 dev, register media dev
	ret = v4l2_device_register(dev->dev, &dev->v4l2_dev);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(NULL,
					"V4L2 device registration failed\n");
		goto err_destroy_dev;
	}

	ret = media_device_register(&dev->media_dev);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "Failed to register media device: %d\n",
			 ret);
		goto err_unreg_v4l2_dev;
	}

	dev->num_sensors = 0;

	// 3.  create & register platefom subdev (from of_node)
	ret = register_platform_subdevs(dev);
	if (ret)
		goto err_unreg_media_dev;

	pm_runtime_enable(&pdev->dev);
	cif_isp10_v4l2_dev_cnt++;

	return 0;

err_unreg_media_dev:
	media_device_unregister(&dev->media_dev);
err_unreg_v4l2_dev:
	v4l2_device_unregister(&dev->v4l2_dev);
err_destroy_dev:
	cif_isp10_destroy(dev);
	return ret;
}

/* ======================================================================== */

static int cif_isp10_v4l2_drv_remove(struct platform_device *pdev)
{
	struct rkisp1_device *cif_isp10_dev =
	    (struct rkisp1_device *)platform_get_drvdata(pdev);
	int ret;

	ret = cif_isp10_stream_release(cif_isp10_dev, RKISP1_ALL_STREAMS);
	if (ret < 0)
		cif_isp10_pltfrm_pr_warn(cif_isp10_dev->dev,
					 "CIF power off failed\n");

	unregister_sensor_subdevs(cif_isp10_dev);
	unregister_platform_subdevs(cif_isp10_dev);
	media_device_unregister(&cif_isp10_dev->media_dev);
	v4l2_device_unregister(&cif_isp10_dev->v4l2_dev);
	cif_isp10_destroy(cif_isp10_dev);

	cif_isp10_v4l2_dev_cnt--;
	return 0;
}

static int cif_isp10_suspend(struct rkisp1_device *dev)
{
	int ret = 0;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"SP state = %s, MP state = %s\n",
				cif_isp10_state_string(dev->strm_vdevs.
						       sp_vdev.state),
				cif_isp10_state_string(dev->strm_vdevs.
						       mp_vdev.state));

	if ((dev->pm_state == RKISP1_PM_STATE_SUSPENDED) ||
	    (dev->pm_state == RKISP1_PM_STATE_OFF))
		return 0;

	dev->strm_vdevs.sp_vdev.saved_state = dev->strm_vdevs.sp_vdev.state;
	dev->strm_vdevs.mp_vdev.saved_state = dev->strm_vdevs.mp_vdev.state;

	ret = cif_isp10_streamoff(dev, RKISP1_ALL_STREAMS);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(dev->dev, "failed with error %d\n",
					ret);
		return ret;
	}

	return 0;
}

static int cif_isp10_resume(struct rkisp1_device *dev)
{
	u32 stream_ids = 0;
	int ret = 0;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"SP state = %s, MP state = %s\n",
				cif_isp10_state_string(dev->strm_vdevs.
						       sp_vdev.state),
				cif_isp10_state_string(dev->strm_vdevs.
						       mp_vdev.state));

	if ((dev->strm_vdevs.sp_vdev.saved_state == RKISP1_STATE_READY) ||
	    (dev->strm_vdevs.sp_vdev.saved_state ==
	     RKISP1_STATE_STREAMING)) {
		dev->strm_vdevs.sp_vdev.updt_cfg = true;
		dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_READY;
		if (dev->strm_vdevs.sp_vdev.saved_state ==
		    RKISP1_STATE_STREAMING)
			stream_ids |= RKISP1_STREAM_SP;
	}
	if ((dev->strm_vdevs.mp_vdev.saved_state == RKISP1_STATE_READY) ||
	    (dev->strm_vdevs.mp_vdev.saved_state ==
	     RKISP1_STATE_STREAMING)) {
		dev->strm_vdevs.mp_vdev.updt_cfg = true;
		dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_READY;
		if (dev->strm_vdevs.mp_vdev.saved_state ==
		    RKISP1_STATE_STREAMING)
			stream_ids |= RKISP1_STREAM_MP;
	}
	/* TODO */
	ret = cif_isp10_streamon(dev, stream_ids);

	return ret;
}

static int cif_isp10_v4l2_drv_suspend(struct device *dev)
{
	int ret = 0;
	struct rkisp1_device *cif_isp10_dev =
	    (struct rkisp1_device *)dev_get_drvdata(dev);

	cif_isp10_pltfrm_pr_dbg(cif_isp10_dev->dev, "\n");

	ret = cif_isp10_suspend(cif_isp10_dev);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(cif_isp10_dev->dev,
					"failed with error %d\n", ret);
		return ret;
	}

	cif_isp10_pltfrm_pinctrl_set_state(dev, RKISP1_PINCTRL_STATE_SLEEP);

	return 0;
}

static int cif_isp10_v4l2_drv_resume(struct device *dev)
{
	int ret = 0;
	struct rkisp1_device *cif_isp10_dev =
	    (struct rkisp1_device *)dev_get_drvdata(dev);

	cif_isp10_pltfrm_pr_dbg(cif_isp10_dev->dev, "\n");

	if (cif_isp10_dev->num_sensors == 0) {
		cif_isp10_pltfrm_pr_err(cif_isp10_dev->dev,
					"cif_isp10_dev img_src is null!\n");
		return -EINVAL;
	}

	ret = cif_isp10_resume(cif_isp10_dev);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(cif_isp10_dev->dev,
					"failed with error %d\n", ret);
		return ret;
	}

	cif_isp10_pltfrm_pinctrl_set_state(dev,
					   RKISP1_PINCTRL_STATE_DEFAULT);

	return 0;
}

static int cif_isp10_runtime_suspend(struct device *dev)
{
	cif_isp10_pltfrm_pr_info(dev, "Runtime suspend\n");
	return cif_isp10_pltfrm_pm_set_state(dev, RKISP1_PM_STATE_SUSPENDED);
}

static int cif_isp10_runtime_resume(struct device *dev)
{
	cif_isp10_pltfrm_pr_info(dev, "Runtime resume\n");
	return cif_isp10_pltfrm_pm_set_state(dev, RKISP1_PM_STATE_SW_STNDBY);
}

static const struct dev_pm_ops cif_isp10_dev_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(cif_isp10_v4l2_drv_suspend,
				cif_isp10_v4l2_drv_resume)
	SET_RUNTIME_PM_OPS(cif_isp10_runtime_suspend,
			   cif_isp10_runtime_resume, NULL)
};

static struct platform_driver cif_isp10_v4l2_plat_drv = {
	.driver = {
		   .name = DRIVER_NAME,
		   .of_match_table = of_match_ptr(cif_isp10_v4l2_of_match),
		   .pm = &cif_isp10_dev_pm_ops,
	},
	.probe = cif_isp10_v4l2_drv_probe,
	.remove = cif_isp10_v4l2_drv_remove,
};

module_platform_driver(cif_isp10_v4l2_plat_drv);

MODULE_DESCRIPTION("V4L2 interface for CIF ISP10 driver");
MODULE_AUTHOR("George");
MODULE_LICENSE("GPL");
