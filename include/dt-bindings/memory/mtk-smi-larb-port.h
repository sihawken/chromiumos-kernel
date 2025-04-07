/* SPDX-License-Identifier: GPL-2.0 OR BSD-2-Clause */
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Yong Wu <yong.wu@mediatek.com>
 */
#ifndef __DTS_MTK_IOMMU_PORT_H__
#define __DTS_MTK_IOMMU_PORT_H__

#define MTK_LARB_NR_MAX			64
#define MTK_M4U_DOM_NR_MAX		16

#define MTK_M4U_DOM_ID(dom, larb, port) (((dom) & GENMASK(3, 0)) << 16 | \
					 ((larb) & GENMASK(5, 0)) << 5  | \
					 ((port) & GENMASK(4, 0)))

/* The default dom is 0. */
#define MTK_M4U_ID(larb, port)          MTK_M4U_DOM_ID(0, larb, port)
#define MTK_M4U_TO_LARB(id)             (((id) >> 5) & GENMASK(5, 0))
#define MTK_M4U_TO_PORT(id)             ((id) & GENMASK(4, 0))
#define MTK_M4U_TO_DOM(id)              (((id) >> 16) & GENMASK(3, 0))

#endif
