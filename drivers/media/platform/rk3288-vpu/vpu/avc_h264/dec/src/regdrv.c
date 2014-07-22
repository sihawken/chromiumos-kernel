/*-----------------------------------------------------------------------------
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
-------------------------------------------------------------------------------
--
--  Description :
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Include headers
-----------------------------------------------------------------------------*/

#include "../include/regdrv.h"

/*----------------------------------------------------------------------------
    External compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Module defines
-----------------------------------------------------------------------------*/

#ifdef _ASSERT_USED
#ifndef ASSERT
#include <assert.h>
#define ASSERT(expr) assert(expr)
#endif
#else
#define ASSERT(expr)
#endif

static const u32 reg_mask[33] = { 0x00000000,
	0x00000001, 0x00000003, 0x00000007, 0x0000000F,
	0x0000001F, 0x0000003F, 0x0000007F, 0x000000FF,
	0x000001FF, 0x000003FF, 0x000007FF, 0x00000FFF,
	0x00001FFF, 0x00003FFF, 0x00007FFF, 0x0000FFFF,
	0x0001FFFF, 0x0003FFFF, 0x0007FFFF, 0x000FFFFF,
	0x001FFFFF, 0x003FFFFF, 0x007FFFFF, 0x00FFFFFF,
	0x01FFFFFF, 0x03FFFFFF, 0x07FFFFFF, 0x0FFFFFFF,
	0x1FFFFFFF, 0x3FFFFFFF, 0x7FFFFFFF, 0xFFFFFFFF
};

/* { SWREG, BITS, POSITION } */
static const u32 hw_dec_reg_spec[HWIF_LAST_REG + 1][3] = {
/* include script-generated part */
#include "../include/6731table.h"
/* HWIF_DEC_IRQ_STAT */ {1, 7, 12},
/* HWIF_PP_IRQ_STAT */ {60, 2, 12},
/* dummy entry */ {0, 0, 0}
};

/*extern _disp_linear_mem   _display_buff[3];*/

/*----------------------------------------------------------------------------
    _local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    _functions
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    _function name: _set_dec_register
-
-        _functional description:
-
-        _inputs:
-
-        _outputs:
-
-        _returns:
-
-----------------------------------------------------------------------------*/
void _set_dec_register(u32 *reg_base, u32 id, u32 value)
{
	u32 tmp;

	ASSERT(id < HWIF_LAST_REG);

	tmp = reg_base[hw_dec_reg_spec[id][0]];
	tmp &= ~(reg_mask[hw_dec_reg_spec[id][1]] << hw_dec_reg_spec[id][2]);
	tmp |=
	    (value & reg_mask[hw_dec_reg_spec[id][1]]) <<
	    hw_dec_reg_spec[id][2];
	reg_base[hw_dec_reg_spec[id][0]] = tmp;
}

/*----------------------------------------------------------------------------
-
-  _function name: _get_dec_register
-
-      _functional description:
-
-      _inputs:
-
-      _outputs:
-
-      _returns:
-
-----------------------------------------------------------------------------*/
u32 _get_dec_register(const u32 *reg_base, u32 id)
{
	u32 tmp;

	ASSERT(id < HWIF_LAST_REG);

	tmp = reg_base[hw_dec_reg_spec[id][0]];
	tmp = tmp >> hw_dec_reg_spec[id][2];
	tmp &= reg_mask[hw_dec_reg_spec[id][1]];

	return tmp;
}
