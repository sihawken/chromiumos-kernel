/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __EMI_MPU_H__
#define __EMI_MPU_H__

#include <linux/types.h>
#include <linux/irqreturn.h>

#define MTK_EMI_MAX_CMD_LEN		256

struct reg_info_t {
	unsigned int offset;
	unsigned int value;
	unsigned int leng;
};

typedef void (*emimpu_debug_dump)(void);

struct emimpu_dbg_cb {
	emimpu_debug_dump func;
	struct emimpu_dbg_cb *next_dbg_cb;
};

struct emi_mpu {
	unsigned int dump_cnt;

	struct reg_info_t *dump_reg;

	struct reg_info_t *clear_reg;

	unsigned int clear_reg_cnt;

	unsigned int emi_cen_cnt;
	void __iomem **emi_cen_base;
	void __iomem **emi_mpu_base;

	/* interrupt id */
	unsigned int irq;

	/* debugging log for EMI MPU violation */
	char *vio_msg;
	unsigned int in_msg_dump;

	/* hook functions in worker thread */
	struct emimpu_dbg_cb *dbg_cb_list;
};

extern struct emi_mpu *global_emi_mpu;

#endif /* __EMI_MPU_H__ */
