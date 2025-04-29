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

/*vdisp BIT, id*/
#define MTK_VMM_ID_VDISP                (0)

/*vdec BIT, id*/
#define MTK_VMM_ID_VDEC_VCORE           (1)

#define MTK_VMM_ID_INVALID              (0xffff)

/*vdisp' id=0, vdec' id=1*/
#define HW_CCF_XPU0_BACKUP_SET(id)      (0x230 + (id) * 0x8)
#define HW_CCF_XPU0_BACKUP_CLR(id)      (0x234 + (id) * 0x8)
#define HW_CCF_BACKUP_ENABLE(id)        (0x1430 + (id) * 0x10)
#define HW_CCF_BACKUP_STATUS(id)        (0x1434 + (id) * 0x10)
#define HW_CCF_BACKUP_STATUS_DBG(id)    (0x1438 + (id) * 0x10)
#define HW_CCF_BACKUP_DONE(id)          (0x143c + (id) * 0x10)
#define HW_CCF_BACKUP_SET_STATUS(id)    (0x1484 + (id) * 0x8)
#define HW_CCF_BACKUP_CLR_STATUS(id)    (0x1488 + (id) * 0x8)

/*
 * struct mtk_vmm_drv - mtk vmm driver' information
 *
 * @vcp_device: vcp device
 * @vcp_nb: vcp notifier block
 * @hwccf_regmap: hardware common clock framework register map
 * @ctrl_vcore_mutex: control vcore mutex
 * @dev: vmm device
 * @kthr_vcp: vcp task thread
 * @vcp_phandle: vcp handle
 * @vcp_is_active: vcp active status
 * @need_update: vcore regulator enable and disable
 * @id: regulator id.
 */
struct mtk_vmm_drv {
	struct mtk_vcp_device  *vcp_device;
	struct notifier_block  vcp_nb;
	struct regmap          *hwccf_regmap;
	/* control vcore mutex */
	struct mutex           ctrl_vcore_mutex;
	struct device          *dev;
	struct task_struct     *kthr_vcp;
	phandle                vcp_phandle;
	bool                   vcp_is_active;
	bool                   need_update;
	int                    id;
};

#endif /* _MTK_VMM_DRV_H_ */
