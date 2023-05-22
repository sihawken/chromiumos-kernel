// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/remoteproc/mediatek_apusys/mtk_apu.h>
#include <linux/soc/mediatek/mtk_apu_hw_logger.h>

int apu_debug_init(struct mtk_apu *apu)
{
	int ret = 0;

	/* do nothing if not probed */
	if (apu_hw_logger_ipi_init(apu))
		return -EPROBE_DEFER;

	ret = apu_ipi_register(apu, APU_IPI_LOG_LEVEL,
			apu_hw_log_level_ipi_handler, NULL);
	if (ret)
		pr_info("%s: Fail in hw_log_level_ipi_init\n", __func__);

	return 0;
}

void apu_debug_remove(struct mtk_apu *apu)
{
	apu_ipi_unregister(apu, APU_IPI_LOG_LEVEL);
}
