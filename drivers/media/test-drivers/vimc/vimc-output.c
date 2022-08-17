// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * vimc-output.c Virtual Media Controller Driver
 *
 * Copyright (C) 2022 Yunke Cao <yunkec@google.com>
 */

#include <media/v4l2-ioctl.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-dma-contig.h>
#include <media/videobuf2-vmalloc.h>

#include "vimc-common.h"
#include "vimc-streamer.h"

struct vimc_output_device {
	struct vimc_ent_device ved;
	struct video_device vdev;
	struct v4l2_pix_format format;
	u32 src_code;
	struct vb2_queue queue;
	struct list_head buf_list;
	u8 *frame;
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
	struct media_pad pad;
};

static const struct v4l2_pix_format fmt_default = {
	.width = 640,
	.height = 480,
	.pixelformat = V4L2_PIX_FMT_RGB24,
	.field = V4L2_FIELD_NONE,
	.colorspace = V4L2_COLORSPACE_SRGB,
};

struct vimc_output_buffer {
	/*
	 * struct vb2_v4l2_buffer must be the first element
	 * the videobuf2 framework will allocate this struct based on
	 * buf_struct_size and use the first sizeof(struct vb2_buffer) bytes of
	 * memory as a vb2_buffer
	 */
	struct vb2_v4l2_buffer vb2;
	struct list_head list;
};

static int vimc_output_querycap(struct file *file, void *priv,
				struct v4l2_capability *cap)
{
	strscpy(cap->driver, VIMC_PDEV_NAME, sizeof(cap->driver));
	strscpy(cap->card, KBUILD_MODNAME, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
		 "platform:%s", VIMC_PDEV_NAME);

	return 0;
}

static void vimc_output_get_format(struct vimc_ent_device *ved,
				   struct v4l2_pix_format *fmt)
{
	struct vimc_output_device *voutput = container_of(ved, struct vimc_output_device,
						    ved);

	*fmt = voutput->format;
}

static int vimc_output_g_fmt_vid_out(struct file *file, void *priv,
				     struct v4l2_format *f)
{
	struct vimc_output_device *voutput = video_drvdata(file);

	f->fmt.pix = voutput->format;

	return 0;
}

static int vimc_output_try_fmt_vid_out(struct file *file, void *priv,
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

static int vimc_output_s_fmt_vid_out(struct file *file, void *priv,
				     struct v4l2_format *f)
{
	struct vimc_output_device *voutput = video_drvdata(file);
	int ret;

	/* Do not change the format while stream is on */
	if (vb2_is_busy(&voutput->queue))
		return -EBUSY;

	ret = vimc_output_try_fmt_vid_out(file, priv, f);
	if (ret)
		return ret;

	dev_dbg(voutput->ved.dev, "%s: format update: "
		"old:%dx%d (0x%x, %d, %d, %d, %d) "
		"new:%dx%d (0x%x, %d, %d, %d, %d)\n", voutput->vdev.name,
		/* old */
		voutput->format.width, voutput->format.height,
		voutput->format.pixelformat, voutput->format.colorspace,
		voutput->format.quantization, voutput->format.xfer_func,
		voutput->format.ycbcr_enc,
		/* new */
		f->fmt.pix.width, f->fmt.pix.height,
		f->fmt.pix.pixelformat,	f->fmt.pix.colorspace,
		f->fmt.pix.quantization, f->fmt.pix.xfer_func,
		f->fmt.pix.ycbcr_enc);

	voutput->format = f->fmt.pix;

	return 0;
}

static int vimc_output_enum_fmt_vid_out(struct file *file, void *priv,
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

static int vimc_output_enum_framesizes(struct file *file, void *fh,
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

static const struct v4l2_file_operations vimc_output_fops = {
	.owner		= THIS_MODULE,
	.open		= v4l2_fh_open,
	.release	= vb2_fop_release,
	.read           = vb2_fop_read,
	.poll		= vb2_fop_poll,
	.unlocked_ioctl = video_ioctl2,
	.mmap           = vb2_fop_mmap,
};

static const struct v4l2_ioctl_ops vimc_output_ioctl_ops = {
	.vidioc_querycap = vimc_output_querycap,

	.vidioc_g_fmt_vid_out = vimc_output_g_fmt_vid_out,
	.vidioc_s_fmt_vid_out = vimc_output_s_fmt_vid_out,
	.vidioc_try_fmt_vid_out = vimc_output_try_fmt_vid_out,
	.vidioc_enum_fmt_vid_out = vimc_output_enum_fmt_vid_out,
	.vidioc_enum_framesizes = vimc_output_enum_framesizes,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
};

static void vimc_output_return_all_buffers(struct vimc_output_device *voutput,
					   enum vb2_buffer_state state)
{
	struct vimc_output_buffer *vbuf, *node;

	spin_lock(&voutput->qlock);

	list_for_each_entry_safe(vbuf, node, &voutput->buf_list, list) {
		list_del(&vbuf->list);
		vb2_buffer_done(&vbuf->vb2.vb2_buf, state);
	}

	spin_unlock(&voutput->qlock);
}

static int vimc_output_start_streaming(struct vb2_queue *vq, unsigned int count)
{
	struct vimc_output_device *voutput = vb2_get_drv_priv(vq);

	voutput->sequence = 0;
	voutput->frame = vmalloc(voutput->format.sizeimage);
	if (!voutput->frame)
		return -ENOMEM;

	return 0;
}

/*
 * Stop the stream engine. Any remaining buffers in the stream queue are
 * dequeued and passed on to the vb2 framework marked as STATE_ERROR.
 */
static void vimc_output_stop_streaming(struct vb2_queue *vq)
{
	struct vimc_output_device *voutput = vb2_get_drv_priv(vq);

	/* Release all active buffers */
	vimc_output_return_all_buffers(voutput, VB2_BUF_STATE_ERROR);

	vfree(voutput->frame);
}

static void vimc_output_buf_queue(struct vb2_buffer *vb2_buf)
{
	struct vimc_output_device *voutput = vb2_get_drv_priv(vb2_buf->vb2_queue);
	struct vimc_output_buffer *buf = container_of(vb2_buf,
						struct vimc_output_buffer,
						vb2.vb2_buf);

	spin_lock(&voutput->qlock);
	list_add_tail(&buf->list, &voutput->buf_list);
	spin_unlock(&voutput->qlock);
}

static int vimc_output_queue_setup(struct vb2_queue *vq,
				   unsigned int *nbuffers,
				   unsigned int *nplanes,
				   unsigned int sizes[],
				   struct device *alloc_devs[])
{
	struct vimc_output_device *voutput = vb2_get_drv_priv(vq);

	if (*nplanes)
		return sizes[0] < voutput->format.sizeimage ? -EINVAL : 0;
	/* We don't support multiplanes for now */
	*nplanes = 1;
	sizes[0] = voutput->format.sizeimage;

	return 0;
}

static int vimc_output_buffer_prepare(struct vb2_buffer *vb)
{
	struct vimc_output_device *voutput = vb2_get_drv_priv(vb->vb2_queue);
	unsigned long size = voutput->format.sizeimage;

	if (vb2_plane_size(vb, 0) < size) {
		dev_err(voutput->ved.dev, "%s: buffer too small (%lu < %lu)\n",
			voutput->vdev.name, vb2_plane_size(vb, 0), size);
		return -EINVAL;
	}
	return 0;
}

static const struct vb2_ops vimc_output_qops = {
	.start_streaming	= vimc_output_start_streaming,
	.stop_streaming		= vimc_output_stop_streaming,
	.buf_queue		= vimc_output_buf_queue,
	.queue_setup		= vimc_output_queue_setup,
	.buf_prepare		= vimc_output_buffer_prepare,
	/*
	 * Since q->lock is set we can use the standard
	 * vb2_ops_wait_prepare/finish helper functions.
	 */
	.wait_prepare		= vb2_ops_wait_prepare,
	.wait_finish		= vb2_ops_wait_finish,
};

static const struct media_entity_operations vimc_output_mops = {
	.link_validate		= vimc_vdev_link_validate,
};

static void vimc_output_release(struct vimc_ent_device *ved)
{
	struct vimc_output_device *voutput =
		container_of(ved, struct vimc_output_device, ved);

	media_entity_cleanup(voutput->ved.ent);
	kfree(voutput);
}

static void vimc_output_unregister(struct vimc_ent_device *ved)
{
	struct vimc_output_device *voutput =
		container_of(ved, struct vimc_output_device, ved);

	vb2_video_unregister_device(&voutput->vdev);
}

static void *vimc_output_process_frame(struct vimc_ent_device *ved,
				       const void *frame)
{
	struct vimc_output_device *voutput = container_of(ved, struct vimc_output_device,
						    ved);
	struct vimc_output_buffer *vimc_buf;
	void *vbuf;

	spin_lock(&voutput->qlock);

	/* Get the first entry of the list */
	vimc_buf = list_first_entry_or_null(&voutput->buf_list,
					    typeof(*vimc_buf), list);
	if (!vimc_buf) {
		spin_unlock(&voutput->qlock);
		return ERR_PTR(-EAGAIN);
	}

	/* Remove this entry from the list */
	list_del(&vimc_buf->list);

	spin_unlock(&voutput->qlock);

	vbuf = vb2_plane_vaddr(&vimc_buf->vb2.vb2_buf, 0);

	memcpy(voutput->frame, vbuf, voutput->format.sizeimage);

	/* Set it as ready */
	vb2_set_plane_payload(&vimc_buf->vb2.vb2_buf, 0,
			      voutput->format.sizeimage);
	vb2_buffer_done(&vimc_buf->vb2.vb2_buf, VB2_BUF_STATE_DONE);

	return voutput->frame;
}

static struct vimc_ent_device *vimc_output_add(struct vimc_device *vimc,
					       const char *vcfg_name)
{
	struct v4l2_device *v4l2_dev = &vimc->v4l2_dev;
	const struct vimc_pix_map *vpix;
	struct vimc_output_device *voutput;
	struct video_device *vdev;
	struct vb2_queue *q;
	int ret;

	voutput = kzalloc(sizeof(*voutput), GFP_KERNEL);
	if (!voutput)
		return ERR_PTR(-ENOMEM);

	/* Initialize the media entity */
	voutput->vdev.entity.name = vcfg_name;
	voutput->vdev.entity.function = MEDIA_ENT_F_IO_V4L;
	voutput->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&voutput->vdev.entity,
				     1, &voutput->pad);
	if (ret)
		goto err_free_voutput;

	/* Initialize the lock */
	mutex_init(&voutput->lock);

	/* Initialize the vb2 queue */
	q = &voutput->queue;
	q->type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	q->io_modes = VB2_MMAP | VB2_DMABUF;
	if (vimc_allocator == VIMC_ALLOCATOR_VMALLOC)
		q->io_modes |= VB2_USERPTR;
	q->drv_priv = voutput;
	q->buf_struct_size = sizeof(struct vimc_output_buffer);
	q->ops = &vimc_output_qops;
	q->mem_ops = vimc_allocator == VIMC_ALLOCATOR_DMA_CONTIG
		   ? &vb2_dma_contig_memops : &vb2_vmalloc_memops;
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	q->min_buffers_needed = 2;
	q->lock = &voutput->lock;
	q->dev = v4l2_dev->dev;

	ret = vb2_queue_init(q);
	if (ret) {
		dev_err(vimc->mdev.dev, "%s: vb2 queue init failed (err=%d)\n",
			vcfg_name, ret);
		goto err_clean_m_ent;
	}

	/* Initialize buffer list and its lock */
	INIT_LIST_HEAD(&voutput->buf_list);
	spin_lock_init(&voutput->qlock);

	/* Set default frame format */
	voutput->format = fmt_default;
	vpix = vimc_pix_map_by_pixelformat(voutput->format.pixelformat);
	voutput->format.bytesperline = voutput->format.width * vpix->bpp;
	voutput->format.sizeimage = voutput->format.bytesperline *
				 voutput->format.height;

	/* Fill the vimc_ent_device struct */
	voutput->ved.ent = &voutput->vdev.entity;
	voutput->ved.process_frame = vimc_output_process_frame;
	voutput->ved.vdev_get_format = vimc_output_get_format;
	voutput->ved.dev = vimc->mdev.dev;

	/* Initialize the video_device struct */
	vdev = &voutput->vdev;
	vdev->device_caps = V4L2_CAP_VIDEO_OUTPUT | V4L2_CAP_STREAMING
			  | V4L2_CAP_IO_MC;
	vdev->entity.ops = &vimc_output_mops;
	vdev->release = video_device_release_empty;
	vdev->fops = &vimc_output_fops;
	vdev->ioctl_ops = &vimc_output_ioctl_ops;
	vdev->lock = &voutput->lock;
	vdev->queue = q;
	vdev->v4l2_dev = v4l2_dev;
	vdev->vfl_dir = VFL_DIR_TX;
	strscpy(vdev->name, vcfg_name, sizeof(vdev->name));
	video_set_drvdata(vdev, &voutput->ved);

	/* Register the video_device with the v4l2 and the media framework */
	ret = video_register_device(vdev, VFL_TYPE_VIDEO, -1);
	if (ret) {
		dev_err(vimc->mdev.dev, "%s: video register failed (err=%d)\n",
			voutput->vdev.name, ret);
		goto err_clean_m_ent;
	}

	return &voutput->ved;

err_clean_m_ent:
	media_entity_cleanup(&voutput->vdev.entity);
err_free_voutput:
	kfree(voutput);

	return ERR_PTR(ret);
}

struct vimc_ent_type vimc_output_type = {
	.add = vimc_output_add,
	.unregister = vimc_output_unregister,
	.release = vimc_output_release
};
