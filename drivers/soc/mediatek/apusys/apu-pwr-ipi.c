// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/completion.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_device.h>
#include <linux/rpmsg.h>

#include "apu_top.h"
#include "apu-pwr.h"

#define to_rpmsg_driver(__drv) container_of(__drv, struct rpmsg_driver, drv)
#define tx_to_apu_power(__d) \
	container_of(__d, struct apu_power, tx_rpmsg_driver)

struct apu_power_rpmsg {
	struct rpmsg_endpoint *ept;
	struct rpmsg_device *rpdev;
	struct mutex lock;
	struct completion comp;
	enum apupwr_rpmsg_cmd curr_rpmsg_cmd;
	int initialized;
};

enum apupwr_rpmsg_cmd get_curr_rpmsg_cmd(struct apu_power *apupwr)
{
	struct rpmsg_device *rpdev = apupwr->tx_rpmsg_device;
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);

	if (!power_rpmsg || !power_rpmsg->initialized) {
		dev_err(&rpdev->dev, "%s: rpmsg not valid\n", __func__);
		return APUPWR_RPMSG_CMD_MAX;
	}

	return power_rpmsg->curr_rpmsg_cmd;
}

int apu_power_tx_send(struct apu_power *apupwr,
		      struct apupwr_rpmsg_data *rpmsg_data,
		      int timeout)
{
	struct rpmsg_device *rpdev = apupwr->tx_rpmsg_device;
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	int ret = 0;

	if (!power_rpmsg || !power_rpmsg->initialized) {
		dev_err(&rpdev->dev, "%s: rpmsg not valid\n", __func__);
		ret = -EINVAL;
		return ret;
	}

	mutex_lock(&power_rpmsg->lock);
	reinit_completion(&power_rpmsg->comp);

	power_rpmsg->curr_rpmsg_cmd = rpmsg_data->cmd;
	ret = rpmsg_send(power_rpmsg->ept, (void*)rpmsg_data,
			 sizeof(struct apupwr_rpmsg_data));

	if (ret) {
		dev_err(&rpdev->dev,
			"%s: failed to send msg to remote, ret=%d\n",
			__func__, ret);
		goto out;
	}

	if (timeout > 0) {
		ret = wait_for_completion_interruptible_timeout(
				&power_rpmsg->comp,
				msecs_to_jiffies(timeout));

		if (ret <= 0) {
			dev_err(&rpdev->dev,
				"%s waiting for ack interrupted or timeout, ret=%d\n",
				__func__, ret);
			goto out;
		}
	}

out:
	mutex_unlock(&power_rpmsg->lock);
	return ret;
}

static int apu_power_tx_callback(struct rpmsg_device *rpdev, void *data,
		int len, void *priv, u32 src)
{
	struct device *dev = &rpdev->dev;
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apu_power *apupwr = tx_to_apu_power(rpdrv);
	int ret = 0;

	if (!len) {
		dev_err(dev, "apu power rpmsg received empty rply");
		complete(&power_rpmsg->comp);
		return -EINVAL;
	}

	if (apupwr->plat_data != NULL &&
	    apupwr->plat_data->plat_rpmsg_callback != NULL) {
		ret = apupwr->plat_data->plat_rpmsg_callback(
					(int)power_rpmsg->curr_rpmsg_cmd,
					data, len, priv, src);
	}
	complete(&power_rpmsg->comp);
	return ret;
}

void test_ipi_wakeup_apu(struct apu_power *apupwr)
{
	struct apupwr_rpmsg_data rpmsg_data;

	pr_info("%s ++\n", __func__);
	memset(&rpmsg_data, 0, sizeof(struct apupwr_rpmsg_data));
	rpmsg_data.cmd = APUPWR_CURR_STATUS;
	rpmsg_data.data0 = 0x0; // pseudo data
	apu_power_tx_send(apupwr, &rpmsg_data, 100);
	pr_info("%s --\n", __func__);
}

static int apu_power_tx_probe(struct rpmsg_device *rpdev)
{
	struct device *dev = &rpdev->dev;
	struct rpmsg_channel_info chinfo = {};
	struct rpmsg_endpoint *ept;
	struct apu_power_rpmsg *power_rpmsg;
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apu_power *apupwr = tx_to_apu_power(rpdrv);

	dev_info(dev, "%s: name=%s, src=%d\n", __func__,
			rpdev->id.name, rpdev->src);

	power_rpmsg = devm_kzalloc(dev,
				   sizeof(struct apu_power_rpmsg), GFP_KERNEL);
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

	dev_set_drvdata(dev, power_rpmsg);
	apupwr->tx_rpmsg_device = rpdev;

	return 0;
}

static void apu_power_tx_remove(struct rpmsg_device *rpdev)
{
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apu_power *apupwr = tx_to_apu_power(rpdrv);

	rpmsg_destroy_ept(power_rpmsg->ept);
	apupwr->tx_rpmsg_device = NULL;
}


static const struct of_device_id apupwr_tx_rpmsg_of_match[] = {
	{ .compatible = "mediatek,apupwr-tx-rpmsg", },
	{ },
};

static struct rpmsg_driver pwr_tx_rpmsg_drv = {
	.drv	= {
		.name	= "apupwr-tx-rpmsg",
		.owner = THIS_MODULE,
		.of_match_table = apupwr_tx_rpmsg_of_match,
	},
	.probe = apu_power_tx_probe,
	.remove = apu_power_tx_remove,
};

int apu_power_ipi_init(struct apu_power *apupwr)
{
        apupwr->tx_rpmsg_driver = pwr_tx_rpmsg_drv;
	return register_rpmsg_driver(&apupwr->tx_rpmsg_driver);
}

void apu_power_ipi_exit(struct apu_power *apupwr)
{
	unregister_rpmsg_driver(&apupwr->tx_rpmsg_driver);
}
