/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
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

#ifndef _MTK_FD_SMEM_H_
#define _MTK_FD_SMEM_H_

#include <linux/dma-mapping.h>
#include <linux/device.h>

struct mtk_fd_smem_dev {
	struct device dev;
	struct sg_table sgt;
	struct page **smem_pages;
	int num_smem_pages;
	phys_addr_t smem_base;
	dma_addr_t smem_dma_base;
	int smem_size;
};

phys_addr_t mtk_fd_smem_iova_to_phys(struct mtk_fd_smem_dev *smem_dev,
				     dma_addr_t iova);
int mtk_fd_smem_alloc_dev_init(struct mtk_fd_smem_dev *smem_dev,
			       struct device *default_alloc_dev);
void mtk_fd_smem_alloc_dev_release(struct mtk_fd_smem_dev *smem_dev);

#endif /*_MTK_FD_SMEM_H_*/

