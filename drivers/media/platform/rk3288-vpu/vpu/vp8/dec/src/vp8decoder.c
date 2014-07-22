/*#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <cutils/inst->sockets.h>*/
#define LOG_TAG "VP8_DEC"
/*#include <utils/_log.h>*/
#ifdef AVS40
#undef VPU_DRV_DBG
#define VPU_DRV_DBG LOGV

#undef ALOGD
#define ALOGD LOGD

#undef ALOGI
#define ALOGI LOGI

#undef ALOGW
#define ALOGW LOGW

#undef VPU_DRV_ERR
#define VPU_DRV_ERR LOGE

#endif
/*#undef printf*/
/*#define printf ALOGD*/

#include <linux/slab.h>

#include "../include/vp8decoder.h"
#include "../../../common/include/vpu.h"
#include "../../../common/include/vpu_def.h"
#define	swap32bit(x)	((x >> 24) | ((x >> 8) & 0xff00) | \
			((x << 8) & 0xff0000) | (x << 24))

static const RK_U8 _mv_update_probs[2][VP8_MV_PROBS_PER_COMPONENT] = {
	{
		237, 246, 253, 253, 254, 254, 254, 254, 254,
		254, 254, 254, 254, 254, 250, 250, 252, 254, 254
	},
	{
		231, 243, 245, 253, 254, 254, 254, 254, 254,
		254, 254, 254, 254, 254, 251, 251, 254, 254, 254
	}
};

static const RK_U8 _vp8_default_mv_probs[2][VP8_MV_PROBS_PER_COMPONENT] = {
	{
		162, 128, 225, 146, 172, 147, 214, 39, 156,
		128, 129, 132, 75, 145, 178, 206, 239, 254, 254
	},
	{
		164, 128, 204, 170, 119, 235, 140, 230, 228,
		128, 130, 130, 74, 148, 180, 203, 236, 254, 254
	}
};

static const RK_U8 _vp7_default_mv_probs[2][VP7_MV_PROBS_PER_COMPONENT] = {
	{
		162, 128, 225, 146, 172, 147, 214, 39, 156,
		247, 210, 135, 68, 138, 220, 239, 246
	},
	{
		164, 128, 204, 170, 119, 235, 140, 230, 228,
		244, 184, 201, 44, 173, 221, 239, 253
	}
};

static const RK_U8 _coeff_update_probs[4][8][3][11] = {
	{
		{
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				176, 246, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				223, 241, 252, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				249, 253, 253, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 244, 252, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				234, 254, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				253, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 246, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				239, 253, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 255, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 248, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				251, 255, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 253, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				251, 254, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 255, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 254, 253, 255, 254, 255, 255, 255, 255,
				255, 255,
			},
			{
				250, 255, 254, 255, 254, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
	},
	{
		{
			{
				217, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				225, 252, 241, 253, 255, 255, 254, 255, 255,
				255, 255,
			},
			{
				234, 250, 241, 250, 253, 255, 253, 254, 255,
				255, 255,
			},
		},
		{
			{
				255, 254, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				223, 254, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				238, 253, 254, 254, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 248, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				249, 254, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 253, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				247, 254, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 253, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				252, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 254, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				253, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 254, 253, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				250, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
	},
	{
		{
			{
				186, 251, 250, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				234, 251, 244, 254, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				251, 251, 243, 253, 254, 255, 254, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 253, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				236, 253, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				251, 253, 253, 254, 254, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 254, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 254, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 254, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 254, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
	},
	{
		{
			{
				248, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				250, 254, 252, 254, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				248, 254, 249, 253, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 253, 253, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				246, 253, 253, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				252, 254, 251, 254, 254, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 254, 252, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				248, 254, 253, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				253, 255, 254, 254, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 251, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				245, 251, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				253, 253, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 251, 253, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				252, 253, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 254, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 252, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				249, 255, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 254, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 255, 253, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				250, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
		{
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				254, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
			{
				255, 255, 255, 255, 255, 255, 255, 255, 255,
				255, 255,
			},
		},
	},
};

static const RK_U8 _default_coeff_probs[4][8][3][11] = {
	{
	 {
	  {128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
	  {128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
	  {128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128}
	  },
	 {
	  {253, 136, 254, 255, 228, 219, 128, 128, 128, 128, 128},
	  {189, 129, 242, 255, 227, 213, 255, 219, 128, 128, 128},
	  {106, 126, 227, 252, 214, 209, 255, 255, 128, 128, 128}
	  },
	 {
	  {1, 98, 248, 255, 236, 226, 255, 255, 128, 128, 128},
	  {181, 133, 238, 254, 221, 234, 255, 154, 128, 128, 128},
	  {78, 134, 202, 247, 198, 180, 255, 219, 128, 128, 128}
	  },
	 {
	  {1, 185, 249, 255, 243, 255, 128, 128, 128, 128, 128},
	  {184, 150, 247, 255, 236, 224, 128, 128, 128, 128, 128},
	  {77, 110, 216, 255, 236, 230, 128, 128, 128, 128, 128}
	  },
	 {
	  {1, 101, 251, 255, 241, 255, 128, 128, 128, 128, 128},
	  {170, 139, 241, 252, 236, 209, 255, 255, 128, 128, 128},
	  {37, 116, 196, 243, 228, 255, 255, 255, 128, 128, 128}
	  },
	 {
	  {1, 204, 254, 255, 245, 255, 128, 128, 128, 128, 128},
	  {207, 160, 250, 255, 238, 128, 128, 128, 128, 128, 128},
	  {102, 103, 231, 255, 211, 171, 128, 128, 128, 128, 128}
	  },
	 {
	  {1, 152, 252, 255, 240, 255, 128, 128, 128, 128, 128},
	  {177, 135, 243, 255, 234, 225, 128, 128, 128, 128, 128},
	  {80, 129, 211, 255, 194, 224, 128, 128, 128, 128, 128}
	  },
	 {
	  {1, 1, 255, 128, 128, 128, 128, 128, 128, 128, 128},
	  {246, 1, 255, 128, 128, 128, 128, 128, 128, 128, 128},
	  {255, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128}
	  }
	 },
	{
	 {
	  {198, 35, 237, 223, 193, 187, 162, 160, 145, 155, 62},
	  {131, 45, 198, 221, 172, 176, 220, 157, 252, 221, 1},
	  {68, 47, 146, 208, 149, 167, 221, 162, 255, 223, 128}
	  },
	 {
	  {1, 149, 241, 255, 221, 224, 255, 255, 128, 128, 128},
	  {184, 141, 234, 253, 222, 220, 255, 199, 128, 128, 128},
	  {81, 99, 181, 242, 176, 190, 249, 202, 255, 255, 128}
	  },
	 {
	  {1, 129, 232, 253, 214, 197, 242, 196, 255, 255, 128},
	  {99, 121, 210, 250, 201, 198, 255, 202, 128, 128, 128},
	  {23, 91, 163, 242, 170, 187, 247, 210, 255, 255, 128}
	  },
	 {
	  {1, 200, 246, 255, 234, 255, 128, 128, 128, 128, 128},
	  {109, 178, 241, 255, 231, 245, 255, 255, 128, 128, 128},
	  {44, 130, 201, 253, 205, 192, 255, 255, 128, 128, 128}
	  },
	 {
	  {1, 132, 239, 251, 219, 209, 255, 165, 128, 128, 128},
	  {94, 136, 225, 251, 218, 190, 255, 255, 128, 128, 128},
	  {22, 100, 174, 245, 186, 161, 255, 199, 128, 128, 128}
	  },
	 {
	  {1, 182, 249, 255, 232, 235, 128, 128, 128, 128, 128},
	  {124, 143, 241, 255, 227, 234, 128, 128, 128, 128, 128},
	  {35, 77, 181, 251, 193, 211, 255, 205, 128, 128, 128}
	  },
	 {
	  {1, 157, 247, 255, 236, 231, 255, 255, 128, 128, 128},
	  {121, 141, 235, 255, 225, 227, 255, 255, 128, 128, 128},
	  {45, 99, 188, 251, 195, 217, 255, 224, 128, 128, 128}
	  },
	 {
	  {1, 1, 251, 255, 213, 255, 128, 128, 128, 128, 128},
	  {203, 1, 248, 255, 255, 128, 128, 128, 128, 128, 128},
	  {137, 1, 177, 255, 224, 255, 128, 128, 128, 128, 128}
	  }
	 },
	{
	 {
	  {253, 9, 248, 251, 207, 208, 255, 192, 128, 128, 128},
	  {175, 13, 224, 243, 193, 185, 249, 198, 255, 255, 128},
	  {73, 17, 171, 221, 161, 179, 236, 167, 255, 234, 128}
	  },
	 {
	  {1, 95, 247, 253, 212, 183, 255, 255, 128, 128, 128},
	  {239, 90, 244, 250, 211, 209, 255, 255, 128, 128, 128},
	  {155, 77, 195, 248, 188, 195, 255, 255, 128, 128, 128}
	  },
	 {
	  {1, 24, 239, 251, 218, 219, 255, 205, 128, 128, 128},
	  {201, 51, 219, 255, 196, 186, 128, 128, 128, 128, 128},
	  {69, 46, 190, 239, 201, 218, 255, 228, 128, 128, 128}
	  },
	 {
	  {1, 191, 251, 255, 255, 128, 128, 128, 128, 128, 128},
	  {223, 165, 249, 255, 213, 255, 128, 128, 128, 128, 128},
	  {141, 124, 248, 255, 255, 128, 128, 128, 128, 128, 128}
	  },
	 {
	  {1, 16, 248, 255, 255, 128, 128, 128, 128, 128, 128},
	  {190, 36, 230, 255, 236, 255, 128, 128, 128, 128, 128},
	  {149, 1, 255, 128, 128, 128, 128, 128, 128, 128, 128}
	  },
	 {
	  {1, 226, 255, 128, 128, 128, 128, 128, 128, 128, 128},
	  {247, 192, 255, 128, 128, 128, 128, 128, 128, 128, 128},
	  {240, 128, 255, 128, 128, 128, 128, 128, 128, 128, 128}
	  },
	 {
	  {1, 134, 252, 255, 255, 128, 128, 128, 128, 128, 128},
	  {213, 62, 250, 255, 255, 128, 128, 128, 128, 128, 128},
	  {55, 93, 255, 128, 128, 128, 128, 128, 128, 128, 128}
	  },
	 {
	  {128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
	  {128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
	  {128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128}
	  }
	 },
	{
	 {
	  {202, 24, 213, 235, 186, 191, 220, 160, 240, 175, 255},
	  {126, 38, 182, 232, 169, 184, 228, 174, 255, 187, 128},
	  {61, 46, 138, 219, 151, 178, 240, 170, 255, 216, 128}
	  },
	 {
	  {1, 112, 230, 250, 199, 191, 247, 159, 255, 255, 128},
	  {166, 109, 228, 252, 211, 215, 255, 174, 128, 128, 128},
	  {39, 77, 162, 232, 172, 180, 245, 178, 255, 255, 128}
	  },
	 {
	  {1, 52, 220, 246, 198, 199, 249, 220, 255, 255, 128},
	  {124, 74, 191, 243, 183, 193, 250, 221, 255, 255, 128},
	  {24, 71, 130, 219, 154, 170, 243, 182, 255, 255, 128}
	  },
	 {
	  {1, 182, 225, 249, 219, 240, 255, 224, 128, 128, 128},
	  {149, 150, 226, 252, 216, 205, 255, 171, 128, 128, 128},
	  {28, 108, 170, 242, 183, 194, 254, 223, 255, 255, 128}
	  },
	 {
	  {1, 81, 230, 252, 204, 203, 255, 192, 128, 128, 128},
	  {123, 102, 209, 247, 188, 196, 255, 233, 128, 128, 128},
	  {20, 95, 153, 243, 164, 173, 255, 203, 128, 128, 128}
	  },
	 {
	  {1, 222, 248, 255, 216, 213, 128, 128, 128, 128, 128},
	  {168, 175, 246, 252, 235, 205, 255, 255, 128, 128, 128},
	  {47, 116, 215, 255, 211, 212, 255, 255, 128, 128, 128}
	  },
	 {
	  {1, 121, 236, 253, 212, 214, 255, 255, 128, 128, 128},
	  {141, 84, 213, 252, 201, 202, 255, 219, 128, 128, 128},
	  {42, 80, 160, 240, 162, 185, 255, 205, 128, 128, 128}
	  },
	 {
	  {1, 1, 255, 128, 128, 128, 128, 128, 128, 128, 128},
	  {244, 1, 255, 128, 128, 128, 128, 128, 128, 128, 128},
	  {238, 1, 255, 128, 128, 128, 128, 128, 128, 128, 128}
	  }
	 }
};

/* VP7 QP LU_ts */
static const RK_U16 _y_dc_q_lookup[128] = {
	4, 4, 5, 6, 6, 7, 8, 8,
	9, 10, 11, 12, 13, 14, 15, 16,
	17, 18, 19, 20, 21, 22, 23, 23,
	24, 25, 26, 27, 28, 29, 30, 31,
	32, 33, 33, 34, 35, 36, 36, 37,
	38, 39, 39, 40, 41, 41, 42, 43,
	43, 44, 45, 45, 46, 47, 48, 48,
	49, 50, 51, 52, 53, 53, 54, 56,
	57, 58, 59, 60, 62, 63, 65, 66,
	68, 70, 72, 74, 76, 79, 81, 84,
	87, 90, 93, 96, 100, 104, 108, 112,
	116, 121, 126, 131, 136, 142, 148, 154,
	160, 167, 174, 182, 189, 198, 206, 215,
	224, 234, 244, 254, 265, 277, 288, 301,
	313, 327, 340, 355, 370, 385, 401, 417,
	434, 452, 470, 489, 509, 529, 550, 572
};

static const RK_U16 _y_ac_q_lookup[128] = {
	4, 4, 5, 5, 6, 6, 7, 8,
	9, 10, 11, 12, 13, 15, 16, 17,
	19, 20, 22, 23, 25, 26, 28, 29,
	31, 32, 34, 35, 37, 38, 40, 41,
	42, 44, 45, 46, 48, 49, 50, 51,
	53, 54, 55, 56, 57, 58, 59, 61,
	62, 63, 64, 65, 67, 68, 69, 70,
	72, 73, 75, 76, 78, 80, 82, 84,
	86, 88, 91, 93, 96, 99, 102, 105,
	109, 112, 116, 121, 125, 130, 135, 140,
	146, 152, 158, 165, 172, 180, 188, 196,
	205, 214, 224, 234, 245, 256, 268, 281,
	294, 308, 322, 337, 353, 369, 386, 404,
	423, 443, 463, 484, 506, 529, 553, 578,
	604, 631, 659, 688, 718, 749, 781, 814,
	849, 885, 922, 960, 1000, 1041, 1083, 1127
};

static const RK_U16 _y2_dc_q_lookup[128] = {
	7, 9, 11, 13, 15, 17, 19, 21,
	23, 26, 28, 30, 33, 35, 37, 39,
	42, 44, 46, 48, 51, 53, 55, 57,
	59, 61, 63, 65, 67, 69, 70, 72,
	74, 75, 77, 78, 80, 81, 83, 84,
	85, 87, 88, 89, 90, 92, 93, 94,
	95, 96, 97, 99, 100, 101, 102, 104,
	105, 106, 108, 109, 111, 113, 114, 116,
	118, 120, 123, 125, 128, 131, 134, 137,
	140, 144, 148, 152, 156, 161, 166, 171,
	176, 182, 188, 195, 202, 209, 217, 225,
	234, 243, 253, 263, 274, 285, 297, 309,
	322, 336, 350, 365, 381, 397, 414, 432,
	450, 470, 490, 511, 533, 556, 579, 604,
	630, 656, 684, 713, 742, 773, 805, 838,
	873, 908, 945, 983, 1022, 1063, 1105, 1148
};

static const RK_U16 _y2_ac_q_lookup[128] = {
	7, 9, 11, 13, 16, 18, 21, 24,
	26, 29, 32, 35, 38, 41, 43, 46,
	49, 52, 55, 58, 61, 64, 66, 69,
	72, 74, 77, 79, 82, 84, 86, 88,
	91, 93, 95, 97, 98, 100, 102, 104,
	105, 107, 109, 110, 112, 113, 115, 116,
	117, 119, 120, 122, 123, 125, 127, 128,
	130, 132, 134, 136, 138, 141, 143, 146,
	149, 152, 155, 158, 162, 166, 171, 175,
	180, 185, 191, 197, 204, 210, 218, 226,
	234, 243, 252, 262, 273, 284, 295, 308,
	321, 335, 350, 365, 381, 398, 416, 435,
	455, 476, 497, 520, 544, 569, 595, 622,
	650, 680, 711, 743, 776, 811, 848, 885,
	925, 965, 1008, 1052, 1097, 1144, 1193, 1244,
	1297, 1351, 1407, 1466, 1526, 1588, 1652, 1719
};

static const RK_U16 _uv_dc_q_lookup[128] = {
	4, 4, 5, 6, 6, 7, 8, 8,
	9, 10, 11, 12, 13, 14, 15, 16,
	17, 18, 19, 20, 21, 22, 23, 23,
	24, 25, 26, 27, 28, 29, 30, 31,
	32, 33, 33, 34, 35, 36, 36, 37,
	38, 39, 39, 40, 41, 41, 42, 43,
	43, 44, 45, 45, 46, 47, 48, 48,
	49, 50, 51, 52, 53, 53, 54, 56,
	57, 58, 59, 60, 62, 63, 65, 66,
	68, 70, 72, 74, 76, 79, 81, 84,
	87, 90, 93, 96, 100, 104, 108, 112,
	116, 121, 126, 131, 132, 132, 132, 132,
	132, 132, 132, 132, 132, 132, 132, 132,
	132, 132, 132, 132, 132, 132, 132, 132,
	132, 132, 132, 132, 132, 132, 132, 132,
	132, 132, 132, 132, 132, 132, 132, 132
};

static const RK_U16 _uv_ac_q_lookup[128] = {
	4, 4, 5, 5, 6, 6, 7, 8,
	9, 10, 11, 12, 13, 15, 16, 17,
	19, 20, 22, 23, 25, 26, 28, 29,
	31, 32, 34, 35, 37, 38, 40, 41,
	42, 44, 45, 46, 48, 49, 50, 51,
	53, 54, 55, 56, 57, 58, 59, 61,
	62, 63, 64, 65, 67, 68, 69, 70,
	72, 73, 75, 76, 78, 80, 82, 84,
	86, 88, 91, 93, 96, 99, 102, 105,
	109, 112, 116, 121, 125, 130, 135, 140,
	146, 152, 158, 165, 172, 180, 188, 196,
	205, 214, 224, 234, 245, 256, 268, 281,
	294, 308, 322, 337, 353, 369, 386, 404,
	423, 443, 463, 484, 506, 529, 553, 578,
	604, 631, 659, 688, 718, 749, 781, 814,
	849, 885, 922, 960, 1000, 1041, 1083, 1127
};

#define CLIP3(l, h, v)		((v) < (l) ? (l) : ((v) > (h) ? (h) : (v)))
#define SCAN(i)			HWIF_SCAN_MAP_ ## i

static const RK_U32 _scan_tbl_reg_id[16] = {
	0 /* SCAN(0) */ ,
	SCAN(1), SCAN(2), SCAN(3), SCAN(4), SCAN(5), SCAN(6), SCAN(7), SCAN(8),
	SCAN(9), SCAN(10), SCAN(11), SCAN(12), SCAN(13), SCAN(14), SCAN(15)
};

#define TAP(i, j)	HWIF_PRED_BC_TAP_ ## i ## _ ## j

static const RK_U32 _tap_reg_id[8][4] = {
	{TAP(0, 0), TAP(0, 1), TAP(0, 2), TAP(0, 3)},
	{TAP(1, 0), TAP(1, 1), TAP(1, 2), TAP(1, 3)},
	{TAP(2, 0), TAP(2, 1), TAP(2, 2), TAP(2, 3)},
	{TAP(3, 0), TAP(3, 1), TAP(3, 2), TAP(3, 3)},
	{TAP(4, 0), TAP(4, 1), TAP(4, 2), TAP(4, 3)},
	{TAP(5, 0), TAP(5, 1), TAP(5, 2), TAP(5, 3)},
	{TAP(6, 0), TAP(6, 1), TAP(6, 2), TAP(6, 3)},
	{TAP(7, 0), TAP(7, 1), TAP(7, 2), TAP(7, 3)}
};

static const RK_U32 mc_filter[8][6] = {
	{0, 0, 128, 0, 0, 0},
	{0, -6, 123, 12, -1, 0},
	{2, -11, 108, 36, -8, 1},
	{0, -9, 93, 50, -6, 0},
	{3, -16, 77, 77, -16, 3},
	{0, -6, 50, 93, -9, 0},
	{1, -8, 36, 108, -11, 2},
	{0, -1, 12, 123, -6, 0}
};

#define BASE(i)			HWIF_DCT_STRM ## i ## _BASE
static const RK_U32 _dct_base_id[] = {
	HWIF_VP6HWPART2_BASE,
	BASE(1), BASE(2), BASE(3), BASE(4), BASE(5), BASE(6), BASE(7)
};

#define OFFSET(i)		HWIF_DCT ## i ## _START_BIT
static const RK_U32 _dct_start_bit[] = {
	HWIF_STRM_START_BIT,
	OFFSET(1), OFFSET(2), OFFSET(3), OFFSET(4),
	OFFSET(5), OFFSET(6), OFFSET(7)
};

static void vp8hwd_bool_start(struct vp8decoder *inst, RK_U8 *buffer,
			      RK_U32 len)
{
	inst->bitstr.lowvalue = 0;
	inst->bitstr.range = 255;
	inst->bitstr.count = 8;
	inst->bitstr.buffer = buffer;
	inst->bitstr.pos = 0;

	inst->bitstr.value =
	    (inst->bitstr.buffer[0] << 24) + (inst->bitstr.buffer[1] << 16) +
	    (inst->bitstr.buffer[2] << 8) + (inst->bitstr.buffer[3]);

	inst->bitstr.pos += 4;

	inst->bitstr.stream_end_pos = len;
	inst->bitstr.strm_error =
	    inst->bitstr.pos > inst->bitstr.stream_end_pos;
}

static RK_U32 vp8hwd_dec_bool(struct vp8decoder *inst, RK_S32 probability)
{
	RK_U32 bit = 0;
	RK_U32 split;
	RK_U32 bigsplit;
	RK_U32 count = inst->bitstr.count;
	RK_U32 range = inst->bitstr.range;
	RK_U32 value = inst->bitstr.value;

	split = 1 + (((range - 1) * probability) >> 8);
	bigsplit = (split << 24);
	range = split;

	if (value >= bigsplit) {
		range = inst->bitstr.range - split;
		value = value - bigsplit;
		bit = 1;
	}

	if (range >= 0x80) {
		inst->bitstr.value = value;
		inst->bitstr.range = range;
		return bit;
	} else {
		do {
			range += range;
			value += value;

			if (!--count) {
				/* no more stream to read? */
				if (inst->bitstr.pos >=
				    inst->bitstr.stream_end_pos) {
					inst->bitstr.strm_error = 1;
					break;
				}
				count = 8;
				value |= inst->bitstr.buffer[inst->bitstr.pos];
				inst->bitstr.pos++;
			}
		} while (range < 0x80);
	}

	inst->bitstr.count = count;
	inst->bitstr.value = value;
	inst->bitstr.range = range;

	return bit;
}

static RK_U32 vp8hwd_dec_bool128(struct vp8decoder *inst)
{
	RK_U32 bit = 0;
	RK_U32 split;
	RK_U32 bigsplit;
	RK_U32 count = inst->bitstr.count;
	RK_U32 range = inst->bitstr.range;
	RK_U32 value = inst->bitstr.value;

	split = (range + 1) >> 1;
	bigsplit = (split << 24);
	range = split;

	if (value >= bigsplit) {
		range = (inst->bitstr.range - split);
		value = (value - bigsplit);
		bit = 1;
	}

	if (range >= 0x80) {
		inst->bitstr.value = value;
		inst->bitstr.range = range;
		return bit;
	} else {
		range <<= 1;
		value <<= 1;

		if (!--count) {
			/* no more stream to read? */
			if (inst->bitstr.pos >= inst->bitstr.stream_end_pos) {
				inst->bitstr.strm_error = 1;
				return 0;	/* any value, not valid */
			}
			count = 8;
			value |= inst->bitstr.buffer[inst->bitstr.pos];
			inst->bitstr.pos++;
		}
	}

	inst->bitstr.count = count;
	inst->bitstr.value = value;
	inst->bitstr.range = range;

	return bit;
}

static RK_U32 vp8hwd_read_bits(struct vp8decoder *inst, RK_S32 bits)
{
	RK_U32 z = 0;
	RK_S32 bit;

	for (bit = bits - 1; bit >= 0; bit--)
		z |= (vp8hwd_dec_bool128(inst) << bit);

	return z;
}

static RK_U32 _scale_dimension(RK_U32 orig, RK_U32 scale)
{
	switch (scale) {
	case 0:
		return orig;
		break;
	case 1:		/* 5/4 */
		return 5 * orig / 4;
		break;
	case 2:		/* 5/3 */
		return 5 * orig / 3;
		break;
	case 3:		/* 2 */
		return 2 * orig;
		break;
	}
	return orig;
}

static RK_S32 _decode_quantizer_delta(struct vp8decoder *inst)
{
	RK_S32 result = 0;

	if (vp8hwd_dec_bool128(inst)) {
		result = vp8hwd_read_bits(inst, 4);
		if (vp8hwd_dec_bool128(inst))
			result = -result;
	}
	return result;
}

static void vp8hwd_reset_probs(struct vp8decoder *inst)
{
	RK_U32 i, j, k, l;
	static const RK_U32 _vp7_default_scan[] = {
		0, 1, 4, 8, 5, 2, 3, 6,
		9, 12, 13, 10, 7, 11, 14, 15,
	};

	if (inst->segment_map.vir_addr)
		memset(inst->segment_map.vir_addr, 0, inst->segment_map.size);

	for (i = 0; i < 16; ++i)
		inst->vp7_scan_order[i] = _vp7_default_scan[i];

	/* _intra-prediction modes */
	inst->entropy.prob_luma16x16_pred_mode[0] = 112;
	inst->entropy.prob_luma16x16_pred_mode[1] = 86;
	inst->entropy.prob_luma16x16_pred_mode[2] = 140;
	inst->entropy.prob_luma16x16_pred_mode[3] = 37;
	inst->entropy.prob_chroma_pred_mode[0] = 162;
	inst->entropy.prob_chroma_pred_mode[1] = 101;
	inst->entropy.prob_chroma_pred_mode[2] = 204;

	for (i = 0; i < MAX_NBR_OF_MB_REF_LF_DELTAS; i++)
		inst->mb_ref_lf_delta[i] = 0;

	for (i = 0; i < MAX_NBR_OF_MB_MODE_LF_DELTAS; i++)
		inst->mb_mode_lf_delta[i] = 0;

	/* MV context */
	k = 0;
	if (inst->dec_mode == VP8HWD_VP8) {
		for (i = 0; i < 2; ++i)
			for (j = 0; j < VP8_MV_PROBS_PER_COMPONENT; ++j, ++k)
				inst->entropy.prob_mv_context[i][j] =
				    _vp8_default_mv_probs[i][j];
	} else {
		for (i = 0; i < 2; ++i)
			for (j = 0; j < VP7_MV_PROBS_PER_COMPONENT; ++j, ++k)
				inst->entropy.prob_mv_context[i][j] =
				    _vp7_default_mv_probs[i][j];
	}

	/* _coefficients */
	for (i = 0; i < 4; ++i)
		for (j = 0; j < 8; ++j)
			for (k = 0; k < 3; ++k)
				for (l = 0; l < 11; ++l)
					inst->entropy.prob_coeffs[i][j][k][l] =
					    _default_coeff_probs[i][j][k][l];
}

static void vp8hwd_decode_coeff_update(struct vp8decoder *inst)
{
	RK_U32 i, j, k, l;

	for (i = 0; i < 4; i++) {
		for (j = 0; j < 8; j++) {
			for (k = 0; k < 3; k++) {
				for (l = 0; l < 11; l++) {
					if (!vp8hwd_dec_bool
					    (inst,
					     _coeff_update_probs[i][j][k][l]))
						continue;
					inst->entropy.prob_coeffs[i][j][k][l] =
					    vp8hwd_read_bits(inst, 8);
				}
			}
		}
	}
}

static int decoder_frame_header(struct vp8decoder *inst, RK_U8 *pbase,
				RK_U32 size)
{
#define VP8_KEY_FRAME_START_CODE	0x9d012a
	RK_U32 tmp;
	int i, j;

	inst->key_frame = !(pbase[0] & 1);
	inst->vp_version = (pbase[0] >> 1) & 7;
	inst->show_frame = 1;
	if (inst->dec_mode == VP8HWD_VP7) {
		inst->offset_to_dct_parts =
		    (pbase[0] >> 4) | (pbase[1] << 4) | (pbase[2] << 12);
		inst->frame_tag_size = inst->vp_version >= 1 ? 3 : 4;
	} else {
		inst->offset_to_dct_parts =
		    (pbase[0] >> 5) | (pbase[1] << 3) | (pbase[2] << 11);
		inst->show_frame = (pbase[0] >> 4) & 1;
		inst->frame_tag_size = 3;
	}
	pbase += inst->frame_tag_size;
	size -= inst->frame_tag_size;
	if (inst->key_frame)
		vp8hwd_reset_probs(inst);
	if (inst->dec_mode == VP8HWD_VP8) {
		if (inst->key_frame) {
			tmp =
			    (pbase[0] << 16) |
			    (pbase[1] << 8) |
			    (pbase[2] << 0);
			if (tmp != VP8_KEY_FRAME_START_CODE)
				return VP8__DEC__UNSUPPORT;
			tmp = (pbase[3] << 0) | (pbase[4] << 8);
			inst->width = tmp & 0x3fff;
			inst->scaled_width =
			    _scale_dimension(inst->width, tmp >> 14);
			tmp = (pbase[5] << 0) | (pbase[6] << 8);
			inst->height = tmp & 0x3fff;
			inst->scaled_height =
			    _scale_dimension(inst->height, tmp >> 14);
			pbase += 7;
			size -= 7;
		}
		vp8hwd_bool_start(inst, pbase, size);
		if (inst->key_frame) {
			inst->color_space =
			    (enum vp_color_space_e)vp8hwd_dec_bool128(inst);
			inst->clamping = vp8hwd_dec_bool128(inst);
		}
		inst->segmentation_enabled = vp8hwd_dec_bool128(inst);
		if (inst->segmentation_enabled) {
			inst->segmentation_map_update =
			    vp8hwd_dec_bool128(inst);
			if (vp8hwd_dec_bool128(inst)) {
				/* segmentation map update */
				inst->segment_feature_mode =
				    vp8hwd_dec_bool128(inst);
				memset(&inst->segment_qp[0], 0,
				       MAX_NBR_OF_SEGMENTS * sizeof(RK_S32));
				memset(&inst->segment_lf[0], 0,
				       MAX_NBR_OF_SEGMENTS * sizeof(RK_S32));
				for (i = 0; i < MAX_NBR_OF_SEGMENTS; i++) {
					if (!vp8hwd_dec_bool128(inst))
						continue;
					inst->segment_qp[i] =
					    vp8hwd_read_bits(inst, 7);
					if (vp8hwd_dec_bool128(inst))
						inst->segment_qp[i] =
						    -inst->segment_qp[i];
				}
				for (i = 0; i < MAX_NBR_OF_SEGMENTS; i++) {
					if (!vp8hwd_dec_bool128(inst))
						continue;
					inst->segment_lf[i] =
					    vp8hwd_read_bits(inst, 6);
					if (vp8hwd_dec_bool128(inst))
						inst->segment_lf[i] =
						    -inst->segment_lf[i];
				}
			}
			if (inst->segmentation_map_update) {
				inst->prob_segment[0] = 255;
				inst->prob_segment[1] = 255;
				inst->prob_segment[2] = 255;
				for (i = 0; i < 3; i++) {
					if (!vp8hwd_dec_bool128(inst))
						continue;
					inst->prob_segment[i] =
					    vp8hwd_read_bits(inst, 8);
				}
			}
			if (inst->bitstr.strm_error)
				return VP8__DEC__UNSUPPORT;
		}
		inst->loop_filter_type = vp8hwd_dec_bool128(inst);
		inst->loop_filter_level = vp8hwd_read_bits(inst, 6);
		inst->loop_filter_sharpness = vp8hwd_read_bits(inst, 3);
		inst->mode_ref_lf_enabled = vp8hwd_dec_bool128(inst);
		if (inst->mode_ref_lf_enabled) {
			if (vp8hwd_dec_bool128(inst)) {
				for (i = 0; i < MAX_NBR_OF_MB_REF_LF_DELTAS;
				     i++) {
					if (!vp8hwd_dec_bool128(inst))
						continue;
					inst->mb_ref_lf_delta[i] =
					    vp8hwd_read_bits(inst, 6);
					if (vp8hwd_dec_bool128(inst))
						inst->mb_ref_lf_delta[i] =
						    -inst->mb_ref_lf_delta[i];
				}
				for (i = 0; i < MAX_NBR_OF_MB_MODE_LF_DELTAS;
				     i++) {
					if (!vp8hwd_dec_bool128(inst))
						continue;
					inst->mb_mode_lf_delta[i] =
					    vp8hwd_read_bits(inst, 6);
					if (vp8hwd_dec_bool128(inst))
						inst->mb_mode_lf_delta[i] =
						    -inst->mb_mode_lf_delta[i];
				}
			}
		}
		if (inst->bitstr.strm_error)
			return VP8__DEC__UNSUPPORT;
		inst->nbr_dct_partitions = 1 << vp8hwd_read_bits(inst, 2);
		inst->qp_y_ac = vp8hwd_read_bits(inst, 7);
		inst->qp_y_dc = _decode_quantizer_delta(inst);
		inst->qp_y2_dc = _decode_quantizer_delta(inst);
		inst->qp_y2_ac = _decode_quantizer_delta(inst);
		inst->qp_ch_dc = _decode_quantizer_delta(inst);
		inst->qp_ch_ac = _decode_quantizer_delta(inst);
		if (inst->key_frame) {
			inst->refresh_golden = 1;
			inst->refresh_alternate = 1;
			inst->copy_buffer_to_golden = 0;
			inst->copy_buffer_to_alternate = 0;

			/* _refresh inst->entropy probs */
			inst->refresh_entropy_probs =
			    vp8hwd_dec_bool128(inst);

			inst->ref_frame_sign_bias[0] = 0;
			inst->ref_frame_sign_bias[1] = 0;
			inst->refresh_last = 1;
		} else {
			/* _refresh golden */
			inst->refresh_golden = vp8hwd_dec_bool128(inst);
			/* _refresh alternate */
			inst->refresh_alternate = vp8hwd_dec_bool128(inst);
			if (inst->refresh_golden == 0)
				/* _copy to golden */
				inst->copy_buffer_to_golden =
				    vp8hwd_read_bits(inst, 2);
			else
				inst->copy_buffer_to_golden = 0;

			if (inst->refresh_alternate == 0)
				/* _copy to alternate */
				inst->copy_buffer_to_alternate =
				    vp8hwd_read_bits(inst, 2);
			else
				inst->copy_buffer_to_alternate = 0;

			/* _sign bias for golden frame */
			inst->ref_frame_sign_bias[0] =
			    vp8hwd_dec_bool128(inst);
			/* _sign bias for alternate frame */
			inst->ref_frame_sign_bias[1] =
			    vp8hwd_dec_bool128(inst);
			/* _refresh inst->entropy probs */
			inst->refresh_entropy_probs =
			    vp8hwd_dec_bool128(inst);
			/* _refresh last */
			inst->refresh_last = vp8hwd_dec_bool128(inst);
		}

		/* make a "backup" of current inst->entropy probabilities if
		   refresh is not set */
		if (inst->refresh_entropy_probs == 0) {
			memcpy((void *)&inst->entropy_last,
			       (void *)&inst->entropy,
			       sizeof(struct vp8_entropy_probs_t));
			memcpy((void *)inst->vp7_prev_scan_order,
			       (void *)inst->vp7_scan_order,
			       sizeof(inst->vp7_scan_order));
		}

		vp8hwd_decode_coeff_update(inst);
		inst->coeff_skip_mode = vp8hwd_dec_bool128(inst);
		if (!inst->key_frame) {
			RK_U32 mv_probs;

			inst->prob_mb_skip_false = vp8hwd_read_bits(inst, 8);
			inst->prob_intra = vp8hwd_read_bits(inst, 8);
			inst->prob_ref_last = vp8hwd_read_bits(inst, 8);
			inst->prob_ref_golden = vp8hwd_read_bits(inst, 8);
			if (vp8hwd_dec_bool128(inst)) {
				for (i = 0; i < 4; i++)
					inst->entropy.
					    prob_luma16x16_pred_mode[i] =
					    vp8hwd_read_bits(inst, 8);
			}
			if (vp8hwd_dec_bool128(inst)) {
				for (i = 0; i < 3; i++)
					inst->entropy.prob_chroma_pred_mode[i] =
					    vp8hwd_read_bits(inst, 8);
			}
			mv_probs = VP8_MV_PROBS_PER_COMPONENT;
			for (i = 0; i < 2; ++i) {
				for (j = 0; j < mv_probs; ++j) {
					if (vp8hwd_dec_bool
						(inst,
						 _mv_update_probs[i][j]) != 1)
						continue;
					tmp = vp8hwd_read_bits(inst, 7);
					if (tmp)
						tmp = tmp << 1;
					else
						tmp = 1;
					inst->entropy.prob_mv_context[i][j] =
					    tmp;
				}
			}
		} else {
			inst->prob_mb_skip_false = vp8hwd_read_bits(inst, 8);
		}
		if (inst->bitstr.strm_error)
			return VP8__DEC__UNSUPPORT;

	} else {
		const RK_U32 vp70_feature_bits[4] = { 7, 6, 0, 8 };
		const RK_U32 vp71_feature_bits[4] = { 7, 6, 0, 5 };
		const RK_U32 *feature_bits;

		vp8hwd_bool_start(inst, pbase, size);
		if (inst->key_frame) {
			inst->width = vp8hwd_read_bits(inst, 12);
			inst->height = vp8hwd_read_bits(inst, 12);
			tmp = vp8hwd_read_bits(inst, 2);
			inst->scaled_width =
			    _scale_dimension(inst->width, tmp);
			tmp = vp8hwd_read_bits(inst, 2);
			inst->scaled_height =
			    _scale_dimension(inst->height, tmp);
		}

		if (inst->vp_version == 0)
			feature_bits = vp70_feature_bits;
		else
			feature_bits = vp71_feature_bits;
		for (i = 0; i < MAX_NBR_OF_VP7_MB_FEATURES; i++) {
			if (!vp8hwd_dec_bool128(inst))
				continue;

			tmp = vp8hwd_read_bits(inst, 8);
			for (j = 0; j < 3; j++) {
				if (vp8hwd_dec_bool128(inst))
					tmp = vp8hwd_read_bits(inst, 8);
			}
			if (feature_bits[i]) {
				for (j = 0; j < 4; j++) {
					if (!vp8hwd_dec_bool128(inst))
						continue;
					tmp =
					    vp8hwd_read_bits(inst,
							     feature_bits[i]);
				}
			}
			return VP8__DEC__UNSUPPORT;
		}
		inst->nbr_dct_partitions = 1;

		inst->qp_y_ac = vp8hwd_read_bits(inst, 7);
		inst->qp_y_dc = vp8hwd_read_bits(inst, 1) ?
				vp8hwd_read_bits(inst, 7) : inst->qp_y_ac;
		inst->qp_y2_dc = vp8hwd_read_bits(inst, 1) ?
				 vp8hwd_read_bits(inst, 7) : inst->qp_y_ac;
		inst->qp_y2_ac = vp8hwd_read_bits(inst, 1) ?
				 vp8hwd_read_bits(inst, 7) : inst->qp_y_ac;
		inst->qp_ch_dc = vp8hwd_read_bits(inst, 1) ?
				 vp8hwd_read_bits(inst, 7) : inst->qp_y_ac;
		inst->qp_ch_ac = vp8hwd_read_bits(inst, 1) ?
				 vp8hwd_read_bits(inst, 7) : inst->qp_y_ac;
		if (!inst->key_frame) {
			inst->refresh_golden = vp8hwd_dec_bool128(inst);
			if (inst->vp_version >= 1) {
				inst->refresh_entropy_probs =
				    vp8hwd_dec_bool128(inst);
				inst->refresh_last =
				    vp8hwd_dec_bool128(inst);
			} else {
				inst->refresh_entropy_probs = 1;
				inst->refresh_last = 1;
			}
		} else {
			inst->refresh_golden = 1;
			inst->refresh_alternate = 1;
			inst->copy_buffer_to_golden = 0;
			inst->copy_buffer_to_alternate = 0;
			if (inst->vp_version >= 1)
				inst->refresh_entropy_probs =
				    vp8hwd_dec_bool128(inst);
			else
				inst->refresh_entropy_probs = 1;
			inst->ref_frame_sign_bias[0] = 0;
			inst->ref_frame_sign_bias[1] = 0;
			inst->refresh_last = 1;
		}

		if (!inst->refresh_entropy_probs) {
			memcpy(&inst->entropy_last, &inst->entropy,
			       sizeof(struct vp8_entropy_probs_t));
			memcpy(inst->vp7_prev_scan_order, inst->vp7_scan_order,
			       sizeof(inst->vp7_scan_order));
		}
		if (inst->refresh_last) {
			if (vp8hwd_dec_bool128(inst)) {
				tmp = vp8hwd_read_bits(inst, 8);
				tmp = vp8hwd_read_bits(inst, 8);
				return VP8__DEC__UNSUPPORT;
			}
		}
		if (inst->vp_version == 0)
			inst->loop_filter_type = vp8hwd_dec_bool128(inst);
		if (vp8hwd_dec_bool128(inst)) {
			static const RK_U32 _vp7_default_scan[] = {
				0, 1, 4, 8, 5, 2, 3, 6,
				9, 12, 13, 10, 7, 11, 14, 15,
			};
			inst->vp7_scan_order[0] = 0;
			for (i = 1; i < 16; i++) {
				int idx = vp8hwd_read_bits(inst, 4);
				inst->vp7_scan_order[i] =
				    _vp7_default_scan[idx];
			}
		}
		if (inst->vp_version >= 1)
			inst->loop_filter_type = vp8hwd_dec_bool128(inst);
		inst->loop_filter_level = vp8hwd_read_bits(inst, 6);
		inst->loop_filter_sharpness = vp8hwd_read_bits(inst, 3);
		vp8hwd_decode_coeff_update(inst);
		if (!inst->key_frame) {
			inst->prob_intra = vp8hwd_read_bits(inst, 8);
			inst->prob_ref_last = vp8hwd_read_bits(inst, 8);
			if (vp8hwd_dec_bool128(inst)) {
				inst->entropy.prob_luma16x16_pred_mode[0] =
				    vp8hwd_read_bits(inst, 8);
				inst->entropy.prob_luma16x16_pred_mode[1] =
				    vp8hwd_read_bits(inst, 8);
				inst->entropy.prob_luma16x16_pred_mode[2] =
				    vp8hwd_read_bits(inst, 8);
				inst->entropy.prob_luma16x16_pred_mode[3] =
				    vp8hwd_read_bits(inst, 8);
			}
			if (vp8hwd_dec_bool128(inst)) {
				inst->entropy.prob_chroma_pred_mode[0] =
				    vp8hwd_read_bits(inst, 8);
				inst->entropy.prob_chroma_pred_mode[1] =
				    vp8hwd_read_bits(inst, 8);
				inst->entropy.prob_chroma_pred_mode[2] =
				    vp8hwd_read_bits(inst, 8);
			}
			for (i = 0; i < 2; ++i) {
				for (j = 0; j < VP7_MV_PROBS_PER_COMPONENT;
				     ++j) {
					if (!vp8hwd_dec_bool
						(inst,
						 _mv_update_probs[i][j]))
						continue;
					tmp = vp8hwd_read_bits(inst, 7);
					if (tmp)
						tmp = tmp << 1;
					else
						tmp = 1;
					inst->entropy.prob_mv_context[i][j] =
					    tmp;
				}
			}
		}
	}
	if (inst->bitstr.strm_error)
		return VP8__DEC__UNSUPPORT;
	inst->mb_width = (inst->width + 15) >> 4;
	inst->mb_height = (inst->height + 15) >> 4;
	return VP8__DEC_OK;
}

static int vp8hwd_set_partition_offsets(struct vp8decoder *inst,
	RK_U8 *stream, RK_U32 len)
{
	RK_U32 i = 0;
	RK_U32 offset = 0;
	RK_U32 base_offset;
	RK_U32 extra_bytes_packed = 0;
	int ret;

	if (inst->dec_mode == VP8HWD_VP8 && inst->key_frame)
		extra_bytes_packed += 7;

	stream += inst->frame_tag_size;

	base_offset = inst->frame_tag_size + inst->offset_to_dct_parts +
		      3 * (inst->nbr_dct_partitions - 1);

	stream += inst->offset_to_dct_parts + extra_bytes_packed;
	for (i = 0; i < inst->nbr_dct_partitions - 1; ++i) {
		RK_U32 tmp;

		inst->dct_partition_offsets[i] = base_offset + offset;
		tmp = stream[0] | (stream[1] << 8) | (stream[2] << 16);
		offset += tmp;
		stream += 3;
	}
	inst->dct_partition_offsets[i] = base_offset + offset;

	ret = inst->dct_partition_offsets[i] < len ?
		VP8__DEC_OK : VP8__DEC__UNSUPPORT;

	return ret;
}

static void VP8_hwd_asic_prob_update(struct vp8decoder *inst)
{
	RK_U8 *dst;
	RK_U32 i, j, k;

	/* first probs */
	dst = (RK_U8 *)inst->prob_tbl.vir_addr;

	dst[0] = inst->prob_mb_skip_false;
	dst[1] = inst->prob_intra;
	dst[2] = inst->prob_ref_last;
	dst[3] = inst->prob_ref_golden;
	dst[4] = inst->prob_segment[0];
	dst[5] = inst->prob_segment[1];
	dst[6] = inst->prob_segment[2];
	dst[7] = 0;		/*unused */

	dst += 8;
	dst[0] = inst->entropy.prob_luma16x16_pred_mode[0];
	dst[1] = inst->entropy.prob_luma16x16_pred_mode[1];
	dst[2] = inst->entropy.prob_luma16x16_pred_mode[2];
	dst[3] = inst->entropy.prob_luma16x16_pred_mode[3];
	dst[4] = inst->entropy.prob_chroma_pred_mode[0];
	dst[5] = inst->entropy.prob_chroma_pred_mode[1];
	dst[6] = inst->entropy.prob_chroma_pred_mode[2];
	dst[7] = 0;		/*unused */

	/* mv probs */
	dst += 8;
	dst[0] = inst->entropy.prob_mv_context[0][0];	/* is short */
	dst[1] = inst->entropy.prob_mv_context[1][0];
	dst[2] = inst->entropy.prob_mv_context[0][1];	/* sign */
	dst[3] = inst->entropy.prob_mv_context[1][1];
	dst[4] = inst->entropy.prob_mv_context[0][8 + 9];
	dst[5] = inst->entropy.prob_mv_context[0][9 + 9];
	dst[6] = inst->entropy.prob_mv_context[1][8 + 9];
	dst[7] = inst->entropy.prob_mv_context[1][9 + 9];
	dst += 8;
	for (i = 0; i < 2; ++i) {
		for (j = 0; j < 8; j += 4) {
			dst[0] = inst->entropy.prob_mv_context[i][j + 9 + 0];
			dst[1] = inst->entropy.prob_mv_context[i][j + 9 + 1];
			dst[2] = inst->entropy.prob_mv_context[i][j + 9 + 2];
			dst[3] = inst->entropy.prob_mv_context[i][j + 9 + 3];
			dst += 4;
		}
	}
	for (i = 0; i < 2; ++i) {
		dst[0] = inst->entropy.prob_mv_context[i][0 + 2];
		dst[1] = inst->entropy.prob_mv_context[i][1 + 2];
		dst[2] = inst->entropy.prob_mv_context[i][2 + 2];
		dst[3] = inst->entropy.prob_mv_context[i][3 + 2];
		dst[4] = inst->entropy.prob_mv_context[i][4 + 2];
		dst[5] = inst->entropy.prob_mv_context[i][5 + 2];
		dst[6] = inst->entropy.prob_mv_context[i][6 + 2];
		dst[7] = 0;	/*unused */
		dst += 8;
	}

	/* coeff probs (header part) */
	dst = (RK_U8 *)inst->prob_tbl.vir_addr;
	dst += (8 * 7);
	for (i = 0; i < 4; ++i) {
		for (j = 0; j < 8; ++j) {
			for (k = 0; k < 3; ++k) {
				dst[0] = inst->entropy.prob_coeffs[i][j][k][0];
				dst[1] = inst->entropy.prob_coeffs[i][j][k][1];
				dst[2] = inst->entropy.prob_coeffs[i][j][k][2];
				dst[3] = inst->entropy.prob_coeffs[i][j][k][3];
				dst += 4;
			}
		}
	}

	/* coeff probs (footer part) */
	dst = (RK_U8 *)inst->prob_tbl.vir_addr;
	dst += (8 * 55);
	for (i = 0; i < 4; ++i) {
		for (j = 0; j < 8; ++j) {
			for (k = 0; k < 3; ++k) {
				dst[0] = inst->entropy.prob_coeffs[i][j][k][4];
				dst[1] = inst->entropy.prob_coeffs[i][j][k][5];
				dst[2] = inst->entropy.prob_coeffs[i][j][k][6];
				dst[3] = inst->entropy.prob_coeffs[i][j][k][7];
				dst[4] = inst->entropy.prob_coeffs[i][j][k][8];
				dst[5] = inst->entropy.prob_coeffs[i][j][k][9];
				dst[6] = inst->entropy.prob_coeffs[i][j][k][10];
				dst[7] = 0;	/*unused */
				dst += 8;
			}
		}
	}
}

static int decinit_hwcfg(struct vp8decoder *inst)
{
	struct rkregister_ops *regops = inst->regproc->ops;
	int dec_mode =
	    inst->dec_mode == VP8HWD_VP7 ? DEC_MODE_VP7 : DEC_MODE_VP8;
	regops->_set_register_file(inst->regproc, HWIF_DEC_AXI_RD_ID, 0);
	regops->_set_register_file(inst->regproc, HWIF_DEC_TIMEOUT_E, 1);
	regops->_set_register_file(inst->regproc, HWIF_DEC_STRSWAP32_E, 1);
	regops->_set_register_file(inst->regproc, HWIF_DEC_STRENDIAN_E, 1);
	regops->_set_register_file(inst->regproc, HWIF_DEC_INSWAP32_E, 1);
	regops->_set_register_file(inst->regproc, HWIF_DEC_OUTSWAP32_E, 1);

	regops->_set_register_file(inst->regproc, HWIF_DEC_CLK_GATE_E, 1);
	regops->_set_register_file(inst->regproc, HWIF_DEC_IN_ENDIAN, 1);
	regops->_set_register_file(inst->regproc, HWIF_DEC_OUT_ENDIAN, 1);

	regops->_set_register_file(inst->regproc, HWIF_DEC_OUT_TILED_E, 0);
	regops->_set_register_file(inst->regproc, HWIF_DEC_MAX_BURST, 16);
	regops->_set_register_file(inst->regproc, HWIF_DEC_SCMD_DIS, 0);
	regops->_set_register_file(inst->regproc, HWIF_DEC_ADV_PRE_DIS, 0);
	regops->_set_register_file(inst->regproc, HWIF_DEC_LATENCY, 0);
	regops->_set_register_file(inst->regproc, HWIF_DEC_DATA_DISC_E, 0);

	regops->_set_register_file(inst->regproc, HWIF_DEC_IRQ, 0);
	regops->_set_register_file(inst->regproc, HWIF_DEC_AXI_WR_ID, 0);

	regops->_set_register_file(inst->regproc, HWIF_DEC_MODE, dec_mode);

	regops->_set_register_file(inst->regproc, HWIF_SEGMENT_BASE,
				   inst->segment_map.phy_addr);
	regops->_set_register_file(inst->regproc, HWIF_VP6HWPROBTBL_BASE,
				   inst->prob_tbl.phy_addr);

	return VP8__DEC_OK;
}

static int frame_hwcfg(struct vp8decoder *inst)
{
	struct rkregister_ops *regops = inst->regproc->ops;
	RK_U32 golden_phyaddr = 0;
	RK_U32 alternate_phyaddr = 0;
	if (!inst->_init_memed) {
		RK_U32 memory_size;
		int err;

		inst->_init_memed = 1;
		memory_size = (inst->mb_width * inst->mb_height + 3) >> 2;
		memory_size = 64 * ((memory_size + 63) >> 6);
		err = vpu_malloc_linear(&inst->segment_map, memory_size);
		if (err) {
			VPU_DRV_ERR("vpu_mem_alloc fail\n");
			return -1;
		}
		memset(inst->segment_map.vir_addr, 0, inst->segment_map.size);
		regops->_set_register_file(inst->regproc, HWIF_SEGMENT_BASE,
					   inst->segment_map.phy_addr);
	}
	regops->_set_register_file(inst->regproc, HWIF_PIC_MB_WIDTH,
				   inst->mb_width & 0x1FF);
	regops->_set_register_file(inst->regproc, HWIF_PIC_MB_HEIGHT_P,
				   inst->mb_height & 0xFF);
	regops->_set_register_file(inst->regproc, HWIF_PIC_MB_W_EXT,
				   inst->mb_width >> 9);
	regops->_set_register_file(inst->regproc, HWIF_PIC_MB_H_EXT,
				   inst->mb_height >> 8);

	regops->_set_register_file(inst->regproc, HWIF_DEC_OUT_DIS, 0);

	regops->_set_register_file(inst->regproc, HWIF_DEC_OUT_BASE,
				   inst->frame_out->vpumem.phy_addr);
	if (inst->key_frame) {
		if (!vpu_mem_judge_iommu()) {
			u32 uv_base = inst->frame_out->vpumem.phy_addr +
				((inst->mb_width * inst->mb_height) << 8);
			regops->_set_register_file(inst->regproc,
						   HWIF_REFER0_BASE,
						   uv_base);
		} else {
			u32 uv_base = inst->frame_out->vpumem.phy_addr |
				((inst->mb_width * inst->mb_height) << 18);
			regops->_set_register_file(inst->regproc,
						   HWIF_REFER0_BASE,
						   uv_base);
		}
	} else if (inst->frame_ref && inst->frame_ref->vpumem.phy_addr) {
		regops->_set_register_file(inst->regproc, HWIF_REFER0_BASE,
					   inst->frame_ref->vpumem.phy_addr);
	} else {
		regops->_set_register_file(inst->regproc, HWIF_REFER0_BASE,
					   inst->frame_out->vpumem.phy_addr);
	}

	/* golden reference */
	if (inst->frame_golden && inst->frame_golden->vpumem.phy_addr) {
		golden_phyaddr = inst->frame_golden->vpumem.phy_addr;
		/*regops->_set_register_file(inst->regproc, HWIF_REFER4_BASE,
		  inst->frame_golden->vpumem.phy_addr);*/
	} else {
		golden_phyaddr = inst->frame_out->vpumem.phy_addr;
		/*regops->_set_register_file(inst->regproc, HWIF_REFER4_BASE,
		  inst->frame_out->vpumem.phy_addr);*/
	}
	if (!vpu_mem_judge_iommu()) {
		regops->_set_register_file(inst->regproc, HWIF_REFER4_BASE,
					   golden_phyaddr);
		regops->_set_register_file(inst->regproc, HWIF_GREF_SIGN_BIAS,
					   inst->ref_frame_sign_bias[0]);
	} else {
		/*regops->_set_register_file(inst->regproc, HWIF_GREF_SIGN_BIAS,
		  inst->ref_frame_sign_bias[0]);*/
		regops->_set_register_file(inst->regproc, HWIF_REFER4_BASE,
					   golden_phyaddr |
					   (inst->ref_frame_sign_bias[0] <<
					    10));
	}

	/* alternate reference */
	if (inst->frame_alternate && inst->frame_alternate->vpumem.phy_addr) {
		alternate_phyaddr = inst->frame_alternate->vpumem.phy_addr;
		/*regops->_set_register_file(inst->regproc, HWIF_REFER5_BASE,
		  inst->frame_alternate->vpumem.phy_addr);*/
	} else {
		alternate_phyaddr = inst->frame_out->vpumem.phy_addr;
		/*regops->_set_register_file(inst->regproc, HWIF_REFER5_BASE,
		  inst->frame_out->vpumem.phy_addr);*/
	}

	if (!vpu_mem_judge_iommu()) {
		regops->_set_register_file(inst->regproc, HWIF_REFER5_BASE,
					   alternate_phyaddr);
		regops->_set_register_file(inst->regproc, HWIF_GREF_SIGN_BIAS,
					   inst->ref_frame_sign_bias[1]);
	} else {
		/*regops->_set_register_file(inst->regproc, HWIF_AREF_SIGN_BIAS,
		  inst->ref_frame_sign_bias[1]);*/
		regops->_set_register_file(inst->regproc, HWIF_REFER5_BASE,
					   alternate_phyaddr |
					   (inst->ref_frame_sign_bias[1] <<
					    10));
	}

	regops->_set_register_file(inst->regproc, HWIF_PIC_INTER_E,
				   !inst->key_frame);

	/* mb skip mode [_codec X] */
	regops->_set_register_file(inst->regproc, HWIF_SKIP_MODE,
				   !inst->coeff_skip_mode);

	/* loop filter */
	regops->_set_register_file(inst->regproc, HWIF_FILT_TYPE,
				   inst->loop_filter_type);
	regops->_set_register_file(inst->regproc, HWIF_FILT_SHARPNESS,
				   inst->loop_filter_sharpness);

	if (!inst->segmentation_enabled)
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_0,
					   inst->loop_filter_level);
	else if (inst->segment_feature_mode) {
		/* absolute mode */
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_0,
					   inst->segment_lf[0]);
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_1,
					   inst->segment_lf[1]);
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_2,
					   inst->segment_lf[2]);
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_3,
					   inst->segment_lf[3]);
	} else {
		/* delta mode */
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_0,
					   CLIP3(0, 63,
						 inst->loop_filter_level +
						 inst->segment_lf[0]));
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_1,
					   CLIP3(0, 63,
						 inst->loop_filter_level +
						 inst->segment_lf[1]));
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_2,
					   CLIP3(0, 63,
						 inst->loop_filter_level +
						 inst->segment_lf[2]));
		regops->_set_register_file(inst->regproc, HWIF_FILT_LEVEL_3,
					   CLIP3(0, 63,
						 inst->loop_filter_level +
						 inst->segment_lf[3]));
	}

	regops->_set_register_file(inst->regproc, HWIF_SEGMENT_E,
				   inst->segmentation_enabled);
	regops->_set_register_file(inst->regproc, HWIF_SEGMENT_UPD_E,
				   inst->segmentation_map_update);

	/* TODO: seems that ref dec does not disable filtering based on
	   version, check */
	/*regops->_set_register_file(inst->regproc,  HWIF_FILTERING_DIS,
	  inst->vp_version >= 2); */
	regops->_set_register_file(inst->regproc, HWIF_FILTERING_DIS,
				   inst->loop_filter_level == 0);

	/* full pell chroma mvs for VP8 version 3 */
	regops->_set_register_file(inst->regproc, HWIF_CH_MV_RES,
				   inst->dec_mode == VP8HWD_VP7 ||
				   inst->vp_version != 3);

	regops->_set_register_file(inst->regproc, HWIF_BILIN_MC_E,
				   inst->dec_mode == VP8HWD_VP8 &&
				   (inst->vp_version & 0x3));

	/* first bool decoder status */
	regops->_set_register_file(inst->regproc, HWIF_BOOLEAN_VALUE,
				   (inst->bitstr.value >> 24) & (0xFFU));

	regops->_set_register_file(inst->regproc, HWIF_BOOLEAN_RANGE,
				   inst->bitstr.range & (0xFFU));

	/* QP */
	if (inst->dec_mode == VP8HWD_VP7) {
		/* LUT */
		regops->_set_register_file(inst->regproc, HWIF_QUANT_0,
					   _y_dc_q_lookup[inst->qp_y_dc]);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_1,
					   _y_ac_q_lookup[inst->qp_y_ac]);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_2,
					   _y2_dc_q_lookup[inst->qp_y2_dc]);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_3,
					   _y2_ac_q_lookup[inst->qp_y2_ac]);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_4,
					   _uv_dc_q_lookup[inst->qp_ch_dc]);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_5,
					   _uv_ac_q_lookup[inst->qp_ch_ac]);
	} else {
		if (!inst->segmentation_enabled) {
			regops->_set_register_file(inst->regproc, HWIF_QUANT_0,
						   inst->qp_y_ac);
		} else if (inst->segment_feature_mode) {
			/* absolute mode */
			regops->_set_register_file(inst->regproc, HWIF_QUANT_0,
						   inst->segment_qp[0]);
			regops->_set_register_file(inst->regproc, HWIF_QUANT_1,
						   inst->segment_qp[1]);
			regops->_set_register_file(inst->regproc, HWIF_QUANT_2,
						   inst->segment_qp[2]);
			regops->_set_register_file(inst->regproc, HWIF_QUANT_3,
						   inst->segment_qp[3]);
		} else {
			/* delta mode */
			regops->_set_register_file(inst->regproc, HWIF_QUANT_0,
						   CLIP3(0, 127,
							 inst->qp_y_ac +
							 inst->segment_qp[0]));
			regops->_set_register_file(inst->regproc, HWIF_QUANT_1,
						   CLIP3(0, 127,
							 inst->qp_y_ac +
							 inst->segment_qp[1]));
			regops->_set_register_file(inst->regproc, HWIF_QUANT_2,
						   CLIP3(0, 127,
							 inst->qp_y_ac +
							 inst->segment_qp[2]));
			regops->_set_register_file(inst->regproc, HWIF_QUANT_3,
						   CLIP3(0, 127,
							 inst->qp_y_ac +
							 inst->segment_qp[3]));
		}
		regops->_set_register_file(inst->regproc, HWIF_QUANT_DELTA_0,
					   inst->qp_y_dc);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_DELTA_1,
					   inst->qp_y2_dc);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_DELTA_2,
					   inst->qp_y2_ac);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_DELTA_3,
					   inst->qp_ch_dc);
		regops->_set_register_file(inst->regproc, HWIF_QUANT_DELTA_4,
					   inst->qp_ch_ac);

		if (inst->mode_ref_lf_enabled) {
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_REF_ADJ_0,
						   inst->mb_ref_lf_delta[0]);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_REF_ADJ_1,
						   inst->mb_ref_lf_delta[1]);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_REF_ADJ_2,
						   inst->mb_ref_lf_delta[2]);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_REF_ADJ_3,
						   inst->mb_ref_lf_delta[3]);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_MB_ADJ_0,
						   inst->mb_mode_lf_delta[0]);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_MB_ADJ_1,
						   inst->mb_mode_lf_delta[1]);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_MB_ADJ_2,
						   inst->mb_mode_lf_delta[2]);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_MB_ADJ_3,
						   inst->mb_mode_lf_delta[3]);
		} else {
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_REF_ADJ_0, 0);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_REF_ADJ_1, 0);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_REF_ADJ_2, 0);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_REF_ADJ_3, 0);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_MB_ADJ_0, 0);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_MB_ADJ_1, 0);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_MB_ADJ_2, 0);
			regops->_set_register_file(inst->regproc,
						   HWIF_FILT_MB_ADJ_3, 0);
		}
	}

	/* scan order */
	if (inst->dec_mode == VP8HWD_VP7) {
		int i;

		for (i = 1; i < 16; i++)
			regops->_set_register_file(inst->regproc,
						   _scan_tbl_reg_id[i],
						   inst->vp7_scan_order[i]);
	}

	/* prediction filter taps */
	/* normal 6-tap filters */
	if ((inst->vp_version & 0x3) == 0 || inst->dec_mode == VP8HWD_VP7) {
		int i, j;

		for (i = 0; i < 8; i++) {
			for (j = 0; j < 4; j++)
				regops->_set_register_file
				    (inst->regproc,
				     _tap_reg_id[i][j], mc_filter[i][j + 1]);
			if (i == 2) {
				regops->_set_register_file
				    (inst->regproc, HWIF_PRED_TAP_2_M1,
				     mc_filter[i][0]);
				regops->_set_register_file
				    (inst->regproc, HWIF_PRED_TAP_2_4,
				     mc_filter[i][5]);
			} else if (i == 4) {
				regops->_set_register_file
				    (inst->regproc, HWIF_PRED_TAP_4_M1,
				     mc_filter[i][0]);
				regops->_set_register_file
				    (inst->regproc, HWIF_PRED_TAP_4_4,
				     mc_filter[i][5]);
			} else if (i == 6) {
				regops->_set_register_file
				    (inst->regproc, HWIF_PRED_TAP_6_M1,
				     mc_filter[i][0]);
				regops->_set_register_file
				    (inst->regproc, HWIF_PRED_TAP_6_4,
				     mc_filter[i][5]);
			}
		}
	}
	/* TODO: tarviiko tapit bilinear caselle? */

	if (inst->dec_mode == VP8HWD_VP7) {
		regops->_set_register_file(inst->regproc, HWIF_INIT_DC_COMP0,
					   inst->dc_pred[0]);
		regops->_set_register_file(inst->regproc, HWIF_INIT_DC_COMP1,
					   inst->dc_pred[1]);
		regops->_set_register_file(inst->regproc, HWIF_INIT_DC_MATCH0,
					   inst->dc_match[0]);
		regops->_set_register_file(inst->regproc, HWIF_INIT_DC_MATCH1,
					   inst->dc_match[1]);
		regops->_set_register_file(inst->regproc, HWIF_VP7_VERSION,
					   inst->vp_version != 0);
	}
	{
		RK_U32 i, tmp;
		RK_U32 hw_bit_pos;
		RK_U32 tmp_addr;
		RK_U32 tmp2;
		RK_U32 byte_offset;
		RK_U32 extra_bytes_packed = 0;

		RK_U32 strm_bus_address = inst->bitstream.phy_addr;
		/* start of control partition */
		tmp = (inst->bitstr.pos) * 8 + (8 - inst->bitstr.count);

		if (inst->frame_tag_size == 4)
			tmp += 8;

		if (inst->dec_mode == VP8HWD_VP8 && inst->key_frame)
			extra_bytes_packed += 7;

		tmp += extra_bytes_packed * 8;

		tmp_addr = tmp / 8;
		hw_bit_pos = (tmp_addr & DEC_8190_ALIGN_MASK) * 8;
		tmp_addr &= (~DEC_8190_ALIGN_MASK);/* align the base */

		hw_bit_pos += tmp & 0x7;

		byte_offset = tmp_addr;
		if (!vpu_mem_judge_iommu())
			tmp_addr += strm_bus_address;
		else
			tmp_addr = strm_bus_address | (tmp_addr << 10);

		/* control partition */
		regops->_set_register_file(inst->regproc, HWIF_VP6HWPART1_BASE,
					   tmp_addr);
		regops->_set_register_file(inst->regproc, HWIF_STRM1_START_BIT,
					   hw_bit_pos);

		/* total stream length */
		/*tmp = inst->bitstr.stream_end_pos -
		  (tmp_addr - strm_bus_address); */

		/* calculate dct partition length here instead */
		tmp =
		    inst->bitstr.stream_end_pos + inst->frame_tag_size -
		    inst->dct_partition_offsets[0];
		tmp += (inst->nbr_dct_partitions - 1) * 3;
		tmp2 = extra_bytes_packed + inst->dct_partition_offsets[0];
		tmp += (tmp2 & 0x7);

		regops->_set_register_file(inst->regproc,
						       HWIF_STREAM_LEN, tmp);

		/* control partition length */
		tmp =
		    inst->offset_to_dct_parts + inst->frame_tag_size -
		    (byte_offset - extra_bytes_packed);
		if (inst->dec_mode == VP8HWD_VP7)
			/* give extra byte for VP7 to pass test cases */
			tmp++;

		regops->_set_register_file(inst->regproc, HWIF_STREAM1_LEN,
					   tmp);

		/* number of dct partitions */
		regops->_set_register_file(inst->regproc, HWIF_COEFFS_PART_AM,
					   inst->nbr_dct_partitions - 1);

		/* base addresses and bit offsets of dct partitions */
		for (i = 0; i < inst->nbr_dct_partitions; i++) {
			if (!vpu_mem_judge_iommu()) {
				tmp_addr = strm_bus_address +
					   extra_bytes_packed +
					   inst->dct_partition_offsets[i];
				byte_offset = tmp_addr & 0x7;
				regops->_set_register_file(inst->regproc,
							   _dct_base_id[i],
							   tmp_addr &
							   0xFFFFFFF8);
				regops->_set_register_file(inst->regproc,
							   _dct_start_bit[i],
							   byte_offset * 8);
			} else {
				tmp_addr = extra_bytes_packed +
					   inst->dct_partition_offsets[i];
				byte_offset = tmp_addr & 0x7;
				tmp_addr = tmp_addr & 0xFFFFFFF8;
				regops->_set_register_file(inst->regproc,
							   _dct_base_id[i],
							   strm_bus_address |
							   (tmp_addr << 10));
				regops->_set_register_file(inst->regproc,
							   _dct_start_bit[i],
							   byte_offset * 8);
			}
		}
	}
	return VP8__DEC_OK;
}

static int decoder_int(struct vp8decoder *inst)
{
	int err;
	inst->frame_cnt = 0;
	inst->_init_memed = 0;
	inst->dec_mode = VP8HWD_VP8;

	inst->socket = vpu_client_init(VPU_DEC);
	if (inst->socket >= 0) {
		VPU_DRV_DBG("vp8: VPU_send_msg VPU_CMD_REGISTER success\n");
	} else {
		VPU_DRV_ERR("vp8: VPU_send_msg VPU_CMD_REGISTER failed\n");
		return -1;
	}
	err = vpu_malloc_linear(&inst->prob_tbl, PROB_TABLE_SIZE);
	if (err) {
		VPU_DRV_ERR("err = 0x%x\n", err);
		return -1;
	}
	err = vpu_malloc_linear(&inst->bitstream, 0x80000);
	if (err) {
		VPU_DRV_ERR("err = 0x%x\n", err);
		return -1;
	}
	inst->vpu_pp = create_postprocess_inst();
	inst->regproc = create_rkregister_inst();
	inst->regproc->ops->_set_register_map_addr(inst->regproc,
						   inst->reg_base);
	inst->vpu_pp->reg = inst->regproc;

	inst->vpu_pp->pp_pipeline = 1;
	inst->vpu_pp->pp_scale = 1;
	inst->vpu_pp->pp_light = 0;
	inst->vpu_pp->pp_sat = 0;
	inst->vpu_pp->pp_en = 1;
	decinit_hwcfg(inst);
	inst->frmanager = create_framemanager_inst();
	inst->frmanager->ops->init(inst->frmanager, 8);

	return VP8__DEC_OK;
}

static int decoder_frame(struct vp8decoder *inst, RK_U8 *pbuff,
	RK_U32 size, struct VPU_POSTPROCESSING *ppcfg)
{
	RK_U8 *pstr;
	struct VPU_BITSTREAM *strinfo = (struct VPU_BITSTREAM *)pbuff;
	RK_U32 frame_dec_error = 0;
	int err = 0;
	struct framemanager_ops *fmgr_ops = inst->frmanager->ops;
	struct rkregister_ops *regops = inst->regproc->ops;

	strinfo->_slice_length = swap32bit(strinfo->_slice_length);
	if (size < strinfo->_slice_length + sizeof(struct VPU_BITSTREAM)) {
		VPU_DRV_ERR("invalid input stream length\n");
		return -1;
	}
	if (size > inst->bitstream.size + sizeof(struct VPU_BITSTREAM)) {
		vpu_free_linear(&inst->bitstream);
		err = vpu_malloc_linear(&inst->bitstream,
					(size - sizeof(struct VPU_BITSTREAM) +
					 1023) & (~1023));
		if (err) {
			VPU_DRV_ERR("VPU_mem allco fail\n");
			return -1;
		}
	}
	pbuff += sizeof(struct VPU_BITSTREAM);
	pstr = (RK_U8 *)inst->bitstream.vir_addr;
	memcpy((void *)pstr, (void *)pbuff, strinfo->_slice_length);
	if (vpu_mem_clean(&inst->bitstream)) {
		VPU_DRV_ERR("vp8 VPU_mem_clean error");
		return -1;
	}
	decoder_frame_header(inst, pstr, strinfo->_slice_length);
	vp8hwd_set_partition_offsets(inst, pstr, strinfo->_slice_length);
	VP8_hwd_asic_prob_update(inst);
	inst->frame_out = fmgr_ops->get_frame(inst->frmanager,
					      inst->mb_width *
					      inst->mb_height * 384,
					      inst->vpumem_ctx);
	if (!inst->frame_out) {
		VPU_DRV_ERR("could not get a frame from framemanager\n");
		return -1;
	}
	inst->frame_out->show_time = strinfo->_slice_time;
	inst->frame_out->_frame_width = inst->mb_width << 4;
	inst->frame_out->_frame_height = inst->mb_height << 4;
	inst->frame_out->_output_width = inst->width;
	inst->frame_out->_output_height = inst->height;
	inst->frame_out->display_width = inst->width;
	inst->frame_out->display_height = inst->height;
	inst->frame_out->_color_type = PP_IN_FORMAT_YUV420SEMI;
	inst->frame_out->_decode_frm_num = ++inst->frame_cnt;
	inst->frame_out->_frame_bus_addr[0] = inst->frame_out->vpumem.phy_addr;
	inst->frame_out->_frame_bus_addr[1] =
	    inst->frame_out->_frame_bus_addr[0] +
	    ((inst->mb_width * inst->mb_height) << 8);
	frame_hwcfg(inst);
	if (vpu_mem_clean(&inst->prob_tbl)) {
		VPU_DRV_ERR("vp8 VPU_mem_clean error");
		return -1;
	}
	if (ppcfg)
		;
	/*vpu_pp->setup_pp(&inst->frame_out, &pp_outframe);*/
	/*vpu_pp->start_pp();*/
	{
		/*  reg[1] = 0;
		   for(i=2;i<100;i++)
		   reg[i] = inst->reg_base[i];
		   reg[1] = 1;
		   while((reg[1]&0x1000)==0); */

		enum VPU_CMD_TYPE cmd;
		RK_U32 tempreg[100];

		regops->_set_register_file(inst->regproc, HWIF_DEC_E, 1);

		{
			int i;
			for (i = 0; i < VPU_REG_NUM_DEC; i++) {
				VPU_DRV_DBG("reg[%d] = 0x%x", i,
					    inst->reg_base[i]);
			}
		}
		vpu_client_send_reg(inst->socket,
				    (RK_U32 *)&inst->reg_base[0],
				    VPU_REG_NUM_DEC);
		{
			RK_S32 len;
			if (vpu_client_wait_result
			    (inst->socket, (RK_U32 *)&tempreg[0],
			     VPU_REG_NUM_DEC, &cmd, &len))
				VPU_DRV_DBG("VPU_client_wait_result error\n");
			frame_dec_error = tempreg[1];
		}
		/* rollback inst->entropy probabilities if refresh is
		   not set */
		if (inst->refresh_entropy_probs == 0) {
			memcpy((void *)&inst->entropy,
			       (void *)&inst->entropy_last,
			       sizeof(struct vp8_entropy_probs_t));
			memcpy((void *)inst->vp7_scan_order,
			       (void *)inst->vp7_prev_scan_order,
			       sizeof(inst->vp7_scan_order));
		}
		if (inst->dec_mode == VP8HWD_VP7) {
			inst->dc_pred[0] =
			    regops->_get_register_file(inst->regproc,
						       HWIF_INIT_DC_COMP0);
			inst->dc_pred[1] =
			    regops->_get_register_file(inst->regproc,
						       HWIF_INIT_DC_COMP1);
			inst->dc_match[0] =
			    regops->_get_register_file(inst->regproc,
						       HWIF_INIT_DC_MATCH0);
			inst->dc_match[1] =
			    regops->_get_register_file(inst->regproc,
						       HWIF_INIT_DC_MATCH1);
		}
		if (inst->dec_mode != VP8HWD_WEBP) {
			if (inst->copy_buffer_to_alternate == 1) {
				fmgr_ops->free_frame(inst->frmanager,
						     inst->frame_alternate);
				inst->frame_alternate = inst->frame_ref;
				fmgr_ops->employ_frame(inst->frmanager,
						       inst->frame_alternate);
			} else if (inst->copy_buffer_to_alternate == 2) {
				fmgr_ops->free_frame(inst->frmanager,
						     inst->frame_alternate);
				inst->frame_alternate = inst->frame_golden;
				fmgr_ops->employ_frame(inst->frmanager,
						       inst->frame_alternate);
			}

			if (inst->copy_buffer_to_golden == 1) {
				fmgr_ops->free_frame(inst->frmanager,
						     inst->frame_golden);
				inst->frame_golden = inst->frame_ref;
				fmgr_ops->employ_frame(inst->frmanager,
						       inst->frame_golden);
			} else if (inst->copy_buffer_to_golden == 2) {
				fmgr_ops->free_frame(inst->frmanager,
						     inst->frame_golden);
				inst->frame_golden = inst->frame_alternate;
				fmgr_ops->employ_frame(inst->frmanager,
						       inst->frame_golden);
			}

			if ((frame_dec_error & 0x1000) == 0x1000) {
				/*if (1)//!corrupted)*/
				if (inst->refresh_golden) {
					fmgr_ops->free_frame
					    (inst->frmanager,
					     inst->frame_golden);
					inst->frame_golden = inst->frame_out;
					fmgr_ops->employ_frame
					    (inst->frmanager,
					     inst->frame_golden);
				}

				if (inst->refresh_alternate) {
					fmgr_ops->free_frame
					    (inst->frmanager,
					     inst->frame_alternate);
					inst->frame_alternate =
					    inst->frame_out;
					fmgr_ops->employ_frame
					    (inst->frmanager,
					     inst->frame_alternate);
				}

				if (inst->refresh_last) {
					fmgr_ops->free_frame
					    (inst->frmanager,
					     inst->frame_ref);
					inst->frame_ref = inst->frame_out;
					fmgr_ops->employ_frame
					    (inst->frmanager,
					     inst->frame_ref);
				}
			}
			if (inst->show_frame)
				fmgr_ops->push_display(inst->frmanager,
						       inst->frame_out);
			fmgr_ops->free_frame(inst->frmanager, inst->frame_out);
		}
		/*while(1);*/
	}
	return VP8__DEC_OK;
}

static void get_displayframe(struct vp8decoder *inst, struct VPU_FRAME *frame)
{
	struct VPU_FRAME *fr;
	struct framemanager_ops *fmgr_ops = inst->frmanager->ops;

	fr = fmgr_ops->get_display(inst->frmanager);
	if (fr) {
		*frame = *fr;
		if (vpu_mem_duplicate(&frame->vpumem, &fr->vpumem))
			VPU_DRV_ERR("VPU_mem_duplicate fail\n");
		fmgr_ops->free_frame(inst->frmanager, fr);
	} else {
		memset(frame, 0, sizeof(struct VPU_FRAME));
	}
}

static void reset_keyframestate(struct vp8decoder *inst)
{
	struct VPU_FRAME *fr;
	struct framemanager_ops *fmgr_ops = inst->frmanager->ops;

	do {
		fr = fmgr_ops->get_display(inst->frmanager);
		if (fr)
			fmgr_ops->free_frame(inst->frmanager, fr);
	} while (fr != NULL);

	if (inst->frame_ref && inst->frame_ref->vpumem.phy_addr)
		fmgr_ops->free_frame(inst->frmanager,
						 inst->frame_ref);
	if (inst->frame_alternate && inst->frame_alternate->vpumem.phy_addr)
		fmgr_ops->free_frame(inst->frmanager,
						 inst->frame_alternate);
	if (inst->frame_golden && inst->frame_golden->vpumem.phy_addr)
		fmgr_ops->free_frame(inst->frmanager,
						 inst->frame_golden);
	inst->frame_golden = NULL;
	inst->frame_ref = NULL;
	inst->frame_alternate = NULL;
}

struct vp8decoder_ops vp8dec_ops = {
	.decoder_int = decoder_int,
	.decoder_frame_header = decoder_frame_header,
	.decoder_frame = decoder_frame,
	.get_displayframe = get_displayframe,
	.reset_keyframestate = reset_keyframestate,
};

struct vp8decoder *create_vp8decoder_inst()
{
	struct vp8decoder *inst =
	    kzalloc(sizeof(struct vp8decoder), GFP_KERNEL);

	inst->ops = &vp8dec_ops;

	return inst;
}

void release_vp8decoder_inst(struct vp8decoder *inst)
{
	if (inst->prob_tbl.phy_addr)
		vpu_free_linear(&inst->prob_tbl);
	if (inst->bitstream.phy_addr)
		vpu_free_linear(&inst->bitstream);
	if (inst->segment_map.phy_addr)
		vpu_free_linear(&inst->segment_map);

	release_postprocess_inst(inst->vpu_pp);
	release_rkregister_inst(inst->regproc);
	release_framemanager_inst(inst->frmanager);

	kfree(inst);
}
