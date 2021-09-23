// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/debugfs.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <linux/io.h>

#include "apusys_log.h"
#include "apusys_power.h"
#include "apusys_power_api.h"
#include "apusys_power_debug.h"
#include "apusys_power_internal.h"
#include "apusys_power_reg.h"
#include "apusys_power_user.h"
#include "apusys_power_driver.h"
#include "apusys_platform_driver.h"
#include "apu-pwr-remote.h"

static int g_debug_option;
struct dentry *apusys_power_debugfs;

#define DEBUG_MAX_ARGS_NUM (5)

int apusys_power_reg_dump(struct apusys_power_device *apusys_power,
			struct apu_power_info *info)
{
	u32 regVal = 0x0;
	u32 tmpVal = 0x0;
	void __iomem *rpc_base_addr = apusys_power->power_base.rpc_base_addr;
	void __iomem *vcore_base_addr = apusys_power->power_base.vcore_base_addr;
	void __iomem *conn_base_addr = apusys_power->power_base.conn_base_addr;
	void __iomem *vpu0_base_addr = apusys_power->power_base.vpu0_base_addr;
	void __iomem *vpu1_base_addr = apusys_power->power_base.vpu1_base_addr;
	void __iomem *mdla0_base_addr = apusys_power->power_base.mdla0_base_addr;

	// dump mtcmos status
	regVal = readl(rpc_base_addr + APU_RPC_INTF_PWR_RDY);
	if (info != NULL)
		info->rpc_intf_rdy = regVal;
	else
		LOG_WRN("APUREG APU_RPC_INTF_PWR_RDY = 0x%x\n", regVal);

	if (((regVal & BIT(0))) == 0x1) {
		tmpVal = readl(vcore_base_addr+ APU_VCORE_CG_CON);
		if (info != NULL)
			info->vcore_cg_stat = tmpVal;
		else
			LOG_WRN("APUREG APU_VCORE_CG_CON = 0x%x\n", tmpVal);

		tmpVal = readl(conn_base_addr + APU_CONN_CG_CON);
		if (info != NULL)
			info->conn_cg_stat = tmpVal;
		else
			LOG_WRN("APUREG APU_CONN_CG_CON = 0x%x\n", tmpVal);

	} else {
		if (info != NULL) {
			info->vcore_cg_stat = 0xdb;
			info->conn_cg_stat = 0xdb;
		} else {
			LOG_WRN(
			"APUREG conn_vcore mtcmos not ready, bypass CG dump\n");
		}
		return -1;
	}

	if (((regVal & BIT(2)) >> 2) == 0x1) {
		tmpVal = readl(vpu0_base_addr + APU0_APU_CG_CON);
		if (info != NULL)
			info->vpu0_cg_stat = tmpVal;
		else
			LOG_WRN("APUREG APU0_APU_CG_CON = 0x%x\n", tmpVal);

	} else {
		if (info != NULL)
			info->vpu0_cg_stat = 0xdb;
		else
			LOG_WRN(
			"APUREG vpu0 mtcmos not ready, bypass CG dump\n");
	}

	if (((regVal & BIT(3)) >> 3) == 0x1) {
		tmpVal = readl(vpu1_base_addr + APU1_APU_CG_CON);
		if (info != NULL)
			info->vpu1_cg_stat = tmpVal;
		else
			LOG_WRN("APUREG APU1_APU_CG_CON = 0x%x\n", tmpVal);

	} else {
		if (info != NULL)
			info->vpu1_cg_stat = 0xdb;
		else
			LOG_WRN(
			"APUREG vpu1 mtcmos not ready, bypass CG dump\n");
	}

	if (((regVal & BIT(6)) >> 6) == 0x1) {
		tmpVal = readl(mdla0_base_addr + APU_MDLA0_APU_MDLA_CG_CON);
		if (info != NULL)
			info->mdla0_cg_stat = tmpVal;
		else
			LOG_WRN("APUREG APU_MDLA0_APU_MDLA_CG_CON = 0x%x\n",
					tmpVal);
	} else {
		if (info != NULL)
			info->mdla0_cg_stat = 0xdb;
		else
			LOG_WRN(
			"APUREG mdla0 mtcmos not ready, bypass CG dump\n");
	}

	return 0;
}

static unsigned int check_spm_register(struct apusys_power_device *apusys_power,
		struct apu_power_info *info, int log)
{
	void __iomem *spm_base_addr = apusys_power->power_base.spm_base_addr;
	u32 spm_wake_bit;

	if (!spm_base_addr) {
		LOG_DBG("Invalid spm_base_addr\n");
		return 0x0;
	}
	spm_wake_bit = readl(spm_base_addr + SPM_CROSS_WAKE_M01_REQ);

	if (info != NULL) {
		info->spm_wakeup = spm_wake_bit;

	} else {
		if (log) {
			LOG_PM("APUREG, SPM SPM_CROSS_WAKE_M01_REQ = 0x%x\n",
					spm_wake_bit);
			LOG_PM("APUREG, SPM OTHER_PWR_STATUS = 0x%x\n",
					readl(spm_base_addr + SPM_OTHER_PWR_STATUS));
			LOG_PM("APUREG, SPM EXT_BUCK_ISO = 0x%x\n",
					readl(spm_base_addr + SPM_EXT_BUCK_ISO));
		}
	}

	if (spm_wake_bit == 0x1)
		return 0x1;
	else
		return 0x0;
}

void get_current_power_info(struct apusys_power_device *apusys_power,
				struct apu_power_info *info)
{
	char log_str[128];
	unsigned int mdla_0 = 0;
	unsigned long rem_nsec;

	info->dump_div = 1000;

	// including APUsys related buck
	dump_voltage(apusys_power, info, 1);

	// including APUsys related freq
	dump_frequency(info, 1);

	mdla_0 = (apu_get_power_on_status(MDLA0)) ? info->dsp5_freq : 0;
	rem_nsec = do_div(info->id, 1000000000);

	if (info->type == 1) {
		// including APUsys pwr related reg
		apusys_power_reg_dump(apusys_power, info);

		// including SPM related pwr reg
		check_spm_register(apusys_power, info, 0);

		snprintf(log_str, sizeof(log_str),
			"v[%u,%u,%u,%u]f[%u,%u,%u,%u,%u]r[%x,%x,%x,%x,%x,%x,%x][%5lu.%06lu]",
			info->vvpu, info->vmdla, info->vcore, info->vsram,
			info->dsp_freq, info->dsp1_freq, info->dsp2_freq,
			info->dsp5_freq, info->ipuif_freq,
			info->spm_wakeup, info->rpc_intf_rdy,
			info->vcore_cg_stat, info->conn_cg_stat,
			info->vpu0_cg_stat, info->vpu1_cg_stat,
			info->mdla0_cg_stat,
			(unsigned long)info->id, rem_nsec / 1000);

	} else {
		snprintf(log_str, sizeof(log_str),
			"v[%u,%u,%u,%u]f[%u,%u,%u,%u,%u][%5lu.%06lu]",
			info->vvpu, info->vmdla, info->vcore, info->vsram,
			info->dsp_freq, info->dsp1_freq, info->dsp2_freq,
			info->dsp5_freq, info->ipuif_freq,
			(unsigned long)info->id, rem_nsec/1000);
	}

	if (info->force_print)
		LOG_ERR("APUPWR %s\n", log_str);
	else
		LOG_PM("APUPWR %s\n", log_str);
}

void apu_power_dump_opp_table(struct seq_file *s)
{
	int opp_num;
	int buck_domain;

	seq_printf(s,
		"|opp| vpu0| vpu1|mdla0| conn|ipuif|\n");
	seq_printf(s,
		"|---------------------------------------------------|\n");
	for (opp_num = 0 ; opp_num < APUSYS_MAX_NUM_OPPS ; opp_num++) {
		seq_printf(s, "| %d |", opp_num);
		for (buck_domain = 0 ; buck_domain < APUSYS_BUCK_DOMAIN_NUM;
			buck_domain++) {
			seq_printf(s, " %d |",
			apusys_opps.opps[opp_num][buck_domain].freq / 1000);
		}
		seq_printf(s,
			"\n|---------------------------------------------------|\n");
	}
}

int apu_power_dump_curr_status(struct seq_file *s, int oneline_str)
{
	struct apusys_power_device *obj = s->private;
	struct apu_power_info info = {0};

	info.id = 0;
	info.force_print = 1;
	info.type = 1;
	get_current_power_info(obj, &info);

	// for thermal request, we print vpu and mdla freq
	if (oneline_str) {
		seq_printf(s, "%03u,%03u,%03u\n",
			((info.rpc_intf_rdy >> 2) & 0x1) ? info.dsp1_freq : 0,
			((info.rpc_intf_rdy >> 3) & 0x1) ? info.dsp2_freq : 0,
			((info.rpc_intf_rdy >> 6) & 0x1) ? info.dsp5_freq : 0);

	}
	seq_printf(s,
		"|curr| vpu0| vpu1| mdla0| conn| vcore|\n| opp|");
	seq_printf(s, "  %d  |", apusys_freq_to_opp(V_VPU0,
					info.dsp1_freq * info.dump_div));
	seq_printf(s, "  %d  |", apusys_freq_to_opp(V_VPU1,
					info.dsp2_freq * info.dump_div));
	seq_printf(s, "  %d  |", apusys_freq_to_opp(V_MDLA0,
					info.dsp5_freq * info.dump_div));
	seq_printf(s, "  %d  |", apusys_freq_to_opp(V_APU_CONN,
					info.dsp_freq * info.dump_div));
	seq_printf(s, "  %d  |", apusys_freq_to_opp(V_VCORE,
					info.ipuif_freq * info.dump_div));
	seq_puts(s, "\n");

	seq_printf(s,
		"|freq| %03u | %03u | %03u | %03u | %03u |\n",
		info.dsp1_freq, info.dsp2_freq,
		info.dsp5_freq, info.dsp_freq,
		info.ipuif_freq);
	seq_printf(s,
		"| clk| dsp1| dsp2| dsp5| dsp| ipuif|\n(unit: MHz)\n\n");

	seq_printf(s, "vvpu:%u(mV), vmdla:%u(mV), vcore:%u(mV), vsram:%u(mV)\n",
			info.vvpu, info.vmdla, info.vcore, info.vsram);
	seq_puts(s, "\n");

	seq_printf(s,
	"rpc_intf_rdy:0x%x, spm_wakeup:0x%x, \nvcore_cg_con:0x%x, conn_cg_con:0x%x\nvpu0_cg_con:0x%x, vpu1_cg_con:0x%x, mdla0_cg_con:0x%x\n",
		info.rpc_intf_rdy, info.spm_wakeup,
		info.vcore_cg_stat, info.conn_cg_stat,
		info.vpu0_cg_stat, info.vpu1_cg_stat,
		info.mdla0_cg_stat);

	seq_puts(s, "\n");

	return 0;
}

int apusys_power_fail_show(struct seq_file *s, void *unused)
{
	seq_printf(s, "%s\n", "no support");
	return 0;
}

int apu_power_power_stress(struct apusys_power_device *apusys_power,
		int type, int device, int opp)
{
	//int id = 0;

	LOG_WRN("%s begin with type %d +++\n", __func__, type);

	if (type < 0 || type >= 10) {
		LOG_ERR("%s err with type = %d\n", __func__, type);
		return -1;
	}

	if (device != 9 && (device < 0 || device >= APUSYS_POWER_USER_NUM)) {
		LOG_ERR("%s err with device = %d\n", __func__, device);
		return -1;
	}

	if (type != 5 && (opp < 0 || opp >= APUSYS_MAX_NUM_OPPS)) {
		LOG_ERR("%s err with opp = %d\n", __func__, opp);
		return -1;
	}

	switch (type) {
	case 0: // config opp
	#if 0
		if (device == 9) { // all devices
			for (id = 0 ; id < APUSYS_DVFS_USER_NUM ; id++)
				apu_device_set_opp(apusys_power, id, opp);

		} else {
			apu_device_set_opp(apusys_power, device, opp);
		}
	#endif
		break;

	case 1: // config power on
	#if 0
		if (device == 9) { // all devices
			for (id = 0 ; id < APUSYS_POWER_USER_NUM ; id++)
				apu_device_power_on(apusys_power, id);

		} else {
			apu_device_power_on(apusys_power, device);
		}
	#endif
		break;

	case 2: // config power off
	#if 0
		if (device == 9) { // all devices
			for (id = 0 ; id < APUSYS_POWER_USER_NUM ; id++)
				apu_device_power_off(apusys_power, id);

		} else {
			apu_device_power_off(apusys_power, device);
		}
	#endif
		break;
	case 3: // debug apu top driver
	#if 0
		if (opp == 1)
			aputop_power_on(apusys_power);
		else
			aputop_power_off(apusys_power);
	#endif
		break;

	case 5: // debug power wrapper
		//if (opp == 0)
			//debug_power_wrapper(0);
		//else
		//	debug_power_wrapper(1);
		break;

	default:
		LOG_WRN("%s invalid type %d !\n", __func__, type);
	}

	LOG_WRN("%s end with type %d ---\n", __func__, type);
	return 0;
}

static void change_log_level(int new_level)
{
	g_pwr_log_level = new_level;
	LOG_INF("%s, new log level = %d\n", __func__, g_pwr_log_level);
}

static void change_ulog_level(
				struct apusys_power_device *apusys_power,
				int new_level)
{
	g_pwr_ulog_level = new_level;
	change_log_level_remote(apusys_power, new_level);
	LOG_INF("%s, new ulog level = %d\n", __func__, g_pwr_ulog_level);
}

static int apusys_debug_power_show(struct seq_file *s, void *unused)
{
	//sync_stat_from_uP();

	switch (g_debug_option) {
	case POWER_PARAM_OPP_TABLE:
		apu_power_dump_opp_table(s);
		break;
	case POWER_PARAM_CURR_STATUS:
		apu_power_dump_curr_status(s, 0);
		break;
	case POWER_PARAM_LOG_LEVEL:
	case POWER_PARAM_ULOG_LEVEL:
		seq_printf(s, "g_pwr_log_level = %d\n", g_pwr_log_level);
		seq_printf(s, "g_pwr_ulog_level = %d\n", g_pwr_ulog_level);
		break;
	default:
		apu_power_dump_curr_status(s, 1); // one line string
	}

	return 0;
}

static int apusys_debug_power_open(struct inode *inode, struct file *file)
{
	return single_open(file, apusys_debug_power_show, inode->i_private);
}

static int apusys_set_power_parameter(
				struct apusys_power_device *apusys_power,
				uint8_t param,uint32_t argc, uint32_t *args)
{
	int ret = 0;

	switch (param) {
	case POWER_PARAM_FIX_OPP:
		if (args[0] == 0) {
			update_fixed_opp_by_reg(apusys_power, 0xffffffff);
			power_notify_uP_opp_limit(apusys_power ,OPP_LIMIT_FIX_OPP);
		}
		break;
	case POWER_PARAM_DVFS_DEBUG:
		if (args[0] >= 0 && args[0] <= 0xffffffff) {
			update_fixed_opp_by_reg(apusys_power, args[0]);
			power_notify_uP_opp_limit(apusys_power, OPP_LIMIT_DVFS_DEBUG);
		}
		break;
	case POWER_PARAM_GET_POWER_REG:
		break;
	case POWER_PARAM_POWER_STRESS:
		ret = (argc == 3) ? 0 : -EINVAL;
		if (ret) {
			LOG_ERR(
				"invalid argument, expected:3, received:%d\n",
				argc);
			goto out;
		}
		/*
		 * arg0 : type
		 * arg1 : device , 9 = all devices
		 * arg2 : opp
		 */
		apu_power_power_stress(apusys_power, args[0], args[1], args[2]);
		break;
	case POWER_PARAM_OPP_TABLE:
		ret = (argc == 1) ? 0 : -EINVAL;
		if (ret) {
			LOG_ERR(
				"invalid argument, expected:1, received:%d\n",
				argc);
			goto out;
		}
		g_debug_option = POWER_PARAM_OPP_TABLE;
		break;
	case POWER_PARAM_CURR_STATUS:
		ret = (argc == 1) ? 0 : -EINVAL;
		if (ret) {
			LOG_ERR(
				"invalid argument, expected:1, received:%d\n",
				argc);
			goto out;
		}
		g_debug_option = POWER_PARAM_CURR_STATUS;
		break;
	case POWER_PARAM_LOG_LEVEL:
		ret = (argc == 1) ? 0 : -EINVAL;
		if (ret) {
			LOG_ERR(
				"invalid argument, expected:1, received:%d\n",
				argc);
			goto out;
		}
		if (args[0] == 9)
			g_debug_option = POWER_PARAM_LOG_LEVEL;
		else
			change_log_level(args[0]);
		break;
	case POWER_PARAM_ULOG_LEVEL:
		ret = (argc == 1) ? 0 : -EINVAL;
		if (ret) {
			LOG_ERR(
				"invalid argument, expected:1, received:%d\n",
				argc);
			goto out;
		}
		if (args[0] == 9)
			g_debug_option = POWER_PARAM_ULOG_LEVEL;
		else
			change_ulog_level(apusys_power,
						args[0]);
		break;

	default:
		LOG_ERR("unsupport the power parameter:%d\n", param);
		break;
	}

out:
	return ret;
}

static ssize_t apusys_debug_power_write(struct file *filp,
		const char __user *buffer,
		size_t count, loff_t *f_pos)
{
	struct apusys_power_device *obj = file_inode(filp)->i_private;
	char *tmp, *token, *cursor;
	int ret, i, param;
	unsigned int args[DEBUG_MAX_ARGS_NUM];

	tmp = kzalloc(count + 1, GFP_KERNEL);
	if (!tmp)
		return -ENOMEM;

	ret = copy_from_user(tmp, buffer, count);
	if (ret) {
		LOG_ERR("copy_from_user failed, ret=%d\n", ret);
		goto out;
	}

	tmp[count] = '\0';

	cursor = tmp;

	/* parse a command */
	token = strsep(&cursor, " ");
	if (strcmp(token, "fix_opp") == 0)
		param = POWER_PARAM_FIX_OPP;
	else if (strcmp(token, "dvfs_debug") == 0)
		param = POWER_PARAM_DVFS_DEBUG;
	else if (strcmp(token, "reg_dump") == 0)
		param = POWER_PARAM_GET_POWER_REG;
	else if (strcmp(token, "power_stress") == 0)
		param = POWER_PARAM_POWER_STRESS;
	else if (strcmp(token, "opp_table") == 0)
		param = POWER_PARAM_OPP_TABLE;
	else if (strcmp(token, "curr_status") == 0)
		param = POWER_PARAM_CURR_STATUS;
	else if (strcmp(token, "klog") == 0)
		param = POWER_PARAM_LOG_LEVEL;
	else if (strcmp(token, "ulog") == 0)
		param = POWER_PARAM_ULOG_LEVEL;
	else {
		ret = -EINVAL;
		LOG_ERR("no power param[%s]!\n", token);
		goto out;
	}

	/* parse arguments */
	for (i = 0; i < DEBUG_MAX_ARGS_NUM && (token = strsep(&cursor, " ")); i++) {
		ret = kstrtouint(token, 0, &args[i]); // 0 : auto detect hex/dec
		if (ret) {
			LOG_ERR("fail to parse args[%d]\n", i);
			goto out;
		}
	}

	apusys_set_power_parameter(obj, param, i, args);

	ret = count;
out:

	kfree(tmp);
	return ret;
}

static int apusys_power_fail_open(struct inode *inode, struct file *file)
{
	return single_open(file, apusys_power_fail_show, inode->i_private);
}

static ssize_t apusys_power_fail_write(struct file *flip,
		const char __user *buffer,
		size_t count, loff_t *f_pos)
{
	return 0;
}

static const struct file_operations apusys_power_fail_fops = {
	.open = apusys_power_fail_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = seq_release,
	.write = apusys_power_fail_write,
};

static const struct file_operations apusys_debug_power_fops = {
	.open = apusys_debug_power_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = seq_release,
	.write = apusys_debug_power_write,
};

void apusys_power_debugfs_init(struct apusys_power_device *apusys_power)
{
	int ret;

	LOG_INF("%s\n", __func__);

	apusys_power_debugfs = debugfs_create_dir("apusys_power", NULL);

	ret = IS_ERR_OR_NULL(apusys_power_debugfs);
	if (ret) {
		LOG_ERR("failed to create debug dir.\n");
		return;
	}

	debugfs_create_file("power", (0644),
		apusys_power_debugfs, apusys_power, &apusys_debug_power_fops);
	debugfs_create_file("power_dump_fail_log", (0644),
		apusys_power_debugfs, apusys_power, &apusys_power_fail_fops);
}

void apusys_power_debugfs_exit(void)
{
	debugfs_remove(apusys_power_debugfs);
}

