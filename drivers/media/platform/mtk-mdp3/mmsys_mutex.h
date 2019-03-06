#ifndef __MMSYS_MUTEX_H__
#define __MMSYS_MUTEX_H__

#include "mmsys_reg_base.h"
#include "mdp-platform.h"

#define MM_MUTEX_INTEN              (0x00)
#define MM_MUTEX_INTSTA             (0x04)
#define MM_MUTEX_CFG                (0x08)
//#define MM_MUTEX_TIMEOUT            (0x08)
//#define MM_MUTEX_COMMIT             (0x0C)
//#define MM_MUTEX_DEBUG_OUT_SEL      (0x30C)

#define MM_MUTEX_EN                 (0x20 + mutex_id * 0x20)
#define MM_MUTEX_GET                (0x24 + mutex_id * 0x20)
#define MM_MUTEX_RST                (0x28 + mutex_id * 0x20)
#define MM_MUTEX_MOD                (MM_MUTEX_MOD_OFFSET + mutex_id * 0x20)
#define MM_MUTEX_SOF                (MM_MUTEX_SOF_OFFSET + mutex_id * 0x20)


// MASK
#define MM_MUTEX_INTEN_MASK         (0x0FFF)
#define MM_MUTEX_INTSTA_MASK        (0x0FFF)
#define MM_MUTEX_DEBUG_OUT_SEL_MASK (0x03)
#define MM_MUTEX_CFG_MASK           (0x01)

#define MM_MUTEX_EN_MASK            (0x01)
#define MM_MUTEX_GET_MASK           (0x03)
#define MM_MUTEX_RST_MASK           (0x01)
#define MM_MUTEX_MOD_MASK           (0x07FFFFFF)
#define MM_MUTEX_SOF_MASK           (0x0F)

#endif  // __MMSYS_MUTEX_H__
