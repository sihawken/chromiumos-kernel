/*
 * Copyright (C) 2015 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _EXYNOS_REGS_GSC_BLK_H_
#define _EXYNOS_REGS_GSC_BLK_H_

#define DISP1BLK_CFG				0x00
#define FIFORST_DISP1				(1 << 23)
#define MIXER0_SRC(n)				(n << 5)
#define MIXER0_SRC_MASK				(3 << 5)

#define GSCLBLK_CFG0				0x00
#define PXLASYNC_SW_RESET_GSCL(n)		(1 << (n))
#define GSCALER_OUT_DST_SEL_5250_FIMD(n)	(1 << (8 + 2 * (n)))
#define GSCALER_OUT_DST_SEL_5250_MIXER(n)	(2 << (8 + 2 * (n)))
#define GSCALER_OUT_DST_SEL_5250_MASK(n)	(3 << (8 + 2 * (n)))
#define GSCALER_OUT_DST_SEL_542x_FIMD(n)	(1 << (10 + 2 * (n)))
#define GSCALER_OUT_DST_SEL_542x_MIXER(n)	(2 << (10 + 2 * (n)))
#define GSCALER_OUT_DST_SEL_542x_MASK(n)	(3 << (10 + 2 * (n)))

#endif /* _EXYNOS_REGS_GSC_BLK_H_ */
