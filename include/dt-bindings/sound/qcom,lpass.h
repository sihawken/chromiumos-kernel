/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2020, The Linux Foundation. All rights reserved.
 *
 * lpass.h -- DT bindings properties related to LPASS MI2S dai's
 */

#ifndef _DT_BINDINGS_LPASS_H
#define _DT_BINDINGS_LPASS_H

/* MI2S dai id */
#define MI2S_PRIMARY	0
#define MI2S_SECONDARY	1
#define MI2S_TERTIARY	2
#define MI2S_QUATERNARY	3

/* MI2S dai's data line mask */
#define SD0		1
#define SD1		2
#define SD2		3
#define SD3		4

/*MI2S dai' loopback mask */
#define DISABLE		0
#define ENABLE		1

/* MI2S dai's wssrc mask */
#define INTERNAL	0
#define EXTERNAL	1

#endif /* __DT_BINDINGS_LPASS_H__ */
