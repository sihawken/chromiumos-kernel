/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Xia Jiang <xia.jiang@mediatek.com>
 *
 */

#ifndef _MTK_JPEG_ENC_HW_H
#define _MTK_JPEG_ENC_HW_H

#include <media/videobuf2-core.h>

#include "mtk_jpeg_core.h"
#include "mtk_jpeg_enc_reg.h"

enum {
	MTK_JPEG_ENC_RESULT_DONE		= 0,
	MTK_JPEG_ENC_RESULT_STALL,
	MTK_JPEG_ENC_RESULT_VCODEC_IRQ,
	MTK_JPEG_ENC_RESULT_ERROR_UNKNOWN
};

/**
 * struct mtk_jpeg_enc_qlt - JPEG encoder quality data
 * @quality_param:	quality value
 * @hardware_value:hardware value of quality
 */
struct mtk_jpeg_enc_qlt {
	u8	quality_param;
	u8	hardware_value;
};

/**
 * struct mt_jpeg_enc_bs - JPEG encoder bitstream  buffer
 * @dma_addr:			JPEG encoder destination address
 * @size:			JPEG encoder bistream size
 * @dma_addr_offset:		JPEG encoder offset address
 * @dma_addr_offsetmask:	JPEG encoder destination address offset mask
 */
struct mtk_jpeg_enc_bs {
	dma_addr_t	dma_addr;
	size_t		size;
	u32			dma_addr_offset;
	u32			dma_addr_offsetmask;
};

/**
 * struct mtk_jpeg_mem - JPEG memory
 * @dma_addr:		memory address
 * @size:		memory size
 */
struct mtk_jpeg_mem {
	dma_addr_t	dma_addr;
	size_t		size;
};

/**
 * struct mtk_jpeg_enc_fb - JPEG encoder frame buffer
 * @fb_addr:		frmae buffer memory information
 * @num_planes:		number of planes
 */
struct mtk_jpeg_enc_fb {
	struct mtk_jpeg_mem	fb_addr[MTK_JPEG_COMP_MAX];
	u32			num_planes;
};

void mtk_jpeg_enc_reset(void __iomem *base);
u32 mtk_jpeg_enc_get_int_status(void __iomem *base);
u32 mtk_jpeg_enc_get_file_size(void __iomem *base);
u32 mtk_jpeg_enc_enum_result(void __iomem *base, u32 irq_status);
void mtk_jpeg_enc_set_img_size(void __iomem *base, u32 width, u32 height);
void mtk_jpeg_enc_set_encFormat(void __iomem *base, u32 enc_format);
void mtk_jpeg_enc_set_blk_num(void __iomem *base, u32 enc_format, u32 width,
			      u32 height);
void mtk_jpeg_enc_set_stride(void __iomem *base, u32 enc_format, u32 width,
			     u32 height, u32 bytesperline);
void mtk_jpeg_enc_set_src_addr(void __iomem *base, u32 src_addr,
			       u32 src_addr_c);
void mtk_jpeg_enc_set_dst_addr(void __iomem *base, u32 dst_addr,
			       u32 stall_size, u32 init_offset,
			       u32 offset_mask);
void mtk_jpeg_enc_set_ctrl_cfg(void __iomem *base, u32 exif_en, u32 quality,
			       u32 restart_interval);
void mtk_jpeg_enc_start(void __iomem *enc_reg_base);

#endif /* _MTK_JPEG_ENC_HW_H */
