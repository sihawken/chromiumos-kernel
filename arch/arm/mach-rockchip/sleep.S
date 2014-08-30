/*
 * Copyright (c) 2014, Fuzhou Rockchip Electronics Co., Ltd
 * Author: Tony Xie <tony.xie@rock-chips.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 */

#include <linux/linkage.h>
#include <asm/assembler.h>
#include <asm/memory.h>
#include "pm.h"

.data
.align

ENTRY(rockchip_slp_cpu_resume)
9:	mov	r1, r1
	setmode	PSR_I_BIT | PSR_F_BIT | SVC_MODE, r1  @ set svc, irqs off
	mrc	p15, 0, r1, c0, c0, 5
	and	r1, r1, #0xf
	cmp	r1, #0
	beq	cpu0Run
cpu1loop:
	mov	r3, #50
	wfene
	b	cpu1loop
cpu0Run:
1:	mov	r1, r1
	/* get boot ram base */
	adr	r1, 9b
	/* resume data  offset, from ram base */
	ldr	r5, 8f
	/* resume data addr */
	add	r5, r5, r1

	ldr	r3 , [r5, #(RKPM_BOOTDATA_L2LTY_F*4)]
	cmp	r3, #1
	bne	arm_errata__818325
	ldr	r3 , [r5, #(RKPM_BOOTDATA_L2LTY*4)]
	mcr	p15, 1, r3, c9, c0, 2

arm_errata__818325:
	ldr	r3 , [r5, #(RKPM_BOOTDATA_ARM_ERRATA_818325_F*4)]
	cmp	r3, #1
	bne	sp_set
	ldr	r3 , [r5, #(RKPM_BOOTDATA_ARM_ERRATA_818325*4)]
	mcreq	p15, 0, r3, c15, c0, 1

sp_set:
	ldr	sp, [r5, #(RKPM_BOOTDATA_CPUSP*4)]
	/*get SLP_DDR_NEED_RES ,if it is 1 ,ddr need to reusme*/
	ldr	r3, [r5, #(RKPM_BOOTDATA_DDR_F*4)]
	cmp	r3, #1
	bne	res
	/* ddr resume code */
	ldr	r1, [r5, #(RKPM_BOOTDATA_DDRCODE*4)]
	/* ddr resume data */
	ldr	r0, [r5, #(RKPM_BOOTDATA_DDRDATA*4)]
	blx	r1
res:
	ldr	pc, [r5, #(RKPM_BOOTDATA_CPUCODE*4)]
8:	.long (RKPM_BOOT_CODE_OFFSET + RKPM_BOOT_CODE_SIZE)
ENDPROC(rockchip_slp_cpu_resume)
