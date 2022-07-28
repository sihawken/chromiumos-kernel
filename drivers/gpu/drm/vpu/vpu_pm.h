/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#ifndef __VPU_PM_H__
#define __VPU_PM_H__

#include <linux/types.h>

struct vpu_device;

struct vpu_pm_info {
	struct vpu_device *vdev;
	struct mutex lock; /* Protects state transitions */
	struct work_struct recovery_work;
	atomic_t in_recovery;
	bool is_warmboot;
	u32 suspend_reschedule_counter;
};

int vpu_pm_init(struct vpu_device *vdev);
void vpu_pm_fini(struct vpu_device *vdev);

int vpu_pm_suspend_cb(struct device *dev);
int vpu_pm_resume_cb(struct device *dev);
int vpu_pm_runtime_suspend_cb(struct device *dev);
int vpu_pm_runtime_resume_cb(struct device *dev);

void vpu_pm_reset_prepare_cb(struct pci_dev *pdev);
void vpu_pm_reset_done_cb(struct pci_dev *pdev);

int vpu_rpm_get(struct vpu_device *vdev);
void vpu_rpm_put(struct vpu_device *vdev);

void vpu_pm_schedule_recovery(struct vpu_device *vdev);

#endif /* __VPU_PM_H__ */
