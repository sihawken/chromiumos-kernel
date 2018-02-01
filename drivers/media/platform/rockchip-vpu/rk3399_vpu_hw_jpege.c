/*
 * Rockchip rk3399 VPU codec driver
 *
 * Copyright (C) 2018 Rockchip Electronics Co., Ltd.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "rk3399_vpu_regs.h"
#include "rockchip_vpu_common.h"
#include "rockchip_vpu_hw.h"

/*
 * Default Luminance quantization table
 * Source: Jpeg Spec ISO/IEC 10918-1, Annex K, Table K.1
 */
static const uint8_t jpeg_luma_quant[64] = {
    16, 11, 10, 16, 24,  40,  51,  61,
    12, 12, 14, 19, 26,  58,  60,  55,
    14, 13, 16, 24, 40,  57,  69,  56,
    14, 17, 22, 29, 51,  87,  80,  62,
    18, 22, 37, 56, 68,  109, 103, 77,
    24, 35, 55, 64, 81,  104, 113, 92,
    49, 64, 78, 87, 103, 121, 120, 101,
    72, 92, 95, 98, 112, 100, 103, 99
};

/*
 * Default Chroma quantization table
 * Source: Jpeg Spec ISO/IEC 10918-1, Annex K, Table K.2
 */
static const uint8_t jpeg_chroma_quant[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,
    18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,
    47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99
};

int rk3399_vpu_jpege_init(struct rockchip_vpu_ctx *ctx)
{
	return 0;
}

void rk3399_vpu_jpege_exit(struct rockchip_vpu_ctx *ctx)
{
	return;
}

static void rk3399_vpu_jpege_set_buffers(struct rockchip_vpu_dev *vpu,
					 struct rockchip_vpu_ctx *ctx)
{
	struct v4l2_pix_format_mplane *pix_fmt = &ctx->src_fmt;
	//const uint32_t header_bytes = 0; //TODO

	dma_addr_t dst_dma, src_dma;
	size_t dst_size;

	vpu_debug_enter();

	dst_dma = vb2_dma_contig_plane_dma_addr(&ctx->run.dst->b.vb2_buf, 0);
	dst_size = vb2_plane_size(&ctx->run.dst->b.vb2_buf, 0);

#if 0
	/* Destination buffer. */
	if (!IS_BUFFER_ALIGNED(dst_dma)) {
		/*
		 * NOTE: aligment down! That is what that register is
		 * used for.
		 */
		dst_align_dma = round_down(dst_dma, 8);
		vepu_write_relaxed(vpu, ((dst_dma - dst_align_dma) * 8) << VEPU_REG_RLC_CTRL_STR_OFFS_SHIFT,
				VEPU_REG_RLC_CTRL);
		dst_dma = dst_align_dma;
	}
#endif

	vepu_write_relaxed(vpu, dst_dma, VEPU_REG_ADDR_OUTPUT_STREAM);
	vepu_write_relaxed(vpu, dst_size, VEPU_REG_STR_BUF_LIMIT);

	vepu_write_relaxed(vpu, 0, VEPU_REG_STR_HDR_REM_MSB);//TODO header bytes?
	vepu_write_relaxed(vpu, 0, VEPU_REG_STR_HDR_REM_LSB);

	/* Source buffer */
	/* FIXME not work for NV21 */
	if (1 == pix_fmt->num_planes) {
		src_dma = vb2_dma_contig_plane_dma_addr(&ctx->run.src->b.vb2_buf, 0);
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_LUMA);

		src_dma += src_dma + ctx->vpu_src_fmt->chroma_offset;
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_CB);
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_CR);
	} else if (2 == pix_fmt->num_planes) {
		src_dma = vb2_dma_contig_plane_dma_addr(&ctx->run.src->b.vb2_buf, 0);
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_LUMA);

		src_dma = vb2_dma_contig_plane_dma_addr(&ctx->run.src->b.vb2_buf, 1);
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_CB);
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_CR);
	} else if (3 == pix_fmt->num_planes) {
		src_dma = vb2_dma_contig_plane_dma_addr(&ctx->run.src->b.vb2_buf, 0);
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_LUMA);

		src_dma = vb2_dma_contig_plane_dma_addr(&ctx->run.src->b.vb2_buf, 1);
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_CB);

		src_dma = vb2_dma_contig_plane_dma_addr(&ctx->run.src->b.vb2_buf, 2);
		vepu_write_relaxed(vpu, src_dma, VEPU_REG_ADDR_IN_CR);
	}

	vpu_debug_leave();
}

static inline void set_in_img_ctrl(struct rockchip_vpu_dev *vpu,
				   struct rockchip_vpu_ctx *ctx)
{
	struct v4l2_pix_format_mplane *pix_fmt = &ctx->src_fmt;
	struct v4l2_rect *crop = &ctx->src_crop;
	unsigned bytes_per_line, overfill_r, overfill_b;
	uint32_t reg;

	bytes_per_line = pix_fmt->width;
	overfill_r = (pix_fmt->width - crop->width) / 4;
	overfill_b = pix_fmt->height - crop->height;

	reg = VEPU_REG_IN_IMG_CTRL_ROW_LEN(bytes_per_line);
	vepu_write_relaxed(vpu, reg, VEPU_REG_INPUT_LUMA_INFO);

	reg = VEPU_REG_IN_IMG_CTRL_OVRFLR_D4(overfill_r) |
	      VEPU_REG_IN_IMG_CTRL_OVRFLB(overfill_b);
	vepu_write_relaxed(vpu, reg, VEPU_REG_ENC_OVER_FILL_STRM_OFFSET);

	reg = VEPU_REG_IN_IMG_CTRL_FMT(ctx->vpu_src_fmt->enc_fmt);
	vepu_write_relaxed(vpu, reg, VEPU_REG_ENC_CTRL1);
}

static void rk3399_vpu_jpege_set_params(struct rockchip_vpu_dev *vpu,
					struct rockchip_vpu_ctx *ctx)
{
	uint32_t reg;
	uint32_t i;

	/* Source input image parameters. */
	set_in_img_ctrl(vpu, ctx);

	/* Enable JPEG encoder */
	reg = VEPU_REG_ENCODE_FORMAT(2) | VEPU_REG_ENCODE_ENABLE;
	vepu_write_relaxed(vpu, reg, VEPU_REG_ENCODE_START);

	for (i = 0; i < 16; i++) {
		reg = (jpeg_luma_quant[i] << 24)
			| (jpeg_luma_quant[i + 1] << 16)
			| (jpeg_luma_quant[i + 2] << 8)
			| (jpeg_luma_quant[i + 3] << 0);

		vepu_write_relaxed(vpu, reg, VEPU_REG_JPEG_LUMA_QUAT(i));

		reg = (jpeg_chroma_quant[i] << 24)
			| (jpeg_chroma_quant[i + 1] << 16)
			| (jpeg_chroma_quant[i + 2] << 8)
			| (jpeg_chroma_quant[i + 3] << 0);

		vepu_write_relaxed(vpu, reg, VEPU_REG_JPEG_CHROMA_QUAT(i));
	}
}

void rk3399_vpu_jpege_run(struct rockchip_vpu_ctx *ctx)
{
	struct rockchip_vpu_dev *vpu = ctx->dev;
	u32 reg;

	/*
	 * Program the hardware.
	 */
	rockchip_vpu_power_on(vpu);

	rk3399_vpu_jpege_set_params(vpu, ctx);
	rk3399_vpu_jpege_set_buffers(vpu, ctx);

	/* Make sure that all registers are written at this point. */
	wmb();

	/* Set the watchdog. */
	schedule_delayed_work(&vpu->watchdog_work, msecs_to_jiffies(2000));

	/* Start the hardware. */

	reg = VEPU_REG_OUTPUT_SWAP32
		| VEPU_REG_OUTPUT_SWAP16
		| VEPU_REG_OUTPUT_SWAP8
		| VEPU_REG_INPUT_SWAP8
		| VEPU_REG_INPUT_SWAP16
		| VEPU_REG_INPUT_SWAP32;
	vepu_write_relaxed(vpu, reg, VEPU_REG_DATA_ENDIAN);

	reg = VEPU_REG_AXI_CTRL_READ_ID(0);
	reg |= VEPU_REG_AXI_CTRL_WRITE_ID(0);
	reg |= VEPU_REG_AXI_CTRL_BURST_LEN(16);
	reg |= VEPU_REG_AXI_CTRL_INCREMENT_MODE(0);
	reg |= VEPU_REG_AXI_CTRL_BIRST_DISCARD(0);
	vepu_write_relaxed(vpu, reg, VEPU_REG_AXI_CTRL);

	vepu_write(vpu, 0, VEPU_REG_INTERRUPT);

	/* FIXME check whether all the request bits is set */
	reg = VEPU_REG_MB_WIDTH(MB_WIDTH(ctx->src_fmt.width))
		| VEPU_REG_MB_HEIGHT(MB_HEIGHT(ctx->src_fmt.height))
		| VEPU_REG_PIC_TYPE(1)
		| VEPU_REG_ENCODE_FORMAT(2)
		| VEPU_REG_ENCODE_ENABLE;

	vepu_write(vpu, reg, VEPU_REG_ENCODE_START);
}

void rk3399_vpu_jpege_done(struct rockchip_vpu_ctx *ctx,
			   enum vb2_buffer_state result)
{
	struct rockchip_vpu_dev *vpu = ctx->dev;

	ctx->run.dst->jpege.encoded_size =
		vepu_read(vpu, VEPU_REG_STR_BUF_LIMIT) / 8;

	rockchip_vpu_run_done(ctx, result);
}
