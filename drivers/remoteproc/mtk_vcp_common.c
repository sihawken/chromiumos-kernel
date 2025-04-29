// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2025 MediaTek Corporation. All rights reserved.
 */

#include <linux/device.h>
#include <linux/delay.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/iommu.h>
#include <linux/iopoll.h>
#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_fdt.h>
#include <linux/of_reserved_mem.h>
#include <linux/poll.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/timer.h>
#include <uapi/linux/dma-heap.h>

#include "mtk_vcp_common.h"
#include "mtk_vcp_rproc.h"

static bool vcp_ready[VCP_CORE_TOTAL];
/* vcp ready status for notify */
static DEFINE_MUTEX(vcp_ready_mutex);
static DEFINE_MUTEX(vcp_pw_clk_mutex);
static DEFINE_MUTEX(vcp_A_notify_mutex);
static DEFINE_MUTEX(vcp_feature_mutex);

static struct workqueue_struct *vcp_workqueue;
static BLOCKING_NOTIFIER_HEAD(mmup_notifier_list);
static BLOCKING_NOTIFIER_HEAD(vcp_notifier_list);

struct vcp_feature_tb feature_table[NUM_FEATURE_ID] = {
	{
		.feature    = RTOS_FEATURE_ID,
		.core_id    = VCP_CORE_TOTAL,
	},
	{
		.feature    = VDEC_FEATURE_ID,
		.core_id    = VCP_ID,
	},
	{
		.feature    = VENC_FEATURE_ID,
		.core_id    = VCP_ID,
	},
	{
		.feature    = MMDVFS_MMUP_FEATURE_ID,
		.core_id    = MMUP_ID,
	},
	{
		.feature    = MMDVFS_VCP_FEATURE_ID,
		.core_id    = VCP_ID,
	},
	{
		.feature    = MMDEBUG_FEATURE_ID,
		.core_id    = MMUP_ID,
	},
	{
		.feature    = VMM_FEATURE_ID,
		.core_id    = MMUP_ID,
	},
	{
		.feature    = VDISP_FEATURE_ID,
		.core_id    = MMUP_ID,
	},
	{
		.feature    = MMQOS_FEATURE_ID,
		.core_id    = VCP_ID,
	},
};

static struct vcp_reserve_mblock vcp_reserve_mblock[NUMS_MEM_ID] = {
	{
		.num = VCP_RTOS_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
	{
		.num = VDEC_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
	{
		.num = VENC_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
	{
		.num = MMDVFS_VCP_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
	{
		.num = MMDVFS_MMUP_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
	{
		.num = MMQOS_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
};

phys_addr_t vcp_get_reserve_mem_phys(enum vcp_reserve_mem_id_t id)
{
	if (id >= 0 && id < NUMS_MEM_ID)
		return vcp_reserve_mblock[id].start_phys;

	return 0;
}

dma_addr_t vcp_get_reserve_mem_iova(enum vcp_reserve_mem_id_t id)
{
	if (id >= 0 && id < NUMS_MEM_ID)
		return vcp_reserve_mblock[id].start_iova;

	return 0;
}

void __iomem *vcp_get_reserve_mem_virt(enum vcp_reserve_mem_id_t id)
{
	if (id >= 0 && id < NUMS_MEM_ID)
		return vcp_reserve_mblock[id].start_virt;

	return NULL;
}

u32 vcp_get_reserve_mem_size(enum vcp_reserve_mem_id_t id)
{
	if (id >= 0 && id < NUMS_MEM_ID)
		return vcp_reserve_mblock[id].size;

	return 0;
}
void __iomem *vcp_get_internal_sram_virt(struct mtk_vcp_device *vcp)
{
	return vcp->vcp_cluster->sram_base;
}

int vcp_reserve_memory_ioremap(struct mtk_vcp_device *vcp)
{
#define MEMORY_TBL_ELEM_NUM (2)
	u32 num = (u32)(sizeof(vcp_reserve_mblock)
			/ sizeof(vcp_reserve_mblock[0]));
	enum vcp_reserve_mem_id_t id;
	u32 vcp_mem_num;
	u32 i, m_idx, m_size;
	u32 offset;
	struct device_node *rmem_node;
	struct resource res;
	struct iommu_domain *domain;
	void __iomem *share_memory_virt;
	phys_addr_t mblock_start_phys;
	dma_addr_t share_memory_iova;
	size_t share_memory_size;
	int ret;

	if (num != NUMS_MEM_ID) {
		dev_err(vcp->dev, "actual memory num(%u) is not match mem ID table (%u)\n",
			num, NUMS_MEM_ID);
		WARN_ON(1);
		return -EINVAL;
	}

	rmem_node = of_parse_phandle(vcp->dev->of_node, "memory-region", 0);
	if (!rmem_node) {
		dev_err(vcp->dev, "No reserved memory region found.\n");
		return -EINVAL;
	}

	ret = of_address_to_resource(rmem_node, 0, &res);
	if (ret) {
		dev_err(vcp->dev, "failed to parse reserved memory: %d\n", ret);
		return ret;
	}

	mblock_start_phys = (phys_addr_t)res.start;

	/* Set reserved memory table */
	vcp_mem_num = of_property_count_u32_elems(vcp->dev->of_node, "vcp-mem-tbl")
		      / MEMORY_TBL_ELEM_NUM;
	if (vcp_mem_num <= 0) {
		dev_warn(vcp->dev, "vcp-mem-tbl not found\n");
		vcp_mem_num = 0;
	}

	for (i = 0; i < vcp_mem_num; i++) {
		ret = of_property_read_u32_index(vcp->dev->of_node, "vcp-mem-tbl",
						 i * MEMORY_TBL_ELEM_NUM, &m_idx);
		if (ret) {
			dev_err(vcp->dev, "cannot get memory index(%d)\n", i);
			return -EINVAL;
		}

		ret = of_property_read_u32_index(vcp->dev->of_node, "vcp-mem-tbl",
						 (i * MEMORY_TBL_ELEM_NUM) + 1, &m_size);
		if (ret) {
			dev_err(vcp->dev, "Cannot get memory size(%d)(%d)\n", i, m_idx);
			return -EINVAL;
		}

		if (m_idx >= NUMS_MEM_ID) {
			dev_warn(vcp->dev, "skip unexpected index, %d\n", m_idx);
			continue;
		}

		vcp_reserve_mblock[m_idx].size = m_size;
	}

	vcp_reserve_mblock[VCP_RTOS_MEM_ID].start_phys = mblock_start_phys;
	vcp_reserve_mblock[VCP_RTOS_MEM_ID].start_virt = devm_ioremap(vcp->dev,
				vcp_reserve_mblock[VCP_RTOS_MEM_ID].start_phys,
				vcp_reserve_mblock[VCP_RTOS_MEM_ID].size);
	domain = iommu_get_domain_for_dev(vcp->dev);
	ret = iommu_map(domain, vcp->platdata->rtos_static_iova,
			vcp_reserve_mblock[VCP_RTOS_MEM_ID].start_phys,
			vcp_reserve_mblock[VCP_RTOS_MEM_ID].size,
			IOMMU_READ | IOMMU_WRITE | IOMMU_PRIV, GFP_KERNEL);
	if (ret) {
		dev_err(vcp->dev, "%s iommu map fail, ret:%d.\n", __func__, ret);
		return ret;
	}
	vcp_reserve_mblock[VCP_RTOS_MEM_ID].start_iova = vcp->platdata->rtos_static_iova;

	share_memory_size = 0;
	for (id = VDEC_MEM_ID; id < NUMS_MEM_ID; id++) {
		if (vcp_reserve_mblock[id].size == 0)
			continue;
		share_memory_size += vcp_reserve_mblock[id].size;
	}

	ret = dma_set_mask_and_coherent(vcp->dev, DMA_BIT_MASK(DMA_MAX_MASK_BIT));
	if (ret) {
		dev_err(vcp->dev, "64-bit DMA enable failed\n");
		return ret;
	}

	if (!vcp->dev->dma_parms) {
		vcp->dev->dma_parms = devm_kzalloc(vcp->dev,
						   sizeof(*vcp->dev->dma_parms),
						   GFP_KERNEL);
		if (vcp->dev->dma_parms) {
			ret = dma_set_max_seg_size(vcp->dev, (u32)DMA_BIT_MASK(33));
			if (ret) {
				dev_err(vcp->dev, "Failed to set DMA segment size\n");
				return ret;
			}
		} else {
			dev_err(vcp->dev, "Failed to set DMA parms\n");
			return -EINVAL;
		}
	}
	share_memory_virt = dma_alloc_coherent(vcp->dev,
					       share_memory_size,
					       &share_memory_iova,
					       GFP_KERNEL);
	if (!share_memory_virt)
		return -ENOMEM;
	offset = 0;
	for (id = VDEC_MEM_ID; id < NUMS_MEM_ID; id++)  {
		if (vcp_reserve_mblock[id].size == 0)
			continue;

		vcp_reserve_mblock[id].start_phys = vcp_reserve_mblock[VCP_RTOS_MEM_ID].start_phys +
						    vcp_reserve_mblock[VCP_RTOS_MEM_ID].size +
						    offset;
		vcp_reserve_mblock[id].start_iova = share_memory_iova + offset;
		vcp_reserve_mblock[id].start_virt = share_memory_virt + offset;
		offset += (u32)vcp_reserve_mblock[id].size;
	}

	vcp->vcp_cluster->share_mem_iova = share_memory_iova;
	vcp->vcp_cluster->share_mem_size = share_memory_size;

	return 0;
}

bool is_vcp_suspending(struct mtk_vcp_device *vcp)
{
	return vcp->vcp_cluster->is_suspending ? true : false;
}

bool is_vcp_ready_by_coreid(enum vcp_core_id core_id)
{
	switch (core_id) {
	case VCP_ID:
		return vcp_ready[VCP_ID];
	case MMUP_ID:
		return vcp_ready[MMUP_ID];
	case VCP_CORE_TOTAL:
	default:
		return vcp_ready[VCP_ID] == true &&
		       vcp_ready[MMUP_ID] == true;
	}
}

static enum vcp_core_id get_core_by_feature(enum feature_id id)
{
	for (u32 i = 0; i < NUM_FEATURE_ID; i++) {
		if (feature_table[i].feature == id)
			return feature_table[i].core_id;
	}

	return VCP_ID;
}

bool is_vcp_ready(enum feature_id id)
{
	enum vcp_core_id core_id = get_core_by_feature(id);

	return is_vcp_ready_by_coreid(core_id);
}

u32 wait_core_hart_shutdown(struct mtk_vcp_device *vcp,
			    enum vcp_core_id core_id)
{
	u32 retry;
	bool twohart_support;
	u32 core_hart0;
	u32 core_hart1;

	twohart_support = vcp->vcp_cluster->twohart[core_id];

	for (retry = VCP_AWAKE_TIMEOUT; retry > 0; retry--) {
		switch (core_id) {
		case VCP_ID:
			core_hart0 = readl(vcp->vcp_cluster->cfg + VCP_C0_GPR5_H0_REBOOT);
			if (twohart_support)
				core_hart1 = readl(vcp->vcp_cluster->cfg + VCP_C0_GPR6_H1_REBOOT);
			break;
		case MMUP_ID:
			core_hart0 = readl(vcp->vcp_cluster->cfg + VCP_C1_GPR5_H0_REBOOT);
			if (twohart_support)
				core_hart1 = readl(vcp->vcp_cluster->cfg + VCP_C1_GPR6_H1_REBOOT);
			break;
		case VCP_CORE_TOTAL:
		default:
			break;
		}

		if (twohart_support) {
			if ((core_hart0 == CORE_RDY_TO_REBOOT)
			     && (core_hart1 == CORE_RDY_TO_REBOOT))
				break;
		} else {
			if (core_hart0 == CORE_RDY_TO_REBOOT)
				break;
		}
		usleep_range(USDELAY_RANGE_MIN, USDELAY_RANGE_MAX);
	}

	return retry;
}

void vcp_A_register_notify(enum feature_id id,
			   struct notifier_block *nb)
{
	enum vcp_core_id core_id = get_core_by_feature(id);

	mutex_lock(&vcp_A_notify_mutex);
	switch (core_id) {
	case VCP_ID:
		blocking_notifier_chain_register(&vcp_notifier_list, nb);
		if (is_vcp_ready_by_coreid(VCP_ID))
			nb->notifier_call(nb, VCP_EVENT_READY, NULL);
		break;
	case MMUP_ID:
		blocking_notifier_chain_register(&mmup_notifier_list, nb);
		if (is_vcp_ready_by_coreid(MMUP_ID))
			nb->notifier_call(nb, VCP_EVENT_READY, NULL);
		break;
	default:
		break;
	}
	mutex_unlock(&vcp_A_notify_mutex);
}

void vcp_A_unregister_notify(enum feature_id id,
			     struct notifier_block *nb)
{
	enum vcp_core_id core_id = get_core_by_feature(id);

	mutex_lock(&vcp_A_notify_mutex);
	switch (core_id) {
	case VCP_ID:
		blocking_notifier_chain_unregister(&vcp_notifier_list, nb);
		break;
	case MMUP_ID:
		blocking_notifier_chain_unregister(&mmup_notifier_list, nb);
		break;
	default:
		break;
	}
	mutex_unlock(&vcp_A_notify_mutex);
}

void vcp_extern_notify(enum vcp_core_id core_id,
		       enum VCP_NOTIFY_EVENT notify_status)
{
	switch (core_id) {
	case VCP_ID:
		blocking_notifier_call_chain(&vcp_notifier_list, notify_status, NULL);
		break;
	case MMUP_ID:
		blocking_notifier_call_chain(&mmup_notifier_list, notify_status, NULL);
		break;
	default:
		break;
	}
}

/*
 * callback function for work struct
 * notify apps to start their tasks
 * @param ws:   work struct
 */
static void vcp_A_notify_ws(struct work_struct *ws)
{
	struct vcp_work_struct *sws =
		container_of(ws, struct vcp_work_struct, work);
	enum vcp_core_id core_id = sws->flags;

	if (core_id < VCP_CORE_TOTAL) {
		mutex_lock(&vcp_ready_mutex);
		vcp_ready[core_id] = 1;
		mutex_unlock(&vcp_ready_mutex);

		mutex_lock(&vcp_A_notify_mutex);

		vcp_extern_notify(core_id, VCP_EVENT_READY);
		mutex_unlock(&vcp_A_notify_mutex);

		/*clear reset status and unlock wake lock*/
		dev_info(sws->dev, "%s core id %u ready\n", __func__, core_id);
	} else
		dev_warn(sws->dev, "%s wrong core id %u\n", __func__, core_id);
}

static void vcp_schedule_work(struct vcp_work_struct *vcp_ws)
{
	if (!vcp_workqueue)
		dev_err(vcp_ws->dev, "vcp_workqueue is NULL\n");
	else
		queue_work(vcp_workqueue, &vcp_ws->work);
}

static void vcp_A_set_ready(struct mtk_vcp_device *vcp,
			    enum vcp_core_id core_id)
{
	if (core_id < VCP_CORE_TOTAL) {
		vcp->vcp_cluster->vcp_ready_notify_wk[core_id].flags = core_id;
		vcp_schedule_work(&vcp->vcp_cluster->vcp_ready_notify_wk[core_id]);
	}
}

void vcp_reset_ready_flag(void)
{
	for (u32 i = 0; i < VCP_CORE_TOTAL; i++)
		vcp_ready[i] = 0;
}
/*
 * handle notification from vcp
 * mark vcp is ready for running tasks
 * It is important to call vcp_ram_dump_init() in this IPI handler. This
 * timing is necessary to ensure that the region_info has been initialized.
 * @param id:   ipi id
 * @param prdata: ipi handler parameter
 * @param data: ipi data
 * @param len:  length of ipi data
 */
int vcp_A_ready_ipi_handler(u32 id, void *prdata, void *data, u32 len)
{
	struct mtk_vcp_device *vcp = (struct mtk_vcp_device *)prdata;

	switch (id) {
	case IPI_IN_VCP_READY_0:
		if (!is_vcp_ready_by_coreid(VCP_ID))
			vcp_A_set_ready(vcp, VCP_ID);
		break;
	case IPI_IN_VCP_READY_1:
		if (!is_vcp_ready_by_coreid(MMUP_ID))
			vcp_A_set_ready(vcp, MMUP_ID);
		break;
	default:
		break;
	}

	return 0;
}

static int vcp_enable_pm_clk(struct mtk_vcp_device *vcp, enum feature_id id)
{
	int ret;
	bool suspend_status;
	struct slp_ctrl_data ipi_data;

	mutex_lock(&vcp_pw_clk_mutex);
	read_poll_timeout_atomic(is_vcp_suspending,
				 suspend_status, !suspend_status,
				 USEC_PER_MSEC,
				 SUSPEND_WAIT_TIMEOUT_MS * USEC_PER_MSEC,
				 false, vcp);
	if (suspend_status) {
		dev_warn(vcp->dev, "%s blocked by vcp suspend, pwclkcnt(%d)\n",
			 __func__,
			 vcp->vcp_cluster->pwclkcnt);
		return -ETIMEDOUT;
	}

	if (vcp->vcp_cluster->pwclkcnt == 0) {
		if (!is_vcp_ready_by_coreid(VCP_CORE_TOTAL)) {
			if (reset_vcp(vcp)) {
				mutex_unlock(&vcp_pw_clk_mutex);
				return -EINVAL;
			}
		}
	}
	vcp->vcp_cluster->pwclkcnt++;
	if (id != RTOS_FEATURE_ID) {
		ipi_data.cmd = SLP_WAKE_LOCK;
		ipi_data.feature = id;
		ret = mtk_vcp_ipc_send_compl(vcp->ipi_dev, IPI_OUT_C_SLEEP_0,
					     &ipi_data, PIN_OUT_C_SIZE_SLEEP_0, 500);
		if (ret < 0) {
			dev_warn(vcp->dev, "%s mtk_vcp_ipc_send_compl failed. ret %d\n",
				 __func__, ret);
			return ret;
		}
	}
	mutex_unlock(&vcp_pw_clk_mutex);

	return 0;
}

static int vcp_disable_pm_clk(struct mtk_vcp_device *vcp, enum feature_id id)
{
	int ret;
	bool suspend_status;
	struct slp_ctrl_data ipi_data;

	mutex_lock(&vcp_pw_clk_mutex);
	read_poll_timeout_atomic(is_vcp_suspending,
				 suspend_status, !suspend_status,
				 USEC_PER_MSEC,
				 SUSPEND_WAIT_TIMEOUT_MS * USEC_PER_MSEC,
				 false, vcp);
	if (suspend_status) {
		dev_warn(vcp->dev, "%s blocked by vcp suspend, pwclkcnt(%d)\n",
			 __func__,
			 vcp->vcp_cluster->pwclkcnt);
		return -ETIMEDOUT;
	}

	if (id != RTOS_FEATURE_ID) {
		ipi_data.cmd = SLP_WAKE_UNLOCK;
		ipi_data.feature = id;
		ret = mtk_vcp_ipc_send_compl(vcp->ipi_dev, IPI_OUT_C_SLEEP_0,
					 &ipi_data, PIN_OUT_C_SIZE_SLEEP_0, 500);
		if (ret < 0) {
			dev_err(vcp->dev, "%s mtk_vcp_ipc_send_compl failed. ret %d\n",
				__func__, ret);
			return ret;
		}
	}
	vcp->vcp_cluster->pwclkcnt--;

	if (vcp->vcp_cluster->pwclkcnt <= 0) {
		for (u32 i = 0; i < NUM_FEATURE_ID; i++)
			dev_warn(vcp->dev, "%s Check feature id %d enable cnt %d\n",
				 __func__, feature_table[i].feature, feature_table[i].enable);
		vcp->vcp_cluster->pwclkcnt = 0;
	}
	mutex_unlock(&vcp_pw_clk_mutex);

	return 0;
}

int vcp_A_register_feature(struct mtk_vcp_device *vcp, enum feature_id id)
{
	int ret;

	if (id >= NUM_FEATURE_ID) {
		dev_warn(vcp->dev, "%s unsupported feature id %d\n",
			 __func__, id);
		return -EINVAL;
	}
	mutex_lock(&vcp_feature_mutex);
	for (u32 i = 0; i < NUM_FEATURE_ID; i++) {
		if (feature_table[i].feature == id)
			feature_table[i].enable++;
	}
	ret = vcp_enable_pm_clk(vcp, id);
	mutex_unlock(&vcp_feature_mutex);

	return ret;
}

int vcp_A_deregister_feature(struct mtk_vcp_device *vcp, enum feature_id id)
{
	int ret;

	if (id >= NUM_FEATURE_ID) {
		dev_warn(vcp->dev, "%s unsupported feature id %d\n",
			 __func__, id);
		return -EINVAL;
	}
	mutex_lock(&vcp_feature_mutex);
	for (u32 i = 0; i < NUM_FEATURE_ID; i++) {
		if (feature_table[i].feature == id) {
			if (feature_table[i].enable == 0) {
				dev_warn(vcp->dev, "%s unbalanced feature id %d enable cnt %d\n",
					 __func__, id, feature_table[i].enable);
				mutex_unlock(&vcp_feature_mutex);
				return -EINVAL;
			}
			feature_table[i].enable--;
		}
	}
	ret = vcp_disable_pm_clk(vcp, id);
	mutex_unlock(&vcp_feature_mutex);

	return ret;
}

int vcp_notify_work_init(struct mtk_vcp_device *vcp)
{
	vcp_workqueue = create_singlethread_workqueue("VCP_WQ");
	if (!vcp_workqueue) {
		dev_err(vcp->dev, "vcp_workqueue create fail\n");
		return -EINVAL;
	}
	vcp->vcp_cluster->vcp_workqueue = vcp_workqueue;
	for (u32 core_id = 0; core_id < VCP_CORE_TOTAL; core_id++) {
		vcp->vcp_cluster->vcp_ready_notify_wk[core_id].dev = vcp->dev;
		INIT_WORK(&vcp->vcp_cluster->vcp_ready_notify_wk[core_id].work, vcp_A_notify_ws);
	}

	return 0;
}

int reset_vcp(struct mtk_vcp_device *vcp)
{
	struct arm_smccc_res res;
	bool mmup_status;
	bool vcp_status;

	if (vcp->vcp_cluster->core_nums >= MMUP_ID) {
		/* write vcp reserved memory address/size to GRP1/GRP2
		 * to let vcp setup MPU
		 */
		writel((u32)VCP_PACK_IOVA(vcp->vcp_cluster->share_mem_iova),
			vcp->vcp_cluster->cfg + VCP_C1_GPR1_DRAM_RESV_ADDR);
		writel((u32)vcp->vcp_cluster->share_mem_size,
			vcp->vcp_cluster->cfg + VCP_C1_GPR2_DRAM_RESV_SIZE);

		arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
			      MTK_TINYSYS_MMUP_KERNEL_OP_RESET_RELEASE,
			      1, 0, 0, 0, 0, 0, &res);

		read_poll_timeout_atomic(is_vcp_ready_by_coreid,
					 mmup_status, mmup_status,
					 USEC_PER_MSEC,
					 VCP_READY_TIMEOUT_MS * USEC_PER_MSEC,
					 false, MMUP_ID);
		if (!mmup_status) {
			dev_err(vcp->dev, "MMUP_ID bootup timeout. Stop vcp booting\n");
			return -EINVAL;
		}
	}

	/* write vcp reserved memory address/size to GRP1/GRP2
	 * to let vcp setup MPU
	 */
	writel((u32)VCP_PACK_IOVA(vcp->vcp_cluster->share_mem_iova),
		vcp->vcp_cluster->cfg + VCP_C0_GPR1_DRAM_RESV_ADDR);
	writel((u32)vcp->vcp_cluster->share_mem_size,
		vcp->vcp_cluster->cfg + VCP_C0_GPR2_DRAM_RESV_SIZE);

	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		      MTK_TINYSYS_VCP_KERNEL_OP_RESET_RELEASE,
		      1, 0, 0, 0, 0, 0, &res);

	read_poll_timeout_atomic(is_vcp_ready_by_coreid,
				 vcp_status, vcp_status,
				 USEC_PER_MSEC,
				 VCP_READY_TIMEOUT_MS * USEC_PER_MSEC,
				 false, VCP_ID);
	if (!vcp_status) {
		dev_err(vcp->dev, "VCP_ID bootup timeout. Stop vcp booting\n");
		return -EINVAL;
	}

	return 0;
}

static size_t loader_partition(void __iomem *image_buf,
			       const u8 *fw_src,
			       size_t size,
			       const char *section_name)
{
	const u8 *fw_ptr = fw_src;
	u32 offset;
	u32 align_size;
	const struct mkimg_hdr *img_hdr_info;

	if (!fw_src || !image_buf || size < VCP_IMAGE_HEADER_SIZE)
		return 0;

	offset = 0;
	while (offset < size) {
		img_hdr_info = (const struct mkimg_hdr *)(fw_ptr + offset);
		align_size = round_up(img_hdr_info->dsz, ALIGN_16);
		offset += VCP_IMAGE_HEADER_SIZE;
		if (img_hdr_info->magic != VCM_IMAGE_MAGIC ||
			strncmp(img_hdr_info->name,
				section_name, VCM_IMAGE_NAME_MAXSZ - 1) != 0)
			offset += align_size;
		else {
			memcpy_toio(image_buf, fw_ptr + offset, img_hdr_info->dsz);
			offset += align_size;
			return img_hdr_info->dsz;
		}
	}

	return 0;
}

static int load_vcp_bin(const u8 *fw_src,
			size_t size,
			void __iomem *img_buf_va,
			phys_addr_t img_buf_pa,
			dma_addr_t img_buf_iova,
			struct mtk_vcp_device *vcp)
{
	u32 fw_size;
	u32 dram_img_size;
	u32 dram_backup_img_offset;
	struct vcp_region_info_st vcp_region_info = {};
	struct arm_smccc_res res;

	/* step 2: load/verify firmware */
	fw_size = loader_partition(vcp->vcp_cluster->sram_base +
				   vcp->vcp_cluster->sram_offset[VCP_ID],
				   fw_src, size, VCP_HFRP_SECTION_NAME);
	if (!fw_size) {
		dev_err(vcp->dev, "load %s failed\n", VCP_HFRP_SECTION_NAME);
		return -EINVAL;
	}

	/* step 3: load/verify vcp dram section binary */
	dram_img_size = loader_partition(img_buf_va + VCP_DRAM_IMG_OFFSET,
					 fw_src, size, VCP_HFRP_DRAM_SECTION_NAME);
	if (!dram_img_size) {
		dev_err(vcp->dev, "load %s failed\n", VCP_HFRP_DRAM_SECTION_NAME);
		return -EINVAL;
	}

	/* Let vcp check if the struct matches the one in tinysys */
	vcp_region_info.struct_size = sizeof(struct vcp_region_info_st);

	/* optional: setting vcp mcu loader code to copy firmware to sram */
	vcp_region_info.ap_loader_start_pa = 0;
	vcp_region_info.ap_loader_start   = 0;
	vcp_region_info.ap_firmware_start = 0;

	/* optional: set size to 0 to prevent vcp loader load fw */
	vcp_region_info.ap_loader_size = 0;
	vcp_region_info.ap_firmware_size = 0;

	dram_backup_img_offset = VCP_DRAM_IMG_OFFSET + round_up(dram_img_size, ALIGN_1024);

	vcp_region_info.ap_dram_start = VCP_PACK_IOVA(img_buf_iova + VCP_DRAM_IMG_OFFSET);
	vcp_region_info.ap_dram_backup_start = VCP_PACK_IOVA(img_buf_iova + dram_backup_img_offset);
	vcp_region_info.ap_dram_size  = (u32)dram_img_size;

	vcp_region_info.l2tcm_offset = (u32)vcp->vcp_cluster->sram_offset[MMUP_ID];

	memcpy_toio(vcp->vcp_cluster->sram_base +
		    vcp->vcp_cluster->sram_offset[VCP_ID] + REGION_OFFSET,
		    &vcp_region_info, sizeof(vcp_region_info));

	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		      MTK_TINYSYS_MMUP_KERNEL_OP_SET_L2TCM_OFFSET,
		      vcp->vcp_cluster->sram_offset[MMUP_ID],
		      0, 0, 0, 0, 0, &res);

	return 0;
}

static int load_mmup_bin(const u8 *fw_src,
			 size_t size,
			 void __iomem *img_buf_va,
			 phys_addr_t img_buf_pa,
			 dma_addr_t img_buf_iova,
			 struct mtk_vcp_device *vcp)
{
	u32 fw_size;
	u32 dram_img_size;
	u32 dram_backup_img_offset;
	struct vcp_region_info_st vcp_region_info = {};
	struct arm_smccc_res res;

	/* step 2: load/verify firmware */
	fw_size = loader_partition(vcp->vcp_cluster->sram_base +
				   vcp->vcp_cluster->sram_offset[MMUP_ID],
				   fw_src, size, VCP_MMUP_SECTION_NAME);
	if (!fw_size) {
		dev_err(vcp->dev, "load %s failed\n", VCP_MMUP_SECTION_NAME);
		return -EINVAL;
	}

	/* step 3: load/verify vcp dram section binary */
	dram_img_size = loader_partition(img_buf_va + MMUP_DRAM_IMG_OFFSET, fw_src, size,
					 VCP_MMUP_DRAM_SECTION_NAME);
	if (!dram_img_size) {
		dev_err(vcp->dev, "load %s failed\n", VCP_MMUP_DRAM_SECTION_NAME);
		return -EINVAL;
	}

	/* Let vcp check if the struct matches the one in tinysys */
	vcp_region_info.struct_size = sizeof(struct vcp_region_info_st);
	/* optional: config vcp bootloader to copy firmware to sram */
	vcp_region_info.ap_loader_start_pa = 0;
	vcp_region_info.ap_loader_start   = 0;
	vcp_region_info.ap_firmware_start = 0;

	/* optional: set size to 0 to prevent vcp loader load fw */
	vcp_region_info.ap_loader_size = 0;
	vcp_region_info.ap_firmware_size = 0;

	dram_backup_img_offset = MMUP_DRAM_IMG_OFFSET + round_up(dram_img_size, ALIGN_1024);
	vcp_region_info.ap_dram_start = VCP_PACK_IOVA(img_buf_iova + MMUP_DRAM_IMG_OFFSET);
	vcp_region_info.ap_dram_backup_start = VCP_PACK_IOVA(img_buf_iova + dram_backup_img_offset);
	vcp_region_info.ap_dram_size  = (u32)dram_img_size;

	memcpy_toio(vcp->vcp_cluster->sram_base +
		    vcp->vcp_cluster->sram_offset[MMUP_ID] + REGION_OFFSET,
		    &vcp_region_info, sizeof(vcp_region_info));

	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		      MTK_TINYSYS_MMUP_KERNEL_OP_SET_FW_SIZE,
		      fw_size, 0, 0, 0, 0, 0, &res);

	return 0;
}

int mtk_vcp_load(struct rproc *rproc, const struct firmware *fw)
{
	struct arm_smccc_res res;
	struct mtk_vcp_device *vcp = (struct mtk_vcp_device *)rproc->priv;
	dma_addr_t img_buf_iova;
	phys_addr_t img_buf_phys;
	void __iomem *img_buf_va;
	int ret;

	if (!vcp) {
		dev_err(vcp->dev, "vcp device is no exist!\n");
		return -EINVAL;
	}

	if (fw->size < VCP_IMAGE_HEADER_SIZE ||
	    fw->size > vcp->ops->vcp_get_mem_size(VCP_RTOS_MEM_ID)) {
		dev_err(vcp->dev, "firmware is oversize/undersize\n");
		return -EINVAL;
	}

	/* step 0: set core0/1 RSTN */
	writel(0x1, vcp->vcp_cluster->cfg_core + VCP_R_CORE0_SW_RSTN_SET);
	writel(0x1, vcp->vcp_cluster->cfg_core + VCP_R_CORE1_SW_RSTN_SET);

	/* step 1: enable sram, enable 1 block per time */
	/* Clean SRAM. */
	memset_io(vcp->vcp_cluster->sram_base, 0, vcp->vcp_cluster->sram_size);

	img_buf_iova = vcp->ops->vcp_get_mem_iova(VCP_RTOS_MEM_ID);
	img_buf_phys = vcp->ops->vcp_get_mem_phys(VCP_RTOS_MEM_ID);
	img_buf_va = vcp->ops->vcp_get_mem_virt(VCP_RTOS_MEM_ID);

	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		      MTK_TINYSYS_VCP_KERNEL_OP_COLD_BOOT_VCP,
		      0, 0, 0, 0, 0, 0, &res);

	ret = load_vcp_bin(fw->data, fw->size,
			   img_buf_va, img_buf_phys,
			   img_buf_iova, vcp);
	if (ret) {
		dev_err(vcp->dev, "load vcp bin failed\n");
		return -EINVAL;
	}

	ret = load_mmup_bin(fw->data, fw->size,
			    img_buf_va, img_buf_phys,
			    img_buf_iova, vcp);
	if (ret) {
		dev_err(vcp->dev, "load mmup bin failed\n");
		return -EINVAL;
	}

	return ret;
}

static inline void vcp_wdt_clear(struct mtk_vcp_device *vcp,
				 enum vcp_core_id core_id)
{
	core_id == VCP_ID ?
		   writel(B_WDT_IRQ, vcp->vcp_cluster->cfg_core + R_CORE0_WDT_IRQ) :
		   writel(B_WDT_IRQ, vcp->vcp_cluster->cfg_core + R_CORE1_WDT_IRQ);
}

/*
 * handler for wdt irq for vcp
 */
static irqreturn_t vcp_wdt_handler(struct mtk_vcp_device *vcp)
{
	u32 reg0;
	u32 reg1;

	reg0 = readl(vcp->vcp_cluster->cfg_core + R_CORE0_WDT_IRQ);
	reg1 = vcp->vcp_cluster->core_nums > VCP_ID ?
	       readl(vcp->vcp_cluster->cfg_core + R_CORE1_WDT_IRQ) : 0;

	if (reg0)
		vcp_wdt_clear(vcp, VCP_ID);
	if (reg1)
		vcp_wdt_clear(vcp, MMUP_ID);

	if (reg0 || reg1)
		return IRQ_HANDLED;
	return IRQ_NONE;
}

/*
 * dispatch vcp irq
 * reset vcp and generate exception if needed
 * @param irq:   irq id
 * @param pri:   struct mtk_vcp_device
 */
static irqreturn_t vcp_irq_handler(int irq, void *priv)
{
	struct mtk_vcp_device *vcp = priv;

	disable_irq_nosync(irq);
	return vcp_wdt_handler(vcp);
}

int vcp_wdt_irq_init(struct mtk_vcp_device *vcp)
{
	int ret;

	ret = devm_request_irq(vcp->dev, platform_get_irq(vcp->pdev, 0),
			       vcp_irq_handler, IRQF_ONESHOT,
			       vcp->pdev->name, vcp);
	if (ret)
		dev_err(vcp->dev, "failed to request wdt irq\n");

	return ret;
}

MODULE_AUTHOR("Xiangzhi Tang <xiangzhi.tang@mediatek.com>");
MODULE_DESCRIPTION("MTK VCP Controller");
MODULE_LICENSE("GPL");
