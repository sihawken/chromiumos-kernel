// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

/*add in kernel*/
#include <linux/remoteproc/mediatek_apusys/mtk_apu_loadimage.h>

#define IMAGE_VERIFICATION_READY	(0)

static int mtk_apusys_rv_load_fw(struct apusys_secure_info_t *sec_info,
				 void *sec_mem_addr_va, struct mtk_apu *apu)
{
	unsigned int apusys_pmsize, apusys_xsize;
	void *apusys_pmimg, *apusys_ximg;
	void *tmp_addr;
	void *img;
	struct ptimg_hdr_t *hdr;
	unsigned int *img_size;

	pr_info("%s: start %s\n", __func__, __func__);
	/* initialize apusys sec_info */
	tmp_addr = sec_info->up_code_buf_ofs + sec_info->up_code_buf_sz +
		   (void *)sec_mem_addr_va + ROUNDUP(sizeof(*sec_info), APUSYS_FW_ALIGN);

	/* separate ptimg */
	apusys_pmimg = apusys_ximg = NULL;
	apusys_pmsize = apusys_xsize = 0;

	hdr = (void *)apu->fw->data + (0x200);
	pr_info("%s: hdr->magic is 0x%x\n", __func__, hdr->magic);
	img_size = (void *)apu->fw->data + (0x4);
	pr_info("%s: apu_partition_sz is 0x%x\n", __func__, *img_size);
	memcpy(tmp_addr, ((void *)apu->fw->data + (0x200)), (*img_size));

	hdr = tmp_addr;

	while (hdr->magic == PT_MAGIC) {
		img = ((void *) hdr) + hdr->hdr_size;
		pr_info("Rhdr->hdr_size= 0x%x\n", hdr->hdr_size);
		pr_info("img address is 0x%llx\n", (u64)img);

		switch (hdr->id) {
		case PT_ID_APUSYS_FW:
			pr_debug("PT_ID_APUSYS_FW\n");
			apusys_pmimg = img;
			apusys_pmsize = hdr->img_size;
			sec_info->up_fw_ofs = (u64)img - (u64)sec_mem_addr_va;
			sec_info->up_fw_sz = apusys_pmsize;
			pr_debug("up_fw_ofs = 0x%x, up_fw_sz = 0x%x\n",
				sec_info->up_fw_ofs, sec_info->up_fw_sz);
			break;
		case PT_ID_APUSYS_XFILE:
			pr_debug("PT_ID_APUSYS_XFILE\n");
			apusys_ximg = img;
			apusys_xsize = hdr->img_size;
			sec_info->up_xfile_ofs = (u64)hdr - (u64)sec_mem_addr_va;
			sec_info->up_xfile_sz = hdr->hdr_size + apusys_xsize;
			pr_debug("up_xfile_ofs = 0x%x, up_xfile_sz = 0x%x\n",
				sec_info->up_xfile_ofs, sec_info->up_xfile_sz);
			break;
		case PT_ID_MDLA_FW_BOOT:
			pr_debug("PT_ID_MDLA_FW_BOOT\n");
			sec_info->mdla_fw_boot_ofs = (u64)img - (u64)sec_mem_addr_va;
			sec_info->mdla_fw_boot_sz = hdr->img_size;
			pr_debug("mdla_fw_boot_ofs = 0x%x, mdla_fw_boot_sz = 0x%x\n",
				sec_info->mdla_fw_boot_ofs,
				sec_info->mdla_fw_boot_sz);
			break;
		case PT_ID_MDLA_FW_MAIN:
			pr_debug("PT_ID_MDLA_FW_MAIN\n");
			sec_info->mdla_fw_main_ofs = (u64)img - (u64)sec_mem_addr_va;
			sec_info->mdla_fw_main_sz = hdr->img_size;
			pr_debug("mdla_fw_main_ofs = 0x%x, mdla_fw_main_sz = 0x%x\n",
				sec_info->mdla_fw_main_ofs,
				sec_info->mdla_fw_main_sz);
			break;
		case PT_ID_MDLA_XFILE:
			pr_debug("PT_ID_MDLA_XFILE\n");
			sec_info->mdla_xfile_ofs = (u64)hdr - (u64)sec_mem_addr_va;
			sec_info->mdla_xfile_sz = hdr->hdr_size + hdr->img_size;
			pr_debug("mdla_xfile_ofs = 0x%x, mdla_xfile_sz = 0x%x\n",
				sec_info->mdla_xfile_ofs,
				sec_info->mdla_xfile_sz);
			break;
		case PT_ID_MVPU_FW:
			pr_debug("PT_ID_MVPU_FW\n");
			sec_info->mvpu_fw_ofs = (u64)img - (u64)sec_mem_addr_va;
			sec_info->mvpu_fw_sz = hdr->img_size;
			pr_debug("mvpu_fw_ofs = 0x%x, mvpu_fw_sz = 0x%x\n",
				sec_info->mvpu_fw_ofs, sec_info->mvpu_fw_sz);
			break;
		case PT_ID_MVPU_XFILE:
			pr_debug("PT_ID_MVPU_XFILE\n");
			sec_info->mvpu_xfile_ofs = (u64)hdr - (u64)sec_mem_addr_va;
			sec_info->mvpu_xfile_sz = hdr->hdr_size + hdr->img_size;
			pr_debug("mvpu_xfile_ofs = 0x%x, mvpu_xfile_sz = 0x%x\n",
				sec_info->mvpu_xfile_ofs,
				sec_info->mvpu_xfile_sz);
			break;
		case PT_ID_MVPU_SEC_FW:
			pr_debug("PT_ID_MVPU_SEC_FW\n");
			sec_info->mvpu_sec_fw_ofs = (u64)img - (u64)sec_mem_addr_va;
			sec_info->mvpu_sec_fw_sz = hdr->img_size;
			pr_debug("mvpu_sec_fw_ofs = 0x%x, mvpu_sec_fw_sz = 0x%x\n",
				sec_info->mvpu_sec_fw_ofs,
				sec_info->mvpu_sec_fw_sz);
			break;
		case PT_ID_MVPU_SEC_XFILE:
			pr_debug("PT_ID_MVPU_SEC_XFILE\n");
			sec_info->mvpu_sec_xfile_ofs = (u64)hdr - (u64)sec_mem_addr_va;
			sec_info->mvpu_sec_xfile_sz = hdr->hdr_size + hdr->img_size;
			pr_debug("mvpu_sec_xfile_ofs = 0x%x, mvpu_sec_xfile_sz = 0x%x\n",
				sec_info->mvpu_sec_xfile_ofs,
				sec_info->mvpu_sec_xfile_sz);
			break;
		default:
			pr_err("Warning: Ignore unknown APUSYS image_%d\n", hdr->id);
			break;
		}

		pr_info("hdr->img_size = 0x%x, ROUNDUP(hdr->img_size, hdr->align) = 0x%x\n",
			hdr->img_size, ROUNDUP(hdr->img_size, hdr->align));
		img += ROUNDUP(hdr->img_size, hdr->align);
		hdr = (struct ptimg_hdr_t *)img;
	}

	if (!apusys_pmimg || !apusys_ximg) {
		pr_err("APUSYS partition missing - PM:0x%llx, XM:0x%llx (@0x%llx)\n",
			(u64)apusys_pmimg, (u64)apusys_ximg, (u64)tmp_addr);
		return -ENOENT;
	}

	pr_debug("%s APUSYS part load finished: PM:0x%llx(up_fw_ofs = 0x%x), XM:0x%llx(up_xfile_ofs = 0x%x)\n",
		__func__, (u64)apusys_pmimg, sec_info->up_fw_ofs,
		(u64)apusys_ximg, sec_info->up_xfile_ofs);

	return 0;
}

static int mtk_apusys_load_image(const char *part_name, struct mtk_apu *apu)
{
	int ret = 0;

	ret = request_firmware(&(apu->fw), part_name, apu->dev);
	if (ret < 0) {
		pr_info("%s: apu_fw fail: %d\n", __func__, ret);
		return -ENOENT;
	}
	pr_info("%s: apu_fw request_firmware %s success\n", __func__, part_name);

	return ret;
}

static int mtk_apusys_rv_fill_sec_info(struct mtk_apu_plat_config *config,
				       uint64_t apusys_part_size,
				       struct apusys_secure_info_t *sec_info)
{
	size_t tmp_ofs = 0;
	uint64_t coredump_buf_sz = 0, sec_mem_sz = 0;

	sec_info->up_code_buf_ofs = 0;
	if (config->up_code_buf_sz < 0)
		goto out;
	sec_info->up_code_buf_sz = config->up_code_buf_sz;
	tmp_ofs = sec_info->up_code_buf_ofs + sec_info->up_code_buf_sz;
	pr_info("%s: up_code_buf_sz is 0x%x\n", __func__, sec_info->up_code_buf_sz);

	sec_info->up_coredump_ofs = apusys_part_size - (0x200) + tmp_ofs;
	if (config->up_coredump_buf_sz < 0)
		goto out;
	sec_info->up_coredump_sz = config->up_coredump_buf_sz;
	tmp_ofs = sec_info->up_coredump_ofs + sec_info->up_coredump_sz;
	pr_info("%s: up_coredump_ofs is 0x%x, up_coredump_sz is 0x%x\n",
		__func__, sec_info->up_coredump_ofs, sec_info->up_coredump_sz);

	sec_info->mdla_coredump_ofs = tmp_ofs;
	if (config->mdla_coredump_buf_sz < 0)
		goto out;
	sec_info->mdla_coredump_sz = config->mdla_coredump_buf_sz;
	tmp_ofs = sec_info->mdla_coredump_ofs + sec_info->mdla_coredump_sz;
	pr_info("%s: mdla_coredump_ofs is 0x%x, mdla_coredump_sz is 0x%x\n",
		__func__, sec_info->mdla_coredump_ofs, sec_info->mdla_coredump_sz);

	sec_info->mvpu_coredump_ofs = tmp_ofs;
	if (config->mvpu_coredump_buf_sz < 0)
		goto out;
	sec_info->mvpu_coredump_sz = config->mvpu_coredump_buf_sz;
	tmp_ofs = sec_info->mvpu_coredump_ofs + sec_info->mvpu_coredump_sz;
	pr_info("%s: mvpu_coredump_ofs is 0x%x, mvpu_coredump_sz is 0x%x\n",
		__func__, sec_info->mvpu_coredump_ofs, sec_info->mvpu_coredump_sz);

	sec_info->mvpu_sec_coredump_ofs = tmp_ofs;
	if (config->mvpu_sec_coredump_buf_sz < 0)
		goto out;
	sec_info->mvpu_sec_coredump_sz = config->mvpu_sec_coredump_buf_sz;
	pr_info("%s: mvpu_sec_coredump_ofs is 0x%x, mvpu_sec_coredump_sz is 0x%x\n",
		__func__, sec_info->mvpu_sec_coredump_ofs, sec_info->mvpu_sec_coredump_sz);

	coredump_buf_sz = sec_info->up_coredump_sz + sec_info->mdla_coredump_sz +
			  sec_info->mvpu_coredump_sz + sec_info->mvpu_sec_coredump_sz;

	sec_mem_sz = ROUNDUP(apusys_part_size - (0x200) +
			     sec_info->up_code_buf_sz + coredump_buf_sz,
			     APUSYS_MEM_IOVA_ALIGN);

	sec_info->total_sz = sec_mem_sz;

	return 0;
out:
	return -EINVAL;
}

int platform_load_apusys_rv(struct mtk_apu *apu, struct platform_device *pdev)
{
	int ret = 0;
	u64 resv_mem_pa, sec_mem_addr_pa;
	void *resv_mem_va, *sec_mem_addr_va;
#if IMAGE_VERIFICATION_READY
	static const char part_name[16] = "apusys.sig.img";
#else
	static const char part_name[16] = "apusys.img";
#endif
	struct apusys_secure_info_t *sec_info = NULL;
	off_t sec_mem_size = 0;
	off_t apusys_part_size = 0;
	struct device_node *data_np;
	struct resource r;
	struct mtk_apu_plat_config config = apu->platdata->config;

	pr_info("%s: enter\n", __func__);

	/* allocate sec_info memory */
	sec_info = (struct apusys_secure_info_t *) kzalloc(sizeof(struct apusys_secure_info_t),
							   GFP_KERNEL);
	if (!sec_info)
		return -ENOMEM;

	memset((void *) sec_info, 0x0, sizeof(struct apusys_secure_info_t));
	pr_info("%s: kzalloc sec_info success\n", __func__);

	/* get reserved memory */
	data_np = of_parse_phandle(pdev->dev.of_node, "memory-region", 0);
	if (!data_np) {
		pr_err("No %s specified\n", "apu-reserve-memory");
		goto err_apusys_rv_get_buf_sz;
	}

	ret = of_address_to_resource(data_np, 0, &r);
	if (ret) {
		pr_err("No memory address assigned to the region with error %d\n",
			ret);
		goto err_apusys_rv_get_buf_sz;
	}

	resv_mem_pa = r.start;
	resv_mem_va = memremap(r.start, resource_size(&r), MEMREMAP_WB);
	pr_info("Allocated reserved memory, vaddr: 0x%llx, paddr: 0x%llx, size:0x%llx\n",
		(u64)resv_mem_va, resv_mem_pa, resource_size(&r));
	memset(resv_mem_va, 0, resource_size(&r));

	/* load image */
	ret = mtk_apusys_load_image(part_name, apu);
	if (ret != 0) {
		pr_err("%s: request_firmware fail(%d)\n", __func__, ret);
		goto err_load_partition;
	}

	apusys_part_size = apu->fw->size; //load from apu.image
	if (apusys_part_size < 0)
		goto err_apusys_rv_get_buf_sz;
	pr_info("%s: apusys_part_size is 0x%lx\n", __func__, apusys_part_size);

	sec_mem_addr_pa = resv_mem_pa;
	sec_mem_addr_va = resv_mem_va;

	/* fill in dts property sec_info */
	ret = mtk_apusys_rv_fill_sec_info(&config, apu->fw->size, sec_info);
	if (ret) {
		pr_info("%s: mtk_apusys_rv_fill_sec_info failed(%d)\n", __func__, ret);
		goto err_apusys_fill_sec_info;
	}

	/* load apusys FWs to rv_secure mem */
	ret = mtk_apusys_rv_load_fw(sec_info, sec_mem_addr_va, apu);
	if (ret) {
		pr_err("%s: mtk_apusys_rv_load_fw fail(%d)\n", __func__, ret);
		goto err_load_partition;
	}

	/* copy uP firmware to code buffer */
	memcpy((void *)(sec_mem_addr_va + sec_info->up_code_buf_ofs),
	       (void *)(sec_mem_addr_va + sec_info->up_fw_ofs),
	       sec_info->up_fw_sz);

	/* initialize apusys sec_info */
	memcpy((void *)(sec_info->up_code_buf_ofs + sec_info->up_code_buf_sz + sec_mem_addr_va),
	       (void *)sec_info,
	       sizeof(*sec_info));

	/* calc apu aee coredump mem info */
	sec_mem_size = sec_info->total_sz;

	if (config.regdump_buf_sz < 0)
		goto err_apusys_rv_get_regdump_buf_sz;
	pr_info("%s: regdump_buf_sz is 0x%llx\n", __func__, config.regdump_buf_sz);

	/* set memory addr,size to mtk_apu */
	apu->apusys_sec_mem_start = (unsigned int)sec_mem_addr_pa;
	apu->apusys_sec_mem_size = (unsigned int)sec_mem_size;
	apu->apu_sec_mem_base = sec_mem_addr_va;
	pr_info("%s: apu_apusys-rv_secure: start = 0x%llx, size = 0x%llx\n",
		__func__, apu->apusys_sec_mem_start, apu->apusys_sec_mem_size);

	kfree(sec_info);

	return ret;

err_apusys_rv_get_regdump_buf_sz:
err_load_partition:
err_apusys_fill_sec_info:
	release_firmware(apu->fw);

err_apusys_rv_get_buf_sz:
	kfree(sec_info);

	return ret;
}
