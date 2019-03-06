// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2015 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/device.h>
#include <linux/kdev_t.h>

#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include <linux/mm_types.h>
#include <linux/mm.h>
#include <linux/jiffies.h>
#include <linux/sched.h>
#include <linux/uaccess.h>
#include <asm/page.h>
#include <linux/vmalloc.h>
#include <linux/interrupt.h>
#include <linux/wait.h>

#include <linux/of_platform.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/of_device.h>

#include "mtk_fd.h"
#include "mtk_fd-core.h"

#include <linux/remoteproc.h>
#include <linux/platform_data/mtk_scp.h>

#include <linux/pm_runtime.h>
#include <linux/clk.h>

#ifdef CONFIG_PM_WAKELOCKS
#include <linux/pm_wakeup.h>
#else
#include <linux/wakelock.h>
#endif

#define FD_DEVNAME	"mtk-fd"

static const struct of_device_id mtk_fd_of_ids[] = {
	/* Remider: Add this device node manually in .dtsi */
	{ .compatible = "mediatek,fd", },
	{}
};

static void mtk_fd_prepare_enable_ccf_clock(struct mtk_fd_drv_dev *fd_hw_dev)
{
	int ret;

	pm_runtime_get_sync(fd_hw_dev->larb_dev);
	ret = clk_prepare_enable(fd_hw_dev->fd_clk);
	if (ret)
		dev_err(&fd_hw_dev->pdev->dev,
			"cannot prepare and enable CG_IMGSYS_FD clock\n");
}

static void mtk_fd_disable_unprepare_ccf_clock(struct mtk_fd_drv_dev *fd_hw_dev)
{
	clk_disable_unprepare(fd_hw_dev->fd_clk);
}

static int mtk_fd_clk_ctrl(struct mtk_fd_drv_dev *fd_hw_dev, int en)
{
	if (en)
		mtk_fd_prepare_enable_ccf_clock(fd_hw_dev);
	else
		mtk_fd_disable_unprepare_ccf_clock(fd_hw_dev);

	dev_dbg(&fd_hw_dev->pdev->dev, "clock en: %d\n", en);

	return 0;
}

static int mtk_fd_wait_irq(struct mtk_fd_drv_dev *fd_hw_dev)
{
	int timeout;

	timeout = wait_event_interruptible_timeout
		(fd_hw_dev->wq,
		 (fd_hw_dev->fd_irq_result & FD_IRQ_MASK),
		 mtk_fd_us_to_jiffies(15 * 1000000));

	if (timeout == 0) {
		dev_err(&fd_hw_dev->pdev->dev,
			"%s timeout, %d\n",
			__func__, fd_hw_dev->fd_irq_result);
		return -EAGAIN;
	}

	dev_dbg(&fd_hw_dev->pdev->dev, "irq_res: 0x%8x\n",
		fd_hw_dev->fd_irq_result);

	if (timeout != 0 && !(fd_hw_dev->fd_irq_result & FD_IRQ_MASK)) {
		dev_err(&fd_hw_dev->pdev->dev,
			"%s interrupted by system signal, return value(%d)\n",
			__func__, timeout);
		return -ERESTARTSYS;
	}

	if (!(fd_hw_dev->fd_irq_result & FD_IRQ_MASK)) {
		dev_err(&fd_hw_dev->pdev->dev,
			"%s Not FD, %d\n",
			__func__, fd_hw_dev->fd_irq_result);
		return -1;
	}

	fd_hw_dev->fd_irq_result = 0;

	return 0;
}

int mtk_fd_send_ipi_init(struct platform_device *pdev,
			 struct fd_buffer *scp_mem)
{
	struct ipi_message fd_init_msg;

	fd_init_msg.cmd_id = FD_CMD_INIT;
	fd_init_msg.fd_manager = *scp_mem;

	scp_ipi_send(pdev, SCP_IPI_FD_CMD, &fd_init_msg, sizeof(fd_init_msg),
		     0);

	return 0;
}

int mtk_fd_send_ipi_cmd(struct platform_device *pdev,
			struct v4l2_fd_param *fd_param)
{
	struct ipi_message fd_ipi_msg;

	fd_ipi_msg.cmd_id = FD_CMD_ENQ;
	fd_ipi_msg.fd_param = *fd_param;

	scp_ipi_send(pdev, SCP_IPI_FD_CMD, &fd_ipi_msg, sizeof(fd_ipi_msg), 0);

	return 0;
}

static irqreturn_t mtk_fd_irq(int irq, void *dev_addr)
{
	struct mtk_fd_drv_dev *fd_hw_dev;

	fd_hw_dev = (struct mtk_fd_drv_dev *)dev_addr;
	fd_hw_dev->fd_irq_result = FD_RD32(fd_hw_dev->fd_base + FD_INT);
	wake_up_interruptible(&fd_hw_dev->wq);

	return IRQ_HANDLED;
}

int mtk_fd_do_callback(struct mtk_fd_drv_dev *fd_hw_dev,
		       unsigned int frame_state)
{
	struct mtk_fd_ctx_finish_param fparam;
	struct mtk_isp_fd_drv_data *drv_data;
	struct device *dev;
	int ret = 0;

	drv_data = mtk_fd_hw_dev_to_drv(fd_hw_dev);
	dev = &drv_data->fd_hw_dev.pdev->dev;

	fparam.state = frame_state;
	fparam.frame_id = fd_hw_dev->fd_ctx.frame_id;
	dev_dbg(dev, "frame_id(%d)\n", fparam.frame_id);

	if (drv_data->fd_dev.ctx.ops && drv_data->fd_dev.ctx.ops->finish) {
		ret = drv_data->fd_dev.ctx.ops->finish
			(&drv_data->fd_dev.ctx, &fparam);
		if (ret)
			dev_err(dev, "frame_id(%d), finish op failed: %d\n",
				fparam.frame_id, ret);
		else
			fd_hw_dev->state = FD_CBD;
	} else {
		dev_err(dev, "f_id(%d), null op finish()\n", fparam.frame_id);
		ret = -1;
	}
	return ret;
}

int mtk_fd_dequeue(struct mtk_fd_drv_dev *fd_hw_dev,
		   struct v4l2_fd_param *fd_param)
{
	struct mtk_isp_fd_drv_data *drv_data;
	struct fd_user_output *fd_output;
	u32 num = 0, i = 0;

	dev_dbg(&fd_hw_dev->pdev->dev, "-E. %s.\n", __func__);

	if ((uint64_t)fd_hw_dev->fd_base < VA_OFFSET) {
		dev_info(&fd_hw_dev->pdev->dev,
			 "-X. %s. fd_base_error: %p\n",
			 __func__, fd_hw_dev->fd_base);
		return -1;
	}

	num = FD_RD32(fd_hw_dev->fd_base + FD_RESULT);
	FD_WR32(0x0, fd_hw_dev->fd_base + FD_INT_EN);
	fd_output = (struct fd_user_output *)fd_param->fd_user_result.va;
	fd_output->face_number = num;

	drv_data = mtk_fd_hw_dev_to_drv(fd_hw_dev);
	if ((uint64_t)drv_data < VA_OFFSET) {
		dev_dbg(&fd_hw_dev->pdev->dev,
			"-X. %s. fd_base_error\n", __func__);
		return -1;
	}
	mtk_fd_do_callback(fd_hw_dev, MTK_FD_CTX_FRAME_DATA_DONE);

	for (i = 0; i < num; i++) {
		dev_dbg(&fd_hw_dev->pdev->dev,
			"id:%d, typ:%d, x0:%d, y0:%d, x1:%d, y1:%d, fcv:0x%x\n",
			fd_output->face[i].face_idx,
			fd_output->face[i].type,
			fd_output->face[i].x0,
			fd_output->face[i].y0,
			fd_output->face[i].x1,
			fd_output->face[i].y1,
			fd_output->face[i].fcv);
	}
	dev_dbg(&fd_hw_dev->pdev->dev, "-X. %s.\n", __func__);
	return 0;
}

int mtk_fd_manager_buf_init(struct mtk_fd_drv_dev *fd_hw_dev)
{
	struct fd_manager_ctx *manager_ctx;

	manager_ctx = (struct fd_manager_ctx *)fd_hw_dev->fd_ctx.scp_mem.va;
	manager_ctx->rs_result = fd_hw_dev->fd_ctx.rs_result;

	return 0;
}

int mtk_fd_alloc_rs_buf(struct mtk_fd_drv_dev *fd_hw_dev)
{
	u64 va = 0;
	dma_addr_t dma_handle = 0;
	u32 size = RS_BUF_SIZE_MAX;

	va = (uint64_t)dma_alloc_coherent(&fd_hw_dev->pdev->dev, size,
	&dma_handle, GFP_KERNEL);

	dev_dbg(&fd_hw_dev->pdev->dev, "rsbuffer size: %u\n", size);
	dev_dbg(&fd_hw_dev->pdev->dev, "va = 0x%llx, iova = 0x%x\n", va,
		dma_handle);

	if (va == 0) {
		dev_err(&fd_hw_dev->pdev->dev, "dma_alloc null va!\n");
		return -1;
	}

	memset((uint8_t *)va, 0, size);

	fd_hw_dev->fd_ctx.rs_result.va = va;
	fd_hw_dev->fd_ctx.rs_result.iova = dma_handle;

	return 0;
}

int mtk_fd_get_reserve_mem(struct mtk_fd_drv_dev *fd_hw_dev)
{
	phys_addr_t scp_mem_pa;
	u64 scp_mem_va;
	u32 scp_mem_iova;
	u32 size = 0, size_align = 0;
	struct sg_table *sgt;
	int n_pages = 0, i = 0, ret = 0;
	struct page **pages = NULL;
	struct mtk_fd_drv_ctx *fd_ctx;
	struct platform_device *pdev = fd_hw_dev->pdev;

	fd_ctx = &fd_hw_dev->fd_ctx;

	scp_mem_iova = 0;
	scp_mem_va = scp_get_reserve_mem_virt(SCP_FD_MEM_ID);
	scp_mem_pa = scp_get_reserve_mem_phys(SCP_FD_MEM_ID);
	size = (u32)scp_get_reserve_mem_size(SCP_FD_MEM_ID);

	dev_dbg(&pdev->dev, "fd_scp_mem va: 0x%llx, pa: 0x%llx, sz:0x%x\n",
		scp_mem_va, (u64)scp_mem_pa, size);

	if (scp_mem_va != 0 && size > 0)
		memset((void *)scp_mem_va, 0, size);

	/* get iova */
	sgt = &fd_ctx->sgtable;
	sg_alloc_table(sgt, 1, GFP_KERNEL);

	size_align = round_up(size, PAGE_SIZE);
	n_pages = size_align >> PAGE_SHIFT;

	pages = kmalloc_array(n_pages, sizeof(struct page *), GFP_KERNEL);

	for (i = 0; i < n_pages; i++)
		pages[i] = phys_to_page(scp_mem_pa + i * PAGE_SIZE);
	ret = sg_alloc_table_from_pages(sgt, pages, n_pages,
					0, size_align, GFP_KERNEL);

	if (ret) {
		dev_err(&pdev->dev, "failed to get allocate sg table\n");
		kfree(pages);
		return ret;
	}

	dma_map_sg_attrs(&pdev->dev, sgt->sgl, sgt->nents,
			 DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
	scp_mem_iova = sg_dma_address(sgt->sgl);
	kfree(pages);

	dev_dbg(&fd_hw_dev->pdev->dev, "scpmem size:%u,0x%X\n", size, size);
	dev_dbg(&fd_hw_dev->pdev->dev, "pa:0x%08X\n", (u32)scp_mem_pa);
	dev_dbg(&fd_hw_dev->pdev->dev, "va:0x%16llX\n", (u64)scp_mem_va);
	dev_dbg(&fd_hw_dev->pdev->dev, "iova:0x%08X\n", (u32)scp_mem_iova);

	fd_ctx->scp_mem.pa = scp_mem_pa;
	fd_ctx->scp_mem.va = scp_mem_va;
	fd_ctx->scp_mem.iova = scp_mem_iova;

	return 0;
}

int mtk_fd_load_vpu(struct mtk_fd_drv_dev *fd_hw_dev)
{
	struct mtk_fd_drv_ctx *fd_ctx;
	int ret = 0;
	phandle rproc_phandle;

	fd_ctx = &fd_hw_dev->fd_ctx;

	/* init vpu */
	fd_ctx->vpu_pdev = scp_get_pdev(fd_hw_dev->pdev);

	if (!fd_ctx->vpu_pdev) {
		dev_err(&fd_hw_dev->pdev->dev,
			"Failed to get VPU device\n");
		return -EINVAL;
	}

	if (of_property_read_u32(fd_hw_dev->pdev->dev.of_node,
				 "mediatek,scp", &rproc_phandle)) {
		dev_err(&fd_hw_dev->pdev->dev,
			"Could not get scp device\n");
		return -EINVAL;
	}

	fd_ctx->rproc_handle = rproc_get_by_phandle(rproc_phandle);

	if (!fd_ctx->rproc_handle) {
		dev_err(&fd_hw_dev->pdev->dev,
			"Could not get FD's rproc_handle\n");
		return -EINVAL;
	}

	dev_info(&fd_hw_dev->pdev->dev, "FD rproc_phandle: %llx",
		 (unsigned long long)fd_ctx->rproc_handle);

	ret = rproc_boot(fd_ctx->rproc_handle);
	if (ret < 0) {
		/*
		 * Return 0 if downloading firmware successfully,
		 * otherwise it is failed
		 */
		dev_err(&fd_hw_dev->pdev->dev,
			"rproc_boot failed!");
		return -EINVAL;
	}
	return ret;
}

int mtk_fd_open_context(struct mtk_fd_drv_dev *fd_hw_dev)
{
	struct mtk_fd_drv_ctx *fd_ctx;

	fd_ctx = &fd_hw_dev->fd_ctx;

	mtk_fd_load_vpu(fd_hw_dev);

	mtk_fd_get_reserve_mem(fd_hw_dev);
	mtk_fd_alloc_rs_buf(fd_hw_dev);
	mtk_fd_manager_buf_init(fd_hw_dev);

	mtk_fd_send_ipi_init(fd_ctx->vpu_pdev, &fd_ctx->scp_mem);
	return 0;
}

int mtk_fd_release_context(struct mtk_fd_drv_dev *fd_hw_dev)
{
	struct mtk_fd_drv_ctx *fd_ctx;

	fd_ctx = &fd_hw_dev->fd_ctx;

	atomic_set(&fd_ctx->fd_user_cnt, 0);
	atomic_set(&fd_ctx->fd_stream_cnt, 0);
	atomic_set(&fd_ctx->fd_enque_cnt, 0);
	sg_free_table(&fd_ctx->sgtable);

	return 0;
}

int mtk_fd_open(struct platform_device *pdev)
{
	int ret = 0;
	s32 usercount;
	struct mtk_fd_drv_dev *fd_hw_dev;
	struct mtk_isp_fd_drv_data *fd_drv;
	struct mtk_fd_drv_ctx *fd_ctx;

	dev_dbg(&pdev->dev, "- E. %s.\n", __func__);

	if (!pdev) {
		dev_err(&fd_hw_dev->pdev->dev, "platform device is NULL\n");
		return -EINVAL;
	}

	fd_drv = dev_get_drvdata(&pdev->dev);
	fd_hw_dev = &fd_drv->fd_hw_dev;
	fd_ctx = &fd_hw_dev->fd_ctx;
	dev_dbg(&fd_hw_dev->pdev->dev, "open fd_hw_dev = 0x%p\n", fd_hw_dev);
	dev_dbg(&fd_hw_dev->pdev->dev, "open fd_drv = 0x%p\n", fd_drv);

	usercount = atomic_inc_return(&fd_hw_dev->fd_ctx.fd_user_cnt);

	if (usercount == 1) {
		/* Enable clock */
		pm_runtime_get_sync(&fd_hw_dev->pdev->dev);

		mtk_fd_open_context(fd_hw_dev);
		fd_hw_dev->state = FD_INI;
		fd_hw_dev->streaming = STREAM_OFF;
	}

	dev_dbg(&fd_hw_dev->pdev->dev, "usercount = %d",
		atomic_read(&fd_ctx->fd_user_cnt));

	dev_dbg(&fd_hw_dev->pdev->dev, "X. %s\n", __func__);

	return ret;
}
EXPORT_SYMBOL(mtk_fd_open);

int mtk_fd_streamon(struct platform_device *pdev, u16 id)
{
	int ret = 0;
	struct mtk_fd_drv_dev *fd_hw_dev;
	struct mtk_isp_fd_drv_data *fd_drv;

	fd_drv = dev_get_drvdata(&pdev->dev);
	fd_hw_dev = &fd_drv->fd_hw_dev;

	dev_dbg(&pdev->dev, "- E. %s\n", __func__);
	fd_hw_dev->streaming = STREAM_ON;
	atomic_inc_return(&fd_hw_dev->fd_ctx.fd_stream_cnt);

	dev_dbg(&pdev->dev, "- X. %s\n", __func__);
	return ret;
}
EXPORT_SYMBOL(mtk_fd_streamon);

int mtk_fd_enqueue(struct platform_device *pdev,
		   struct v4l2_fd_param *fd_param)
{
	struct mtk_fd_drv_dev *fd_hw_dev;
	struct mtk_fd_drv_ctx *fd_ctx;
	struct mtk_isp_fd_drv_data *fd_drv;

	dev_dbg(&pdev->dev, "- E. %s\n", __func__);
	fd_drv = dev_get_drvdata(&pdev->dev);
	fd_hw_dev = &fd_drv->fd_hw_dev;
	fd_ctx = &fd_hw_dev->fd_ctx;

	fd_ctx->frame_id = fd_param->frame_id;

	if (fd_hw_dev->streaming == STREAM_OFF || fd_hw_dev->state == FD_ENQ) {
		dev_err(&fd_hw_dev->pdev->dev, "enqueue before stream on!\n");
		return mtk_fd_do_callback(fd_hw_dev,
						MTK_FD_CTX_FRAME_DATA_ERROR);
	}

	fd_hw_dev->state = FD_ENQ;
	atomic_inc_return(&fd_ctx->fd_enque_cnt);

	if (mtk_fd_send_ipi_cmd(fd_ctx->vpu_pdev, fd_param))
		return -2;

	if (mtk_fd_wait_irq(fd_hw_dev))
		return mtk_fd_do_callback(fd_hw_dev,
						MTK_FD_CTX_FRAME_DATA_ERROR);

	mtk_fd_dequeue(fd_hw_dev, fd_param);

	dev_dbg(&pdev->dev, "- E. %s\n", __func__);
	return 0;
}
EXPORT_SYMBOL(mtk_fd_enqueue);

int mtk_fd_release(struct platform_device *pdev)
{
	int ret = 0;
	struct mtk_fd_drv_dev *fd_hw_dev;
	struct mtk_isp_fd_drv_data *fd_drv;

	fd_drv = dev_get_drvdata(&pdev->dev);
	fd_hw_dev = &fd_drv->fd_hw_dev;
	dev_dbg(&fd_hw_dev->pdev->dev, "- E. %s\n", __func__);

	if (!pdev) {
		dev_err(&fd_hw_dev->pdev->dev, "platform device is NULL\n");
		return -EINVAL;
	}

	dev_info(&fd_hw_dev->pdev->dev, "release fd_hw_dev: 0x%p\n", fd_hw_dev);

	if (atomic_dec_and_test(&fd_hw_dev->fd_ctx.fd_user_cnt)) {
		if (fd_hw_dev->state == FD_ENQ)
			mtk_fd_wait_irq(fd_hw_dev);

		mtk_fd_release_context(fd_hw_dev);

		pm_runtime_put_sync(&fd_hw_dev->pdev->dev);
	}
	dev_info(&fd_hw_dev->pdev->dev, "usercount = %d\n",
		 atomic_read(&fd_hw_dev->fd_ctx.fd_user_cnt));

	dev_dbg(&fd_hw_dev->pdev->dev, "- X. %s\n", __func__);
	return ret;
}
EXPORT_SYMBOL(mtk_fd_release);

int mtk_fd_streamoff(struct platform_device *pdev, u16 id)
{
	int ret = 0;
	struct mtk_fd_drv_dev *fd_hw_dev;
	struct mtk_isp_fd_drv_data *fd_drv;

	fd_drv = dev_get_drvdata(&pdev->dev);
	fd_hw_dev = &fd_drv->fd_hw_dev;

	dev_dbg(&pdev->dev, "- E. %s\n", __func__);

	if (fd_hw_dev->state == FD_ENQ)
		mtk_fd_wait_irq(fd_hw_dev);

	fd_hw_dev->streaming = STREAM_OFF;
	atomic_dec_return(&fd_hw_dev->fd_ctx.fd_stream_cnt);

	dev_dbg(&pdev->dev, "- X. %s\n", __func__);
	return ret;
}
EXPORT_SYMBOL(mtk_fd_streamoff);

static struct mtk_fd_ctx_desc mtk_isp_ctx_desc_fd = {
	"proc_device_fd", mtk_fd_ctx_fd_init,};

static int mtk_fd_probe(struct platform_device *pdev)
{
	struct mtk_isp_fd_drv_data *fd_drv;
	struct mtk_fd_drv_dev *fd_hw_dev;
	struct mtk_fd_drv_ctx *fd_ctx;
	struct device_node *node;
	struct platform_device *larb_pdev;
	int irq_num = 0;
	int ret = 0;

	dev_info(&pdev->dev, "E. %s.\n", __func__);

	fd_drv = devm_kzalloc(&pdev->dev, sizeof(*fd_drv), GFP_KERNEL);
	dev_set_drvdata(&pdev->dev, fd_drv);
	fd_hw_dev = &fd_drv->fd_hw_dev;

	if (!fd_hw_dev) {
		dev_err(&pdev->dev, "Unable to allocate fd_hw_dev\n");
		return -ENOMEM;
	}
	dev_info(&pdev->dev, "open fd_hw_dev = 0x%p\n", fd_hw_dev);
	dev_info(&pdev->dev, "open fd_drv = 0x%p\n", fd_drv);

	fd_hw_dev->pdev = pdev;
	fd_ctx = &fd_hw_dev->fd_ctx;

	irq_num = irq_of_parse_and_map(pdev->dev.of_node, FD_IRQ_IDX);
	ret = request_irq(irq_num, (irq_handler_t)mtk_fd_irq,
			  IRQF_TRIGGER_NONE, FD_DEVNAME, fd_hw_dev);
	if (ret) {
		dev_info(&pdev->dev, "%s request_irq fail, irq=%d\n",
			 __func__, irq_num);
		return ret;
	}
	dev_info(&pdev->dev, "irq_num=%d\n", irq_num);

	node = of_parse_phandle(pdev->dev.of_node, "mediatek,larb", 0);
	if (!node) {
		dev_err(&pdev->dev, "no mediatek, larb found");
		return -EINVAL;
	}
	larb_pdev = of_find_device_by_node(node);
	if (!larb_pdev) {
		dev_err(&pdev->dev, "no mediatek, larb device found");
		return -EINVAL;
	}
	fd_hw_dev->larb_dev = &larb_pdev->dev;

	node = of_find_compatible_node(NULL, NULL, "mediatek,fd");
	if (!node) {
		dev_err(&pdev->dev, "find fd node failed!!!\n");
		return -ENODEV;
	}
	fd_hw_dev->fd_base = of_iomap(node, 0);
	if (!fd_hw_dev->fd_base) {
		dev_err(&pdev->dev, "unable to map fd node!!!\n");
		return -ENODEV;
	}
	dev_info(&pdev->dev, "fd_hw_dev->fd_base: %lx\n",
		 (unsigned long)fd_hw_dev->fd_base);

	/*CCF: Grab clock pointer (struct clk*) */
	fd_hw_dev->fd_clk = devm_clk_get(&pdev->dev, "FD_CLK_IMG_FD");
	if (IS_ERR(fd_hw_dev->fd_clk)) {
		dev_err(&pdev->dev, "cannot get FD_CLK_IMG_FD clock\n");
		return PTR_ERR(fd_hw_dev->fd_clk);
	}

	pm_runtime_enable(&pdev->dev);

	atomic_set(&fd_ctx->fd_user_cnt, 0);
	atomic_set(&fd_ctx->fd_stream_cnt, 0);
	atomic_set(&fd_ctx->fd_enque_cnt, 0);

	init_waitqueue_head(&fd_hw_dev->wq);

	fd_hw_dev->fd_irq_result = 0;
	fd_hw_dev->streaming = STREAM_OFF;

	/* initialize the FD v4l2 utility */
	ret = mtk_fd_dev_core_init(pdev, &fd_drv->fd_dev,
				   &mtk_isp_ctx_desc_fd);

	if (ret)
		dev_err(&pdev->dev, "v4l2 init failed: %d\n", ret);

	dev_info(&pdev->dev, "X. FD driver probe.\n");

	return 0;
}

static int mtk_fd_remove(struct platform_device *pdev)
{
	int i4IRQ = 0;
	struct mtk_fd_drv_dev *fd_hw_dev = NULL;
	struct mtk_isp_fd_drv_data *drv_data = dev_get_drvdata(&pdev->dev);

	dev_info(&fd_hw_dev->pdev->dev, "-E. %s\n", __func__);
	if (drv_data) {
		mtk_fd_dev_core_release(pdev, &drv_data->fd_dev);
		fd_hw_dev = &drv_data->fd_hw_dev;
	} else {
		dev_err(&pdev->dev, "Can't find fd driver data\n");
		return -EINVAL;
	}

	mtk_fd_clk_ctrl(fd_hw_dev, clock_off);
	pm_runtime_disable(&pdev->dev);

	i4IRQ = platform_get_irq(pdev, 0);
	free_irq(i4IRQ, NULL);
	kfree(fd_hw_dev);

	dev_info(&fd_hw_dev->pdev->dev, "-X. %s\n", __func__);
	return 0;
}

static int mtk_fd_suspend(struct device *dev)
{
	struct mtk_isp_fd_drv_data *fd_drv;
	struct platform_device *pdev;
	struct mtk_fd_drv_dev *fd_hw_dev;

	if (pm_runtime_suspended(dev))
		return 0;

	fd_drv = dev_get_drvdata(dev);
	fd_hw_dev = &fd_drv->fd_hw_dev;
	pdev = fd_hw_dev->pdev;

	dev_info(&pdev->dev, "E.%s\n", __func__);

	if (atomic_read(&fd_hw_dev->fd_ctx.fd_user_cnt) > 0) {
		mtk_fd_clk_ctrl(fd_hw_dev, clock_off);
		dev_info(&pdev->dev, "Disable clock\n");
	}

	dev_info(&pdev->dev, "X.%s\n", __func__);
	return 0;
}

static int mtk_fd_resume(struct device *dev)
{
	struct mtk_isp_fd_drv_data *fd_drv;
	struct platform_device *pdev;
	struct mtk_fd_drv_dev *fd_hw_dev;

	if (pm_runtime_suspended(dev))
		return 0;

	fd_drv = dev_get_drvdata(dev);
	fd_hw_dev = &fd_drv->fd_hw_dev;
	pdev = fd_hw_dev->pdev;

	dev_info(&pdev->dev, "E.%s\n", __func__);

	if (atomic_read(&fd_hw_dev->fd_ctx.fd_user_cnt) > 0) {
		mtk_fd_clk_ctrl(fd_hw_dev, clock_on);
		dev_info(&pdev->dev, "Enable clock\n");
	}

	dev_info(&pdev->dev, "X.%s\n", __func__);
	return 0;
}

static const struct dev_pm_ops mtk_fd_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_fd_suspend, mtk_fd_resume)
	SET_RUNTIME_PM_OPS(mtk_fd_suspend, mtk_fd_resume, NULL)
};

static struct platform_driver mtk_fd_driver = {
	.probe   = mtk_fd_probe,
	.remove  = mtk_fd_remove,
	.driver  = {
		.name  = FD_DEVNAME,
		.owner = THIS_MODULE,
		.of_match_table = mtk_fd_of_ids,
		.pm = &mtk_fd_pm_ops,
	}
};
module_platform_driver(mtk_fd_driver);

MODULE_DESCRIPTION("Mediatek FD driver");
MODULE_LICENSE("GPL");
