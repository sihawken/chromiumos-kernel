// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#include <linux/firmware.h>
#include <linux/module.h>
#include <linux/pci.h>

#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_prime.h>

#include "vpu_boot_api.h"
#include "vpu_drv.h"
#include "vpu_fw.h"
#include "vpu_gem.h"
#include "vpu_hw.h"
#include "vpu_ipc.h"
#include "vpu_job.h"
#include "vpu_jsm_msg.h"
#include "vpu_mmu.h"
#include "vpu_mmu_context.h"
#include "vpu_pm.h"

#ifndef DRIVER_VERSION_STR
#define DRIVER_VERSION_STR __stringify(DRM_VPU_DRIVER_MAJOR) "." \
			   __stringify(DRM_VPU_DRIVER_MINOR) "."
#endif

static const struct drm_driver driver;

int vpu_dbg_mask;
module_param_named(dbg_mask, vpu_dbg_mask, int, 0644);
MODULE_PARM_DESC(dbg_mask, "Driver debug mask. See VPU_DBG_* macros.");

int vpu_test_mode;
module_param_named_unsafe(test_mode, vpu_test_mode, int, 0644);
MODULE_PARM_DESC(test_mode, "Test mode: 0 - normal operation, 1 - fw unit test, 2 - null hw");

u8 vpu_pll_min_ratio;
module_param_named(pll_min_ratio, vpu_pll_min_ratio, byte, 0644);
MODULE_PARM_DESC(pll_min_ratio, "Minimum PLL ratio used to set VPU frequency");

u8 vpu_pll_max_ratio = U8_MAX;
module_param_named(pll_max_ratio, vpu_pll_max_ratio, byte, 0644);
MODULE_PARM_DESC(pll_max_ratio, "Maximum PLL ratio used to set VPU frequency");

char *vpu_platform_to_str(u32 platform)
{
	switch (platform) {
	case VPU_PLATFORM_SILICON:
		return "VPU_PLATFORM_SILICON";
	case VPU_PLATFORM_SIMICS:
		return "VPU_PLATFORM_SIMICS";
	case VPU_PLATFORM_FPGA:
		return "VPU_PLATFORM_FPGA";
	default:
		return "Invalid platform";
	}
}

void vpu_file_priv_get(struct vpu_file_priv *file_priv, struct vpu_file_priv **link)
{
	struct vpu_device *vdev = file_priv->vdev;

	vpu_dbg(KREF, "file_priv get: ctx %u refcount %u\n",
		file_priv->ctx.id, kref_read(&file_priv->ref));

	kref_get(&file_priv->ref);
	*link = file_priv;
}

static void file_priv_release(struct kref *ref)
{
	struct vpu_file_priv *file_priv = container_of(ref, struct vpu_file_priv, ref);
	struct vpu_device *vdev = file_priv->vdev;

	vpu_dbg(FILE, "file_priv release: ctx %u\n", file_priv->ctx.id);

	if (file_priv->ctx.id) {
		vpu_rpm_get(vdev);
		vpu_cmdq_release_all(file_priv);
		vpu_bo_remove_all_bos_from_context(&file_priv->ctx);
		vpu_mmu_user_context_fini(file_priv);
		vpu_rpm_put(vdev);
	}

	kfree(file_priv);
}

void vpu_file_priv_put(struct vpu_file_priv **link)
{
	struct vpu_file_priv *file_priv = *link;
	struct vpu_device *vdev = file_priv->vdev;

	vpu_dbg(KREF, "file_priv put: ctx %u refcount %u\n",
		file_priv->ctx.id, kref_read(&file_priv->ref));

	*link = NULL;
	kref_put(&file_priv->ref, file_priv_release);
}

static int vpu_get_param_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
	struct vpu_file_priv *file_priv = file->driver_priv;
	struct vpu_device *vdev = file_priv->vdev;
	struct pci_dev *pdev = to_pci_dev(vdev->drm.dev);
	struct drm_vpu_param *args = data;
	int ret;

	ret = vpu_mmu_user_context_init(file_priv);
	if (ret)
		return ret;

	switch (args->param) {
	case DRM_VPU_PARAM_DEVICE_ID:
		args->value = pdev->device;
		break;
	case DRM_VPU_PARAM_DEVICE_REVISION:
		args->value = pdev->revision;
		break;
	case DRM_VPU_PARAM_PLATFORM_TYPE:
		args->value = vdev->platform;
		break;
	case DRM_VPU_PARAM_CORE_CLOCK_RATE:
		args->value = vpu_hw_reg_pll_freq_get(vdev);
		break;
	case DRM_VPU_PARAM_NUM_CONTEXTS:
		args->value = vpu_get_context_count(vdev);
		break;
	case DRM_VPU_PARAM_CONTEXT_BASE_ADDRESS:
		args->value = vdev->hw->ranges.user_low.start;
		break;
	case DRM_VPU_PARAM_CONTEXT_PRIORITY:
		args->value = file_priv->priority;
		break;
	case DRM_VPU_PARAM_CONTEXT_ID:
		args->value = file_priv->ctx.id;
		break;
	case DRM_VPU_PARAM_FW_API_VERSION:
		if (args->index < VPU_FW_API_VER_NUM) {
			struct vpu_firmware_header *fw_hdr;

			fw_hdr = (struct vpu_firmware_header *)vdev->fw->file->data;
			args->value = fw_hdr->api_version[args->index];
		} else {
			ret = -EINVAL;
		}
		break;
	case DRM_VPU_PARAM_ENGINE_HEARTBEAT:
		ret = vpu_jsm_get_heartbeat(vdev, args->index, &args->value);
		break;
	case DRM_VPU_PARAM_UNIQUE_INFERENCE_ID:
		args->value = (u64)atomic64_inc_return(&vdev->unique_id_counter);
		break;
	case DRM_VPU_PARAM_TILE_CONFIG:
		args->value = vdev->hw->tile_fuse;
		break;
	case DRM_VPU_PARAM_SKU:
		args->value = vdev->hw->sku;
		break;
	default:
		ret = -EINVAL;
	}

	return ret;
}

static int vpu_set_param_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
	struct vpu_file_priv *file_priv = file->driver_priv;
	struct drm_vpu_param *args = data;
	int ret;

	ret = vpu_mmu_user_context_init(file_priv);
	if (ret)
		return ret;

	switch (args->param) {
	case DRM_VPU_PARAM_CONTEXT_PRIORITY:
		if (args->value <= DRM_VPU_CONTEXT_PRIORITY_REALTIME)
			file_priv->priority = args->value;
		else
			ret = -EINVAL;
		break;
	default:
		ret = -EINVAL;
	}

	return ret;
}

static int vpu_open(struct drm_device *dev, struct drm_file *file)
{
	struct vpu_device *vdev = to_vpu_dev(dev);
	struct vpu_file_priv *file_priv;

	file_priv = kzalloc(sizeof(*file_priv), GFP_KERNEL);
	if (!file_priv)
		return -ENOMEM;

	file_priv->vdev = vdev;
	file_priv->priority = DRM_VPU_CONTEXT_PRIORITY_NORMAL;

	kref_init(&file_priv->ref);
	mutex_init(&file_priv->lock);

	file->driver_priv = file_priv;

	vpu_dbg(FILE, "file_priv alloc: process %s pid %d\n",
		current->comm, task_pid_nr(current));

	return 0;
}

static void vpu_postclose(struct drm_device *dev, struct drm_file *file)
{
	struct vpu_file_priv *file_priv = file->driver_priv;

	vpu_file_priv_put(&file_priv);
}

static const struct drm_ioctl_desc vpu_drm_ioctls[] = {
	DRM_IOCTL_DEF_DRV(VPU_GET_PARAM, vpu_get_param_ioctl, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(VPU_SET_PARAM, vpu_set_param_ioctl, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(VPU_BO_CREATE, vpu_bo_create_ioctl, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(VPU_BO_INFO, vpu_bo_info_ioctl, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(VPU_BO_USERPTR, vpu_bo_userptr_ioctl, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(VPU_SUBMIT, vpu_submit_ioctl, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(VPU_BO_WAIT, vpu_bo_wait_ioctl, DRM_RENDER_ALLOW),
};

DEFINE_DRM_GEM_FOPS(vpu_fops);

static int vpu_wait_for_ready(struct vpu_device *vdev)
{
	struct vpu_ipc_consumer cons;
	struct vpu_ipc_hdr ipc_hdr;
	unsigned long timeout;
	int ret;

	if (vpu_test_mode == VPU_TEST_MODE_FW_TEST)
		return 0;

	vpu_ipc_consumer_add(vdev, &cons, VPU_IPC_CHAN_BOOT_MSG);

	timeout = jiffies + msecs_to_jiffies(vdev->timeout.boot);
	while (1) {
		vpu_ipc_irq_handler(vdev);
		ret = vpu_ipc_receive(vdev, &cons, &ipc_hdr, NULL, 0);
		if (ret != -ETIMEDOUT || time_after_eq(jiffies, timeout))
			break;

		cond_resched();
		if (signal_pending(current)) {
			ret = -EINTR;
			break;
		}
	}

	vpu_ipc_consumer_del(vdev, &cons);

	if (!ret && ipc_hdr.data_addr != VPU_IPC_BOOT_MSG_DATA_ADDR) {
		vpu_err(vdev, "Invalid VPU ready message: 0x%x\n",
			ipc_hdr.data_addr);
		return -EIO;
	}

	if (!ret)
		vpu_info(vdev, "VPU ready message received successfully\n");

	return ret;
}

int vpu_boot(struct vpu_device *vdev)
{
	int ret;

	/* Update boot params located at first 4KB of FW memory */
	vpu_fw_boot_params_setup(vdev, vdev->fw->mem->kvaddr);

	ret = vpu_hw_boot_fw(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to start the firmware: %d\n", ret);
		return ret;
	}

	ret = vpu_wait_for_ready(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to boot the firmware: %d\n", ret);
		return ret;
	}

	vpu_hw_irq_clear(vdev);
	vpu_hw_irq_enable(vdev);
	vpu_ipc_enable(vdev);
	return 0;
}

int vpu_shutdown(struct vpu_device *vdev)
{
	int ret;

	vpu_hw_irq_disable(vdev);
	vpu_ipc_disable(vdev);
	vpu_mmu_disable(vdev);

	ret = vpu_hw_power_down(vdev);
	if (ret)
		vpu_warn(vdev, "Failed to power down HW: %d\n", ret);

	return ret;
}

static const struct drm_driver driver = {
	.driver_features = DRIVER_GEM | DRIVER_RENDER,

	.open = vpu_open,
	.postclose = vpu_postclose,
	.prime_handle_to_fd = drm_gem_prime_handle_to_fd,
	.prime_fd_to_handle = drm_gem_prime_fd_to_handle,
	.gem_prime_import = vpu_gem_prime_import,
	.gem_prime_mmap = drm_gem_prime_mmap,

	.ioctls = vpu_drm_ioctls,
	.num_ioctls = ARRAY_SIZE(vpu_drm_ioctls),
	.fops = &vpu_fops,

	.name = DRIVER_NAME,
	.desc = DRIVER_DESC,
	.date = DRIVER_DATE,
	.major = DRM_VPU_DRIVER_MAJOR,
	.minor = DRM_VPU_DRIVER_MINOR,
};

static int vpu_irq_init(struct vpu_device *vdev)
{
	struct pci_dev *pdev = to_pci_dev(vdev->drm.dev);
	int ret;

	ret = pci_alloc_irq_vectors(pdev, 1, 1, PCI_IRQ_MSI | PCI_IRQ_MSIX);
	if (ret < 0) {
		vpu_err(vdev, "Failed to allocate and MSI IRQ: %d\n", ret);
		return ret;
	}

	vdev->irq = pci_irq_vector(pdev, 0);

	ret = request_irq(vdev->irq, vdev->hw->ops->irq_handler, IRQF_SHARED,
			  DRIVER_NAME, vdev);
	if (ret) {
		vpu_err(vdev, "Failed to request an IRQ %d\n", ret);
		pci_free_irq_vectors(pdev);
	}

	return ret;
}

static void vpu_irq_fini(struct vpu_device *vdev)
{
	free_irq(vdev->irq, vdev);
	pci_free_irq_vectors(to_pci_dev(vdev->drm.dev));
}

static int vpu_pci_init(struct vpu_device *vdev)
{
	struct pci_dev *pdev = to_pci_dev(vdev->drm.dev);
	struct resource *bar0 = &pdev->resource[0];
	struct resource *bar4 = &pdev->resource[4];
	int ret;

	vpu_dbg(MISC, "Mapping BAR0 (RegV) %pR\n", bar0);
	vdev->regv = devm_ioremap_resource(vdev->drm.dev, bar0);
	if (IS_ERR(vdev->regv)) {
		vpu_err(vdev, "Failed to map bar 0\n");
		return -ENOMEM;
	}

	vpu_dbg(MISC, "Mapping BAR4 (RegB) %pR\n", bar4);
	vdev->regb = devm_ioremap_resource(vdev->drm.dev, bar4);
	if (IS_ERR(vdev->regb)) {
		vpu_err(vdev, "Failed to map bar 4\n");
		return -ENOMEM;
	}

	ret = dma_set_mask_and_coherent(vdev->drm.dev, DMA_BIT_MASK(38));
	if (ret) {
		vpu_err(vdev, "Failed to set DMA mask: %d\n", ret);
		return ret;
	}

	/* Clear any pending errors */
	pcie_capability_clear_word(pdev, PCI_EXP_DEVSTA, 0x3f);

	ret = pci_enable_device(pdev);
	if (ret) {
		vpu_err(vdev, "Failed to enable PCI device: %d\n", ret);
		return ret;
	}

	pci_set_master(pdev);

	return 0;
}

static void vpu_pci_fini(struct vpu_device *vdev)
{
	pci_disable_device(to_pci_dev(vdev->drm.dev));
}

static int vpu_dev_init(struct vpu_device *vdev)
{
	int ret;

	vdev->hw = devm_kzalloc(vdev->drm.dev, sizeof(*vdev->hw), GFP_KERNEL);
	if (!vdev->hw)
		return -ENOMEM;

	vdev->mmu = devm_kzalloc(vdev->drm.dev, sizeof(*vdev->mmu), GFP_KERNEL);
	if (!vdev->mmu)
		return -ENOMEM;

	vdev->fw = devm_kzalloc(vdev->drm.dev, sizeof(*vdev->fw), GFP_KERNEL);
	if (!vdev->fw)
		return -ENOMEM;

	vdev->ipc = devm_kzalloc(vdev->drm.dev, sizeof(*vdev->ipc), GFP_KERNEL);
	if (!vdev->ipc)
		return -ENOMEM;

	vdev->pm = devm_kzalloc(vdev->drm.dev, sizeof(*vdev->pm), GFP_KERNEL);
	if (!vdev->pm)
		return -ENOMEM;

	vdev->hw->ops = &vpu_hw_mtl_ops;
	vdev->platform = VPU_PLATFORM_INVALID;

	xa_init_flags(&vdev->context_xa, XA_FLAGS_ALLOC);
	vdev->context_xa_limit.min = VPU_GLOBAL_CONTEXT_MMU_SSID + 1;
	vdev->context_xa_limit.max = VPU_CONTEXT_LIMIT;

	xa_init_flags(&vdev->submitted_jobs_xa, XA_FLAGS_ALLOC1);
	atomic64_set(&vdev->unique_id_counter, 0);

	ret = vpu_pci_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize PCI device: %d\n", ret);
		return ret;
	}

	ret = vpu_irq_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize IRQs: %d\n", ret);
		goto err_pci_fini;
	}

	ret = vpu_hw_info_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize HW info: %d\n", ret);
		goto err_irq_fini;
	}

	ret = vpu_hw_power_up(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to power up HW: %d\n", ret);
		goto err_irq_fini;
	}

	ret = vpu_mmu_global_context_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize global MMU context: %d\n", ret);
		goto err_power_down;
	}

	ret = vpu_mmu_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize MMU device: %d\n", ret);
		goto err_mmu_gctx_fini;
	}

	ret = vpu_fw_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize firmware: %d\n", ret);
		goto err_mmu_fini;
	}

	ret = vpu_ipc_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize IPC: %d\n", ret);
		goto err_fw_fini;
	}

	ret = vpu_pm_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize PM: %d\n", ret);
		goto err_ipc_fini;
	}

	ret = vpu_job_done_thread_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize job done thread: %d\n", ret);
		goto err_pm_fini;
	}

	ret = vpu_fw_load(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to load firmware: %d\n", ret);
		goto err_job_done_thread_fini;
	}

	ret = vpu_boot(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to boot: %d\n", ret);
		goto err_job_done_thread_fini;
	}

	return 0;

err_job_done_thread_fini:
	vpu_job_done_thread_fini(vdev);
err_pm_fini:
	vpu_pm_fini(vdev);
err_ipc_fini:
	vpu_ipc_fini(vdev);
err_fw_fini:
	vpu_fw_fini(vdev);
err_mmu_fini:
	vpu_mmu_fini(vdev);
err_mmu_gctx_fini:
	vpu_mmu_global_context_fini(vdev);
err_power_down:
	vpu_hw_power_down(vdev);
err_irq_fini:
	vpu_irq_fini(vdev);
err_pci_fini:
	vpu_pci_fini(vdev);
	return ret;
}

static void vpu_dev_fini(struct vpu_device *vdev)
{
	vpu_shutdown(vdev);

	vpu_job_done_thread_fini(vdev);
	vpu_pm_fini(vdev);
	vpu_ipc_fini(vdev);
	vpu_fw_fini(vdev);
	vpu_mmu_fini(vdev);
	vpu_mmu_global_context_fini(vdev);
	vpu_irq_fini(vdev);
	vpu_pci_fini(vdev);

	WARN_ON(!xa_empty(&vdev->context_xa));
	xa_destroy(&vdev->context_xa);
	WARN_ON(!xa_empty(&vdev->submitted_jobs_xa));
	xa_destroy(&vdev->submitted_jobs_xa);
}

static struct pci_device_id vpu_pci_ids[] = {
	{ PCI_DEVICE(PCI_VENDOR_ID_INTEL, PCI_DEVICE_ID_MTL) },
	{ }
};
MODULE_DEVICE_TABLE(pci, vpu_pci_ids);

static int vpu_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	struct vpu_device *vdev;
	int ret;

	vdev = devm_drm_dev_alloc(&pdev->dev, &driver, struct vpu_device, drm);
	if (IS_ERR(vdev))
		return PTR_ERR(vdev);

	pci_set_drvdata(pdev, vdev);
	vdev->drm.dev_private = vdev;

	ret = vpu_dev_init(vdev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to initialize VPU device: %d\n", ret);
		return ret;
	}

	ret = drm_dev_register(&vdev->drm, 0);
	if (ret) {
		dev_err(&pdev->dev, "Failed to register DRM device: %d\n", ret);
		vpu_dev_fini(vdev);
	}

	return ret;
}

static void vpu_remove(struct pci_dev *pdev)
{
	struct vpu_device *vdev = pci_get_drvdata(pdev);

	drm_dev_unregister(&vdev->drm);
	vpu_dev_fini(vdev);
}

static const struct dev_pm_ops vpu_drv_pci_pm = {
	SET_SYSTEM_SLEEP_PM_OPS(vpu_pm_suspend_cb, vpu_pm_resume_cb)
	SET_RUNTIME_PM_OPS(vpu_pm_runtime_suspend_cb, vpu_pm_runtime_resume_cb, NULL)
};

static const struct pci_error_handlers vpu_drv_pci_err = {
	.reset_prepare = vpu_pm_reset_prepare_cb,
	.reset_done = vpu_pm_reset_done_cb,
};

static struct pci_driver vpu_pci_driver = {
	.name = KBUILD_MODNAME,
	.id_table = vpu_pci_ids,
	.probe = vpu_probe,
	.remove = vpu_remove,
	.driver = {
		.pm = &vpu_drv_pci_pm,
	},
	.err_handler = &vpu_drv_pci_err,
};

static __init int vpu_init(void)
{
	pr_info("Intel VPU driver version: %s", DRIVER_VERSION_STR);

	return pci_register_driver(&vpu_pci_driver);
}

static __exit void vpu_fini(void)
{
	pci_unregister_driver(&vpu_pci_driver);
}

module_init(vpu_init);
module_exit(vpu_fini);

MODULE_AUTHOR("Intel Corporation");
MODULE_DESCRIPTION(DRIVER_DESC);
MODULE_LICENSE("GPL and additional rights");
MODULE_VERSION(DRIVER_VERSION_STR);
