// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2012-2019, The Linux Foundation. All rights reserved.
 */

#define pr_fmt(fmt)	"[drm-dp] %s: " fmt, __func__

#include <linux/slab.h>
#include <linux/device.h>

#include "dp_extcon.h"

/* DP specific VDM commands */
#define DP_USBPD_VDM_STATUS	0x10
#define DP_USBPD_VDM_CONFIGURE	0x11

/* USBPD-TypeC specific Macros */
#define VDM_VERSION		0x0
#define USB_C_DP_SID		0xFF01

struct dp_extcon_private {
	u32 vdo;
	struct device *dev;
	struct notifier_block extcon_nb;
	struct workqueue_struct *extcon_wq;
	struct work_struct event_work;
	struct usbpd *pd;
	struct dp_usbpd_cb *dp_cb;
	struct dp_usbpd dp_usbpd;
};

static int dp_extcon_connect(struct dp_usbpd *dp_usbpd, bool hpd)
{
	int rc = 0;
	struct dp_extcon_private *extcon_priv;

	extcon_priv = container_of(dp_usbpd, struct dp_extcon_private,
					dp_usbpd);

	dp_usbpd->hpd_high = hpd;

	if (!extcon_priv->dp_cb && !extcon_priv->dp_cb->configure
				&& !extcon_priv->dp_cb->disconnect) {
		pr_err("extcon dp_cb not initialized\n");
		return -EINVAL;
	}
	if (hpd)
		extcon_priv->dp_cb->configure(extcon_priv->dev);
	else
		extcon_priv->dp_cb->disconnect(extcon_priv->dev);

	return rc;
}

struct dp_usbpd *dp_extcon_get(struct device *dev, struct dp_usbpd_cb *cb)
{
	int rc = 0;
	struct dp_extcon_private *dp_extcon;
	struct dp_usbpd *dp_usbpd;

	if (!cb) {
		pr_err("invalid cb data\n");
		rc = -EINVAL;
		return ERR_PTR(rc);
	}

	dp_extcon = devm_kzalloc(dev, sizeof(*dp_extcon), GFP_KERNEL);
	if (!dp_extcon) {
		rc = -ENOMEM;
		return ERR_PTR(rc);
	}

	dp_extcon->dev = dev;
	dp_extcon->dp_cb = cb;

	dp_extcon->dp_usbpd.connect = dp_extcon_connect;
	dp_usbpd = &dp_extcon->dp_usbpd;

	return dp_usbpd;
}

void dp_extcon_put(struct dp_usbpd *dp_usbpd)
{
	struct dp_extcon_private *extcon;

	if (!dp_usbpd)
		return;

	extcon = container_of(dp_usbpd, struct dp_extcon_private, dp_usbpd);

	devm_kfree(extcon->dev, extcon);
}
