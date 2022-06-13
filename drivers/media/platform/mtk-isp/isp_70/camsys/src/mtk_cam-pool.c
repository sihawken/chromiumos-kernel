// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 *
 * Author: Louis Kuo <louis.kuo@mediatek.com>
 */

#include <linux/device.h>
#include <linux/dma-iommu.h>
#include <linux/dma-mapping.h>
#include <linux/dma-buf.h>
#include <linux/mm.h>
#include <linux/remoteproc.h>
#include <linux/spinlock.h>

#include "mtk_cam.h"
#include "mtk_cam-pool.h"

#include <linux/platform_data/mtk_ccd.h>
#include <linux/rpmsg/mtk_ccd_rpmsg.h>
#include <linux/remoteproc/mtk_ccd_mem.h>
#include <uapi/linux/mtk_ccd_controls.h>

int mtk_cam_working_buf_pool_init(struct mtk_cam_ctx *ctx)
{
	int i, ret;
	void *ptr;
	dma_addr_t addr;
	struct mtk_cam_device *cam = ctx->cam;
	struct device *dev = cam->dev;
	const int working_buf_size = round_up(CQ_BUF_SIZE, PAGE_SIZE);
	const int msg_buf_size = round_up(IPI_FRAME_BUF_SIZE, PAGE_SIZE);

	INIT_LIST_HEAD(&ctx->buf_pool.cam_freelist.list);
	spin_lock_init(&ctx->buf_pool.cam_freelist.lock);
	ctx->buf_pool.cam_freelist.cnt = 0;
	ctx->buf_pool.working_buf_size = CAM_CQ_BUF_NUM * working_buf_size;
	ctx->buf_pool.msg_buf_size = CAM_CQ_BUF_NUM * msg_buf_size;

	/* working buffer */
	ptr = dma_alloc_coherent(cam->smem_dev, ctx->buf_pool.working_buf_size,
				 &addr, GFP_KERNEL);
	if (!ptr)
		return -ENOMEM;
	ctx->buf_pool.working_buf_scp_addr = addr;
	ctx->buf_pool.working_buf_va = ptr;
	dev_dbg(dev, "working buf scp addr:%pad va:%pK size %d\n",
		&addr, ptr, ctx->buf_pool.working_buf_size);
	addr = dma_map_resource(dev, addr, ctx->buf_pool.working_buf_size,
				DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
	if (dma_mapping_error(dev, addr)) {
		dev_err(dev, "failed to map scp iova\n");
		ret = -ENOMEM;
		goto fail_free_mem;
	}
	ctx->buf_pool.working_buf_iova = addr;

	/* msg buffer */
	ptr = dma_alloc_coherent(cam->smem_dev, ctx->buf_pool.msg_buf_size,
				 &addr, GFP_KERNEL);
	if (!ptr)
		return -ENOMEM;
	ctx->buf_pool.msg_buf_scp_addr = addr;
	ctx->buf_pool.msg_buf_va = ptr;
	dev_dbg(dev, "msg buf scp addr:%pad va:%pK size %d\n",
		&addr, ptr, ctx->buf_pool.msg_buf_size);

	for (i = 0; i < CAM_CQ_BUF_NUM; i++) {
		struct mtk_cam_working_buf_entry *buf = &ctx->buf_pool.working_buf[i];
		int offset, offset_msg;

		buf->ctx = ctx;
		offset = i * working_buf_size;
		offset_msg = i * msg_buf_size;

		buf->buffer.va = ctx->buf_pool.working_buf_va + offset;
		buf->buffer.iova = ctx->buf_pool.working_buf_iova + offset;
		buf->buffer.scp_addr = ctx->buf_pool.working_buf_scp_addr + offset;
		buf->buffer.size = working_buf_size;
		buf->msg_buffer.va = ctx->buf_pool.msg_buf_va + offset_msg;
		buf->msg_buffer.scp_addr = ctx->buf_pool.msg_buf_scp_addr + offset_msg;
		buf->msg_buffer.size = msg_buf_size;
		buf->s_data = NULL;

		dev_dbg(ctx->cam->dev, "%s:ctx(%d):buf(%d), iova(%pad), scp_addr (%pad)\n",
			__func__, ctx->stream_id, i, &buf->buffer.iova, &buf->buffer.scp_addr);

		/* meta buffer */
		buf->meta_buffer.size = 
			mtk_cam_get_meta_size(MTKCAM_IPI_RAW_META_STATS_1);
		ptr = dma_alloc_coherent(cam->smem_dev, buf->meta_buffer.size,
					 &addr, GFP_KERNEL);
		if (!ptr)
			return -ENOMEM;
		buf->meta_buffer.scp_addr = addr;
		buf->meta_buffer.va = ptr;
		dev_dbg(dev, "meta buf scp addr:%pad va:%pK\n", &addr, ptr);
		addr = dma_map_resource(dev, addr, buf->meta_buffer.size,
					DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
		if (dma_mapping_error(dev, addr)) {
			dev_err(dev, "failed to map scp iova\n");
			ret = -ENOMEM;
			dma_free_coherent(cam->smem_dev, buf->meta_buffer.size,
					  buf->meta_buffer.va,
					  buf->meta_buffer.scp_addr);
			buf->meta_buffer.scp_addr = 0;
			goto fail_free_mem;
		}
		buf->meta_buffer.iova = addr;

		dev_dbg(dev,
			"%s:meta_buf[%d]:va(%d),iova(%pad),scp_addr(%pad),size(%d)\n",
			__func__, i, buf->meta_buffer.va, &buf->meta_buffer.iova,
			buf->meta_buffer.scp_addr, buf->meta_buffer.size);

		list_add_tail(&buf->list_entry, &ctx->buf_pool.cam_freelist.list);
		ctx->buf_pool.cam_freelist.cnt++;
	}

	dev_info(ctx->cam->dev,
		"%s: ctx(%d): cq buffers init, freebuf cnt(%d)\n",
		__func__, ctx->stream_id, ctx->buf_pool.cam_freelist.cnt);

	return 0;
fail_free_mem:
	dma_free_coherent(cam->smem_dev, ctx->buf_pool.working_buf_size,
			  ctx->buf_pool.working_buf_va,
			  ctx->buf_pool.working_buf_scp_addr);
	ctx->buf_pool.working_buf_scp_addr = 0;

	return ret;
}

void mtk_cam_working_buf_pool_release(struct mtk_cam_ctx *ctx)
{
	struct mtk_cam_working_buf_entry *buf;
	struct mtk_ccd *ccd = ctx->cam->rproc_handle->priv;
	struct mem_obj smem;
	int i;

	/* meta buffer */
	for (i = 0; i < CAM_CQ_BUF_NUM; i++) {
		buf = &ctx->buf_pool.working_buf[i];

		smem.va = buf->meta_buffer.va;
		smem.iova = buf->meta_buffer.iova;
		smem.len = buf->meta_buffer.size;

		mtk_ccd_put_buffer(ccd, &smem);
		dev_dbg(ctx->cam->dev,
			"%s:ctx(%d):meta buffers[%d] release, mem iova(%pad), sz(%d)\n",
			__func__, ctx->stream_id, i, &smem.iova, smem.len);

		buf->meta_buffer.size = 0;
	}

	/* msg buffer */
	smem.va = ctx->buf_pool.working_buf_va;
	smem.iova = ctx->buf_pool.working_buf_iova;
	smem.len = ctx->buf_pool.working_buf_size;

	mtk_ccd_put_buffer(ccd, &smem);

	dev_dbg(ctx->cam->dev,
		"%s:ctx(%d):cq buffers release, mem iova(%pad), sz(%d)\n",
		__func__, ctx->stream_id, &smem.iova, smem.len);

	/* working buffer */
	smem.va = ctx->buf_pool.msg_buf_va;
	smem.iova = 0;
	smem.len = ctx->buf_pool.msg_buf_size;
	mtk_ccd_put_buffer(ccd, &smem);

	dev_dbg(ctx->cam->dev,
		"%s:ctx(%d):msg buffers release, mem(%p), sz(%d)\n",
		__func__, ctx->stream_id, smem.va, smem.len);

}

void
mtk_cam_working_buf_put(struct mtk_cam_working_buf_entry *buf_entry)
{
	struct mtk_cam_ctx *ctx = buf_entry->ctx;
	int cnt;

	spin_lock(&ctx->buf_pool.cam_freelist.lock);

	list_add_tail(&buf_entry->list_entry,
		      &ctx->buf_pool.cam_freelist.list);
	cnt = ++ctx->buf_pool.cam_freelist.cnt;

	spin_unlock(&ctx->buf_pool.cam_freelist.lock);

	dev_dbg(ctx->cam->dev, "%s:ctx(%d):iova(%pad), free cnt(%d)\n",
		__func__, ctx->stream_id, &buf_entry->buffer.iova, cnt);
}

struct mtk_cam_working_buf_entry*
mtk_cam_working_buf_get(struct mtk_cam_ctx *ctx)
{
	struct mtk_cam_working_buf_entry *buf_entry;
	int cnt;

	/* get from free list */
	spin_lock(&ctx->buf_pool.cam_freelist.lock);
	if (list_empty(&ctx->buf_pool.cam_freelist.list)) {
		spin_unlock(&ctx->buf_pool.cam_freelist.lock);

		dev_info(ctx->cam->dev, "%s:ctx(%d):no free buf\n",
			 __func__, ctx->stream_id);
		return NULL;
	}

	buf_entry = list_first_entry(&ctx->buf_pool.cam_freelist.list,
				     struct mtk_cam_working_buf_entry,
				     list_entry);
	list_del(&buf_entry->list_entry);
	cnt = --ctx->buf_pool.cam_freelist.cnt;
	buf_entry->ctx = ctx;

	spin_unlock(&ctx->buf_pool.cam_freelist.lock);

	dev_dbg(ctx->cam->dev, "%s:ctx(%d):iova(%pad), free cnt(%d)\n",
		__func__, ctx->stream_id, &buf_entry->buffer.iova, cnt);

	return buf_entry;
}

int mtk_cam_img_working_buf_pool_init(struct mtk_cam_ctx *ctx, int buf_num)
{
	int i;
	struct mem_obj smem;
	struct mtk_ccd *ccd;
	struct mtk_cam_video_device *vdev;
	void *mem_priv;
	int working_buf_size;
	struct dma_buf *dbuf;

	return 0;
	if (buf_num > CAM_IMG_BUF_NUM) {
		dev_info(ctx->cam->dev,
		"%s: ctx(%d): image buffers number too large(%d)\n",
		__func__, ctx->stream_id, buf_num);
		WARN_ON(1);
		return 0;
	}

	vdev = &ctx->pipe->vdev_nodes[MTK_RAW_MAIN_STREAM_OUT - MTK_RAW_SINK_NUM];
	working_buf_size = vdev->active_fmt.fmt.pix_mp.plane_fmt[0].sizeimage;
	INIT_LIST_HEAD(&ctx->img_buf_pool.cam_freeimglist.list);
	spin_lock_init(&ctx->img_buf_pool.cam_freeimglist.lock);
	ctx->img_buf_pool.cam_freeimglist.cnt = 0;
	ctx->img_buf_pool.working_img_buf_size = buf_num * working_buf_size;
	smem.len = ctx->img_buf_pool.working_img_buf_size;
	dev_info(ctx->cam->dev, "%s:ctx(%d) smem.len(%d)\n",
			__func__, ctx->stream_id, smem.len);
	ccd = (struct mtk_ccd *)ctx->cam->rproc_handle->priv;
	mem_priv = mtk_ccd_get_buffer(ccd, &smem);
	if (IS_ERR(mem_priv))
		return PTR_ERR(mem_priv);
	dbuf = mtk_ccd_get_buffer_dmabuf(ccd, mem_priv);
	ctx->img_buf_pool.working_img_buf_va = smem.va;
	ctx->img_buf_pool.working_img_buf_iova = smem.iova;

	for (i = 0; i < buf_num; i++) {
		struct mtk_cam_img_working_buf_entry *buf = &ctx->img_buf_pool.img_working_buf[i];
		int offset;

		offset = i * working_buf_size;

		buf->ctx = ctx;
		buf->img_buffer.va = ctx->img_buf_pool.working_img_buf_va + offset;
		buf->img_buffer.iova = ctx->img_buf_pool.working_img_buf_iova + offset;
		buf->img_buffer.size = working_buf_size;
		dev_info(ctx->cam->dev, "%s:ctx(%d):buf(%d), iova(0x%x)\n",
			__func__, ctx->stream_id, i, buf->img_buffer.iova);

		list_add_tail(&buf->list_entry, &ctx->img_buf_pool.cam_freeimglist.list);
		ctx->img_buf_pool.cam_freeimglist.cnt++;
	}

	dev_info(ctx->cam->dev,
		 "%s: ctx(%d): image buffers init, freebuf cnt(%d)\n",
		 __func__, ctx->stream_id, ctx->img_buf_pool.cam_freeimglist.cnt);

	return 0;
}

void mtk_cam_img_working_buf_pool_release(struct mtk_cam_ctx *ctx)
{
	struct mtk_ccd *ccd = ctx->cam->rproc_handle->priv;
	struct mem_obj smem;

	smem.va = ctx->img_buf_pool.working_img_buf_va;
	smem.iova = ctx->img_buf_pool.working_img_buf_iova;
	smem.len = ctx->img_buf_pool.working_img_buf_size;
	mtk_ccd_put_buffer(ccd, &smem);
	ctx->img_buf_pool.working_img_buf_size = 0;

	dev_info(ctx->cam->dev,
		"%s:ctx(%d):cq buffers release, mem iova(0x%x), sz(%d)\n",
		__func__, ctx->stream_id, smem.iova, smem.len);
}

void mtk_cam_img_working_buf_put(struct mtk_cam_img_working_buf_entry *buf_entry)
{
	struct mtk_cam_ctx *ctx = buf_entry->ctx;
	int cnt;

	spin_lock(&ctx->img_buf_pool.cam_freeimglist.lock);

	list_add_tail(&buf_entry->list_entry,
		      &ctx->img_buf_pool.cam_freeimglist.list);
	cnt = ++ctx->img_buf_pool.cam_freeimglist.cnt;

	spin_unlock(&ctx->img_buf_pool.cam_freeimglist.lock);

	dev_dbg(ctx->cam->dev, "%s:ctx(%d):iova(0x%x), free cnt(%d)\n",
		__func__, ctx->stream_id, buf_entry->img_buffer.iova, cnt);
}

struct mtk_cam_img_working_buf_entry*
mtk_cam_img_working_buf_get(struct mtk_cam_ctx *ctx)
{
	struct mtk_cam_img_working_buf_entry *buf_entry;
	int cnt;

	/* get from free list */
	spin_lock(&ctx->img_buf_pool.cam_freeimglist.lock);
	if (list_empty(&ctx->img_buf_pool.cam_freeimglist.list)) {
		spin_unlock(&ctx->img_buf_pool.cam_freeimglist.lock);

		dev_info(ctx->cam->dev, "%s:ctx(%d):no free buf\n",
			 __func__, ctx->stream_id);
		return NULL;
	}

	buf_entry = list_first_entry(&ctx->img_buf_pool.cam_freeimglist.list,
				     struct mtk_cam_img_working_buf_entry,
				     list_entry);
	list_del(&buf_entry->list_entry);
	cnt = --ctx->img_buf_pool.cam_freeimglist.cnt;

	spin_unlock(&ctx->img_buf_pool.cam_freeimglist.lock);

	dev_dbg(ctx->cam->dev, "%s:ctx(%d):iova(0x%x), free cnt(%d)\n",
		__func__, ctx->stream_id, buf_entry->img_buffer.iova, cnt);

	return buf_entry;
}

int mtk_cam_sv_working_buf_pool_init(struct mtk_cam_ctx *ctx)
{
	int i;

	INIT_LIST_HEAD(&ctx->buf_pool.sv_freelist.list);
	spin_lock_init(&ctx->buf_pool.sv_freelist.lock);
	ctx->buf_pool.sv_freelist.cnt = 0;

	for (i = 0; i < CAMSV_WORKING_BUF_NUM; i++) {
		struct mtk_camsv_working_buf_entry *buf = &ctx->buf_pool.sv_working_buf[i];

		buf->ctx = ctx;
		list_add_tail(&buf->list_entry,
			      &ctx->buf_pool.sv_freelist.list);
		ctx->buf_pool.sv_freelist.cnt++;
	}
	dev_info(ctx->cam->dev, "%s:ctx(%d):freebuf cnt(%d)\n", __func__,
		 ctx->stream_id, ctx->buf_pool.sv_freelist.cnt);

	return 0;
}

void
mtk_cam_sv_working_buf_put(struct mtk_camsv_working_buf_entry *buf_entry)
{
	struct mtk_cam_ctx *ctx = buf_entry->ctx;

	dev_dbg(ctx->cam->dev, "%s:ctx(%d):s\n", __func__, ctx->stream_id);

	if (!buf_entry)
		return;

	spin_lock(&ctx->buf_pool.sv_freelist.lock);
	list_add_tail(&buf_entry->list_entry,
		      &ctx->buf_pool.sv_freelist.list);
	ctx->buf_pool.sv_freelist.cnt++;
	spin_unlock(&ctx->buf_pool.sv_freelist.lock);

	dev_dbg(ctx->cam->dev, "%s:ctx(%d):e\n", __func__, ctx->stream_id);
}

struct mtk_camsv_working_buf_entry*
mtk_cam_sv_working_buf_get(struct mtk_cam_ctx *ctx)
{
	struct mtk_camsv_working_buf_entry *buf_entry;

	dev_dbg(ctx->cam->dev, "%s:ctx(%d):s\n", __func__, ctx->stream_id);

	spin_lock(&ctx->buf_pool.sv_freelist.lock);
	if (list_empty(&ctx->buf_pool.sv_freelist.list)) {
		spin_unlock(&ctx->buf_pool.sv_freelist.lock);
		return NULL;
	}

	buf_entry = list_first_entry(&ctx->buf_pool.sv_freelist.list,
				     struct mtk_camsv_working_buf_entry,
				     list_entry);
	list_del(&buf_entry->list_entry);
	ctx->buf_pool.sv_freelist.cnt--;
	spin_unlock(&ctx->buf_pool.sv_freelist.lock);

	dev_dbg(ctx->cam->dev, "%s:ctx(%d):e\n", __func__, ctx->stream_id);
	return buf_entry;
}
