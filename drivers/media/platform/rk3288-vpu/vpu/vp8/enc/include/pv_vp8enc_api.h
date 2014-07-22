#ifndef _PV_VP8ENC_API_H_
#define _PV_VP8ENC_API_H_

#include "../../../common/include/vpu_mem.h"
#include "vp8encapi.h"

struct rk_vp8_encoder {
	struct rk_vcodec_ctx ctx;

	struct testbench_s cmdl;
	_vp8_enc_inst encoder;
	struct _vp8_enc_in enc_in;
	int intra_period_cnt;
	int coded_frame_cnt;
	int src_img_size;
	int next;
};

#endif
