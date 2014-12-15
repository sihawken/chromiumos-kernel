/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * Based on s5p-mfc driver by Samsung Electronics Co., Ltd.
 *
 * Copyright (c) 2011 Samsung Electronics Co., Ltd.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/videodev2.h>
#include <media/v4l2-event.h>
#include <linux/workqueue.h>
#include <linux/of.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-dma-contig.h>

#include "rk3288_vpu_common.h"
#include "rk3288_vpu_dec.h"
#include "rk3288_vpu_enc.h"
#include "rk3288_vpu_hw.h"

#define RK3288_VPU_NAME		"rk3288-vpu"
#define RK3288_VPU_DEC_NAME	"rk3288-vpu-dec"
#define RK3288_VPU_ENC_NAME	"rk3288-vpu-enc"

int debug;
module_param(debug, int, S_IRUGO | S_IWUSR);
MODULE_PARM_DESC(debug,
		 "Debug level - higher value produces more verbose messages");

static void rk3288_vpu_prepare_run(struct rk3288_vpu_ctx *ctx)
{
	struct vb2_buffer *src = ctx->vb2_src_buf, *dst = ctx->vb2_dst_buf;
	int i;

	for (i = 0; i < src->num_planes; ++i) {
		ctx->src_buf[i] = vb2_dma_contig_plane_dma_addr(src, i);
		ctx->src_size[i] = vb2_get_plane_payload(src, i);
	}

	ctx->dst_buf = vb2_dma_contig_plane_dma_addr(dst, 0);
	ctx->dst_size = vb2_plane_size(dst, 0);
}

static void rk3288_vpu_deq_src_run(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_buf *src;

	src = list_entry(ctx->src_queue.next, struct rk3288_vpu_buf, list);

	list_del(&src->list);

	--ctx->src_queue_cnt;

	ctx->vb2_src_buf = src->b;
}

static void rk3288_vpu_deq_dst_run(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_buf *dst;

	switch (ctx->vpu_src_fmt->codec_mode) {
	case RK_VPU_CODEC_H264D : {
		u32 found = 0;
		u32 buf_index = ctx->run.h264d.decode_param->num_slices;
		vpu_debug(3, "rec_buffer      index %d\n", buf_index);
		list_for_each_entry(dst, &ctx->dst_queue, list) {
			if (dst->b->v4l2_buf.index == buf_index) {
				found = 1;
				break;
			}
		}
		WARN_ON(!found);
		if (!found) {
			printk("rk3288_vpu_deq_dst_run can not found dst buf\n");
		}
	} break;
	case RK_VPU_CODEC_VP8D : {
		list_for_each_entry(dst, &ctx->dst_queue, list) {
			if (!dst->flags)
				break;
		}
		if (!dst || &dst->list == &ctx->dst_queue) {
			printk("!!!!!!!no available dst\n");
			dst = list_entry(ctx->dst_queue.next,
					struct rk3288_vpu_buf, list);
		}
	} break;
	default : {
		pr_err("rk3288_vpu_deq_dst_run: unknown codec mode %d\n",
			ctx->vpu_src_fmt->codec_mode);
	} break;
	}

	vpu_debug(3, "choose buf:%d, total:%d\n", dst->b->v4l2_buf.index,
			ctx->dst_queue_cnt);

	list_del(&dst->list);

	--ctx->dst_queue_cnt;

	ctx->vb2_dst_buf = dst->b;
}

static void rk3288_vpu_try_run(struct rk3288_vpu_dev *dev)
{
	struct rk3288_vpu_ctx *ctx = NULL;
	unsigned long flags;

	spin_lock_irqsave(&dev->irqlock, flags);

	if (list_empty(&dev->ready_ctxs))
		/* Nothing to do. */
		goto out;

	if (test_and_set_bit(VPU_RUNNING, &dev->state))
		/*
		* The hardware is already running. We will pick another
		* run after we get the notification in rk3288_vpu_run_done().
		*/
		goto out;

	ctx = list_entry(dev->ready_ctxs.next, struct rk3288_vpu_ctx, list);
	list_del_init(&ctx->list);

	set_bit(VPU_CTX_ACTIVE, &ctx->state);
	reinit_completion(&ctx->complete);

	if (ctx) {
		rk3288_vpu_deq_src_run(ctx);

		if (ctx->run_ops->prepare_run)
			ctx->run_ops->prepare_run(ctx);

		rk3288_vpu_deq_dst_run(ctx);
	}
out:
	spin_unlock_irqrestore(&dev->irqlock, flags);

	if (ctx) {
		rk3288_vpu_prepare_run(ctx);
		rk3288_vpu_run(ctx);
	}
}

static bool __rk3288_vpu_try_context_locked(struct rk3288_vpu_dev *dev,
					    struct rk3288_vpu_ctx *ctx)
{
	if (!list_empty(&ctx->list))
		/* Context already active. */
		return false;

	/*
	 * HACK: keep 4 dst bufs for now(for reference bufs,
	 * remove this when userspace is ok)
	 */
	if (ctx->dst_queue_cnt > 4 && ctx->src_queue_cnt > 0
	    && test_bit(VPU_CTX_STREAMING, &ctx->state)) {
		bool try_run;

		try_run = list_empty(&dev->ready_ctxs);
		list_add_tail(&ctx->list, &dev->ready_ctxs);

		return try_run;
	}

	return false;
}

void rk3288_vpu_run_done(struct rk3288_vpu_ctx *ctx, int result)
{
	struct rk3288_vpu_dev *dev = ctx->dev;
	enum vb2_buffer_state status;
	unsigned long flags;

	spin_lock_irqsave(&dev->irqlock, flags);

	clear_bit(VPU_RUNNING, &dev->state);

	__rk3288_vpu_try_context_locked(dev, ctx);

	spin_unlock_irqrestore(&dev->irqlock, flags);

	if (result)
		status = VB2_BUF_STATE_ERROR;
	else
		status = VB2_BUF_STATE_DONE;

	if (ctx->run_ops->run_done)
		ctx->run_ops->run_done(ctx, result);

	vb2_buffer_done(ctx->vb2_src_buf, status);
	vb2_buffer_done(ctx->vb2_dst_buf, status);

	clear_bit(VPU_CTX_ACTIVE, &ctx->state);
	complete(&ctx->complete);

	/* Try scheduling another run to see if we have anything left to do. */
	rk3288_vpu_try_run(dev);
}

void rk3288_vpu_try_context(struct rk3288_vpu_dev *dev,
			    struct rk3288_vpu_ctx *ctx)
{
	bool try_run = false;
	unsigned long flags;

	spin_lock_irqsave(&dev->irqlock, flags);

	try_run = __rk3288_vpu_try_context_locked(dev, ctx);

	spin_unlock_irqrestore(&dev->irqlock, flags);

	if (try_run)
		rk3288_vpu_try_run(dev);
}

static const char *const *vpu_get_menu(u32 id)
{
	static const char *const vpu_video_frame_skip[] = {
		"Disabled",
		"Level Limit",
		"VBV/CPB Limit",
		NULL,
	};
	static const char *const vpu_video_force_frame[] = {
		"Disabled",
		"I Frame",
		"Not Coded",
		NULL,
	};

	switch (id) {
	case V4L2_CID_MPEG_MFC51_VIDEO_FRAME_SKIP_MODE:
		return vpu_video_frame_skip;
	case V4L2_CID_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE:
		return vpu_video_force_frame;
	}

	return NULL;
}

#define IS_VPU_PRIV(x) ((V4L2_CTRL_ID2CLASS(x) == V4L2_CTRL_CLASS_MPEG) && \
			  V4L2_CTRL_DRIVER_PRIV(x))

int rk3288_vpu_ctrls_setup(struct rk3288_vpu_ctx *ctx,
			   const struct v4l2_ctrl_ops *ctrl_ops,
			   struct rk3288_vpu_control *controls,
			   unsigned num_ctrls)
{
	struct v4l2_ctrl_config cfg;
	int i;

	v4l2_ctrl_handler_init(&ctx->ctrl_handler, num_ctrls);
	if (ctx->ctrl_handler.error) {
		vpu_err("v4l2_ctrl_handler_init failed\n");
		return ctx->ctrl_handler.error;
	}

	for (i = 0; i < num_ctrls; i++) {
		if (IS_VPU_PRIV(controls[i].id)
		    || controls[i].id >= V4L2_CID_CUSTOM_BASE
		    || controls[i].type == V4L2_CTRL_TYPE_PRIVATE) {
			memset(&cfg, 0, sizeof(struct v4l2_ctrl_config));
			cfg.ops = ctrl_ops;
			cfg.id = controls[i].id;
			cfg.min = controls[i].minimum;
			cfg.max = controls[i].maximum;
			cfg.max_stores = controls[i].max_stores;
			cfg.def = controls[i].default_value;
			cfg.name = controls[i].name;
			cfg.type = controls[i].type;
			cfg.elem_size = controls[i].elem_size;
			cfg.flags = 0;
			memcpy(cfg.dims, controls[i].dims, sizeof(cfg.dims));

			if (cfg.type == V4L2_CTRL_TYPE_MENU) {
				cfg.step = 0;
				cfg.menu_skip_mask = cfg.menu_skip_mask;
				cfg.qmenu = vpu_get_menu(cfg.id);
			} else {
				cfg.step = controls[i].step;
				cfg.menu_skip_mask = 0;
			}
			ctx->ctrls[i] = v4l2_ctrl_new_custom
				(&ctx->ctrl_handler, &cfg, NULL);
		} else {
			if (controls[i].type == V4L2_CTRL_TYPE_MENU) {
				ctx->ctrls[i] =
				    v4l2_ctrl_new_std_menu
					(&ctx->ctrl_handler,
					 ctrl_ops,
					 controls[i].id,
					 controls[i].maximum,
					 0,
					 controls[i].
					 default_value);
			} else {
				ctx->ctrls[i] =
				    v4l2_ctrl_new_std(&ctx->ctrl_handler,
						      ctrl_ops,
						      controls[i].id,
						      controls[i].minimum,
						      controls[i].maximum,
						      controls[i].step,
						      controls[i].
						      default_value);
			}
		}

		if (ctx->ctrl_handler.error) {
			vpu_err("Adding control (%d) failed\n", i);
			return ctx->ctrl_handler.error;
		}

		if (controls[i].is_volatile && ctx->ctrls[i])
			ctx->ctrls[i]->flags |= V4L2_CTRL_FLAG_VOLATILE;
		if (controls[i].is_read_only && ctx->ctrls[i])
			ctx->ctrls[i]->flags |= V4L2_CTRL_FLAG_READ_ONLY;
		if (controls[i].can_store && ctx->ctrls[i])
			ctx->ctrls[i]->flags |= V4L2_CTRL_FLAG_CAN_STORE;
	}

	v4l2_ctrl_handler_setup(&ctx->ctrl_handler);
	ctx->num_ctrls = num_ctrls;
	return 0;
}

void rk3288_vpu_ctrls_delete(struct rk3288_vpu_ctx *ctx)
{
	int i;

	v4l2_ctrl_handler_free(&ctx->ctrl_handler);
	for (i = 0; i < ctx->num_ctrls; i++)
		ctx->ctrls[i] = NULL;
}

/* Open an VPU node */
static int rk3288_vpu_open(struct file *filp)
{
	struct video_device *vdev = video_devdata(filp);
	struct rk3288_vpu_dev *dev = video_drvdata(filp);
	struct rk3288_vpu_ctx *ctx = NULL;
	struct vb2_queue *q;
	int ret = 0;

	vpu_debug_enter();

	ret = mutex_lock_interruptible(&dev->vpu_mutex);
	if (ret)
		return -ERESTARTSYS;

	/* Allocate memory for context */
	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx) {
		ret = -ENOMEM;
		goto err_alloc;
	}

	v4l2_fh_init(&ctx->fh, video_devdata(filp));
	filp->private_data = &ctx->fh;
	v4l2_fh_add(&ctx->fh);
	ctx->dev = dev;
	INIT_LIST_HEAD(&ctx->src_queue);
	INIT_LIST_HEAD(&ctx->dst_queue);
	INIT_LIST_HEAD(&ctx->list);
	init_completion(&ctx->complete);
	ctx->src_queue_cnt = 0;
	ctx->dst_queue_cnt = 0;

	if (vdev == dev->vfd_enc) {
		/* only for encoder */
		ret = rk3288_vpu_enc_init(ctx);
		if (ret) {
			vpu_err("Failed to initialize encoder context\n");
			goto err_bad_node;
		}
	} else if (vdev == dev->vfd_dec) {
		/* only for decoder */
		ret = rk3288_vpu_dec_init(ctx);
		if (ret) {
			vpu_err("Failed to initialize decoder context\n");
			goto err_bad_node;
		}
	} else {
		ret = -ENOENT;
		goto err_bad_node;
	}
	ctx->fh.ctrl_handler = &ctx->ctrl_handler;

	/* Init videobuf2 queue for CAPTURE */
	q = &ctx->vq_dst;
	q->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	q->drv_priv = &ctx->fh;
	q->io_modes = VB2_MMAP | VB2_USERPTR;

	if (vdev == dev->vfd_enc)
		q->ops = get_enc_queue_ops();
	else if (vdev == dev->vfd_dec)
		q->ops = get_dec_queue_ops();

	q->mem_ops = &vb2_dma_contig_memops;
	q->timestamp_type = V4L2_BUF_FLAG_TIMESTAMP_COPY;

	ret = vb2_queue_init(q);
	if (ret) {
		vpu_err("Failed to initialize videobuf2 queue(capture)\n");
		goto err_queue_init;
	}

	/* Init videobuf2 queue for OUTPUT */
	q = &ctx->vq_src;
	q->type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;

	/* use default size */
	/* q->buf_struct_size = 0; */
	q->drv_priv = &ctx->fh;
	q->io_modes = VB2_MMAP | VB2_USERPTR;

	if (vdev == dev->vfd_enc)
		q->ops = get_enc_queue_ops();
	else if (vdev == dev->vfd_dec)
		q->ops = get_dec_queue_ops();

	q->mem_ops = &vb2_dma_contig_memops;
	q->timestamp_type = V4L2_BUF_FLAG_TIMESTAMP_COPY;

	ret = vb2_queue_init(q);
	if (ret) {
		vpu_err("Failed to initialize videobuf2 queue(output)\n");
		goto err_queue_init;
	}

	mutex_unlock(&dev->vpu_mutex);

	vpu_debug_leave();

	return 0;

err_queue_init:
	if (vdev == dev->vfd_enc)
		rk3288_vpu_enc_exit(ctx);
	else if (vdev == dev->vfd_dec)
		rk3288_vpu_dec_exit(ctx);
err_bad_node:
	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);
	kfree(ctx);
err_alloc:
	mutex_unlock(&dev->vpu_mutex);

	vpu_debug_leave();

	return ret;
}

/* Release VPU context */
static int rk3288_vpu_release(struct file *filp)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(filp->private_data);
	struct video_device *vdev = video_devdata(filp);
	struct rk3288_vpu_dev *dev = ctx->dev;

	vpu_debug_enter();

	mutex_lock(&dev->vpu_mutex);

	vb2_queue_release(&ctx->vq_src);
	vb2_queue_release(&ctx->vq_dst);

	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);

	if (vdev == dev->vfd_enc)
		rk3288_vpu_enc_exit(ctx);
	else if (vdev == dev->vfd_dec)
		rk3288_vpu_dec_exit(ctx);

	kfree(ctx);

	mutex_unlock(&dev->vpu_mutex);

	vpu_debug_leave();

	return 0;
}

/* Poll */
static unsigned int rk3288_vpu_poll(struct file *filp,
				    struct poll_table_struct *wait)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(filp->private_data);
	struct rk3288_vpu_dev *dev = ctx->dev;
	struct vb2_queue *src_q, *dst_q;
	struct vb2_buffer *src_vb = NULL, *dst_vb = NULL;
	unsigned int rc = 0;
	unsigned long flags;

	vpu_debug_enter();

	mutex_lock(&dev->vpu_mutex);

	src_q = &ctx->vq_src;
	dst_q = &ctx->vq_dst;

	/*
	 * There has to be at least one buffer queued on each queued_list, which
	 * means either in driver already or waiting for driver to claim it
	 * and start processing.
	 */
	if ((!src_q->streaming || list_empty(&src_q->queued_list)) &&
	    (!dst_q->streaming || list_empty(&dst_q->queued_list))) {
		pr_err("src q streaming %d, dst q streaming %d, src list empty(%d), dst list empty(%d)\n",
			src_q->streaming, dst_q->streaming,
			list_empty(&src_q->queued_list),
			list_empty(&dst_q->queued_list));
		rc = POLLERR;
		goto end;
	}

	mutex_unlock(&dev->vpu_mutex);

	poll_wait(filp, &ctx->fh.wait, wait);
	poll_wait(filp, &src_q->done_wq, wait);
	poll_wait(filp, &dst_q->done_wq, wait);

	mutex_lock(&dev->vpu_mutex);

	if (v4l2_event_pending(&ctx->fh))
		rc |= POLLPRI;

	spin_lock_irqsave(&src_q->done_lock, flags);

	if (!list_empty(&src_q->done_list))
		src_vb = list_first_entry(&src_q->done_list, struct vb2_buffer,
						done_entry);

	if (src_vb && (src_vb->state == VB2_BUF_STATE_DONE ||
			src_vb->state == VB2_BUF_STATE_ERROR))
		rc |= POLLOUT | POLLWRNORM;

	spin_unlock_irqrestore(&src_q->done_lock, flags);

	spin_lock_irqsave(&dst_q->done_lock, flags);

	if (!list_empty(&dst_q->done_list))
		dst_vb = list_first_entry(&dst_q->done_list, struct vb2_buffer,
						done_entry);

	if (dst_vb && (dst_vb->state == VB2_BUF_STATE_DONE ||
			dst_vb->state == VB2_BUF_STATE_ERROR))
		rc |= POLLIN | POLLRDNORM;

	spin_unlock_irqrestore(&dst_q->done_lock, flags);

end:
	mutex_unlock(&dev->vpu_mutex);

	return rc;
}

/* Mmap */
static int rk3288_vpu_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(filp->private_data);
	struct rk3288_vpu_dev *dev = ctx->dev;
	unsigned long offset = vma->vm_pgoff << PAGE_SHIFT;
	int ret;

	vpu_debug_enter();

	if (mutex_lock_interruptible(&dev->vpu_mutex))
		return -ERESTARTSYS;

	if (offset < DST_QUEUE_OFF_BASE) {
		vpu_debug(2, "mmaping source\n");

		ret = vb2_mmap(&ctx->vq_src, vma);
	} else {		/* capture */
		vpu_debug(2, "mmaping destination\n");

		vma->vm_pgoff -= (DST_QUEUE_OFF_BASE >> PAGE_SHIFT);
		ret = vb2_mmap(&ctx->vq_dst, vma);
	}

	mutex_unlock(&dev->vpu_mutex);

	vpu_debug_leave();

	return ret;
}

/* v4l2 ops */
static const struct v4l2_file_operations rk3288_vpu_fops = {
	.owner = THIS_MODULE,
	.open = rk3288_vpu_open,
	.release = rk3288_vpu_release,
	.poll = rk3288_vpu_poll,
	.unlocked_ioctl = video_ioctl2,
	.mmap = rk3288_vpu_mmap,
};

/*extern struct device rockchip_ion_cma_dev;*/
/* VPU V4L2 probe function */
static int rk3288_vpu_probe(struct platform_device *pdev)
{
	struct rk3288_vpu_dev *vpu = NULL;
	struct video_device *vfd;
	int ret = 0;

	vpu_debug_enter();

	vpu = devm_kzalloc(&pdev->dev, sizeof(*vpu), GFP_KERNEL);
	if (!vpu)
		return -ENOMEM;

	vpu->dev = &pdev->dev;
	vpu->pdev = pdev;
	mutex_init(&vpu->vpu_mutex);
	spin_lock_init(&vpu->irqlock);
	INIT_LIST_HEAD(&vpu->ready_ctxs);

	ret = rk3288_vpu_hw_probe(vpu);
	if (ret) {
		dev_err(&pdev->dev, "vcodec_hw_probe failed\n");
		goto err_hw_probe;
	}

	vpu->alloc_ctx = vb2_dma_contig_init_ctx(&pdev->dev);
	if (IS_ERR(vpu->alloc_ctx)) {
		ret = PTR_ERR(vpu->alloc_ctx);
		goto err_dma_contig;
	}

	ret = v4l2_device_register(&pdev->dev, &vpu->v4l2_dev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to register v4l2 device\n");
		goto err_v4l2_dev_reg;
	}

	platform_set_drvdata(pdev, vpu);

	/* encoder */
	vfd = video_device_alloc();
	if (!vfd) {
		v4l2_err(&vpu->v4l2_dev, "Failed to allocate video device\n");
		ret = -ENOMEM;
		goto err_enc_alloc;
	}

	vfd->fops = &rk3288_vpu_fops;
	vfd->ioctl_ops = get_enc_v4l2_ioctl_ops();
	vfd->release = video_device_release;
	vfd->lock = &vpu->vpu_mutex;
	vfd->v4l2_dev = &vpu->v4l2_dev;
	vfd->vfl_dir = VFL_DIR_M2M;
	snprintf(vfd->name, sizeof(vfd->name), "%s", RK3288_VPU_ENC_NAME);
	vpu->vfd_enc = vfd;

	video_set_drvdata(vfd, vpu);

	ret = video_register_device(vfd, VFL_TYPE_GRABBER, 0);
	if (ret) {
		v4l2_err(&vpu->v4l2_dev, "Failed to register video device\n");
		video_device_release(vfd);
		goto err_enc_reg;
	}

	v4l2_info(&vpu->v4l2_dev,
		"Rockchip RK3288 VPU encoder registered as /vpu/video%d\n",
		vfd->num);

	/* decoder */
	vfd = video_device_alloc();
	if (!vfd) {
		v4l2_err(&vpu->v4l2_dev, "Failed to allocate video device\n");
		ret = -ENOMEM;
		goto err_dec_alloc;
	}

	INIT_LIST_HEAD(&vpu->ready_ctxs);
	vfd->fops = &rk3288_vpu_fops;
	vfd->ioctl_ops = get_dec_v4l2_ioctl_ops();
	vfd->release = video_device_release;
	vfd->lock = &vpu->vpu_mutex;
	vfd->v4l2_dev = &vpu->v4l2_dev;
	vfd->vfl_dir = VFL_DIR_M2M;
	snprintf(vfd->name, sizeof(vfd->name), "%s", RK3288_VPU_DEC_NAME);
	vpu->vfd_dec = vfd;

	video_set_drvdata(vfd, vpu);

	ret = video_register_device(vfd, VFL_TYPE_GRABBER, 0);
	if (ret) {
		v4l2_err(&vpu->v4l2_dev, "Failed to register video device\n");
		video_device_release(vfd);
		goto err_dec_reg;
	}

	v4l2_info(&vpu->v4l2_dev,
		"Rockchip RK3288 VPU decoder registered as /vpu/video%d\n",
		vfd->num);

	vpu_debug_leave();

	return 0;

err_dec_reg:
	video_device_release(vpu->vfd_dec);
err_dec_alloc:
	video_unregister_device(vpu->vfd_enc);
err_enc_reg:
	video_device_release(vpu->vfd_enc);
err_enc_alloc:
	v4l2_device_unregister(&vpu->v4l2_dev);
err_v4l2_dev_reg:
	vb2_dma_contig_cleanup_ctx(vpu->alloc_ctx);
err_dma_contig:
	rk3288_vpu_hw_remove(vpu);
err_hw_probe:
	pr_debug("%s-- with error\n", __func__);
	vpu_debug_leave();

	return ret;
}

/* Remove the driver */
static int rk3288_vpu_remove(struct platform_device *pdev)
{
	struct rk3288_vpu_dev *vpu = platform_get_drvdata(pdev);

	vpu_debug_enter();

	v4l2_info(&vpu->v4l2_dev, "Removing %s\n", pdev->name);

	video_unregister_device(vpu->vfd_dec);
	video_unregister_device(vpu->vfd_enc);
	v4l2_device_unregister(&vpu->v4l2_dev);
	vb2_dma_contig_cleanup_ctx(vpu->alloc_ctx);
	rk3288_vpu_hw_remove(vpu);

	vpu_debug_leave();

	return 0;
}

static struct platform_device_id vpu_driver_ids[] = {
	{ .name = "rk3288-vpu", },
	{ /* sentinel */ }
};

MODULE_DEVICE_TABLE(platform, vpu_driver_ids);

#ifdef CONFIG_OF
static const struct of_device_id of_rk3288_vpu_match[] = {
	{ .compatible = "rockchip,rk3288-vpu", },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, of_rk3288_vpu_match);
#endif

static struct platform_driver rk3288_vpu_driver = {
	.probe = rk3288_vpu_probe,
	.remove = rk3288_vpu_remove,
	.id_table = vpu_driver_ids,
	.driver = {
		   .name = RK3288_VPU_NAME,
		   .owner = THIS_MODULE,
		   .of_match_table = of_match_ptr(of_rk3288_vpu_match),
	},
};

module_platform_driver(rk3288_vpu_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Alpha Lin <Alpha.Lin@Rock-Chips.com>");
MODULE_DESCRIPTION("Rockchip RK3288 Video Process Unit V4L2 driver");
