/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--  Abstract  :   Picture parameter set
--
-----------------------------------------------------------------------------*/

#ifndef VP8PIC_PARAMETER_SET_H
#define VP8PIC_PARAMETER_SET_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "enccommon.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/
#define SGM_CNT 4

struct sgm {
	bool map_modified;	/* _segmentation map has been modified */
	s32 id_cnt[SGM_CNT];	/* _id counts because of probability */
	/* _segment ID map is stored in ASIC SW/HW mem regs->segment_map */
};

struct pps {
	struct sgm sgm;		/* _segmentation data */
	s32 qp;			/* _final qp value of current macroblock */
	bool segment_enabled;	/* _segmentation enabled */
	s32 qp_sgm[SGM_CNT];	/* _qp if segments enabled (encoder set) */
	s32 level_sgm[SGM_CNT];	/* _level if segments enabled (encoder set) */
};

struct ppss {
	struct pps *store;		/* _picture parameter set tables */
	s32 size;		/* _size of above storage table */
	struct pps *pps;		/* _active picture parameter set */
	struct pps *prev_pps;		/* _previous picture parameter set */
	s32 qp_sgm[SGM_CNT];	/* _current qp and level of segmentation... */
	s32 level_sgm[SGM_CNT];	/* ...which are written to the stream */
};

/*----------------------------------------------------------------------------
    4. function prototypes
-----------------------------------------------------------------------------*/
s32 _pic_parameter_set_alloc(struct ppss *ppss, s32 mb_per_picture);
void _pic_parameter_set_free(struct ppss *ppss);

#endif
