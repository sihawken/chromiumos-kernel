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
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef ENC_GET_OPTION
#define ENC_GET_OPTION

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/basetype.h"

/*----------------------------------------------------------------------------
    2. _external compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/
struct option_s {
	char *long_opt;
	char short_opt;
	s32 enable_arg;
};

struct argument_s {
	s32 opt_cnt;
	char *opt_arg;
	char *long_opt;
	char short_opt;
	s32 enable_arg;
};

/*----------------------------------------------------------------------------
    4. function prototypes
-----------------------------------------------------------------------------*/
s32 _enc_get_option(s32 argc, char **argv, struct option_s *,
	struct argument_s *);

#endif
