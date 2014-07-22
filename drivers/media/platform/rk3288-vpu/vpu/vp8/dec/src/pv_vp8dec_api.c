#include <linux/slab.h>

#include "../include/pv_vp8dec_api.h"
#include "../../../common/include/vpu.h"
#define LOG_TAG "vp8dec_api"

static int pv_rkvp8decoder_init(struct rk_vcodec_ctx *ctx)
{
	struct rk_vp8_decoder *dec = ctx_to_codec(ctx, struct rk_vp8_decoder);
	/*int i,err; */
	dec->vp8_dec = create_vp8decoder_inst();
	if (dec->vp8_dec->ops->decoder_int(dec->vp8_dec))
		return -1;
#ifdef FRAME_COPY
	_frame_count = 0;
	_mem_alloc_flag = 0;
#endif

	return 0;
}

static int pv_rkvp8decoder_deinit(struct rk_vcodec_ctx *ctx)
{
	struct rk_vp8_decoder *dec = ctx_to_codec(ctx, struct rk_vp8_decoder);
	/*int i; */

	vpu_client_release(dec->vp8_dec->socket);

#ifdef FRAME_COPY
	if (_mem_alloc_flag) {
		for (i = 0; i < OUT_TEM_NUM; i++)
			vpu_free_linear(&_test_mem[i]);
		_mem_alloc_flag = 0;
	}
#endif
	release_vp8decoder_inst(dec->vp8_dec);
	return 0;
}

static int pv_rkvp8decoder_parse_hdr(struct rk_vcodec_ctx *ctx, RK_U8 *hdr,
				     RK_U32 len,
				     struct vpu_api_dec_parse_hdr_out *info)
{
	int ret = 0;
	struct rk_vp8_decoder *dec = ctx_to_codec(ctx, struct rk_vp8_decoder);

	ret = dec->vp8_dec->ops->decoder_frame_header(dec->vp8_dec, hdr, len);

	if (ret < 0) {
		VPU_DRV_ERR("decode frame header failed\n");
		return -1;
	}

	if (dec->vp8_dec->key_frame) {
		info->width = dec->vp8_dec->width;
		info->height = dec->vp8_dec->height;
		info->dpb_size = 8;
		return 0;
	} else {
		VPU_DRV_DBG("not a keyframe\n");
		return -1;
	}
}

static int pv_rkvp8decoder_oneframe(struct rk_vcodec_ctx *ctx,
				    uint8_t *a_out_buffer,
				    uint32_t *a_output_length,
				    uint8_t *a_input_buf,
				    uint32_t *a_in_buf_size,
				    int64_t *_input_timestamp)
{
	struct rk_vp8_decoder *dec = ctx_to_codec(ctx, struct rk_vp8_decoder);
	/*int               i;
	   unsigned char            *point; */
	struct VPU_FRAME *frame = NULL;
#ifdef FRAME_COPY
	struct VPU_FRAME get_frame;
#endif
	*a_output_length = 0;
	if (dec->vp8_dec->
	    ops->decoder_frame(dec->vp8_dec, a_input_buf, *a_in_buf_size, 0)) {
		return -1;
	}
#ifdef FRAME_COPY
	dec->vp8_dec->ops->get_displayframe(dec->vp8_dec, &get_frame);
	frame = (struct VPU_FRAME *)a_out_buffer;
	if (get_frame._frame_bus_addr[0]) {
		int i;
		if (!_mem_alloc_flag) {
			for (int ii = 0; ii < OUT_TEM_NUM; ii++) {
				vpu_malloc_linear(&_test_mem[ii],
						  get_frame._frame_height *
						  get_frame._frame_width * 3 /
						  2);
			}
			_mem_alloc_flag = 1;
		}
		i = _frame_count++ % OUT_TEM_NUM;
		{
			vpu_mem_invalidate(&get_frame.vpumem);
			memcpy((uint8_t *)_test_mem[i].vir_addr,
			       get_frame.vpumem.vir_addr,
			       get_frame._frame_width *
			       get_frame._frame_height * 3 / 2);
			if (_frame_count < 5) {
				memcpy(a_out_buffer, get_frame.vpumem.vir_addr,
				       get_frame._frame_width *
				       get_frame._frame_height * 3 / 2);
			}
			vpu_mem_clean(&_test_mem[i]);
			frame->_frame_bus_addr[0] = _test_mem[i].phy_addr;
			frame->_frame_bus_addr[1] =
			    (uint32_t) (_test_mem[i].phy_addr +
					((get_frame._frame_width +
					  15) & 0xfffffff0) *
					((get_frame._frame_height +
					  15) & 0xfffffff0));
		}

		frame->display_width = get_frame._frame_width;
		frame->display_height = get_frame._frame_height;
		frame->show_time.time_low = get_frame.show_time.time_low;
		frame->show_time.time_high = get_frame.show_time.time_high;
		frame->_res[0] = get_frame._res[0];
		frame->vpumem.phy_addr = 0;
		frame->vpumem.vir_addr = 0;
		*a_output_length = sizeof(struct VPU_FRAME);
		vpu_mem_link(&get_frame.vpumem);
		vpu_free_linear(&get_frame.vpumem);
	}
#else
	dec->vp8_dec->ops->get_displayframe(dec->vp8_dec,
					    (struct VPU_FRAME *)a_out_buffer);
	frame = (struct VPU_FRAME *)a_out_buffer;
	if (frame->_frame_bus_addr[0])
		*a_output_length = sizeof(struct VPU_FRAME);
#endif
	return 0;
}

static int pv_rkvp8decoder_reset(struct rk_vcodec_ctx *ctx)
{
	struct rk_vp8_decoder *dec = ctx_to_codec(ctx, struct rk_vp8_decoder);
	dec->vp8_dec->ops->reset_keyframestate(dec->vp8_dec);
	return 0;
}

static int32_t pv_rkvp8_perform_seting(struct rk_vcodec_ctx *ctx, int cmd,
				       void *param_in, void *param_out)
{
	struct rk_vp8_decoder *dec = ctx_to_codec(ctx, struct rk_vp8_decoder);
	int32_t ret = 0;
	switch (cmd) {
	case VPU_API_SET_VPUMEM_CONTEXT:{
			if (dec->vp8_dec != NULL) {
				dec->vp8_dec->vpumem_ctx = param_in;
			} else {
				VPU_DRV_ERR("vp8 set contxt fail");
				ret = -1;
			}
		}
		break;
	case VPU_API_DEC_PARSE_HDR:
		{
			struct vpu_api_dec_parse_hdr_in *input =
			    (struct vpu_api_dec_parse_hdr_in *)param_in;
			ret =
			    pv_rkvp8decoder_parse_hdr(ctx, input->hdr,
						      input->len,
						      (struct
						       vpu_api_dec_parse_hdr_out
						       *)param_out);
		}
		break;
	default:{
			ret = -EINVAL;
		}
		break;
	}
	return ret;
}

static struct rk_vdec_ops vp8_dec_ops = {
	.init = pv_rkvp8decoder_init,
	.dec_oneframe = pv_rkvp8decoder_oneframe,
	.flush_oneframe = NULL,
	.deinit = pv_rkvp8decoder_deinit,
	.reset = pv_rkvp8decoder_reset,
	.perform = pv_rkvp8_perform_seting,
};

static struct rk_vcodec_ctx *rk_vp8_decoder_alloc_ctx(void)
{
	struct rk_vp8_decoder *dec =
	    kzalloc(sizeof(struct rk_vp8_decoder), GFP_KERNEL);

	if (dec == NULL) {
		VPU_DRV_ERR("allocate decoder context failed\n");
		return NULL;
	}

	dec->ctx.dec_ops = &vp8_dec_ops;

	return &dec->ctx;
}

static void rk_vp8_decoder_free_ctx(struct rk_vcodec_ctx *ctx)
{
	struct rk_vp8_decoder *dec = ctx_to_codec(ctx, struct rk_vp8_decoder);

	kfree(dec);
}

static struct vpu_component_ops vp8_dec_comp_ops = {
	.alloc_ctx = rk_vp8_decoder_alloc_ctx,
	.free_ctx = rk_vp8_decoder_free_ctx,
};

static struct vpu_component vp8_dec_comp = {
	.type = VIDEO_WORK_TYPE_VP8_DEC,
	.ops = &vp8_dec_comp_ops,
};

static int __init vpu_vp8_dec_component_init(void)
{
	return vpu_component_register(&vp8_dec_comp);
}

static void __exit vpu_vp8_dec_component_exit(void)
{
	vpu_component_unregister(&vp8_dec_comp);
}

late_initcall(vpu_vp8_dec_component_init);
module_exit(vpu_vp8_dec_component_exit);
