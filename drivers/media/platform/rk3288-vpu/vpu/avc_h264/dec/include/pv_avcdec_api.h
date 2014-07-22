#ifndef _PV_AVCDEC_API_H_
#define _PV_AVCDEC_API_H_

#include "../../../common/vpu_global.h"
#include "../../../common/include/vpu.h"

struct dec_container_t;
struct vpumem_linear;

struct rk_avc_decoder {
	struct rk_vcodec_ctx ctx;

	RK_S32 is_flash_player;
	u32 status;
	u32 stream_size;
	struct vpumem_linear *stream_mem;
	struct dec_container_t *_h264deccont;

#define FLASH_DROP_FRAME
#ifdef FLASH_DROP_FRAME
	RK_S32 drop_threshold;
	RK_S32 cur_frame_num;
#endif
};

#endif
