// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#include <linux/highmem.h>
#include <linux/moduleparam.h>
#include <linux/pci.h>
#include <linux/pm_runtime.h>
#include <linux/reboot.h>

#include "vpu_boot_api.h"
#include "vpu_drv.h"
#include "vpu_hw.h"
#include "vpu_fw.h"
#include "vpu_ipc.h"
#include "vpu_job.h"
#include "vpu_mmu.h"
#include "vpu_pm.h"

static bool vpu_disable_recovery;
module_param_named_unsafe(disable_recovery, vpu_disable_recovery, bool, 0644);
MODULE_PARM_DESC(disable_recovery, "Disables recovery when VPU hang is detected");

#define PM_RESCHEDULE_LIMIT     5

static void vpu_pm_prepare_cold_boot(struct vpu_device *vdev)
{
	struct vpu_fw_info *fw = vdev->fw;

	vpu_cmdq_reset_all_contexts(vdev);
	vpu_fw_load(vdev);
	fw->entry_point = fw->cold_boot_entry_point;
}

static void vpu_pm_prepare_warm_boot(struct vpu_device *vdev)
{
	struct vpu_fw_info *fw = vdev->fw;
	struct vpu_boot_params *bp = fw->mem->kvaddr;

	if (!bp->save_restore_ret_address) {
		vpu_pm_prepare_cold_boot(vdev);
		return;
	}

	vpu_dbg(FW_BOOT, "Save/restore entry point %llx", bp->save_restore_ret_address);
	fw->entry_point = bp->save_restore_ret_address;
}

static int vpu_suspend(struct vpu_device *vdev)
{
	int ret;

	lockdep_assert_held(&vdev->pm->lock);

	ret = vpu_shutdown(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to shutdown VPU: %d\n", ret);
		return ret;
	}

	return ret;
}

static int vpu_resume(struct vpu_device *vdev)
{
	int ret;

	lockdep_assert_held(&vdev->pm->lock);

retry:
	ret = vpu_hw_power_up(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to power up HW: %d\n", ret);
		return ret;
	}

	ret = vpu_mmu_enable(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to resume MMU: %d\n", ret);
		vpu_hw_power_down(vdev);
		return ret;
	}

	ret = vpu_boot(vdev);
	if (ret) {
		vpu_mmu_disable(vdev);
		vpu_hw_power_down(vdev);
		if (!vpu_fw_is_cold_boot(vdev)) {
			vpu_warn(vdev, "Failed to resume the FW: %d. Retrying cold boot..\n", ret);
			vpu_pm_prepare_cold_boot(vdev);
			goto retry;
		} else {
			vpu_err(vdev, "Failed to resume the FW: %d\n", ret);
		}
	}

	return ret;
}

static void vpu_pm_recovery_work(struct work_struct *work)
{
	struct vpu_pm_info *pm = container_of(work, struct vpu_pm_info, recovery_work);
	struct vpu_device *vdev =  pm->vdev;
	char *evt[2] = {"VPU_PM_EVENT=VPU_RECOVER", NULL};
	int ret;

	ret = pci_reset_function(to_pci_dev(vdev->drm.dev));
	if (ret)
		vpu_err(vdev, "Failed to reset VPU: %d\n", ret);

	atomic_set(&pm->in_recovery, 0);
	kobject_uevent_env(&vdev->drm.dev->kobj, KOBJ_CHANGE, evt);
}

void vpu_pm_schedule_recovery(struct vpu_device *vdev)
{
	struct vpu_pm_info *pm = vdev->pm;

	if (vpu_disable_recovery) {
		vpu_err(vdev, "Recovery not available when disable_recovery param is set\n");
		return;
	}

	if (vpu_is_fpga(vdev)) {
		vpu_err(vdev, "Recovery not available on FPGA\n");
		return;
	}

	/* Schedule recovery if it's not in progress */
	if (atomic_cmpxchg(&pm->in_recovery, 0, 1) == 0) {
		vpu_hw_irq_disable(vdev);
		queue_work(system_long_wq, &pm->recovery_work);
	}
}

int vpu_pm_suspend_cb(struct device *dev)
{
	struct drm_device *drm = dev_get_drvdata(dev);
	struct vpu_device *vdev = to_vpu_dev(drm);
	int ret;

	vpu_dbg(PM, "Suspend..\n");

	mutex_lock(&vdev->pm->lock);

	ret = vpu_suspend(vdev);
	if (ret && vdev->pm->suspend_reschedule_counter) {
		vpu_dbg(PM, "VPU failed to enter idle, rescheduling suspend, retries left %d\n",
			vdev->pm->suspend_reschedule_counter);
		pm_schedule_suspend(dev, vdev->timeout.reschedule_suspend);
		vdev->pm->suspend_reschedule_counter--;
		mutex_unlock(&vdev->pm->lock);
		return -EBUSY;
	} else if (!vdev->pm->suspend_reschedule_counter) {
		vpu_warn(vdev, "VPU failed to enter idle, force suspend\n");
		vpu_pm_prepare_cold_boot(vdev);
	} else {
		vpu_pm_prepare_warm_boot(vdev);
	}

	vdev->pm->suspend_reschedule_counter = PM_RESCHEDULE_LIMIT;

	pci_save_state(to_pci_dev(dev));
	pci_set_power_state(to_pci_dev(dev), PCI_D3hot);

	mutex_unlock(&vdev->pm->lock);

	vpu_dbg(PM, "Suspend done.\n");

	return ret;
}

int vpu_pm_resume_cb(struct device *dev)
{
	struct drm_device *drm = dev_get_drvdata(dev);
	struct vpu_device *vdev = to_vpu_dev(drm);
	int ret;

	vpu_dbg(PM, "Resume..\n");

	mutex_lock(&vdev->pm->lock);

	pci_set_power_state(to_pci_dev(dev), PCI_D0);
	pci_restore_state(to_pci_dev(dev));

	ret = vpu_resume(vdev);
	if (ret)
		vpu_err(vdev, "Failed to resume: %d\n", ret);

	mutex_unlock(&vdev->pm->lock);

	vpu_dbg(PM, "Resume done.\n");

	return ret;
}

int vpu_pm_runtime_suspend_cb(struct device *dev)
{
	struct drm_device *drm = dev_get_drvdata(dev);
	struct vpu_device *vdev = to_vpu_dev(drm);
	int ret;

	vpu_dbg(PM, "Runtime suspend..\n");

	if (!vpu_hw_is_idle(vdev) && vdev->pm->suspend_reschedule_counter) {
		vpu_dbg(PM, "VPU failed to enter idle, rescheduling suspend, retries left %d\n",
			vdev->pm->suspend_reschedule_counter);
		pm_schedule_suspend(dev, vdev->timeout.reschedule_suspend);
		vdev->pm->suspend_reschedule_counter--;
		return -EAGAIN;
	}

	mutex_lock(&vdev->pm->lock);

	ret = vpu_suspend(vdev);
	if (ret)
		vpu_err(vdev, "Failed to set suspend VPU: %d\n", ret);

	if (!vdev->pm->suspend_reschedule_counter) {
		vpu_warn(vdev, "VPU failed to enter idle, force suspended.\n");
		vpu_pm_prepare_cold_boot(vdev);
	} else {
		vpu_pm_prepare_warm_boot(vdev);
	}

	vdev->pm->suspend_reschedule_counter = PM_RESCHEDULE_LIMIT;
	mutex_unlock(&vdev->pm->lock);

	vpu_dbg(PM, "Runtime suspend done.\n");

	return 0;
}

int vpu_pm_runtime_resume_cb(struct device *dev)
{
	struct drm_device *drm = dev_get_drvdata(dev);
	struct vpu_device *vdev = to_vpu_dev(drm);
	int ret;

	vpu_dbg(PM, "Runtime resume..\n");

	mutex_lock(&vdev->pm->lock);

	ret = vpu_resume(vdev);
	if (ret)
		vpu_err(vdev, "Failed to set RESUME state: %d\n", ret);

	mutex_unlock(&vdev->pm->lock);

	vpu_dbg(PM, "Runtime resume done.\n");

	return ret;
}

int vpu_rpm_get(struct vpu_device *vdev)
{
	int ret;

	vpu_dbg(PM, "rpm_get count %d\n", atomic_read(&vdev->drm.dev->power.usage_count));

	ret = pm_runtime_get_sync(vdev->drm.dev);
	if (ret < 0) {
		vpu_err(vdev, "Failed to resume operation: %d\n", ret);
		pm_runtime_put_noidle(vdev->drm.dev);
	} else {
		vdev->pm->suspend_reschedule_counter = PM_RESCHEDULE_LIMIT;
	}

	return ret;
}

void vpu_rpm_put(struct vpu_device *vdev)
{
	vpu_dbg(PM, "rpm_put count %d\n", atomic_read(&vdev->drm.dev->power.usage_count));

	pm_runtime_mark_last_busy(vdev->drm.dev);
	pm_runtime_put_autosuspend(vdev->drm.dev);
}

void vpu_pm_reset_prepare_cb(struct pci_dev *pdev)
{
	struct vpu_device *vdev = pci_get_drvdata(pdev);

	vpu_dbg(PM, "Pre-reset..\n");

	mutex_lock(&vdev->pm->lock);

	vpu_shutdown(vdev);
	vpu_pm_prepare_cold_boot(vdev);
	vpu_jobs_abort_all(vdev);

	mutex_unlock(&vdev->pm->lock);

	vpu_dbg(PM, "Pre-reset done.\n");
}

void vpu_pm_reset_done_cb(struct pci_dev *pdev)
{
	struct vpu_device *vdev = pci_get_drvdata(pdev);
	int ret;

	vpu_dbg(PM, "Post-reset..\n");

	mutex_lock(&vdev->pm->lock);

	ret = vpu_resume(vdev);
	if (ret)
		vpu_err(vdev, "Failed to set RESUME state: %d\n", ret);

	mutex_unlock(&vdev->pm->lock);

	vpu_dbg(PM, "Post-reset done.\n");
}

int vpu_pm_init(struct vpu_device *vdev)
{
	struct device *dev = vdev->drm.dev;
	struct vpu_pm_info *pm = vdev->pm;

	pm->vdev = vdev;
	pm->suspend_reschedule_counter = PM_RESCHEDULE_LIMIT;

	atomic_set(&pm->in_recovery, 0);
	INIT_WORK(&pm->recovery_work, vpu_pm_recovery_work);
	mutex_init(&pm->lock);

	pm_runtime_use_autosuspend(dev);

	if (vpu_disable_recovery)
		pm_runtime_set_autosuspend_delay(dev, -1);
	else if (vpu_is_silicon(vdev))
		pm_runtime_set_autosuspend_delay(dev, 1000);
	else
		pm_runtime_set_autosuspend_delay(dev, 60000);

	pm_runtime_set_active(dev);
	pm_runtime_allow(dev);
	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);

	vpu_dbg(PM, "Initial RPM count %d\n", atomic_read(&dev->power.usage_count));

	return 0;
}

void vpu_pm_fini(struct vpu_device *vdev)
{
	pm_runtime_forbid(vdev->drm.dev);
	pm_runtime_get_noresume(vdev->drm.dev);

	vpu_dbg(PM, "Release RPM count %d\n", atomic_read(&vdev->drm.dev->power.usage_count));
}
