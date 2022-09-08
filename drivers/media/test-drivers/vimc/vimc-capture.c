// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * vimc-capture.c Virtual Media Controller Driver
 *
 * Copyright (C) 2015-2017 Helen Koike <helen.fornazier@gmail.com>
 */

#include <media/v4l2-ioctl.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-dma-contig.h>
#include <media/videobuf2-vmalloc.h>
#include <media/v4l2-instance.h>

#include "vimc-common.h"
#include "vimc-streamer.h"

struct vimc_capture_device {
	struct vimc_ent_device ved;
	struct video_device vdev;
	struct media_pad pad;
};

struct vimc_capture_ctx {
	struct vimc_capture_device *dev;
	struct v4l2_fh fh;
	struct v4l2_pix_format format;
	struct list_head buf_list;
	/*
	 * NOTE: in a real driver, a spin lock must be used to access the
	 * queue because the frames are generated from a hardware interruption
	 * and the isr is not allowed to sleep.
	 * Even if it is not necessary a spinlock in the vimc driver, we
	 * use it here as a code reference
	 */
	spinlock_t qlock;
	struct mutex lock;
	u32 sequence;
	struct vimc_stream stream;
};

static const struct v4l2_pix_format fmt_default = {
	.width = 640,
	.height = 480,
	.pixelformat = V4L2_PIX_FMT_RGB24,
	.field = V4L2_FIELD_NONE,
	.colorspace = V4L2_COLORSPACE_SRGB,
};

struct vimc_capture_buffer {
	/*
	 * struct vb2_v4l2_buffer must be the first element
	 * the videobuf2 framework will allocate this struct based on
	 * buf_struct_size and use the first sizeof(struct vb2_buffer) bytes of
	 * memory as a vb2_buffer
	 */
	struct vb2_v4l2_buffer vb2;
	struct list_head list;
};

static struct vimc_capture_ctx *vimc_capture_get_ctx(struct file *file)
{
	return container_of(file->private_data, struct vimc_capture_ctx, fh);
}

static int vimc_capture_querycap(struct file *file, void *priv,
			     struct v4l2_capability *cap)
{
	strscpy(cap->driver, VIMC_PDEV_NAME, sizeof(cap->driver));
	strscpy(cap->card, KBUILD_MODNAME, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
		 "platform:%s", VIMC_PDEV_NAME);

	return 0;
}

static struct vimc_capture_ctx *vimc_capture_get_ctx_for_dev(
				struct media_ctx *ctx,
				struct vimc_capture_device *dev)
{
	struct media_entity_instance *instance =
		media_ctx_find_instance_entity(ctx, &dev->vdev.entity);
	return container_of(instance->fh_ptr.video_fh, struct vimc_capture_ctx,
			    fh);
}

static void vimc_capture_get_format(struct media_ctx *ctx,
				    struct vimc_ent_device *ved,
				    struct v4l2_pix_format *fmt)
{
	struct vimc_capture_device *vcapture =
		container_of(ved, struct vimc_capture_device, ved);
	struct vimc_capture_ctx *vcapture_ctx =
		vimc_capture_get_ctx_for_dev(ctx, vcapture);

	*fmt = vcapture_ctx->format;
}

static int vimc_capture_g_fmt_vid_cap(struct file *file, void *priv,
				  struct v4l2_format *f)
{
	struct vimc_capture_ctx *ctx = vimc_capture_get_ctx(file);

	f->fmt.pix = ctx->format;

	return 0;
}

static int vimc_capture_try_fmt_vid_cap(struct file *file, void *priv,
				    struct v4l2_format *f)
{
	struct v4l2_pix_format *format = &f->fmt.pix;
	const struct vimc_pix_map *vpix;

	format->width = clamp_t(u32, format->width, VIMC_FRAME_MIN_WIDTH,
				VIMC_FRAME_MAX_WIDTH) & ~1;
	format->height = clamp_t(u32, format->height, VIMC_FRAME_MIN_HEIGHT,
				 VIMC_FRAME_MAX_HEIGHT) & ~1;

	/* Don't accept a pixelformat that is not on the table */
	vpix = vimc_pix_map_by_pixelformat(format->pixelformat);
	if (!vpix) {
		format->pixelformat = fmt_default.pixelformat;
		vpix = vimc_pix_map_by_pixelformat(format->pixelformat);
	}
	/* TODO: Add support for custom bytesperline values */
	format->bytesperline = format->width * vpix->bpp;
	format->sizeimage = format->bytesperline * format->height;

	if (format->field == V4L2_FIELD_ANY)
		format->field = fmt_default.field;

	vimc_colorimetry_clamp(format);

	if (format->colorspace == V4L2_COLORSPACE_DEFAULT)
		format->colorspace = fmt_default.colorspace;

	return 0;
}

static int vimc_capture_s_fmt_vid_cap(struct file *file, void *priv,
				      struct v4l2_format *f)
{
	struct vimc_capture_device *vcapture = video_drvdata(file);
	struct vimc_capture_ctx *ctx = vimc_capture_get_ctx(file);
	int ret;

	/* Do not change the format while stream is on */
	if (vb2_is_busy(&ctx->fh.instance_ctx->q))
		return -EBUSY;

	ret = vimc_capture_try_fmt_vid_cap(file, priv, f);
	if (ret)
		return ret;

	dev_dbg(vcapture->ved.dev, "%s: format update: "
		"old:%dx%d (0x%x, %d, %d, %d, %d) "
		"new:%dx%d (0x%x, %d, %d, %d, %d)\n", vcapture->vdev.name,
		/* old */
		ctx->format.width, ctx->format.height,
		ctx->format.pixelformat, ctx->format.colorspace,
		ctx->format.quantization, ctx->format.xfer_func,
		ctx->format.ycbcr_enc,
		/* new */
		f->fmt.pix.width, f->fmt.pix.height,
		f->fmt.pix.pixelformat,	f->fmt.pix.colorspace,
		f->fmt.pix.quantization, f->fmt.pix.xfer_func,
		f->fmt.pix.ycbcr_enc);

	ctx->format = f->fmt.pix;

	return 0;
}

static int vimc_capture_enum_fmt_vid_cap(struct file *file, void *priv,
					 struct v4l2_fmtdesc *f)
{
	const struct vimc_pix_map *vpix;

	if (f->mbus_code) {
		if (f->index > 0)
			return -EINVAL;

		vpix = vimc_pix_map_by_code(f->mbus_code);
	} else {
		vpix = vimc_pix_map_by_index(f->index);
	}

	if (!vpix)
		return -EINVAL;

	f->pixelformat = vpix->pixelformat;

	return 0;
}

static int vimc_capture_enum_framesizes(struct file *file, void *fh,
					struct v4l2_frmsizeenum *fsize)
{
	const struct vimc_pix_map *vpix;

	if (fsize->index)
		return -EINVAL;

	/* Only accept code in the pix map table */
	vpix = vimc_pix_map_by_code(fsize->pixel_format);
	if (!vpix)
		return -EINVAL;

	fsize->type = V4L2_FRMSIZE_TYPE_CONTINUOUS;
	fsize->stepwise.min_width = VIMC_FRAME_MIN_WIDTH;
	fsize->stepwise.max_width = VIMC_FRAME_MAX_WIDTH;
	fsize->stepwise.min_height = VIMC_FRAME_MIN_HEIGHT;
	fsize->stepwise.max_height = VIMC_FRAME_MAX_HEIGHT;
	fsize->stepwise.step_width = 1;
	fsize->stepwise.step_height = 1;

	return 0;
}

static const struct v4l2_ioctl_ops vimc_capture_ioctl_ops = {
	.vidioc_querycap = vimc_capture_querycap,

	.vidioc_g_fmt_vid_cap = vimc_capture_g_fmt_vid_cap,
	.vidioc_s_fmt_vid_cap = vimc_capture_s_fmt_vid_cap,
	.vidioc_try_fmt_vid_cap = vimc_capture_try_fmt_vid_cap,
	.vidioc_enum_fmt_vid_cap = vimc_capture_enum_fmt_vid_cap,
	.vidioc_enum_framesizes = vimc_capture_enum_framesizes,

	.vidioc_reqbufs = v4l2_instance_ioctl_reqbufs,
	.vidioc_create_bufs = v4l2_instance_ioctl_create_bufs,
	.vidioc_prepare_buf = v4l2_instance_ioctl_prepare_buf,
	.vidioc_querybuf = v4l2_instance_ioctl_querybuf,
	.vidioc_qbuf = v4l2_instance_ioctl_qbuf,
	.vidioc_dqbuf = v4l2_instance_ioctl_dqbuf,
	.vidioc_expbuf = v4l2_instance_ioctl_expbuf,
	.vidioc_streamon = v4l2_instance_ioctl_streamon,
	.vidioc_streamoff = v4l2_instance_ioctl_streamoff,
};

static void vimc_capture_return_all_buffers(struct vimc_capture_ctx *ctx,
					    enum vb2_buffer_state state)
{
	struct vimc_capture_buffer *vbuf, *node;

	spin_lock(&ctx->qlock);

	list_for_each_entry_safe(vbuf, node, &ctx->buf_list, list) {
		list_del(&vbuf->list);
		vb2_buffer_done(&vbuf->vb2.vb2_buf, state);
	}

	spin_unlock(&ctx->qlock);
}

static int vimc_capture_start_streaming(struct vb2_queue *vq, unsigned int count)
{
	struct vimc_capture_ctx *ctx = vb2_get_drv_priv(vq);
	struct vimc_capture_device *vcapture = ctx->dev;
	struct media_entity *entity = &ctx->dev->vdev.entity;
	struct media_ctx *mctx = ctx->fh.media_ctx;
	int ret;

	if (!mctx) {
		vimc_capture_return_all_buffers(ctx, VB2_BUF_STATE_QUEUED);
		return -EINVAL;
	}

	ctx->sequence = 0;

	ctx->stream.pipe.graph.ctx = mctx;
	mctx->priv = &ctx->stream;
	/* Start the media pipeline */
	ret = media_pipeline_start(entity, &ctx->stream.pipe);
	if (ret) {
		vimc_capture_return_all_buffers(ctx, VB2_BUF_STATE_QUEUED);
		return ret;
	}

	ret = vimc_streamer_s_stream(&ctx->stream, &vcapture->ved, 1);
	if (ret) {
		media_pipeline_stop_instance(entity, &ctx->stream.pipe);
		vimc_capture_return_all_buffers(ctx, VB2_BUF_STATE_QUEUED);
		return ret;
	}

	media_ctx_try_schedule(mctx);

	return 0;
}

/*
 * Stop the stream engine. Any remaining buffers in the stream queue are
 * dequeued and passed on to the vb2 framework marked as STATE_ERROR.
 */
static void vimc_capture_stop_streaming(struct vb2_queue *vq)
{
	struct vimc_capture_ctx *ctx = vb2_get_drv_priv(vq);
	struct vimc_capture_device *vcapture = ctx->dev;

	media_ctx_stop_streaming(ctx->fh.media_ctx);

	vimc_streamer_s_stream(&ctx->stream, &vcapture->ved, 0);

	/* Stop the media pipeline */
	media_pipeline_stop_instance(&vcapture->vdev.entity, &ctx->stream.pipe);

	/* Release all active buffers */
	vimc_capture_return_all_buffers(ctx, VB2_BUF_STATE_ERROR);
}

static void vimc_capture_buf_queue(struct vb2_buffer *vb2_buf)
{
	struct vimc_capture_ctx *ctx = vb2_get_drv_priv(vb2_buf->vb2_queue);
	struct vimc_capture_buffer *buf = container_of(vb2_buf,
						   struct vimc_capture_buffer,
						   vb2.vb2_buf);

	spin_lock(&ctx->qlock);
	list_add_tail(&buf->list, &ctx->buf_list);
	spin_unlock(&ctx->qlock);

	if (vb2_is_streaming(vb2_buf->vb2_queue))
		media_ctx_try_schedule(ctx->fh.media_ctx);
}

static int vimc_capture_queue_setup(struct vb2_queue *vq, unsigned int *nbuffers,
				unsigned int *nplanes, unsigned int sizes[],
				struct device *alloc_devs[])
{
	struct vimc_capture_ctx *ctx = vb2_get_drv_priv(vq);

	if (*nplanes)
		return sizes[0] < ctx->format.sizeimage ? -EINVAL : 0;
	/* We don't support multiplanes for now */
	*nplanes = 1;
	sizes[0] = ctx->format.sizeimage;

	return 0;
}

static int vimc_capture_buffer_prepare(struct vb2_buffer *vb)
{
	struct vimc_capture_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	struct vimc_capture_device *vcapture = ctx->dev;
	unsigned long size = ctx->format.sizeimage;

	if (vb2_plane_size(vb, 0) < size) {
		dev_err(vcapture->ved.dev, "%s: buffer too small (%lu < %lu)\n",
			vcapture->vdev.name, vb2_plane_size(vb, 0), size);
		return -EINVAL;
	}
	return 0;
}

static const struct vb2_ops vimc_capture_qops = {
	.start_streaming	= vimc_capture_start_streaming,
	.stop_streaming		= vimc_capture_stop_streaming,
	.buf_queue		= vimc_capture_buf_queue,
	.queue_setup		= vimc_capture_queue_setup,
	.buf_prepare		= vimc_capture_buffer_prepare,
	/*
	 * Since q->lock is set we can use the standard
	 * vb2_ops_wait_prepare/finish helper functions.
	 */
	.wait_prepare		= vb2_ops_wait_prepare,
	.wait_finish		= vb2_ops_wait_finish,
};

static const struct media_entity_operations vimc_capture_mops = {
	.link_validate		= vimc_vdev_link_validate,
};

static int queue_init(void *priv, struct vb2_queue *vq)
{
	struct vimc_capture_ctx *ctx = priv;

	vq->type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	vq->io_modes = VB2_MMAP | VB2_DMABUF;
	if (vimc_allocator == VIMC_ALLOCATOR_VMALLOC)
		vq->io_modes |= VB2_USERPTR;
	vq->drv_priv = ctx;
	vq->buf_struct_size = sizeof(struct vimc_capture_buffer);
	vq->ops = &vimc_capture_qops;
	vq->mem_ops = vimc_allocator == VIMC_ALLOCATOR_DMA_CONTIG
		   ? &vb2_dma_contig_memops : &vb2_vmalloc_memops;
	vq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	vq->min_buffers_needed = 2;
	vq->lock = &ctx->lock;
	vq->dev = &ctx->dev->vdev.dev;

	return vb2_queue_init(vq);
}

int vimc_capture_open(struct file *file)
{
	struct vimc_capture_device *dev = video_drvdata(file);
	struct vimc_capture_ctx *ctx = NULL;
	const struct vimc_pix_map *vpix;
	int ret;

	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	v4l2_fh_init(&ctx->fh, video_devdata(file));
	file->private_data = &ctx->fh;

	ctx->dev = dev;
	mutex_init(&ctx->lock);
	INIT_LIST_HEAD(&ctx->buf_list);
	spin_lock_init(&ctx->qlock);

	/* Set default frame format */
	ctx->format = fmt_default;
	vpix = vimc_pix_map_by_pixelformat(ctx->format.pixelformat);
	ctx->format.bytesperline = ctx->format.width * vpix->bpp;
	ctx->format.sizeimage = ctx->format.bytesperline * ctx->format.height;

	ctx->fh.instance_ctx
		= v4l2_instance_ctx_init(&dev->vdev, ctx, &queue_init);

	if (IS_ERR(ctx->fh.instance_ctx)) {
		ret = PTR_ERR(ctx->fh.instance_ctx);

		v4l2_fh_exit(&ctx->fh);
		kfree(ctx);
		return ret;
	}

	v4l2_fh_add(&ctx->fh);

	return 0;
}

static int vimc_capture_release(struct file *file)
{
	struct vimc_capture_ctx *ctx = vimc_capture_get_ctx(file);

	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);
	kfree(ctx->fh.instance_ctx);
	kfree(ctx);

	return 0;
}

int vimc_fop_mmap(struct file *file, struct vm_area_struct *vma)
{
	struct vimc_capture_ctx *ctx = vimc_capture_get_ctx(file);

	return v4l2_instance_mmap(ctx->fh.instance_ctx, vma);
}

static const struct v4l2_file_operations vimc_capture_fops = {
	.owner		= THIS_MODULE,
	.open		= vimc_capture_open,
	.release	= vimc_capture_release,
	.read           = vb2_fop_read,
	.poll		= vb2_fop_poll,
	.unlocked_ioctl = video_ioctl2,
	.mmap           = vimc_fop_mmap,
};

static void vimc_ent_capture_release(struct vimc_ent_device *ved)
{
	struct vimc_capture_device *vcapture =
		container_of(ved, struct vimc_capture_device, ved);

	media_entity_cleanup(vcapture->ved.ent);
	kfree(vcapture);
}

static void vimc_ent_capture_unregister(struct vimc_ent_device *ved)
{
	struct vimc_capture_device *vcapture =
		container_of(ved, struct vimc_capture_device, ved);

	vb2_video_unregister_device(&vcapture->vdev);
}

static void *vimc_capture_process_frame(struct media_ctx *ctx,
					struct vimc_ent_device *ved,
					const void *frame)
{
	struct vimc_capture_device *vcapture =
		container_of(ved, struct vimc_capture_device, ved);
	struct vimc_capture_ctx *vcapture_ctx =
		vimc_capture_get_ctx_for_dev(ctx, vcapture);
	struct vimc_capture_buffer *vimc_buf;
	void *vbuf;

	spin_lock(&vcapture_ctx->qlock);

	/* Get the first entry of the list */
	vimc_buf = list_first_entry_or_null(&vcapture_ctx->buf_list,
					    typeof(*vimc_buf), list);
	if (!vimc_buf) {
		spin_unlock(&vcapture_ctx->qlock);
		return ERR_PTR(-EAGAIN);
	}

	/* Remove this entry from the list */
	list_del(&vimc_buf->list);

	spin_unlock(&vcapture_ctx->qlock);

	/* Fill the buffer */
	vimc_buf->vb2.vb2_buf.timestamp = ktime_get_ns();
	vimc_buf->vb2.sequence = vcapture_ctx->sequence++;
	vimc_buf->vb2.field = vcapture_ctx->format.field;

	vbuf = vb2_plane_vaddr(&vimc_buf->vb2.vb2_buf, 0);

	memcpy(vbuf, frame, vcapture_ctx->format.sizeimage);

	/* Set it as ready */
	vb2_set_plane_payload(&vimc_buf->vb2.vb2_buf, 0,
			      vcapture_ctx->format.sizeimage);
	vb2_buffer_done(&vimc_buf->vb2.vb2_buf, VB2_BUF_STATE_DONE);
	return NULL;
}

static int vimc_capture_job_ready(struct media_ctx *ctx,
				  struct vimc_ent_device *ved)
{
	struct vimc_capture_device *vcapture =
		container_of(ved, struct vimc_capture_device, ved);
	struct vimc_capture_ctx *vcapture_ctx =
		vimc_capture_get_ctx_for_dev(ctx, vcapture);
	int ready;

	if (!vcapture_ctx)
		return 0;

	spin_lock(&vcapture_ctx->qlock);
	ready = !list_empty(&vcapture_ctx->buf_list);
	spin_unlock(&vcapture_ctx->qlock);

	return ready;
}

static struct vimc_ent_device *vimc_ent_capture_add(struct vimc_device *vimc,
						    const char *vcfg_name)
{
	struct v4l2_device *v4l2_dev = &vimc->v4l2_dev;
	struct vimc_capture_device *vcapture;
	struct video_device *vdev;
	int ret;

	/* Allocate the vimc_capture_device struct */
	vcapture = kzalloc(sizeof(*vcapture), GFP_KERNEL);
	if (!vcapture)
		return ERR_PTR(-ENOMEM);

	/* Initialize the media entity */
	vcapture->vdev.entity.name = vcfg_name;
	vcapture->vdev.entity.function = MEDIA_ENT_F_IO_V4L;
	vcapture->vdev.entity.flags = MEDIA_ENT_FL_MULTI_INSTANCE;
	vcapture->pad.flags = MEDIA_PAD_FL_SINK;
	ret = media_entity_pads_init(&vcapture->vdev.entity,
				     1, &vcapture->pad);
	if (ret)
		goto err_free_vcapture;

	/* Fill the vimc_ent_device struct */
	vcapture->ved.ent = &vcapture->vdev.entity;
	vcapture->ved.process_frame = vimc_capture_process_frame;
	vcapture->ved.vdev_get_format = vimc_capture_get_format;
	vcapture->ved.job_ready = vimc_capture_job_ready;
	vcapture->ved.dev = vimc->mdev.dev;

	/* Initialize the video_device struct */
	vdev = &vcapture->vdev;
	vdev->device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING
			  | V4L2_CAP_IO_MC;
	vdev->entity.ops = &vimc_capture_mops;
	vdev->release = video_device_release_empty;
	vdev->fops = &vimc_capture_fops;
	vdev->ioctl_ops = &vimc_capture_ioctl_ops;
	vdev->v4l2_dev = v4l2_dev;
	vdev->vfl_dir = VFL_DIR_RX;
	strscpy(vdev->name, vcfg_name, sizeof(vdev->name));
	video_set_drvdata(vdev, &vcapture->ved);

	/* Register the video_device with the v4l2 and the media framework */
	ret = video_register_device(vdev, VFL_TYPE_VIDEO, -1);
	if (ret) {
		dev_err(vimc->mdev.dev, "%s: video register failed (err=%d)\n",
			vcapture->vdev.name, ret);
		goto err_clean_m_ent;
	}

	return &vcapture->ved;

err_clean_m_ent:
	media_entity_cleanup(&vcapture->vdev.entity);
err_free_vcapture:
	kfree(vcapture);

	return ERR_PTR(ret);
}

struct vimc_ent_type vimc_capture_type = {
	.add = vimc_ent_capture_add,
	.unregister = vimc_ent_capture_unregister,
	.release = vimc_ent_capture_release
};
