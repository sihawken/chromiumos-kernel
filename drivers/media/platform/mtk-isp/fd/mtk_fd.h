/* SPDX-License-Identifier: GPL-2.0 */
//
// Copyright (c) 2018 MediaTek Inc.

#ifndef __MTK_FD_HW_H__
#define __MTK_FD_HW_H__

#include <linux/io.h>
#include <linux/types.h>
#include <linux/platform_device.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/videobuf2-v4l2.h>

#define MTK_FD_OUTPUT_MIN_WIDTH			26U
#define MTK_FD_OUTPUT_MIN_HEIGHT		26U
#define MTK_FD_OUTPUT_MAX_WIDTH			640U
#define MTK_FD_OUTPUT_MAX_HEIGHT		480U
#define MTK_FD_IPI_SEND_TIMEOUT			0U

/* Control the user defined image widths and heights
 * to be scaled and performed face detection in FD HW.
 * MTK FD support up to 14 user defined image sizes to perform face detection.
 */
#define V4L2_CID_MTK_FD_SCALE_IMG_WIDTH		(V4L2_CID_USER_MTK_FD_BASE + 1)
#define V4L2_CID_MTK_FD_SCALE_IMG_HEIGHT	(V4L2_CID_USER_MTK_FD_BASE + 2)

/* Control the numbers of user defined image sizes.
 * The default value is 0 which means user is not going
 * to define the specific image sizes.
 */
#define V4L2_CID_MTK_FD_SCALE_IMG_NUM		(V4L2_CID_USER_MTK_FD_BASE + 3)

/* Control the Face Pose to be detected.
 * Here describe the value as following:
 * {0, detect the front face with rotation from 0 to 270 degrees},
 * {1, detect the front face with rotation from 0 to 240 and 300 degrees},
 * {2, detect the front face with rotation from 0 to 240 and 330 degrees},
 * {3, detect the front face with rotation from 0 to 240 and left side face}.
 */
#define V4L2_CID_MTK_FD_DETECT_POSE		(V4L2_CID_USER_MTK_FD_BASE + 4)
#define V4L2_CID_MTK_FD_DETECT_SPEEDUP		(V4L2_CID_USER_MTK_FD_BASE + 5)
#define V4L2_CID_MTK_FD_EXTRA_MODEL		(V4L2_CID_USER_MTK_FD_BASE + 6)

/* We reserve 16 controls for this driver. */
#define V4L2_CID_MTK_FD_MAX			16

#define ENABLE_FD				0x111
#define FD_HW_ENABLE				0x4
#define FD_INT_EN				0x15c
#define FD_INT					0x168
#define FD_RESULT				0x178
#define FD_IRQ_MASK				0x001

#define RS_MAX_BUF_SIZE				2288788
#define FD_MAX_SPEEDUP				7
#define FD_MAX_POSE_VAL				0xfffffffffffffff
#define FD_DEF_POSE_VAL				0x3ff
#define MAX_FD_SEL_NUM				1026

/* The max. number of face sizes could be detected, for feature scaling */
#define FACE_SIZE_NUM_MAX			14
/* FACE_SIZE_NUM_MAX + 1, first scale for input image W/H */
#define FD_SCALE_NUM				15

enum fd_state {
	FD_ENQ,
	FD_CBD,
};

#define MTK_FD_HW_FMT_VYUY			2
#define MTK_FD_HW_FMT_UYVY			3
#define MTK_FD_HW_FMT_YVYU			4
#define MTK_FD_HW_FMT_YUYV			5
#define MTK_FD_HW_FMT_UNKNOWN			6

#define MTK_FD_IPI_CMD_INIT			0
#define MTK_FD_IPI_CMD_ENQUEUE			1

struct fd_buffer {
	__u32 scp_addr;	/* used by SCP */
	__u32 dma_addr;	/* used by DMA HW */
} __packed;

struct fd_face_result {
  uint64_t face_idx : 12, type : 1, x0 : 10, y0 : 10, x1 : 10, y1 : 10, fcv : 18,
      rip_dir : 4, rop_dir : 3, det_size : 5;
};

struct fd_user_output {
	struct fd_face_result result[MAX_FD_SEL_NUM];
	__u16 number;
};

struct user_param {
	u8 fd_pose;
	u8 fd_speedup;
	u8 fd_extra_model;
	u8 scale_img_num;
	u8 src_img_fmt;
	__u16 scale_img_width[FD_SCALE_NUM];
	__u16 scale_img_height[FD_SCALE_NUM];
} __packed;

struct fd_hw_param {
	struct fd_buffer src_img;
	struct fd_buffer user_result;
	struct user_param user_param;
} __packed;

struct cmd_init_info {
	struct fd_buffer fd_manager;
	__u32 rs_dma_addr;
} __packed;

struct ipi_message {
	u8 cmd_id;
	union {
		struct cmd_init_info init_param;
		struct fd_hw_param hw_param;
	};
} __packed;

struct mtk_fd_hw {
	struct clk *fd_clk;
	struct rproc *rproc_handle;
	struct platform_device *scp_pdev;
	struct fd_buffer scp_mem;
	wait_queue_head_t wq;
	void __iomem *fd_base;
	u32 fd_stream_count;
	enum fd_state state;
	u32 fd_irq_result;
	/* Ensure only one job in hw */
	struct mutex fd_hw_lock;
};

struct mtk_fd_dev {
	struct device *dev;
	struct v4l2_device v4l2_dev;
	struct v4l2_m2m_dev *m2m_dev;
	struct media_device mdev;
	struct video_device vfd;
	struct mtk_fd_hw fd_hw;
	/* Lock for V4L2 operations */
	struct mutex vfd_lock;
	void *fd_rs_dma_buf;
	dma_addr_t fd_rs_dma_handle;
	dma_addr_t fd_smem_dma_handle;
};

struct mtk_fd_ctx {
	struct mtk_fd_dev *fd_dev;
	struct device *dev;
	struct v4l2_fh fh;
	struct v4l2_ctrl_handler hdl;
	struct v4l2_pix_format_mplane src_fmt;
	struct v4l2_meta_format dst_fmt;
	struct user_param user_param;
};

#endif/*__MTK_FD_HW_H__*/
