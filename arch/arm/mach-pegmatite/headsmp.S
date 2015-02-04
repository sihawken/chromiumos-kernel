 /*
 **************************************************************************************
 *
 * (c) Copyright 2015 Marvell International Ltd.
 *
 *               Marvell Confidential
 **************************************************************************************
 *
 * Marvell Commercial License Option
 *
 * If you received this File from Marvell as part of a proprietary software release,
 * the File is considered Marvell Proprietary and Confidential Information, and is
 * licensed to you under the terms of the applicable Commercial License.
 *
 **************************************************************************************
 *
 * Marvell GPL License Option
 *
 * If you received this File from Marvell as part of a Linux distribution, this File
 * is licensed to you in accordance with the terms and conditions of the General Public
 * License Version 2, June 1991 (the "GPL License").  You can redistribute it and/or
 * modify it under the terms of the GPL License; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE.  See the GPL License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this
 * program.  If not, see http://www.gnu.org/licenses/.
 *
 **************************************************************************************
 */

#include <linux/linkage.h>
#include <linux/init.h>

        .section ".text.head", "ax"

/*
 * pegmatite_smp_jump must ALWAYS be defined
 * immediately before pegmatite_secondary_startup.
 * Look at platsmp.c to see why
 */
ENTRY(pegmatite_smp_jump)
	ldr     r1, [pc, #0]
	blx     r1
ENDPROC(pegmatite_smp_jump)

ENTRY(pegmatite_secondary_startup)
	bl      v7_invalidate_l1
	mrrc	p15, 1, r0, r1, c15	@ Read CPUECTRL register
	orr	r0, r0, #(1<<6)         @ Turn on SMP (coherency)
	mcrr	p15, 1, r0, r1, c15	@ Write CPUECTRL register
	b       secondary_startup
ENDPROC(pegmatite_secondary_startup)
