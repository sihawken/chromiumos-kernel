/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
-
-  Description : H264 CABAC context table initialization
-
-----------------------------------------------------------------------------*/

#include "../include/H264Cabac.h"
#include "../include/H264CabacContext.h"
#include "../include/enccommon.h"
#include "../include/enccfg.h"

#define CLIP3(x, y, z)		(((z) < (x)) ? (x) : (((z) > (y)) ? (y) : (z)))

static void _swap_endianess(u32 *buf, u32 size_bytes)
{
#if (ENC8270_OUTPUT_SWAP_8 == 1)
	u32 i = 0;
	s32 words = size_bytes / 4;

	ASSERT((size_bytes % 8) == 0);

	while (words > 0) {
		u32 val = buf[i];
		u32 tmp = 0;

		tmp |= (val & 0xFF) << 24;
		tmp |= (val & 0xFF00) << 8;
		tmp |= (val & 0xFF0000) >> 8;
		tmp |= (val & 0xFF000000) >> 24;

#if (ENC8270_OUTPUT_SWAP_32 == 1)/* need this for 64-bit HW */
		{
			u32 val2 = buf[i + 1];
			u32 tmp2 = 0;

			tmp2 |= (val2 & 0xFF) << 24;
			tmp2 |= (val2 & 0xFF00) << 8;
			tmp2 |= (val2 & 0xFF0000) >> 8;
			tmp2 |= (val2 & 0xFF000000) >> 24;

			buf[i] = tmp2;
			words--;
			i++;
		}
#endif
		buf[i] = tmp;
		words--;
		i++;
	}
#endif
}

void _h264_cabac_init(u32 *context_table, u32 cabac_init_idc)
{
	const s32 (*ctx)[460][2];
	int i, j, qp;
	u8 *table = (u8 *)context_table;

	for (qp = 0; qp < 52; qp++) {
		/* _all QP values */
		for (j = 0; j < 2; j++) {
			/* _intra/_inter */
			if (j == 0)
				ctx =
				    /*lint -e(545) */&h264_context_init_intra;
			else
				ctx =
				    /*lint -e(545) */
				    &h264_context_init[cabac_init_idc];

			for (i = 0; i < 460; i++) {
				s32 m = (s32)(*ctx)[i][0];
				s32 n = (s32)(*ctx)[i][1];

				s32 pre_ctx_st =
				    CLIP3(1, 126, ((m * (s32)qp) >> 4) + n);

				if (pre_ctx_st <= 63) {
					int idx = qp * 464 * 2 + j * 464 + i;
					table[idx] =
					    (u8)((63 - pre_ctx_st) << 1);
				} else {
					int idx = qp * 464 * 2 + j * 464 + i;
					table[idx] =
					    (u8)(((pre_ctx_st - 64) << 1) | 1);
				}
			}
		}
	}

	_swap_endianess(context_table, 52 * 2 * 464);
}
