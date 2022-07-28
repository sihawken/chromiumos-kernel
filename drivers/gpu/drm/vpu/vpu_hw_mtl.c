// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#include "vpu_drv.h"
#include "vpu_fw.h"
#include "vpu_hw_mtl_reg.h"
#include "vpu_hw_reg_io.h"
#include "vpu_hw.h"
#include "vpu_ipc.h"
#include "vpu_mmu.h"
#include "vpu_pm.h"

#define TILE_FUSE_ENABLE_BOTH	     0x0
#define TILE_FUSE_ENABLE_LOWER	     0x1
#define TILE_FUSE_ENABLE_UPPER	     0x2

#define TILE_SKU_BOTH_MTL	     0x3630
#define TILE_SKU_LOWER_MTL	     0x3631
#define TILE_SKU_UPPER_MTL	     0x3632

/* Work point configuration values */
#define WP_CONFIG_1_TILE_5_3_RATIO   0x0101
#define WP_CONFIG_1_TILE_4_3_RATIO   0x0102
#define WP_CONFIG_2_TILE_5_3_RATIO   0x0201
#define WP_CONFIG_2_TILE_4_3_RATIO   0x0202
#define WP_CONFIG_0_TILE_PLL_OFF     0x0000

#define PLL_REF_CLK_FREQ	     (50 * 1000000)
#define PLL_SIMULATION_FREQ	     (10 * 1000000)
#define PLL_RATIO_TO_FREQ(x)	     ((x) * PLL_REF_CLK_FREQ)
#define PLL_DEFAULT_EPP_VALUE	     0x80

#define TIM_SAFE_ENABLE		     0xf1d0dead
#define TIM_WATCHDOG_RESET_VALUE     0xffffffff

#define TIMEOUT_US		     (150 * USEC_PER_MSEC)
#define PWR_ISLAND_STATUS_TIMEOUT_US (5 * USEC_PER_MSEC)
#define PLL_TIMEOUT_US		     (1500 * USEC_PER_MSEC)
#define IDLE_TIMEOUT_US		     (500 * USEC_PER_MSEC)

#define ICB_0_IRQ_MASK ((REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, HOST_IPC_FIFO_INT)) | \
			(REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, MMU_IRQ_0_INT)) | \
			(REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, MMU_IRQ_1_INT)) | \
			(REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, MMU_IRQ_2_INT)) | \
			(REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, NOC_FIREWALL_INT)) | \
			(REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, CPU_INT_REDIRECT_0_INT)) | \
			(REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, CPU_INT_REDIRECT_1_INT)))

#define ICB_1_IRQ_MASK ((REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_1, CPU_INT_REDIRECT_2_INT)) | \
			(REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_1, CPU_INT_REDIRECT_3_INT)) | \
			(REG_FLD(MTL_VPU_HOST_SS_ICB_STATUS_1, CPU_INT_REDIRECT_4_INT)))

#define ICB_0_1_IRQ_MASK ((((u64)ICB_1_IRQ_MASK) << 32) | ICB_0_IRQ_MASK)

#define BUTTRESS_IRQ_MASK ((REG_FLD(MTL_BUTTRESS_INTERRUPT_STAT, FREQ_CHANGE)) | \
			   (REG_FLD(MTL_BUTTRESS_INTERRUPT_STAT, ATS_ERR)) | \
			   (REG_FLD(MTL_BUTTRESS_INTERRUPT_STAT, UFI_ERR)))

#define ITF_FIREWALL_VIOLATION_MASK ((REG_FLD(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, CSS_ROM_CMX)) | \
				     (REG_FLD(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, CSS_DBG)) | \
				     (REG_FLD(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, CSS_CTRL)) | \
				     (REG_FLD(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, DEC400)) | \
				     (REG_FLD(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, MSS_NCE)) | \
				     (REG_FLD(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, MSS_MBI)) | \
				     (REG_FLD(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, MSS_MBI_CMX)))

static void vpu_hw_read_platform(struct vpu_device *vdev)
{
	u32 gen_ctrl = REGV_RD32(MTL_VPU_HOST_SS_GEN_CTRL);
	u32 platform = REG_GET_FLD(MTL_VPU_HOST_SS_GEN_CTRL, PS, gen_ctrl);

	if  (platform == VPU_PLATFORM_SIMICS || platform == VPU_PLATFORM_FPGA)
		vdev->platform = platform;
	else
		vdev->platform = VPU_PLATFORM_SILICON;

	vpu_dbg(MISC, "Platform type: %s (%d)\n",
		vpu_platform_to_str(vdev->platform), vdev->platform);
}

static void vpu_hw_wa_init(struct vpu_device *vdev)
{
	vdev->wa.punit_disabled = vpu_is_fpga(vdev);
	vdev->wa.clear_runtime_mem = true;
}

static void vpu_hw_timeouts_init(struct vpu_device *vdev)
{
	if (vpu_is_simics(vdev)) {
		vdev->timeout.boot = 100000;
		vdev->timeout.jsm = 50000;
		vdev->timeout.tdr = 2000000;
		vdev->timeout.reschedule_suspend = 1000;
	} else {
		vdev->timeout.boot = 1000;
		vdev->timeout.jsm = 500;
		vdev->timeout.tdr = 2000;
		vdev->timeout.reschedule_suspend = 10;
	}
}

static int vpu_pll_wait_for_cmd_send(struct vpu_device *vdev)
{
	return REGB_POLL_FLD(MTL_BUTTRESS_WP_REQ_CMD, SEND, 0, PLL_TIMEOUT_US);
}

/* Send KMD initiated workpoint change */
static int vpu_pll_cmd_send(struct vpu_device *vdev, u16 min_ratio, u16 max_ratio,
			    u16 target_ratio, u16 config)
{
	int ret;
	u32 val;

	ret = vpu_pll_wait_for_cmd_send(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to sync before WP request: %d\n", ret);
		return ret;
	}

	val = REGB_RD32(MTL_BUTTRESS_WP_REQ_PAYLOAD0);
	val = REG_SET_FLD_NUM(MTL_BUTTRESS_WP_REQ_PAYLOAD0, MIN_RATIO, min_ratio, val);
	val = REG_SET_FLD_NUM(MTL_BUTTRESS_WP_REQ_PAYLOAD0, MAX_RATIO, max_ratio, val);
	REGB_WR32(MTL_BUTTRESS_WP_REQ_PAYLOAD0, val);

	val = REGB_RD32(MTL_BUTTRESS_WP_REQ_PAYLOAD1);
	val = REG_SET_FLD_NUM(MTL_BUTTRESS_WP_REQ_PAYLOAD1, TARGET_RATIO, target_ratio, val);
	val = REG_SET_FLD_NUM(MTL_BUTTRESS_WP_REQ_PAYLOAD1, EPP, PLL_DEFAULT_EPP_VALUE, val);
	REGB_WR32(MTL_BUTTRESS_WP_REQ_PAYLOAD1, val);

	val = REGB_RD32(MTL_BUTTRESS_WP_REQ_PAYLOAD2);
	val = REG_SET_FLD_NUM(MTL_BUTTRESS_WP_REQ_PAYLOAD2, CONFIG, config, val);
	REGB_WR32(MTL_BUTTRESS_WP_REQ_PAYLOAD2, val);

	val = REGB_RD32(MTL_BUTTRESS_WP_REQ_CMD);
	val = REG_SET_FLD(MTL_BUTTRESS_WP_REQ_CMD, SEND, val);
	REGB_WR32(MTL_BUTTRESS_WP_REQ_CMD, val);

	ret = vpu_pll_wait_for_cmd_send(vdev);
	if (ret)
		vpu_err(vdev, "Failed to sync after WP request: %d\n", ret);

	return ret;
}

static int vpu_pll_wait_for_lock(struct vpu_device *vdev, bool enable)
{
	u32 exp_val = enable ? 0x1 : 0x0;

	if (VPU_WA(punit_disabled))
		return 0;

	return REGB_POLL_FLD(MTL_BUTTRESS_PLL_STATUS, LOCK, exp_val, PLL_TIMEOUT_US);
}

static int vpu_pll_wait_for_status_ready(struct vpu_device *vdev)
{
	if (VPU_WA(punit_disabled))
		return 0;

	return REGB_POLL_FLD(MTL_BUTTRESS_VPU_STATUS, READY, 1, PLL_TIMEOUT_US);
}

static u16 vpu_hw_mtl_reg_pll_min_ratio_get(struct vpu_device *vdev)
{
	if (VPU_WA(punit_disabled))
		return 0;

	return REGB_RD32(MTL_BUTTRESS_FMIN_FUSE) & MTL_BUTTRESS_FMIN_FUSE_RATIO_MASK;
}

static u16 vpu_hw_mtl_reg_pll_max_ratio_get(struct vpu_device *vdev)
{
	if (VPU_WA(punit_disabled))
		return 0;

	return REGB_RD32(MTL_BUTTRESS_FMAX_FUSE) & MTL_BUTTRESS_FMAX_FUSE_RATIO_MASK;
}

static int vpu_pll_drive(struct vpu_device *vdev, bool enable)
{
	int ret;
	struct vpu_hw_info *hw = vdev->hw;
	u16 target_ratio;
	u16 config;

	if (VPU_WA(punit_disabled)) {
		vpu_dbg(PM, "Skipping PLL request on %s\n", vpu_platform_to_str(vdev->platform));
		return 0;
	}

	if (enable) {
		u8 pll_hw_min_ratio = vpu_hw_mtl_reg_pll_min_ratio_get(vdev);
		u8 pll_hw_max_ratio = vpu_hw_mtl_reg_pll_max_ratio_get(vdev);

		hw->pll.max_ratio = vpu_hw_get_pll_ratio_in_range(vpu_pll_max_ratio,
								  pll_hw_min_ratio,
								  pll_hw_max_ratio);
		hw->pll.min_ratio = vpu_hw_get_pll_ratio_in_range(vpu_pll_min_ratio,
								  pll_hw_min_ratio,
								  pll_hw_max_ratio);
		if (hw->pll.max_ratio < hw->pll.min_ratio) {
			vpu_err(vdev, "Invalid pll ratio values, min 0x%x max 0x%x\n",
				hw->pll.min_ratio, hw->pll.max_ratio);
			return -EINVAL;
		}

		target_ratio = hw->pll.min_ratio;
		config = hw->config;
	} else {
		target_ratio = 0;
		config = 0;
	}

	vpu_dbg(PM, "PLL workpoint request: %d Hz\n", PLL_RATIO_TO_FREQ(target_ratio));

	ret = vpu_pll_cmd_send(vdev, hw->pll.min_ratio, hw->pll.max_ratio, target_ratio, config);
	if (ret) {
		vpu_err(vdev, "Failed to send PLL workpoint request: %d\n", ret);
		return ret;
	}

	ret = vpu_pll_wait_for_lock(vdev, enable);
	if (ret) {
		vpu_err(vdev, "Timed out waiting for PLL lock\n");
		return ret;
	}

	if (enable) {
		ret = vpu_pll_wait_for_status_ready(vdev);
		if (ret) {
			vpu_err(vdev, "Timed out waiting for PLL ready status\n");
			return ret;
		}
	}

	return 0;
}

static int vpu_pll_enable(struct vpu_device *vdev)
{
	return vpu_pll_drive(vdev, true);
}

static int vpu_pll_disable(struct vpu_device *vdev)
{
	return vpu_pll_drive(vdev, false);
}

static void vpu_boot_host_ss_rst_clr_assert(struct vpu_device *vdev)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_CPR_RST_CLR);

	val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_RST_CLR, TOP_NOC, val);
	val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_RST_CLR, DSS_MAS, val);
	val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_RST_CLR, MSS_MAS, val);

	REGV_WR32(MTL_VPU_HOST_SS_CPR_RST_CLR, val);
}

static void vpu_boot_host_ss_rst_drive(struct vpu_device *vdev, bool enable)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_CPR_RST_SET);

	if (enable) {
		val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_RST_SET, TOP_NOC, val);
		val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_RST_SET, DSS_MAS, val);
		val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_RST_SET, MSS_MAS, val);
	} else {
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_CPR_RST_SET, TOP_NOC, val);
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_CPR_RST_SET, DSS_MAS, val);
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_CPR_RST_SET, MSS_MAS, val);
	}

	REGV_WR32(MTL_VPU_HOST_SS_CPR_RST_SET, val);
}

static void vpu_boot_host_ss_clk_drive(struct vpu_device *vdev, bool enable)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_CPR_CLK_SET);

	if (enable) {
		val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_CLK_SET, TOP_NOC, val);
		val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_CLK_SET, DSS_MAS, val);
		val = REG_SET_FLD(MTL_VPU_HOST_SS_CPR_CLK_SET, MSS_MAS, val);
	} else {
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_CPR_CLK_SET, TOP_NOC, val);
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_CPR_CLK_SET, DSS_MAS, val);
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_CPR_CLK_SET, MSS_MAS, val);
	}

	REGV_WR32(MTL_VPU_HOST_SS_CPR_CLK_SET, val);
}

static int vpu_boot_noc_qreqn_check(struct vpu_device *vdev, u32 exp_val)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_NOC_QREQN);

	if (!REG_TEST_FLD_NUM(MTL_VPU_HOST_SS_NOC_QREQN, TOP_SOCMMIO, exp_val, val))
		return -EIO;

	return 0;
}

static int vpu_boot_noc_qacceptn_check(struct vpu_device *vdev, u32 exp_val)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_NOC_QACCEPTN);

	if (!REG_TEST_FLD_NUM(MTL_VPU_HOST_SS_NOC_QACCEPTN, TOP_SOCMMIO, exp_val, val))
		return -EIO;

	return 0;
}

static int vpu_boot_noc_qdeny_check(struct vpu_device *vdev, u32 exp_val)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_NOC_QDENY);

	if (!REG_TEST_FLD_NUM(MTL_VPU_HOST_SS_NOC_QDENY, TOP_SOCMMIO, exp_val, val))
		return -EIO;

	return 0;
}

static int vpu_boot_top_noc_qrenqn_check(struct vpu_device *vdev, u32 exp_val)
{
	u32 val = REGV_RD32(MTL_VPU_TOP_NOC_QREQN);

	if (!REG_TEST_FLD_NUM(MTL_VPU_TOP_NOC_QREQN, CPU_CTRL, exp_val, val) ||
	    !REG_TEST_FLD_NUM(MTL_VPU_TOP_NOC_QREQN, HOSTIF_L2CACHE, exp_val, val))
		return -EIO;

	return 0;
}

static int vpu_boot_top_noc_qacceptn_check(struct vpu_device *vdev, u32 exp_val)
{
	u32 val = REGV_RD32(MTL_VPU_TOP_NOC_QACCEPTN);

	if (!REG_TEST_FLD_NUM(MTL_VPU_TOP_NOC_QACCEPTN, CPU_CTRL, exp_val, val) ||
	    !REG_TEST_FLD_NUM(MTL_VPU_TOP_NOC_QACCEPTN, HOSTIF_L2CACHE, exp_val, val))
		return -EIO;

	return 0;
}

static int vpu_boot_top_noc_qdeny_check(struct vpu_device *vdev, u32 exp_val)
{
	u32 val = REGV_RD32(MTL_VPU_TOP_NOC_QDENY);

	if (!REG_TEST_FLD_NUM(MTL_VPU_TOP_NOC_QDENY, CPU_CTRL, exp_val, val) ||
	    !REG_TEST_FLD_NUM(MTL_VPU_TOP_NOC_QDENY, HOSTIF_L2CACHE, exp_val, val))
		return -EIO;

	return 0;
}

static int vpu_boot_host_ss_configure(struct vpu_device *vdev)
{
	vpu_boot_host_ss_rst_clr_assert(vdev);

	return vpu_boot_noc_qreqn_check(vdev, 0x0);
}

static void vpu_boot_vpu_idle_gen_disable(struct vpu_device *vdev)
{
	REGV_WR32(MTL_VPU_HOST_SS_AON_VPU_IDLE_GEN, 0x0);
}

static int vpu_boot_host_ss_axi_drive(struct vpu_device *vdev, bool enable)
{
	int ret;
	u32 val;

	val = REGV_RD32(MTL_VPU_HOST_SS_NOC_QREQN);
	if (enable)
		val = REG_SET_FLD(MTL_VPU_HOST_SS_NOC_QREQN, TOP_SOCMMIO, val);
	else
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_NOC_QREQN, TOP_SOCMMIO, val);
	REGV_WR32(MTL_VPU_HOST_SS_NOC_QREQN, val);

	ret = vpu_boot_noc_qacceptn_check(vdev, enable ? 0x1 : 0x0);
	if (ret) {
		vpu_err(vdev, "Failed qacceptn check: %d\n", ret);
		return ret;
	}

	ret = vpu_boot_noc_qdeny_check(vdev, 0x0);
	if (ret)
		vpu_err(vdev, "Failed qdeny check: %d\n", ret);

	return ret;
}

static int vpu_boot_host_ss_axi_enable(struct vpu_device *vdev)
{
	return vpu_boot_host_ss_axi_drive(vdev, true);
}

static int vpu_boot_host_ss_axi_disable(struct vpu_device *vdev)
{
	return vpu_boot_host_ss_axi_drive(vdev, false);
}

static int vpu_boot_host_ss_top_noc_drive(struct vpu_device *vdev, bool enable)
{
	int ret;
	u32 val;

	val = REGV_RD32(MTL_VPU_TOP_NOC_QREQN);
	if (enable) {
		val = REG_SET_FLD(MTL_VPU_TOP_NOC_QREQN, CPU_CTRL, val);
		val = REG_SET_FLD(MTL_VPU_TOP_NOC_QREQN, HOSTIF_L2CACHE, val);
	} else {
		val = REG_CLR_FLD(MTL_VPU_TOP_NOC_QREQN, CPU_CTRL, val);
		val = REG_CLR_FLD(MTL_VPU_TOP_NOC_QREQN, HOSTIF_L2CACHE, val);
	}
	REGV_WR32(MTL_VPU_TOP_NOC_QREQN, val);

	ret = vpu_boot_top_noc_qacceptn_check(vdev, enable ? 0x1 : 0x0);
	if (ret) {
		vpu_err(vdev, "Failed qacceptn check: %d\n", ret);
		return ret;
	}

	ret = vpu_boot_top_noc_qdeny_check(vdev, 0x0);
	if (ret)
		vpu_err(vdev, "Failed qdeny check: %d\n", ret);

	return ret;
}

static int vpu_boot_host_ss_top_noc_enable(struct vpu_device *vdev)
{
	return vpu_boot_host_ss_top_noc_drive(vdev, true);
}

static int vpu_boot_host_ss_top_noc_disable(struct vpu_device *vdev)
{
	return vpu_boot_host_ss_top_noc_drive(vdev, false);
}

static void vpu_boot_pwr_island_trickle_drive(struct vpu_device *vdev, bool enable)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_AON_PWR_ISLAND_TRICKLE_EN0);

	if (enable)
		val = REG_SET_FLD(MTL_VPU_HOST_SS_AON_PWR_ISLAND_TRICKLE_EN0, MSS_CPU, val);
	else
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_AON_PWR_ISLAND_TRICKLE_EN0, MSS_CPU, val);

	REGV_WR32(MTL_VPU_HOST_SS_AON_PWR_ISLAND_TRICKLE_EN0, val);
}

static void vpu_boot_pwr_island_drive(struct vpu_device *vdev, bool enable)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_AON_PWR_ISLAND_EN0);

	if (enable)
		val = REG_SET_FLD(MTL_VPU_HOST_SS_AON_PWR_ISLAND_EN0, MSS_CPU, val);
	else
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_AON_PWR_ISLAND_EN0, MSS_CPU, val);

	REGV_WR32(MTL_VPU_HOST_SS_AON_PWR_ISLAND_EN0, val);
}

static int vpu_boot_wait_for_pwr_island_status(struct vpu_device *vdev, u32 exp_val)
{
	/* FPGA model (UPF) is not power aware, skipped Power Island polling */
	if (vpu_is_fpga(vdev))
		return 0;

	return REGV_POLL_FLD(MTL_VPU_HOST_SS_AON_PWR_ISLAND_STATUS0, MSS_CPU,
			     exp_val, PWR_ISLAND_STATUS_TIMEOUT_US);
}

static void vpu_boot_pwr_island_isolation_drive(struct vpu_device *vdev, bool enable)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_AON_PWR_ISO_EN0);

	if (enable)
		val = REG_SET_FLD(MTL_VPU_HOST_SS_AON_PWR_ISO_EN0, MSS_CPU, val);
	else
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_AON_PWR_ISO_EN0, MSS_CPU, val);

	REGV_WR32(MTL_VPU_HOST_SS_AON_PWR_ISO_EN0, val);
}

static void vpu_boot_dpu_active_drive(struct vpu_device *vdev, bool enable)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_SS_AON_DPU_ACTIVE);

	if (enable)
		val = REG_SET_FLD(MTL_VPU_HOST_SS_AON_DPU_ACTIVE, DPU_ACTIVE, val);
	else
		val = REG_CLR_FLD(MTL_VPU_HOST_SS_AON_DPU_ACTIVE, DPU_ACTIVE, val);

	REGV_WR32(MTL_VPU_HOST_SS_AON_DPU_ACTIVE, val);
}

static int vpu_boot_pwr_domain_disable(struct vpu_device *vdev)
{
	vpu_boot_dpu_active_drive(vdev, false);
	vpu_boot_pwr_island_isolation_drive(vdev, true);
	vpu_boot_pwr_island_trickle_drive(vdev, false);
	vpu_boot_pwr_island_drive(vdev, false);

	return vpu_boot_wait_for_pwr_island_status(vdev, 0x0);
}

static int vpu_boot_pwr_domain_enable(struct vpu_device *vdev)
{
	int ret;

	vpu_boot_pwr_island_trickle_drive(vdev, true);
	vpu_boot_pwr_island_drive(vdev, true);

	ret = vpu_boot_wait_for_pwr_island_status(vdev, 0x1);
	if (ret) {
		vpu_err(vdev, "Timed out waiting for power island status\n");
		return ret;
	}

	ret = vpu_boot_top_noc_qrenqn_check(vdev, 0x0);
	if (ret) {
		vpu_err(vdev, "Failed qrenqn check %d\n", ret);
		return ret;
	}

	vpu_boot_host_ss_clk_drive(vdev, true);
	vpu_boot_pwr_island_isolation_drive(vdev, false);
	vpu_boot_host_ss_rst_drive(vdev, true);
	vpu_boot_dpu_active_drive(vdev, true);

	return ret;
}

static void vpu_boot_no_snoop_enable(struct vpu_device *vdev)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_IF_TCU_PTW_OVERRIDES);

	val = REG_SET_FLD(MTL_VPU_HOST_IF_TCU_PTW_OVERRIDES, NOSNOOP_OVERRIDE_EN, val);
	val = REG_SET_FLD(MTL_VPU_HOST_IF_TCU_PTW_OVERRIDES, AW_NOSNOOP_OVERRIDE, val);
	val = REG_SET_FLD(MTL_VPU_HOST_IF_TCU_PTW_OVERRIDES, AR_NOSNOOP_OVERRIDE, val);

	REGV_WR32(MTL_VPU_HOST_IF_TCU_PTW_OVERRIDES, val);
}

static void vpu_boot_tbu_mmu_enable(struct vpu_device *vdev)
{
	u32 val = REGV_RD32(MTL_VPU_HOST_IF_TBU_MMUSSIDV);

	if (vpu_is_fpga(vdev)) {
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU0_AWMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU0_ARMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU2_AWMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU2_ARMMUSSIDV, val);
	} else {
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU0_AWMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU0_ARMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU1_AWMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU1_ARMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU2_AWMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU2_ARMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU3_AWMMUSSIDV, val);
		val = REG_SET_FLD(MTL_VPU_HOST_IF_TBU_MMUSSIDV, TBU3_ARMMUSSIDV, val);
	}

	REGV_WR32(MTL_VPU_HOST_IF_TBU_MMUSSIDV, val);
}

static void vpu_boot_soc_cpu_boot(struct vpu_device *vdev)
{
	u32 val;

	val = REGV_RD32(MTL_VPU_CPU_SS_MSSCPU_CPR_LEON_RT_VEC);
	val = REG_SET_FLD(MTL_VPU_CPU_SS_MSSCPU_CPR_LEON_RT_VEC, IRQI_RSTRUN0, val);

	val = REG_CLR_FLD(MTL_VPU_CPU_SS_MSSCPU_CPR_LEON_RT_VEC, IRQI_RSTVEC, val);
	REGV_WR32(MTL_VPU_CPU_SS_MSSCPU_CPR_LEON_RT_VEC, val);

	val = REG_SET_FLD(MTL_VPU_CPU_SS_MSSCPU_CPR_LEON_RT_VEC, IRQI_RESUME0, val);
	REGV_WR32(MTL_VPU_CPU_SS_MSSCPU_CPR_LEON_RT_VEC, val);

	val = REG_CLR_FLD(MTL_VPU_CPU_SS_MSSCPU_CPR_LEON_RT_VEC, IRQI_RESUME0, val);
	REGV_WR32(MTL_VPU_CPU_SS_MSSCPU_CPR_LEON_RT_VEC, val);

	val = vdev->fw->entry_point >> 9;
	REGV_WR32(MTL_VPU_HOST_SS_LOADING_ADDRESS_LO, val);

	val = REG_SET_FLD(MTL_VPU_HOST_SS_LOADING_ADDRESS_LO, DONE, val);
	REGV_WR32(MTL_VPU_HOST_SS_LOADING_ADDRESS_LO, val);

	vpu_dbg(PM, "Booting firmware, mode: %s\n",
		vdev->fw->entry_point == vdev->fw->cold_boot_entry_point ?
		"cold boot" : "resume");
}

static int vpu_boot_d0i3_drive(struct vpu_device *vdev, bool enable)
{
	int ret;
	u32 val;

	ret = REGB_POLL_FLD(MTL_BUTTRESS_VPU_D0I3_CONTROL, INPROGRESS, 0, TIMEOUT_US);
	if (ret) {
		vpu_err(vdev, "Failed to sync before D0i3 tansition: %d\n", ret);
		return ret;
	}

	val = REGB_RD32(MTL_BUTTRESS_VPU_D0I3_CONTROL);
	if (enable)
		val = REG_SET_FLD(MTL_BUTTRESS_VPU_D0I3_CONTROL, I3, val);
	else
		val = REG_CLR_FLD(MTL_BUTTRESS_VPU_D0I3_CONTROL, I3, val);
	REGB_WR32(MTL_BUTTRESS_VPU_D0I3_CONTROL, val);

	ret = REGB_POLL_FLD(MTL_BUTTRESS_VPU_D0I3_CONTROL, INPROGRESS, 0, TIMEOUT_US);
	if (ret)
		vpu_err(vdev, "Failed to sync after D0i3 tansition: %d\n", ret);

	return ret;
}

static int vpu_hw_mtl_info_init(struct vpu_device *vdev)
{
	struct vpu_hw_info *hw = vdev->hw;
	u32 tile_fuse;

	tile_fuse = REGB_RD32(MTL_BUTTRESS_TILE_FUSE);
	if (!REG_TEST_FLD(MTL_BUTTRESS_TILE_FUSE, VALID, tile_fuse))
		vpu_warn(vdev, "Tile Fuse: Invalid (0x%x)\n", tile_fuse);

	hw->tile_fuse = REG_GET_FLD(MTL_BUTTRESS_TILE_FUSE, SKU, tile_fuse);
	switch (hw->tile_fuse) {
	case TILE_FUSE_ENABLE_LOWER:
		hw->sku = TILE_SKU_LOWER_MTL;
		hw->config = WP_CONFIG_1_TILE_5_3_RATIO;
		vpu_dbg(MISC, "Tile Fuse: Enable Lower\n");
		break;
	case TILE_FUSE_ENABLE_UPPER:
		hw->sku = TILE_SKU_UPPER_MTL;
		hw->config = WP_CONFIG_1_TILE_4_3_RATIO;
		vpu_dbg(MISC, "Tile Fuse: Enable Upper\n");
		break;
	case TILE_FUSE_ENABLE_BOTH:
		hw->sku = TILE_SKU_BOTH_MTL;
		hw->config = WP_CONFIG_2_TILE_5_3_RATIO;
		vpu_dbg(MISC, "Tile Fuse: Enable Both\n");
		break;
	default:
		hw->config = WP_CONFIG_0_TILE_PLL_OFF;
		vpu_dbg(MISC, "Tile Fuse: Disable\n");
		break;
	}

	vpu_hw_init_range(&hw->ranges.global_low, 0x80000000, SZ_512M);
	vpu_hw_init_range(&hw->ranges.global_high, 0x180000000, SZ_2M);
	vpu_hw_init_range(&hw->ranges.user_low, 0xc0000000, 127 * SZ_1M);
	vpu_hw_init_range(&hw->ranges.user_high, 0x180000000, SZ_2G);
	hw->ranges.global_aliased_pio = hw->ranges.user_low;

	return 0;
}

static int vpu_hw_mtl_reset(struct vpu_device *vdev)
{
	int ret;
	u32 val;

	if (VPU_WA(punit_disabled))
		return 0;

	ret = REGB_POLL_FLD(MTL_BUTTRESS_VPU_IP_RESET, TRIGGER, 0, TIMEOUT_US);
	if (ret) {
		vpu_err(vdev, "Timed out waiting for TRIGGER bit\n");
		return ret;
	}

	val = REGB_RD32(MTL_BUTTRESS_VPU_IP_RESET);
	val = REG_SET_FLD(MTL_BUTTRESS_VPU_IP_RESET, TRIGGER, val);
	REGB_WR32(MTL_BUTTRESS_VPU_IP_RESET, val);

	ret = REGB_POLL_FLD(MTL_BUTTRESS_VPU_IP_RESET, TRIGGER, 0, TIMEOUT_US);
	if (ret)
		vpu_err(vdev, "Timed out waiting for RESET completion\n");

	return ret;
}

static int vpu_hw_mtl_d0i3_enable(struct vpu_device *vdev)
{
	int ret;

	ret = vpu_boot_d0i3_drive(vdev, true);
	if (ret)
		vpu_err(vdev, "Failed to enable D0i3: %d\n", ret);

	udelay(5); /* VPU requires 5 us to complete the transition */

	return ret;
}

static int vpu_hw_mtl_d0i3_disable(struct vpu_device *vdev)
{
	int ret;

	ret = vpu_boot_d0i3_drive(vdev, false);
	if (ret)
		vpu_err(vdev, "Failed to disable D0i3: %d\n", ret);

	return ret;
}

static int vpu_hw_mtl_power_up(struct vpu_device *vdev)
{
	int ret;

	vpu_hw_read_platform(vdev);
	vpu_hw_wa_init(vdev);
	vpu_hw_timeouts_init(vdev);

	ret = vpu_hw_mtl_reset(vdev);
	if (ret)
		vpu_warn(vdev, "Failed to reset HW: %d\n", ret);

	ret = vpu_hw_mtl_d0i3_disable(vdev);
	if (ret)
		vpu_warn(vdev, "Failed to disable D0I3: %d\n", ret);

	ret = vpu_pll_enable(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to enable PLL: %d\n", ret);
		return ret;
	}

	ret = vpu_boot_host_ss_configure(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to configure host SS: %d\n", ret);
		return ret;
	}

	/*
	 * The control circuitry for vpu_idle indication logic powers up active.
	 * To ensure unnecessary low power mode signal from LRT during bring up,
	 * KMD disables the circuitry prior to bringing up the Main Power island.
	 */
	vpu_boot_vpu_idle_gen_disable(vdev);

	ret = vpu_boot_pwr_domain_enable(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to enable power domain: %d\n", ret);
		return ret;
	}

	ret = vpu_boot_host_ss_axi_enable(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to enable AXI: %d\n", ret);
		return ret;
	}

	ret = vpu_boot_host_ss_top_noc_enable(vdev);
	if (ret)
		vpu_err(vdev, "Failed to enable TOP NOC: %d\n", ret);

	return ret;
}

static int vpu_hw_mtl_boot_fw(struct vpu_device *vdev)
{
	vpu_boot_no_snoop_enable(vdev);
	vpu_boot_tbu_mmu_enable(vdev);
	vpu_boot_soc_cpu_boot(vdev);

	return 0;
}

static bool vpu_hw_mtl_is_idle(struct vpu_device *vdev)
{
	u32 val;

	if (VPU_WA(punit_disabled))
		return true;

	val = REGB_RD32(MTL_BUTTRESS_VPU_STATUS);
	return REG_TEST_FLD(MTL_BUTTRESS_VPU_STATUS, READY, val) &&
	       REG_TEST_FLD(MTL_BUTTRESS_VPU_STATUS, IDLE, val);
}

static int vpu_hw_mtl_power_down(struct vpu_device *vdev)
{
	int ret = 0;

	/* FPGA requires manual clearing of IP_Reset bit by enabling quiescent state */
	if (vpu_is_fpga(vdev)) {
		if (vpu_boot_host_ss_top_noc_disable(vdev)) {
			vpu_err(vdev, "Failed to disable TOP NOC\n");
			ret = -EIO;
		}

		if (vpu_boot_host_ss_axi_disable(vdev)) {
			vpu_err(vdev, "Failed to disable AXI\n");
			ret = -EIO;
		}
	}

	if (vpu_boot_pwr_domain_disable(vdev)) {
		vpu_err(vdev, "Failed to disable power domain\n");
		ret = -EIO;
	}

	if (vpu_pll_disable(vdev)) {
		vpu_err(vdev, "Failed to disable PLL\n");
		ret = -EIO;
	}

	if (vpu_hw_mtl_d0i3_enable(vdev))
		vpu_warn(vdev, "Failed to enable D0I3\n");

	return ret;
}

static void vpu_hw_mtl_wdt_disable(struct vpu_device *vdev)
{
	u32 val;

	/* Enable writing and set non-zero WDT value */
	REGV_WR32(MTL_VPU_CPU_SS_TIM_SAFE, TIM_SAFE_ENABLE);
	REGV_WR32(MTL_VPU_CPU_SS_TIM_WATCHDOG, TIM_WATCHDOG_RESET_VALUE);

	/* Enable writing and disable watchdog timer */
	REGV_WR32(MTL_VPU_CPU_SS_TIM_SAFE, TIM_SAFE_ENABLE);
	REGV_WR32(MTL_VPU_CPU_SS_TIM_WDOG_EN, 0);

	/* Now clear the timeout interrupt */
	val = REGV_RD32(MTL_VPU_CPU_SS_TIM_GEN_CONFIG);
	val = REG_CLR_FLD(MTL_VPU_CPU_SS_TIM_GEN_CONFIG, WDOG_TO_INT_CLR, val);
	REGV_WR32(MTL_VPU_CPU_SS_TIM_GEN_CONFIG, val);
}

/* Register indirect accesses */
static u32 vpu_hw_mtl_reg_pll_freq_get(struct vpu_device *vdev)
{
	u32 pll_curr_ratio;

	pll_curr_ratio = REGB_RD32(MTL_BUTTRESS_CURRENT_PLL);
	pll_curr_ratio &= MTL_BUTTRESS_CURRENT_PLL_RATIO_MASK;

	if (!vpu_is_silicon(vdev))
		return PLL_SIMULATION_FREQ;

	return PLL_RATIO_TO_FREQ(pll_curr_ratio);
}

static u32 vpu_hw_mtl_reg_telemetry_offset_get(struct vpu_device *vdev)
{
	return REGB_RD32(MTL_BUTTRESS_VPU_TELEMETRY_OFFSET);
}

static u32 vpu_hw_mtl_reg_telemetry_size_get(struct vpu_device *vdev)
{
	return REGB_RD32(MTL_BUTTRESS_VPU_TELEMETRY_SIZE);
}

static u32 vpu_hw_mtl_reg_telemetry_enable_get(struct vpu_device *vdev)
{
	return REGB_RD32(MTL_BUTTRESS_VPU_TELEMETRY_ENABLE);
}

static void vpu_hw_mtl_reg_db_set(struct vpu_device *vdev, u32 db_id)
{
	u32 reg_stride = MTL_VPU_CPU_SS_DOORBELL_1 - MTL_VPU_CPU_SS_DOORBELL_0;
	u32 val = BIT(MTL_VPU_CPU_SS_DOORBELL_0_SET_OFFSET);

	REGV_WR32I(MTL_VPU_CPU_SS_DOORBELL_0, reg_stride, db_id, val);
}

static u32 vpu_hw_mtl_reg_ipc_rx_addr_get(struct vpu_device *vdev)
{
	return REGV_RD32(MTL_VPU_HOST_SS_TIM_IPC_FIFO_ATM);
}

static u32 vpu_hw_mtl_reg_ipc_rx_count_get(struct vpu_device *vdev)
{
	u32 count = REGV_RD32_SILENT(MTL_VPU_HOST_SS_TIM_IPC_FIFO_STAT);

	return REG_GET_FLD(MTL_VPU_HOST_SS_TIM_IPC_FIFO_STAT, FILL_LEVEL, count);
}

static void vpu_hw_mtl_reg_ipc_tx_set(struct vpu_device *vdev, u32 vpu_addr)
{
	REGV_WR32(MTL_VPU_CPU_SS_TIM_IPC_FIFO, vpu_addr);
}

static void vpu_hw_mtl_irq_clear(struct vpu_device *vdev)
{
	REGV_WR64(MTL_VPU_HOST_SS_ICB_CLEAR_0, ICB_0_1_IRQ_MASK);
}

static void vpu_hw_mtl_irq_enable(struct vpu_device *vdev)
{
	REGV_WR32(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, ITF_FIREWALL_VIOLATION_MASK);
	REGV_WR64(MTL_VPU_HOST_SS_ICB_ENABLE_0, ICB_0_1_IRQ_MASK);
	REGB_WR32(MTL_BUTTRESS_LOCAL_INT_MASK, (u32)~(BIT(1) | BIT(2)));
	REGB_WR32(MTL_BUTTRESS_GLOBAL_INT_MASK, 0x0);
}

static void vpu_hw_mtl_irq_disable(struct vpu_device *vdev)
{
	REGB_WR32(MTL_BUTTRESS_GLOBAL_INT_MASK, 0x1);
	REGB_WR32(MTL_BUTTRESS_LOCAL_INT_MASK, BUTTRESS_IRQ_MASK);
	REGV_WR64(MTL_VPU_HOST_SS_ICB_ENABLE_0, 0x0ull);
	REGB_WR32(MTL_VPU_HOST_SS_FW_SOC_IRQ_EN, 0x0ul);
}

static irqreturn_t vpu_hw_mtl_irq_wdt_nce_handler(struct vpu_device *vdev)
{
	vpu_warn_ratelimited(vdev, "WDT NCE irq\n");

	vpu_pm_schedule_recovery(vdev);

	return IRQ_HANDLED;
}

static irqreturn_t vpu_hw_mtl_irq_wdt_mss_handler(struct vpu_device *vdev)
{
	vpu_warn_ratelimited(vdev, "WDT MSS irq\n");

	vpu_hw_wdt_disable(vdev);
	vpu_pm_schedule_recovery(vdev);

	return IRQ_HANDLED;
}

static irqreturn_t vpu_hw_mtl_irq_noc_firewall_handler(struct vpu_device *vdev)
{
	vpu_warn_ratelimited(vdev, "NOC Firewall irq\n");

	vpu_pm_schedule_recovery(vdev);

	return IRQ_HANDLED;
}

/* Handler for IRQs from VPU core (irqV) */
static irqreturn_t vpu_hw_mtl_irqv_handler(struct vpu_device *vdev, int irq)
{
	irqreturn_t ret = IRQ_HANDLED;
	u32 status = REGV_RD32(MTL_VPU_HOST_SS_ICB_STATUS_0) & ICB_0_IRQ_MASK;

	REGV_WR32(MTL_VPU_HOST_SS_ICB_CLEAR_0, status);

	if (REG_TEST_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, HOST_IPC_FIFO_INT, status))
		ret &= vpu_ipc_irq_handler(vdev);

	if (REG_TEST_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, MMU_IRQ_0_INT, status))
		ret &= vpu_mmu_irq_evtq_handler(vdev);

	if (REG_TEST_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, MMU_IRQ_1_INT, status))
		vpu_dbg(IRQ, "MMU sync complete\n");

	if (REG_TEST_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, MMU_IRQ_2_INT, status))
		ret &= vpu_mmu_irq_gerr_handler(vdev);

	if (REG_TEST_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, CPU_INT_REDIRECT_0_INT, status))
		ret &= vpu_hw_mtl_irq_wdt_mss_handler(vdev);

	if (REG_TEST_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, CPU_INT_REDIRECT_1_INT, status))
		ret &= vpu_hw_mtl_irq_wdt_nce_handler(vdev);

	if (REG_TEST_FLD(MTL_VPU_HOST_SS_ICB_STATUS_0, NOC_FIREWALL_INT, status))
		ret &= vpu_hw_mtl_irq_noc_firewall_handler(vdev);

	return ret;
}

/* Handler for IRQs from Buttress core (irqB) */
static irqreturn_t vpu_hw_mtl_irqb_handler(struct vpu_device *vdev, int irq)
{
	bool schedule_recovery = false;
	u32 status = REGB_RD32(MTL_BUTTRESS_INTERRUPT_STAT) & BUTTRESS_IRQ_MASK;

	REGB_WR32(MTL_BUTTRESS_INTERRUPT_STAT, status);

	if (REG_TEST_FLD(MTL_BUTTRESS_INTERRUPT_STAT, FREQ_CHANGE, status))
		vpu_dbg(IRQ, "FREQ_CHANGE");

	if (REG_TEST_FLD(MTL_BUTTRESS_INTERRUPT_STAT, ATS_ERR, status)) {
		vpu_dbg(IRQ, "ATS_ERR 0x%016llx", REGB_RD64(MTL_BUTTRESS_ATS_ERR_LOG_0));
		REGB_WR32(MTL_BUTTRESS_ATS_ERR_CLEAR, 0x1);
		schedule_recovery = true;
	}

	if (REG_TEST_FLD(MTL_BUTTRESS_INTERRUPT_STAT, UFI_ERR, status)) {
		vpu_dbg(IRQ, "UFI_ERR 0x%08x", REGB_RD32(MTL_BUTTRESS_UFI_ERR_LOG));
		REGB_WR32(MTL_BUTTRESS_UFI_ERR_CLEAR, 0x1);
		schedule_recovery = true;
	}

	if (schedule_recovery)
		vpu_pm_schedule_recovery(vdev);

	return IRQ_HANDLED;
}

static irqreturn_t vpu_hw_mtl_irq_handler(int irq, void *ptr)
{
	struct vpu_device *vdev = ptr;
	irqreturn_t ret_irqv;
	irqreturn_t ret_irqb;

	vpu_hw_mtl_irq_disable(vdev);

	ret_irqv = vpu_hw_mtl_irqv_handler(vdev, irq);
	ret_irqb = vpu_hw_mtl_irqb_handler(vdev, irq);

	vpu_hw_mtl_irq_enable(vdev);

	return ret_irqv & ret_irqb;
}

const struct vpu_hw_ops vpu_hw_mtl_ops = {
	.info_init = vpu_hw_mtl_info_init,
	.power_up = vpu_hw_mtl_power_up,
	.is_idle = vpu_hw_mtl_is_idle,
	.power_down = vpu_hw_mtl_power_down,
	.boot_fw = vpu_hw_mtl_boot_fw,
	.wdt_disable = vpu_hw_mtl_wdt_disable,
	.reg_pll_freq_get = vpu_hw_mtl_reg_pll_freq_get,
	.reg_telemetry_offset_get = vpu_hw_mtl_reg_telemetry_offset_get,
	.reg_telemetry_size_get = vpu_hw_mtl_reg_telemetry_size_get,
	.reg_telemetry_enable_get = vpu_hw_mtl_reg_telemetry_enable_get,
	.reg_db_set = vpu_hw_mtl_reg_db_set,
	.reg_ipc_rx_addr_get = vpu_hw_mtl_reg_ipc_rx_addr_get,
	.reg_ipc_rx_count_get = vpu_hw_mtl_reg_ipc_rx_count_get,
	.reg_ipc_tx_set = vpu_hw_mtl_reg_ipc_tx_set,
	.irq_clear = vpu_hw_mtl_irq_clear,
	.irq_enable = vpu_hw_mtl_irq_enable,
	.irq_disable = vpu_hw_mtl_irq_disable,
	.irq_handler = vpu_hw_mtl_irq_handler,
};
