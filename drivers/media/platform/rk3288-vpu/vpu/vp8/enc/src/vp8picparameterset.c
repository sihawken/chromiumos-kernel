/*-----------------------------------------------------------------------------
--                                                                           --
--           This software is confidential and proprietary and may be used   --
--              only as expressly authorized by a licensing agreement from   --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--      In the event of publication, the following notice is applicable:     --
--                                                                           --
--                   (C) COPYRIGHT 2001 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--    The entire notice above must be reproduced on all copies.              --
--                                                                           --
------------------------------------------------------------------------------
--
--  Project  : kidder
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------

    Table of contents

    1. Include headers
    2. External compiler flags
    3. Module defines
    4. Local function prototypes
    5. Functions

-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include <linux/vmalloc.h>
#include "../include/vp8picparameterset.h"
#include "../include/enccommon.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

s32 _pic_parameter_set_alloc(struct ppss *ppss, s32 mb_per_picture)
{
	s32 status = ENCHW_OK;

	ppss->size = 1;
	ppss->store = vmalloc(ppss->size * sizeof(struct pps));
	if (ppss->store == NULL)
		return ENCHW_NOK;

	if (status != ENCHW_OK) {
		_pic_parameter_set_free(ppss);
		return ENCHW_NOK;
	}

	return ENCHW_OK;
}

void _pic_parameter_set_free(struct ppss *ppss)
{
	if (ppss->store == NULL)
		return;

	vfree(ppss->store);
	ppss->store = NULL;
}
