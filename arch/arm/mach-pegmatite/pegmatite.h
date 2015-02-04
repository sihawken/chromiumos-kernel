/*
 * Generic definitions for Marvell Armada_370_XP SoCs
 *
 * Copyright (C) 2012 Marvell
 *
 * Lior Amsalem <alior@marvell.com>
 * Gregory CLEMENT <gregory.clement@free-electrons.com>
 * Thomas Petazzoni <thomas.petazzoni@free-electrons.com>
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 */

#ifndef __MACH_PEGMATITE_H
#define __MACH_PEGMATITE_H

extern struct smp_operations pegmatite_smp_ops;

#define PEGMATITE_REGS_PHYS_BASE	0xd4030000
#define PEGMATITE_REGS_VIRT_BASE	IOMEM(0xfe030000)
#define PEGMATITE_REGS_SIZE		0x00001000

#define PEGMATITE_UPC_PHYS_BASE		0xF9800000
#define PEGMATITE_UPC_VIRT_BASE		IOMEM(PEGMATITE_UPC_PHYS_BASE)

#endif /* __MACH_PEGMATITE_H */
