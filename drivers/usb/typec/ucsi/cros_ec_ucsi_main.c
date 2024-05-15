// SPDX-License-Identifier: GPL-2.0
/*
 * UCSI driver for ChromeOS EC
 *
 * Copyright 2024 Google LLC.
 */

#include <linux/container_of.h>
#include <linux/dev_printk.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_usbpd_notify.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/wait.h>

#define CREATE_TRACE_POINTS
#include "ucsi.h"
#include "cros_ec_ucsi_trace.h"
#include "cros_ec_ucsi_nl.h"

/* MAX_EC_DATA_SIZE is the number of bytes that can be read from or written to
 * in the UCSI data structure using a single host command to the EC.
 */
#define MAX_EC_DATA_SIZE	256

/* WRITE_TMO_MS is the time within which a cmd complete or ack notification must
 * arrive after a command is sent to the PPM.
 */
#define WRITE_TMO_MS	500

struct cros_ucsi_data {
	struct device *dev;
	struct ucsi *ucsi;

	struct cros_ec_device *ec;
	struct notifier_block nb;
	struct work_struct work;

	struct completion complete;
	unsigned long flags;
};

static int ucsi_sniffer;
module_param(ucsi_sniffer, int, 0644);
MODULE_PARM_DESC(ucsi_sniffer, "enable/disable UCSI message sniffer (0 = disabled (default), 1 = enabled");

#ifdef CONFIG_TRACING

static const char * const ucsi_cmd_strs[] = {
	[0]				= "Unknown command",
	[UCSI_PPM_RESET]		= "PPM_RESET",
	[UCSI_CANCEL]			= "CANCEL",
	[UCSI_CONNECTOR_RESET]		= "CONNECTOR_RESET",
	[UCSI_ACK_CC_CI]		= "ACK_CC_CI",
	[UCSI_SET_NOTIFICATION_ENABLE]	= "SET_NOTIFICATION_ENABLE",
	[UCSI_GET_CAPABILITY]		= "GET_CAPABILITY",
	[UCSI_GET_CONNECTOR_CAPABILITY]	= "GET_CONNECTOR_CAPABILITY",
	[UCSI_SET_UOM]			= "SET_UOM",
	[UCSI_SET_UOR]			= "SET_UOR",
	[UCSI_SET_PDM]			= "SET_PDM",
	[UCSI_SET_PDR]			= "SET_PDR",
	[UCSI_GET_ALTERNATE_MODES]	= "GET_ALTERNATE_MODES",
	[UCSI_GET_CAM_SUPPORTED]	= "GET_CAM_SUPPORTED",
	[UCSI_GET_CURRENT_CAM]		= "GET_CURRENT_CAM",
	[UCSI_SET_NEW_CAM]		= "SET_NEW_CAM",
	[UCSI_GET_PDOS]			= "GET_PDOS",
	[UCSI_GET_CABLE_PROPERTY]	= "GET_CABLE_PROPERTY",
	[UCSI_GET_CONNECTOR_STATUS]	= "GET_CONNECTOR_STATUS",
	[UCSI_GET_ERROR_STATUS]		= "GET_ERROR_STATUS",
};

const char *ucsi_cmd_str(u64 raw_cmd)
{
	u8 cmd = raw_cmd & GENMASK(7, 0);

	return ucsi_cmd_strs[(cmd >= ARRAY_SIZE(ucsi_cmd_strs)) ? 0 : cmd];
}

const char *ucsi_offset_str(u16 offset)
{
	switch (offset) {
	case UCSI_VERSION:
		return "VER";
	case UCSI_CCI:
		return "CCI";
	case UCSI_CONTROL:
		return "CTRL";
	case UCSI_MESSAGE_IN:
		return "MSG_IN";
	case UCSI_MESSAGE_OUT:
		return "MSG_OUT";
	case UCSIv2_MESSAGE_OUT:
		return "MSG_OUTv2";
	default:
		return "UNKNOWN";
	}
}

#endif

static int cros_ucsi_read(struct ucsi *ucsi, unsigned int offset, void *val,
			  size_t val_len)
{
	struct cros_ucsi_data *udata = ucsi_get_drvdata(ucsi);
	struct ec_params_ucsi_ppm_get req = {
		.offset = offset,
		.size = val_len,
	};
	int ret;

	if (val_len > MAX_EC_DATA_SIZE) {
		dev_err(udata->dev, "Can't read %zu bytes. Too big.", val_len);
		return -EINVAL;
	}

	ret = cros_ec_cmd(udata->ec, 0, EC_CMD_UCSI_PPM_GET,
			  &req, sizeof(req), val, val_len);
	if (ret < 0) {
		dev_warn(udata->dev, "Failed to send EC message UCSI_PPM_GET: error=%d", ret);
		return ret;
	}

	if (ucsi_sniffer)
		nl_cros_ec_bcast_msg(NL_CROS_EC_TO_PPM, NL_CROS_EC_RD, offset,
				     val, val_len);
	trace_cros_ec_opm_to_ppm_rd(offset, val, val_len);
	return 0;
}

static int cros_ucsi_async_write(struct ucsi *ucsi, unsigned int offset,
				 const void *val, size_t val_len)
{
	struct cros_ucsi_data *udata = ucsi_get_drvdata(ucsi);
	struct ec_params_ucsi_ppm_set *req;
	size_t req_len;
	int ret;

	if (val_len > MAX_EC_DATA_SIZE) {
		dev_err(udata->dev, "Can't write %zu bytes. Too big.", val_len);
		return -EINVAL;
	}

	req_len = sizeof(struct ec_params_ucsi_ppm_set) + val_len;
	req = kzalloc(req_len, GFP_KERNEL);
	if (!req)
		return -ENOMEM;
	req->offset = offset;
	memcpy(req->data, val, val_len);
	ret = cros_ec_cmd(udata->ec, 0, EC_CMD_UCSI_PPM_SET,
			  req, req_len, NULL, 0);
	kfree(req);

	if (ret < 0) {
		dev_warn(udata->dev, "Failed to send EC message UCSI_PPM_SET: error=%d", ret);
		return ret;
	}

	if (ucsi_sniffer)
		nl_cros_ec_bcast_msg(NL_CROS_EC_TO_PPM, NL_CROS_EC_WR, offset,
				     val, val_len);
	trace_cros_ec_opm_to_ppm_wr(offset, val, val_len);
	return 0;
}

static int cros_ucsi_sync_write(struct ucsi *ucsi, unsigned int offset,
				const void *val, size_t val_len)
{
	struct cros_ucsi_data *udata = ucsi_get_drvdata(ucsi);
	bool ack = UCSI_COMMAND(*(u64 *)val) == UCSI_ACK_CC_CI;
	int ret;

	if (ack)
		set_bit(ACK_PENDING, &udata->flags);
	else
		set_bit(COMMAND_PENDING, &udata->flags);

	ret = cros_ucsi_async_write(ucsi, offset, val, val_len);
	if (ret)
		goto err;

	if (!wait_for_completion_timeout(&udata->complete, WRITE_TMO_MS)) {
		ret = -ETIMEDOUT;
		goto err;
	}

	return 0;
err:
	if (ack)
		clear_bit(ACK_PENDING, &udata->flags);
	else
		clear_bit(COMMAND_PENDING, &udata->flags);
	return ret;
}

struct ucsi_operations cros_ucsi_ops = {
	.read = cros_ucsi_read,
	.async_write = cros_ucsi_async_write,
	.sync_write = cros_ucsi_sync_write,
};

static void cros_ucsi_work(struct work_struct *work)
{
	struct cros_ucsi_data *udata = container_of(work, struct cros_ucsi_data, work);
	u32 cci;

	if (ucsi_sniffer)
		nl_cros_ec_bcast_msg(NL_CROS_EC_TO_OPM, 0, 0, NULL, 0);
	trace_cros_ec_ppm_to_opm(0);

	if (cros_ucsi_read(udata->ucsi, UCSI_CCI, &cci, sizeof(cci)))
		return;

	if (UCSI_CCI_CONNECTOR(cci))
		ucsi_connector_change(udata->ucsi, UCSI_CCI_CONNECTOR(cci));

	if (cci & UCSI_CCI_ACK_COMPLETE &&
		test_and_clear_bit(ACK_PENDING, &udata->flags))
		complete(&udata->complete);
	if (cci & UCSI_CCI_COMMAND_COMPLETE &&
		test_and_clear_bit(COMMAND_PENDING, &udata->flags))
		complete(&udata->complete);
}

static int cros_ucsi_event(struct notifier_block *nb,
			   unsigned long host_event, void *_notify)
{
	struct cros_ucsi_data *udata = container_of(nb, struct cros_ucsi_data, nb);

	if (!(host_event & PD_EVENT_PPM))
		return NOTIFY_OK;

	dev_dbg(udata->dev, "UCSI notification received");
	flush_work(&udata->work);
	schedule_work(&udata->work);

	return NOTIFY_OK;
}

static void cros_ucsi_destroy(struct cros_ucsi_data *udata)
{
	cros_usbpd_unregister_notify(&udata->nb);
	cancel_work_sync(&udata->work);
	ucsi_destroy(udata->ucsi);
}

static int cros_ucsi_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cros_ec_dev *ec_data = dev_get_drvdata(dev->parent);
	struct cros_ucsi_data *udata;
	int ret;

	udata = devm_kzalloc(dev, sizeof(*udata), GFP_KERNEL);
	if (!udata)
		return -ENOMEM;

	udata->dev = dev;

	udata->ec = ec_data->ec_dev;
	if (!udata->ec) {
		dev_err(dev, "couldn't find parent EC device");
		return -ENODEV;
	}

	platform_set_drvdata(pdev, udata);

	INIT_WORK(&udata->work, cros_ucsi_work);
	init_completion(&udata->complete);

	udata->ucsi = ucsi_create(dev, &cros_ucsi_ops);
	if (IS_ERR(udata->ucsi)) {
		dev_err(dev, "failed to allocate UCSI instance");
		return PTR_ERR(udata->ucsi);
	}

	ucsi_set_drvdata(udata->ucsi, udata);

	udata->nb.notifier_call = cros_ucsi_event;
	ret = cros_usbpd_register_notify(&udata->nb);
	if (ret) {
		dev_err(dev, "failed to register notifier: error=%d", ret);
		ucsi_destroy(udata->ucsi);
		return ret;
	}

	ret = ucsi_register(udata->ucsi);
	if (ret) {
		dev_err(dev, "failed to register UCSI: error=%d", ret);
		cros_ucsi_destroy(udata);
		return ret;
	}

	ret = nl_cros_ec_register();
	if (ret) {
		dev_err(dev, "failed to register netlink: error=%d", ret);
		cros_ucsi_destroy(udata);
		return ret;
	}

	return 0;
}

static int cros_ucsi_remove(struct platform_device *dev)
{
	struct cros_ucsi_data *udata = platform_get_drvdata(dev);

	nl_cros_ec_unregister();
	ucsi_unregister(udata->ucsi);
	cros_ucsi_destroy(udata);
	return 0;
}

static int __maybe_unused cros_ucsi_suspend(struct device *dev)
{
	struct cros_ucsi_data *udata = dev_get_drvdata(dev);

	cancel_work_sync(&udata->work);

	return 0;
}

static int __maybe_unused cros_ucsi_resume(struct device *dev)
{
	struct cros_ucsi_data *udata = dev_get_drvdata(dev);

	return ucsi_resume(udata->ucsi);
}

static SIMPLE_DEV_PM_OPS(cros_ucsi_pm_ops, cros_ucsi_suspend,
			 cros_ucsi_resume);

static const struct platform_device_id cros_ucsi_id[] = {
	{ KBUILD_MODNAME, 0 },
	{}
};
MODULE_DEVICE_TABLE(platform, cros_ucsi_id);

static struct platform_driver cros_ucsi_driver = {
	.driver = {
		.name = KBUILD_MODNAME,
		.pm = &cros_ucsi_pm_ops,
	},
	.id_table = cros_ucsi_id,
	.probe = cros_ucsi_probe,
	.remove = cros_ucsi_remove,
};

module_platform_driver(cros_ucsi_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("UCSI driver for ChromeOS EC");
