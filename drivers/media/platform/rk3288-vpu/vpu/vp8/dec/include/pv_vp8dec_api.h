#ifndef _PV_VP8DECODER_H_
#define _PV_VP8DECODER_H_

#include "../../../common/framemanager.h"
#include "../include/vp8decoder.h"
#include "../../../common/include/vpu.h"
#define OUT_TEM_NUM	6

struct rk_vp8_decoder {
	struct rk_vcodec_ctx ctx;

	struct vp8decoder *vp8_dec;
#ifdef FRAME_COPY
	struct vpumem_linear _test_mem[OUT_TEM_NUM];
	uint32_t _frame_count;
	uint32_t _mem_alloc_flag;
#endif
};

#endif
