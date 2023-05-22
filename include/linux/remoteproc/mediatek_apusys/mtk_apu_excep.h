/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#ifndef MTK_APU_EXCEP_H
#define MTK_APU_EXCEP_H

int apu_excep_init(struct platform_device *pdev, struct mtk_apu *apu);
void apu_excep_remove(struct platform_device *pdev, struct mtk_apu *apu);

#endif /* MTK_APU_EXCEP_H */
