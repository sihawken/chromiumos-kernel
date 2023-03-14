// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/module.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/pm.h>
#include <linux/regulator/consumer.h>
#include <linux/thermal.h>
#include <linux/timer.h>
#include <linux/jiffies.h>

#include <linux/soc/mediatek/mtk_apu_secure.h>
#include "apu-pwr.h"
#include "apu_top.h"
#include "mt8188_apupwr.h"
#include "mt8188_apupwr_prot.h"

#define LOCAL_DBG	(0)

int g_pwr_log_level = APUSYS_PWR_LOG_VERBOSE;

/* Below reg_name has to 1-1 mapping DTS's name */
static const char *reg_name[APUPW_MAX_REGS] = {
	"sys_spm", "bcrm_fmem_pdn", "apu_rcx", "apu_vcore", "apu_md32_mbox",
	"apu_rpc", "apu_pcu", "apu_ao_ctl", "apu_pll", "apu_acc",
	"apu_are0", "apu_are1", "apu_are2",
	"apu_acx0", "apu_acx0_rpc_lite",
};

static struct apu_power apupw;

static void aputop_dump_pwr_res(void);

/* regulator id */
static struct regulator *vapu_reg_id;
static struct regulator *vsram_reg_id;

/* apu thermal */
#if THERMAL_TEMP_UPDATE
static const char *tz_name;
static struct work_struct apu_thermal_work;
static struct timer_list apu_thermal_timer;
#endif

struct tiny_dvfs_opp_tbl *opp_tbl;

static uint32_t apusys_pwr_smc_call(struct device *dev, uint32_t smc_id,
		uint32_t a2)
{
	struct arm_smccc_res res;

	arm_smccc_smc(MTK_SIP_APUSYS_CONTROL, smc_id,
			a2, 0, 0, 0, 0, 0, &res);
	if (((int) res.a0) < 0)
		dev_info(dev, "%s: smc call %d return error(%ld)\n",
				__func__,
				smc_id, res.a0);
	return res.a0;
}

static int init_opp_table(struct platform_device *pdev)
{
	static const char * const pll_name[] = {"PLL_CONN", "PLL_RV33",
				   "PLL_MVPU", "PLL_MDLA"};
	static const char * const buck_name[] = {"BUCK_VAPU", "BUCK_VSRAM",
					  "BUCK_VCORE"};
	struct of_phandle_iterator it;
	struct device_node *np, *child_np = NULL;
	struct device *dev = NULL;
	int i, j;
	int ret = 0;
	int opp_num = 0, opp_idx = 0, pll_idx = 0;
	int volt = 0;
	uint64_t freq = 0;
	char buf[128] = {0};

	dev = &pdev->dev;
	of_for_each_phandle(&it, ret, dev->of_node,
			    "operating-points-v2", NULL, 0) {
		np = of_node_get(it.node);
		if (!np) {
			dev_dbg(dev, "of_node_get fail\n");
			return -1;
		}

		if (opp_tbl == NULL) {
			opp_num = of_get_child_count(np);
			opp_tbl = kzalloc(sizeof(*opp_tbl) +
				opp_num * sizeof(struct tiny_dvfs_opp_entry),
				GFP_KERNEL);
			if (IS_ERR_OR_NULL(opp_tbl))
				return -1;

			opp_tbl->tbl_size = opp_num;
		}

		opp_idx = 0;
		do {
			child_np = of_get_next_available_child(np, child_np);
			if (child_np) {
				of_property_read_u64(child_np, "opp-hz", &freq);
				of_property_read_u32(child_np,
						     "opp-microvolt", &volt);

				if (opp_tbl->opp[opp_idx].vapu == 0) {
					opp_tbl->opp[opp_idx].vapu = volt;
				} else if (opp_tbl->opp[opp_idx].vapu < volt) {
					pr_info(
						"[%s][%d] opp[%d] volt mismatch (%d, %d)\n",
						__func__, __LINE__, opp_idx,
						opp_tbl->opp[opp_idx].vapu,
						volt);
				}

				do_div(freq, 1000); /* HZ to KHZ*/
				opp_tbl->opp[opp_idx].pll_freq[pll_idx]
					= (uint32_t)freq;
				LOG_DBG(
					"[%s][%d] opp[%d] pll[%d] freq = %lld\n",
					__func__, __LINE__,
					opp_idx, pll_idx, freq);
				opp_idx++;
			}
		} while (child_np);

		pll_idx++;
		of_node_put(np);
	}

	if (opp_tbl == NULL)
		return 0;

	/* first line */
	ret = sprintf(buf, "| # | %s |", buck_name[0]);
	if (ret < 0)
		pr_info("%s sprintf fail\n", __func__);

	for (i = 0; i < PLL_NUM; i++) {
		ret = sprintf(buf + strlen(buf), " %s |", pll_name[i]);
		if (ret < 0)
			pr_info("%s sprintf fail\n", __func__);
	}
	pr_info("%s\n", buf);

	for (i = 0; i < opp_tbl->tbl_size; i++) {
		buf[0] = 0;
		ret = sprintf(buf + strlen(buf),
			"| %d |   %d  |", i, opp_tbl->opp[i].vapu);
		if (ret < 0)
			pr_info("%s sprintf fail\n", __func__);

		for (j = 0; j < PLL_NUM; j++) {
			ret = sprintf(buf + strlen(buf),
				"  %07d |", opp_tbl->opp[i].pll_freq[j]);
			if (ret < 0)
				pr_info("%s sprintf fail\n", __func__);
		}

		pr_info("%s\n", buf);
	}

	return 0;
}
#if THERMAL_TEMP_UPDATE
static void mt8188_apu_thermal_timer_func(struct timer_list *t)
{
	schedule_work(&apu_thermal_work);
	mod_timer(t, jiffies + msecs_to_jiffies(TEMP_UPDATE_TIME));
}

static void mt8188_apu_update_temperature_work(struct work_struct *work)
{
	mt8188_apu_temperature_sync(tz_name);
}

static int init_apu_thermal(struct platform_device *pdev)
{
	struct device_node *node = pdev->dev.of_node;

	INIT_WORK(&apu_thermal_work, &mt8188_apu_update_temperature_work);

	if (of_property_read_string(node, "apusys,thermal-zones", &tz_name)) {
		pr_info("%s: parse apu thermal-zones name failed\n", __func__);
		return -EINVAL;
	}
	return 0;
}

static void destroy_apu_thermal(void)
{
	/* make sure no work_func running after timer delete */
	cancel_work_sync(&apu_thermal_work);
}
#endif /* THERMAL_TEMP_UPDATE */

static int init_plat_pwr_res(struct platform_device *pdev)
{
	LOG_DBG("%s %d ++\n", __func__, __LINE__);

	/* vsram */
	vsram_reg_id = regulator_get(&pdev->dev, "vsram");
	if (!vsram_reg_id)
		pr_info("regulator_get vsram_reg_id failed\n");

	/* vapu */
	vapu_reg_id = regulator_get(&pdev->dev, "vapu");
	if (!vapu_reg_id)
		pr_info("regulator_get vapu_reg_id failed\n");

	LOG_DBG("%s %d --\n", __func__, __LINE__);
	return 0;
}

static void destroy_plat_pwr_res(void)
{
	if (vapu_reg_id)
		regulator_put(vapu_reg_id);
	if (vsram_reg_id)
		regulator_put(vsram_reg_id);

	vapu_reg_id  = NULL;
	vsram_reg_id = NULL;
}

#if DEBUG_DUMP_REG
static void aputop_dump_all_reg(void)
{
	int idx = 0;
	char buf[32];

	for (idx = 0; idx < APUPW_MAX_REGS; idx++) {
		memset(buf, 0, sizeof(buf));
		snprintf(buf, 32, "phys 0x%08x ", (u32)(apupw.phy_addr[idx]));
		print_hex_dump(KERN_ERR, buf, DUMP_PREFIX_OFFSET, 16, 4,
				apupw.regs[idx], 0x1000, true);
	}
}
#endif

void mt8188_apu_dump_rpc_status(enum t_acx_id id, struct rpc_status_dump *dump)
{
	uint32_t status1 = 0x0;
	uint32_t status2 = 0x0;
	uint32_t status3 = 0x0;

	if (id == ACX0) {
		status1 = apu_readl(apupw.regs[apu_acx0_rpc_lite]
				+ APU_RPC_INTF_PWR_RDY);
		status2 = apu_readl(apupw.regs[apu_acx0]
				+ APU_ACX_CONN_CG_CON);
		pr_info(
		"%s ACX0 APU_RPC_INTF_PWR_RDY:0x%08x APU_ACX_CONN_CG_CON:0x%08x\n",
				__func__, status1, status2);
	} else {
		status1 = apu_readl(apupw.regs[apu_rpc]
				+ APU_RPC_INTF_PWR_RDY);
		status2 = apu_readl(apupw.regs[apu_vcore]
				+ APUSYS_VCORE_CG_CON);
		status3 = apu_readl(apupw.regs[apu_rcx]
				+ APU_RCX_CG_CON);
		pr_info(
		"%s RCX APU_RPC_INTF_PWR_RDY:0x%08x APU_VCORE_CG_CON:0x%08x APU_RCX_CG_CON:0x%08x\n",
				__func__, status1, status2, status3);
		/*
		 * print_hex_dump(KERN_ERR, "rpc: ", DUMP_PREFIX_OFFSET,
		 *		16, 4, apupw.regs[apu_rpc], 0x100, 1);
		 */
	}

	if (!IS_ERR_OR_NULL(dump)) {
		dump->rpc_reg_status = status1;
		dump->conn_reg_status = status2;
		if (id == RCX)
			dump->vcore_reg_status = status3;
	}
}

#if APUPW_DUMP_FROM_APMCU
static void are_dump_entry(int are_hw)
{
	int are_id, are_entry_max_id;
	uint32_t reg, data;
	uint32_t target_data = 0x0;
	void *target_addr = 0x0;
	int entry, err_flag;

	if (are_hw == 0) {
		are_id = apu_are0;
		are_entry_max_id = 238;
	} else if (are_hw == 1) {
		are_id = apu_are1;
		are_entry_max_id = 210;
	} else {
		are_id = apu_are2;
		are_entry_max_id = 237;
	}

	pr_info("APU_ARE_DUMP are_hw:%d offset: 0x%03x = 0x%08x\n",
			are_hw, 0x4, readl(apupw.regs[are_id] + 0x4));
	pr_info("APU_ARE_DUMP are_hw:%d offset: 0x%03x = 0x%08x\n",
			are_hw, 0x40, readl(apupw.regs[are_id] + 0x40));
	pr_info("APU_ARE_DUMP are_hw:%d offset: 0x%03x = 0x%08x\n",
			are_hw, 0x44, readl(apupw.regs[are_id] + 0x44));
	pr_info("APU_ARE_DUMP are_hw:%d offset: 0x%03x = 0x%08x\n",
			are_hw, 0x48, readl(apupw.regs[are_id] + 0x48));
	pr_info("APU_ARE_DUMP are_hw:%d offset: 0x%03x = 0x%08x\n",
			are_hw, 0x4C, readl(apupw.regs[are_id] + 0x4C));

	for (entry = 0 ; entry <= 2 ; entry++) {
		pr_info(
		"APU_ARE_DUMP are_hw:%d cfg entry %d = H:0x%08x L:0x%08x\n",
			are_hw, entry,
			readl(apupw.regs[are_id] +
				APU_ARE_ETRY0_SRAM_H + entry * 4),
			readl(apupw.regs[are_id] +
				APU_ARE_ETRY0_SRAM_L + entry * 4));
	}

	for (entry = 3 ; entry <= are_entry_max_id ; entry++) {
		reg = readl(apupw.regs[are_id] +
				APU_ARE_ETRY0_SRAM_H + entry * 4);
		data = readl(apupw.regs[are_id] +
				APU_ARE_ETRY0_SRAM_L + entry * 4);
		err_flag = 0;
		target_addr = 0x0;
		target_data = 0x0;

		if (reg != 0x0) {
			//pr_info("%s: remapping 0x%08x\n", __func__, reg);
			target_addr = ioremap(reg, PAGE_SIZE);

			if (IS_ERR((void const *)target_addr)) {
				pr_info("%s: remap fail 0x%08x\n",
						__func__, reg);
			} else {
				target_data = readl(target_addr);
				iounmap(target_addr);
				if (target_data != data)
					err_flag = 1;

				pr_info(
					"APU_ARE_DUMP %d-%03d 0x%08x 0x%08x 0x%08lx 0x%08x %d\n",
					are_hw, entry, reg, data,
					(uintptr_t)target_addr, target_data, err_flag);
			}
		}

	}
}
#endif

static int mt8188_apu_top_on(struct device *dev)
{
	LOG_DBG("%s +\n", __func__);

#if THERMAL_TEMP_UPDATE
	/* always update apu temp once aputop pwr on */
	mt8188_apu_temperature_sync(tz_name);

	/* use timer to schedule timer to get apu temperature periodically */
	if (pwr_data->plat_apu_thermal_timer_func) {
		timer_setup(&apu_thermal_timer,
				pwr_data->plat_apu_thermal_timer_func, 0);
		apu_thermal_timer.expires =
			jiffies + msecs_to_jiffies(TEMP_UPDATE_TIME);

		add_timer(&apu_thermal_timer);
	}
#endif
	pr_info("%s -\n", __func__);
	return 0;
}

static int mt8188_apu_top_off(struct device *dev)
{
	LOG_DBG("%s +\n", __func__);

#if THERMAL_TEMP_UPDATE
	if (pwr_data->plat_apu_thermal_timer_func)
		del_timer_sync(&apu_thermal_timer);
#endif

	/* mt8188_apu_dump_rpc_status(RCX, NULL); */

	pr_info("%s -\n", __func__);
	return 0;
}

static int init_plat_chip_data(struct platform_device *pdev)
{
	struct plat_cfg_data plat_cfg;
	uint32_t aging_attr = 0x0;
	int i;

	memset(&plat_cfg, 0, sizeof(plat_cfg));

	of_property_read_u32(pdev->dev.of_node, "aging_load", &aging_attr);

	plat_cfg.aging_flag = (aging_attr & 0xf);
	plat_cfg.hw_id = 0x0;

	for (i = 0; i < PLL_NUM; i++)
		plat_cfg.freq[i] = opp_tbl->opp[0].pll_freq[i] / 1000; /* MHZ */

	for (i = 1; i < opp_tbl->tbl_size; i++)
		if (opp_tbl->opp[0].vapu != opp_tbl->opp[i].vapu)
			break;

	plat_cfg.fix_volt = (i == opp_tbl->tbl_size) ? 1 : 0;
	LOG_DBG("%s 0x%08x 0x%08x 0x%08x\n", __func__,
		plat_cfg.aging_flag,
		plat_cfg.hw_id,
		aging_attr);

	return mt8188_chip_data_remote_sync(&plat_cfg);
}

static int init_reg_base(struct platform_device *pdev)
{
	struct resource *res;
	int idx = 0;

	LOG_DBG("%s %d APUPW_MAX_REGS = %d\n",
			__func__, __LINE__, APUPW_MAX_REGS);

	for (idx = 0; idx < APUPW_MAX_REGS; idx++) {

		res = platform_get_resource_byname(
				pdev, IORESOURCE_MEM, reg_name[idx]);

		if (res == NULL) {
			pr_info("%s: get resource \"%s\" fail\n",
					__func__, reg_name[idx]);
			return -ENODEV;
		}

		LOG_DBG("%s: get resource \"%s\" pass\n",
				__func__, reg_name[idx]);

		apupw.regs[idx] = ioremap(res->start,
				res->end - res->start + 1);

		if (IS_ERR_OR_NULL(apupw.regs[idx])) {
			pr_info("%s: %s remap base fail\n",
					__func__, reg_name[idx]);
			return -ENOMEM;
		}

		LOG_DBG("%s: %s remap base 0x%llx to 0x%p\n",
				__func__, reg_name[idx],
				res->start, apupw.regs[idx]);

		apupw.phy_addr[idx] = res->start;
	}

	return 0;
}

static int mt8188_apu_top_pb(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct apu_power *apupwr;
	int ret = 0;

	apupwr = devm_kzalloc(dev, sizeof(struct apu_power), GFP_KERNEL);
	if (!apupwr)
		return -ENOMEM;

	platform_set_drvdata(pdev, apupwr);

	apupwr->dev = dev;
	apupwr->plat_data = device_get_match_data(dev);

	init_reg_base(pdev);
	init_opp_table(pdev);
#if THERMAL_TEMP_UPDATE
	init_apu_thermal(pdev);
#endif
	init_plat_pwr_res(pdev);

if (0) { // john
	/* enable vsram buck */
	if (vsram_reg_id) {
		ret = regulator_enable(vsram_reg_id);
		if (ret)
			pr_info("[%s][%d] enable vsram regulator failed\n",
				__func__, __LINE__);
		udelay(300);
	}

	/* enable vapu buck */
	if (vapu_reg_id) {
		ret = regulator_enable(vapu_reg_id);
		if (ret)
			pr_info("[%s][%d] enable vapu regulator failed\n",
				__func__, __LINE__);
		udelay(300);
	}

	/* set vsram to default voltage */
	if (vsram_reg_id) {
		regulator_set_voltage(vsram_reg_id, VSRAM_DEF_VOLT,
							VSRAM_DEF_VOLT);
		LOG_DBG("%s vapu sram:%d (en:%d)\n", __func__,
				regulator_get_voltage(vsram_reg_id),
				regulator_is_enabled(vsram_reg_id));
	}

	/* set vapu to default voltage */
	if (vapu_reg_id) {
		regulator_set_voltage(vapu_reg_id, VAPU_DEF_VOLT,
							VAPU_DEF_VOLT);
		LOG_DBG("%s vapu:%d (en:%d)\n", __func__,
				regulator_get_voltage(vapu_reg_id),
				regulator_is_enabled(vapu_reg_id));
	}

	/* set vapu to default voltage */
	if (vapu_reg_id)
		regulator_set_voltage(vapu_reg_id,
				      VAPU_DEF_VOLT, VAPU_DEF_VOLT);

	/* disable vapu buck */
	if (vapu_reg_id) {
		ret = regulator_disable(vapu_reg_id);
		if (ret)
			return ret;
		udelay(10);
	}

	/* disable vsram buck */
	if (vsram_reg_id) {
		ret = regulator_disable(vsram_reg_id);
		if (ret)
			return ret;
		udelay(10);
	}

	mt8188_init_remote_data_sync(apupw.regs[apu_md32_mbox]);
	// mt8188_init_remote_data_sync(apupwr->regs[apu_md32_mbox]);
	init_plat_chip_data(pdev);

	aputop_dump_pwr_res();
}

	/* debugfs */
	pr_info("%s apu_power_debugfs_init +\n", __func__);
	apupwr->dbg_root = NULL;
	apu_power_debugfs_init(apupwr);

	/* init remote ipi channel */
	pr_info("%s register rpmsg driver...\n", __func__);
	ret = apu_power_ipi_init(apupwr);
	if (ret) {
		dev_err(dev, "failed to rpmsg channel\n");
		goto err_exit;
	}
	return 0;

err_exit:
	apu_power_ipi_exit(apupwr);
	apu_power_debugfs_exit();

	return ret;
}

static int mt8188_apu_top_rm(struct platform_device *pdev)
{
	struct apu_power *apupwr = platform_get_drvdata(pdev);
	int idx;

	LOG_DBG("%s +\n", __func__);

#if THERMAL_TEMP_UPDATE
	destroy_apu_thermal();
#endif
	destroy_plat_pwr_res();

	for (idx = 0; idx < APUPW_MAX_REGS; idx++)
		iounmap(apupw.regs[idx]);

	kfree(opp_tbl);
	opp_tbl = NULL;

	apu_power_ipi_exit(apupwr);
	apu_power_debugfs_exit();

	LOG_DBG("%s -\n", __func__);

	return 0;
}

static void aputop_dump_pwr_res(void)
{
	int vapu_en = 0, vapu_mode = 0;
	uint32_t vapu = 0;
	uint32_t vsram = 0;

	if (vapu_reg_id) {
		vapu = regulator_get_voltage(vapu_reg_id);
		vapu_en = regulator_is_enabled(vapu_reg_id);
		vapu_mode = regulator_get_mode(vapu_reg_id);
	}

	if (vsram_reg_id)
		vsram = regulator_get_voltage(vsram_reg_id);

	pr_info("%s vapu:%u(en:%d,mode:%d) vsram:%u\n",
			__func__, vapu, vapu_en, vapu_mode, vsram);

	/* mt8188_apu_dump_rpc_status(RCX, NULL); */

#if APU_POWER_BRING_UP
	mt8188_apu_dump_rpc_status(ACX0, NULL);
#endif
}

static int mt8188_apu_top_func(struct platform_device *pdev,
		enum aputop_func_id func_id, struct aputop_func_param *aputop)
{
	struct apu_power *apupwr = platform_get_drvdata(pdev);
	char buf[32];
	int ret = 0;

	pr_info("%s func_id : %d\n", __func__, aputop->func_id);

	switch (aputop->func_id) {
	case APUPWR_FUNC_PWR_OFF:
		pm_runtime_put_sync(&pdev->dev);
		break;
	case APUPWR_FUNC_PWR_ON:
		pm_runtime_get_sync(&pdev->dev);
		break;
	case APUPWR_FUNC_OPP_LIMIT_HAL:
		mt8188_aputop_opp_limit(aputop, OPP_LIMIT_HAL);
		break;
	case APUPWR_FUNC_OPP_LIMIT_DBG:
		mt8188_aputop_opp_limit(aputop, OPP_LIMIT_DEBUG);
		break;
	case APUPWR_FUNC_DUMP_REG:
		aputop_dump_pwr_res();

		memset(buf, 0, sizeof(buf));
		ret = snprintf(buf, 32, "phys 0x%08x: ",
				(u32)(apupw.phy_addr[apu_rpc]));
		if (ret <= 0)
			pr_info("%s: snprintf fail\n", __func__);
		print_hex_dump(KERN_ERR, buf, DUMP_PREFIX_OFFSET, 16, 4,
				apupw.regs[apu_rpc], 0x300, true);

		memset(buf, 0, sizeof(buf));
		ret = snprintf(buf, 32, "phys 0x%08x: ",
				(u32)(apupw.phy_addr[apu_pcu]));
		if (ret <= 0)
			pr_info("%s: snprintf fail\n", __func__);
		print_hex_dump(KERN_ERR, buf, DUMP_PREFIX_OFFSET, 16, 4,
				apupw.regs[apu_pcu], 0x100, true);

		apusys_pwr_smc_call(&pdev->dev,
				MTK_APUSYS_KERNEL_OP_APUSYS_PWR_DUMP, 0);
#if DEBUG_DUMP_REG
		aputop_dump_all_reg();
#endif
		break;
	case APUPWR_FUNC_DRV_CFG:
		mt8188_drv_cfg_remote_sync(aputop);
		break;
	case APUPWR_FUNC_IPI_TEST:
		test_ipi_wakeup_apu(apupwr);
		break;
	case APUPWR_FUNC_ARE_DUMP1:
#if APUPW_DUMP_FROM_APMCU
		are_dump_entry(0);
		are_dump_entry(1);
#endif
		break;
	case APUPWR_FUNC_ARE_DUMP2:
#if APUPW_DUMP_FROM_APMCU
		are_dump_entry(2);
#endif
		break;
	default:
		pr_info("%s invalid func_id : %d\n", __func__, aputop->func_id);
		return -EINVAL;
	}

	return 0;
}

const struct apupwr_plat_data mt8188_plat_data = {
	.plat_name             = "mt8188_apupwr",
	.plat_aputop_on        = mt8188_apu_top_on,
	.plat_aputop_off       = mt8188_apu_top_off,
	.plat_aputop_pb        = mt8188_apu_top_pb,
	.plat_aputop_rm        = mt8188_apu_top_rm,
	.plat_aputop_func      = mt8188_apu_top_func,
#if IS_ENABLED(CONFIG_DEBUG_FS)
	.plat_aputop_dbg_open  = mt8188_apu_top_dbg_open,
	.plat_aputop_dbg_write = mt8188_apu_top_dbg_write,
#endif
	.plat_rpmsg_callback   = mt8188_apu_top_rpmsg_cb,

#if THERMAL_TEMP_UPDATE
	.plat_apu_thermal_timer_func            =
				mt8188_apu_thermal_timer_func,
#endif
};
