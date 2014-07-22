#ifndef _VP8DECODER_H_
#define _VP8DECODER_H_

#include "../../../common/vpu_global.h"
#include "../../../common/framemanager.h"
#include "../../../common/reg.h"
#include "../../../common/postprocess.h"

#define VP8HWD_VP7             1
#define VP8HWD_VP8             2
#define VP8HWD_WEBP		3

#define DEC_MODE_VP7  9
#define DEC_MODE_VP8 10

#define	VP8__DEC_OK			0
#define	VP8__DEC__UNSUPPORT	1

#define MAX_NBR_OF_SEGMENTS             (4)
#define MAX_NBR_OF_MB_REF_LF_DELTAS     (4)
#define MAX_NBR_OF_MB_MODE_LF_DELTAS    (4)

#define MAX_NBR_OF_DCT_PARTITIONS       (8)

#define MAX_NBR_OF_VP7_MB_FEATURES      (4)

#define VP7_MV_PROBS_PER_COMPONENT      (17)
#define VP8_MV_PROBS_PER_COMPONENT      (19)

#define PROB_TABLE_SIZE  (1<<16)	/* TODO */

enum vp_color_space_e {
	VP8_Y_cb_cr_BT601,
	VP8_CUSTOM
};

#define DEC_8190_ALIGN_MASK         0x07U

struct vp_bool_coder_t {
	RK_U32 lowvalue;
	RK_U32 range;
	RK_U32 value;
	RK_S32 count;
	RK_U32 pos;
	RK_U8 *buffer;
	RK_U32 _bit_counter;
	RK_U32 stream_end_pos;
	RK_U32 strm_error;
};

struct vp8_entropy_probs_t {
	RK_U8 prob_luma16x16_pred_mode[4];
	RK_U8 prob_chroma_pred_mode[3];
	RK_U8 prob_mv_context[2][VP8_MV_PROBS_PER_COMPONENT];
	RK_U8 prob_coeffs[4][8][3][11];
};

struct input_stream {
	RK_U8 *stream;
	RK_U32 len;
	RK_U32 time;
};

struct vp8decoder;

struct vp8decoder_ops {
	int (*decoder_int) (struct vp8decoder *inst);
	int (*decoder_frame_header) (struct vp8decoder *inst, RK_U8 *pbase,
				     RK_U32 size);
	int (*decoder_frame) (struct vp8decoder *inst, RK_U8 *pbuff,
			      RK_U32 size, struct VPU_POSTPROCESSING *ppcfg);
	void (*get_displayframe) (struct vp8decoder *inst,
				  struct VPU_FRAME *frame);
	void (*reset_keyframestate) (struct vp8decoder *inst);
};

struct vp8decoder {
	/*vp8decoder();
	   ~vp8decoder(); */

	struct vp8decoder_ops *ops;

	/*void vp8hwd_bool_start(RK_U8 *buffer, RK_U32 len);
	   RK_U32 vp8hwd_decode_bool(RK_S32 probability);
	   RK_U32 vp8hwd_decode_bool128();
	   RK_U32 vp8hwd_read_bits(RK_S32 bits);
	   RK_U32 _scale_dimension( RK_U32 orig, RK_U32 scale );
	   RK_S32 _decode_quantizer_delta();
	   void vp8hwd_reset_probs();
	   void vp8hwd_decode_coeff_update();
	   int  decoder_frame_header(RK_U8 *pbase, RK_U32 size);
	   int  vp8hwd_set_partition_offsets(RK_U8 *stream, RK_U32 len);
	   void VP8_hwd_asic_prob_update(void);
	   int  decinit_hwcfg();
	   int  frame_hwcfg(); */

	int socket;
	void *vpumem_ctx;

	RK_U32 reg_base[100];
	struct vpumem_linear bitstream;
	struct vpumem_linear prob_tbl;
	struct vpumem_linear segment_map;

	struct vp_bool_coder_t bitstr;

	RK_U32 dec_mode;

	/* _current frame dimensions */
	RK_U32 width;
	RK_U32 height;
	RK_U32 scaled_width;
	RK_U32 scaled_height;

	RK_U32 vp_version;
	RK_U32 vp_profile;

	RK_U32 key_frame;

	RK_U32 coeff_skip_mode;

	/* DCT coefficient partitions */
	RK_U32 offset_to_dct_parts;
	RK_U32 nbr_dct_partitions;
	RK_U32 dct_partition_offsets[MAX_NBR_OF_DCT_PARTITIONS];

	enum vp_color_space_e color_space;
	RK_U32 clamping;
	RK_U32 show_frame;

	RK_U32 refresh_golden;
	RK_U32 refresh_alternate;
	RK_U32 refresh_last;
	RK_U32 refresh_entropy_probs;
	RK_U32 copy_buffer_to_golden;
	RK_U32 copy_buffer_to_alternate;

	RK_U32 ref_frame_sign_bias[2];
	RK_U32 use_as_reference;
	RK_U32 loop_filter_type;
	RK_U32 loop_filter_level;
	RK_U32 loop_filter_sharpness;

	/* _quantization parameters */
	RK_S32 qp_y_ac, qp_y_dc, qp_y2_ac, qp_y2_dc, qp_ch_ac, qp_ch_dc;

	/* _from here down, frame-to-frame persisting stuff */

	RK_U32 vp7_scan_order[16];
	RK_U32 vp7_prev_scan_order[16];

	/* _probabilities */
	RK_U32 prob_intra;
	RK_U32 prob_ref_last;
	RK_U32 prob_ref_golden;
	RK_U32 prob_mb_skip_false;
	RK_U32 prob_segment[3];
	struct vp8_entropy_probs_t entropy, entropy_last;

	/* _segment and macroblock specific values */
	RK_U32 segmentation_enabled;
	RK_U32 segmentation_map_update;
	RK_U32 segment_feature_mode;	/* delta/abs */
	RK_S32 segment_qp[MAX_NBR_OF_SEGMENTS];
	RK_S32 segment_lf[MAX_NBR_OF_SEGMENTS];
	RK_U32 mode_ref_lf_enabled;
	RK_S32 mb_ref_lf_delta[MAX_NBR_OF_MB_REF_LF_DELTAS];
	RK_S32 mb_mode_lf_delta[MAX_NBR_OF_MB_MODE_LF_DELTAS];

	RK_U32 frame_tag_size;

	/* _value to remember last frames prediction for hits into most
	 * probable reference frame */
	RK_U32 refbu_pred_hits;

	RK_S32 dc_pred[2];
	RK_S32 dc_match[2];

	RK_U32 _init_memed;
	RK_U32 mb_width;
	RK_U32 mb_height;

	RK_U32 frame_cnt;
	struct VPU_FRAME *frame_out;
	struct VPU_FRAME *frame_preout;
	struct VPU_FRAME *frame_ref;
	struct VPU_FRAME *frame_golden;
	struct VPU_FRAME *frame_alternate;

	RK_U32 _post_process_enable;
	RK_U32 out_width;
	RK_U32 out_height;
	RK_U32 out_color_type;
	RK_U32 out_rotate;

	struct VPU_FRAME *pp_outframe;
	struct postprocess *vpu_pp;
	struct rkregister *regproc;
	struct framemanager *frmanager;
};

struct vp8decoder *create_vp8decoder_inst(void);
void release_vp8decoder_inst(struct vp8decoder *inst);

#endif
