// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 *
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 */

#include <linux/dma-buf.h>
#include <linux/dma-direction.h>
#include <linux/dma-mapping.h>
#include <linux/platform_device.h>
#include <linux/hashtable.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-event.h>
#include "mtk_imgsys-dev.h"
#include "mtk-img-ipi.h"
#include "mtk_header_desc.h"
#include "mtk_imgsys-trace.h"

struct fd_kva_list_t fd_kva_info_list = {
	.mymutex = __MUTEX_INITIALIZER(fd_kva_info_list.mymutex),
	.mylist = LIST_HEAD_INIT(fd_kva_info_list.mylist)
};

unsigned int nodes_num;

int mtk_imgsys_pipe_init(struct mtk_imgsys_dev *imgsys_dev,
				struct mtk_imgsys_pipe *pipe,
				const struct mtk_imgsys_pipe_desc *setting)
{
	int ret;
	u32 i;
	size_t nodes_size;

	pipe->imgsys_dev = imgsys_dev;
	pipe->desc = setting;
	pipe->nodes_enabled = 0ULL;
	pipe->nodes_streaming = 0ULL;

	atomic_set(&pipe->pipe_job_sequence, 0);
	INIT_LIST_HEAD(&pipe->pipe_job_running_list);
	INIT_LIST_HEAD(&pipe->pipe_job_pending_list);
	//spin_lock_init(&pipe->job_lock);
	//mutex_init(&pipe->job_lock);
	spin_lock_init(&pipe->pending_job_lock);
	spin_lock_init(&pipe->running_job_lock);
	mutex_init(&pipe->lock);

	nodes_num = pipe->desc->total_queues;
	nodes_size = sizeof(*pipe->nodes) * nodes_num;
	pipe->nodes = devm_kzalloc(imgsys_dev->dev, nodes_size, GFP_KERNEL);
	if (!pipe->nodes)
		return -ENOMEM;

	for (i = 0; i < nodes_num; i++) {
		pipe->nodes[i].desc = &pipe->desc->queue_descs[i];
		pipe->nodes[i].flags = pipe->nodes[i].desc->flags;
		spin_lock_init(&pipe->nodes[i].buf_list_lock);
		INIT_LIST_HEAD(&pipe->nodes[i].buf_list);

		pipe->nodes[i].crop.left = 0;
		pipe->nodes[i].crop.top = 0;
		pipe->nodes[i].crop.width =
			pipe->nodes[i].desc->frmsizeenum->stepwise.max_width;
		pipe->nodes[i].crop.height =
			pipe->nodes[i].desc->frmsizeenum->stepwise.max_height;
		pipe->nodes[i].compose.left = 0;
		pipe->nodes[i].compose.top = 0;
		pipe->nodes[i].compose.width =
			pipe->nodes[i].desc->frmsizeenum->stepwise.max_width;
		pipe->nodes[i].compose.height =
			pipe->nodes[i].desc->frmsizeenum->stepwise.max_height;
	}

	ret = mtk_imgsys_pipe_v4l2_register(pipe, &imgsys_dev->mdev,
					 &imgsys_dev->v4l2_dev);
	if (ret) {
		dev_info(pipe->imgsys_dev->dev,
			"%s: failed(%d) to create V4L2 devices\n",
			pipe->desc->name, ret);

		goto err_destroy_pipe_lock;
	}

	return 0;

err_destroy_pipe_lock:
	mutex_destroy(&pipe->lock);

	return ret;
}

int mtk_imgsys_pipe_release(struct mtk_imgsys_pipe *pipe)
{
	mtk_imgsys_pipe_v4l2_unregister(pipe);
	mutex_destroy(&pipe->lock);

	return 0;
}

int mtk_imgsys_pipe_next_job_id(struct mtk_imgsys_pipe *pipe)
{
	int global_job_id = atomic_inc_return(&pipe->pipe_job_sequence);

	return (global_job_id & 0x0000FFFF) | (pipe->desc->id << 16);
}

struct mtk_imgsys_request *mtk_imgsys_pipe_get_running_job(
						struct mtk_imgsys_pipe *pipe,
						int id)
{
	struct mtk_imgsys_request *req;
	unsigned long flag;

	spin_lock_irqsave(&pipe->running_job_lock, flag);
	list_for_each_entry(req,
			    &pipe->pipe_job_running_list, list) {
		if (req->id == id) {
			spin_unlock_irqrestore(&pipe->running_job_lock, flag);
			return req;
		}
	}
	spin_unlock_irqrestore(&pipe->running_job_lock, flag);

	return NULL;
}

void mtk_imgsys_pipe_remove_job(struct mtk_imgsys_request *req)
{
	unsigned long flag;
	struct list_head *entry;
#ifdef JOB_RUN
	struct list_head *prev, *next;
#endif

	entry = &req->list;
#ifdef JOB_RUN
	prev = entry->prev;
	next = entry->next;
#endif

	spin_lock_irqsave(&req->imgsys_pipe->running_job_lock, flag);
#ifdef JOB_RUN
	if ((req->list.next == LIST_POISON1) ||
					(req->list.prev == LIST_POISON2)) {
		dev_info(req->imgsys_pipe->imgsys_dev->dev, "%s: req-fd %d already deleted, prev(0x%lx), next(0x%lx, entry(0x%lx))",
			__func__, req->tstate.req_fd, req->list.prev, req->list.next, entry);
		spin_unlock_irqrestore(&req->imgsys_pipe->running_job_lock, flag);
		return;
	}

	if ((prev->next != entry) || (next->prev != entry)) {
		dev_info(req->imgsys_pipe->imgsys_dev->dev, "%s: req-fd %d not in list, prev->next(0x%lx), next->prev(0x%lx), entry(0x%lx)",
			__func__, req->tstate.req_fd, prev->next, next->prev, entry);
		spin_unlock_irqrestore(&req->imgsys_pipe->running_job_lock, flag);
		return;
	}

	list_del(&req->list);
#endif
	req->imgsys_pipe->num_jobs--;
	spin_unlock_irqrestore(&req->imgsys_pipe->running_job_lock, flag);

	dev_dbg(req->imgsys_pipe->imgsys_dev->dev,
		"%s:%s:req->id(%d),num of running jobs(%d) entry(%p)\n", __func__,
		req->imgsys_pipe->desc->name, req->id,
		req->imgsys_pipe->num_jobs, entry);
}

void mtk_imgsys_pipe_debug_job(struct mtk_imgsys_pipe *pipe,
			    struct mtk_imgsys_request *req)
{
	int i;

	dev_dbg(pipe->imgsys_dev->dev, "%s:%s: pipe-job(%p),id(%d)\n",
		__func__, pipe->desc->name, req, req->id);

	for (i = 0; i < pipe->desc->total_queues ; i++) {
		if (req->buf_map[i])
			dev_dbg(pipe->imgsys_dev->dev, "%s:%s:buf(%p)\n",
				pipe->desc->name, pipe->nodes[i].desc->name,
				req->buf_map[i]);
	}
}


void mtk_imgsys_pipe_job_finish(struct mtk_imgsys_request *req,
			     enum vb2_buffer_state vbf_state)
{
	struct mtk_imgsys_pipe *pipe = req->imgsys_pipe;
	struct mtk_imgsys_dev_buffer *in_buf;
	int i;
	int req_id = req->id;
	unsigned int vb2_buffer_index;

	if (req->req.state != MEDIA_REQUEST_STATE_QUEUED) {
		dev_info(pipe->imgsys_dev->dev, "%s: req %d 0x%lx flushed in state(%d)", __func__,
					req->tstate.req_fd, (unsigned long)&req->req, req->req.state);
		goto done;
	}

	in_buf = req->buf_map[MTK_IMGSYS_VIDEO_NODE_SIGDEV_NORM_OUT];

	for (i = 0; i < pipe->desc->total_queues; i++) {
		struct mtk_imgsys_dev_buffer *dev_buf = req->buf_map[i];
		struct mtk_imgsys_video_device *node;

		if (!dev_buf)
			continue;

		if (dev_buf != in_buf)
			dev_buf->vbb.vb2_buf.timestamp =
				in_buf->vbb.vb2_buf.timestamp;

		vb2_buffer_index = dev_buf->vbb.vb2_buf.index;
		node = mtk_imgsys_vbq_to_node(dev_buf->vbb.vb2_buf.vb2_queue);

		spin_lock(&node->buf_list_lock);
		list_del(&dev_buf->list);
		spin_unlock(&node->buf_list_lock);

		/*  vb2_buf is changed after below function  */
		vb2_buffer_done(&dev_buf->vbb.vb2_buf, vbf_state);

		dev_dbg(pipe->imgsys_dev->dev,
			"%s:%s:%s: return buf, idx(%d), state(%d)\n",
			__func__, pipe->desc->name, node->desc->name,
			vb2_buffer_index, vbf_state);
	}
done:
	req->tstate.time_notify2vb2done = ktime_get_boottime_ns()/1000;
	complete(&req->done);
		dev_dbg(pipe->imgsys_dev->dev,
			"[KT]%s:%d:%6lld,%6lld,%6lld,%6lld,%6lld,%6lld,%6lld,%6lld,%6lld,%6lld,%6lld,%6lld,%6lld,%6lld\n",
			__func__, req->tstate.req_fd,
			//req->tstate.time_hwenq,
			req->tstate.time_composingStart,
			req->tstate.time_composingEnd,
			req->tstate.time_qw2composer,
			req->tstate.time_compfuncStart,
			req->tstate.time_ipisendStart,
			req->tstate.time_reddonescpStart,
			req->tstate.time_doframeinfo,
			req->tstate.time_qw2runner,
			req->tstate.time_runnerStart,
			req->tstate.time_send2cmq,
			req->tstate.time_mdpcbStart,
			req->tstate.time_notifyStart,
			req->tstate.time_unmapiovaEnd,
			req->tstate.time_notify2vb2done);

	dev_dbg(pipe->imgsys_dev->dev,
		"%s:%s: finished job id(%d), vbf_state(%d)\n",
		__func__, pipe->desc->name, req_id, vbf_state);
}

// static u32 dip_pass1_fmt_get_stride(struct v4l2_pix_format_mplane *mfmt,
// 				    const struct mtk_imgsys_dev_format *fmt,
// 				    unsigned int plane)
// {
// 	unsigned int width = ALIGN(mfmt->width, 4);
// 	unsigned int pixel_bits = fmt->row_depth[0];
// 	unsigned int bpl, ppl;

// 	ppl = DIV_ROUND_UP(width * fmt->depth[0], fmt->row_depth[0]);
// 	bpl = DIV_ROUND_UP(ppl * pixel_bits, 8);

// 	return ALIGN(bpl, fmt->pass_1_align);
// }

// /* Stride that is accepted by MDP HW */
// static u32 dip_mdp_fmt_get_stride(struct v4l2_pix_format_mplane *mfmt,
// 				  const struct mtk_imgsys_dev_format *fmt,
// 				  unsigned int plane)
// #ifdef MDP_COLOR
// {
// 	enum mdp_color c = fmt->mdp_color;
// 	u32 bytesperline = (mfmt->width * fmt->row_depth[plane]) / 8;
// 	u32 stride = (bytesperline * DIP_MCOLOR_BITS_PER_PIXEL(c))
// 		/ fmt->row_depth[0];

// 	if (plane == 0)
// 		return stride;

// 	if (plane < DIP_MCOLOR_GET_PLANE_COUNT(c)) {
// 		if (DIP_MCOLOR_IS_BLOCK_MODE(c))
// 			stride = stride / 2;
// 		return stride;
// 	}

// 	return 0;
// }
// #else
// {
// 	return 0;
// }
// #endif

// static int mtk_imgsys_pipe_get_stride(struct mtk_imgsys_pipe *pipe,
// 				   struct v4l2_pix_format_mplane *mfmt,
// 				   const struct mtk_imgsys_dev_format *dfmt,
// 				   int plane, char *buf_name)
// {
// 	int bpl;

// 	if (dfmt->pass_1_align)
// 		bpl = dip_pass1_fmt_get_stride(mfmt, dfmt, plane);
// 	else
// 		bpl = dip_mdp_fmt_get_stride(mfmt, dfmt, plane);

// 	dev_dbg(pipe->imgsys_dev->dev,
// 		"%s:%s:%s: plane(%d), pixelformat(%x) width(%d), stride(%d)",
// 		__func__, pipe->desc->name, buf_name, plane, mfmt->pixelformat,
// 		mfmt->width, bpl);

// 	return bpl;
// }

void mtk_imgsys_pipe_try_fmt(struct mtk_imgsys_pipe *pipe,
			  struct mtk_imgsys_video_device *node,
			  struct v4l2_format *fmt,
			  const struct v4l2_format *ufmt,
			  const struct mtk_imgsys_dev_format *dfmt)
{
	int i;

	fmt->type = ufmt->type;
	fmt->fmt.pix_mp.width =
		clamp_val(ufmt->fmt.pix_mp.width,
			  node->desc->frmsizeenum->stepwise.min_width,
			  node->desc->frmsizeenum->stepwise.max_width);
	fmt->fmt.pix_mp.height =
		clamp_val(ufmt->fmt.pix_mp.height,
			  node->desc->frmsizeenum->stepwise.min_height,
			  node->desc->frmsizeenum->stepwise.max_height);
	fmt->fmt.pix_mp.num_planes = ufmt->fmt.pix_mp.num_planes;
	fmt->fmt.pix_mp.quantization = ufmt->fmt.pix_mp.quantization;
	fmt->fmt.pix_mp.colorspace = ufmt->fmt.pix_mp.colorspace;
	fmt->fmt.pix_mp.field = V4L2_FIELD_NONE;

	/* Only MDP 0 and MDP 1 allow the color space change */
#ifdef MDP_PORT
	if (node->desc->id != MTK_IMGSYS_VIDEO_NODE_ID_WROT_A_CAPTURE &&
	    node->desc->id != MTK_IMGSYS_VIDEO_NODE_ID_WROT_B_CAPTURE) {
		fmt->fmt.pix_mp.quantization = V4L2_QUANTIZATION_FULL_RANGE;
		fmt->fmt.pix_mp.colorspace = V4L2_COLORSPACE_DEFAULT;
	}
#endif
	fmt->fmt.pix_mp.pixelformat = dfmt->format;
	fmt->fmt.pix_mp.num_planes = dfmt->num_planes;
	fmt->fmt.pix_mp.ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT;
	fmt->fmt.pix_mp.field = V4L2_FIELD_NONE;

	for (i = 0; i < fmt->fmt.pix_mp.num_planes; ++i) {
		// unsigned int stride;
		// unsigned int sizeimage;

		if (dfmt->buffer_size) {
			fmt->fmt.pix_mp.plane_fmt[i].sizeimage =
							dfmt->buffer_size;
		} else {
			// stride = mtk_imgsys_pipe_get_stride(pipe,
			// 				&fmt->fmt.pix_mp, dfmt,
			// 				i, node->desc->name);
			// if (dfmt->pass_1_align)
			// 	sizeimage = stride * fmt->fmt.pix_mp.height;
			// else
			// 	sizeimage = DIV_ROUND_UP(stride *
			// 				 fmt->fmt.pix_mp.height
			// 				 * dfmt->depth[i],
			// 				 dfmt->row_depth[i]);

			fmt->fmt.pix_mp.plane_fmt[i].sizeimage = ufmt->fmt.pix_mp.plane_fmt[i].sizeimage;
			fmt->fmt.pix_mp.plane_fmt[i].bytesperline = ufmt->fmt.pix_mp.plane_fmt[i].bytesperline;
		}
	}

}

static void set_meta_fmt(struct mtk_imgsys_pipe *pipe,
			 struct v4l2_meta_format *fmt,
			 const struct mtk_imgsys_dev_format *dev_fmt)
{
	fmt->dataformat = dev_fmt->format;

	if (dev_fmt->buffer_size <= 0) {
		dev_dbg(pipe->imgsys_dev->dev,
			"%s: Invalid meta buf size(%u), use default(%u)\n",
			pipe->desc->name, dev_fmt->buffer_size,
			MTK_DIP_DEV_META_BUF_DEFAULT_SIZE);

		fmt->buffersize =
			MTK_DIP_DEV_META_BUF_DEFAULT_SIZE;
	} else {
		fmt->buffersize = dev_fmt->buffer_size;
	}
}

void mtk_imgsys_pipe_load_default_fmt(struct mtk_imgsys_pipe *pipe,
				   struct mtk_imgsys_video_device *node,
				   struct v4l2_format *fmt)
{
	int idx = node->desc->default_fmt_idx;

	if (idx >= node->desc->num_fmts) {
		dev_info(pipe->imgsys_dev->dev,
			"%s:%s: invalid idx(%d), must < num_fmts(%d)\n",
			__func__, node->desc->name, idx, node->desc->num_fmts);

		idx = 0;
	}

	fmt->type = node->desc->buf_type;
	if (mtk_imgsys_buf_is_meta(node->desc->buf_type)) {
		set_meta_fmt(pipe, &fmt->fmt.meta,
			     &node->desc->fmts[idx]);
	} else {
		fmt->fmt.pix_mp.width = node->desc->default_width;
		fmt->fmt.pix_mp.height = node->desc->default_height;
		mtk_imgsys_pipe_try_fmt(pipe, node, fmt, fmt,
				     &node->desc->fmts[idx]);
	}
}

const struct mtk_imgsys_dev_format*
mtk_imgsys_pipe_find_fmt(struct mtk_imgsys_pipe *pipe,
		      struct mtk_imgsys_video_device *node,
		      u32 format)
{
	int i;

	for (i = 0; i < node->desc->num_fmts; i++) {
		if (node->desc->fmts[i].format == format)
			return &node->desc->fmts[i];
	}

	return NULL;
}

bool is_desc_mode(struct mtk_imgsys_request *req)
{
	return false;
	// return (req->buf_map[MTK_IMGSYS_VIDEO_NODE_CTRLMETA_OUT]->dev_fmt->format
	// 	== V4L2_META_FMT_MTISP_DESC) ? 1 : 0;
}

void mtk_imgsys_put_dma_buf(struct dma_buf *dma_buf,
				struct dma_buf_attachment *attach,
				struct sg_table *sgt)
{
	if (!IS_ERR(dma_buf)) {
		dma_buf_unmap_attachment(attach, sgt,
			DMA_BIDIRECTIONAL);
		dma_buf_detach(dma_buf, attach);
		dma_buf_put(dma_buf);
	}
}

static void *get_kva(struct mtk_imgsys_dev_buffer *buf)
{
	struct dma_buf *dmabuf;
	void *vaddr;
	// struct header_desc *desc;
	struct iosys_map map;
	int ret;

	int fd = buf->vbb.vb2_buf.planes[0].m.fd;

	if (!fd) {
		pr_info("%s: vb2buffer fd is 0!!!", __func__);
		return NULL;
	}
	dmabuf = dma_buf_get(buf->vbb.vb2_buf.planes[0].m.fd);
	if (IS_ERR(dmabuf)) {
		pr_info("dmabuf %p", dmabuf);
		goto ERROR_PUT;
	}

	dma_buf_begin_cpu_access(dmabuf, DMA_BIDIRECTIONAL);
	ret = dma_buf_vmap(dmabuf, &map);
	vaddr = map.vaddr;
	// desc = (struct header_desc *)vaddr;

	if (ret)
		goto ERROR;

	//Keep dmabuf used in latter for put kva
	buf->dma_buf_putkva = dmabuf;


	return vaddr;

ERROR:
	dma_buf_end_cpu_access(dmabuf, DMA_BIDIRECTIONAL);
	pr_info("%s:8", __func__);
	dma_buf_put(dmabuf);
	pr_info("%s:9", __func__);
ERROR_PUT:
	return NULL;
}

static void put_kva(struct buf_va_info_t *buf_va_info)
{
	struct dma_buf *dmabuf;
	struct iosys_map map = IOSYS_MAP_INIT_VADDR((void *)buf_va_info->kva);

	dmabuf = buf_va_info->dma_buf_putkva;
	if (!IS_ERR(dmabuf)) {
		dma_buf_vunmap(dmabuf, &map);
		dma_buf_end_cpu_access(dmabuf, DMA_BIDIRECTIONAL);
		dma_buf_unmap_attachment(buf_va_info->attach, buf_va_info->sgt,
			DMA_BIDIRECTIONAL);
		dma_buf_detach(dmabuf, buf_va_info->attach);
		dma_buf_put(dmabuf);
	}
}

void flush_fd_kva_list(struct mtk_imgsys_dev *imgsys_dev)
{
	struct buf_va_info_t *buf_va_info = NULL;

	dev_dbg(imgsys_dev->dev, "%s+\n", __func__);
	mutex_lock(&(fd_kva_info_list.mymutex));
	while (!list_empty(&fd_kva_info_list.mylist)) {
		buf_va_info = vlist_node_of(fd_kva_info_list.mylist.next,
			struct buf_va_info_t);
		list_del_init(vlist_link(buf_va_info, struct buf_va_info_t));
		dev_info(imgsys_dev->dev, "%s delete fd(%d) kva(0x%lx), dma_buf_putkva(%p)\n",
				__func__, buf_va_info->buf_fd, buf_va_info->kva,
				buf_va_info->dma_buf_putkva);
		put_kva(buf_va_info);
		vfree(buf_va_info);
		buf_va_info = NULL;
	}
	mutex_unlock(&(fd_kva_info_list.mymutex));

	dev_dbg(imgsys_dev->dev, "%s -\n", __func__);
}

struct fd_kva_list_t *get_fd_kva_list(void)
{
	return &fd_kva_info_list;
}

struct buf_va_info_t *get_first_sd_buf(void)
{
	struct buf_va_info_t_list *buf_entry;

	if (list_empty(&fd_kva_info_list.mylist)) {
		pr_info("%s no buffer found\n", __func__);

		return NULL;
	}

	buf_entry = list_first_entry(&fd_kva_info_list.mylist,
				struct buf_va_info_t_list, link);

	return &buf_entry->node;
}

void mtk_imgsys_kva_cache(struct mtk_imgsys_dev_buffer *dev_buf)
{
	struct list_head *ptr = NULL;
	bool find = false;
	struct buf_va_info_t *buf_va_info;
	struct dma_buf *dbuf;

	mutex_lock(&(fd_kva_info_list.mymutex));
	list_for_each(ptr, &(fd_kva_info_list.mylist)) {
		buf_va_info = vlist_node_of(ptr, struct buf_va_info_t);
		if (buf_va_info->buf_fd == dev_buf->vbb.vb2_buf.planes[0].m.fd) {
			find = true;
			dev_buf->dma_buf_putkva = buf_va_info->dma_buf_putkva;
			break;
		}
	}
	if (find) {
		dbuf = (struct dma_buf *)buf_va_info->dma_buf_putkva;
		if (dbuf->size <= dev_buf->dataofst) {
			mutex_unlock(&(fd_kva_info_list.mymutex));
			pr_info("%s : dmabuf size (0x%zx) < offset(0x%x)\n",
				__func__, dbuf->size, dev_buf->dataofst);
			return;
		}

		dev_buf->va_daddr[0] = buf_va_info->kva + dev_buf->dataofst;
		mutex_unlock(&(fd_kva_info_list.mymutex));
		pr_debug(
			"%s : fd(%d), find kva(0x%lx), offset(0x%x) -> (0x%llx)\n",
				__func__, dev_buf->vbb.vb2_buf.planes[0].m.fd,
				buf_va_info->kva, dev_buf->dataofst,
				dev_buf->va_daddr[0]);
	} else {
		mutex_unlock(&(fd_kva_info_list.mymutex));
		dev_buf->va_daddr[0] = (u64)get_kva(dev_buf);
		dbuf = dev_buf->dma_buf_putkva;
		if (dbuf->size <= dev_buf->dataofst && dev_buf->va_daddr[0] != 0) {
			dma_buf_vunmap(dbuf, (void *)dev_buf->va_daddr[0]);
			dma_buf_end_cpu_access(dbuf, DMA_BIDIRECTIONAL);
			dma_buf_put(dbuf);
			dev_buf->va_daddr[0] = 0;
			pr_info("%s : dmabuf size (0x%zx) < offset(0x%x)\n",
				__func__, dbuf->size, dev_buf->dataofst);
			return;
		}

		buf_va_info = (struct buf_va_info_t *)
			vzalloc(sizeof(vlist_type(struct buf_va_info_t)));
		INIT_LIST_HEAD(vlist_link(buf_va_info, struct buf_va_info_t));
		if (buf_va_info == NULL) {
			pr_info("%s: null buf_va_info\n", __func__);
			return;
		}
		buf_va_info->buf_fd = dev_buf->vbb.vb2_buf.planes[0].m.fd;
		buf_va_info->kva = dev_buf->va_daddr[0];
		buf_va_info->dma_buf_putkva = (void *)dev_buf->dma_buf_putkva;

		mutex_lock(&(fd_kva_info_list.mymutex));
		list_add_tail(vlist_link(buf_va_info, struct buf_va_info_t),
		   &fd_kva_info_list.mylist);
		mutex_unlock(&(fd_kva_info_list.mymutex));
		pr_info(
			"%s : fd(%d), base kva(0x%llx), offset(0x%x), dma_buf_putkva(%p)\n",
				__func__, dev_buf->vbb.vb2_buf.planes[0].m.fd,
				dev_buf->va_daddr[0],
				dev_buf->dataofst, dev_buf->dma_buf_putkva);

		dev_buf->va_daddr[0] += dev_buf->dataofst;
	}
}

void mtk_imgsys_singledevice_ipi_params_config(struct mtk_imgsys_request *req)
{
	struct mtk_imgsys_pipe *pipe = req->imgsys_pipe;
	struct device *dev = pipe->imgsys_dev->dev;
	struct mtk_imgsys_dev_buffer *buf_in;

	dev_dbg(dev, "%s:%s: pipe-job id(%d)\n", __func__,
		pipe->desc->name, req->id);

	buf_in = req->buf_map[MTK_IMGSYS_VIDEO_NODE_SIGDEV_NORM_OUT];
	if (!buf_in)
		return;

	if (buf_in->vbb.vb2_buf.memory == VB2_MEMORY_DMABUF)
		mtk_imgsys_kva_cache(buf_in);
	/* TODO:  MMAP imgbuffer path vaddr = 0 */

	dev_dbg(dev,
		"%s : scp_daddr(0x%llx),isp_daddr(0x%llx),va_daddr(0x%llx)\n",
		__func__,
		buf_in->scp_daddr[0],
		buf_in->isp_daddr[0],
		buf_in->va_daddr[0]);

	/*getKVA*/
	if (!buf_in->va_daddr[0]) {
		pr_info("%s fail!! desc_dma is NULL !", __func__);
		return;
	}
}

void mtk_imgsys_pipe_try_enqueue(struct mtk_imgsys_pipe *pipe)
{
	struct mtk_imgsys_request *req = NULL;
	unsigned long flag;

	if (!pipe->streaming)
		return;

	spin_lock_irqsave(&pipe->pending_job_lock, flag);
	if (list_empty(&pipe->pipe_job_pending_list)) {
		spin_unlock_irqrestore(&pipe->pending_job_lock, flag);
		pr_info("%s: no requests", __func__);
		return;
	}
	req = list_first_entry(&pipe->pipe_job_pending_list, struct mtk_imgsys_request, list);
	list_del(&req->list);
	pipe->num_pending_jobs--;
	spin_unlock_irqrestore(&pipe->pending_job_lock, flag);

	spin_lock_irqsave(&pipe->running_job_lock, flag);
#ifdef JOB_RUN
	list_add_tail(&req->list,
		      &pipe->pipe_job_running_list);
#endif
	pipe->num_jobs++;
	spin_unlock_irqrestore(&pipe->running_job_lock, flag);

	mtk_imgsys_hw_enqueue(pipe->imgsys_dev, req);
	dev_dbg(pipe->imgsys_dev->dev,
		"%s:%s: pending jobs(%d), running jobs(%d)\n",
		__func__, pipe->desc->name, pipe->num_pending_jobs,
		pipe->num_jobs);
}
