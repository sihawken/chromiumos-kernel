/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#ifndef __HW_LOGGER_H__
#define __HW_LOGGER_H__

#include <linux/remoteproc/mediatek_apusys/mtk_apu.h>
#include <linux/remoteproc/mediatek_apusys/mtk_apu_config.h>

#define APU_LOGTOP_BASE      (apu_logtop)
#define APU_LOGTOP_CON       (APU_LOGTOP_BASE + 0x0)
#define APU_LOG_BUF_ST_ADDR  (APU_LOGTOP_BASE + 0x74)
#define APU_LOG_BUF_T_SIZE   (APU_LOGTOP_BASE + 0x78)
#define APU_LOG_BUF_W_PTR    (APU_LOGTOP_BASE + 0x80)

#define APU_LOGTOP_CON_FLAG_ADDR             (APU_LOGTOP_CON)
#define APU_LOGTOP_CON_FLAG_SHIFT            (8)
#define APU_LOGTOP_CON_FLAG_MASK             (0xF << \
					     APU_LOGTOP_CON_FLAG_SHIFT)

/* bit[11:8] */
#define LBC_FULL_FLAG (0x1 << 0)
#define LBC_ERR_FLAG  (0x1 << 1)
#define OVWRITE_FLAG  (0x1 << 2)
#define LOCKBUS_FLAG  (0x1 << 3)

#define APU_LOGTOP_CON_ST_ADDR_HI_ADDR       (APU_LOGTOP_CON)
#define APU_LOGTOP_CON_ST_ADDR_HI_SHIFT      (4)
#define APU_LOGTOP_CON_ST_ADDR_HI_MASK       (0x3 << \
	APU_LOGTOP_CON_ST_ADDR_HI_SHIFT)

#define GET_MASK_BITS(x) ((ioread32(x##_ADDR) & x##_MASK) >> x##_SHIFT)

#define SET_MASK_BITS(x, y) iowrite32(((ioread32(y##_ADDR) & ~y##_MASK) | \
				     (((x) << y##_SHIFT) & y##_MASK)), y##_ADDR)

#define HWLOG_LINE_MAX_LENS 128

#define APUSYS_HWLOGR_DIR      "apusys_logger"
#define HWLOGR_LOG_SIZE        (1024 * 1024)
#define LOCAL_LOG_SIZE         (1024 * 1024)

/* #define hw_logger_DEBUG */
int apu_hw_logger_config_init(struct mtk_apu *apu);
int apu_hw_logger_deep_idle_enter_pre(void);
int apu_hw_logger_deep_idle_enter_post(void);
int apu_hw_logger_deep_idle_leave(void);
void apu_hw_log_level_ipi_handler(void *data, unsigned int len, void *priv);

#endif /* __HW_LOGGER_H__ */
