// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2020 MediaTek Inc.
 */

#include <linux/spinlock.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>

#include "mtk_vcp_reg.h"
#include "mtk_vcp_rproc.h"

static inline void vcp_wdt_clear(uint32_t coreid)
{
	coreid == VCP_ID ? writel(B_WDT_IRQ, R_CORE0_WDT_IRQ) :
			   writel(B_WDT_IRQ, R_CORE1_WDT_IRQ);
}

/*
 * handler for wdt irq for vcp
 */
static void vcp_A_wdt_handler(struct tasklet_struct *t)
{
	unsigned int reg0;
	unsigned int reg1;

	reg0 = readl(R_CORE0_WDT_IRQ);
	reg1 = vcpcfg.core_nums > VCP_ID ? readl(R_CORE1_WDT_IRQ) : false;

	if (reg0)
		vcp_wdt_clear(VCP_ID);
	if (reg1)
		vcp_wdt_clear(MMUP_ID);

	enable_irq(t->data);
}
DECLARE_TASKLET(vcp_A_irq0_tasklet, vcp_A_wdt_handler);

/*
 * dispatch vcp irq
 * reset vcp and generate exception if needed
 * @param irq:      irq id
 * @param dev_id:   should be NULL
 */
irqreturn_t vcp_A_irq_handler(int irq, void *dev_id)
{
	disable_irq_nosync(irq);
	tasklet_schedule(&vcp_A_irq0_tasklet);

	return IRQ_HANDLED;
}

void vcp_wdt_irq_init(struct mtk_vcp_device *vcp)
{
	int ret;

	vcp->vcp_cluster->wdt_irq = platform_get_irq_byname(vcp->pdev, "wdt");
	if (vcp->vcp_cluster->wdt_irq < 0)
		dev_info(vcp->dev, "wdt irq not exist\n");
	else {
		ret = request_irq(vcp->vcp_cluster->wdt_irq, vcp_A_irq_handler,
				  IRQF_TRIGGER_NONE, "VCP wdt", NULL);
		if (ret < 0)
			dev_err(vcp->dev, "wdt require fail %d %d\n",
				vcp->vcp_cluster->wdt_irq, ret);
		else {
			vcp_A_irq0_tasklet.data = vcp->vcp_cluster->wdt_irq;
			ret = enable_irq_wake(vcp->vcp_cluster->wdt_irq);
			if (ret < 0)
				dev_err(vcp->dev, "wdt wake fail:%d,%d\n",
					vcp->vcp_cluster->wdt_irq, ret);
		}
	}
}
