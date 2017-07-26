/*
 * Rockchip driver for CIF ISP 1.0
 * (Based on Intel driver for sofiaxxx)
 *
 * Copyright (C) 2015 Intel Mobile Communications GmbH
 * Copyright (C) 2017 Fuzhou Rockchip Electronics Co., Ltd.
 *
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef _RKISP1_PLTFRM_H
#define _RKISP1_PLTFRM_H

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/wait.h>
#include <linux/platform_data/rk_isp10_platform.h>

struct rkisp1_csi_config;
struct rkisp1_device;
enum rkisp1_pinctrl_state;
enum rkisp1_inp;
enum rkisp1_pm_state;

extern spinlock_t iowrite32_verify_lock;

#define cif_iowrite32OR(d, a)	iowrite32((ioread32(a) | (u32)(d)), a);
#define cif_iowrite32AND(d, a)	iowrite32((ioread32(a) & (u32)(d)), a);

/* BUG: Register write seems to fail sometimes w/o read before write. */
#define cif_iowrite32_verify(d, a, mask) \
	{ \
		unsigned int i = 0; \
		unsigned long flags = 0; \
		spin_lock_irqsave(&iowrite32_verify_lock, flags); \
		do { \
			iowrite32(d, a); \
			udelay(1); \
			if (i++ == 50) { \
				pr_err("Error in writing %x@0x%p, read %x\n", \
					(d) & (mask), a, ioread32(a)); \
					WARN_ON(1); \
			} \
		} while ((ioread32(a) & mask) != ((d) & mask)); \
		spin_unlock_irqrestore(&iowrite32_verify_lock, flags);\
	}
#define cif_iowrite32OR_verify(d, a, mask) \
	cif_iowrite32_verify((u32)(d) | ioread32(a), a, mask)
#define cif_iowrite32AND_verify(d, a, mask) \
	cif_iowrite32_verify((u32)(d) & ioread32(a), a, mask)

#define cif_isp10_pltfrm_event_init(_dev, _event) \
	init_waitqueue_head(_event)

#define cif_isp10_pltfrm_event_clear(_dev, _event)

#define cif_isp10_pltfrm_event_signal(_dev, _event) \
	wake_up_interruptible(_event)

#define cif_isp10_pltfrm_event_wait_timeout( \
	_dev, _event, _condition, _timeout_us) \
	wait_event_interruptible_timeout( \
		*(_event), _condition, ((_timeout_us) * HZ) / 1000000)

int cif_isp10_pltfrm_dev_init(struct rkisp1_device *cif_isp_dev,
			      struct device **dev,
			      void __iomem ** reg_base_addr);

int cif_isp10_pltfrm_pm_set_state(struct device *dev,
				  enum rkisp1_pm_state state);

int cif_isp10_pltfrm_pinctrl_set_state(struct device *dev,
				       enum rkisp1_pinctrl_state pinctrl_state);

int cif_isp10_pltfrm_irq_register_isr(struct device *dev,
				      unsigned int mis,
				      int (*isr) (unsigned int mis,
						  void *cntxt), void *cntxt);

int cif_isp10_pltfrm_soc_init(struct rkisp1_device *cif_isp10_dev);

#endif /* _RKISP1_PLTFRM_H */
