// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/delay.h>
#include <linux/pm_qos.h>
#include <linux/regulator/consumer.h>

#include "apusys_log.h"
#include "apusys_power_reg.h"
#include "apusys_power_api.h"
#include "apusys_power_user.h"
#include "apusys_power_debug.h"
#include "apusys_dvfs_table.h"

#define SUPPORT_PM_QOS_VCORE	(1)  /* MT8192 does not support vcore dvfsrc. Rewrite it.*/

/*
 * buck vcore is shared resource so we need to user dvfsrc hw control.
 */
static int config_vcore(enum DVFS_VOLTAGE target_volt)
{
#if SUPPORT_PM_QOS_VCORE
	/* MT8192 does not support vcore dvfsrc yet. */
	/* After feature is supported, we need to update this part by using dvfsrc */
	int opp = 0;

	for (opp = 0 ; opp < APUSYS_VCORE_OPP_NUM ; opp++) {
		if (vcore_opp_mapping[opp] == target_volt)
			break;
	}

	if (opp == APUSYS_VCORE_OPP_NUM) {
		opp = 0;
		LOG_WRN("%s force set opp to %d\n", __func__, opp);
	} else {
		LOG_DBG("%s opp = %d\n", __func__, opp);
	}
#else
	LOG_ERR("%s VCORE DVFS NA. Fix 725mV(not %d).\n", __func__,
		vcore_opp_mapping[opp]);
#endif

	return 0;
}

/*
 * regulator_get: vvpu, vmdla, vcore, vsram
 */
int prepare_regulator(enum DVFS_BUCK buck, struct device *dev)
{
	struct apusys_power_device *apusys_power = dev_get_drvdata(dev);
	int ret = 0;

	apusys_power->autobuck_ctl = false; /* reserved for future hardware */

	if (buck == VPU_BUCK) {
		apusys_power->vvpu_reg_id = devm_regulator_get(dev, "vvpu");
		if (IS_ERR(apusys_power->vvpu_reg_id)) {
			ret = PTR_ERR(apusys_power->vvpu_reg_id );
			if (ret != -EPROBE_DEFER)
			dev_err(dev, "Failed to get vvpu regulator");
			return ret;
		}

	} else if (buck == MDLA_BUCK) {
		apusys_power->vmdla_reg_id = devm_regulator_get(dev, "vmdla");
		if (IS_ERR(apusys_power->vmdla_reg_id)) {
			ret = PTR_ERR(apusys_power->vmdla_reg_id );
			if (ret != -EPROBE_DEFER)
			dev_err(dev, "Failed to get vmdla regulator");
			return ret;
		}
	} else if (buck == VCORE_BUCK) {
		apusys_power->vcore_reg_id = devm_regulator_get(dev, "vcore");
		if (IS_ERR(apusys_power->vcore_reg_id)) {
			ret = PTR_ERR(apusys_power->vcore_reg_id );
			if (ret != -EPROBE_DEFER)
			dev_err(dev, "Failed to get vcore regulator");
			return ret;
		}
	} else if (buck == SRAM_BUCK) {
		apusys_power->vsram_reg_id = devm_regulator_get(dev, "vsram_apu");
		if (IS_ERR(apusys_power->vsram_reg_id)) {
			ret = PTR_ERR(apusys_power->vsram_reg_id );
			if (ret != -EPROBE_DEFER)
			dev_err(dev, "Failed to get vsram_apu regulator");
			return ret;
		}
	} else {
		LOG_ERR("%s not support buck : %d\n", __func__, buck);
		return -1;
	}

	return ret;
}

/*
 * regulator_enable: vvpu, vmdla, vsram
 */
int enable_regulator(enum DVFS_BUCK buck, struct device *dev)
{
	struct apusys_power_device *apusys_power = dev_get_drvdata(dev);
	int ret = 0;

	if (buck == VPU_BUCK) {
		if (!apusys_power->vcore_reg_id) {
			ret = -ENOENT;
			LOG_ERR("regulator_get vvpu_reg_id failed\n");
			return ret;
		}

		ret = regulator_enable(apusys_power->vvpu_reg_id);
		if (ret) {
			LOG_ERR("regulator_enable vvpu_reg_id failed\n");
			return ret;
		}
		LOG_DBG("enable vvpu success\n");

	} else if (buck == MDLA_BUCK) {
		if (!apusys_power->vmdla_reg_id) {
			ret = -ENOENT;
			LOG_ERR("regulator_get vmdla_reg_id failed\n");
			return ret;
		}

		ret = regulator_enable(apusys_power->vmdla_reg_id);
		if (ret) {
			LOG_ERR("regulator_enable vmdla_reg_id failed\n");
			return ret;
		}
		LOG_DBG("enable vmdla success\n");

	} else if (buck == VCORE_BUCK) {
		if (!apusys_power->vcore_reg_id) {
			ret = -ENOENT;
			LOG_ERR("regulator_get vcore_reg_id failed\n");
			return ret;
		}

	} else if (buck == SRAM_BUCK) {
		if (!apusys_power->vsram_reg_id) {
			ret = -ENOENT;
			LOG_ERR("regulator_get vsram_reg_id failed\n");
			return ret;
		}

		ret = regulator_enable(apusys_power->vsram_reg_id);
		if (ret) {
			LOG_ERR("regulator_enable vsram_reg_id failed\n");
			return ret;
		}
		LOG_DBG("enable vsram success\n");
	} else {
		LOG_ERR("%s not support buck : %d\n", __func__, buck);
	}

	udelay(200); // slew rate:rising10mV/us

	return ret;
}

/*
 * regulator_disable: vvpu, vmdla, vsram
 */
int disable_regulator(enum DVFS_BUCK buck, struct device *dev)
{
	struct apusys_power_device *apusys_power = dev_get_drvdata(dev);
	int ret = 0;

	if (buck == VPU_BUCK) {
		if (!apusys_power->vvpu_reg_id) {
			ret = -ENOENT;
			LOG_ERR("vvpu_reg_id is invalid\n");
			return ret;
		}

		ret = regulator_disable(apusys_power->vvpu_reg_id);
		if (ret) {
			LOG_ERR("regulator_disable vvpu_reg_id failed\n");
			return ret;
		}
		LOG_DBG("disable vvpu success\n");

	} else if (buck == MDLA_BUCK) {
		if (!apusys_power->vmdla_reg_id) {
			ret = -ENOENT;
			LOG_ERR("vmdla_reg_id is invalid\n");
			return ret;
		}

		ret = regulator_disable(apusys_power->vmdla_reg_id);
		if (ret) {
			LOG_ERR("regulator_disable vmdla_reg_id failed\n");
			return ret;
		}
		LOG_DBG("disable vmdla success\n");

	} else if (buck == VCORE_BUCK) {
		if (!apusys_power->vcore_reg_id) {
			ret = -ENOENT;
			LOG_ERR("vcore_reg_id is invalid\n");
			return ret;
		}

	} else if (buck == SRAM_BUCK) {
		if (!apusys_power->vsram_reg_id) {
			ret = -ENOENT;
			LOG_ERR("vsram_reg_id is invalid\n");
			return ret;
		}

		ret = regulator_disable(apusys_power->vsram_reg_id);
		if (ret) {
			LOG_ERR("regulator_disable vsram_reg_id failed\n");
			return ret;
		}
		LOG_DBG("disable vsram success\n");

	} else {
		LOG_ERR("%s not support buck : %d\n", __func__, buck);
	}

	udelay(200); // slew rate:rising10mV/us
	return ret;
}

/*
 * regulator_put: vvpu, vmdla, vsram, vcore
 */
int unprepare_regulator(enum DVFS_BUCK buck, struct device *dev)
{
	struct apusys_power_device *apusys_power = dev_get_drvdata(dev);
	int ret = 0;

	if (buck == VPU_BUCK) {
		if (!apusys_power->vvpu_reg_id) {
			ret = -ENOENT;
			LOG_ERR("vvpu_reg_id is invalid\n");
			return ret;
		}

		regulator_put(apusys_power->vvpu_reg_id);
		apusys_power->vvpu_reg_id = NULL;
		LOG_DBG("release vvpu_reg_id success\n");

	} else if (buck == MDLA_BUCK) {
		if (!apusys_power->vmdla_reg_id) {
			ret = -ENOENT;
			LOG_ERR("vmdla_reg_id is invalid\n");
			return ret;
		}

		regulator_put(apusys_power->vmdla_reg_id);
		apusys_power->vmdla_reg_id = NULL;
		LOG_DBG("release vmdla_reg_id success\n");

	} else if (buck == VCORE_BUCK) {
		if (!apusys_power->vcore_reg_id) {
			ret = -ENOENT;
			LOG_ERR("vcore_reg_id is invalid\n");
			return ret;
		}

		regulator_put(apusys_power->vcore_reg_id);
		apusys_power->vcore_reg_id = NULL;
		LOG_DBG("release vcore_reg_id success\n");

	} else if (buck == SRAM_BUCK) {
		if (!apusys_power->vsram_reg_id) {
			ret = -ENOENT;
			LOG_ERR("vsram_reg_id is invalid\n");
			return ret;
		}

		regulator_put(apusys_power->vsram_reg_id);
		apusys_power->vsram_reg_id = NULL;
		LOG_DBG("release vsram_reg_id success\n");

	} else {
		LOG_ERR("%s not support buck : %d\n", __func__, buck);
		return -1;
	}

	return ret;
}

/*
 * @ include/linux/regulator/consumer.h
 * REGULATOR_MODE_INVALID                  0x0
 * REGULATOR_MODE_FAST                     0x1	(force pwm)
 * REGULATOR_MODE_NORMAL                   0x2	(auto mode)
 * REGULATOR_MODE_IDLE                     0x4
 * REGULATOR_MODE_STANDBY                  0x8
 */
#if 0
int config_regulator_mode(struct apusys_power_device *apusys_power,
		enum DVFS_BUCK buck, int is_normal)
{
	int ret = 0;

	LOG_DBG("%s try to config buck : %d to mode %d\n",
						__func__, buck, is_normal);

	if (is_normal < 0 || is_normal > 1) {
		LOG_ERR("%s mode over range : %d\n", __func__, is_normal);
		return -1;
	}

	if (buck == VPU_BUCK) {
		ret = regulator_set_mode(apusys_power->vvpu_reg_id, is_normal ?
				REGULATOR_MODE_NORMAL : REGULATOR_MODE_FAST);
		udelay(100); // slew rate:rising10mV/us

	} else if (buck == MDLA_BUCK) {
		ret = regulator_set_mode(apusys_power->vmdla_reg_id, is_normal ?
				REGULATOR_MODE_NORMAL : REGULATOR_MODE_FAST);
		udelay(100); // slew rate:rising10mV/us

	} else {
		/* pmic does not support to adjust the mode of vsram */
		LOG_ERR("%s not support buck : %d\n", __func__, buck);
		return -1;
	}

	return ret;
}
#endif
/*
 * adjust voltage for vcore
 */
int config_buck_volt(struct apusys_power_device *apusys_power,
		enum DVFS_BUCK buck, enum DVFS_VOLTAGE voltage_mV)
{
	if (buck == VCORE_BUCK)
		return config_vcore(voltage_mV);
	else
		LOG_DBG("buck[%d] is not support!\n", buck);

	return 0;
}

/*
 * dump related voltages of APUsys
 */
void dump_voltage(struct apusys_power_device *apusys_power,
		struct apu_power_info *info, int print_log)
{
	unsigned int vvpu = 0;
	unsigned int vmdla = 0;
	unsigned int vcore = 0;
	unsigned int vsram = 0;
	unsigned int dump_div = 1;

	if (apusys_power->vmdla_reg_id)
		vmdla = regulator_get_voltage(apusys_power->vmdla_reg_id);

	if (apusys_power->vvpu_reg_id)
		vvpu = regulator_get_voltage(apusys_power->vvpu_reg_id);

	if (apusys_power->vcore_reg_id)
		vcore = regulator_get_voltage(apusys_power->vcore_reg_id);

	if (apusys_power->vsram_reg_id)
		vsram = regulator_get_voltage(apusys_power->vsram_reg_id);

	if (info != NULL) {
		if (info->dump_div > 0)
			dump_div = info->dump_div;

		info->vvpu = vvpu / dump_div;
		info->vmdla = vmdla / dump_div;
		info->vcore = vcore / dump_div;
		info->vsram = vsram / dump_div;
	}

	if (print_log) {
		LOG_DBG("vvpu=%d, vmdla=%d, vcore=%d, vsram=%d\n",
					vvpu, vmdla, vcore, vsram);
	}
}
EXPORT_SYMBOL(dump_voltage);

