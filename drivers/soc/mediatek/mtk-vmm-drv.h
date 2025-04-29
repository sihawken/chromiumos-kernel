/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Yunfei Dong <yunfei.dong@mediatek.com>
 */

#ifndef _MTK_VMM_DRV_H_
#define _MTK_VMM_DRV_H_

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/kthread.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#if IS_ENABLED(CONFIG_MTK_VCP_RPROC)
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_vcp_public.h>
#endif

#define mtk_vmm_dbg(dev, fmt, args...) \
	dev_dbg(dev, "[vmm] %s(%d): " fmt "\n", __func__, __LINE__, ##args)

#define mtk_vmm_err(dev, fmt, args...) \
	dev_err(dev, "[vmm] err %s(%d): " fmt "\n", __func__, __LINE__, ##args)

/*vdisp*/
#define HW_CCF_AP_VOTER_BIT1        (0U)
#define HW_CCF_XPU0_BACKUP1_SET     (0x230U)
#define HW_CCF_XPU0_BACKUP1_CLR     (0x234U)
#define HW_CCF_BACKUP1_ENABLE       (0x1430U)
#define HW_CCF_BACKUP1_STATUS       (0x1434U)
#define HW_CCF_BACKUP1_STATUS_DBG   (0x1438U)
#define HW_CCF_BACKUP1_DONE         (0x143cU)
#define HW_CCF_BACKUP1_SET_STATUS   (0x1484U)
#define HW_CCF_BACKUP1_CLR_STATUS   (0x1488U)

/*vdec*/
#define HW_CCF_AP_VOTER_BIT2        (1U)
#define HW_CCF_XPU0_BACKUP2_SET     (0x238U)
#define HW_CCF_XPU0_BACKUP2_CLR     (0x23cU)
#define HW_CCF_BACKUP2_ENABLE       (0x1440U)
#define HW_CCF_BACKUP2_STATUS       (0x1444U)
#define HW_CCF_BACKUP2_STATUS_DBG   (0x1448U)
#define HW_CCF_BACKUP2_DONE         (0x144cU)
#define HW_CCF_BACKUP2_SET_STATUS   (0x148cU)
#define HW_CCF_BACKUP2_CLR_STATUS   (0x1490U)

/*
 * struct mtk_vmm_drv - mtk vmm driver' information
 *
 * @vcp_device: vcp device
 * @vcp_nb: vcp notifier block
 * @hwccf_regmap: hardware common clock framework register map
 * @ctrl_vcore_mutex: control vcore mutex
 * @dev: vmm device
 * @vcp_phandle: vcp handle
 * @vcp_is_active: vcp active status
 * @need_update: vcore regulator enable and disable
 * @id: regulator id.
 */
struct mtk_vmm_drv {
	struct mtk_vcp_device  *vcp_device;
	struct notifier_block  vcp_nb;
	struct regmap          *hwccf_regmap;
	struct mutex           ctrl_vcore_mutex;
	struct device          *dev;
	struct task_struct     *kthr_vcp;
	phandle                vcp_phandle;
	bool                   vcp_is_active;
	bool                   need_update;
	int                    id;
};

#endif /* _MTK_VMM_DRV_H_ */
