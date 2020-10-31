// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 * Author: Yunfei Dong <yunfei.dong@mediatek.com>
 */

#include <linux/freezer.h>
#include <linux/interrupt.h>
#include <linux/kthread.h>

#include "mtk_vcodec_dec_pm.h"
#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_msg_queue.h"


int mtk_vdec_get_trans_size(int width, int height)
{
	if (width > 1920 || height > 1088)
		return (30 * 1024 * 1024);
	else
		return 6 * 1024 * 1024;
}

int mtk_vdec_init_msg_queue(
	struct mtk_vcodec_ctx *ctx,
	struct mtk_vdec_msg_queue *msg_queue,
	core_decode_t core_decode,
	int private_size)
{
	struct mtk_vdec_lat_buf *lat_buf;
	int i, err;

	init_waitqueue_head(&msg_queue->lat_read);
	INIT_LIST_HEAD(&msg_queue->lat_queue);
	spin_lock_init(&msg_queue->lat_lock);
	msg_queue->num_lat = 0;

	msg_queue->wdma_addr.size = mtk_vdec_get_trans_size(
		ctx->picinfo.buf_w,
		ctx->picinfo.buf_h);

	err = mtk_vcodec_mem_alloc(ctx, &msg_queue->wdma_addr);
	if (err) {
		mtk_v4l2_err("failed to allocate wdma_addr buf");
		return -ENOMEM;
	}
	msg_queue->wdma_rptr_addr = msg_queue->wdma_addr.dma_addr;
	msg_queue->wdma_wptr_addr = msg_queue->wdma_addr.dma_addr;

	for (i = 0; i < NUM_BUFFER_COUNT; i++) {
		lat_buf = &msg_queue->lat_buf[i];

		lat_buf->wdma_err_addr.size = VDEC_ERR_MAP_SZ_AVC;
		err = mtk_vcodec_mem_alloc(ctx, &lat_buf->wdma_err_addr);
		if (err) {
			mtk_v4l2_err("failed to allocate wdma_err_addr buf[%d]", i);
			return -ENOMEM;
		}

		lat_buf->slice_bc_addr.size = VDEC_LAT_SLICE_HEADER_SZ;
		err = mtk_vcodec_mem_alloc(ctx, &lat_buf->slice_bc_addr);
		if (err) {
			mtk_v4l2_err("failed to allocate wdma_addr buf[%d]", i);
			return -ENOMEM;
		}

		lat_buf->private_data = kzalloc(private_size, GFP_KERNEL);
		if (lat_buf->private_data == NULL) {
			mtk_v4l2_err("failed to allocate private_data[%d]", i);
			return -ENOMEM;
		}

		lat_buf->ctx = ctx;
		lat_buf->core_decode = core_decode;
		mtk_queue_buf_to_lat(lat_buf);
	}

	msg_queue->init_ok = true;
	return 0;
}

struct mtk_vdec_lat_buf *mtk_vdec_get_lat_buf(struct mtk_vdec_msg_queue *msg_queue)
{
	struct mtk_vdec_lat_buf *buf;
	long timeout_jiff;
	int ret;
	unsigned long flags;

	spin_lock_irqsave(&msg_queue->lat_lock, flags);
	timeout_jiff = msecs_to_jiffies(1000);
	if (list_empty(&msg_queue->lat_queue)) {
		spin_unlock_irqrestore(&msg_queue->lat_lock, flags);
		mtk_v4l2_debug(3, "lat queue is NULL, num_lat = %d", msg_queue->num_lat);
		ret = wait_event_timeout(msg_queue->lat_read,
			!list_empty(&msg_queue->lat_queue), timeout_jiff);
		if (ret <= 1)
			return NULL;
		else
			spin_lock_irqsave(&msg_queue->lat_lock, flags);
	}
	mtk_v4l2_debug(3, "lat queue is not NULL, num_core = %d", msg_queue->num_lat);

	buf = list_first_entry(&msg_queue->lat_queue, struct mtk_vdec_lat_buf, lat_list);
	mtk_v4l2_debug(3, "lat buf addr: (0x%p)", buf);
	list_del(&buf->lat_list);
	msg_queue->num_lat--;

	mtk_v4l2_debug(3, "lat num in msg queue = %d", msg_queue->num_lat);
	mtk_v4l2_debug(3, "get lat buffer info trans(0x%llx) err:0x%llx slice(0x%llx)\n",
		msg_queue->wdma_addr.dma_addr,
		buf->wdma_err_addr.dma_addr,
		buf->slice_bc_addr.dma_addr);

	spin_unlock_irqrestore(&msg_queue->lat_lock, flags);
	return buf;
}

struct mtk_vdec_lat_buf *mtk_vdec_get_core_buf(struct mtk_vcodec_dev *dev)
{
	struct mtk_vdec_lat_buf *buf;
	int ret;
	unsigned long flags;

	spin_lock_irqsave(&dev->core_lock, flags);
	if (list_empty(&dev->core_queue)) {
		spin_unlock_irqrestore(&dev->core_lock, flags);
		mtk_v4l2_debug(3, "core queue is NULL, num_core = %d", dev->num_core);
		ret = wait_event_interruptible(dev->core_read,
			!list_empty(&dev->core_queue));
		if (ret)
			return NULL;
		else
			spin_lock_irqsave(&dev->core_lock, flags);
	}
	mtk_v4l2_debug(3, "core queue is not NULL, num_core = %d", dev->num_core);

	buf = list_first_entry(&dev->core_queue, struct mtk_vdec_lat_buf, core_list);
	mtk_v4l2_debug(3, "get core buf addr: (0x%lx)", (unsigned long)buf);
	list_del(&buf->core_list);
	dev->num_core--;
	spin_unlock_irqrestore(&dev->core_lock, flags);
	return buf;
}

void mtk_queue_buf_to_lat(struct mtk_vdec_lat_buf *buf)
{
	struct mtk_vdec_msg_queue *msg_queue = &buf->ctx->msg_queue;
	unsigned long flags;

	spin_lock_irqsave(&msg_queue->lat_lock, flags);
	list_add_tail(&buf->lat_list, &msg_queue->lat_queue);
	msg_queue->num_lat++;
	wake_up_all(&msg_queue->lat_read);
	mtk_v4l2_debug(3, "queue buf addr: (0x%lx) lat num = %d", (unsigned long)buf, msg_queue->num_lat);
	spin_unlock_irqrestore(&msg_queue->lat_lock, flags);
}

void mtk_queue_buf_to_core(struct mtk_vcodec_dev *dev,
	struct mtk_vdec_lat_buf *buf)
{
	unsigned long flags;

	spin_lock_irqsave(&dev->core_lock, flags);
	list_add_tail(&buf->core_list, &dev->core_queue);
	dev->num_core++;
	wake_up_all(&dev->core_read);
	mtk_v4l2_debug(3, "queu buf addr: (0x%lx)", (unsigned long)buf);
	spin_unlock_irqrestore(&dev->core_lock, flags);
}

void mtk_update_ube_rptr(struct mtk_vdec_msg_queue *msg_queue,
	uint64_t ube_rptr)
{
	unsigned long flags;

	spin_lock_irqsave(&msg_queue->lat_lock, flags);
	msg_queue->wdma_rptr_addr = ube_rptr;
	mtk_v4l2_debug(3, "updata ube rprt (0x%llx)", ube_rptr);
	spin_unlock_irqrestore(&msg_queue->lat_lock, flags);
}

void mtk_update_ube_wptr(struct mtk_vdec_msg_queue *msg_queue,
	uint64_t ube_wptr)
{
	unsigned long flags;

	spin_lock_irqsave(&msg_queue->lat_lock, flags);
	msg_queue->wdma_wptr_addr = ube_wptr + msg_queue->wdma_addr.dma_addr;
	mtk_v4l2_debug(3, "updata ube wprt: (0x%llx 0x%llx) offset: 0x%llx",
		msg_queue->wdma_rptr_addr,
		msg_queue->wdma_wptr_addr,
		ube_wptr);
	spin_unlock_irqrestore(&msg_queue->lat_lock, flags);
}

void mtk_lat_buf_is_full(struct mtk_vdec_msg_queue *msg_queue)
{
	wait_event(msg_queue->lat_read, (msg_queue->num_lat == NUM_BUFFER_COUNT));
	mtk_v4l2_debug(0, "lat buf num: (0x%lx)", msg_queue->num_lat);
}

void mtk_deinit_msg_queue(
	struct mtk_vcodec_ctx *ctx,
	struct mtk_vdec_msg_queue *msg_queue)
{
	struct mtk_vdec_lat_buf *lat_buf;
	struct mtk_vcodec_mem *mem = NULL;
	int i;

	mem = &msg_queue->wdma_addr;
	if (mem->va)
		mtk_vcodec_mem_free(ctx, mem);
	for (i = 0; i < NUM_BUFFER_COUNT; i++) {
		lat_buf = &msg_queue->lat_buf[i];

		mem = &lat_buf->wdma_err_addr;
		if (mem->va)
			mtk_vcodec_mem_free(ctx, mem);

		mem = &lat_buf->slice_bc_addr;
		if (mem->va)
			mtk_vcodec_mem_free(ctx, mem);

		if (lat_buf->private_data)
			kfree(lat_buf->private_data);
	}

	msg_queue->init_ok = false;
}

void mtk_vdec_core_unlock(struct mtk_vcodec_ctx *ctx)
{
	mutex_unlock(&ctx->dev->dec_mutex[MTK_VDEC_CORE]);
}

void mtk_vdec_core_lock(struct mtk_vcodec_ctx *ctx)
{
	mutex_lock(&ctx->dev->dec_mutex[MTK_VDEC_CORE]);
}

int mtk_vdec_core(void *data)
{
	struct mtk_vcodec_dev *dev = data;
	struct mtk_vdec_lat_buf *lat_buf;
	struct mtk_vcodec_ctx *ctx;

	set_freezable();
	for (;;) {
		try_to_freeze();
		if (kthread_should_stop())
			break;

		lat_buf = mtk_vdec_get_core_buf(dev);
		if (lat_buf == NULL)
			continue;

		ctx = lat_buf->ctx;
		mtk_vdec_core_lock(ctx);
		mtk_vcodec_set_curr_ctx(dev, ctx, MTK_VDEC_CORE);
		mtk_vcodec_dec_pw_on(dev, MTK_VDEC_CORE);
		mtk_vcodec_dec_clock_on(dev, MTK_VDEC_CORE);
		if (!lat_buf->core_decode)
			mtk_v4l2_err("core decode is NULL.\n");
		else
			lat_buf->core_decode(lat_buf);
		mtk_vcodec_dec_clock_off(dev, MTK_VDEC_CORE);
		mtk_vcodec_dec_pw_off(dev, MTK_VDEC_CORE);
		mtk_vcodec_set_curr_ctx(dev, NULL, MTK_VDEC_CORE);
		mtk_vdec_core_unlock(ctx);

		mtk_queue_buf_to_lat(lat_buf);
	}

	mtk_v4l2_debug(3, "Video Capture Thread End\n");
	return 0;
}

