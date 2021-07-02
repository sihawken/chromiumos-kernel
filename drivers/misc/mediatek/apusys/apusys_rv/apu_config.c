// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/of_device.h>
#include <linux/dma-mapping.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/sched/clock.h>
#include <apu.h>

#include "apu_config.h"
#include "sw_logger.h"

void apu_config_user_ptr_init(const struct mtk_apu *apu)
{
	struct config_v1 *config;
	struct config_v1_entry_table *entry_table;

	if (!apu || !apu->conf_buf) {
		pr_info("%s: error\n", __func__);
		return;
	}

	config = apu->conf_buf;

	config->header_magic = 0xc0de0101;
	config->header_rev = 0x1;
	config->entry_offset = offsetof(struct config_v1, entry_tbl);
	config->config_size = sizeof(struct config_v1);

	entry_table = (struct config_v1_entry_table *)((void *)config +
		config->entry_offset);

	entry_table->user_entry[0] = offsetof(struct config_v1, user0_data);
	entry_table->user_entry[1] = offsetof(struct config_v1, user1_data);
	entry_table->user_entry[2] = offsetof(struct config_v1, user2_data);
	entry_table->user_entry[3] = offsetof(struct config_v1, user3_data);
	entry_table->user_entry[4] = offsetof(struct config_v1, user4_data);
}

int apu_config_setup(struct mtk_apu *apu)
{
	int ret;

	apu->conf_buf = dma_alloc_coherent(apu->dev, CONFIG_SIZE,
					&apu->conf_da, GFP_KERNEL);

	if (apu->conf_buf == NULL || apu->conf_da == 0) {
		pr_err("%s: dma_alloc_coherent fail\n", __func__);
		return -ENOMEM;
	}

	memset(apu->conf_buf, 0, CONFIG_SIZE);

	apu_config_user_ptr_init(apu);

	/* Set config addr in mbox */
	iowrite32((u32)apu->conf_da, apu->apu_mbox + 0x48);

	apu->conf_buf->time_offset = sched_clock();

	ret = apu_ipi_config_init(apu);
	if (ret) {
		dev_err(apu->dev, "apu ipi config init failed\n");
		goto out;
	}

	#if 0
	ret = vpu_set_init_info(apu);
	if (ret) {
		dev_err(apu->dev, "apu vpu config init failed\n");
		goto out;
	}
	#endif

	ret = sw_logger_config_init(apu);
	if (ret) {
		dev_err(apu->dev, "sw logger config init failed\n");
		goto out;
	}

	pr_info("%s: apu->conf_buf = 0x%llx, apu->conf_da = 0x%llx\n",
		__func__, apu->conf_buf, apu->conf_da);

	return 0;

out:
	return ret;
}

void apu_config_remove(struct mtk_apu *apu)
{
	apu_ipi_config_remove(apu);

	dma_free_coherent(apu->dev, CONFIG_SIZE,
		apu->conf_buf, apu->conf_da);
}
