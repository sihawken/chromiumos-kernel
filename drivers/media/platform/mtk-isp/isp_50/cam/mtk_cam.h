/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ryan Yu <ryan.yu@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef __CAMERA_ISP_H
#define __CAMERA_ISP_H

#include <linux/cdev.h>
#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/ioctl.h>
#include <linux/irqreturn.h>
#include <linux/miscdevice.h>
#include <linux/pm_qos.h>
#include <linux/scatterlist.h>

#include "mtk_cam-dev.h"
#include "mtk_cam-ctx.h"
#include "mtk_cam-vpu.h"

#define ISP_DEV_NAME		"mtk-cam"

#define CAM_A_MAX_WIDTH		3328
#define CAM_A_MAX_HEIGHT	2496
#define CAM_B_MAX_WIDTH		5376
#define CAM_B_MAX_HEIGHT	4032
#define CAM_MIN_WIDTH		(120 * 4)
#define CAM_MIN_HEIGHT		(90 * 2)

#define RRZ_MAX_WIDTH		8192
#define RRZ_MAX_HEIGHT		6144
#define RRZ_MIN_WIDTH		CAM_MIN_WIDTH
#define RRZ_MIN_HEIGHT		CAM_MIN_HEIGHT

#define R_IMGO		BIT(0)
#define R_RRZO		BIT(1)
#define R_AAO		BIT(3)
#define R_AFO		BIT(4)
#define R_LCSO		BIT(5)
#define R_PDO		BIT(6)
#define R_LMVO		BIT(7)
#define R_FLKO		BIT(8)
#define R_RSSO		BIT(9)
#define R_PSO		BIT(10)

#define ISP_COMPOSING_MAX_NUM		4
#define ISP_FRAME_COMPOSING_MAX_NUM	3

#define CQ_ADDRESS_OFFSET		0x640
#define CQ_BUFFER_COUNT			3

#define IRQ_STAT_STR "cam%c, SOF_%d irq(0x%x), " \
			"dma(0x%x), frame_num(%d)/cq_num(%d)\n"

/*
 * In order with the sequence of device nodes defined in dtsi rule,
 * one hardware module should be mapping to one node.
 */
enum isp_dev_node_enum {
	ISP_CAMSYS_CONFIG_IDX = 0,
	ISP_CAM_UNI_IDX,
	ISP_CAM_A_IDX,
	ISP_CAM_B_IDX,
	ISP_DEV_NODE_NUM
};

/* Image RAW path for ISP P1 module. */
enum isp_raw_path_enum {
	ISP_PROCESS_RAW_PATH = 0,
	ISP_PURE_RAW_PATH
};

enum {
	img_fmt_unknown		= 0x0000,
	img_fmt_raw_start	= 0x2200,
	img_fmt_bayer8		= img_fmt_raw_start,
	img_fmt_bayer10,
	img_fmt_bayer12,
	img_fmt_bayer14,
	img_fmt_fg_bayer8,
	img_fmt_fg_bayer10,
	img_fmt_fg_bayer12,
	img_fmt_fg_bayer14,
};

enum {
	raw_pxl_id_b   = 0,  // B Gb Gr R
	raw_pxl_id_gb,       // Gb B R Gr
	raw_pxl_id_gr,       // Gr R B Gb
	raw_pxl_id_r         // R Gr Gb B
};

enum {
	default_pixel_mode = 0,
	one_pixel_mode,
	two_pixel_mode,
	four_pixel_mode,
	pixel_mode_num,
};

struct isp_queue {
	struct list_head queue;
	unsigned int queue_cnt;
	spinlock_t lock; /* queue attributes protection */
};

struct isp_thread {
	struct task_struct *thread;
	wait_queue_head_t wq;
};

enum mtk_isp_vpu_ipi_type {
	VPU_ISP_CMD = 0,
	VPU_ISP_FRAME,
};

struct mtk_isp_queue_work {
	union {
		struct mtk_isp_vpu_cmd cmd;
		struct p1_frame_param frameparams;
	};
	struct list_head list_entry;
	enum mtk_isp_vpu_ipi_type type;
};

struct mtk_isp_queue_job {
	struct list_head list_entry;
	struct work_struct frame_work;
	struct isp_device *isp_dev;
	unsigned int frame_id;
	unsigned int request_num;
	unsigned int irq_status;
	unsigned int dma_status;
};

struct isp_clk_struct {
	int num_clks;
	struct clk_bulk_data *clk_list;
};

struct isp_device {
	struct device *dev;
	void __iomem *regs;
	int irq;
	spinlock_t spinlock_irq; /* ISP reg setting integrity */
	unsigned int current_frame;
	u8 sof_count;
	u8 isp_hw_module;
};

struct mtk_isp_p1_ctx {
	atomic_t vpu_state;
	struct isp_queue composer_txlist;
	struct isp_thread composer_tx_thread;

	struct isp_queue composer_eventlist;
	struct isp_thread composer_event_thread;

	struct workqueue_struct *composer_cmd_wrkq;
	struct workqueue_struct *composer_frame_wrkq;
	wait_queue_head_t composing_cmd_waitq;
	wait_queue_head_t composing_frame_waitq;
	struct mutex composer_tx_lock; /* isp composer work protection */
	/* increase after ipi */
	atomic_t num_composing;
	/* increase after frame enqueue */
	atomic_t num_frame_composing;
	/* current composed frame id */
	atomic_t composed_frame_id;

	struct isp_queue p1_enqueue_list;
	struct isp_queue p1_dequeue_list;
	struct workqueue_struct *p1_dequeue_workq;

	unsigned int isp_hw_module;
	unsigned int isp_raw_path;
	phys_addr_t scp_mem_pa;
	void *scp_mem_va;
	dma_addr_t scp_mem_iova;
	struct sg_table sgtable;

	/* increase after Stream ON, decrease when Stream OFF */
	atomic_t isp_stream_cnt;
	/* increase after open, decrease when close */
	atomic_t isp_user_cnt;
	/* increase after enqueue */
	int isp_frame_cnt;

	void (*composer_deinit_donecb)(void *isp_ctx);

	unsigned int enabled_dma_ports;

	struct list_head list;
};

struct isp_p1_device {
	struct platform_device *pdev;

	/* for VPU driver  */
	struct platform_device *vpu_pdev;
	struct rproc *rproc_handle;

	struct mtk_isp_p1_ctx isp_ctx;
	struct isp_clk_struct isp_clk;
	struct isp_device *isp_devs;
};

struct mtk_isp_p1_drv_data {
	struct mtk_cam_dev cam_dev;
	struct isp_p1_device p1_dev;
};

static inline struct mtk_isp_p1_drv_data *p1_ctx_to_drv
	(const struct mtk_isp_p1_ctx *__p1_ctx)
{
	return container_of(__p1_ctx,
		struct mtk_isp_p1_drv_data, p1_dev.isp_ctx);
}

static inline struct isp_p1_device *p1_ctx_to_dev
	(const struct mtk_isp_p1_ctx *__p1_ctx)
{
	return container_of(__p1_ctx,
		struct isp_p1_device, isp_ctx);
}

static inline struct isp_p1_device *get_p1_device(struct device *dev)
{
	return &(((struct mtk_isp_p1_drv_data *)
		dev_get_drvdata(dev))->p1_dev);
}

int isp_composer_init(struct mtk_isp_p1_ctx *isp_ctx);
void isp_composer_hw_init(struct mtk_isp_p1_ctx *isp_ctx);
void isp_composer_hw_config(struct mtk_isp_p1_ctx *isp_ctx,
			    struct p1_config_param *config_param);
void isp_composer_stream(struct mtk_isp_p1_ctx *isp_ctx, int on);
void isp_composer_hw_deinit(struct mtk_isp_p1_ctx *isp_ctx,
			    void (*donecb)(void *data));
void isp_composer_enqueue(struct mtk_isp_p1_ctx *isp_ctx,
			  void *data,
			  enum mtk_isp_vpu_ipi_type type);

/**
 * mtk_isp_open - open isp driver and initialize related resources.
 *
 * @dev:	isp device.
 * @params: pointer to &struct mtk_cam_ctx_open_param.
 *
 */
int mtk_isp_open(struct device *dev, struct mtk_cam_ctx_open_param *params);

/**
 * mtk_isp_release - release isp driver and related resources.
 *
 * @dev:	isp device.
 *
 */
int mtk_isp_release(struct device *dev);

/**
 * mtk_isp_streamon - start to output image & meta data.
 *
 * @dev:	isp device.
 *
 */
int mtk_isp_streamon(struct device *dev);

/**
 * mtk_isp_streamoff -  stop to output image & meta data.
 *
 * @dev:	isp device.
 *
 */
int mtk_isp_streamoff(struct device *dev);

/**
 * mtk_isp_enqueue - enqueue a frame bundle to isp driver.
 *
 * @dev:	isp device.
 * @frameparamsbase: pointer to &struct mtk_cam_ctx_start_param.
 *
 */
int mtk_isp_enqueue(struct device *dev,
		    struct mtk_cam_ctx_start_param *frameparamsbase);

#endif /*__CAMERA_ISP_H*/
