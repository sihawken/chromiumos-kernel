// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/pm_runtime.h>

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
	APUTOP_POWER_OFF	= 0,
	APUTOP_POWER_ON		= 1,
};

enum {
	DPIDLE_UNLOCK_MDW	= 0x5a5a0000,
	DPIDLE_LOCK_MDW		= 0x5a5a0001,
	DPIDLE_POWEROFF_APUTOP	= 0x5a5a0002,
};

struct dpidle_msg {
	uint32_t cmd;
	uint32_t ack;
};

static struct dpidle_msg dpidle_msg_recv;
static struct mutex aputop_power_lock;
static bool aputop_power_status = APUTOP_POWER_ON;
static struct device *power_dev; // FIXME

void apu_dpidle_power_on_aputop(void)
{
	mutex_lock(&aputop_power_lock);
	if (aputop_power_status != APUTOP_POWER_ON) {
		ipi_drv_info("power on\n");
		pm_runtime_get(power_dev);
		aputop_power_status = APUTOP_POWER_ON;
	}
	mutex_unlock(&aputop_power_lock);
}

static void apu_dpidle_msg_handler(u32 id, void *priv, void *data, u32 len)
{
	struct device *dev = priv;
	struct dpidle_msg dpidle_msg_send;
	int ret, status;

	switch (dpidle_msg_recv.cmd) {
	case DPIDLE_LOCK_MDW:
		/* TODO: lock sysfs(rpmsg) also here ? */
		ipi_drv_info("receive lock mdw cmd\n");

		status = mdw_dev_lock();

		dpidle_msg_send.cmd = DPIDLE_LOCK_MDW;
		dpidle_msg_send.ack = status;
		ret = apu_ctrl_send_msg(DEEP_IDLE_ID, &dpidle_msg_send,
					sizeof(dpidle_msg_send), 0);
		if (ret) {
			ipi_drv_err("failed to reply mdw lock msg, ret=%d\n",
				    ret);
		}
		return;

	case DPIDLE_UNLOCK_MDW:
		ipi_drv_info("receive unlock mdw cmd\n");

		status = mdw_dev_unlock();

		dpidle_msg_send.cmd = DPIDLE_UNLOCK_MDW;
		dpidle_msg_send.ack = status;
		ret = apu_ctrl_send_msg(DEEP_IDLE_ID, &dpidle_msg_send,
					sizeof(dpidle_msg_send), 0);
		if (ret) {
			ipi_drv_err("failed to reply mdw unlock msg, ret=%d\n",
				    ret);
		}
		return;

	case DPIDLE_POWEROFF_APUTOP:
		ipi_drv_info("receive power off aputop cmd\n");

		mutex_lock(&aputop_power_lock);

		ret = pm_runtime_put_sync(dev);
		//status = aputop_power_off();
		if (ret) {
			ipi_drv_err("aputop power off failed, ret=%d\n", ret);
			/* error handling ? */
			return;
		}

		aputop_power_status = APUTOP_POWER_OFF;

		mutex_unlock(&aputop_power_lock);

		ret = mdw_dev_unlock();
		if (ret) {
			ipi_drv_err("failed to unlock middleware, ret=%d\n",
				    ret);
		}

		return;

	default:
		ipi_drv_err("unrecognized deep idle cmd (0x%08x)\n",
			    dpidle_msg_send.cmd);
	}
}

int apu_dpidle_init(struct rpmsg_device *rpdev)
{
	struct device *dev = &rpdev->dev, *apupower_dev;
	struct mtk_apu *apu = dev_get_drvdata(dev->parent);
	int ret;

	apu = dev_get_drvdata(dev->parent);
	apupower_dev = apu->power_dev;

	pr_info("%s: apu=%p, power_dev=%p\n", __func__, apu, apu->power_dev);

	mutex_init(&aputop_power_lock);

	ret = apu_ctrl_register_channel(DEEP_IDLE_ID, apu_dpidle_msg_handler,
					apu->power_dev,
					(void *)&dpidle_msg_recv,
					sizeof(dpidle_msg_recv));
	if (ret) {
		ipi_drv_err("failed to register power down message, ret=%d\n",
			    ret);
	}

	power_dev = apu->power_dev;

	return ret;
}

void apu_dpidle_exit(void)
{
	apu_ctrl_unregister_channel(DEEP_IDLE_ID);
}

