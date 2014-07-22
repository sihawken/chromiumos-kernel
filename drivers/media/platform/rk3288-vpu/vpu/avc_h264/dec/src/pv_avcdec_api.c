#include <linux/printk.h>
#include <linux/vmalloc.h>
#include <linux/slab.h>

#include "../include/dwl.h"
#include "../../../common/framemanager.h"
#include "../include/h264hwd_container.h"
#include "../include/h264decapi.h"
#include "../include/pv_avcdec_api.h"
#include "../include/regdrv.h"
#include "../include/h264hwd_seq_param_set.h"
#include "../include/h264hwd_byte_stream.h"

#include "../../../common/include/vpu_mem.h"
#include "../../../common/include/vpu.h"

#define DEFAULT_STREAM_SIZE     (1024*256)

enum STATUS {
	NO_ERROR,
	INVALID_OPERATION,
	NO_MEMORY,
	NO_INIT,
};

enum CODEC_CMD {
	GET_STREAM_COUNT,
	GET_FRAME_COUNT,
	SET_DPB_FULL_OUTPUT,
	SET_MVC_DISABLE,
};

static int32_t pv_rkavcdecoder_init(struct rk_vcodec_ctx *ctx)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);
	enum H264_dec_ret ret;

	if (dec->status) {
		VPU_DRV_ERR("pv_rkavcdecoder_init but status is %d\n",
			    dec->status);
		return dec->status;
	}

	dec->is_flash_player = 1;
#ifdef FLASH_DROP_FRAME
	dec->drop_threshold = 0;
	dec->cur_frame_num = 0;
#endif

	ret = H264_dec_init(dec->_h264deccont, 0);
	if (ret != H264DEC_OK) {
		VPU_DRV_ERR("H264_dec_init failed ret %d\n", ret);
		dec->ctx.dec_ops->deinit(ctx);
		return dec->status = -1;
	}

	_set_dec_register(dec->_h264deccont->h264_regs, HWIF_DEC_LATENCY,
			  DEC_X170_LATENCY_COMPENSATION);
	/*clock_gating = DEC_X170_INTERNAL_CLOCK_GATING;*/
	_set_dec_register(dec->_h264deccont->h264_regs, HWIF_DEC_CLK_GATE_E,
			  DEC_X170_INTERNAL_CLOCK_GATING);
	_set_dec_register(dec->_h264deccont->h264_regs, HWIF_DEC_OUT_TILED_E,
			  DEC_X170_OUTPUT_FORMAT);
	/*output_picture_endian = 1; */ /*1:little endian; 0:big endian*/
	_set_dec_register(dec->_h264deccont->h264_regs, HWIF_DEC_OUT_ENDIAN,
			  DEC_X170_OUTPUT_PICTURE_ENDIAN);
	/*bus_burst_length = 16;                          *//*bus burst*/
	_set_dec_register(dec->_h264deccont->h264_regs, HWIF_DEC_MAX_BURST,
			  DEC_X170_BUS_BURST_LENGTH);
	_set_dec_register(dec->_h264deccont->h264_regs, HWIF_DEC_DATA_DISC_E,
			  DEC_X170_DATA_DISCARD_ENABLE);

	dec->_h264deccont->ts_en = 0;	/*ts_en; */

	ff_h264_decode_init_vlc();
	VPU_DRV_DBG("init done status %x, ts_en = %d\n", dec->status,
		    dec->_h264deccont->ts_en);
	return 0;
}

static RK_S32 pv_rkavcdecoder_parse(struct rk_vcodec_ctx *ctx, RK_U8 *hdr,
				    RK_U32 len,
				    struct vpu_api_dec_parse_hdr_out *info)
{
	RK_U32 tmp;
	struct strm_data_t strm;
	struct seq_param_set_t sps;
	RK_U32 read_bytes;

	tmp = h264bsd_extract_nal_unit(hdr, len, &strm, &read_bytes);
	if (tmp != ROCKCHIP_OK) {
		pr_err("BYTE_STREAM");
		return -1;
	}

	h264bsd_decode_seq_param_set(&strm, &sps, 0);

	info->width = sps.pic_width_in_mbs * 16;
	info->height = sps.pic_height_in_mbs * 16;
	info->dpb_size = sps.max_dpb_size + 5;

	return 0;
}

static int32_t get_one_frame(struct rk_vcodec_ctx *ctx, uint8_t *a_out_buffer,
			     uint32_t *a_output_length,
			     int64_t *_input_timestamp)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);
	struct H264_dec_picture dec_picture;
	enum H264_dec_ret ret;

	if (dec->status)
		return dec->status;

	ret = H264_dec_next_picture(dec->_h264deccont, &dec_picture);
	if (ret == H264DEC_PIC_RDY) {
		struct VPU_FRAME frame;
		u32 hor_stride = dec_picture.pic_width;
		u32 ver_stride = dec_picture.pic_height;
		u32 width = dec_picture.crop_params.crop_out_width;
		u32 height = dec_picture.crop_params.crop_out_height;

		frame._frame_bus_addr[0] =
		    dec_picture.output_picture_bus_address;
		frame._frame_bus_addr[1] =
		    dec_picture.output_picture_bus_address +
			hor_stride * ver_stride;
		frame._frame_width = hor_stride;
		frame._frame_height = ver_stride;
		frame._output_width = hor_stride;
		frame._output_height = ver_stride;
		frame.display_width = width;
		frame.display_height = height;
		frame._frame_type = dec_picture.interlaced;
		frame._decode_frm_num = dec_picture.pic_id;
		frame.show_time.time_low = dec_picture._time_low;
		frame.show_time.time_high = dec_picture._time_high;
		frame._error_info = dec_picture.nbr_of_err_mbs;
		if (frame._error_info) {
			vpu_mem_link(&dec_picture.lineardata);
			vpu_free_linear(&dec_picture.lineardata);
			*a_output_length = 0;
		} else {
			*_input_timestamp = (int64_t)dec_picture._time_high;
			*_input_timestamp = (*_input_timestamp << 32) +
				(int64_t) dec_picture._time_low;
			/*frame.vpumem = dec_picture.lineardata; */
			memcpy(&frame.vpumem, &dec_picture.lineardata,
			       sizeof(struct vpumem_linear));
			memcpy(a_out_buffer, &frame, sizeof(struct VPU_FRAME));
			*a_output_length = sizeof(struct VPU_FRAME);
			/*VPU_DRV_ERR("frame._frame_bus_addr[0] = 0x%x\n",
			  frame._frame_bus_addr[0]);*/
		}
		return 0;
	}
	return -1;
}

static int32_t prepare_stream(struct rk_vcodec_ctx *ctx, uint8_t *a_input_buf,
			      uint32_t a_in_buf_size)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);
	if (dec->status)
		return dec->status;

	if (NULL == dec->stream_mem) {
		VPU_DRV_ERR("stream_mem is NULL\n");
		return dec->status = -1;
	}

	if (0 == dec->stream_size) {
		if (vpu_malloc_linear(dec->stream_mem, DEFAULT_STREAM_SIZE)) {
			VPU_DRV_ERR("VPU_malloc_linear stream_mem fail\n");
			return dec->status = NO_MEMORY;
		}
		dec->stream_size = DEFAULT_STREAM_SIZE;
	}

	if ((a_in_buf_size + 1024) > dec->stream_size) {
		vpu_free_linear(dec->stream_mem);
		if (vpu_malloc_linear(dec->stream_mem,
				      (a_in_buf_size + 1024))) {
			VPU_DRV_ERR("VPU_malloc_linear realloc fail\n");
			return dec->status = NO_MEMORY;
		}
		dec->stream_size = a_in_buf_size;
	}

	memcpy((void *)dec->stream_mem->vir_addr, a_input_buf, a_in_buf_size);
	memset(((uint8_t *)dec->stream_mem->vir_addr) + a_in_buf_size, 0,
	       1024);
	if (vpu_mem_clean(dec->stream_mem)) {
		VPU_DRV_ERR("avc VPU_mem_clean error");
		return dec->status = INVALID_OPERATION;
	}
#ifdef STREAM_DEBUG
	if (fp_stream) {
		fwrite(dec->stream_mem->vir_addr, 1, a_in_buf_size, fp_stream);
		fflush(fp_stream);
	}
#endif

	return 0;
}

static int32_t pv_rkavcdecoder_oneframe(struct rk_vcodec_ctx *ctx,
					uint8_t *a_out_buffer,
					uint32_t *a_output_length,
					uint8_t *a_input_buf,
					uint32_t *a_in_buf_size,
					int64_t *_input_timestamp)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);
	enum H264_dec_ret ret;
	struct H264_dec_input dec_input;
	struct H264_dec_output dec_output;
	u32 error_count = 0;

	VPU_DRV_DBG("pv_rkavcdecoder_oneframe %d\n", *a_in_buf_size + 8);

	if (dec->status) {
		VPU_DRV_DBG("pv_rkavcdecoder_oneframe return status %d\n",
			    dec->status);
		return dec->status;
	}

	dec->is_flash_player = *a_output_length;
	*a_output_length = 0;

	if (NULL != dec->_h264deccont->storage.dpb) {
		if (!dec->is_flash_player &&
		    dec->_h264deccont->storage.dpb->num_out) {
			if (NO_ERROR ==
			    get_one_frame(ctx, a_out_buffer, a_output_length,
					  _input_timestamp))
				return NO_ERROR;
		}
	}

	if (prepare_stream(ctx, a_input_buf, *a_in_buf_size)) {
		VPU_DRV_ERR("prepare_stream failed ret %d\n", dec->status);
		return -1;
	}

	dec_input.skip_non_reference = 0;
	dec_input.stream_bus_address = (u32)dec->stream_mem->phy_addr;
	dec_input.p_stream = (u8 *)dec->stream_mem->vir_addr;
	dec_input.data_len = *a_in_buf_size;
	dec_input._time_low = (uint32_t)(*_input_timestamp);
	dec_input._time_high = (uint32_t)(*_input_timestamp >> 32);
	dec_input.pic_id = 0;
	dec_input.start_offset = 0;
	/*dec_input.is_flash_player      = dec->is_flash_player;*/
#ifdef PTS_DEBUG
	if (pts_in) {
		fprintf(pts_in, "pts in  : high %10d low %10d\n",
			dec_input._time_high, dec_input._time_low);
		fflush(pts_in);
	}
	VPU_DRV_INF("pts in  : high %10d low %10d\n", dec_input._time_high,
		    dec_input._time_low);
#endif

#define ERR_RET(ctx, err)		do { \
						ret = err; \
						ctx->dec_ops->reset(ctx); \
						goto RET; \
					} while (0)
#define ERR_CONTINUE(ctx, err)		do { \
						ctx->dec_ops->reset(ctx); \
						error_count++; \
					} while (0)
	/* main decoding loop */
	do {
		/* _picture ID is the picture number in decoding order */
		/* call API function to perform decoding */
		ret =
		    H264_dec_decode(dec->_h264deccont, &dec_input, &dec_output);

		/*VPU_DRV_ERR("H264_dec_decode dec_output.
		  data_left %d ret %d\n", dec_output.data_left, ret);*/
		*a_in_buf_size = dec_output.data_left;
		/*VPU_DRV_ERR("a_in_buf_size out : %d", *a_in_buf_size);*/

		switch (ret) {
		case H264DEC_PIC_DECODED:
		case H264DEC_PENDING_FLUSH:
			{
				get_one_frame(ctx, a_out_buffer,
					      a_output_length,
					      _input_timestamp);
			}
			break;

		case H264DEC_STREAM_NOT_SUPPORTED:
			{
				VPU_DRV_ERR("ERROR: UNSUPPORTED STREAM!\n");
				/*pv_rkavcdecoder_deinit();*/
				ERR_CONTINUE(ctx, -3);
			}
			break;

		case H264DEC_SIZE_TOO_LARGE:
			{
				VPU_DRV_ERR
				    ("ERROR: not support too large frame!\n");
				/*ERR_RET(H264DEC_SIZE_TOO_LARGE);*/
				ERR_RET(ctx, H264DEC_PARAM_ERROR);
			}
			break;

		case H264DEC_HDRS_RDY:
			{
				struct H264_dec_info dec_info;
				/* _stream headers were successfully decoded
				 * -> stream information is available for
				 * query now */

				if (H264DEC_OK !=
				    H264_dec_get_info(dec->_h264deccont,
						      &dec_info)) {
					VPU_DRV_ERR
					    ("ERROR in getting stream info!\n");
					/*pv_rkavcdecoder_deinit();*/
					ERR_RET(ctx, H264DEC_PARAM_ERROR);
				}

				VPU_DRV_DBG("_width %d _height %d\n",
					    dec_info.pic_width,
					    dec_info.pic_height);
				VPU_DRV_DBG
				    ("video_range %d, matrix_coefficients %d\n",
				     dec_info.video_range,
				     dec_info.matrix_coefficients);
			}
			break;

		case H264DEC_ADVANCED_TOOLS:
			{
				/*assert(dec_output.data_left);*/
				VPU_DRV_ERR
				    ("advanced tools not supported\n");
				ERR_CONTINUE(ctx, -2);
			}
			break;

		case H264DEC_OK:
			/* nothing to do, just call again */
		case H264DEC_STRM_PROCESSED:
		case H264DEC_NONREF_PIC_SKIPPED:
		case H264DEC_STRM_ERROR:
			{
			}
			break;

		case H264DEC_NUMSLICE_ERROR:
			{
				error_count++;
			}
			break;

		case H264DEC_HW_TIMEOUT:
			{
				VPU_DRV_ERR("_timeout\n");
				ERR_RET(ctx, H264DEC_HW_TIMEOUT);
			}
			break;

		default:
			{
				VPU_DRV_ERR("FATAL ERROR: %d\n", ret);
				ERR_RET(ctx, H264DEC_PARAM_ERROR);
			}
			break;
		}

		/* break out of do-while if max_num_pics reached
		   (data_len set to 0) */
		if ((dec_input.data_len == 0) || (error_count >= 2)) {
			if (error_count)
				VPU_DRV_ERR("error_count %d\n", error_count);
			dec_input.p_stream +=
			    (dec_input.data_len - dec_output.data_left);
			dec_input.stream_bus_address +=
			    (dec_input.data_len - dec_output.data_left);
			dec_input.data_len = dec_output.data_left;
			break;
		}

		if ((ret == H264DEC_HDRS_RDY) || dec_output.data_left) {
			dec_input.p_stream +=
			    (dec_input.data_len - dec_output.data_left);
			dec_input.start_offset +=
			    (dec_input.data_len - dec_output.data_left);
			dec_input.data_len = dec_output.data_left;
			VPU_DRV_DBG
			    ("(H264DEC_HDRS_RDY) dec_input.data_len %d\n",
			     dec_input.data_len);
		}

		/* keep decoding until if decoder only get its header */
	} while (ret == H264DEC_HDRS_RDY ||
		 ret == H264DEC_NUMSLICE_ERROR ||
		 dec_output.data_left);
RET:
	*a_in_buf_size = 0;
	return ret;
}

static RK_S32 pv_rkavc_flush_one_frame_in_dpb(struct rk_vcodec_ctx *ctx,
					      RK_U8 *a_out_buffer,
					      RK_U32 *a_output_length)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);
	struct H264_dec_picture dec_picture;

	if ((a_out_buffer == NULL) || (a_output_length == NULL))
		return -1;
	if (dec->status)
		return -1;

	H264_dec_reset(dec->_h264deccont);

	if (H264_dec_next_picture(dec->_h264deccont, &dec_picture) ==
	    H264DEC_PIC_RDY) {
		struct VPU_FRAME frame;
		u32 hor_stride = dec_picture.pic_width;
		u32 ver_stride = dec_picture.pic_height;
		u32 width = dec_picture.crop_params.crop_out_width;
		u32 height = dec_picture.crop_params.crop_out_height;
		frame._frame_bus_addr[0] =
		    dec_picture.output_picture_bus_address;
		frame._frame_bus_addr[1] =
		    dec_picture.output_picture_bus_address +
		    hor_stride * ver_stride;
		frame._frame_width = hor_stride;
		frame._frame_height = ver_stride;
		frame._output_width = hor_stride;
		frame._output_height = ver_stride;
		frame.display_width = width;
		frame.display_height = height;
		frame._frame_type = dec_picture.interlaced;
		frame._decode_frm_num = dec_picture.pic_id;
		frame.show_time.time_low = dec_picture._time_low;
		frame.show_time.time_high = dec_picture._time_high;
		frame._error_info = dec_picture.nbr_of_err_mbs;
		frame.vpumem = dec_picture.lineardata;

		memcpy(a_out_buffer, &frame, sizeof(struct VPU_FRAME));
		*a_output_length = sizeof(struct VPU_FRAME);
		return 0;
	} else {
		*a_output_length = 0;
		return -1;
	}

	return -1;
}

static int32_t pv_rkavcdecoder_deinit(struct rk_vcodec_ctx *ctx)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);
	/*_mutex::_autolock auto_lock(m_lock);*/
#ifdef STREAM_DEBUG
	if (fp_stream) {
		fclose(fp_stream);
		fp_stream = NULL;
	}
#endif
#ifdef OUTPUT_DEBUG
	if (fp_out) {
		fclose(fp_out);
		fp_out = NULL;
	}
#endif
#ifdef PTS_DEBUG
	if (pts_in) {
		fclose(pts_in);
		pts_in = NULL;
	}
	if (pts_out) {
		fclose(pts_out);
		pts_out = NULL;
	}
#endif

	/* if output in display order is preferred, the decoder shall be forced
	 * to output pictures remaining in decoded picture buffer. use function
	 * H264_dec_next_picture() to obtain next picture in display order
	 * function is called until no more images are ready for display
	 * second parameter for the function is set to '1' to indicate that
	 * this is end of the stream and all pictures shall be output */
	if (dec->stream_mem->vir_addr != NULL)
		vpu_free_linear(dec->stream_mem);
	dec->stream_size = 0;
	/* release decoder instance */
	H264_dec_release(dec->_h264deccont);

	VPU_DRV_INF("deinit DONE\n");

	return 0;
}

static int32_t pv_rkavcdecoder_rest(struct rk_vcodec_ctx *ctx)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);
	struct H264_dec_picture dec_picture;

	if (dec->status)
		return dec->status;

	H264_dec_reset(dec->_h264deccont);

	while (H264_dec_next_picture(dec->_h264deccont, &dec_picture) ==
	       H264DEC_PIC_RDY) {
		vpu_mem_link(&dec_picture.lineardata);
		vpu_free_linear(&dec_picture.lineardata);
	}

	return 0;
}

static int32_t pv_rkavcdecoder_perform(struct rk_vcodec_ctx *ctx, int32_t cmd,
				       void *data_in, void *data_out)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);
	int32_t ret = 0;
	switch (cmd) {
	case SET_MVC_DISABLE:
		{
			dec->_h264deccont->disable_mvc = 1;
		}
		break;
	case VPU_API_SET_VPUMEM_CONTEXT:
		{
			if (dec->_h264deccont != NULL) {
				dec->_h264deccont->storage.vpumem_ctx =
				    (uint8_t *)data_in;
			} else {
				VPU_DRV_ERR("h264 set contxt fail");
				ret = -1;
			}
		}
		break;
	case VPU_API_DEC_PARSE_HDR:
		{
			struct vpu_api_dec_parse_hdr_in *input =
			    (struct vpu_api_dec_parse_hdr_in *)data_in;
			ret =
			    pv_rkavcdecoder_parse
				(ctx, input->hdr, input->len,
				 (struct vpu_api_dec_parse_hdr_out *)data_out);
		}
		break;
	default:
		ret = -EINVAL;
	}

	return ret;
}

static struct rk_vdec_ops avc_dec_ops = {
	.init = pv_rkavcdecoder_init,
	.dec_oneframe = pv_rkavcdecoder_oneframe,
	.flush_oneframe = pv_rkavc_flush_one_frame_in_dpb,
	.deinit = pv_rkavcdecoder_deinit,
	.reset = pv_rkavcdecoder_rest,
	.perform = pv_rkavcdecoder_perform,
};

static struct rk_vcodec_ctx *rk_avc_decoder_alloc_ctx(void)
{
	struct rk_avc_decoder *dec =
	    kzalloc(sizeof(struct rk_avc_decoder), GFP_KERNEL);

	if (dec == NULL) {
		VPU_DRV_ERR("allocate decoder context failed\n");
		return NULL;
	}

	dec->is_flash_player = true;
	dec->status = NO_INIT;
	dec->stream_size = 0;
	dec->stream_mem = NULL;
	dec->_h264deccont = NULL;

	do {
		dec->stream_mem = (struct vpumem_linear *)
		    kzalloc(sizeof(struct vpumem_linear), GFP_KERNEL);
		if (NULL == dec->stream_mem) {
			VPU_DRV_ERR
			    ("_rk__avc_decoder malloc stream_mem failed");
			break;
		}
		dec->_h264deccont =
			kzalloc(sizeof(struct dec_container_t), GFP_KERNEL);
		if (NULL == dec->_h264deccont) {
			VPU_DRV_ERR("malloc struct dec_container_t failed");
			break;
		}
		dec->status = NO_ERROR;
	} while (0);

	if (dec->status) {
		kfree(dec->stream_mem);
		dec->stream_mem = NULL;
		kfree(dec->_h264deccont);
		dec->_h264deccont = NULL;

		return NULL;
	}

	dec->ctx.dec_ops = &avc_dec_ops;

	return &dec->ctx;
}

static void rk_avc_decoder_free_ctx(struct rk_vcodec_ctx *ctx)
{
	struct rk_avc_decoder *dec = ctx_to_codec(ctx, struct rk_avc_decoder);

	kfree(dec->stream_mem);
	kfree(dec->_h264deccont);
	kfree(dec);
}

static struct vpu_component_ops avc_dec_comp_ops = {
	.alloc_ctx = rk_avc_decoder_alloc_ctx,
	.free_ctx = rk_avc_decoder_free_ctx,
};

static struct vpu_component avc_dec_comp = {
	.type = VIDEO_WORK_TYPE_H264_DEC,
	.ops = &avc_dec_comp_ops,
};

static int __init vpu_avc_dec_component_init(void)
{
	return vpu_component_register(&avc_dec_comp);
}

static void __exit vpu_avc_dec_component_exit(void)
{
	vpu_component_unregister(&avc_dec_comp);
}

late_initcall(vpu_avc_dec_component_init);
module_exit(vpu_avc_dec_component_exit);
