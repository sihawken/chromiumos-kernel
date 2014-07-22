#include <linux/slab.h>
#include "postprocess.h"

static int setup_pp(struct postprocess *inst, struct VPU_FRAME *src,
	struct VPU_FRAME *dst)
{
	if (!inst->pp_en)
		return -1;
	if (inst->pp_pipeline)
		inst->pp_rotate = 0;
	if ((!src->_frame_width) || (!src->_frame_height))
		return -1;
	if (!inst->display_width)
		inst->display_width = dst->display_width;
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_AXI_RD_ID, 0);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_AXI_WR_ID, 0);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_AHB_HLOCK_E, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_SCMD_DIS, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_A2_ENDSEL, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_A1_SWAP32, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_A1_ENDIAN, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_SWAP32_E, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_DATA_DISC_E, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_CLK_GATE_E, 0);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_ENDIAN, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_ENDIAN, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_SWAP32_E, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_MAX_BURST, 16);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_LU_BASE,
					src->_frame_bus_addr[0]);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_WIDTH,
					src->_frame_width >> 4);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_HEIGHT,
					src->_frame_height >> 4);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_EXT_ORIG_WIDTH,
					src->_frame_width >> 4);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_DISPLAY_WIDTH,
					inst->display_width);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_WIDTH,
					dst->display_width);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_HEIGHT,
					dst->display_height);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_LU_BASE,
					dst->_frame_bus_addr[0]);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_RANGEMAP_COEF_Y, 9);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_RANGEMAP_COEF_C, 9);

	/*  brightness */
	inst->reg->ops->_set_register_file(inst->reg, HWIF_COLOR_COEFFF,
					inst->pp_light);

	switch (src->_color_type) {
	case PP_IN_FORMAT_YUV422INTERLAVE:
		return -1;
		break;
	case PP_IN_FORMAT_YUV420SEMI:
		inst->reg->ops->_set_register_file(inst->reg,
			HWIF_PP_IN_FORMAT, 1);
		break;
	case PP_IN_FORMAT_YUV420PLANAR:

		break;
	case PP_IN_FORMAT_YUV400:
		break;
	case PP_IN_FORMAT_YUV422SEMI:
		break;
	case PP_IN_FORMAT_YUV420SEMITIELED:
		break;
	case PP_IN_FORMAT_YUV440SEMI:
		break;
	case PP_IN_FORMAT_YUV444:
		break;
	case PP_IN_FORMAT_YUV411:
		break;
	default:
		return -1;
	}

	if (dst->_color_type <= PP_OUT_FORMAT_ARGB) {
		RK_U32 a = 298;
		RK_U32 b = 409;
		RK_U32 c = 208;
		RK_U32 d = 100;
		RK_U32 e = 516;
		RK_S32 satur = 0, tmp;

		inst->reg->ops->_set_register_file(inst->reg,
			HWIF_CONTRAST_THR1, 55);
		inst->reg->ops->_set_register_file(inst->reg,
			HWIF_CONTRAST_THR2, 165);
		inst->reg->ops->_set_register_file(inst->reg,
			HWIF_CONTRAST_OFF1, 0);
		inst->reg->ops->_set_register_file(inst->reg,
			HWIF_CONTRAST_OFF2, 0);
		inst->reg->ops->_set_register_file(inst->reg,
			HWIF_PP_OUT_ENDIAN, 0);
		tmp = a;
		if (tmp > 1023)
			tmp = 1023;
		else if (tmp < 0)
			tmp = 0;

		inst->reg->ops->_set_register_file(inst->reg,
			HWIF_COLOR_COEFFA1, tmp);
		inst->reg->ops->_set_register_file(inst->reg,
			HWIF_COLOR_COEFFA2, tmp);

		/* saturation */
		satur = 64 + inst->pp_sat;

		tmp = (satur * (RK_S32) b) / 64;
		if (tmp > 1023)
			tmp = 1023;
		else if (tmp < 0)
			tmp = 0;
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_COLOR_COEFFB,
						   (RK_U32) tmp);

		tmp = (satur * (RK_S32) c) / 64;
		if (tmp > 1023)
			tmp = 1023;
		else if (tmp < 0)
			tmp = 0;
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_COLOR_COEFFC,
						   (RK_U32) tmp);

		tmp = (satur * (RK_S32) d) / 64;
		if (tmp > 1023)
			tmp = 1023;
		else if (tmp < 0)
			tmp = 0;
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_COLOR_COEFFD,
						   (RK_U32) tmp);

		tmp = (satur * (RK_S32) e) / 64;
		if (tmp > 1023)
			tmp = 1023;
		else if (tmp < 0)
			tmp = 0;

		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_COLOR_COEFFE,
						   (RK_U32) tmp);
	}

	switch (dst->_color_type) {
	case PP_OUT_FORMAT_RGB565:
		inst->reg->ops->_set_register_file(inst->reg, HWIF_R_MASK,
						   0xF800F800);
		inst->reg->ops->_set_register_file(inst->reg, HWIF_G_MASK,
						   0x07E007E0);
		inst->reg->ops->_set_register_file(inst->reg, HWIF_B_MASK,
						   0x001F001F);
		inst->reg->ops->_set_register_file(inst->reg, HWIF_RGB_R_PADD,
						   0);
		inst->reg->ops->_set_register_file(inst->reg, HWIF_RGB_G_PADD,
						   5);
		inst->reg->ops->_set_register_file(inst->reg, HWIF_RGB_B_PADD,
						   11);

		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_DITHER_SELECT_R, 2);
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_DITHER_SELECT_G, 3);
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_DITHER_SELECT_B, 2);
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_RGB_PIX_IN32, 1);
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_PP_OUT_SWAP16_E, 1);
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_PP_OUT_FORMAT, 0);
		break;
	case PP_OUT_FORMAT_ARGB:
		inst->reg->ops->_set_register_file(inst->reg, HWIF_R_MASK,
						   0x00FF0000 | (0xff << 24));
		inst->reg->ops->_set_register_file(inst->reg, HWIF_G_MASK,
						   0x0000FF00 | (0xff << 24));
		inst->reg->ops->_set_register_file(inst->reg, HWIF_B_MASK,
						   0x000000FF | (0xff << 24));
		inst->reg->ops->_set_register_file(inst->reg, HWIF_RGB_R_PADD,
						   8);
		inst->reg->ops->_set_register_file(inst->reg, HWIF_RGB_G_PADD,
						   16);
		inst->reg->ops->_set_register_file(inst->reg, HWIF_RGB_B_PADD,
						   24);

		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_RGB_PIX_IN32, 0);
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_PP_OUT_FORMAT, 0);
		break;
	case PP_OUT_FORMAT_YUV422INTERLAVE:
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_PP_OUT_FORMAT, 3);
		break;
	case PP_OUT_FORMAT_YUV420INTERLAVE:
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_PP_OUT_CH_BASE,
						   dst->_frame_bus_addr[0] +
						   dst->display_width *
						   dst->display_height);
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_PP_OUT_FORMAT, 5);
		break;
	default:
		return -1;
	}

	/*_set_register_file(HWIF_PP_IN_CB_BASE,
		srcframe->mem.addr+srcframe->width*srcframe->height);
	_set_register_file(HWIF_PP_IN_CR_BASE,
		srcframe->mem.addr+srcframe->width*srcframe->height);
	_set_register_file(HWIF_PP_OUT_CH_BASE,
		dstframe->mem.addr+dstframe->width*dstframe->height);*/

	inst->reg->ops->_set_register_file(inst->reg, HWIF_ROTATION_MODE,
					   inst->pp_rotate);
	/*if (inst->pp_deint) {
	   } */

	if (inst->pp_scale) {
		RK_U32 inw, inh;
		RK_U32 outw, outh;

		inw = src->_output_width - 1;
		inh = src->_output_height - 1;
		outw = dst->display_width - 1;
		outh = dst->display_height - 1;
		if ((inst->pp_rotate == 1) || (inst->pp_rotate == 2)) {
			inw = src->_output_height - 1;
			inh = src->_output_width - 1;
		}

		if (inw < outw) {
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_HOR_SCALE_MODE,
							   1);
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_SCALE_WRATIO,
							   (outw << 16) / inw);
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_WSCALE_INVRA,
							   (inw << 16) / outw);
		} else if (inw > outw) {
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_HOR_SCALE_MODE,
							   2);
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_WSCALE_INVRA,
							   ((outw +
							     1) << 16) / (inw +
									  1));
		} else
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_HOR_SCALE_MODE,
							   0);

		if (inh < outh) {
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_VER_SCALE_MODE,
							   1);
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_SCALE_HRATIO,
							   (outh << 16) / inh);
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_HSCALE_INVRA,
							   (inh << 16) / outh);
		} else if (inh > outh) {
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_VER_SCALE_MODE,
							   2);
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_HSCALE_INVRA,
							   ((outh +
							     1) << 16) / (inh +
									  1));
		} else
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_VER_SCALE_MODE,
							   0);
		inst->reg->ops->_set_register_file(inst->reg,
						   HWIF_PP_FAST_SCALE_E, 1);
	}
	return 0;
}

static int setup_deint(struct postprocess *inst, struct VPU_FRAME *src,
		       struct VPU_FRAME *dst)
{
	/*if (!inst->pp_en)
	   return -1; */
	if ((!src->_frame_width) || (!src->_frame_height))
		return -1;
	if (!inst->display_width)
		inst->display_width = dst->display_width;
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_AXI_RD_ID, 0);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_AXI_WR_ID, 0);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_AHB_HLOCK_E, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_SCMD_DIS, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_A2_ENDSEL, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_A1_SWAP32, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_A1_ENDIAN, 1);
	/*inst->reg->ops->_set_register_file(inst->reg,
	  HWIF_PP_IN_SWAP32_E, 1); */
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_DATA_DISC_E, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_CLK_GATE_E, 0);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_ENDIAN, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_ENDIAN, 1);
	/*inst->reg->ops->_set_register_file(inst->reg,
	  HWIF_PP_OUT_SWAP32_E,1); */
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_MAX_BURST, 16);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_DEINT_E, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_DEINT_THRESHOLD,
					   256);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_DEINT_BLEND_E, 0);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_DEINT_EDGE_DET, 256);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_LU_BASE,
					   src->_frame_bus_addr[0]);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_CB_BASE,
					   src->_frame_bus_addr[1]);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_CR_BASE,
					   src->_frame_bus_addr[1] + 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_LU_BASE,
					   dst->_frame_bus_addr[0]);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_CH_BASE,
					   dst->_frame_bus_addr[1]);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_WIDTH,
					   src->_frame_width >> 4);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_HEIGHT,
					   src->_frame_height >> 4);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_BOT_YIN_BASE,
					   src->_frame_bus_addr[0] +
					   src->_frame_width);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_BOT_CIN_BASE,
					   src->_frame_bus_addr[1] +
					   src->_frame_width);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_IN_FORMAT, 1);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_FORMAT, 5);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_WIDTH,
					   dst->display_width);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_OUT_HEIGHT,
					   dst->display_height);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_EXT_ORIG_WIDTH,
					   src->_frame_width >> 4);

	inst->reg->ops->_set_register_file(inst->reg, HWIF_DISPLAY_WIDTH,
					   inst->display_width);
	inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_E, 1);

	return 0;
}

static void start_pp(struct postprocess *inst)
{
	if (inst->pp_en) {
		if (inst->pp_pipeline)
			inst->reg->ops->_set_register_file(inst->reg,
							   HWIF_PP_PIPELINE_E,
							   1);
		else
			inst->reg->ops->_set_register_file(inst->reg, HWIF_PP_E,
							   1);
	}
}

struct postprocess_ops pp_ops = {
	.setup_deint = setup_deint,
	.setup_pp = setup_pp,
	.start_pp = start_pp,
};

struct postprocess *create_postprocess_inst(void)
{
	struct postprocess *pp =
	    kzalloc(sizeof(struct postprocess), GFP_KERNEL);
	if (pp == NULL) {
		VPU_DRV_ERR("allocate failed\n");
		return NULL;
	}

	return pp;
}

void release_postprocess_inst(struct postprocess *inst)
{
	kfree(inst);
}
