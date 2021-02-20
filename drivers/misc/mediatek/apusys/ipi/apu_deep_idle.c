// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/mutex.h>
//#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>
#include <linux/workqueue.h>

#include "apu.h"
#include "apu_ctrl_rpmsg.h"
#include "apu_deep_idle.h"
#include "mdw_export.h"

#define APU_IPI_PREFIX	"[apu_dpidle]"

#define ipi_drv_info(x, args...) \
	pr_info(APU_IPI_PREFIX "%s " x, __func__, ##args)
#define ipi_drv_warn(x, args...) \
	pr_warn(APU_IPI_PREFIX "[warn] %s " x, __func__, ##args)
#define ipi_drv_err(x, args...) \
	pr_err(APU_IPI_PREFIX "[error] %s " x, __func__, ##args)


enum {
	DPIDLE_OK = 0,
	DPIDLE_IDLE_PROCEEDING,
	DPIDLE_SUSPEND_PROCEEDING,
	DPIDLE_MDW_LOCK_FAIL,
	DPIDLE_RPM_PUT_FAIL,
};

struct dpidle_msg {
	uint32_t cmd;
	uint32_t ack;
};

static struct dpidle_msg dpidle_msg_recv, suspend_msg_recv;

static struct device *power_dev; // FIXME

static struct mutex power_lock;

static struct work_struct dpidle_work;

void apu_dpidle_power_on_aputop(void)
{
	if (!pm_runtime_active(power_dev))
		pm_runtime_get_sync(power_dev);
}

static inline void dpidle_send_ack(int ack)
{
	struct dpidle_msg dpidle_msg_send;
	int ret;

	dpidle_msg_send.cmd = 0;
	dpidle_msg_send.ack = ack;
	ret = apu_ctrl_send_msg(DEEP_IDLE_ID, &dpidle_msg_send,
				sizeof(dpidle_msg_send), 0);
	if (ret)
		ipi_drv_err("failed to send dpidle ack msg, ret=%d\n", ret);
}

static int suspend_cnt = 0, idle_cnt = 0;
static void dpidle_work_function(struct work_struct *work)
{
	int ret, lock;

	lock = mutex_trylock(&power_lock);
	if (!lock) {
		ipi_drv_info("power lock on contention. suspend is proceeding.\n");
		dpidle_send_ack(DPIDLE_SUSPEND_PROCEEDING);
		return;
	}

	ipi_drv_info("start idle flow, count=%d\n", idle_cnt);
	ret = mdw_dev_lock();
	if (ret) {
		ipi_drv_info("failed to hold mdw lock\n");
		dpidle_send_ack(DPIDLE_MDW_LOCK_FAIL);
		goto power_unlock;
	}

	ret = pm_runtime_put_sync(power_dev);
	if (ret) {
		ipi_drv_info("failed to enter rpm idle\n", ret);
		dpidle_send_ack(DPIDLE_RPM_PUT_FAIL);
		goto mdw_unlock;
	}

	dpidle_send_ack(DPIDLE_OK);

	/* wait until power down */
	while (pm_runtime_active(power_dev))
		msleep(10);

	ipi_drv_info("end idle flow, count=%d\n", idle_cnt++);
mdw_unlock:
	ret = mdw_dev_unlock();
	if (ret)
		ipi_drv_err("failed to unlock mdw\n");

power_unlock:
	mutex_unlock(&power_lock);
}

static void apu_dpidle_msg_handler(u32 id, void *priv, void *data, u32 len)
{
	schedule_work(&dpidle_work);
}

int apu_dpidle_suspend(void)
{
	int ret;
	struct dpidle_msg suspend_msg;

	ret = mutex_trylock(&power_lock);
	if (!ret) {
		ipi_drv_info("power lock on contention. dpidle is proceeding\n");
		return -EAGAIN;
	}

	ipi_drv_info("start suspend flow, count=%d\n", suspend_cnt);
	ret = mdw_dev_lock();
	if (ret) {
		ipi_drv_info("mdw can't be locked, ret=%d\n", ret);
		goto out;
	}

	if (pm_runtime_suspended(power_dev))
		pm_runtime_get_sync(power_dev);

	ret = apu_ctrl_send_msg(SYSTEM_SUSPEND_ID, &suspend_msg,
				sizeof(suspend_msg), 1000);
	if (ret) {
		ipi_drv_info("failed to send suspend request, ret=%d\n", ret);
		goto unlock_mdw;
	}

	if (suspend_msg_recv.ack != 0) {
		ipi_drv_info("uP side rejects suspend request, ack=%d\n",
			     suspend_msg_recv.ack);
		ret = suspend_msg_recv.ack;
		goto unlock_mdw;
	}

	ret = 0;

out:
	ipi_drv_info("end suspend flow, count=%d\n", suspend_cnt++);
	mutex_unlock(&power_lock);
	return ret;

unlock_mdw:
	if (mdw_dev_unlock() != 0) {
		ipi_drv_err("unlock mdw failed\n");
	}

	mutex_unlock(&power_lock);
	return ret;
}

int apu_dpidle_resume(void)
{
	int ret = 0;

	ret = mdw_dev_unlock();
	if (ret) {
		ipi_drv_err("unlock mdw failed, ret=%d\n");
	}

	return ret;
}

int apu_dpidle_init(struct rpmsg_device *rpdev)
{
	struct device *dev = &rpdev->dev, *apupower_dev;
	struct mtk_apu *apu = dev_get_drvdata(dev->parent);
	int ret;

	apu = dev_get_drvdata(dev->parent);
	apupower_dev = apu->power_dev;

	pr_info("%s: apu=%p, power_dev=%p\n", __func__, apu, apu->power_dev);

	mutex_init(&power_lock);

	INIT_WORK(&dpidle_work, dpidle_work_function);

	ret = apu_ctrl_register_channel(DEEP_IDLE_ID, apu_dpidle_msg_handler,
					apu->power_dev,
					(void *)&dpidle_msg_recv,
					sizeof(dpidle_msg_recv));
	if (ret) {
		ipi_drv_err("failed to register power down message, ret=%d\n",
			    ret);
	}

	ret = apu_ctrl_register_channel(SYSTEM_SUSPEND_ID, NULL, NULL,
					(void *)&suspend_msg_recv,
					sizeof(suspend_msg_recv));
	if (ret) {
		ipi_drv_err("failed to register suspend message, ret=%d\n",
			    ret);
	}

	power_dev = apu->power_dev;

	return ret;
}

void apu_dpidle_exit(void)
{
	apu_ctrl_unregister_channel(DEEP_IDLE_ID);
}

