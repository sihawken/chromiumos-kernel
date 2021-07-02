// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/dma-mapping.h>
#include <apu.h>
#include <apu_excep.h>

int apu_coredump_init(struct mtk_apu *apu)
{
	int ret = 0;

	/* non-cached? */
	apu->coredump_buf = dma_alloc_coherent(
		apu->dev, COREDUMP_SIZE,
			&apu->coredump_da, GFP_KERNEL);
	if (apu->coredump_buf == NULL || apu->coredump_da == 0) {
		pr_err("%s: dma_alloc_coherent fail\n", __func__);
		return -ENOMEM;
	}

	memset(apu->coredump_buf, 0, COREDUMP_SIZE);

	apu_setup_dump(apu, apu->coredump_da);

	return ret;
}

void apu_coredump_remove(struct mtk_apu *apu)
{
	dma_free_coherent(
		apu->dev, COREDUMP_SIZE, apu->coredump_buf, apu->coredump_da);
}
