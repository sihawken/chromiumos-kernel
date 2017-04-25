/*
 * Rockchip ISP driver
 *
 * Copyright (C) 2016 Fuzhou Rockchip Electronics Co., Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include <linux/videodev2.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-dev.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-contig.h>
#include <media/videobuf2-v4l2.h>

#include "cif_isp10_regs.h"
#include "rkisp_cfg.h"
#include "rkisp_drv.h"

#define DRIVER_NAME "rockchip-isp"

//TODO: add more formats
struct v4l2_fmtdesc fmtdesc = {
	.index		= 0,
	.type		= V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
	.flags		= 0,
	.description	= "YUYV 4:2:2 interleaved",
	.pixelformat	= V4L2_PIX_FMT_YUYV,
};

static const struct v4l2_format default_format = {
	.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
	.fmt.pix_mp = {
		.width		= 1024,
		.height		= 768,
		.pixelformat	= V4L2_PIX_FMT_YUYV,
		.field		= V4L2_FIELD_NONE,
		.colorspace	= V4L2_COLORSPACE_JPEG,
		.num_planes	= 1,
		.plane_fmt[0].sizeimage = 1024 * 768 * 2, //TODO: *2 ?
	},
};

#define vdev_to_rkisp_dev(vd) \
	container_of(vd, struct rkisp_device, vdev)
#define vbq_to_rkisp_dev(vq) \
	container_of(vq, struct rkisp_device, vb2_q)
#define notifier_to_rkisp_dev(n) \
	container_of(n, struct rkisp_device, notifier)

static int rkisp_disable_sys_clk(struct rkisp_device *rkisp_dev)
{
	struct clk *clk;
	int i;

	for (i=0; i<RKISP_MAX_BUS_CLK; i++) {
		clk = rkisp_dev->bus_clk[i];

		if (IS_ERR(clk))
			break;
		clk_disable_unprepare(clk);
	}

	clk_disable_unprepare(rkisp_dev->clk_isp);

	return 0;
}

static int rkisp_enable_sys_clk(struct rkisp_device *rkisp_dev)
{
	struct device *dev = rkisp_dev->dev;
	struct clk *clk;
	int i, ret;

	// TODO error check
	for (i=0; i<RKISP_MAX_BUS_CLK; i++) {
		clk = rkisp_dev->bus_clk[i];
		if (IS_ERR(clk))
			break;

		ret = clk_prepare_enable(clk);
		if (ret < 0)
			goto disable_clk;
	}
	printk("ZSQ: enable sys clk %d\n", i);

	clk_set_rate(rkisp_dev->clk_isp, 420000000); //TODO default is 500M
	ret = clk_prepare_enable(rkisp_dev->clk_isp);
	if (ret < 0)
		goto disable_clk;

	return 0;

disable_clk:
	dev_err(dev, "Failed to enable clk, %d\n", ret);
	rkisp_disable_sys_clk(rkisp_dev);

	return ret;
}

static int rkisp_video_querycap(struct file *file, void *priv,
				struct v4l2_capability *cap)
{
	struct rkisp_device *rkisp_dev = video_drvdata(file);
	struct video_device *vdev = video_devdata(file);

	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	strcpy(cap->driver, DRIVER_NAME);
	strlcpy(cap->card, vdev->name, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
		"media:" DRIVER_NAME "-%03i", rkisp_dev->dev->id);

	cap->device_caps = V4L2_CAP_VIDEO_CAPTURE_MPLANE | V4L2_CAP_STREAMING;
	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;

	return 0;
}

static int rkisp_video_enum_fmt_cap_mplane(struct file *file, void *fh,
					   struct v4l2_fmtdesc *f)
{
	if (f->type != V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE || f->index != 0)
		return -EINVAL;
	memcpy(f, &fmtdesc, sizeof(fmtdesc));

	return 0;
}

static int rkisp_video_g_fmt_vid_cap_mplane(struct file *file, void *fh,
					    struct v4l2_format *f)
{
	struct rkisp_device *rkisp_dev = video_drvdata(file);

	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	if (f->type != V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		return -EINVAL;

	*f = rkisp_dev->format;

	return 0;
}

static int rkisp_video_s_fmt_vid_cap_mplane(struct file *file, void *fh,
					    struct v4l2_format *f)
{
	struct rkisp_device *rkisp_dev = video_drvdata(file);

	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	if (vb2_is_busy(&rkisp_dev->vb2_q))
		return -EBUSY;

	if (f->type != V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE ||
	    f->fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV)
		return -EINVAL;

	rkisp_dev->format.fmt.pix.height = f->fmt.pix.height;
	rkisp_dev->format.fmt.pix.width = f->fmt.pix.width;

	return 0;
}

static int  __attribute__((optimize("O0"))) rkisp_video_streamon(struct file *file, void *priv,
				enum v4l2_buf_type type)
{
	int ret;
	struct rkisp_device *rkisp_dev = video_drvdata(file);
	struct v4l2_format *v4l2_fmt = &rkisp_dev->format;
	struct rkisp_buffer *buf;
	dma_addr_t buf_addr;

	// TODO
	// Start clock, pin control
	//   - ISP clock / pin
	//   - PHY clock / pin
	//   - subdev streamon
	// Config ISP sub-modules
	// Call subdev to start

	struct csi_config csi_conf;
	struct isp_config isp_conf;
	struct mi_config mi_conf;
	struct dp_config dp_conf;

	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	rkisp_enable_sys_clk(rkisp_dev);
	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	rkisp_cfg_clk(rkisp_dev->base);

	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	csi_conf.base = rkisp_dev->base;
	csi_conf.lanes = 2;
	csi_conf.vc = 0;
	csi_conf.data_type = CSI2_DT_RAW10;
	rkisp_cfg_mipi_csi(&csi_conf);

	isp_conf.base = rkisp_dev->base;
	rkisp_cfg_isp(&isp_conf);

	mi_conf.base = rkisp_dev->base;
	mi_conf.y_size = v4l2_fmt->fmt.pix_mp.plane_fmt[0].sizeimage / 2;
	mi_conf.cb_size = v4l2_fmt->fmt.pix_mp.plane_fmt[0].sizeimage / 4;
	mi_conf.cr_size = v4l2_fmt->fmt.pix_mp.plane_fmt[0].sizeimage / 4;
	mi_conf.width = v4l2_fmt->fmt.pix_mp.width;
	mi_conf.height = v4l2_fmt->fmt.pix_mp.height;
	mi_conf.llength = mi_conf.width;
	mi_conf.write_fmt = CIF_ISP10_BUFF_FMT_PLANAR;
	mi_conf.in_fmt = CIF_MI_CTRL_SP_INPUT_FMT_YUV422;
	mi_conf.out_fmt = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV422;

	buf = list_entry(rkisp_dev->buf_list.next, struct rkisp_buffer, list);
	printk("ZSQ, to get dma addr of plane 0\n");
	buf_addr = vb2_dma_contig_plane_dma_addr(&buf->vb2_buf, 0);
	printk("ZSQ, get dma addr of plane 0, 0x%08x\n", (u32)buf_addr);
	mi_conf.cur_buf_y = buf_addr;
	mi_conf.cur_buf_cb = buf_addr + mi_conf.y_size;
	mi_conf.cur_buf_cr = buf_addr + mi_conf.y_size + mi_conf.cb_size;

	rkisp_mi_update_bufs(&mi_conf);
	rkisp_cfg_mi_sp(&mi_conf);

	dp_conf.base = rkisp_dev->base;
	rkisp_cfg_path(&dp_conf);

	ret = phy_power_on(rkisp_dev->phy);
	if (ret < 0) {
		dev_err(rkisp_dev->dev, "Failed to power on phy\n");
		return ret;
	}

	ret = v4l2_subdev_call(rkisp_dev->sd, video, s_stream, 1);
	if (ret < 0) {
		dev_err(rkisp_dev->dev, "Failed to call subdev\n");
		return ret;
	}

	ret = vb2_ioctl_streamon(file, priv, type);
	if (ret < 0)
		return ret;

	// TODO: if something error, need to vb2_buffer_done() all bufs

	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	return 0;
}

static int rkisp_video_streamoff(struct file *file, void *priv,
				 enum v4l2_buf_type type)
{
	int ret;

	// TODO
	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	ret = vb2_ioctl_streamoff(file, priv, type);
	if (ret < 0)
		return ret;

	return 0;
}

struct v4l2_ioctl_ops rkisp_video_ioctl_ops = {
	.vidioc_querycap		= rkisp_video_querycap,

	.vidioc_enum_fmt_vid_cap_mplane	= rkisp_video_enum_fmt_cap_mplane,
	.vidioc_g_fmt_vid_cap_mplane	= rkisp_video_g_fmt_vid_cap_mplane,
	.vidioc_s_fmt_vid_cap_mplane	= rkisp_video_s_fmt_vid_cap_mplane,

	.vidioc_reqbufs			= vb2_ioctl_reqbufs,
	.vidioc_create_bufs		= vb2_ioctl_create_bufs,
	.vidioc_querybuf		= vb2_ioctl_querybuf,
	.vidioc_qbuf			= vb2_ioctl_qbuf,
	.vidioc_dqbuf			= vb2_ioctl_dqbuf,
	.vidioc_expbuf			= vb2_ioctl_expbuf,
	.vidioc_prepare_buf		= vb2_ioctl_prepare_buf,

	.vidioc_streamon		= rkisp_video_streamon,
	.vidioc_streamoff		= rkisp_video_streamoff,
};

static int rkisp_video_queue_setup(struct vb2_queue *q, const void *parg,
				   unsigned int *num_buffers,
				   unsigned int *num_planes,
				   unsigned int sizes[], void *allocators[])
{
	struct rkisp_device *rkisp_dev = vbq_to_rkisp_dev(q);
	struct v4l2_format format = rkisp_dev->format;

	*num_buffers = 2;
	*num_planes = 1;
	sizes[0] = format.fmt.pix.sizeimage; // TODO planes ?
	allocators[0] = vb2_dma_contig_init_ctx(rkisp_dev->dev);

	return 0;
}

static void rkisp_video_buffer_queue(struct vb2_buffer *vb)
{
	struct rkisp_device *rkisp_dev = vbq_to_rkisp_dev(vb->vb2_queue);
	struct rkisp_buffer *buf = (struct rkisp_buffer *) vb;
	unsigned long flags;

	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	spin_lock_irqsave(&rkisp_dev->qlock, flags);
	list_add_tail(&buf->list, &rkisp_dev->buf_list);

	spin_unlock_irqrestore(&rkisp_dev->qlock, flags);
}

static int rkisp_video_start_streaming(struct vb2_queue *q, unsigned int count)
{
	//TODO
	printk("ZSQ: %s/%d\n", __func__, __LINE__);
	return 0;
}

static void rkisp_video_stop_streaming(struct vb2_queue *q)
{
	// TODO
	printk("ZSQ: %s/%d\n", __func__, __LINE__);
}

struct vb2_ops rkisp_video_qops = {
	.queue_setup		= rkisp_video_queue_setup,
	.buf_queue		= rkisp_video_buffer_queue,
	.wait_prepare		= vb2_ops_wait_prepare,
	.wait_finish		= vb2_ops_wait_finish,
	.start_streaming	= rkisp_video_start_streaming,
	.stop_streaming		= rkisp_video_stop_streaming,
};

struct v4l2_file_operations rkisp_video_fops = {
	.open		= v4l2_fh_open,
	.release	= vb2_fop_release,
	.poll		= vb2_fop_poll,
	.unlocked_ioctl	= video_ioctl2,
	.mmap		= vb2_fop_mmap,
};

static int rkisp_register_video_device(struct v4l2_device *v4l2_dev,
				       struct video_device *vdev)
{
	int ret;
	struct rkisp_device *rkisp_dev = vdev_to_rkisp_dev(vdev);
	struct vb2_queue *q = &rkisp_dev->vb2_q;

	vdev->release = video_device_release_empty;
	vdev->v4l2_dev = v4l2_dev;
	strcpy(vdev->name, "rkisp_video");
	vdev->fops = &rkisp_video_fops;
	vdev->ioctl_ops = &rkisp_video_ioctl_ops;
	vdev->queue = &rkisp_dev->vb2_q;
	vdev->minor = -1;

	video_set_drvdata(vdev, rkisp_dev);

	memset(q, 0, sizeof(*q));
	q->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	q->io_modes = VB2_MMAP | VB2_USERPTR;
	q->ops = &rkisp_video_qops;
	q->mem_ops = &vb2_dma_contig_memops;
	q->min_buffers_needed = 2;
	q->lock = &rkisp_dev->lock;

	vdev->lock = &rkisp_dev->lock;

	ret = vb2_queue_init(q);
	if (ret) {
		v4l2_err(v4l2_dev, "vb2 queue init failed\n");
		return ret;
	}

	ret = video_register_device(vdev, VFL_TYPE_GRABBER, -1);
	if (ret) {
		v4l2_err(v4l2_dev, "video register device failed\n");
		return ret;
	}

	return 0;
}

static int rkisp_subdev_notifier_bound(struct v4l2_async_notifier *notifier,
				       struct v4l2_subdev *subdev,
				       struct v4l2_async_subdev *asd)
{
	struct rkisp_device *rkisp_dev = notifier_to_rkisp_dev(notifier);

	rkisp_dev->sd = subdev;

	v4l2_info(&rkisp_dev->v4l2_dev, "Registered subdev: %s\n", subdev->name);

	return 0;
}

static int rkisp_subdev_notifier_complete(struct v4l2_async_notifier *notifier)
{
	struct rkisp_device *rkisp_dev = notifier_to_rkisp_dev(notifier);

	return v4l2_device_register_subdev_nodes(&rkisp_dev->v4l2_dev);
}

static int rkisp_init_notifier(struct rkisp_device *rkisp_dev)
{
	struct v4l2_async_notifier *notifier = &rkisp_dev->notifier;
	struct v4l2_device *v4l2_dev = &rkisp_dev->v4l2_dev;
	struct v4l2_async_subdev *asd;
	struct device *dev = rkisp_dev->dev;
	struct device_node *node = NULL;

	node = of_graph_get_next_endpoint(dev->of_node, NULL);
	if (!node) {
		dev_err(dev, "Can't find the sensor endpoint\n");
		return -EINVAL;
	}

	notifier->subdevs = devm_kzalloc(dev, sizeof(*notifier->subdevs),
					 GFP_KERNEL);
	if (!notifier->subdevs)
		return -ENOMEM;

	asd = &rkisp_dev->asd;
	asd->match_type = V4L2_ASYNC_MATCH_OF;
	asd->match.of.node = of_graph_get_remote_port_parent(node);
	of_node_put(node);
	if (!asd->match.of.node) {
		dev_err(dev, "Can't get remote endpoint parent\n");
		return -EINVAL;
	}
	notifier->subdevs[0] = asd;
	notifier->num_subdevs = 1;

	notifier->bound = rkisp_subdev_notifier_bound;
	notifier->complete = rkisp_subdev_notifier_complete;

	return v4l2_async_notifier_register(v4l2_dev, notifier);
}

static int rkisp_drv_probe(struct platform_device *pdev)
{
	struct rkisp_device *rkisp_dev;
	struct device *dev = &pdev->dev;
	struct v4l2_device *v4l2_dev;
	struct video_device *vdev;
	struct clk *clk;
	struct resource *res;
	int ret, i, irq;

	rkisp_dev = devm_kzalloc(dev, sizeof(*rkisp_dev), GFP_KERNEL);
	if (!rkisp_dev)
		return -ENOMEM;
	rkisp_dev->dev = dev;
	v4l2_dev = &rkisp_dev->v4l2_dev;
	vdev = &rkisp_dev->vdev;

	rkisp_dev->format = default_format;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	rkisp_dev->base = devm_ioremap_resource(dev, res);
	if (IS_ERR(rkisp_dev->base))
		return PTR_ERR(rkisp_dev->base);

	rkisp_dev->phy = devm_phy_get(dev, "mipi-phy");
	if (IS_ERR(rkisp_dev->phy)) {
		dev_err(dev, "No mipi phy found.\n");
		return PTR_ERR(rkisp_dev->phy);
	}

	rkisp_dev->clk_isp = devm_clk_get(dev, "clk-isp");
	if (IS_ERR(rkisp_dev->clk_isp)) {
		dev_err(dev, "Failed to get clk-isp\n");
		return PTR_ERR(rkisp_dev->clk_isp);
	}
	for (i=0; i<RKISP_MAX_BUS_CLK; i++) {
		clk = of_clk_get(dev->of_node, i + 1);
		if (IS_ERR(clk)) {
			rkisp_dev->bus_clk[i] = ERR_PTR(-EINVAL);
			break;
		} else {
			rkisp_dev->bus_clk[i] = clk;
		}
	}

	irq = platform_get_irq(pdev, 0);
	if (irq < 0) {
		dev_err(dev, "Failed to get IRQ\n");
		return irq;
	}

	ret = devm_request_irq(dev, irq, rkisp_irq_handler,
			       0, dev_name(dev), rkisp_dev);
	if (ret < 0) {
		dev_err(dev, "Failed to request IRQ\n");
		return ret;
	}
	rkisp_dev->irq = irq;


	mutex_init(&rkisp_dev->lock);
	INIT_LIST_HEAD(&rkisp_dev->buf_list);
	spin_lock_init(&rkisp_dev->qlock);

	ret = v4l2_device_register(dev, v4l2_dev);
	if (ret) {
		dev_err(dev, "Failed to register v4l2 device\n");
		return ret;
	}

	ret = rkisp_register_video_device(v4l2_dev, vdev);
	if (ret)
		goto err_unreg_v4l2_dev;

	ret = rkisp_init_notifier(rkisp_dev);
	if (ret)
		goto err_unreg_video_dev;

	dev_info(dev, "ISP probed\n");
	rkisp_enable_sys_clk(rkisp_dev); //TODO remove debug code

	return 0;

err_unreg_video_dev:
	video_unregister_device(vdev);
err_unreg_v4l2_dev:
	v4l2_device_unregister(v4l2_dev);

	return ret;
}

static int rkisp_drv_remove(struct platform_device *pdev)
{
	//TODO
	return 0;
}

static const struct of_device_id rkisp_drv_match[] = {
	{
		.compatible = "rockchip,rk3399-isp",
	},
	{ },
};
MODULE_DEVICE_TABLE(of, rkisp_drv_match);

static struct platform_driver rkisp_driver = {
	.probe = rkisp_drv_probe,
	.remove = rkisp_drv_remove,
	.driver = {
		.name = DRIVER_NAME,
		.of_match_table = rkisp_drv_match,
	},
};

module_platform_driver(rkisp_driver);

MODULE_AUTHOR("Rockchip Camera/ISP team");
MODULE_DESCRIPTION("rockchip ISP driver");
MODULE_LICENSE("GPL v2");
