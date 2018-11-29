/*
 * ChromeOS EC multi-function device (SPI)
 *
 * Copyright (C) 2012 Google, Inc
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/remoteproc.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/platform_data/mtk_rproc.h>

/**
 * TODO...
 * struct cros_ec_spi - information about a SPI-connected EC
 *
 * @spi: SPI device we are connected to
 * @last_transfer_ns: time that we last finished a transfer, or 0 if there
 *	if no record
 * @start_of_msg_delay: used to set the delay_usecs on the spi_transfer that
 *      is sent when we want to turn on CS at the start of a transaction.
 * @end_of_msg_delay: used to set the delay_usecs on the spi_transfer that
 *      is sent when we want to turn off CS at the end of a transaction.
 */
struct cros_ec_scp {
	struct platform_device *scp_pdev;
	struct rproc *rproc;
	struct completion	xfer_completion;
};

/**
 * cros_ec_cmd_xfer_scp - Transfer a message over IPI and receive the reply
 *
 * @ec_dev: ChromeOS EC device
 * @ec_msg: Message to transfer
 */
static int cros_ec_cmd_xfer_scp(struct cros_ec_device *ec_dev,
				struct cros_ec_command *ec_msg) {
	// TODO: cmd_xfer is for old ec proto version, do we need to support it?
	return -EINVAL;
}

/**
 * cros_ec_pkt_xfer_scp - Transfer a packet over SPI and receive the reply
 *
 * @ec_dev: ChromeOS EC device
 * @ec_msg: Message to transfer
 */
static int cros_ec_pkt_xfer_scp(struct cros_ec_device *ec_dev,
				struct cros_ec_command *ec_msg)
{
	struct ec_host_response *response;
	struct cros_ec_scp *ec_scp = ec_dev->priv;
	struct platform_device *scp_pdev = ec_scp->scp_pdev;
	int len;
	u8 *ptr;
	u8 sum;
	int ret;
	int i;
	unsigned long long ms;

	ec_msg->result = 0;
	len = cros_ec_prepare_tx(ec_dev, ec_msg);
	dev_dbg(ec_dev->dev, "prepared, len=%d\n", len);

	reinit_completion(&ec_scp->xfer_completion);

	ret = scp_ipi_send(scp_pdev, IPI_HOST_CMD, ec_dev->dout, len, 1);

	if (ret) {
		dev_err(ec_dev->dev, "IPI send failed\n");
		return ret;
	}
	
	// TODO: How long should we wait?
	ms = wait_for_completion_timeout(&ec_scp->xfer_completion,
			msecs_to_jiffies(200));

	if (ms == 0) {
		dev_err(ec_dev->dev, "IPI transfer timed out\n");
		return -ETIMEDOUT;
	}

	ptr = ec_dev->din;

	/* check response error code */
	response = (struct ec_host_response *)ptr;
	ec_msg->result = response->result;

	ret = cros_ec_check_result(ec_dev, ec_msg);
	if (ret)
		goto exit;

	len = response->data_len;
	sum = 0;
	if (len > ec_msg->insize) {
		dev_err(ec_dev->dev, "packet too long (%d bytes, expected %d)",
			len, ec_msg->insize);
		ret = -EMSGSIZE;
		goto exit;
	}

	for (i = 0; i < sizeof(*response); i++)
		sum += ptr[i];

	/* copy response packet payload and compute checksum */
	memcpy(ec_msg->data, ptr + sizeof(*response), len);
	for (i = 0; i < len; i++)
		sum += ec_msg->data[i];

	if (sum) {
		dev_err(ec_dev->dev,
			"bad packet checksum, calculated %x\n",
			sum);
		ret = -EBADMSG;
		goto exit;
	}

	ret = len;
exit:
	// TODO: Is this needed for SCP?
	if (ec_msg->command == EC_CMD_REBOOT_EC)
		msleep(EC_REBOOT_DELAY_MS);

	return ret;
}

static void cros_ec_scp_handle_ipi(void *data, unsigned int len, void *priv) {
	struct cros_ec_device *ec_dev = priv;
	struct cros_ec_scp *ec_scp = ec_dev->priv;

	if (len > ec_dev->din_size) {
		// TODO: What to do if the received len is too large??
		return;
	}

	// TODO: Eliminate this copy?
	memcpy(ec_dev->din, data, len);
	complete(&ec_scp->xfer_completion);
}

static int cros_ec_scp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct platform_device *scp_pdev;
	struct cros_ec_device *ec_dev;
	phandle rproc_phandle;
	struct rproc *scp_rproc;
	int ret;

	struct cros_ec_scp *ec_scp;

	dev_err(dev, "in cros_ec_scp_probe\n");

	scp_pdev = scp_get_plat_device(pdev);
	if (!scp_pdev) {
		dev_err(dev, "could not get scp platform device");
		return -EPROBE_DEFER;
	}

	if (of_property_read_u32(dev->of_node, "mediatek,rproc", &rproc_phandle)) {
		dev_err(&pdev->dev, "could not get rproc phandle\n");
		return -ENODEV;
	}

	scp_rproc = rproc_get_by_phandle(rproc_phandle);
	if (!scp_rproc) {
		dev_err(&pdev->dev, "could not get rproc handle\n");
		return -EPROBE_DEFER;
	}

	dev_info(dev, "cros_ec_scp probed! yay!");

	ec_dev = devm_kzalloc(dev, sizeof(*ec_dev), GFP_KERNEL);
	if (!ec_dev)
		return -ENOMEM;

	ec_scp = devm_kzalloc(dev, sizeof(*ec_scp), GFP_KERNEL);
	if (ec_scp == NULL)
		return -ENOMEM;

	ec_scp->rproc = scp_rproc;
	ec_scp->scp_pdev = scp_pdev;
	init_completion(&ec_scp->xfer_completion);

	ret = rproc_boot(ec_scp->rproc);
	if (ret) {
		return ret;
	}

	ec_dev->dev = dev;
	ec_dev->priv = ec_scp;

	ret = scp_ipi_register(scp_pdev, IPI_HOST_CMD, cros_ec_scp_handle_ipi,
			"scp_host_command", ec_dev);
	if (ret) {
		return ret;
	}
	// TODO: Fill these fields.
	/* ec_dev->irq = spi->irq; */
	ec_dev->cmd_xfer = cros_ec_cmd_xfer_scp;
	ec_dev->pkt_xfer = cros_ec_pkt_xfer_scp;
	ec_dev->phys_name = dev_name(&scp_pdev->dev);
	ec_dev->din_size = sizeof(struct ec_host_response) +
			   sizeof(struct ec_response_get_protocol_info);
	ec_dev->dout_size = sizeof(struct ec_host_request);
	platform_set_drvdata(pdev, ec_dev);

	ret = cros_ec_register(ec_dev);
	if (ret) {
		dev_err(dev, "cannot register EC\n");
		return ret;
	}

	return 0;
}

static int cros_ec_scp_remove(struct platform_device *pdev)
{
	struct cros_ec_device *ec_dev = platform_get_drvdata(pdev);
	struct cros_ec_scp *ec_scp = ec_dev->priv;

	cros_ec_remove(ec_dev);
	rproc_shutdown(ec_scp->rproc);

	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int cros_ec_scp_suspend(struct device *dev)
{
	struct cros_ec_device *ec_dev = dev_get_drvdata(dev);

	return cros_ec_suspend(ec_dev);
}

static int cros_ec_scp_resume(struct device *dev)
{
	struct cros_ec_device *ec_dev = dev_get_drvdata(dev);

	return cros_ec_resume(ec_dev);
}

static SIMPLE_DEV_PM_OPS(cros_ec_scp_pm_ops, cros_ec_scp_suspend,
			 cros_ec_scp_resume);
#endif

static const struct of_device_id cros_ec_scp_of_match[] = {
	{ .compatible = "google,cros-ec-scp", },
	{ /* sentinel */ },
};
MODULE_DEVICE_TABLE(of, cros_ec_scp_of_match);

static struct platform_driver cros_ec_driver_scp = {
	.driver	= {
		.name	= "cros-ec-scp",
		.of_match_table = of_match_ptr(cros_ec_scp_of_match),
		.pm	= &cros_ec_scp_pm_ops,
	},
	.probe		= cros_ec_scp_probe,
	.remove		= cros_ec_scp_remove,
};

module_platform_driver(cros_ec_driver_scp);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("ChromeOS EC multi function device (SCP)");
