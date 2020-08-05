/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef _MTK_MCUPM_H
#define _MTK_MCUPM_H

#include <linux/platform_device.h>
#include <linux/rpmsg/mtk_rpmsg.h>

struct mtk_mcupm;

/**
 * enum ipi_id - the id of inter-processor interrupt
 *
 * @MCUPM_IPI_PLATFORM:	 The interrupt from mcupm is to notfiy kernel
 *			 reveived request and reply ack.
 *			 For other IPI below, AP should send the request
 *			 to MCUPM to trigger the interrupt.
 * @MCUPM_IPI_MAX:	 The maximum IPI number
 */

enum mcupm_ipi_id {
	MCUPM_IPI_PLATFORM = 0,
	MCUPM_IPI_CPU_DVFS,
	MCUPM_IPI_FHCTL,
	MCUPM_IPI_MCDI,
	MCUPM_IPI_SUSPEND,
	MCUPM_IPI_IPIR_MET,
	MCUPM_IPI_IPIS_MET,
	MCUPM_IPI_EEMSN,
	MCUPM_IPI_NUM,
	MCUPM_IPI_INIT_SERVICE = 0xFF,
	MCUPM_IPI_MAX = 0x100,
};

#define MCUPM_MBOX_TOTAL 8
#define SMEM_SIZE_80B			0x00000014      //80 Bytes
#define PIN_S_SIZE			SMEM_SIZE_80B
#define PIN_R_SIZE			SMEM_SIZE_80B
#define MBOX_TABLE_SIZE			(PIN_S_SIZE + PIN_R_SIZE)

#define MBOX_SLOT_SIZE 4

/*
 * mbox return value definition
 */
enum MBOX_RETURN {
	MBOX_READ_SZ_ERR  = -6,
	MBOX_WRITE_SZ_ERR = -5,
	MBOX_PARA_ERR     = -4,
	MBOX_CONFIG_ERR   = -3,
	MBOX_IRQ_ERR      = -2,
	MBOX_PLT_ERR      = -1,
	MBOX_DONE         = 0,
	MBOX_PIN_BUSY     = 1,
};

/*
 * mbox record information
 *
 * write_count    :mbox write success count
 * busy_count     :mbox read success count
 * trig_irq_count :mbox trigger irq success count
 */
struct mtk_mbox_record {
	uint32_t write_count;
	uint32_t busy_count;
	uint32_t trig_irq_count;
};

/*
 * mbox information
 *
 * mbdev  :mbox device
 * irq_num:identity of mbox irq
 * id     :mbox id
 * slot   :how many slots that mbox used
 * opt    :option for tx mode, 0:mbox, 1:share memory 2:queue
 * enable :mbox status, 0:disable, 1: enable
 * is64d  :mbox is64d status, 0:32d, 1: 64d
 * base   :mbox base address
 * set_irq_reg  :mbox set irq register
 * clr_irq_reg  :mbox clear irq register
 * init_base_reg:mbox initialize register
 * mbox lock    :lock of mbox
 * record       :mbox record information
 */
struct mtk_mcupm_mbox_info {
	struct mtk_mcupm *mcupm;
	int irq_num;
	unsigned int id;
	unsigned int slot;
	unsigned int opt;
	bool enable;
	bool is64d;
	void __iomem *base;
	void __iomem *set_irq_reg;
	void __iomem *clr_irq_reg;
	void __iomem *init_base_reg;
	void __iomem *send_status_reg;
	void __iomem *recv_status_reg;
	spinlock_t mbox_lock;
	struct mtk_mbox_record record;
};

struct mcupm_ipi_desc {
	/* For protecting handler. */
	struct mutex lock;
	ipi_handler_t handler;
	void *priv;
};

struct mcupm_reserve_mblock {
	u32 num;
	u64 start_phys;
	u64 start_virt;
	u64 size;
};

#endif
