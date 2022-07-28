// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#include <linux/firmware.h>
#include <linux/highmem.h>
#include <linux/moduleparam.h>
#include <linux/pci.h>

#include "vpu_boot_api.h"
#include "vpu_drv.h"
#include "vpu_fw.h"
#include "vpu_gem.h"
#include "vpu_hw.h"
#include "vpu_ipc.h"
#include "vpu_pm.h"

#define FW_MAX_NAMES		3
#define FW_GLOBAL_MEM_START	(2ull * SZ_1G)
#define FW_GLOBAL_MEM_END	(3ull * SZ_1G)
#define FW_SHARED_MEM_SIZE	SZ_256M /* Must be aligned to FW_SHARED_MEM_ALIGNMENT */
#define FW_SHARED_MEM_ALIGNMENT	SZ_128K /* VPU MTRR limitation */
#define FW_RUNTIME_MAX_SIZE	SZ_512M
#define FW_SHAVE_NN_MAX_SIZE	SZ_2M
#define FW_RUNTIME_MIN_ADDR	(FW_GLOBAL_MEM_START)
#define FW_RUNTIME_MAX_ADDR	(FW_GLOBAL_MEM_END - FW_SHARED_MEM_SIZE)
#define FW_VERSION_HEADER_SIZE	SZ_4K
#define FW_FILE_IMAGE_OFFSET	(VPU_FW_HEADER_SIZE + FW_VERSION_HEADER_SIZE)

#define WATCHDOG_MSS_REDIRECT	32
#define WATCHDOG_NCE_REDIRECT	33

#define ADDR_TO_L2_CACHE_CFG(addr) ((addr) >> 31)

#define VPU_FW_CHECK_API(vdev, fw_hdr, name) vpu_fw_check_api(vdev, fw_hdr, #name, \
								  VPU_##name##_API_VER_INDEX, \
								  VPU_##name##_API_VER_MAJOR, \
								  VPU_##name##_API_VER_MINOR)

static char *vpu_firmware;
module_param_named_unsafe(firmware, vpu_firmware, charp, 0644);
MODULE_PARM_DESC(firmware, "VPU firmware binary in /lib/firmware/..");

static int vpu_fw_request(struct vpu_device *vdev)
{
	const char *fw_names[FW_MAX_NAMES] = {
		vpu_firmware,
		"mtl_vpu.bin",
		"intel/vpu/mtl_vpu_v0.0.bin"
	};
	int ret = -ENOENT;
	int i;

	for (i = 0; i < FW_MAX_NAMES; i++) {
		ret = request_firmware(&vdev->fw->file, fw_names[i], vdev->drm.dev);
		if (!ret)
			return 0;
	}

	vpu_err(vdev, "Failed to request firmware: %d\n", ret);
	return ret;
}

static void
vpu_fw_check_api(struct vpu_device *vdev, const struct vpu_firmware_header *fw_hdr,
		 const char *str, int index, u16 expected_major, u16 expected_minor)
{
	u16 major = (u16)(fw_hdr->api_version[index] >> 16);
	u16 minor = (u16)(fw_hdr->api_version[index]);

	if (major != expected_major) {
		vpu_warn(vdev, "Incompatible FW %s API version: %d.%d (expected %d.%d)\n",
			 str, major, minor, expected_major, expected_minor);
	}
	vpu_dbg(FW_BOOT, "FW %s API version: %d.%d (expected %d.%d)\n",
		str, major, minor, expected_major, expected_minor);
}

static int vpu_fw_parse(struct vpu_device *vdev)
{
	struct vpu_fw_info *fw = vdev->fw;
	const struct vpu_firmware_header *fw_hdr = (const void *)fw->file->data;
	u64 runtime_addr, image_load_addr, runtime_size, image_size;

	if (fw->file->size <= FW_FILE_IMAGE_OFFSET) {
		vpu_err(vdev, "Firmware file is too small: %zu\n", fw->file->size);
		return -EINVAL;
	}

	if (fw_hdr->header_version != VPU_FW_HEADER_VERSION) {
		vpu_err(vdev, "Invalid firmware header version: %u\n", fw_hdr->header_version);
		return -EINVAL;
	}

	runtime_addr = fw_hdr->boot_params_load_address;
	runtime_size = fw_hdr->runtime_size;
	image_load_addr = fw_hdr->image_load_address;
	image_size = fw_hdr->image_size;

	if (runtime_addr < FW_RUNTIME_MIN_ADDR || runtime_addr > FW_RUNTIME_MAX_ADDR) {
		vpu_err(vdev, "Invalid firmware runtime address: 0x%llx\n", runtime_addr);
		return -EINVAL;
	}

	if (runtime_size < fw->file->size || runtime_size > FW_RUNTIME_MAX_SIZE) {
		vpu_err(vdev, "Invalid firmware runtime size: %llu\n", runtime_size);
		return -EINVAL;
	}

	if (FW_FILE_IMAGE_OFFSET + image_size > fw->file->size) {
		vpu_err(vdev, "Invalid image size: %llu\n", image_size);
		return -EINVAL;
	}

	if (image_load_addr < runtime_addr ||
	    image_load_addr + image_size > runtime_addr + runtime_size) {
		vpu_err(vdev, "Invalid firmware load address size: 0x%llx and size %llu\n",
			image_load_addr, image_size);
		return -EINVAL;
	}

	if (fw_hdr->shave_nn_fw_size > FW_SHAVE_NN_MAX_SIZE) {
		vpu_err(vdev, "SHAVE NN firmware is too big: %u\n", fw_hdr->shave_nn_fw_size);
		return -EINVAL;
	}

	if (fw_hdr->entry_point < image_load_addr ||
	    fw_hdr->entry_point >= image_load_addr + image_size) {
		vpu_err(vdev, "Invalid entry point: 0x%llx\n", fw_hdr->entry_point);
		return -EINVAL;
	}

	fw->runtime_addr = runtime_addr;
	fw->runtime_size = runtime_size;
	fw->image_load_offset = image_load_addr - runtime_addr;
	fw->image_size = image_size;
	fw->shave_nn_size = PAGE_ALIGN(fw_hdr->shave_nn_fw_size);

	fw->cold_boot_entry_point = fw_hdr->entry_point;
	fw->entry_point = fw->cold_boot_entry_point;

	vpu_dbg(FW_BOOT, "Header version: 0x%x, format 0x%x\n",
		fw_hdr->header_version, fw_hdr->image_format);
	vpu_dbg(FW_BOOT, "Size: file %lu image %u runtime %u shavenn %u\n",
		fw->file->size, fw->image_size, fw->runtime_size, fw->shave_nn_size);
	vpu_dbg(FW_BOOT, "Address: runtime 0x%llx, load 0x%llx, entry point 0x%llx\n",
		fw->runtime_addr, image_load_addr, fw->entry_point);
	vpu_dbg(FW_BOOT, "FW version: %s\n", (char *)fw_hdr + VPU_FW_HEADER_SIZE);

	VPU_FW_CHECK_API(vdev, fw_hdr, BOOT);
	VPU_FW_CHECK_API(vdev, fw_hdr, JSM);

	return 0;
}

static void vpu_fw_release(struct vpu_device *vdev)
{
	release_firmware(vdev->fw->file);
}

static int vpu_fw_update_global_range(struct vpu_device *vdev)
{
	struct vpu_fw_info *fw = vdev->fw;
	u64 start = ALIGN(fw->runtime_addr + fw->runtime_size, FW_SHARED_MEM_ALIGNMENT);
	u64 size = FW_SHARED_MEM_SIZE;

	if (start + size > FW_GLOBAL_MEM_END) {
		vpu_err(vdev, "No space for shared region, start %lld, size %lld\n", start, size);
		return -EINVAL;
	}

	vpu_hw_init_range(&vdev->hw->ranges.global_low, start, size);
	return 0;
}

static int vpu_fw_mem_init(struct vpu_device *vdev)
{
	struct vpu_fw_info *fw = vdev->fw;
	int ret;

	ret = vpu_fw_update_global_range(vdev);
	if (ret)
		return ret;

	fw->mem = vpu_bo_alloc_internal(vdev, fw->runtime_addr, fw->runtime_size, false);
	if (!fw->mem) {
		vpu_err(vdev, "Failed to allocate firmware runtime memory\n");
		return -ENOMEM;
	}

	if (fw->shave_nn_size) {
		fw->mem_shave_nn = vpu_bo_alloc_internal(vdev, vdev->hw->ranges.global_high.start,
							 fw->shave_nn_size, false);
		if (!fw->mem_shave_nn) {
			vpu_err(vdev, "Failed to allocate shavenn buffer\n");
			vpu_bo_free_internal(fw->mem);
			return -ENOMEM;
		}
	}

	return 0;
}

static void vpu_fw_mem_fini(struct vpu_device *vdev)
{
	struct vpu_fw_info *fw = vdev->fw;

	if (fw->mem_shave_nn) {
		vpu_bo_free_internal(fw->mem_shave_nn);
		fw->mem_shave_nn = NULL;
	}

	vpu_bo_free_internal(fw->mem);
	fw->mem = NULL;
}

int vpu_fw_init(struct vpu_device *vdev)
{
	int ret;

	ret = vpu_fw_request(vdev);
	if (ret)
		return ret;

	ret = vpu_fw_parse(vdev);
	if (ret)
		goto err_fw_release;

	ret = vpu_fw_mem_init(vdev);
	if (ret)
		goto err_fw_release;

	return 0;

err_fw_release:
	vpu_fw_release(vdev);
	return ret;
}

void vpu_fw_fini(struct vpu_device *vdev)
{
	vpu_fw_mem_fini(vdev);
	vpu_fw_release(vdev);
}

int vpu_fw_load(struct vpu_device *vdev)
{
	struct vpu_fw_info *fw = vdev->fw;
	u64 image_end_offset = fw->image_load_offset + fw->image_size;
	int ret;

	ret = vpu_bo_vremap_internal(vdev, fw->mem, true);
	if (ret)
		return ret;

	memset(fw->mem->kvaddr, 0, fw->image_load_offset);
	memcpy(fw->mem->kvaddr + fw->image_load_offset,
	       fw->file->data + FW_FILE_IMAGE_OFFSET, fw->image_size);
	clflush_cache_range(fw->mem->kvaddr, image_end_offset);

	if (VPU_WA(clear_runtime_mem)) {
		u8 *start = fw->mem->kvaddr + image_end_offset;
		u64 size = fw->mem->base.size - image_end_offset;

		memset(start, 0, size);
		clflush_cache_range(start, size);
	}

	return vpu_bo_vremap_internal(vdev, fw->mem, false);
}

static void vpu_fw_boot_params_print(struct vpu_device *vdev, struct vpu_boot_params *boot_params)
{
	vpu_dbg(FW_BOOT, "boot_params.magic = 0x%x\n",
		boot_params->magic);
	vpu_dbg(FW_BOOT, "boot_params.vpu_id = 0x%x\n",
		boot_params->vpu_id);
	vpu_dbg(FW_BOOT, "boot_params.vpu_count = 0x%x\n",
		boot_params->vpu_count);
	vpu_dbg(FW_BOOT, "boot_params.frequency = %u\n",
		boot_params->frequency);

	vpu_dbg(FW_BOOT, "boot_params.ipc_header_area_start = 0x%llx\n",
		boot_params->ipc_header_area_start);
	vpu_dbg(FW_BOOT, "boot_params.ipc_header_area_size = 0x%x\n",
		boot_params->ipc_header_area_size);
	vpu_dbg(FW_BOOT, "boot_params.shared_region_base = 0x%llx\n",
		boot_params->shared_region_base);
	vpu_dbg(FW_BOOT, "boot_params.shared_region_size = 0x%x\n",
		boot_params->shared_region_size);
	vpu_dbg(FW_BOOT, "boot_params.ipc_payload_area_start = 0x%llx\n",
		boot_params->ipc_payload_area_start);
	vpu_dbg(FW_BOOT, "boot_params.ipc_payload_area_size = 0x%x\n",
		boot_params->ipc_payload_area_size);
	vpu_dbg(FW_BOOT, "boot_params.global_aliased_pio_base = 0x%llx\n",
		boot_params->global_aliased_pio_base);
	vpu_dbg(FW_BOOT, "boot_params.global_aliased_pio_size = 0x%x\n",
		boot_params->global_aliased_pio_size);

	vpu_dbg(FW_BOOT, "boot_params.autoconfig = 0x%x\n",
		boot_params->autoconfig);

	vpu_dbg(FW_BOOT, "boot_params.cache_defaults[VPU_BOOT_L2_CACHE_CFG_NN].use = 0x%x\n",
		boot_params->cache_defaults[VPU_BOOT_L2_CACHE_CFG_NN].use);
	vpu_dbg(FW_BOOT, "boot_params.cache_defaults[VPU_BOOT_L2_CACHE_CFG_NN].cfg = 0x%x\n",
		boot_params->cache_defaults[VPU_BOOT_L2_CACHE_CFG_NN].cfg);

	vpu_dbg(FW_BOOT, "boot_params.global_memory_allocator_base = 0x%llx\n",
		boot_params->global_memory_allocator_base);
	vpu_dbg(FW_BOOT, "boot_params.global_memory_allocator_size = 0x%x\n",
		boot_params->global_memory_allocator_size);

	vpu_dbg(FW_BOOT, "boot_params.shave_nn_fw_base = 0x%llx\n",
		boot_params->shave_nn_fw_base);

	vpu_dbg(FW_BOOT, "boot_params.watchdog_irq_mss = 0x%x\n",
		boot_params->watchdog_irq_mss);
	vpu_dbg(FW_BOOT, "boot_params.watchdog_irq_nce = 0x%x\n",
		boot_params->watchdog_irq_nce);
	vpu_dbg(FW_BOOT, "boot_params.host_to_vpu_irq = 0x%x\n",
		boot_params->host_to_vpu_irq);
	vpu_dbg(FW_BOOT, "boot_params.vpu_to_host_irq = 0x%x\n",
		boot_params->vpu_to_host_irq);

	vpu_dbg(FW_BOOT, "boot_params.host_version_id = 0x%x\n",
		boot_params->host_version_id);
	vpu_dbg(FW_BOOT, "boot_params.si_stepping = 0x%x\n",
		boot_params->si_stepping);
	vpu_dbg(FW_BOOT, "boot_params.vdev_id = 0x%llx\n",
		boot_params->device_id);
	vpu_dbg(FW_BOOT, "boot_params.feature_exclusion = 0x%llx\n",
		boot_params->feature_exclusion);
	vpu_dbg(FW_BOOT, "boot_params.sku = %lld\n",
		boot_params->sku);
	vpu_dbg(FW_BOOT, "boot_params.min_freq_pll_ratio = 0x%x\n",
		boot_params->min_freq_pll_ratio);
	vpu_dbg(FW_BOOT, "boot_params.max_freq_pll_ratio = 0x%x\n",
		boot_params->max_freq_pll_ratio);
	vpu_dbg(FW_BOOT, "boot_params.default_trace_level = 0x%x\n",
		boot_params->default_trace_level);
	vpu_dbg(FW_BOOT, "boot_params.tracing_buff_message_format_mask = 0x%llx\n",
		boot_params->tracing_buff_message_format_mask);
	vpu_dbg(FW_BOOT, "boot_params.trace_destination_mask = 0x%x\n",
		boot_params->trace_destination_mask);
	vpu_dbg(FW_BOOT, "boot_params.trace_hw_component_mask = 0x%llx\n",
		boot_params->trace_hw_component_mask);
	vpu_dbg(FW_BOOT, "boot_params.boot_type = 0x%x\n",
		boot_params->boot_type);
	vpu_dbg(FW_BOOT, "boot_params.punit_telemetry_sram_base = 0x%llx\n",
		boot_params->punit_telemetry_sram_base);
	vpu_dbg(FW_BOOT, "boot_params.punit_telemetry_sram_size = 0x%llx\n",
		boot_params->punit_telemetry_sram_size);
	vpu_dbg(FW_BOOT, "boot_params.vpu_telemetry_enable = 0x%x\n",
		boot_params->vpu_telemetry_enable);
}

void vpu_fw_boot_params_setup(struct vpu_device *vdev, struct vpu_boot_params *boot_params)
{
	struct vpu_bo *ipc_mem_rx = vdev->ipc->mem_rx;

	/* In case of warm boot we only have to reset the entrypoint addr */
	if (!vpu_fw_is_cold_boot(vdev)) {
		boot_params->save_restore_ret_address = 0;
		vdev->pm->is_warmboot = true;
		return;
	}

	vdev->pm->is_warmboot = false;

	boot_params->magic = VPU_BOOT_PARAMS_MAGIC;
	boot_params->vpu_id = to_pci_dev(vdev->drm.dev)->bus->number;
	boot_params->frequency = vpu_hw_reg_pll_freq_get(vdev);

	/*
	 * Uncached region of VPU address space, covers IPC buffers, job queues
	 * and log buffers, programmable to L2$ Uncached by VPU MTRR
	 */
	boot_params->shared_region_base = vdev->hw->ranges.global_low.start;
	boot_params->shared_region_size = vdev->hw->ranges.global_low.end -
					  vdev->hw->ranges.global_low.start;

	boot_params->ipc_header_area_start = ipc_mem_rx->vpu_addr;
	boot_params->ipc_header_area_size = ipc_mem_rx->base.size / 2;

	boot_params->ipc_payload_area_start = ipc_mem_rx->vpu_addr + ipc_mem_rx->base.size / 2;
	boot_params->ipc_payload_area_size = ipc_mem_rx->base.size / 2;

	boot_params->global_aliased_pio_base =
		vdev->hw->ranges.global_aliased_pio.start;
	boot_params->global_aliased_pio_size =
		vpu_hw_range_size(&vdev->hw->ranges.global_aliased_pio);

	/* Allow configuration for L2C_PAGE_TABLE with boot param value */
	boot_params->autoconfig = 1;

	/* Enable L2 cache for first 2GB of high memory */
	boot_params->cache_defaults[VPU_BOOT_L2_CACHE_CFG_NN].use = 1;
	boot_params->cache_defaults[VPU_BOOT_L2_CACHE_CFG_NN].cfg =
		ADDR_TO_L2_CACHE_CFG(vdev->hw->ranges.global_high.start);

	if (vdev->fw->mem_shave_nn)
		boot_params->shave_nn_fw_base = vdev->fw->mem_shave_nn->vpu_addr;

	boot_params->watchdog_irq_mss = WATCHDOG_MSS_REDIRECT;
	boot_params->watchdog_irq_nce = WATCHDOG_NCE_REDIRECT;
	boot_params->sku = vdev->hw->sku;

	boot_params->min_freq_pll_ratio = vdev->hw->pll.min_ratio;
	boot_params->max_freq_pll_ratio = vdev->hw->pll.max_ratio;

	boot_params->punit_telemetry_sram_base = vpu_hw_reg_telemetry_offset_get(vdev);
	boot_params->punit_telemetry_sram_size = vpu_hw_reg_telemetry_size_get(vdev);
	boot_params->vpu_telemetry_enable = vpu_hw_reg_telemetry_enable_get(vdev);

	vpu_fw_boot_params_print(vdev, boot_params);
}
