// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2025 MediaTek Corporation. All rights reserved.
 */

#include <linux/device.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_fdt.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/poll.h>
#include <linux/sched.h>
#include <linux/suspend.h>
#include <linux/slab.h>
#include <linux/timer.h>
#include <linux/vmalloc.h>
#include <linux/remoteproc.h>
#include <linux/firmware/mediatek/mtk-vcp-ipc.h>

#include "mtk_vcp_common.h"
#include "mtk_vcp_rproc.h"
#include "remoteproc_internal.h"

struct mtk_ipi_device vcp_ipidev = {
	.name = "vcp_ipidev",
	.prdata = 0,
};

struct mtk_vcp_ipi_ops mt8196_vcp_ipi_ops = {
	.ipi_send = mtk_vcp_ipc_send,
	.ipi_send_compl = mtk_vcp_ipc_send_compl,
	.ipi_register = mtk_vcp_mbox_ipc_register,
	.ipi_unregister = mtk_vcp_mbox_ipc_unregister,
};


/**
 * vcp_get() - get a reference to VCP.
 *
 * @pdev: the platform device of the module requesting VCP platform
 *        device for using VCP API.
 *
 * Return: Return NULL if failed.  otherwise reference to VCP.
 **/
struct mtk_vcp_device *vcp_get(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *vcp_node;
	struct platform_device *vcp_pdev;

	vcp_node = of_parse_phandle(dev->of_node, "mediatek,vcp", 0);
	if (!vcp_node) {
		dev_err(dev, "can't get VCP node\n");
		return NULL;
	}

	vcp_pdev = of_find_device_by_node(vcp_node);
	of_node_put(vcp_node);

	if (WARN_ON(!vcp_pdev)) {
		dev_err(dev, "VCP pdev failed\n");
		return NULL;
	}

	return platform_get_drvdata(vcp_pdev);
}
EXPORT_SYMBOL_GPL(vcp_get);

/**
 * vcp_put() - "free" the VCP
 *
 * @vcp: mtk_vcp_device structure from vcp_get().
 *
 **/
void vcp_put(struct mtk_vcp_device *vcp)
{
	put_device(vcp->dev);
}
EXPORT_SYMBOL_GPL(vcp_put);

/**
 * vcp_get_ipidev() - get a vcp ipi device struct to reference vcp ipi.
 *
 * @vcp: mtk_vcp_device structure from vcp_get().
 *
 **/
struct mtk_ipi_device *vcp_get_ipidev(struct mtk_vcp_device *vcp)
{
	return vcp->ipi_dev;
}
EXPORT_SYMBOL_GPL(vcp_get_ipidev);

static void vcp_wait_core_stop(struct mtk_vcp_device *vcp, enum vcp_core_id core_id)
{
	u32 core_halt;
	u32 core_axi;
	u32 core_status;
	u32 status;

	/* make sure vcp is in idle state */
	int timeout = SUSPEND_WAIT_TIMEOUT_MS;

	while (--timeout) {
		switch (core_id) {
		case VCP_ID:
			core_status = readl(vcp->vcp_cluster->cfg + R_CORE0_STATUS);
			status = (vcp->vcp_cluster->twohart[VCP_ID] ?
				 (B_CORE_GATED | B_HART0_HALT | B_HART1_HALT) :
				 (B_CORE_GATED | B_HART0_HALT));
			break;
		case MMUP_ID:
			core_status = readl(vcp->vcp_cluster->cfg + R_CORE1_STATUS);
			status = (vcp->vcp_cluster->twohart[MMUP_ID] ?
				 (B_CORE_GATED | B_HART0_HALT | B_HART1_HALT) :
				 (B_CORE_GATED | B_HART0_HALT));
			break;
		case VCP_CORE_TOTAL:
		default:
			break;
		}

		core_halt = ((core_status & status) == status);
		core_axi = core_status & (B_CORE_AXIS_BUSY);

		if (core_halt && (!core_axi)) {
			dev_err(vcp->dev, "[%s] core status 0x%x, GPIC 0x%x flag 0x%x\n",
				core_id ? "MMUP_ID" : "VCP_ID", core_status,
				readl(vcp->vcp_cluster->cfg_core + R_GIPC_IN_SET),
				readl(vcp->vcp_cluster->cfg_sec + R_GPR3_SEC));
			break;
		}
		usleep_range(USDELAY_RANGE_MIN, USDELAY_RANGE_MAX);
	}

	if (timeout == 0) {
		dev_err(vcp->dev, "wait [%s] core stop timeout, current status 0x%x\n",
			core_id ? "MMUP_ID" : "VCP_ID", core_status);
	}
}

static void vcp_wait_rdy_signal(struct mtk_vcp_device *vcp, bool rdy)
{
	u32 rdy_signal;
	int ret;

	if (!IS_ERR((void const *) vcp->vcp_cluster->vcp_rdy)) {
		if (rdy)
			ret = read_poll_timeout_atomic(readl, rdy_signal, rdy_signal & READY_BIT,
						       USEC_PER_MSEC,
						       VCP_SYNC_TIMEOUT_MS * USEC_PER_MSEC,
						       false,
						       vcp->vcp_cluster->vcp_rdy + VLP_AO_RSVD7);
		else
			ret = read_poll_timeout_atomic(readl, rdy_signal, !(rdy_signal & READY_BIT),
						       USEC_PER_MSEC,
						       VCP_SYNC_TIMEOUT_MS * USEC_PER_MSEC,
						       false,
						       vcp->vcp_cluster->vcp_rdy + VLP_AO_RSVD7);
		if (ret < 0)
			dev_err(vcp->dev, "wait vcp %s timeout 0x%x\n",
				rdy ? "set rdy bit" : "clr rdy bit",
				readl(vcp->vcp_cluster->vcp_rdy + VLP_AO_RSVD7));
	} else {
		dev_err(vcp->dev, "illegal vcp rdy signal\n");
	}
}

static void vcp_wait_suspend_resume(struct mtk_vcp_device *vcp, bool suspend)
{
	int timeout = SUSPEND_WAIT_TIMEOUT_MS;

	if (suspend) {
		writel(B_CORE0_SUSPEND, vcp->vcp_cluster->cfg_core + AP_R_GPR2);
		writel(B_CORE1_SUSPEND, vcp->vcp_cluster->cfg_core + AP_R_GPR3);
		writel(SUSPEND_IPI_MAGIC, vcp->vcp_cluster->cfg + VCP_C0_GPR0_SUSPEND_RESUME_FLAG);
		writel(SUSPEND_IPI_MAGIC, vcp->vcp_cluster->cfg + VCP_C1_GPR0_SUSPEND_RESUME_FLAG);
		writel(B_GIPC4_SETCLR_3, vcp->vcp_cluster->cfg_core + R_GIPC_IN_SET);
	} else {
		writel(B_CORE0_RESUME, vcp->vcp_cluster->cfg_core + AP_R_GPR2);
		writel(B_CORE1_RESUME, vcp->vcp_cluster->cfg_core + AP_R_GPR3);
		writel(RESUME_IPI_MAGIC, vcp->vcp_cluster->cfg + VCP_C0_GPR0_SUSPEND_RESUME_FLAG);
		writel(RESUME_IPI_MAGIC, vcp->vcp_cluster->cfg + VCP_C1_GPR0_SUSPEND_RESUME_FLAG);
		writel(B_GIPC4_SETCLR_3, vcp->vcp_cluster->cfg_core + R_GIPC_IN_SET);
	}

	while (--timeout) {
		if (suspend
		    && (readl(vcp->vcp_cluster->cfg_sec + R_GPR3_SEC) & (VCP_AP_SUSPEND))
		    && (readl(vcp->vcp_cluster->cfg_sec + R_GPR2_SEC) & (MMUP_AP_SUSPEND)))
			break;
		else if (!suspend
			 && !(readl(vcp->vcp_cluster->cfg_sec + R_GPR3_SEC) & (VCP_AP_SUSPEND))
			 && !(readl(vcp->vcp_cluster->cfg_sec + R_GPR2_SEC) & (MMUP_AP_SUSPEND)))
			break;
		usleep_range(USDELAY_RANGE_MIN, USDELAY_RANGE_MAX);
	}
	if (timeout <= 0) {
		dev_err(vcp->dev, "vcp %s timeout GPIC 0x%x 0x%x 0x%x 0x%x flag 0x%x 0x%x\n",
			suspend ? "suspend" : "resume",
			readl(vcp->vcp_cluster->cfg_core + R_GIPC_IN_SET),
			readl(vcp->vcp_cluster->cfg_core + R_GIPC_IN_CLR),
			readl(vcp->vcp_cluster->cfg_core + AP_R_GPR2),
			readl(vcp->vcp_cluster->cfg_core + AP_R_GPR3),
			readl(vcp->vcp_cluster->cfg_sec + R_GPR2_SEC),
			readl(vcp->vcp_cluster->cfg_sec + R_GPR3_SEC));
	}
}

static int mtk_vcp_suspend(struct device *dev)
{
	struct mtk_vcp_device *vcp = platform_get_drvdata(to_platform_device(dev));

	vcp_extern_notify(VCP_ID, VCP_EVENT_SUSPEND);
	vcp_extern_notify(MMUP_ID, VCP_EVENT_SUSPEND);

	if ((!vcp->vcp_cluster->is_suspending) &&
	     vcp->vcp_cluster->pwclkcnt) {
		vcp->vcp_cluster->is_suspending = true;

		flush_workqueue(vcp->vcp_cluster->vcp_workqueue);

		vcp_reset_ready_flag();

		vcp_wait_suspend_resume(vcp, true);
		vcp_wait_core_stop(vcp, VCP_ID);
		vcp_wait_core_stop(vcp, MMUP_ID);

		pm_runtime_put_sync(dev);

		/* wait vcp clr rdy bit */
		vcp_wait_rdy_signal(vcp, false);
	}
	vcp->vcp_cluster->is_suspending = true;

	return 0;
}

static int mtk_vcp_resume(struct device *dev)
{
	struct mtk_vcp_device *vcp = platform_get_drvdata(to_platform_device(dev));

	if (vcp->vcp_cluster->is_suspending &&
	    vcp->vcp_cluster->pwclkcnt) {
		pm_runtime_get_sync(dev);

		/* wait vcp set rdy bit */
		vcp_wait_rdy_signal(vcp, true);
		vcp_wait_suspend_resume(vcp, false);
	}
	vcp->vcp_cluster->is_suspending = false;

	vcp_extern_notify(MMUP_ID, VCP_EVENT_RESUME);
	vcp_extern_notify(VCP_ID, VCP_EVENT_RESUME);

	return 0;
}

static int mtk_vcp_start(struct rproc *rproc)
{
	struct mtk_vcp_device *vcp = (struct mtk_vcp_device *)rproc->priv;
	struct arm_smccc_res res;

	/* core 0 */
	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		      MTK_TINYSYS_VCP_KERNEL_OP_RESET_SET,
		      1, 0, 0, 0, 0, 0, &res);

	/* core 1 */
	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		      MTK_TINYSYS_MMUP_KERNEL_OP_RESET_SET,
		      1, 0, 0, 0, 0, 0, &res);

	if (vcp_A_register_feature(vcp, RTOS_FEATURE_ID) < 0) {
		dev_err(vcp->dev, "bootup fail\n");
		vcp_A_deregister_feature(vcp, RTOS_FEATURE_ID);
	} else
		dev_info(vcp->dev, "bootup successfully\n");

	return 0;
}

static int mtk_vcp_stop(struct rproc *rproc)
{
	struct mtk_vcp_device *vcp = (struct mtk_vcp_device *)rproc->priv;

	vcp_A_deregister_feature(vcp, RTOS_FEATURE_ID);

	vcp_extern_notify(VCP_ID, VCP_EVENT_STOP);
	vcp_extern_notify(MMUP_ID, VCP_EVENT_STOP);

	return 0;
}
static const struct rproc_ops mtk_vcp_ops = {
	.load		= mtk_vcp_load,
	.start		= mtk_vcp_start,
	.stop		= mtk_vcp_stop,
};

static struct mtk_mbox_table ipc_table = {
	.send_table = {
		{ .msg_size = 18, .ipi_id =  0, .mbox_id = 0 },

		{ .msg_size =  8, .ipi_id = 15, .mbox_id = 1 },
		{ .msg_size = 18, .ipi_id = 16, .mbox_id = 1 },
		{ .msg_size =  2, .ipi_id =  9, .mbox_id = 1 },

		{ .msg_size = 18, .ipi_id = 11, .mbox_id = 2 },
		{ .msg_size =  2, .ipi_id =  2, .mbox_id = 2 },
		{ .msg_size =  3, .ipi_id =  3, .mbox_id = 2 },
		{ .msg_size =  2, .ipi_id = 32, .mbox_id = 2 },

		{ .msg_size =  2, .ipi_id = 33, .mbox_id = 3 },
		{ .msg_size =  2, .ipi_id = 13, .mbox_id = 3 },
		{ .msg_size =  2, .ipi_id = 35, .mbox_id = 3 },

		{ .msg_size =  2, .ipi_id = 20, .mbox_id = 4 },
		{ .msg_size =  3, .ipi_id = 21, .mbox_id = 4 },
		{ .msg_size =  2, .ipi_id = 23, .mbox_id = 4 }
	},
	.recv_table = {
		{ .recv_opt = 0, .msg_size = 18, .ipi_id =  1, .mbox_id = 0 },

		{ .recv_opt = 1, .msg_size =  8, .ipi_id = 15, .mbox_id = 1 },
		{ .recv_opt = 0, .msg_size = 18, .ipi_id = 17, .mbox_id = 1 },
		{ .recv_opt = 0, .msg_size =  2, .ipi_id = 10, .mbox_id = 1 },

		{ .recv_opt = 0, .msg_size = 18, .ipi_id = 12, .mbox_id = 2 },
		{ .recv_opt = 0, .msg_size =  1, .ipi_id =  5, .mbox_id = 2 },
		{ .recv_opt = 1, .msg_size =  1, .ipi_id =  2, .mbox_id = 2 },

		{ .recv_opt = 0, .msg_size =  2, .ipi_id = 34, .mbox_id = 3 },
		{ .recv_opt = 0, .msg_size =  2, .ipi_id = 14, .mbox_id = 3 },

		{ .recv_opt = 0, .msg_size =  1, .ipi_id = 26, .mbox_id = 4 },
		{ .recv_opt = 1, .msg_size =  1, .ipi_id = 20, .mbox_id = 4 }
	},
	.recv_count = ARRAY_SIZE(ipc_table.send_table),
	.send_count = ARRAY_SIZE(ipc_table.recv_table),
};

static int vcp_ipi_mbox_init(struct mtk_vcp_device *vcp)
{
	struct mtk_vcp_ipc *vcp_ipc;
	struct platform_device *pdev;
	int ret;

	pdev = platform_device_register_data(vcp->dev, "mtk-vcp-ipc",
					     PLATFORM_DEVID_NONE, &ipc_table,
					     sizeof(ipc_table));
	if (IS_ERR(pdev)) {
		ret = PTR_ERR(pdev);
		dev_err(vcp->dev, "failed to create mtk-vcp-ipc device\n");
		return ret;
	}

	vcp_ipc = dev_get_drvdata(&pdev->dev);
	if (!vcp_ipc) {
		ret = -EPROBE_DEFER;
		dev_err(vcp->dev, "failed to get drvdata\n");
		return ret;
	}

	ret = mtk_vcp_ipc_device_register(vcp->ipi_dev, VCP_IPI_COUNT, vcp_ipc);
	if (ret) {
		dev_err(vcp->dev, "ipi_dev_register failed, ret %d\n", ret);
		return ret;
	}

	return ret;
}

static int vcp_multi_core_init(struct platform_device *pdev,
			       struct mtk_vcp_of_cluster *vcp_cluster,
			       enum vcp_core_id core_id)
{
	int ret;

	ret = of_property_read_u32(pdev->dev.of_node, "twohart",
				   &vcp_cluster->twohart[core_id]);
	if (ret) {
		dev_err(&pdev->dev, "failed to twohart property\n");
		return ret;
	}
	ret = of_property_read_u32(pdev->dev.of_node, "sram-offset",
				   &vcp_cluster->sram_offset[core_id]);
	if (ret) {
		dev_err(&pdev->dev, "failed to sram-offset property\n");
		return ret;
	}

	return ret;
}

static bool vcp_is_single_core(struct platform_device *pdev,
			       struct mtk_vcp_of_cluster *vcp_cluster)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev_of_node(dev);
	struct device_node *child;
	u32 num_cores = 0;

	for_each_available_child_of_node(np, child)
		num_cores++;
	vcp_cluster->core_nums = num_cores;

	return num_cores < VCP_CORE_TOTAL ? true : false;
}

static int vcp_add_multi_core(struct platform_device *pdev,
			      struct mtk_vcp_of_cluster *vcp_cluster)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev_of_node(dev);
	struct device_node *child;
	struct platform_device *cpdev;
	struct mtk_vcp_device *vcp;
	struct rproc *rproc;
	const struct mtk_vcp_of_data *vcp_of_data;
	int ret;

	vcp_of_data = of_device_get_match_data(dev);
	rproc = devm_rproc_alloc(dev, np->name, &mtk_vcp_ops,
				 vcp_of_data->platdata.fw_name,
				 sizeof(struct mtk_vcp_device));
	if (!rproc)
		return dev_err_probe(dev, -ENOMEM, "unable to allocate remoteproc\n");

	vcp  = rproc->priv;
	vcp->rproc = rproc;
	vcp->pdev = pdev;
	vcp->dev = dev;
	vcp->ops = &vcp_of_data->ops;
	vcp->platdata = &vcp_of_data->platdata;
	vcp->ipi_dev = &vcp_ipidev;
	vcp->ipi_ops = vcp_of_data->platdata.ipi_ops;
	vcp->vcp_cluster = vcp_cluster;

	rproc->auto_boot = vcp_of_data->platdata.auto_boot;
	rproc->sysfs_read_only = vcp_of_data->platdata.sysfs_read_only;
	platform_set_drvdata(pdev, vcp);

	ret = vcp_reserve_memory_ioremap(vcp);
	if (ret) {
		dev_err(dev, "vcp_reserve_memory_ioremap failed ret = %d\n", ret);
		goto remove_subdev;
	}

	for_each_available_child_of_node(np, child) {
		if (of_device_is_compatible(child, "mediatek,vcp-core")) {
			cpdev = of_find_device_by_node(child);
			if (!cpdev) {
				ret = -ENODEV;
				dev_err(dev, "Not found platform device for core\n");
				return ret;
			}
			ret = vcp_multi_core_init(cpdev, vcp_cluster, VCP_ID);
		} else if (of_device_is_compatible(child, "mediatek,mmup-core")) {
			cpdev = of_find_device_by_node(child);
			if (!cpdev) {
				ret = -ENODEV;
				dev_err(dev, "Not found platform device for core\n");
				return ret;
			}
			ret = vcp_multi_core_init(cpdev, vcp_cluster, MMUP_ID);
		}
	}

	ret = vcp_ipi_mbox_init(vcp);
	if (ret) {
		dev_err(dev, "Failed to init vcp ipi-mbox\n");
		goto remove_subdev;
	}

	ret = vcp->ipi_ops->ipi_register(vcp->ipi_dev, IPI_OUT_C_SLEEP_0,
					 NULL, NULL, &vcp->vcp_cluster->slp_ipi_ack_data);
	if (ret) {
		dev_err(dev, "Failed to register IPI_OUT_C_SLEEP_0\n");
		goto slp_ipi_unregister;
	}

	ret = vcp->ipi_ops->ipi_register(vcp->ipi_dev, IPI_IN_VCP_READY_0,
					 (void *)vcp_A_ready_ipi_handler,
					 vcp, &vcp->vcp_cluster->msg_vcp_ready0);
	if (ret) {
		dev_err(dev, "Failed to register IPI_IN_VCP_READY_0\n");
		goto vcp0_ready_ipi_unregister;
	}

	ret = vcp->ipi_ops->ipi_register(vcp->ipi_dev, IPI_IN_VCP_READY_1,
					 (void *)vcp_A_ready_ipi_handler,
					 vcp, &vcp->vcp_cluster->msg_vcp_ready1);
	if (ret) {
		dev_err(dev, "Failed to register IPI_IN_VCP_READY_1\n");
		goto vcp1_ready_ipi_unregister;
	}

	ret = vcp_notify_work_init(vcp);
	if (ret)
		dev_err(dev, "vcp_notify_work_init failed\n");

	ret = vcp_wdt_irq_init(vcp);
	if (ret)
		dev_err(dev, "vcp_wdt_irq_init failed\n");

	pm_runtime_get_sync(dev);

	ret = rproc_add(rproc);
	if (ret)
		goto rproc_err;
	return ret;

rproc_err:
vcp1_ready_ipi_unregister:
	mtk_vcp_mbox_ipc_unregister(vcp->ipi_dev, IPI_IN_VCP_READY_1);
vcp0_ready_ipi_unregister:
	mtk_vcp_mbox_ipc_unregister(vcp->ipi_dev, IPI_IN_VCP_READY_0);
slp_ipi_unregister:
	mtk_vcp_mbox_ipc_unregister(vcp->ipi_dev, IPI_OUT_C_SLEEP_0);
remove_subdev:
	return ret;
}

static int vcp_cluster_init(struct platform_device *pdev,
			    struct mtk_vcp_of_cluster *vcp_cluster)
{
	if (vcp_is_single_core(pdev, vcp_cluster))
		return dev_err_probe(&pdev->dev, NULL, "Not Support Single core\n");
	else
		return vcp_add_multi_core(pdev, vcp_cluster);
}

static int vcp_device_probe(struct platform_device *pdev)
{
	struct resource *res;
	struct device *dev = &pdev->dev;
	struct mtk_vcp_of_cluster *vcp_cluster;
	int ret;

	pm_runtime_enable(dev);

	vcp_cluster = devm_kzalloc(dev, sizeof(*vcp_cluster), GFP_KERNEL);
	if (!vcp_cluster)
		return -ENOMEM;

	vcp_cluster->cfg = devm_platform_ioremap_resource_byname(pdev, "cfg");
	if (IS_ERR(vcp_cluster->cfg))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->cfg),
				     "Failed to parse and map cfg memory\n");

	vcp_cluster->cfg_sec = devm_platform_ioremap_resource_byname(pdev, "cfg_sec");
	if (IS_ERR(vcp_cluster->cfg_sec))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->cfg_sec),
				     "Failed to parse and map cfg_sec memory\n");

	vcp_cluster->cfg_core = devm_platform_ioremap_resource_byname(pdev, "cfg_core");
	if (IS_ERR(vcp_cluster->cfg_core))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->cfg_core),
				     "Failed to parse and map cfg_core memory\n");

	vcp_cluster->vcp_rdy = devm_platform_ioremap_resource_byname(pdev, "vcp_vlp_ao_rsvd7");
	if (IS_ERR(vcp_cluster->vcp_rdy))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->vcp_rdy),
				     "Failed to parse and map vcp_rdy memory\n");

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "sram");
	vcp_cluster->sram_base = devm_ioremap_resource(dev, res);
	if (IS_ERR(vcp_cluster->sram_base))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->sram_base),
				     "Failed to parse and map sram memory\n");
	vcp_cluster->sram_size = (u32)resource_size(res);

	ret = devm_of_platform_populate(dev);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to populate platform devices\n");

	ret = vcp_cluster_init(pdev, vcp_cluster);
	if (ret)
		return ret;

	return 0;
}

static int vcp_device_remove(struct platform_device *pdev)
{
	struct mtk_vcp_device *vcp = platform_get_drvdata(pdev);

	flush_workqueue(vcp->vcp_cluster->vcp_workqueue);
	destroy_workqueue(vcp->vcp_cluster->vcp_workqueue);
	pm_runtime_disable(&pdev->dev);

	rproc_del(vcp->rproc);

	return 0;
}

static void vcp_device_shutdown(struct platform_device *pdev)
{
	struct mtk_vcp_device *vcp = platform_get_drvdata(pdev);
	u32 ret;

	vcp_reset_ready_flag();

	vcp_extern_notify(VCP_ID, VCP_EVENT_STOP);
	vcp_extern_notify(MMUP_ID, VCP_EVENT_STOP);

	writel(GIPC_VCP_HART0_SHUT, vcp->vcp_cluster->cfg_core + R_GIPC_IN_SET);
	if (vcp->vcp_cluster->core_nums > VCP_ID) {
		ret = wait_core_hart_shutdown(vcp, VCP_ID);
		if (!ret) {
			dev_err(&pdev->dev,
				"wait VCP_ID core hart shutdown timeout\n");
		} else {
			writel(GIPC_MMUP_SHUT, vcp->vcp_cluster->cfg_core + R_GIPC_IN_SET);
		}
	}
}

static const struct mtk_vcp_of_data mt8196_of_data = {
	.ops = {
		.vcp_is_ready = is_vcp_ready,
		.vcp_is_suspending = is_vcp_suspending,
		.vcp_register_notify = vcp_A_register_notify,
		.vcp_unregister_notify = vcp_A_unregister_notify,
		.vcp_register_feature = vcp_A_register_feature,
		.vcp_deregister_feature = vcp_A_deregister_feature,
		.vcp_get_mem_phys = vcp_get_reserve_mem_phys,
		.vcp_get_mem_iova = vcp_get_reserve_mem_iova,
		.vcp_get_mem_virt = vcp_get_reserve_mem_virt,
		.vcp_get_mem_size = vcp_get_reserve_mem_size,
		.vcp_get_sram_virt = vcp_get_internal_sram_virt,
	},
	.platdata = {
		.auto_boot = true,
		.sysfs_read_only = true,
		.rtos_static_iova = 0x180600000,
		.ipc_data = &ipc_table,
		.ipi_ops = &mt8196_vcp_ipi_ops,
		.fw_name = "mediatek/mt8196/vcp.img",
	},
};

static const struct dev_pm_ops mtk_vcp_rproc_pm_ops = {
	.suspend_noirq = mtk_vcp_suspend,
	.resume_noirq = mtk_vcp_resume,
};

static const struct of_device_id vcp_of_ids[] = {
	{ .compatible = "mediatek,mt8196-vcp", .data = &mt8196_of_data},
	{}
};
MODULE_DEVICE_TABLE(of, vcp_of_ids);

static struct platform_driver mtk_vcp_device = {
	.probe = vcp_device_probe,
	.remove = vcp_device_remove,
	.shutdown = vcp_device_shutdown,
	.driver = {
		.name = "mtk-vcp",
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(vcp_of_ids),
		.pm = pm_ptr(&mtk_vcp_rproc_pm_ops),
	},
};

module_platform_driver(mtk_vcp_device);

MODULE_AUTHOR("Xiangzhi Tang <xiangzhi.tang@mediatek.com>");
MODULE_DESCRIPTION("MTK VCP Controller");
MODULE_LICENSE("GPL");
