/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Yunfei Dong <yunfei.dong@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/platform_data/mtk_scp.h>
#include <linux/remoteproc.h>

#include "mtk_vcodec_ipi_msg.h"
#include "mtk_vpu.h"


int mtk_vcodec_load_firmware(struct platform_device *pdev,
	void *rproc, int flags)
{
	int ret = 0;
	struct rproc *vcodec_rproc;

	if (flags)
		ret = vpu_load_firmware(pdev);
	else {
		vcodec_rproc = (struct rproc *)rproc;
		ret = rproc_boot(vcodec_rproc);
	}

	return ret;
}

unsigned int mtk_get_vdec_hw_capa(struct platform_device *pdev, int flags)
{
	unsigned int dec_capability = 0;

	if (flags)
		dec_capability = vpu_get_vdec_hw_capa(pdev);
	else
		dec_capability = scp_get_vdec_hw_capa(pdev);

	return dec_capability;
}

unsigned int mtk_get_venc_hw_capa(struct platform_device *pdev, int flags)
{
	unsigned int enc_capability = 0;

	if (flags)
		enc_capability = vpu_get_venc_hw_capa(pdev);
	else
		enc_capability = scp_get_venc_hw_capa(pdev);

	return enc_capability;
}

void *mtk_vcodec_mapping_dm_addr(struct platform_device *pdev,
	u32 dtcm_dmem_addr, int flags)
{
	if (flags)
		return vpu_mapping_dm_addr(pdev, dtcm_dmem_addr);
	else
		return scp_mapping_dm_addr(pdev, dtcm_dmem_addr);
}

int mtk_vcodec_ipi_register(struct platform_device *pdev,
	int id, mtk_vcodec_ipi_handler handler,
	const char *name, int flags)
{
	int err = 0;

	if (flags)
		err = vpu_ipi_register(pdev, id, handler, name, NULL);
	else
		err = scp_ipi_register(pdev, id, handler, name, NULL);

	return err;
}

int mtk_vcodec_ipi_send(struct platform_device *pdev,
	int id, void *buf,	unsigned int len,
	unsigned int wait, int flags)
{
	int err = 0;

	if (flags)
		err = vpu_ipi_send(pdev, id, buf, len);
	else
		err = scp_ipi_send(pdev, id, buf, len, wait);

	return err;
}

struct platform_device *mtk_vcodec_get_plat_device(
	struct platform_device *pdev, int flags)
{
	if (flags)
		return vpu_get_plat_device(pdev);
	else
		return scp_get_plat_device(pdev);
}

