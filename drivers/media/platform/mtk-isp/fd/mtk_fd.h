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

#ifndef __MTK_FD_H__
#define __MTK_FD_H__

#define MTK_FD_MAX_NO		(1024)
#define MAX_FACE_SEL_NUM	(MTK_FD_MAX_NO + 2)

/* The max number of face sizes could be detected, for feature scaling */
#define FACE_SIZE_NUM_MAX	(14)

/* FACE_SIZE_NUM_MAX + 1, first scale for input image W/H */
#define FD_SCALE_NUM		(15)

/* Number of Learning data sets */
#define LEARNDATA_NUM		(18)

struct fd_buffer {
	__u64 va;	/* used by APMCU access */
	__u32 pa;	/* used by CM4 access */
	__u32 iova;	/* used by HW access */
} __packed;

enum fd_img_format {
	FMT_VYUY = 2,
	FMT_UYVY,
	FMT_YVYU,
	FMT_YUYV,
};

enum fd_mode {
	FDMODE,
	SDMODE,
	VFB,
	CFB,
};

struct fd_user_param {
	u16 source_img_width[FD_SCALE_NUM];
	u16 source_img_height[FD_SCALE_NUM];
	u8 src_img_fmt;
	u8 fd_mode;
	u8 rip_feature;
	u8 gfd_skip;
	u8 gfd_skip_v;
	u8 scale_num_from_user;
	bool scale_manual_mode;
	bool dynamic_change_model[LEARNDATA_NUM];
} __packed;

struct fd_face_result {
	__u64 face_idx:12, type:1, x0:10, y0:10, x1:10, y1:10,
		fcv:18, rip_dir:4, rop_dir:3, det_size:5;
};

struct fd_user_output {
	struct fd_face_result face[MAX_FACE_SEL_NUM];
	__u16 face_number;
};

struct v4l2_fd_param {
	u32 frame_id;
	u16 src_img_h;
	u16 src_img_w;
	struct fd_buffer src_img;
	struct fd_buffer fd_user_param;
	struct fd_buffer fd_user_result;
} __packed;

/**
 * mtk_fd_enqueue - enqueue to fd driver
 *
 * @pdev: FD platform device
 * @fdvtconfig: frame parameters from V4L2 common Framework
 *
 * Enqueue a frame to fd driver.
 *
 * Return: Return 0 if successfully, otherwise it is failed.
 */
int mtk_fd_enqueue(struct platform_device *pdev,
		   struct v4l2_fd_param *fd_param);

/**
 * mtk_fd_open -
 *
 * @pdev: FD platform device
 *
 * Open the FD device driver
 *
 * Return: Return 0 if success, otherwise it is failed.
 */
int mtk_fd_open(struct platform_device *pdev);

/**
 * mtk_fd_release -
 *
 * @pdev: FD platform device
 *
 * Enqueue a frame to FD driver.
 *
 * Return: Return 0 if success, otherwise it is failed.
 */
int mtk_fd_release(struct platform_device *pdev);

/**
 * mtk_fd_streamon -
 *
 * @pdev: FD platform device
 * @id: device context id
 *
 * Stream on
 *
 * Return: Return 0 if success, otherwise it is failed.
 */
int mtk_fd_streamon(struct platform_device *pdev, u16 id);

/**
 * mtk_fd_streamoff -
 *
 * @pdev: FD platform device
 * @id: device context id
 *
 * Stream off
 *
 * Return: Return 0 if success, otherwise it is failed.
 */
int mtk_fd_streamoff(struct platform_device *pdev, u16 id);

#endif/*__MTK_FD_H__*/
