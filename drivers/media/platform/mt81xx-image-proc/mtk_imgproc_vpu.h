/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Houlong Wei <houlong.wei@mediatek.com>
 *         Ming Hsiu Tsai <minghsiu.tsai@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef __MT_IMGPROC_VPU_H__
#define __MT_IMGPROC_VPU_H__

#include <linux/dma-direction.h>
#include "mtk_imgproc_ipi.h"

struct imgproc_vpu {
	struct platform_device *pdev; /* VPU platform device */
	atomic_t event;
	wait_queue_head_t wq;
	unsigned int failure;

	/* parameters */
	struct mdp_ipi_init init;
	struct mdp_ipi_deinit deinit;
	struct mdp_ipi_process proc;
	void *shmem_va;

	struct mdp_process_param *param;
};

int imgproc_vpu_init(struct imgproc_vpu *vpu, struct platform_device *pdev);
int imgproc_vpu_deinit(struct imgproc_vpu *vpu);
int imgproc_vpu_process(struct imgproc_vpu *vpu);


#endif
