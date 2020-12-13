// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/of_irq.h>
#include <linux/interrupt.h>
#include <linux/workqueue.h>
#include <linux/iommu.h>
#include <linux/delay.h>
//#include <aee.h>
#include <apu.h>
#include <apu_excep.h>

#include "apu_config.h"

struct apu_coredump_work_struct {
	struct mtk_apu *apu;
	struct work_struct work;
};

static struct apu_coredump_work_struct apu_coredump_work;

static void apu_do_tcmdump(struct mtk_apu *apu)
{
	struct apu_coredump *coredump =
		(struct apu_coredump *) apu->coredump_buf;

	memcpy(coredump->tcmdump, (char *) apu->md32_tcm, TCM_SIZE);
}

static void apu_do_ramdump(struct mtk_apu *apu)
{
	struct apu_coredump *coredump =
		(struct apu_coredump *) apu->coredump_buf;

	/* first 128kB is only for bootstrap */
	memcpy(coredump->ramdump,
		(char *) apu->code_buf + DRAM_DUMP_OFFSET, DRAM_DUMP_SIZE);
}

static void dbg_apb_dw(struct mtk_apu *apu, uint32_t dbg_reg, uint32_t val)
{
	iowrite32(dbg_reg, apu->md32_debug_apb + DBG_INSTR);
	iowrite32(0x1, apu->md32_debug_apb + DBG_INSTR_WR);
	iowrite32(val, apu->md32_debug_apb + DBG_WDATA);
	iowrite32(0x1, apu->md32_debug_apb + DBG_WDATA_WR);
}

static void dbg_apb_iw(struct mtk_apu *apu, uint32_t dbg_cmd)
{
	iowrite32(dbg_cmd, apu->md32_debug_apb + DBG_INSTR);
	iowrite32(0x1, apu->md32_debug_apb + DBG_INSTR_WR);
}

static uint32_t dbg_apb_dr(struct mtk_apu *apu, uint32_t dbg_reg)
{
	uint32_t ret;

	iowrite32(dbg_reg, apu->md32_debug_apb + DBG_INSTR);
	iowrite32(0x1, apu->md32_debug_apb + DBG_INSTR_WR);
	ret = ioread32(apu->md32_debug_apb + DBG_RDATA);

	return ret;
}

/* todo: move all debug apb/hw reg access related functions to atf */
static void apu_coredump_work_func(struct work_struct *p_work)
{
	int i, j;
	struct apu_coredump_work_struct *apu_coredump_work =
		container_of(p_work, struct apu_coredump_work_struct, work);
	struct mtk_apu *apu = apu_coredump_work->apu;
	struct apu_coredump *coredump =
		(struct apu_coredump *) apu->coredump_buf;
	uint32_t pc, lr, sp;
	uint32_t reg_dump[REG_SIZE/4];
	uint32_t tbuf_dump[TBUF_SIZE/4];
	uint32_t tbuf_cur_ptr;
	uint32_t status, data, timeout;
	uint32_t val;
	uint32_t *ptr;

	/* bypass AP coredump flow if wdt timeout
	 * is triggered by uP exception
	 */
	if (apu->conf_buf->ramdump_type == 0x1) {
		//apusys_rv_aee_warn("APUSYS_RV", "APUSYS_RV EXCEPTION");
		return;
	}

	apu_do_tcmdump(apu);
	apu_do_ramdump(apu);

	pc = ioread32(apu->md32_sysctrl + MON_PC);
	lr = ioread32(apu->md32_sysctrl + MON_LR);
	sp = ioread32(apu->md32_sysctrl + MON_SP);
	reg_dump[1] = lr;
	reg_dump[2] = sp;
	reg_dump[33] = pc;
	reg_dump[34] = sp;
	memcpy(coredump->regdump, reg_dump, sizeof(reg_dump));

	tbuf_cur_ptr = (ioread32(apu->md32_sysctrl + MD32_STATUS) >> 16 & 0x7);
	for (i = 0; i < 8; i++) {
		iowrite32(tbuf_cur_ptr, apu->md32_sysctrl + TBUF_DBG_SEL);
		if (tbuf_cur_ptr > 0)
			tbuf_cur_ptr--;
		else
			tbuf_cur_ptr = 7;
		for (j = 0; j < 4; j++) {
			tbuf_dump[i*4 + j] =
				ioread32(apu->md32_sysctrl +
					TBUF_DBG_DAT3 - j*4);
		}
	}
	memcpy(coredump->tbufdump, tbuf_dump, sizeof(tbuf_dump));

	/* set DBG_EN */
	iowrite32(0x1, apu->md32_debug_apb + DBG_EN);
	/* set DBG MODE */
	iowrite32(0x0, apu->md32_debug_apb + DBG_MODE);
	/* ATTACH */
	dbg_apb_iw(apu, DBG_ATTACH_INSTR);
	/* REQUEST */
	dbg_apb_iw(apu, DBG_REQUEST_INSTR);
	/* Read DBG STATUS Register */
	status = dbg_apb_dr(apu, DBG_STATUS_REG_INSTR);

	timeout = 0;
	/* Check if RV33 go into DEBUG mode */
	while ((status & 0x1) != 0x1) {
		udelay(10);
		/* Read DBG STATUS Register */
		status = dbg_apb_dr(apu, DBG_STATUS_REG_INSTR);
		if (timeout++ > 100000) {
			pr_err("%s: timeout(status = 0x%x)\n",
				__func__, status);
			break;
		}
	}

	if ((status & 0x1) == 0x1) {
		/* Read GPRs */
		for (i = 0; i < 32; i++) {
			val = 0x7DF01073 | ((uint32_t) i << 15);
			dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, val);
			dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
			reg_dump[i] = dbg_apb_dr(apu, DBG_DATA_REG_INSTR);
		}
		/* Read mstatus csr */
		dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, 0x30002473);
		dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
		dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, 0x7DF41073);
		dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
		reg_dump[32] = dbg_apb_dr(apu, DBG_DATA_REG_INSTR);

		/* Read mscratch csr */
		dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, 0x34002473);
		dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
		dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, 0x7DF41073);
		dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
		reg_dump[35] = dbg_apb_dr(apu, DBG_DATA_REG_INSTR);

		/* Read mepc csr */
		dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, 0x34102473);
		dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
		dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, 0x7DF41073);
		dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
		reg_dump[36] = dbg_apb_dr(apu, DBG_DATA_REG_INSTR);

		memcpy(coredump->regdump, reg_dump, sizeof(reg_dump));
	}

	if ((status & 0x1) == 0x1) { /* Read Cache Data */
		dbg_apb_dw(apu, DBG_ADDR_REG_INSTR, DRAM_DUMP_OFFSET);
		ptr = (uint32_t *) coredump->ramdump;
		/* read one word per loop */
		for (i = 0; i < DRAM_DUMP_SIZE/4; i++) {
			dbg_apb_iw(apu, DBG_READ_DM);
			data = dbg_apb_dr(apu, DBG_DATA_REG_INSTR);
			ptr[i] = data;
		}
	}

	dsb(SY); /* may take lot of time */

	/* todo: add aee flow */
	//apusys_rv_aee_warn("APUSYS_RV", "APUSYS_RV TIMEOUT");
}

static irqreturn_t apu_wdt_isr(int irq, void *private_data)
{
	struct mtk_apu *apu = (struct mtk_apu *) private_data;

	/* freeze md32 by turn off cg */
	iowrite32(ioread32(apu->md32_sysctrl) &
		(~(0x1U << 11)), apu->md32_sysctrl);
	/* disable apu wdt */
	iowrite32(ioread32(apu->apu_wdt + 4) &
		(~(0x1U << 31)), apu->apu_wdt + 4);
	/* clear wdt interrupt */
	iowrite32(0x1, apu->apu_wdt);

	disable_irq_nosync(apu->wdt_irq_number);
	pr_info("%s: disable wdt_irq(%d)\n", __func__,
		apu->wdt_irq_number);

	pr_err("%s\n", __func__);

	schedule_work(&(apu_coredump_work.work));

	return IRQ_HANDLED;
}

static int apu_wdt_irq_register(struct platform_device *pdev,
	struct mtk_apu *apu)
{
	int ret = 0;

	apu->wdt_irq_number = platform_get_irq_byname(pdev, "apu_wdt");
	pr_info("%s: wdt_irq_number = %d\n", __func__, apu->wdt_irq_number);

	ret = devm_request_irq(&pdev->dev, apu->wdt_irq_number, apu_wdt_isr,
			irq_get_trigger_type(apu->wdt_irq_number),
			"apusys_wdt", apu);
	if (ret < 0)
		pr_err("%s: devm_request_irq Failed to request irq %d: %d\n",
				__func__, apu->wdt_irq_number, ret);

	return ret;
}

int apu_excep_init(struct platform_device *pdev, struct mtk_apu *apu)
{
	int ret = 0;

	INIT_WORK(&(apu_coredump_work.work), &apu_coredump_work_func);
	apu_coredump_work.apu = apu;
	ret = apu_wdt_irq_register(pdev, apu);
	if (ret < 0)
		return ret;

	return ret;
}

void apu_excep_remove(struct platform_device *pdev, struct mtk_apu *apu)
{
	/* disable apu wdt */
	iowrite32(ioread32(apu->apu_wdt + 4) &
		(~(0x1U << 31)), apu->apu_wdt + 4);
	/* clear wdt interrupt */
	iowrite32(0x1, apu->apu_wdt);

	disable_irq(apu->wdt_irq_number);
	pr_info("%s: disable wdt_irq(%d)\n", __func__,
		apu->wdt_irq_number);

	cancel_work_sync(&(apu_coredump_work.work));
}
