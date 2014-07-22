/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--         only as expressly authorized by a licensing agreement from        --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--      In the event of publication, the following notice is applicable:     --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--         The entire notice above must be reproduced on all copies.         --
--                                                                           --
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
	Include headers
-----------------------------------------------------------------------------*/

#include "../include/vp8macroblocktools.h"
#include "../include/vp8quanttable.h"

/*----------------------------------------------------------------------------
	External compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
	Module defines
-----------------------------------------------------------------------------*/
/*----------------------------------------------------------------------------
	Local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
	InitQuantTables		TODO delta
-----------------------------------------------------------------------------*/
void _init_quant_tables(struct vp8_instance_s *mbs)
{
	s32 i, j, tmp;
	struct qp *qp;
	int idx;

	for (i = 0; i < QINDEX_RANGE; i++) {
		/* _quant table for 1'st order luminance */
		qp = &mbs->qpY1[i];
		for (j = 0; j < 2; j++) {
			if (j == 0) {
				idx = CLIP3(i, 0, QINDEX_RANGE - 1);
				tmp = _dc_q_lookup[idx];
			} else {
				idx = CLIP3(i, 0, QINDEX_RANGE - 1);
				tmp = _ac_q_lookup[idx];
			}
			qp->quant[j] = MIN((1 << 16) / tmp, 0x3FFF);
			qp->zbin[j] = ((_q_zbin_factors[i] * tmp) + 64) >> 7;
			qp->round[j] = (_q_rounding_factors[i] * tmp) >> 7;
			qp->dequant[j] = tmp;
		}

		/* _quant table for 2'st order luminance */
		qp = &mbs->qpY2[i];
		for (j = 0; j < 2; j++) {
			if (j == 0) {
				idx = CLIP3(i, 0, QINDEX_RANGE - 1);
				tmp = _dc_q_lookup[idx];
				tmp = tmp * 2;
			} else {
				idx = CLIP3(i, 0, QINDEX_RANGE - 1);
				tmp = _ac_q_lookup[idx];
				tmp = (tmp * 155) / 100;
				if (tmp < 8)
					tmp = 8;
			}
			qp->quant[j] = MIN((1 << 16) / tmp, 0x3FFF);
			qp->zbin[j] = ((_q_zbin_factors[i] * tmp) + 64) >> 7;
			qp->round[j] = (_q_rounding_factors[i] * tmp) >> 7;
			qp->dequant[j] = tmp;
		}

		/* quant table for chrominance */
		qp = &mbs->qp_ch[i];
		for (j = 0; j < 2; j++) {
			if (j == 0) {
				idx = CLIP3(i, 0, QINDEX_RANGE - 1);
				tmp = _dc_q_lookup[idx];
				if (tmp > 132)
					tmp = 132;
			} else {
				idx = CLIP3(i, 0, QINDEX_RANGE - 1);
				tmp = _ac_q_lookup[idx];
			}
			qp->quant[j] = MIN((1 << 16) / tmp, 0x3FFF);
			qp->zbin[j] = ((_q_zbin_factors[i] * tmp) + 64) >> 7;
			qp->round[j] = (_q_rounding_factors[i] * tmp) >> 7;
			qp->dequant[j] = tmp;
		}
	}
}
