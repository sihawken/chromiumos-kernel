/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#ifndef __VPU_DRV_H__
#define __VPU_DRV_H__

#include <drm/drm_device.h>
#include <drm/drm_mm.h>
#include <drm/drm_print.h>

#include <linux/pci.h>
#include <linux/xarray.h>
#include <uapi/drm/vpu_drm.h>

#include "vpu_mmu_context.h"

#define DRIVER_NAME "intel_vpu"
#define DRIVER_DESC "Driver for Intel Versatile Processing Unit (VPU)"
#define DRIVER_DATE "20220101"

#define PCI_VENDOR_ID_INTEL 0x8086
#define PCI_DEVICE_ID_MTL   0x7d1d

#define VPU_GLOBAL_CONTEXT_MMU_SSID 0
#define VPU_CONTEXT_LIMIT	    64
#define VPU_NUM_ENGINES		    2

#define VPU_PLATFORM_SILICON 0
#define VPU_PLATFORM_SIMICS  2
#define VPU_PLATFORM_FPGA    3
#define VPU_PLATFORM_INVALID 8

#define VPU_DBG_REG	BIT(0)
#define VPU_DBG_IRQ	BIT(1)
#define VPU_DBG_MMU	BIT(2)
#define VPU_DBG_FILE	BIT(3)
#define VPU_DBG_MISC	BIT(4)
#define VPU_DBG_FW_BOOT BIT(5)
#define VPU_DBG_PM	BIT(6)
#define VPU_DBG_IPC	BIT(7)
#define VPU_DBG_BO	BIT(8)
#define VPU_DBG_JOB	BIT(9)
#define VPU_DBG_JSM	BIT(10)
#define VPU_DBG_KREF	BIT(11)

#define vpu_err(vdev, fmt, ...) \
	dev_err((vdev)->drm.dev, "[%s] ERROR: " fmt, __func__, ##__VA_ARGS__)

#define vpu_err_ratelimited(vdev, fmt, ...) \
	dev_err_ratelimited((vdev)->drm.dev, "[%s] ERROR: " fmt, __func__, ##__VA_ARGS__)

#define vpu_warn(vdev, fmt, ...) \
	dev_warn((vdev)->drm.dev, "[%s] WARNING: " fmt, __func__, ##__VA_ARGS__)

#define vpu_warn_ratelimited(vdev, fmt, ...) \
	dev_warn_ratelimited((vdev)->drm.dev, "[%s] WARNING: " fmt, __func__, ##__VA_ARGS__)

#define vpu_info(vdev, fmt, ...) dev_info((vdev)->drm.dev, fmt, ##__VA_ARGS__)

#define vpu_dbg(type, fmt, args...) do {                                       \
	if (unlikely(VPU_DBG_##type & vpu_dbg_mask))                           \
		dev_dbg((vdev)->drm.dev, "[%s] " fmt, #type, ##args);          \
} while (0)

#define VPU_WA(wa_name) (vdev->wa.wa_name)

struct vpu_wa_table {
	bool punit_disabled;
	bool clear_runtime_mem;
};

struct vpu_hw_info;
struct vpu_fw_info;
struct vpu_ipc_info;
struct vpu_mmu_info;
struct vpu_pm_info;

struct vpu_device {
	struct drm_device drm; /* Must be first */
	void __iomem *regb;
	void __iomem *regv;
	u32 platform;
	u32 irq;

	struct vpu_wa_table wa;
	struct vpu_hw_info *hw;
	struct vpu_mmu_info *mmu;
	struct vpu_fw_info *fw;
	struct vpu_ipc_info *ipc;
	struct vpu_pm_info *pm;

	struct vpu_mmu_context gctx;
	struct xarray context_xa;
	struct xa_limit context_xa_limit;

	struct xarray submitted_jobs_xa;
	struct task_struct *job_done_thread;

	atomic64_t unique_id_counter;

	struct {
		int boot;
		int jsm;
		int tdr;
		int reschedule_suspend;
	} timeout;
};

struct vpu_file_priv {
	struct kref ref;
	struct vpu_device *vdev;
	struct mutex lock; /* Protects cmdq and context init */
	struct vpu_cmdq *cmdq[VPU_NUM_ENGINES];
	struct vpu_mmu_context ctx;
	u32 priority;
};

extern int vpu_dbg_mask;
extern u8 vpu_pll_min_ratio;
extern u8 vpu_pll_max_ratio;

#define VPU_TEST_MODE_DISABLED  0
#define VPU_TEST_MODE_FW_TEST   1
#define VPU_TEST_MODE_NULL_HW   2
extern int vpu_test_mode;

void vpu_file_priv_get(struct vpu_file_priv *file_priv, struct vpu_file_priv **link);
void vpu_file_priv_put(struct vpu_file_priv **link);
char *vpu_platform_to_str(u32 platform);
int vpu_boot(struct vpu_device *vdev);
int vpu_shutdown(struct vpu_device *vdev);

static inline bool vpu_is_mtl(struct vpu_device *vdev)
{
	return to_pci_dev(vdev->drm.dev)->device == PCI_DEVICE_ID_MTL;
}

static inline u8 vpu_revison(struct vpu_device *vdev)
{
	return to_pci_dev(vdev->drm.dev)->revision;
}

static inline struct vpu_device *to_vpu_dev(struct drm_device *dev)
{
	return container_of(dev, struct vpu_device, drm);
}

static inline u32 vpu_get_context_count(struct vpu_device *vdev)
{
	struct xa_limit ctx_limit = vdev->context_xa_limit;

	return (ctx_limit.max - ctx_limit.min + 1);
}

static inline u32 vpu_get_platform(struct vpu_device *vdev)
{
	WARN_ON_ONCE(vdev->platform == VPU_PLATFORM_INVALID);
	return vdev->platform;
}

static inline bool vpu_is_silicon(struct vpu_device *vdev)
{
	return vpu_get_platform(vdev) == VPU_PLATFORM_SILICON;
}

static inline bool vpu_is_simics(struct vpu_device *vdev)
{
	return vpu_get_platform(vdev) == VPU_PLATFORM_SIMICS;
}

static inline bool vpu_is_fpga(struct vpu_device *vdev)
{
	return vpu_get_platform(vdev) == VPU_PLATFORM_FPGA;
}

#endif /* __VPU_DRV_H__ */
