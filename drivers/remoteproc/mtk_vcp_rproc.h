/* SPDX-License-Identifier: (GPL-2.0 OR MIT) */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */

#ifndef __MTK_VCP_RPROC_H__
#define __MTK_VCP_RPROC_H__

#include <linux/remoteproc/mtk_vcp_public.h>

/* vcp sleep cmd flag sync with VCP FW */
enum {
	SLP_WAKE_LOCK = 0,
	SLP_WAKE_UNLOCK,
	SLP_STATUS_DBG,
	SLP_SUSPEND,
	SLP_RESUME,
};

/**
 * struct slp_ctrl_data - sleep ctrl data sync with AP and VCP
 *
 * @feature: Feature id
 * @cmd: sleep cmd flag.
 */
struct slp_ctrl_data {
	u32 feature;
	u32 cmd;
};

/* vcp work struct definition */
struct vcp_work_struct {
	struct work_struct work;
	struct device *dev;
	u32 flags;
	u32 id;
};

/**
 * struct mtk_vcp_of_cluster - vcp cluster priv data.
 *
 * @sram_base: sram_base get from dtb
 * @cfg: cfg register get from dtb
 * @cfg_sec: cfg_sec register get from dtb
 * @cfg_core: cfg_core register get from dtb
 * @vcp_rdy: vlp vcp_rdy register get from dtb
 * @sram_size: total sram size get from dtb
 * @core_nums: total core numbers get from dtb
 * @twohart: core weo hart support flag
 * @msg_vcp_ready0: core0 ready ipi msg data
 * @msg_vcp_ready1: core1 ready ipi msg data
 * @slp_ipi_ack_data: sleep ipi msg data
 * @pwclkcnt: power and clock config count data
 * @is_suspending: suspend status flag
 * @share_mem_iova: shared memory iova base
 * @share_mem_iova: shared memory size
 * @vcp_ready_notify_wk: vcp_work_struct structure
 */
struct mtk_vcp_of_cluster {
	void __iomem *sram_base;
	void __iomem *cfg;
	void __iomem *cfg_sec;
	void __iomem *cfg_core;
	void __iomem *vcp_rdy;
	u32 sram_size;
	u32 core_nums;
	u32 twohart[VCP_CORE_TOTAL];
	u32 sram_offset[VCP_CORE_TOTAL];
	u32 msg_vcp_ready0;
	u32 msg_vcp_ready1;
	u32 slp_ipi_ack_data;
	int pwclkcnt;
	bool is_suspending;
	dma_addr_t share_mem_iova;
	size_t share_mem_size;
	struct workqueue_struct *vcp_workqueue;
	struct vcp_work_struct vcp_ready_notify_wk[VCP_CORE_TOTAL];
};

/**
 * struct mtk_vcp_platdata - vcp platform priv data.
 *
 * @auto_boot: rproc auto_boot flag
 * @sysfs_read_only: rproc sysfs_read_only flag
 * @rtos_static_iova: vcp dram binary static map iova
 * @mtk_mbox_table: mtk_mbox_table structure
 */
struct mtk_vcp_platdata {
	bool auto_boot;
	bool sysfs_read_only;
	dma_addr_t rtos_static_iova;
	struct mtk_mbox_table *ipc_data;
	struct mtk_vcp_ipi_ops *ipi_ops;
	char *fw_name;
};

/**
 * struct mtk_vcp_of_data - const vcp device data.
 *
 * @mtk_vcp_ops: mtk_vcp_ops structure
 * @mtk_vcp_platdata: mtk_vcp_platdata structure
 */
struct mtk_vcp_of_data {
	const struct mtk_vcp_ops ops;
	const struct mtk_vcp_platdata platdata;
};
#endif
