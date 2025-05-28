/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/irqreturn.h>

#define MTK_SMPU_MAX_CMD_LEN 256
#define MAX_GPU_VIO_LEN 256

#ifndef CHECK_BIT
#define CHECK_BIT(var, pos) ((var) & (1 << (pos)))
#endif

#define MTK_SMPU_CLEAR_KP 1
#define AXI_SET_NUM(num) (num / 3)

#define WRITE_SRINFO 0
#define READ_SRINFO 1
#define WRITE_AXI 2
#define READ_AXI 3
#define WRITE_AXI_MSB 4
#define READ_AXI_MSB 5

#define MTK_EMIMPU_READ 2
#define MTK_EMIMPU_CLEAR_MD 7
#define MTK_EMIMPU_CLEAR_KP 9
#define MTK_SMPU_KP_AID_REGF_OFFSET (16)
#define MTK_SMPU_KP_AID_MASK ((-1U) ^ ((1U << MTK_SMPU_KP_AID_REGF_OFFSET) - 1))
#define MTK_SMPU_KP_AID(smpu_kp_reg)                                           \
	((smpu_kp_reg & MTK_SMPU_KP_AID_MASK) >> MTK_SMPU_KP_AID_REGF_OFFSET)

enum vio_type {
	VIO_TYPE_NSMPU,
	VIO_TYPE_SSMPU,
	VIO_TYPE_NKP,
	VIO_TYPE_SKP,
};

struct smpu_reg_info_t {
	unsigned int offset;
	unsigned int value;
	unsigned int leng;
};

struct bypass_axi_info_t {
	unsigned int port;
	unsigned int axi_mask;
	unsigned int axi_value;
};

struct smpu_vio_dump_info_t {
	unsigned int vio_dump_idx;
	unsigned int vio_dump_pos;
};

typedef irqreturn_t (*smpu_isr_hook)(void *dev_id,
				     struct smpu_reg_info_t *dump, unsigned int leng);

typedef void (*smpu_isr_reg_hook)(void *dev_id);

typedef void (*smpu_isr_kp_clr_vio_hook)(unsigned int vio_type);

struct smpu_driver_reg_info_t {
	enum vio_type vio_type;
	const unsigned int *dump_reg;
	unsigned int dump_len;
	const unsigned int *clear_reg;
	const unsigned int *clear_value;
	const unsigned int *clear_leng;
	unsigned int clear_len;
	const unsigned int *mask_reg;
	const unsigned int *mask_value;
	const unsigned int *mask_leng;
	unsigned int mask_len;
	const unsigned int *vio_dump_idx;
	const unsigned int *vio_dump_pos;
	unsigned int vio_dump_len;
	const unsigned int *bypass_miu_reg;
	unsigned int bypass_miu_len;
	const unsigned int *bypass_axi_port;
	const unsigned int *bypass_axi_mask;
	const unsigned int *bypass_axi_value;
	unsigned int bypass_axi_len;
	smpu_isr_hook by_plat_isr_hook;
	smpu_isr_reg_hook by_plat_isr_reg_hook;
	smpu_isr_kp_clr_vio_hook by_plat_isr_kp_clr_vio_hook;
};

struct smpu {
	const char *name;
	enum vio_type vio_type;
	char *vio_msg;
	char *vio_msg_gpu;
	bool is_vio;
	bool is_bypass;
	bool is_prefetch;

	struct smpu_reg_info_t *dump_reg;
	struct smpu_reg_info_t *clear_reg;
	struct smpu_reg_info_t *mask_reg;

	struct smpu_vio_dump_info_t *vio_reg_info;

	unsigned int dump_cnt;
	unsigned int clear_cnt;
	unsigned int mask_cnt;
	unsigned int vio_dump_cnt;
	void __iomem **mpu_base;
	/* interrupt id */
	unsigned int irq;

	smpu_isr_hook by_plat_isr_hook;
	smpu_isr_reg_hook by_plat_isr_reg_hook;
	smpu_isr_kp_clr_vio_hook by_plat_isr_kp_clr_vio_hook;

	/* bypass list only for smpu node */
	unsigned int *bypass_miu_reg;
	unsigned int bypass_miu_reg_num;
	struct bypass_axi_info_t *bypass_axi;
	unsigned int *gpu_bypass_list;
	unsigned int bypass_axi_num;
};

