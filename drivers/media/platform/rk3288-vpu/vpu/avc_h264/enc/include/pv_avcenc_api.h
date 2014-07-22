#ifndef _PV_AVCENC_API_H_
#define _PV_AVCENC_API_H_

#include "H264TestBench.h"
#include "H264Instance.h"
#include "../../../common/include/vpu_mem.h"

/*#define ENC_DEBUG*/

struct rk_avc_encoder {
	struct rk_vcodec_ctx ctx;

	struct vpumem_linear picture_mem;
	struct vpumem_linear picture_stab_mem;
	struct vpumem_linear outbuf_mem;
	/* H264_enc_inst encoder; */
	struct command_line_s cmdl;
	struct _h264_enc_in enc_in;
	struct _h264_enc_out enc_out;
	struct _h264_enc_rate_ctrl rc;
	struct h264_instance_s h264enc_inst;
	int intra_period_cnt;
	int coded_frame_cnt;
	int next;
	int src_img_size;
	u32 frame_cnt;
	s32 _inframe_cnt;
	s32 preframnum;
	u32 stream_size;
	u32 bitrate;
	u32 psnr_sum;
	u32 psnr_cnt;
	u32 psnr;
#ifdef ENC_DEBUG
	FILE *fp;
	FILE *fp1;
#endif
};

#endif
