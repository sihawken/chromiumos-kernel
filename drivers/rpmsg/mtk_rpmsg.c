// SPDX-License-Identifier: GPL-2.0
//
// Copyright (C) 2018 Google, Inc

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/platform_device.h>
#include <linux/remoteproc.h>

#include "rpmsg_internal.h"

// TODO: This driver is built on top of scp_ipi_register / scp_ipi_send in
// mtk_scp.h. It's probably better to move the implementation of register /
// send to here instead of in remoteproc/mtk_scp.c
// TODO: Do we need some sort of vring for performance? We may be able to get
// rid of this file if so, but that would require SCP firmware support too.

struct mtk_rpmsg_device {
	struct rpmsg_device rpdev;

	struct platform_device *scp_pdev;
};

struct mtk_rpmsg_endpoint {
	struct rpmsg_endpoint ept;
	u32 ipi_id;
	struct platform_device *scp_pdev;
};

#define to_scp_device(r)	container_of(r, struct mtk_rpmsg_device, rpdev)
#define to_scp_endpoint(r)	container_of(r, struct mtk_rpmsg_endpoint, ept)

static const struct rpmsg_endpoint_ops mtk_rpmsg_endpoint_ops;

static int __mtk_rpmsg_send(struct mtk_rpmsg_endpoint *mept, void *data,
			   int len, bool wait)
{
	// TODO: The "wait" is not same as what scp_ipi_send's "wait" means, so
	// this is not correct.
	// (first wait for there's space of tx buffer, second wait for the ack
	// from scp.)
	return scp_ipi_send(mept->scp_pdev, mept->ipi_id, data, len,
			    wait ? 200 : 0);
}

static void __ept_release(struct kref *kref)
{
	struct rpmsg_endpoint *ept = container_of(kref, struct rpmsg_endpoint,
						  refcount);
	kfree(to_scp_endpoint(ept));
}

static void mtk_rpmsg_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_rpmsg_endpoint *mept = priv;
	struct rpmsg_endpoint *ept = &mept->ept;

	// TODO: What if the cb() returns error?
	(*ept->cb)(ept->rpdev, data, len, ept->priv, mept->ipi_id);
}

static struct rpmsg_endpoint *
mtk_rpmsg_create_ept(struct rpmsg_device *rpdev, rpmsg_rx_cb_t cb, void *priv,
		     struct rpmsg_channel_info chinfo)
{
	struct platform_device *scp_pdev = to_scp_device(rpdev)->scp_pdev;
	struct mtk_rpmsg_endpoint *mept;
	struct rpmsg_endpoint *ept;

	// TODO: Is using src as IPI id "correct"?
	u32 id = chinfo.src;
	int ret;

	mept = kzalloc(sizeof(*mept), GFP_KERNEL);
	if (!mept)
		return NULL;
	mept->ipi_id = id;
	mept->scp_pdev = scp_pdev;

	ept = &mept->ept;
	kref_init(&ept->refcount);

	ept->rpdev = rpdev;
	ept->cb = cb;
	ept->priv = priv;
	ept->ops = &mtk_rpmsg_endpoint_ops;

	ret = scp_ipi_register(scp_pdev, id, mtk_rpmsg_ipi_handler, chinfo.name,
			       mept);
	if (ret) {
		dev_err(&rpdev->dev, "ipi register failed, id = %d", id);
		kref_put(&ept->refcount, __ept_release);
		return NULL;
	}

	return ept;
}

static void mtk_rpmsg_destroy_ept(struct rpmsg_endpoint *ept)
{
	kref_put(&ept->refcount, __ept_release);
}

static int mtk_rpmsg_send(struct rpmsg_endpoint *ept, void *data, int len)
{
	struct mtk_rpmsg_endpoint *mept = to_scp_endpoint(ept);

	return __mtk_rpmsg_send(mept, data, len, true);
}

static int mtk_rpmsg_trysend(struct rpmsg_endpoint *ept, void *data, int len)
{
	struct mtk_rpmsg_endpoint *mept = to_scp_endpoint(ept);

	return __mtk_rpmsg_send(mept, data, len, false);
}

static const struct rpmsg_device_ops mtk_rpmsg_device_ops = {
	.create_ept = mtk_rpmsg_create_ept,
	/* .announce_create = mtk_rpmsg_announce_create, */
};

static const struct rpmsg_endpoint_ops mtk_rpmsg_endpoint_ops = {
	.destroy_ept = mtk_rpmsg_destroy_ept,
	.send = mtk_rpmsg_send,
	.trysend = mtk_rpmsg_trysend,
};

static void mtk_rpmsg_release_device(struct device *dev)
{
	struct rpmsg_device *rpdev = to_rpmsg_device(dev);
	struct mtk_rpmsg_device *mdev = to_scp_device(rpdev);

	kfree(mdev);
}

static int mtk_rpmsg_create_device(struct platform_device *scp_pdev,
				   struct device_node *node)
{
	struct mtk_rpmsg_device *mdev;
	struct rpmsg_device *rpdev;
	u32 id;
	int ret;

	ret = of_property_read_u32(node, "ipi-id", &id);
	if (ret) {
		dev_err(&scp_pdev->dev, "node missing ipi-id");
		return ret;
	}

	dev_info(&scp_pdev->dev, "registering rpmsg_device id=%d\n", id);

	mdev = kzalloc(sizeof(*mdev), GFP_KERNEL);
	if (!mdev)
		return -ENOMEM;

	mdev->scp_pdev = scp_pdev;

	rpdev = &mdev->rpdev;
	rpdev->ops = &mtk_rpmsg_device_ops;
	rpdev->src = id;
	rpdev->dst = RPMSG_ADDR_ANY;
	strncpy(rpdev->id.name, node->name, RPMSG_NAME_SIZE);

	rpdev->dev.of_node = node;
	rpdev->dev.parent = &scp_pdev->dev;
	rpdev->dev.release = mtk_rpmsg_release_device;

	return rpmsg_register_device(rpdev);
}

static int mtk_rpmsg_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct platform_device *scp_pdev;
	struct rproc *scp_rproc;

	int ret;

	struct device_node *node;

	scp_pdev = to_platform_device(dev->parent);
	if (!scp_pdev) {
		dev_err(dev, "could not get scp platform device");
		return -EPROBE_DEFER;
	}

	scp_rproc = scp_get_rproc(scp_pdev);
	if (!scp_rproc) {
		dev_err(&pdev->dev, "could not get rproc handle\n");
		return -EPROBE_DEFER;
	}
	platform_set_drvdata(pdev, scp_rproc);

	ret = rproc_boot(scp_rproc);
	if (ret)
		return ret;

	for_each_available_child_of_node(pdev->dev.of_node, node) {
		ret = mtk_rpmsg_create_device(scp_pdev, node);
		// TODO: how to cleanup this properly when there's error?
		if (ret)
			goto shutdown_rproc;
	}

	return 0;

shutdown_rproc:
	rproc_shutdown(scp_rproc);
	rproc_put(scp_rproc);
	return ret;
}

static int mtk_rpmsg_remove(struct platform_device *pdev)
{
	struct rproc *scp_rproc = platform_get_drvdata(pdev);

	rproc_shutdown(scp_rproc);
	rproc_put(scp_rproc);
	// TODO: Remove all child rpmsg_device(s).

	return 0;
}

static const struct of_device_id mtk_rpmsg_of_match[] = {
	{ .compatible = "mediatek,mt8183-rpmsg" },
	{},
};
MODULE_DEVICE_TABLE(of, mtk_rpmsg_of_match);

static struct platform_driver mtk_rpmsg_driver = {
	.probe = mtk_rpmsg_probe,
	.remove = mtk_rpmsg_remove,
	.driver = {
		.name = "mtk-rpmsg",
		.of_match_table = of_match_ptr(mtk_rpmsg_of_match),
	},
};

// TODO: other rpmsg drivers does register on subsys_initcall.
module_platform_driver(mtk_rpmsg_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek scp control driver");
