/* SPDX-License-Identifier: GPL-2.0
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

#ifndef __MTK_FD_CORE_H__
#define __MTK_FD_CORE_H__

#define SIG_ERESTARTSYS 512

#ifndef CONFIG_MTK_CLKMGR
#include <linux/clk.h>
#endif

#ifdef CONFIG_MTK_CLKMGR
#include <mach/mt_clkmgr.h>
#endif

#include "mtk_fd-dev.h"
#include "mtk_fd-ctx.h"

#include <linux/io.h>

#define FD_WR32(v, a) \
do { \
	__raw_writel((v), (void __force __iomem *)((a))); \
	mb(); \
} while (0)

#define FD_RD32(addr)                  ioread32((void *)addr)

#define	FD_INT_EN	(0x15c)
#define	FD_INT		(0x168)
#define	FD_RESULT	(0x178)
#define FD_IRQ_MASK	(0x001)

#define RS_BUF_SIZE_MAX	(2288788)
#define VA_OFFSET	(0xffff000000000000)

enum fd_irq {
	FD_IRQ_IDX = 0,
	FD_IRQ_IDX_NUM
};

enum fd_state {
	FD_INI,
	FD_ENQ,
	FD_CBD,
};

enum stream_stat {
	STREAM_OFF,
	STREAM_ON,
};

struct ipi_fd_enq_param {
	u8 source_img_fmt;
	struct fd_buffer output_addr;
	struct fd_buffer src_y;
	struct fd_buffer src_uv;
	struct fd_buffer config_addr;
} __packed;

struct fd_manager_ctx {
	struct fd_buffer learn_data_buf[2][LEARNDATA_NUM];
	struct fd_buffer fd_config;
	struct fd_buffer rs_config;
	struct fd_buffer fd_result;
	struct fd_buffer rs_result;
	struct fd_buffer src_img;
} __packed;

struct mtk_fd_drv_ctx {
	struct sg_table sgtable;
	u32 frame_id;
	struct fd_buffer rs_result;
	struct fd_buffer scp_mem;
	struct platform_device *vpu_pdev;
	struct rproc *rproc_handle;
	atomic_t fd_enque_cnt;
	atomic_t fd_stream_cnt;
	atomic_t fd_user_cnt;
};

struct mtk_fd_drv_dev {
	struct platform_device *pdev;

	dev_t fd_devno;
	struct cdev   fd_cdev;
	struct class *fd_class;
	struct mtk_fd_drv_ctx fd_ctx;

	struct device *larb_dev;
	struct clk *fd_clk;
	enum fd_state state;
	enum stream_stat streaming;

	wait_queue_head_t wq;
	u32 fd_irq_result;

	void __iomem *fd_base;
};

struct mtk_isp_fd_drv_data {
	struct mtk_fd_dev fd_dev;
	struct mtk_fd_drv_dev fd_hw_dev;
} __packed;

static inline struct mtk_fd_drv_dev *get_fd_hw_device(struct device *dev)
{
	struct mtk_isp_fd_drv_data *drv_data =
		dev_get_drvdata(dev);
	if (drv_data)
		return &drv_data->fd_hw_dev;
	else
		return NULL;
}

#define mtk_fd_us_to_jiffies(us) \
	((((unsigned long)(us) / 1000) * HZ + 512) >> 10)

#define mtk_fd_hw_dev_to_drv(__fd_hw_dev) \
	container_of(__fd_hw_dev, \
	struct mtk_isp_fd_drv_data, fd_hw_dev)

#define mtk_fd_ctx_to_drv(__fd_ctx) \
	container_of(__fd_ctx, \
	struct mtk_isp_fd_drv_data, fd_hw_dev.fd_ctx)

enum fd_scp_cmd {
	FD_CMD_INIT,
	FD_CMD_ENQ,
	FD_CMD_EXIT,
};

enum fd_clk {
	clock_off = 0,
	clock_on,
};

struct ipi_message {
	u8 cmd_id;
	union {
		struct fd_buffer fd_manager;
		struct v4l2_fd_param fd_param;
	};
} __packed;

#endif/*__MTK_FD_CORE_H__*/
