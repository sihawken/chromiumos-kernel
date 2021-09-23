// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/err.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#include <linux/io.h>
#include <linux/rpmsg.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#include "apusys_power.h"
#include "apusys_power_driver.h"
#include "apusys_power_debug.h"
#include "apusys_power_internal.h"
#include "apusys_power_api.h"
#include "apusys_power.h"
#include "apusys_power_user.h"
#include "apusys_power_reg.h"
#include "apusys_dvfs_table.h"
#include "apu-core.h"
#include "apu-pwr-remote.h"

#define LOCAL_DEBUG		(0)
#define RETRY_TIMES     (10)
#define APU_TX_MSG_TIMEOUT	(1000)

struct apu_power_rpmsg {
	struct rpmsg_device *rpdev;
	struct rpmsg_endpoint *ept;
	struct mutex lock;
	struct completion comp;
	int initialized;
	struct power_ipi_cmd_reply ipi_rply;
};

//static struct apu_power_rpmsg *apu_power_tx_dev = NULL;
//static struct apu_power_rpmsg *apu_power_rx_dev = NULL;

static int apu_power_rpmsg_send(
			struct apusys_power_device *apusys_power,
			struct power_cmd_AP *pcmd,
			uint32_t *data0, uint32_t *data1);

#define to_rpmsg_driver(__drv) container_of(__drv, struct rpmsg_driver, drv)
#define tx_to_apusys_power(__d) container_of(__d, struct apusys_power_device, tx_rpmsg_driver)
#define rx_to_apusys_power(__d) container_of(__d, struct apusys_power_device, rx_rpmsg_driver)

#if LOCAL_DEBUG
static void dump_apusys_dvfs_opps_st_size(void)
{
	struct apusys_dvfs_opps opp_st;

	LOG_INF("%s sizeof(opp_st.opps) = %u\n",
			__func__, sizeof(opp_st.opps));
	LOG_INF("%s sizeof(opp_st.user_path_volt) = %u\n",
			__func__, sizeof(opp_st.user_path_volt));
	LOG_INF("%s sizeof(opp_st.next_buck_volt) = %u\n",
			__func__, sizeof(opp_st.next_buck_volt));
	LOG_INF("%s sizeof(opp_st.cur_buck_volt) = %u\n",
			__func__, sizeof(opp_st.cur_buck_volt));
	LOG_INF("%s sizeof(opp_st.next_opp_index) = %u\n",
			__func__, sizeof(opp_st.next_opp_index));
	LOG_INF("%s sizeof(opp_st.cur_opp_index) = %u\n",
			__func__, sizeof(opp_st.cur_opp_index));
	LOG_INF("%s sizeof(opp_st.power_lock_max_opp) = %u\n",
			__func__, sizeof(opp_st.power_lock_max_opp));
	LOG_INF("%s sizeof(opp_st.power_lock_min_opp) = %u\n",
			__func__, sizeof(opp_st.power_lock_min_opp));
	LOG_INF("%s sizeof(opp_st.thermal_opp) = %u\n",
			__func__, sizeof(opp_st.thermal_opp));
	LOG_INF("%s sizeof(opp_st.user_opp_index) = %u\n",
			__func__, sizeof(opp_st.user_opp_index));
	LOG_INF("%s sizeof(opp_st.driver_opp_index) = %u\n",
			__func__, sizeof(opp_st.driver_opp_index));
	LOG_INF("%s sizeof(opp_st.is_power_on) = %u\n",
			__func__, sizeof(opp_st.is_power_on));
	LOG_INF("%s sizeof(opp_st.power_bit_mask) = %u\n",
			__func__, sizeof(opp_st.power_bit_mask));
	LOG_INF("%s sizeof(opp_st.id) = %u\n",
			__func__, sizeof(opp_st.id));
	LOG_INF("%s sizeof(opp_st.vsram_volatge) = %u\n",
			__func__, sizeof(opp_st.vsram_volatge));
	LOG_INF("%s sizeof(opp_st.qos_apu_vcore) = %u\n",
			__func__, sizeof(opp_st.qos_apu_vcore));
	LOG_INF("%s sizeof(opp_st.driver_apu_vcore) = %u\n",
			__func__, sizeof(opp_st.driver_apu_vcore));
	LOG_INF("%s sizeof(opp_st) = %u\n", __func__, sizeof(opp_st));
}
#endif

#if LOCAL_DEBUG
static void dump_apusys_dvfs_opps_st(void)
{
	LOG_INF("%s apusys_opps.user_path_volt = %u\n",
			__func__, apusys_opps.user_path_volt[0][0]);
	LOG_INF("%s apusys_opps.next_buck_volt = %u\n",
			__func__, apusys_opps.next_buck_volt[0]);
	LOG_INF("%s apusys_opps.cur_buck_volt = %u\n",
			__func__, apusys_opps.cur_buck_volt[0]);
	LOG_INF("%s apusys_opps.next_opp_index = %u\n",
			__func__, apusys_opps.next_opp_index[0]);
	LOG_INF("%s apusys_opps.cur_opp_index = %u\n",
			__func__, apusys_opps.cur_opp_index[0]);
	LOG_INF("%s apusys_opps.power_lock_max_opp = %u\n",
			__func__, apusys_opps.power_lock_max_opp[0]);
	LOG_INF("%s apusys_opps.power_lock_min_opp = %u\n",
			__func__, apusys_opps.power_lock_min_opp[0]);
	LOG_INF("%s apusys_opps.thermal_opp = %u\n",
			__func__, apusys_opps.thermal_opp[0]);
	LOG_INF("%s apusys_opps.user_opp_index = %u\n",
			__func__, apusys_opps.user_opp_index[0]);
	LOG_INF("%s apusys_opps.driver_opp_index = %u\n",
			__func__, apusys_opps.driver_opp_index[0]);
	LOG_INF("%s apusys_opps.is_power_on = %u\n",
			__func__, apusys_opps.is_power_on[0]);
	LOG_INF("%s apusys_opps.power_bit_mask = %u\n",
			__func__, apusys_opps.power_bit_mask);
	LOG_INF("%s apusys_opps.id = %u\n",
			__func__, apusys_opps.id);
	LOG_INF("%s apusys_opps.vsram_volatge = %u\n",
			__func__, apusys_opps.vsram_volatge);
	LOG_INF("%s apusys_opps.qos_apu_vcore = %u\n",
			__func__, apusys_opps.qos_apu_vcore);
	LOG_INF("%s apusys_opps.driver_apu_vcore = %u\n",
			__func__, apusys_opps.driver_apu_vcore);
}
#endif

#if 0 /* debug */
static void update_opp_table(struct apusys_dvfs_opps *opp_tbl_ptr)
{
	uint32_t table_size = sizeof(struct apusys_dvfs_opps);
	struct apusys_dvfs_steps (*opps_tbl_addr)[APUSYS_BUCK_DOMAIN_NUM] = 0x0;

	// backup address of opp table
	opps_tbl_addr = apusys_opps.opps;

	// TODO: may need to implement a global opp table lock to protect table
	// copy dvfs_opps from shmem (we want to update all data but opp table)
	memset(&apusys_opps, 0, table_size);
	memcpy(&apusys_opps, (struct apusys_dvfs_opps *)opp_tbl_ptr,
							table_size);

	// restore opp table
	apusys_opps.opps = opps_tbl_addr;

	pr_info("%s sync apusys_opps with remote side, table size : %u\n",
							__func__, table_size);
}
#endif

int power_wrapper_send(
				struct apusys_power_device *apusys_power,
				struct power_cmd_AP *pcmd,
				uint32_t *data0, uint32_t *data1)
{
	int ret;

	ret = apu_power_rpmsg_send(apusys_power, pcmd, data0, data1);

	return ret;
}

static int apu_power_rpmsg_send(
				struct apusys_power_device *apusys_power,
				struct power_cmd_AP *pcmd,
				uint32_t *data0, uint32_t *data1)
{
	struct rpmsg_device *rpdev = apusys_power->tx_rpmsg_device;
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	struct power_ipi_cmd_AP ipi_cmd_send;
	struct timespec64 ts64;
	int ret = 0;
	int retry = 0;
	unsigned long timeout;
	u64 timestamp;

	if (!power_rpmsg || (!power_rpmsg->initialized)) {
		pr_info("%s: failed 1 \n", __func__);
		ret = -EINVAL;
		return ret;
	}

	memset(&ipi_cmd_send, 0, sizeof(struct power_ipi_cmd_AP));
	ktime_get_real_ts64(&ts64);
	timestamp = ((ts64.tv_sec & 0xFFF) * USEC_PER_SEC) + (ts64.tv_nsec / NSEC_PER_USEC);
	ipi_cmd_send.cmd_sn = (uint32_t)timestamp;
	ipi_cmd_send.pwr_cmd = *pcmd;
#if LOCAL_DEBUG
	LOG_DBG("%s ipi_cmd_send.cmd_sn = 0x%08x\n", __func__, ipi_cmd_send.cmd_sn);
#endif
	/* transport normal raw data */
	ipi_cmd_send.data0 = *data0;
	ipi_cmd_send.data1 = *data1;

	pr_info("%s waiting mtx lock for cmd %d, size=%d...\n",
					__func__, pcmd->req_id, sizeof(ipi_cmd_send));

	mutex_lock(&power_rpmsg->lock);
	do {
		/* block waiting */
		timeout = msecs_to_jiffies(APU_TX_MSG_TIMEOUT);
		reinit_completion(&power_rpmsg->comp);
		ret = rpmsg_send(power_rpmsg->ept, (void *)&ipi_cmd_send, sizeof(ipi_cmd_send));
		if (ret) {
			pr_err("%s: failed to send msg to remote side, ret=%d\n",
				__func__, ret);

		} else {
			ret = wait_for_completion_timeout(&power_rpmsg->comp, timeout);
			if (!ret)
				ret = -ETIMEDOUT;
			else
				ret = 0;
		}

		pr_info("%s acksn:0x%08x, ackd0:0x%08x, ackd1:0x%08x, retry:%d\n",
				__func__,
				power_rpmsg->ipi_rply.cmd_sn,
				power_rpmsg->ipi_rply.data0,
				power_rpmsg->ipi_rply.data1,
				retry);

		if (!ret && (ipi_cmd_send.cmd_sn == power_rpmsg->ipi_rply.cmd_sn))
			break;

		if (++retry >= RETRY_TIMES)
			break;

		udelay(100);
	} while (1);

#if 0 /* debug */
	if (pcmd->req_id == DVFS_STAT_UPDATE && !ret)
		update_opp_table(&apu_power_tx_dev->ipi_rply.opp_tbl);
#endif
	mutex_unlock(&power_rpmsg->lock);

	return ret;
}

static int apu_power_rx_callback(struct rpmsg_device *rpdev, void *data,
				 int len, void *priv, u32 src)
{
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apusys_power_device *apusys_power = tx_to_apusys_power(rpdrv);
	int ret = 0;
	struct device *dev = &rpdev->dev;
	struct power_ipi_cmd_uP *received_data = NULL;
	struct power_ipi_cmd_reply reply_data;
	static uint32_t prev_cmd_sn = 0x0;	
	//struct apu_power_info power_info = {0};
	uint32_t cmd_sn;
	struct power_cmd_uP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	if (!len) {
		dev_warn(dev, "apu power rpmsg received empty cmd");
		return -EINVAL;
	}

	received_data = data;
	cmd_sn = received_data->cmd_sn;
	pwr_cmd = received_data->pwr_cmd;
	data0 = received_data->data0;
	data1 = received_data->data1;
	
	dev_info(dev, "%s cmd_id=%d, sn:(0x%08x,0x%08x), d1/d2(0x%08x,0x%08x)\n",
			__func__, pwr_cmd.req_id, cmd_sn, prev_cmd_sn, data0, data1);
	
	if (cmd_sn != prev_cmd_sn)
		prev_cmd_sn = cmd_sn;
	else
		return -1;

	switch (pwr_cmd.req_id) {
	case CHANGE_DEV_CLKSRC:
		/*
		 * received_data.data0 : user
		 * received_data.data1 : on
		 */
		if (data1 == 1)
			ret = enable_apu_device_clksrc(data0);
		else
			disable_apu_device_clksrc(data0);

		break;
	case CHANGE_DEV_CLOCK:
		/*
		 * received_data.data0 : target_freq
		 * received_data.data1 : volt_domain
		 */
		ret = set_apu_clock_freq(data0, data1);
		break;
	case CHANGE_SYS_VCORE:
		/*
		 * received_data.data0 : user
		 * received_data.data1 : vcore_opp
		 */
		ret = config_buck_volt(apusys_power, VCORE_BUCK, data1);
		break;
	case SYNC_STAT_UP_POWER:
		pr_warn("%s do not use this deprecated cmd anymore !\n", __func__);
		break;
	case SYNC_STAT_DEV_POWER:
		break;
	case DUMP_POWER_INFO:
		/*
		 * received_data.data0 : sync_id
		 */
		//power_info.id = data0;
		//power_info.force_print = 1;
		//power_info.type = 1;
		//get_current_power_info(g_apu_pwr_dev, &power_info);
		break;
	default:
		pr_err("invalid request id:%d (cmd_sn:0x%08x)\n",
				pwr_cmd.req_id,
				cmd_sn);
		break;
	}

	/* prepare reply data to remote */
	memset(&reply_data, 0, sizeof(struct power_ipi_cmd_reply));
	reply_data.cmd_sn = cmd_sn;
	reply_data.data0 = 0xaabb;
	reply_data.data1 = 0xccdd;

	dev_info(dev, "%s end sn:0x%08x d0:0x%08x d1:0x%08x, size:%d\n", __func__,
			reply_data.cmd_sn, reply_data.data0, reply_data.data1,
			sizeof(reply_data));

	/* send reply data to remote (no blocking) */
	ret = rpmsg_send(power_rpmsg->ept, (void *)&reply_data, sizeof(reply_data));
	if (ret)
		dev_err(dev, "%s: failed to send msg to remote side, ret=%d\n", __func__, ret);

	return 0;
}

static int apu_power_rx_probe(struct rpmsg_device *rpdev)
{
	struct device *dev = &rpdev->dev;
	struct rpmsg_channel_info chinfo = {};
	struct rpmsg_endpoint *ept;
	struct apu_power_rpmsg *power_rpmsg;
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apusys_power_device *apusys_power = rx_to_apusys_power(rpdrv);	

	power_rpmsg = devm_kzalloc(dev, sizeof(struct apu_power_rpmsg), GFP_KERNEL);
	if (!power_rpmsg)
		return -ENOMEM;

	strscpy(chinfo.name, rpdev->id.name, RPMSG_NAME_SIZE);
	chinfo.src = rpdev->src;
	chinfo.dst = RPMSG_ADDR_ANY;
	ept = rpmsg_create_ept(rpdev, apu_power_rx_callback, NULL, chinfo);
	if (!ept) {
		dev_err(dev, "failed to create ept\n");
		return -ENODEV;
	}

	init_completion(&power_rpmsg->comp);
	mutex_init(&power_rpmsg->lock);
	power_rpmsg->ept = ept;
	power_rpmsg->rpdev = rpdev;
	power_rpmsg->initialized = 1;
	memset(&power_rpmsg->ipi_rply, 0x0, sizeof(struct power_ipi_cmd_reply));
	dev_set_drvdata(dev, power_rpmsg);

	apusys_power->rx_rpmsg_device = rpdev;
	//apu_power_rx_dev = power_rpmsg;

	return 0;
}

static void apu_power_rx_remove(struct rpmsg_device *rpdev)
{
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apusys_power_device *apusys_power = rx_to_apusys_power(rpdrv);

	rpmsg_destroy_ept(power_rpmsg->ept);
	apusys_power->rx_rpmsg_device = NULL;
}

static int apu_power_tx_callback(struct rpmsg_device *rpdev, void *data,
				 int len, void *priv, u32 src)
{
	struct device *dev = &rpdev->dev;
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);

	if (!len) {
		dev_err(dev, "apu power rpmsg received empty rply");
		complete(&power_rpmsg->comp);
		return -EINVAL;
	}

	memcpy(&power_rpmsg->ipi_rply, data, sizeof(struct power_ipi_cmd_reply));
	complete(&power_rpmsg->comp);

	return 0;
}

static int apu_power_tx_probe(struct rpmsg_device *rpdev)
{
	struct device *dev = &rpdev->dev;
	struct rpmsg_channel_info chinfo = {};
	struct rpmsg_endpoint *ept;
	struct apu_power_rpmsg *power_rpmsg;

	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apusys_power_device *apusys_power = tx_to_apusys_power(rpdrv);

	power_rpmsg = devm_kzalloc(dev, sizeof(struct apu_power_rpmsg), GFP_KERNEL);
	if (!power_rpmsg)
		return -ENOMEM;

	strscpy(chinfo.name, rpdev->id.name, RPMSG_NAME_SIZE);
	chinfo.src = rpdev->src;
	chinfo.dst = RPMSG_ADDR_ANY;
	ept = rpmsg_create_ept(rpdev, apu_power_tx_callback, NULL, chinfo);
	if (!ept) {
		dev_err(dev, "failed to create ept\n");
		return -ENODEV;
	}

	init_completion(&power_rpmsg->comp);
	mutex_init(&power_rpmsg->lock);
	power_rpmsg->ept = ept;
	power_rpmsg->rpdev = rpdev;
	power_rpmsg->initialized = 1;
	memset(&power_rpmsg->ipi_rply, 0x0, sizeof(struct power_ipi_cmd_reply));
	dev_set_drvdata(dev, power_rpmsg);

	apusys_power->tx_rpmsg_device = rpdev;
	//apu_power_tx_dev = power_rpmsg;

	return 0;
}

static void apu_power_tx_remove(struct rpmsg_device *rpdev)
{
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apusys_power_device *apusys_power = tx_to_apusys_power(rpdrv);

	rpmsg_destroy_ept(power_rpmsg->ept);	
	apusys_power->tx_rpmsg_device = NULL;
}

static const struct of_device_id apupwr_tx_rpmsg_of_match[] = {
	{ .compatible = "mediatek,apupwr-tx-rpmsg"},
	{},
};

static const struct of_device_id apupwr_rx_rpmsg_of_match[] = {
	{ .compatible = "mediatek,apupwr-rx-rpmsg"},
	{},
};

static struct rpmsg_driver pwr_tx_rpmsg_drv = {
	.drv = {
		.name = "apupwr-tx-rpmsg",
		.owner = THIS_MODULE,
		.of_match_table = apupwr_tx_rpmsg_of_match,
	},
	.probe = apu_power_tx_probe,
	.remove = apu_power_tx_remove,
};

static struct rpmsg_driver pwr_rx_rpmsg_drv = {
	.drv = {
		.name = "apupwr-rx-rpmsg",
		.owner = THIS_MODULE,
		.of_match_table = apupwr_rx_rpmsg_of_match,
	},
	.probe = apu_power_rx_probe,
	.remove = apu_power_rx_remove,
};

void change_log_level_remote(
		struct apusys_power_device *apusys_power,
		int level)
{
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	memset(&pwr_cmd, 0, sizeof(struct power_cmd_AP));
	memset(&data0, 0, sizeof(uint32_t));
	memset(&data1, 0, sizeof(uint32_t));

	pwr_cmd.req_id = CHANGE_LOG_LEVEL;
	data0 = level;
	power_wrapper_send(apusys_power, &pwr_cmd, &data0, &data1);
}

#if 1
void power_notify_uP_opp_limit(
		struct apusys_power_device *apusys_power,
		enum request_id_AP req)
{
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	memset(&pwr_cmd, 0, sizeof(struct power_cmd_AP));
	memset(&data0, 0, sizeof(uint32_t));
	memset(&data1, 0, sizeof(uint32_t));

	pwr_cmd.req_id = req;
	switch (pwr_cmd.req_id) {
	case OPP_LIMIT_THERM:
	case OPP_LIMIT_FIX_OPP:
	case OPP_LIMIT_DVFS_DEBUG:
		break;
	default:
		pr_err("%s invalid request id:%d\n",
				__func__, pwr_cmd.req_id);
		return;
	}

	power_wrapper_send(apusys_power, &pwr_cmd, &data0, &data1);
}
#endif

#if 0
void sync_stat_from_uP(void)
{
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	memset(&pwr_cmd, 0, sizeof(struct power_cmd_AP));
	memset(&data0, 0, sizeof(uint32_t));
	memset(&data1, 0, sizeof(uint32_t));

	pwr_cmd.req_id = DVFS_STAT_UPDATE;
	pwr_cmd.need_handle_ack = 1;

#if LOCAL_DEBUG
	LOG_DBG("%s before power_cmd:%u, data0: 0x%x, data1: 0x%x\n",
					__func__, pwr_cmd, data0, data1);
	dump_apusys_dvfs_opps_st();
#endif

	power_wrapper_send(&pwr_cmd, &data0, &data1);

#if LOCAL_DEBUG
	LOG_DBG("%s after power_cmd:%u, data0: 0x%x, data1: 0x%x\n",
					__func__, pwr_cmd, data0, data1);
	dump_apusys_dvfs_opps_st();
#endif
}
#endif

#if 0
void debug_power_wrapper(uint8_t start)
{
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	memset(&pwr_cmd, 0, sizeof(struct power_cmd_AP));
	memset(&data0, 0, sizeof(uint32_t));
	memset(&data1, 0, sizeof(uint32_t));

	pwr_cmd.req_id = STRESS_TEST;

	if (start)
		data0 = 0x1;
	else
		data0 = 0x0;

	power_wrapper_send(&pwr_cmd, &data0, &data1);
}
EXPORT_SYMBOL(debug_power_wrapper);
#endif

#if 0
static struct kobject *root_dir;
static ssize_t ulog_show(struct kobject *kobj, struct kobj_attribute *attr,
			 char *buf)
{
	uint64_t level = 0;

	sprintf(buf, "%d", level);
	pr_info("%s, level= %d\n", __func__, (uint32_t)level);

	return 0;
}

static ssize_t ulog_store(struct kobject *kobj, struct kobj_attribute *attr,
			  const char *cmd, size_t count)
{
	uint64_t ret = 0;
	int level = 0;

	ret = kstrtoint(cmd, 10, &level);

	if (!ret) {
		pr_info("%s, level= %d\n", __func__, (uint32_t)level);
		change_log_level_remote(level);
	} else {
		pr_info("%s[%d]: get invalid cmd\n", __func__, __LINE__);
	}
	return count;

}

static struct kobj_attribute ulog = {
	.attr = {
		.name = "ulog",
		.mode = 0644,
	},
	.show = ulog_show,
	.store = ulog_store,
};

static int apupwr_remote_sysfs_init(void)
{
	int ret = 0;

	pr_info("%s\n", __func__);

	/* create /sys/kernel/apupwr */
	root_dir = kobject_create_and_add("apupwr", kernel_kobj);
	if (!root_dir) {
		pr_info("%s kobject_create_and_add fail for mvpu, ret %d\n",
			__func__, ret);
		return -EINVAL;
	}

	ret = sysfs_create_file(root_dir, &ulog.attr);

	return ret;
}

static void apupwr_remote_sysfs_exit(void)
{
	kobject_put(root_dir);
}
#endif

//int power_remote_init(struct apusys_core_info *apu_core_info)
int power_remote_init(struct apusys_power_device *apusys_power)
{
	int ret;

	apusys_power->tx_rpmsg_driver = pwr_tx_rpmsg_drv;
	ret = register_rpmsg_driver(&apusys_power->tx_rpmsg_driver);
	if (ret)
		pr_info("failed to register pwr_tx_rpmsg_drv \n");


	apusys_power->rx_rpmsg_driver = pwr_rx_rpmsg_drv;
	ret = register_rpmsg_driver(&apusys_power->rx_rpmsg_driver);
	if (ret)
		pr_info("failed to register mdla_rpmsg_rx_drv \n");
	

#if LOCAL_DEBUG
	dump_apusys_dvfs_opps_st_size();
#endif

	//apupwr_remote_sysfs_init();

	return 0;
}
EXPORT_SYMBOL(power_remote_init);

void power_remote_exit(struct apusys_power_device *apusys_power)
{
	unregister_rpmsg_driver(&apusys_power->tx_rpmsg_driver);
	unregister_rpmsg_driver(&apusys_power->rx_rpmsg_driver);
	//apupwr_remote_sysfs_exit();
}
EXPORT_SYMBOL(power_remote_exit);

