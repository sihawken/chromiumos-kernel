// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <soc/mediatek/smpu.h>
#include <linux/arm-smccc.h>
#include <linux/bits.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/kthread.h>
#include <linux/platform_device.h>
#include <linux/printk.h>
#include <linux/slab.h>
#include <linux/soc/mediatek/mtk_sip_svc.h>
#include <linux/ratelimit.h>
#include <linux/soc/mediatek/mtk_sip_svc.h>
#include <linux/delay.h>

#define aee_kernel_exception(module, msg...) WARN(1, msg)

static void set_regs(struct smpu_reg_info_t *reg_list, unsigned int reg_cnt,
		     void __iomem *smpu_base)
{
	unsigned int i, j;

	for (i = 0; i < reg_cnt; i++) {
		for (j = 0; j < reg_list[i].leng; j++)
			writel(reg_list[i].value,
			       smpu_base + reg_list[i].offset + 4 * j);
	}
	/*
	 * Use the memory barrier to make sure the interrupt signal is
	 * de-asserted (by programming registers) before exiting the
	 * ISR and re-enabling the interrupt.
	 */
	mb();
}
static void clear_violation(struct smpu *mpu)
{
	void __iomem *mpu_base;

	mpu_base = mpu->mpu_base;

	set_regs(mpu->clear_reg, mpu->clear_cnt, mpu_base);
}

static void mask_irq(struct smpu *mpu)
{
	void __iomem *mpu_base;

	mpu_base = mpu->mpu_base;
	set_regs(mpu->mask_reg, mpu->mask_cnt, mpu_base);
}

static void clear_kp_violation(unsigned int vio_type)
{
	struct arm_smccc_res smc_res;

	arm_smccc_smc(MTK_SIP_EMIMPU_CONTROL, MTK_EMIMPU_CLEAR_KP, vio_type, 0, 0,
		      0, 0, 0, &smc_res);
}

static bool axi_id_is_gpu(struct smpu *mpu, unsigned int axi_id)
{
	unsigned int port;
	unsigned int id;
	unsigned int i;

	port = axi_id & (BIT_MASK(3) - 1);
	id = axi_id >> 3;

	if (!mpu)
		return false;

	for (i = 0; i < mpu->bypass_axi_num; i++) {
		if (port == mpu->bypass_axi[i].port && ((id & mpu->bypass_axi[i].axi_mask)
					== mpu->bypass_axi[i].axi_value))
			return true;
	}

	return false;
}
static int bypass_info(struct smpu *mpu, unsigned int offset)
{
	unsigned int i;

	if (!mpu)
		return -ENODEV;

	for (i = 0; i < mpu->bypass_miu_reg_num; i++) {
		if (offset == mpu->bypass_miu_reg[i])
			return i;
	}
	return -EINVAL;

}

static bool aid_is_gpu_w(struct smpu *mpu, struct smpu_reg_info_t *dump)
{
	int i;
	ssize_t msg_len = 0;

	if (!mpu)
		return false;

	if (!mpu->gpu_bypass_list)
		return false;

	if (dump[mpu->gpu_bypass_list[0]].value == mpu->gpu_bypass_list[1]) {
		WARN(1, "[SMPU] gpu write violation occurs\n");
		for (i = 0; i < mpu->dump_cnt; i++) {
			if (msg_len < MAX_GPU_VIO_LEN)
				msg_len += scnprintf(mpu->vio_msg_gpu + msg_len, MAX_GPU_VIO_LEN - msg_len,
					"[%x]%x;", dump[i].offset,
					dump[i].value);
		}
		WARN(1, "%s", mpu->vio_msg_gpu);
		return true;
	}
	return false;


}

static irqreturn_t smpu_isr_vio_hook(void *dev_id, struct smpu_reg_info_t *dump, unsigned int leng)
{
	int i;
	unsigned int srinfo_r = 0, axi_id_r = 0;
	unsigned int srinfo_w = 0, axi_id_w = 0;
	bool bypass, result;
	struct smpu *mpu = (struct smpu *)dev_id;
	static DEFINE_RATELIMIT_STATE(ratelimit, 1*HZ, 3);

	for (i = 0; i < leng; i++) {
		switch (bypass_info(mpu, dump[i].offset)) {
		case WRITE_SRINFO:
			srinfo_w = dump[i].value;
			break;
		case READ_SRINFO:
			srinfo_r = dump[i].value;
			break;
		case WRITE_AXI:
			if (srinfo_w == 3)
				axi_id_w |= (dump[i].value & (BIT_MASK(20) - 1));
			break;
		case READ_AXI:
			if (srinfo_r == 3)
				axi_id_r |= (dump[i].value & (BIT_MASK(20) - 1));
			break;
		case WRITE_AXI_MSB:
			if (srinfo_w == 3) {
				axi_id_w &= (BIT_MASK(16) - 1);
				axi_id_w |= ((dump[i].value &
				(BIT_MASK(4) - 1)) << 16);
			}
			break;
		case READ_AXI_MSB:
			if (srinfo_r == 3) {
				axi_id_r &= (BIT_MASK(16) - 1);
				axi_id_r |= ((dump[i].value &
				(BIT_MASK(4) - 1)) << 16);
			}
			break;
		default:
			break;
		}

		if (srinfo_r == 3 && !axi_id_is_gpu(mpu, axi_id_r))
			bypass = true;
		else if (srinfo_w == 3 && !axi_id_is_gpu(mpu, axi_id_w))
			bypass = true;
		else
			bypass = false;

		/* bypass gpu w vio */
		 result = aid_is_gpu_w(mpu, dump);
		 bypass = bypass ||  result;

		if (bypass == true) {
			if (__ratelimit(&ratelimit)) {
				WARN(1, "srinfo_r %d, axi_id_r 0x%x\n", srinfo_r, axi_id_r);
				WARN(1, "srinfo_w %d, axi_id_w 0x%x\n", srinfo_w, axi_id_w);
			}
		}

	}
	return (bypass) ? IRQ_HANDLED : IRQ_NONE;
}

static void smpu_check_vio_reg(void *dev_id)
{
	struct smpu *mpu = (struct smpu *)dev_id;
	struct arm_smccc_res smc_res;
	unsigned int prefetch_mask = 0x200000; /* e00/e80's b[21] = 1 -> prefetch */

	/*
	 * CPU will cause WCE violation
	 */
	int by_pass_aid[3] = { 240, 241, 243 };
	int by_pass_region[10] = { 22, 28, 39, 41, 44, 45, 57, 59, 61, 62 };
	int i, j, by_pass_flag = 0;
	/* var for WCE violation end */

	if (mpu->dump_reg[7].value != 0) {
		/* type(0 start_addr, 1 end_addr) region aid_shift */
		arm_smccc_smc(MTK_SIP_EMIMPU_CONTROL, MTK_EMIMPU_READ,
			      0, mpu->dump_reg[7].value, 0, 0, 0, 0,
			      &smc_res);
		arm_smccc_smc(MTK_SIP_EMIMPU_CONTROL, MTK_EMIMPU_READ,
			      1, mpu->dump_reg[7].value, 0, 0, 0, 0,
			      &smc_res);
	}
	if (mpu->dump_reg[16].value != 0) {
		arm_smccc_smc(MTK_SIP_EMIMPU_CONTROL, MTK_EMIMPU_READ,
			      0, mpu->dump_reg[16].value, 0, 0, 0, 0,
			      &smc_res);
		arm_smccc_smc(MTK_SIP_EMIMPU_CONTROL, MTK_EMIMPU_READ,
			      1, mpu->dump_reg[16].value, 0, 0, 0, 0,
			      &smc_res);
	}

	msleep(30);

	/* by pass WCE, this will be temp patch */
	for (i = 0; i < 3; i++) {
		for (j = 0; j < 10; j++) {
			if (mpu->dump_reg[5].value == by_pass_aid[i] &&
			    mpu->dump_reg[7].value ==
				    by_pass_region[j]) {
				by_pass_flag++;
				break;
			}
		}
		if (by_pass_flag > 0)
			break;
	}
	/* add prefetch mask */
	if ((mpu->dump_reg[0].value & prefetch_mask) ||
	    (mpu->dump_reg[9].value & prefetch_mask) ||
	    (mpu->is_prefetch == true)) {
		WARN(1, "Prefetch without KERNEL_API!!\n");
	} else if (by_pass_flag > 0) {
		WARN(1, "AID == 0x%x && region = 0x%x without KERNEL_API!!\n",
			mpu->dump_reg[5].value,
			mpu->dump_reg[7].value);
	} else if (!mpu->is_bypass) {/* by pass GPU write vio */
		aee_kernel_exception("SMPU",
				     mpu->vio_msg); /* for smpu_vio case */
	}
}

static void smpu_check_vio_kp_reg(void *dev_id)
{
	struct smpu *mpu = (struct smpu *)dev_id;

	aee_kernel_exception("SMPU", mpu->vio_msg); /* for KP case */
}

static irqreturn_t smpu_violation_thread(int irq, void *dev_id)
{
	struct smpu *mpu = (struct smpu *)dev_id;

	/* check vio region addr */
	mpu->by_plat_isr_reg_hook(dev_id);

	/* for chip might need to remove the kp clear node in dts */
	clear_violation(mpu);

	mpu->is_bypass = false;
	mpu->is_vio = false;

	return IRQ_HANDLED;
}

static irqreturn_t smpu_violation(int irq, void *dev_id)
{
	struct smpu *mpu = (struct smpu *)dev_id;
	struct smpu_reg_info_t *dump_reg = mpu->dump_reg;
	void __iomem *mpu_base;
	int i, vio_dump_idx, vio_dump_pos, prefetch;
	bool violation;
	ssize_t msg_len = 0;
	unsigned int prefetch_mask = 0x200000;

	irqreturn_t irqret;
	static DEFINE_RATELIMIT_STATE(ratelimit, 1 * HZ, 3);

	violation = false;
	mpu_base = mpu->mpu_base;

	/* record dump reg */
	for (i = 0; i < mpu->dump_cnt; i++)
		dump_reg[i].value = readl(mpu_base + dump_reg[i].offset);

	/* record vioinfo */
	for (i = 0; i < mpu->vio_dump_cnt; i++) {
		vio_dump_idx = mpu->vio_reg_info[i].vio_dump_idx;
		vio_dump_pos = mpu->vio_reg_info[i].vio_dump_pos;
		if (CHECK_BIT(dump_reg[vio_dump_idx].value, vio_dump_pos)) {
			violation = true;
			mpu->is_vio = true;
		}
	}

	if (!violation) {
		if (__ratelimit(&ratelimit))
			;
		clear_violation(mpu);
		return IRQ_HANDLED;
	}

	if (violation) {
		/* smpu violation */
		if (mpu->by_plat_isr_hook) {
			irqret = mpu->by_plat_isr_hook(
				mpu, dump_reg, mpu->vio_type);

			if (irqret == IRQ_HANDLED) {
				violation = true;
				mpu->is_vio = true;
				mpu->is_bypass = true;
				goto clear_violation;
			}
		}

		if (msg_len < MTK_SMPU_MAX_CMD_LEN) {
			prefetch = (prefetch_mask & readl(mpu_base + 0xe00)) ||
			(prefetch_mask & readl(mpu_base + 0xe80));
			mpu->is_prefetch = prefetch == 1 ? true : false;
			msg_len += scnprintf(mpu->vio_msg + msg_len,
					     MTK_SMPU_MAX_CMD_LEN - msg_len,
					     "\ncpu-prefetch:%d", prefetch);
			msg_len += scnprintf(mpu->vio_msg + msg_len,
					     MTK_SMPU_MAX_CMD_LEN - msg_len,
					     "\n[SMPU]%s\n", mpu->name);
		}

		for (i = 0; i < mpu->dump_cnt; i++) {
			if (msg_len < MTK_SMPU_MAX_CMD_LEN)
				msg_len += scnprintf(
					mpu->vio_msg + msg_len,
					MTK_SMPU_MAX_CMD_LEN - msg_len,
					"[%x]%x;", dump_reg[i].offset,
					dump_reg[i].value);
		}
	}

clear_violation:
	mask_irq(mpu);
	if (mpu->by_plat_isr_kp_clr_vio_hook)
		mpu->by_plat_isr_kp_clr_vio_hook(mpu->vio_type%2);

	/* if there is violation happened, wake up the thread */
	if (violation)
		return IRQ_WAKE_THREAD;

	return IRQ_HANDLED;
}

static const unsigned int mtk_dump_reg_main[] = {
	0xe00, 0xe08, 0xe0c, 0xe10, 0xe14, 0xe18, 0xe1c, 0xe20, 0xe28,
	0xe80, 0xe88, 0xe8c, 0xe90, 0xe94, 0xe98, 0xe9c, 0xea0, 0xea8,
};

static const unsigned int mtk_clear_reg_main[] = {
	0xe00, 0xe00, 0xe80, 0xe80,
};

static const unsigned int mtk_clear_reg_value[] = {
	0x1, 0x0, 0x1, 0x0,
};

static const unsigned int mtk_clear_reg_leng[] = {
	0x1, 0x1, 0x1, 0x1,
};

static const unsigned int mtk_mask_reg_main[] = {
	0xe00, 0xe80, 0xe40, 0xec0,
};

static const unsigned int mtk_mask_reg_value[] = {
	0x2, 0x2, 0x2, 0x2,
};

static const unsigned int mtk_mask_reg_leng[] = {
	0x1, 0x1, 0x1, 0x1,
};

static const unsigned int mtk_vio_dump_idx[] = {
	0x0, 0x9,
};

static const unsigned int mtk_vio_dump_pos[] = {
	0x2, 0x2,
};

static const unsigned int mtk_bypass_miu_reg[] = {
	0xe1c, 0xe9c, 0xe28, 0xea8,
};

static const unsigned int mtk_bypass_axi_port[] = {
	0x6, 0x7,
};

static const unsigned int mtk_bypass_axi_mask[] = {
	0xff80, 0xff01,
};

static const unsigned int mtk_bypass_axi_value[] = {
	0x4000, 0x4001,
};

static const unsigned int mtk_kp_dump_reg_main[] = {
	0xc00, 0xc04, 0xc10, 0xc14,
};

static const unsigned int mtk_kp_clear_reg_main[] = {
	0x410, 0x410,
};

static const unsigned int mtk_kp_clear_reg_value[] = {
	0x1, 0x0,
};

static const unsigned int mtk_kp_clear_reg_leng[] = {
	0x1, 0x1,
};

static const unsigned int mtk_kp_mask_reg_main[] = {
	0x410, 0xe40, 0xec0,
};

static const unsigned int mtk_kp_mask_reg_value[] = {
	0x2, 0x2, 0x2,
};

static const unsigned int mtk_kp_mask_reg_leng[] = {
	0x1, 0x1, 0x1,
};

static const unsigned int mtk_kp_vio_dump_idx[] = {
	0x1, 0x3,
};

static const unsigned int mtk_kp_vio_dump_pos[] = {
	0xf, 0xf,
};

static const struct smpu_driver_reg_info_t nsmpu_driver_data = {
	.vio_type = VIO_TYPE_NSMPU,
	.dump_reg = mtk_dump_reg_main,
	.dump_len = ARRAY_SIZE(mtk_dump_reg_main),
	.clear_reg = mtk_clear_reg_main,
	.clear_value = mtk_clear_reg_value,
	.clear_leng = mtk_clear_reg_leng,
	.clear_len = ARRAY_SIZE(mtk_clear_reg_main),
	.mask_reg = mtk_mask_reg_main,
	.mask_value = mtk_mask_reg_value,
	.mask_leng = mtk_mask_reg_leng,
	.mask_len = ARRAY_SIZE(mtk_mask_reg_leng),
	.vio_dump_idx = mtk_vio_dump_idx,
	.vio_dump_pos = mtk_vio_dump_pos,
	.vio_dump_len = ARRAY_SIZE(mtk_vio_dump_idx),
	.bypass_miu_reg = mtk_bypass_miu_reg,
	.bypass_miu_len = ARRAY_SIZE(mtk_bypass_miu_reg),
	.bypass_axi_port = mtk_bypass_axi_port,
	.bypass_axi_mask = mtk_bypass_axi_mask,
	.bypass_axi_value = mtk_bypass_axi_value,
	.bypass_axi_len = ARRAY_SIZE(mtk_bypass_axi_port),
	.by_plat_isr_hook = smpu_isr_vio_hook,
	.by_plat_isr_reg_hook = smpu_check_vio_reg,
	.by_plat_isr_kp_clr_vio_hook = NULL,
};

static const struct smpu_driver_reg_info_t ssmpu_driver_data = {
	.vio_type = VIO_TYPE_SSMPU,
	.dump_reg = mtk_dump_reg_main,
	.dump_len = ARRAY_SIZE(mtk_dump_reg_main),
	.clear_reg = mtk_clear_reg_main,
	.clear_value = mtk_clear_reg_value,
	.clear_leng = mtk_clear_reg_leng,
	.clear_len = ARRAY_SIZE(mtk_clear_reg_main),
	.mask_reg = mtk_mask_reg_main,
	.mask_value = mtk_mask_reg_value,
	.mask_leng = mtk_mask_reg_leng,
	.mask_len = ARRAY_SIZE(mtk_mask_reg_leng),
	.vio_dump_idx = mtk_vio_dump_idx,
	.vio_dump_pos = mtk_vio_dump_pos,
	.vio_dump_len = ARRAY_SIZE(mtk_vio_dump_idx),
	.bypass_miu_reg = mtk_bypass_miu_reg,
	.bypass_miu_len = ARRAY_SIZE(mtk_bypass_miu_reg),
	.bypass_axi_port = mtk_bypass_axi_port,
	.bypass_axi_mask = mtk_bypass_axi_mask,
	.bypass_axi_value = mtk_bypass_axi_value,
	.bypass_axi_len = ARRAY_SIZE(mtk_bypass_axi_port),
	.by_plat_isr_hook = smpu_isr_vio_hook,
	.by_plat_isr_reg_hook = smpu_check_vio_reg,
	.by_plat_isr_kp_clr_vio_hook = NULL,
};

static const struct smpu_driver_reg_info_t nsmpu_driver_kp_data = {
	.vio_type = VIO_TYPE_NKP,
	.dump_reg = mtk_kp_dump_reg_main,
	.clear_reg = mtk_kp_clear_reg_main,
	.clear_value = mtk_kp_clear_reg_value,
	.clear_leng = mtk_kp_clear_reg_leng,
	.mask_reg = mtk_kp_mask_reg_main,
	.mask_value = mtk_kp_mask_reg_value,
	.mask_leng = mtk_kp_mask_reg_leng,
	.vio_dump_idx = mtk_kp_vio_dump_idx,
	.vio_dump_pos = mtk_kp_vio_dump_pos,
	.by_plat_isr_hook = NULL,
	.by_plat_isr_reg_hook = smpu_check_vio_kp_reg,
	.by_plat_isr_kp_clr_vio_hook = clear_kp_violation,
};

static const struct smpu_driver_reg_info_t ssmpu_driver_kp_data = {
	.vio_type = VIO_TYPE_SKP,
	.dump_reg = mtk_kp_dump_reg_main,
	.clear_reg = mtk_kp_clear_reg_main,
	.clear_value = mtk_kp_clear_reg_value,
	.clear_leng = mtk_kp_clear_reg_leng,
	.mask_reg = mtk_kp_mask_reg_main,
	.mask_value = mtk_kp_mask_reg_value,
	.mask_leng = mtk_kp_mask_reg_leng,
	.vio_dump_idx = mtk_kp_vio_dump_idx,
	.vio_dump_pos = mtk_kp_vio_dump_pos,
	.by_plat_isr_hook = NULL,
	.by_plat_isr_reg_hook = smpu_check_vio_kp_reg,
	.by_plat_isr_kp_clr_vio_hook = clear_kp_violation,
};

static const struct of_device_id smpu_of_ids[] = {
	{
		.compatible = "mediatek,nsmpu",
		.data = &nsmpu_driver_data},
	{
		.compatible = "mediatek,ssmpu",
		.data = &ssmpu_driver_data},
	{
		.compatible = "mediatek,nsmpu,kp",
		.data = &nsmpu_driver_kp_data},
	{
		.compatible = "mediatek,ssmpu,kp",
		.data = &ssmpu_driver_kp_data},
	{}
};
MODULE_DEVICE_TABLE(of, smpu_of_ids);

/* As SLC b mode enable CPU will write clean evict, which may trigger SMPU violation.
 * and those data may cached in CPU L3 cache through CPU prefetch.
 */
static void smpu_clean_cpu_write_vio(struct platform_device *pdev, struct smpu *mpu)
{
	int sec_cpu_aid = 240;
	int ns_cpu_aid = 241;
	int hyp_cpu_aid = 243;
	int i;
	void __iomem *mpu_base = mpu->mpu_base;
	struct smpu_reg_info_t *dump_reg = mpu->dump_reg;
	int prefetch = 0;
	ssize_t msg_len = 0;
	unsigned int prefetch_mask = 0x200000;

	/* read SMPU/KP vio reg */
	for (i = 0; i < mpu->dump_cnt; i++)
		dump_reg[i].value =
			readl(mpu_base + dump_reg[i].offset);

	/* check whether cpu type master lead this smpu violation */
	if (mpu->vio_type == VIO_TYPE_NSMPU || mpu->vio_type == VIO_TYPE_SSMPU) {
		/* check smpu write violation aid reg */
		if ((mpu->dump_reg[5].value == sec_cpu_aid) ||
		    (mpu->dump_reg[5].value == ns_cpu_aid) ||
		    (mpu->dump_reg[5].value == hyp_cpu_aid)) {
			if (msg_len < MTK_SMPU_MAX_CMD_LEN) {
				prefetch = (prefetch_mask & readl(mpu_base + 0xe00)) ||
				(prefetch_mask & readl(mpu_base + 0xe80));
				mpu->is_prefetch = prefetch == 1 ? true : false;
				msg_len += scnprintf(mpu->vio_msg + msg_len,
				     MTK_SMPU_MAX_CMD_LEN - msg_len,
				     "\ncpu-prefetch:%d", prefetch);
				msg_len += scnprintf(mpu->vio_msg + msg_len,
				     MTK_SMPU_MAX_CMD_LEN - msg_len,
				     "\n[SMPU]%s\n", mpu->name);
			}
			for (i = 0; i < mpu->dump_cnt; i++) {
				if (msg_len < MTK_SMPU_MAX_CMD_LEN)
					msg_len += scnprintf(
					mpu->vio_msg + msg_len,
					MTK_SMPU_MAX_CMD_LEN - msg_len,
					"[%x]%x;", dump_reg[i].offset,
					dump_reg[i].value);
			}
			dev_err(&pdev->dev, "%s", mpu->vio_msg);
			clear_violation(mpu);
		}
	} else {
		/* check kp write violation aid reg */
		if ((MTK_SMPU_KP_AID(mpu->dump_reg[1].value) ==
		     sec_cpu_aid) ||
		    (MTK_SMPU_KP_AID(mpu->dump_reg[1].value) ==
		     ns_cpu_aid) ||
		    (MTK_SMPU_KP_AID(mpu->dump_reg[1].value) ==
		     hyp_cpu_aid)) {
			dev_err(&pdev->dev, "%s", mpu->vio_msg);
			clear_violation(mpu);
		}
	}
}

static int smpu_probe(struct platform_device *pdev)
{
	struct device_node *smpu_node = pdev->dev.of_node;
	struct smpu *mpu;
	const struct of_device_id *of_id;
	const char *name = NULL;
	struct smpu_driver_reg_info_t *data;
	int ret, i;

	dev_info(&pdev->dev, "driver probe");
	if (!smpu_node) {
		dev_err(&pdev->dev, "No smpu-reg");
		return -ENXIO;
	}

	mpu = devm_kzalloc(&pdev->dev, sizeof(struct smpu), GFP_KERNEL);
	if (!mpu)
		return -ENOMEM;

	platform_set_drvdata(pdev, mpu);

	if (!of_property_read_string(smpu_node, "name", &name))
		mpu->name = name;
	/* is_vio default value */
	mpu->is_vio = false;
	mpu->is_bypass = false;

	of_id = of_match_node(smpu_of_ids, smpu_node);
	if (!of_id)
		return -ENODEV;

	data = (struct smpu_driver_reg_info_t *)of_id->data;
	mpu->vio_type = data->vio_type;
	mpu->by_plat_isr_hook = data->by_plat_isr_hook;
	mpu->by_plat_isr_reg_hook = data->by_plat_isr_reg_hook;
	mpu->by_plat_isr_kp_clr_vio_hook = data->by_plat_isr_kp_clr_vio_hook;

	/* dump_reg start */
	mpu->dump_cnt = data->dump_len;
	mpu->dump_reg = devm_kmalloc(
		&pdev->dev, mpu->dump_cnt, GFP_KERNEL);
	if (!(mpu->dump_reg))
		return -ENOMEM;

	for (i = 0; i < mpu->dump_cnt; i++) {
		mpu->dump_reg[i].offset = data->dump_reg[i];
		mpu->dump_reg[i].value = 0;
		mpu->dump_reg[i].leng = 0;
	}
	/* dump_reg end */
	/* clear_reg start */
	mpu->clear_cnt = data->clear_len;
	mpu->clear_reg = devm_kmalloc(&pdev->dev, mpu->clear_cnt, GFP_KERNEL);
	if (!(mpu->clear_reg))
		return -ENOMEM;

	for (i = 0; i < mpu->clear_cnt; i++) {
		mpu->clear_reg[i].offset = data->clear_reg[i];
		mpu->clear_reg[i].value = data->clear_value[i];
		mpu->clear_reg[i].leng = data->clear_leng[i];
	}
	/* clear_reg end */
	/* vio_reg_info start */
	mpu->vio_dump_cnt = data->vio_dump_len;
	mpu->vio_reg_info = devm_kmalloc(&pdev->dev, mpu->vio_dump_cnt, GFP_KERNEL);
	if (!(mpu->vio_reg_info))
		return -ENOMEM;

	for (i = 0; i < mpu->vio_dump_cnt; i++) {
		mpu->vio_reg_info[i].vio_dump_idx = data->vio_dump_idx[i];
		mpu->vio_reg_info[i].vio_dump_pos = data->vio_dump_pos[i];
	}
	/* vio-info end */
	/* mask start */
	mpu->mask_cnt = data->mask_len;
	mpu->mask_reg = devm_kmalloc(&pdev->dev, mpu->mask_cnt, GFP_KERNEL);
	if (!(mpu->mask_reg))
		return -ENOMEM;

	for (i = 0; i < mpu->mask_cnt; i++) {
		mpu->mask_reg[i].offset = data->mask_reg[i];
		mpu->mask_reg[i].value = data->mask_value[i];
		mpu->mask_reg[i].leng = data->mask_leng[i];
	}
	/* mask end */
	/* only for smpu node */
	if (mpu->vio_type == VIO_TYPE_NSMPU || mpu->vio_type == VIO_TYPE_SSMPU) {
		/* bypass_axi start */
		mpu->bypass_axi_num = data->bypass_axi_len;
		mpu->bypass_axi = devm_kmalloc(&pdev->dev, mpu->bypass_axi_num, GFP_KERNEL);
		if (!mpu->bypass_axi)
			return -ENOMEM;

		for (i = 0; i < mpu->bypass_axi_num; i++) {
			mpu->bypass_axi[i].port = data->bypass_axi_port[i];
			mpu->bypass_axi[i].axi_mask = data->bypass_axi_mask[i];
			mpu->bypass_axi[i].axi_value = data->bypass_axi_value[i];
		}
		/* bypass_axi end */
		/* bypass start */
		mpu->bypass_miu_reg_num = data->bypass_miu_len;
		mpu->bypass_miu_reg = devm_kmalloc(&pdev->dev, mpu->bypass_miu_reg_num, GFP_KERNEL);
		if (!mpu->bypass_miu_reg)
			return -ENOMEM;

		for (i = 0; i < mpu->bypass_miu_reg_num; i++) {
			mpu->bypass_miu_reg[i] = data->bypass_miu_reg[i];
		}
		/* bypass end */
	}
	/* only for smpu end */

	/* reg base */
	mpu->mpu_base = of_iomap(smpu_node, 0);
	if (IS_ERR(mpu->mpu_base)) {
		dev_err(&pdev->dev, "Failed to map smpu range base");
		return -EIO;
	}
	/* reg base end */

	mpu->vio_msg =
		devm_kmalloc(&pdev->dev, MTK_SMPU_MAX_CMD_LEN, GFP_KERNEL);
	if (!(mpu->vio_msg))
		return -ENOMEM;

	mpu->vio_msg_gpu =
		devm_kmalloc(&pdev->dev, MAX_GPU_VIO_LEN, GFP_KERNEL);
	if (!mpu->vio_msg_gpu)
		return -ENOMEM;

	smpu_clean_cpu_write_vio(pdev, mpu);

	mpu->irq = irq_of_parse_and_map(smpu_node, 0);
	if (mpu->irq == 0) {
		dev_err(&pdev->dev, "Failed to get irq resource\n");
		return -ENXIO;
	}

	/*
	 * change it to threaded irq
	 */
	ret = request_threaded_irq(mpu->irq, (irq_handler_t)smpu_violation,
				   (irq_handler_t)smpu_violation_thread,
				   IRQF_ONESHOT, "smpu", mpu);
	if (ret) {
		dev_err(&pdev->dev, "Failed to request irq");
		return -EINVAL;
	}

	return 0;
}
static int smpu_remove(struct platform_device *pdev)
{
	struct smpu *mpu = platform_get_drvdata(pdev);

	dev_info(&pdev->dev, "driver removed\n");

	free_irq(mpu->irq, mpu);

	return 0;
}

static struct platform_driver smpu_driver = {
	.probe = smpu_probe,
	.remove = smpu_remove,
	.driver = {
		.name = "smpu_driver",
		.owner = THIS_MODULE,
		.of_match_table = smpu_of_ids,
	},
};

module_platform_driver(smpu_driver);

MODULE_DESCRIPTION("MediaTek SMPU Driver");
MODULE_LICENSE("GPL");
