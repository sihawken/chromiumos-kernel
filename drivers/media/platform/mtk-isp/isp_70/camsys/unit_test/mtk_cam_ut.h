/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __MTK_CAM_UT_H
#define __MTK_CAM_UT_H

#include <linux/cdev.h>
#include <linux/rpmsg.h>
#include <linux/wait.h>

#include <src/mtk_cam-ipi.h>
#include "mtk_cam_ut-event.h"
#define IPI_FRAME_BUF_SIZE 0x4000

#define CAM_MAX_DMA (CAM_MAX_IMAGE_OUTPUT * CAM_MAX_PLANENUM \
			+ CAM_MAX_META_OUTPUT + CAM_MAX_PIPE_USED)

#define SENINF_OFFSET 0x1000

enum seninf_enum {
	seninf_0 = 0,
	seninf_1,
	seninf_2,
	seninf_3,
	seninf_4,
	seninf_5
};

enum tg_enum {
	raw_tg_0 = 0,
	raw_tg_1,
	camsv_tg_0,
	camsv_tg_1,
	camsv_tg_2,
	camsv_tg_3,
	camsv_tg_4,
	camsv_tg_5
};

// align TestMdlMode in testPlan.h
enum testmdl_enum {
	normal = 0,
	stagger_2exp = 1U << 1,
	stagger_3exp = 1U << 2
};

struct mtk_cam_ut_mem_obj {
	int fd;
	dma_addr_t iova;
	uint32_t size;
	void *va;

	struct dma_buf_attachment *attach;
	struct sg_table *sgt;
	struct dma_buf *dma_buf;
};

struct mtk_cam_msg_buf {
	void *va;
	int size;
};

struct mtk_cam_ut_buf_entry {
	unsigned int frame_seq_no;
	struct mtk_cam_ut_mem_obj cq_buf;
	struct mtk_cam_ut_mem_obj dma_buf[CAM_MAX_DMA];
	struct mtk_cam_msg_buf msg_buffer;
	struct list_head list_entry;
	unsigned int  cq_offset;
	unsigned int  sub_cq_size;
	unsigned int  sub_cq_offset;
};

struct mtk_cam_ut_buf_list {
	struct list_head list;
	u32 cnt;
	spinlock_t lock;
};

struct mtk_cam_ut {
	struct device *dev;

	dev_t devno;
	struct cdev cdev;
	struct class *class;

	int num_raw;
	int num_yuv;
	int num_larb;
	int num_camsv;

	int is_dcif_camsv;

	struct device *seninf;
	struct device **raw;
	struct device **yuv;
	struct device **larb;
	struct device **camsv;

	struct ut_event_listener listener;

	struct mtk_cam_ut_mem_obj *mem;
	struct mtk_cam_ut_mem_obj *msg_mem;

	phandle rproc_phandle;
	struct rproc *rproc_handle;
	struct rpmsg_channel_info rpmsg_channel;
	struct mtk_rpmsg_device *rpmsg_dev;

	spinlock_t spinlock_irq;
	unsigned int sof_count;
	struct mtk_cam_ut_buf_list enque_list;
	struct mtk_cam_ut_buf_list processing_list;
	struct mtk_cam_ut_buf_list deque_list;

	wait_queue_head_t done_wq;
};

#endif /* __MTK_CAM_UT_H */
