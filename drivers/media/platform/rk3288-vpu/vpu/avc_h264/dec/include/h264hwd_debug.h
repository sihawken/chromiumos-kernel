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

#ifndef __H264DEBUG_H__
#define __H264DEBUG_H__

/* macro for assertion, used only when _ASSERT_USED is defined */
#ifdef _ASSERT_USED
#ifndef ASSERT
#include <assert.h>
#define ASSERT(expr) assert(expr)
#endif
#else
#define ASSERT(expr)
#endif

/*#define _DEBUG_PRINT*/
#define _ERROR_PRINT

/* macro for debug printing, used only when _DEBUG_PRINT is defined */
#ifdef _DEBUG_PRINT
#define LOG_TAG "h264_debug"
/*#include <stdio.h>
#include <utils/Log.h>*/
#define DEBUG_PRINT(args)	(printk args)
#else
#define DEBUG_PRINT(args)
#endif

/* macro for error printing, used only when _ERROR_PRINT is defined */
#ifdef _ERROR_PRINT
/*#include <stdio.h>*/
#define LOG_TAG "H264_DEBUG"

#define ERR_PRINT(msg)	pr_debug("ERROR: %s\n", msg)
#else
#define ERR_PRINT(msg)
#endif

#define DPBDEBUG /*ALOGV*/
#define DPBOUTDEBUG /*ALOGV*/
#endif				/* __H264DEBUG_H__ */
