/* SPDX-License-Identifier: GPL-2.0 */
// Copyright (c) 2018, The Linux Foundation. All rights reserved

#ifndef __QCOM_ADSP_PIL_H__
#define __QCOM_ADSP_PIL_H__

#include <linux/platform_device.h>
#include "qcom_common.h"

struct qcom_adsp;

struct soc_ops {
	int (*bringup)(struct qcom_adsp *adsp);
	int (*bringdown)(struct qcom_adsp *adsp);
	int (*map_regs)(struct qcom_adsp *adsp, struct platform_device *pdev);
};

struct adsp_data {
	int crash_reason_smem;
	const char *firmware_name;
	int pas_id;
	bool has_aggre2_clk;
	bool is_apss_controlled;
	const char *ssr_name;
	const char *sysmon_name;
	int ssctl_id;
	struct soc_ops *ops;
};

struct qcom_adsp {
	struct device *dev;
	struct rproc *rproc;

	int wdog_irq;
	int fatal_irq;
	int ready_irq;
	int handover_irq;
	int stop_ack_irq;

	struct qcom_smem_state *state;
	unsigned int stop_bit;

	struct clk *xo;
	struct clk *aggre2_clk;

	struct regulator *cx_supply;
	struct regulator *px_supply;

	int pas_id;
	int crash_reason_smem;
	bool has_aggre2_clk;
	bool is_apss_controlled;

	struct completion start_done;
	struct completion stop_done;

	phys_addr_t mem_phys;
	phys_addr_t mem_reloc;
	void *mem_region;
	size_t mem_size;

	struct soc_ops *ops;
	void *priv_reg;

	struct qcom_rproc_glink glink_subdev;
	struct qcom_rproc_subdev smd_subdev;
	struct qcom_rproc_ssr ssr_subdev;
	struct qcom_sysmon *sysmon;
};

extern struct soc_ops sdm845_soc_ops;

static inline void update_bits(void *reg, u32 mask_val, u32 set_val, u32 shift)
{
	u32 reg_val = 0;

	reg_val = ((readl(reg)) & ~mask_val) | ((set_val << shift) & mask_val);
	writel(reg_val, reg);
}

static inline unsigned int read_bit(void *reg, u32 mask, int shift)
{
	return ((readl(reg) & mask) >> shift);
}

#endif
