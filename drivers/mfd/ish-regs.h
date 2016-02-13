/*
 * ISH registers definitions
 *
 * Copyright (c) 2012-2015, Intel Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 */

#ifndef _ISH_REGS_H_
#define _ISH_REGS_H_


/* IPC PCI Offsets and sizes */
/* ISH IPC Base Address */
#define IPC_REG_BASE						0x0000
/*Peripheral Interrupt Status Register */
#define IPC_REG_PISR				\
	(IPC_REG_BASE + 0x0C)

/*Peripheral Interrupt Mask Register */
#define IPC_REG_PIMR				\
	(IPC_REG_BASE + 0x08)

/* ISH Host Firmware status Register */
#define IPC_REG_ISH_HOST_FWSTS			\
	(IPC_REG_BASE + 0x34)

/* Host Communication Register */
#define IPC_REG_HOST_COMM			\
	(IPC_REG_BASE + 0x38)

/*Inbound doorbell register Host to ISH */
#define IPC_REG_HOST2ISH_DRBL			\
	(IPC_REG_BASE + 0x48)

/*Outbound doorbell register ISH to Host */
#define IPC_REG_ISH2HOST_DRBL			\
	(IPC_REG_BASE + 0x54)

/* ISH to HOST message registers */
#define IPC_REG_ISH2HOST_MSG			\
	(IPC_REG_BASE + 0x60)

/* HOST to ISH message registers */
#define IPC_REG_HOST2ISH_MSG			\
	(IPC_REG_BASE + 0xE0)

/* REMAP2 to enable DMA (D3 RCR) */
#define	IPC_REG_ISH_RMP2			\
	(IPC_REG_BASE + 0x368)

/* bit corresponds ISH2HOST interrupt in PISR and PIMR registers */
#define IPC_INT_ISH2HOST_BIT					(1<<0)

/* bit corresponds busy bit in doorbell registers */
#define IPC_DRBL_BUSY_OFFS					(31)
#define IPC_DRBL_BUSY_BIT			\
	(1<<IPC_DRBL_BUSY_OFFS)

/* bit corresponds host ready bit in Host Status Register (HOST_COMM) */
#define IPC_HOST_READY_OFFS					(7)
#define IPC_HOST_READY_BIT			\
	(1<<IPC_HOST_READY_OFFS)

#define IPC_PIMR_INT_EN_OFFS					(0)
#define IPC_PIMR_INT_EN_BIT			\
	(1<<IPC_PIMR_INT_EN_OFFS)

#define IPC_HOST2ISH_BUSYCLEAR_MASK_OFFS			(8)
#define IPC_HOST2ISH_BUSYCLEAR_MASK_BIT		\
	(1<<IPC_HOST2ISH_BUSYCLEAR_MASK_OFFS)

/* Value to enable DMA, per D3 RCR */
#define	IPC_RMP2_DMA_ENABLED					0x1
#define IPC_HEADER_LENGTH_MASK					(0x03FF)
#define IPC_HEADER_PROTOCOL_MASK				(0x0F)
#define IPC_HEADER_MNG_CMD_MASK					(0x0F)

#define IPC_HEADER_LENGTH_OFFSET				0
#define IPC_HEADER_PROTOCOL_OFFSET				10
#define IPC_HEADER_CMD_OFFSET					16

#define IPC_HEADER_GET_LENGTH(drbl_reg)		\
	(((drbl_reg) >> IPC_HEADER_LENGTH_OFFSET)&IPC_HEADER_LENGTH_MASK)

#define IPC_HEADER_GET_PROTOCOL(drbl_reg)	\
	(((drbl_reg) >> IPC_HEADER_PROTOCOL_OFFSET)&IPC_HEADER_PROTOCOL_MASK)

#define IPC_HEADER_GET_CMD(drbl_reg)	\
	(((drbl_reg) >> IPC_HEADER_CMD_OFFSET)&IPC_HEADER_MNG_CMD_MASK)

#define IPC_IS_BUSY(drbl_reg)			\
	(((drbl_reg)&IPC_DRBL_BUSY_BIT) == ((u32)IPC_DRBL_BUSY_BIT))

#define IPC_INT_FROM_ISH_TO_HOST(drbl_reg)	\
	(((drbl_reg)&IPC_INT_ISH2HOST_BIT) ==	\
	((u32)IPC_INT_ISH2HOST_BIT))


#define IPC_BUILD_MSG(cmd, length)				\
	(((1)<<IPC_DRBL_BUSY_OFFS)|				\
	((IPC_PROTOCOL_DUMMY)<<IPC_HEADER_PROTOCOL_OFFSET)|	\
	((cmd)<<IPC_HEADER_CMD_OFFSET)|((length)<<IPC_HEADER_LENGTH_OFFSET))


#define IPC_SET_HOST_READY(host_status)		\
	((host_status) |= (IPC_HOST_READY_BIT))

#define IPC_CLEAR_HOST_READY(host_status)	\
	((host_status) ^= (IPC_HOST_READY_BIT))

#define IPC_PROTOCOL_DUMMY					4

#endif /* _ISH_REGS_H_ */

