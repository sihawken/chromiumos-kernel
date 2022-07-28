// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#include <linux/highmem.h>
#include <linux/circ_buf.h>

#include "vpu_drv.h"
#include "vpu_hw_mtl_reg.h"
#include "vpu_hw_reg_io.h"
#include "vpu_mmu.h"
#include "vpu_mmu_context.h"
#include "vpu_pm.h"

#define VPU_MMU_IDR0_REF		0x080f3e0f
#define VPU_MMU_IDR0_REF_SIMICS		0x080f3e1f
#define VPU_MMU_IDR1_REF		0x0e739d18
#define VPU_MMU_IDR3_REF		0x0000003c
#define VPU_MMU_IDR5_REF		0x00040070
#define VPU_MMU_IDR5_REF_SIMICS		0x00000075
#define VPU_MMU_IDR5_REF_FPGA		0x00800075

#define VPU_MMU_CDTAB_ENT_SIZE		64
#define VPU_MMU_CDTAB_ENT_COUNT_LOG2	8 /* 256 entries */
#define VPU_MMU_CDTAB_ENT_COUNT		((u32)1 << VPU_MMU_CDTAB_ENT_COUNT_LOG2)

#define VPU_MMU_STRTAB_ENT_SIZE		64
#define VPU_MMU_STRTAB_ENT_COUNT	4
#define VPU_MMU_STRTAB_CFG		0x2

#define VPU_MMU_Q_COUNT_LOG2		4 /* 16 entries */
#define VPU_MMU_Q_COUNT			((u32)1 << VPU_MMU_Q_COUNT_LOG2)
#define VPU_MMU_Q_WRAP_BIT		(VPU_MMU_Q_COUNT << 1)
#define VPU_MMU_Q_WRAP_MASK		(VPU_MMU_Q_WRAP_BIT - 1)
#define VPU_MMU_Q_IDX_MASK		(VPU_MMU_Q_COUNT - 1)
#define VPU_MMU_Q_IDX(val)		((val) & VPU_MMU_Q_IDX_MASK)

#define VPU_MMU_CMDQ_CMD_SIZE		16
#define VPU_MMU_CMDQ_SIZE		(VPU_MMU_Q_COUNT * VPU_MMU_CMDQ_CMD_SIZE)

#define VPU_MMU_EVTQ_CMD_SIZE		32
#define VPU_MMU_EVTQ_SIZE		(VPU_MMU_Q_COUNT * VPU_MMU_EVTQ_CMD_SIZE)

#define VPU_MMU_CMD_OPCODE		GENMASK(8, 0)

#define VPU_MMU_CMD_SYNC_0_CS		GENMASK(13, 12)
#define VPU_MMU_CMD_SYNC_0_MSH		GENMASK(23, 22)
#define VPU_MMU_CMD_SYNC_0_MSI_ATTR	GENMASK(27, 24)
#define VPU_MMU_CMD_SYNC_0_MSI_ATTR	GENMASK(27, 24)
#define VPU_MMU_CMD_SYNC_0_MSI_DATA	GENMASK(63, 32)

#define VPU_MMU_CMD_CFGI_0_SSEC		BIT(10)
#define VPU_MMU_CMD_CFGI_0_SSV		BIT(11)
#define VPU_MMU_CMD_CFGI_0_SSID		GENMASK(31, 12)
#define VPU_MMU_CMD_CFGI_0_SID		GENMASK(63, 32)
#define VPU_MMU_CMD_CFGI_1_RANGE	GENMASK(4, 0)

#define VPU_MMU_CMD_TLBI_0_ASID		GENMASK(63, 48)
#define VPU_MMU_CMD_TLBI_0_VMID		GENMASK(47, 32)

#define CMD_PREFETCH_CFG		0x1
#define CMD_CFGI_STE			0x3
#define CMD_CFGI_ALL			0x4
#define CMD_CFGI_CD_ALL			0x6
#define CMD_TLBI_NH_ASID		0x11
#define CMD_TLBI_EL2_ALL		0x20
#define CMD_TLBI_NSNH_ALL		0x30
#define CMD_SYNC			0x46

#define VPU_MMU_EVT_F_UUT		0x01
#define VPU_MMU_EVT_C_BAD_STREAMID	0x02
#define VPU_MMU_EVT_F_STE_FETCH		0x03
#define VPU_MMU_EVT_C_BAD_STE		0x04
#define VPU_MMU_EVT_F_BAD_ATS_TREQ	0x05
#define VPU_MMU_EVT_F_STREAM_DISABLED	0x06
#define VPU_MMU_EVT_F_TRANSL_FORBIDDEN	0x07
#define VPU_MMU_EVT_C_BAD_SUBSTREAMID	0x08
#define VPU_MMU_EVT_F_CD_FETCH		0x09
#define VPU_MMU_EVT_C_BAD_CD		0x0a
#define VPU_MMU_EVT_F_WALK_EABT		0x0b
#define VPU_MMU_EVT_F_TRANSLATION	0x10
#define VPU_MMU_EVT_F_ADDR_SIZE		0x11
#define VPU_MMU_EVT_F_ACCESS		0x12
#define VPU_MMU_EVT_F_PERMISSION	0x13
#define VPU_MMU_EVT_F_TLB_CONFLICT	0x20
#define VPU_MMU_EVT_F_CFG_CONFLICT	0x21
#define VPU_MMU_EVT_E_PAGE_REQUEST	0x24
#define VPU_MMU_EVT_F_VMS_FETCH		0x25

#define VPU_MMU_EVTS_MAX		8

#define VPU_MMU_EVT_OP_MASK		GENMASK_ULL(7, 0)
#define VPU_MMU_EVT_SSID_MASK		GENMASK_ULL(31, 12)

#define VPU_MMU_Q_BASE_RWA		BIT(62)
#define VPU_MMU_Q_BASE_ADDR_MASK	GENMASK_ULL(51, 5)
#define VPU_MMU_STRTAB_BASE_RA		BIT(62)
#define VPU_MMU_STRTAB_BASE_ADDR_MASK	GENMASK_ULL(51, 6)

#define VPU_MMU_IRQ_EVTQ_EN		BIT(2)
#define VPU_MMU_IRQ_GERROR_EN		BIT(0)

#define VPU_MMU_CR0_ATSCHK		BIT(4)
#define VPU_MMU_CR0_CMDQEN		BIT(3)
#define VPU_MMU_CR0_EVTQEN		BIT(2)
#define VPU_MMU_CR0_PRIQEN		BIT(1)
#define VPU_MMU_CR0_SMMUEN		BIT(0)

#define VPU_MMU_CR1_TABLE_SH		GENMASK(11, 10)
#define VPU_MMU_CR1_TABLE_OC		GENMASK(9, 8)
#define VPU_MMU_CR1_TABLE_IC		GENMASK(7, 6)
#define VPU_MMU_CR1_QUEUE_SH		GENMASK(5, 4)
#define VPU_MMU_CR1_QUEUE_OC		GENMASK(3, 2)
#define VPU_MMU_CR1_QUEUE_IC		GENMASK(1, 0)
#define VPU_MMU_CACHE_NC		0
#define VPU_MMU_CACHE_WB		1
#define VPU_MMU_CACHE_WT		2
#define VPU_MMU_SH_NSH			0
#define VPU_MMU_SH_OSH			2
#define VPU_MMU_SH_ISH			3

#define VPU_MMU_CMDQ_OP			GENMASK_ULL(7, 0)

#define VPU_MMU_CD_0_TCR_T0SZ		GENMASK_ULL(5, 0)
#define VPU_MMU_CD_0_TCR_TG0		GENMASK_ULL(7, 6)
#define VPU_MMU_CD_0_TCR_IRGN0		GENMASK_ULL(9, 8)
#define VPU_MMU_CD_0_TCR_ORGN0		GENMASK_ULL(11, 10)
#define VPU_MMU_CD_0_TCR_SH0		GENMASK_ULL(13, 12)
#define VPU_MMU_CD_0_TCR_EPD0		BIT_ULL(14)
#define VPU_MMU_CD_0_TCR_EPD1		BIT_ULL(30)
#define VPU_MMU_CD_0_ENDI		BIT(15)
#define VPU_MMU_CD_0_V			BIT(31)
#define VPU_MMU_CD_0_TCR_IPS		GENMASK_ULL(34, 32)
#define VPU_MMU_CD_0_TCR_TBI0		BIT_ULL(38)
#define VPU_MMU_CD_0_AA64		BIT(41)
#define VPU_MMU_CD_0_S			BIT(44)
#define VPU_MMU_CD_0_R			BIT(45)
#define VPU_MMU_CD_0_A			BIT(46)
#define VPU_MMU_CD_0_ASET		BIT(47)
#define VPU_MMU_CD_0_ASID		GENMASK_ULL(63, 48)

#define VPU_MMU_CD_1_TTB0_MASK		GENMASK_ULL(51, 4)

#define VPU_MMU_STE_0_S1CDMAX		GENMASK_ULL(63, 59)
#define VPU_MMU_STE_0_S1FMT		GENMASK_ULL(5, 4)
#define VPU_MMU_STE_0_S1FMT_LINEAR	0
#define VPU_MMU_STE_DWORDS		8
#define VPU_MMU_STE_0_CFG_S1_TRANS	5
#define VPU_MMU_STE_0_CFG		GENMASK_ULL(3, 1)
#define VPU_MMU_STE_0_S1CTXPTR_MASK	GENMASK_ULL(51, 6)
#define VPU_MMU_STE_0_V			BIT(0)

#define VPU_MMU_STE_1_STRW_NSEL1	0ul
#define VPU_MMU_STE_1_STRW		GENMASK_ULL(31, 30)
#define VPU_MMU_STE_1_PRIVCFG		GENMASK_ULL(49, 48)
#define VPU_MMU_STE_1_PRIVCFG_UNPRIV	2ul
#define VPU_MMU_STE_1_INSTCFG		GENMASK_ULL(51, 50)
#define VPU_MMU_STE_1_INSTCFG_DATA	2ul
#define VPU_MMU_STE_1_MEV		BIT(19)
#define VPU_MMU_STE_1_S1STALLD		BIT(27)
#define VPU_MMU_STE_1_S1C_CACHE_NC	0ul
#define VPU_MMU_STE_1_S1C_CACHE_WBRA	1ul
#define VPU_MMU_STE_1_S1C_CACHE_WT	2ul
#define VPU_MMU_STE_1_S1C_CACHE_WB	3ul
#define VPU_MMU_STE_1_S1CIR		GENMASK_ULL(3, 2)
#define VPU_MMU_STE_1_S1COR		GENMASK_ULL(5, 4)
#define VPU_MMU_STE_1_S1CSH		GENMASK_ULL(7, 6)
#define VPU_MMU_STE_1_S1DSS		GENMASK_ULL(1, 0)
#define VPU_MMU_STE_1_S1DSS_TERMINATE	0x0

#define VPU_MMU_REG_TIMEOUT_US		(10 * USEC_PER_MSEC)
#define VPU_MMU_QUEUE_TIMEOUT_US	(100 * USEC_PER_MSEC)

#define VPU_MMU_GERROR_ERR_MASK ((REG_FLD(MTL_VPU_HOST_MMU_GERROR, CMDQ)) | \
				 (REG_FLD(MTL_VPU_HOST_MMU_GERROR, EVTQ_ABT)) | \
				 (REG_FLD(MTL_VPU_HOST_MMU_GERROR, PRIQ_ABT)) | \
				 (REG_FLD(MTL_VPU_HOST_MMU_GERROR, MSI_CMDQ_ABT)) | \
				 (REG_FLD(MTL_VPU_HOST_MMU_GERROR, MSI_EVTQ_ABT)) | \
				 (REG_FLD(MTL_VPU_HOST_MMU_GERROR, MSI_PRIQ_ABT)) | \
				 (REG_FLD(MTL_VPU_HOST_MMU_GERROR, MSI_ABT)) | \
				 (REG_FLD(MTL_VPU_HOST_MMU_GERROR, SFM)))

static char *vpu_mmu_evt_to_str(u32 cmd)
{
	switch (cmd) {
	case VPU_MMU_EVT_F_UUT:
		return "Unsupported Upstream Transaction";
	case VPU_MMU_EVT_C_BAD_STREAMID:
		return "Transaction StreamID out of range";
	case VPU_MMU_EVT_F_STE_FETCH:
		return "Fetch of STE caused external abort";
	case VPU_MMU_EVT_C_BAD_STE:
		return "Used STE invalid";
	case VPU_MMU_EVT_F_BAD_ATS_TREQ:
		return "Address Request disallowed for a StreamID";
	case VPU_MMU_EVT_F_STREAM_DISABLED:
		return "Transaction marks non-substream disabled";
	case VPU_MMU_EVT_F_TRANSL_FORBIDDEN:
		return "MMU bypass is disallowed for this StreamID";
	case VPU_MMU_EVT_C_BAD_SUBSTREAMID:
		return "Invalid StreamID";
	case VPU_MMU_EVT_F_CD_FETCH:
		return "Fetch of CD caused external abort";
	case VPU_MMU_EVT_C_BAD_CD:
		return "Fetched CD invalid";
	case VPU_MMU_EVT_F_WALK_EABT:
		return " An external abort occurred fetching a TLB";
	case VPU_MMU_EVT_F_TRANSLATION:
		return "Translation fault";
	case VPU_MMU_EVT_F_ADDR_SIZE:
		return " Output address caused address size fault";
	case VPU_MMU_EVT_F_ACCESS:
		return "Access flag fault";
	case VPU_MMU_EVT_F_PERMISSION:
		return "Permission fault occurred on page access";
	case VPU_MMU_EVT_F_TLB_CONFLICT:
		return "A TLB conflict";
	case VPU_MMU_EVT_F_CFG_CONFLICT:
		return "A configuration cache conflict";
	case VPU_MMU_EVT_E_PAGE_REQUEST:
		return "Page request hint from a client device";
	case VPU_MMU_EVT_F_VMS_FETCH:
		return "Fetch of VMS caused external abort";
	default:
		return "Unknown CMDQ command";
	}
}

static int vpu_mmu_config_check(struct vpu_device *vdev)
{
	u32 val_ref;
	u32 val;

	if (vpu_is_simics(vdev))
		val_ref = VPU_MMU_IDR0_REF_SIMICS;
	else
		val_ref = VPU_MMU_IDR0_REF;

	val = REGV_RD32(MTL_VPU_HOST_MMU_IDR0);
	if (val != val_ref)
		vpu_err(vdev, "IDR0 0x%x != IDR0_REF 0x%x\n", val, val_ref);

	val = REGV_RD32(MTL_VPU_HOST_MMU_IDR1);
	if (val != VPU_MMU_IDR1_REF)
		vpu_warn(vdev, "IDR1 0x%x != IDR1_REF 0x%x\n", val, VPU_MMU_IDR1_REF);

	val = REGV_RD32(MTL_VPU_HOST_MMU_IDR3);
	if (val != VPU_MMU_IDR3_REF)
		vpu_warn(vdev, "IDR3 0x%x != IDR3_REF 0x%x\n", val, VPU_MMU_IDR3_REF);

	if (vpu_is_simics(vdev))
		val_ref = VPU_MMU_IDR5_REF_SIMICS;
	else if (vpu_is_fpga(vdev))
		val_ref = VPU_MMU_IDR5_REF_FPGA;
	else
		val_ref = VPU_MMU_IDR5_REF;

	val = REGV_RD32(MTL_VPU_HOST_MMU_IDR5);
	if (val != val_ref)
		vpu_warn(vdev, "IDR5 0x%x != IDR5_REF 0x%x\n", val, val_ref);

	return 0;
}

static int vpu_mmu_cdtab_alloc(struct vpu_device *vdev)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	struct vpu_mmu_cdtab *cdtab = &mmu->cdtab;
	size_t size = VPU_MMU_CDTAB_ENT_COUNT * VPU_MMU_CDTAB_ENT_SIZE;

	cdtab->base = dmam_alloc_coherent(vdev->drm.dev, size, &cdtab->dma, GFP_KERNEL);
	if (!cdtab->base)
		return -ENOMEM;

	vpu_dbg(MMU, "CDTAB alloc: dma=%pad size=%zu\n", &cdtab->dma, size);

	return 0;
}

static int vpu_mmu_strtab_alloc(struct vpu_device *vdev)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	struct vpu_mmu_strtab *strtab = &mmu->strtab;
	size_t size = VPU_MMU_STRTAB_ENT_COUNT * VPU_MMU_STRTAB_ENT_SIZE;

	strtab->base = dmam_alloc_coherent(vdev->drm.dev, size, &strtab->dma, GFP_KERNEL);
	if (!strtab->base)
		return -ENOMEM;

	strtab->base_cfg = VPU_MMU_STRTAB_CFG;
	strtab->dma_q = VPU_MMU_STRTAB_BASE_RA;
	strtab->dma_q |= strtab->dma & VPU_MMU_STRTAB_BASE_ADDR_MASK;

	vpu_dbg(MMU, "STRTAB alloc: dma=%pad dma_q=%pad size=%zu\n",
		&strtab->dma, &strtab->dma_q, size);

	return 0;
}

static int vpu_mmu_cmdq_alloc(struct vpu_device *vdev)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	struct vpu_mmu_queue *q = &mmu->cmdq;

	q->base = dmam_alloc_coherent(vdev->drm.dev, VPU_MMU_CMDQ_SIZE, &q->dma, GFP_KERNEL);
	if (!q->base)
		return -ENOMEM;

	q->dma_q = VPU_MMU_Q_BASE_RWA;
	q->dma_q |= q->dma & VPU_MMU_Q_BASE_ADDR_MASK;
	q->dma_q |= VPU_MMU_Q_COUNT_LOG2;

	vpu_dbg(MMU, "CMDQ alloc: dma=%pad dma_q=%pad size=%u\n",
		&q->dma, &q->dma_q, VPU_MMU_CMDQ_SIZE);

	return 0;
}

static int vpu_mmu_evtq_alloc(struct vpu_device *vdev)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	struct vpu_mmu_queue *q = &mmu->evtq;

	q->base = dmam_alloc_coherent(vdev->drm.dev, VPU_MMU_EVTQ_SIZE, &q->dma, GFP_KERNEL);
	if (!q->base)
		return -ENOMEM;

	q->dma_q = VPU_MMU_Q_BASE_RWA;
	q->dma_q |= q->dma & VPU_MMU_Q_BASE_ADDR_MASK;
	q->dma_q |= VPU_MMU_Q_COUNT_LOG2;

	vpu_dbg(MMU, "EVTQ alloc: dma=%pad dma_q=%pad size=%u\n",
		&q->dma, &q->dma_q, VPU_MMU_EVTQ_SIZE);

	return 0;
}

static int vpu_mmu_structs_alloc(struct vpu_device *vdev)
{
	int ret;

	ret = vpu_mmu_cdtab_alloc(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to allocate cdtab: %d\n", ret);
		return ret;
	}

	ret = vpu_mmu_strtab_alloc(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to allocate strtab: %d\n", ret);
		return ret;
	}

	ret = vpu_mmu_cmdq_alloc(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to allocate cmdq: %d\n", ret);
		return ret;
	}

	ret = vpu_mmu_evtq_alloc(vdev);
	if (ret)
		vpu_err(vdev, "Failed to allocate evtq: %d\n", ret);

	return ret;
}

static int vpu_mmu_reg_write(struct vpu_device *vdev, u32 reg, u32 val)
{
	u32 reg_ack = reg + 4; /* ACK register is 4B after base register */
	u32 val_ack;
	int ret;

	REGV_WR32(reg, val);

	ret = REGV_POLL(reg_ack, val_ack, (val == val_ack), VPU_MMU_REG_TIMEOUT_US);
	if (ret)
		vpu_err(vdev, "Failed to write register 0x%x\n", reg);

	return ret;
}

static int vpu_mmu_irqs_setup(struct vpu_device *vdev)
{
	u32 irq_ctrl = VPU_MMU_IRQ_EVTQ_EN | VPU_MMU_IRQ_GERROR_EN;
	int ret;

	ret = vpu_mmu_reg_write(vdev, MTL_VPU_HOST_MMU_IRQ_CTRL, 0);
	if (ret)
		return ret;

	return vpu_mmu_reg_write(vdev, MTL_VPU_HOST_MMU_IRQ_CTRL, irq_ctrl);
}

static int vpu_mmu_cmdq_wait_for_cons(struct vpu_device *vdev)
{
	struct vpu_mmu_queue *cmdq = &vdev->mmu->cmdq;

	return REGV_POLL(MTL_VPU_HOST_MMU_CMDQ_CONS, cmdq->cons, (cmdq->prod == cmdq->cons),
			 VPU_MMU_QUEUE_TIMEOUT_US);
}

static int vpu_mmu_cmdq_cmd_write(struct vpu_device *vdev, const char *name, u64 data0, u64 data1)
{
	struct vpu_mmu_queue *q = &vdev->mmu->cmdq;
	u64 *queue_buffer = q->base;
	int idx = VPU_MMU_Q_IDX(q->prod) * (VPU_MMU_CMDQ_CMD_SIZE / sizeof(*queue_buffer));

	if (!CIRC_SPACE(VPU_MMU_Q_IDX(q->prod), VPU_MMU_Q_IDX(q->cons), VPU_MMU_Q_COUNT)) {
		vpu_err(vdev, "Failed to write MMU CMD %s\n", name);
		return -EBUSY;
	}

	queue_buffer[idx] = data0;
	queue_buffer[idx + 1] = data1;
	q->prod = (q->prod + 1) & VPU_MMU_Q_WRAP_MASK;

	vpu_dbg(MMU, "CMD write: %s data: 0x%llx 0x%llx\n", name, data0, data1);

	return 0;
}

static int vpu_mmu_cmdq_sync(struct vpu_device *vdev)
{
	struct vpu_mmu_queue *q = &vdev->mmu->cmdq;
	u64 val;
	int ret;

	val = FIELD_PREP(VPU_MMU_CMD_OPCODE, CMD_SYNC) |
	      FIELD_PREP(VPU_MMU_CMD_SYNC_0_CS, 0x2) |
	      FIELD_PREP(VPU_MMU_CMD_SYNC_0_MSH, 0x3) |
	      FIELD_PREP(VPU_MMU_CMD_SYNC_0_MSI_ATTR, 0xf);

	ret = vpu_mmu_cmdq_cmd_write(vdev, "SYNC", val, 0);
	if (ret)
		return ret;

	clflush_cache_range(q->base, VPU_MMU_CMDQ_SIZE);
	REGV_WR32(MTL_VPU_HOST_MMU_CMDQ_PROD, q->prod);

	ret = vpu_mmu_cmdq_wait_for_cons(vdev);
	if (ret)
		vpu_err(vdev, "Timed out waiting for consumer: %d\n", ret);

	return ret;
}

static int
vpu_mmu_cmdq_write_cmd_to_each_sid(struct vpu_device *vdev, const char *name, u64 data0, u64 data1)
{
	const int VPU_MMU_SID_COUNT = 4;
	int ret;
	int i;

	for (i = 0; i < VPU_MMU_SID_COUNT; i++) {
		data0 |= FIELD_PREP(VPU_MMU_CMD_CFGI_0_SID, i);

		ret = vpu_mmu_cmdq_cmd_write(vdev, name, data0, data1);
		if (ret)
			return ret;
	}

	return 0;
}

static int vpu_mmu_cmdq_write_prefetch_cfg(struct vpu_device *vdev)
{
	u64 val = FIELD_PREP(VPU_MMU_CMD_OPCODE, CMD_PREFETCH_CFG);

	return vpu_mmu_cmdq_write_cmd_to_each_sid(vdev, "PREFETCH_CFG", val, 0);
}

static int vpu_mmu_cmdq_write_cfgi_ste(struct vpu_device *vdev)
{
	u64 val = FIELD_PREP(VPU_MMU_CMD_OPCODE, CMD_CFGI_STE);

	return vpu_mmu_cmdq_write_cmd_to_each_sid(vdev, "CFGI_STE", val, 0);
}

static int vpu_mmu_cmdq_write_cfgi_cd_all(struct vpu_device *vdev)
{
	u64 val = FIELD_PREP(VPU_MMU_CMD_OPCODE, CMD_CFGI_CD_ALL);

	return vpu_mmu_cmdq_write_cmd_to_each_sid(vdev, "CFGI_CD_ALL", val, 0);
}

static int vpu_mmu_cmdq_write_cfgi_all(struct vpu_device *vdev)
{
	u64 data0 = FIELD_PREP(VPU_MMU_CMD_OPCODE, CMD_CFGI_ALL);
	u64 data1 = FIELD_PREP(VPU_MMU_CMD_CFGI_1_RANGE, 0x1f);

	return vpu_mmu_cmdq_cmd_write(vdev, "CFGI_ALL", data0, data1);
}

static int vpu_mmu_cmdq_write_tlbi_nh_asid(struct vpu_device *vdev, u16 ssid)
{
	u64 val = FIELD_PREP(VPU_MMU_CMD_OPCODE, CMD_TLBI_NH_ASID) |
		  FIELD_PREP(VPU_MMU_CMD_TLBI_0_ASID, ssid);

	return vpu_mmu_cmdq_cmd_write(vdev, "TLBI_NH_ASID", val, 0);
}

static int vpu_mmu_cmdq_write_tlbi_el2_all(struct vpu_device *vdev)
{
	u64 val = FIELD_PREP(VPU_MMU_CMD_OPCODE, CMD_TLBI_EL2_ALL);

	return vpu_mmu_cmdq_cmd_write(vdev, "TLBI_EL2_ALL", val, 0);
}

static int vpu_mmu_cmdq_write_tlbi_nsnh_all(struct vpu_device *vdev)
{
	u64 val = FIELD_PREP(VPU_MMU_CMD_OPCODE, CMD_TLBI_NSNH_ALL);

	return vpu_mmu_cmdq_cmd_write(vdev, "TLBI_NSNH_ALL", val, 0);
}

static int vpu_mmu_reset(struct vpu_device *vdev)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	u32 val;
	int ret;

	memset(mmu->cmdq.base, 0, VPU_MMU_CMDQ_SIZE);
	clflush_cache_range(mmu->cmdq.base, VPU_MMU_CMDQ_SIZE);
	mmu->cmdq.prod = 0;
	mmu->cmdq.cons = 0;

	memset(mmu->evtq.base, 0, VPU_MMU_EVTQ_SIZE);
	clflush_cache_range(mmu->evtq.base, VPU_MMU_EVTQ_SIZE);
	mmu->evtq.prod = 0;
	mmu->evtq.cons = 0;

	ret = vpu_mmu_reg_write(vdev, MTL_VPU_HOST_MMU_CR0, 0);
	if (ret)
		return ret;

	val = FIELD_PREP(VPU_MMU_CR1_TABLE_SH, VPU_MMU_SH_ISH) |
	      FIELD_PREP(VPU_MMU_CR1_TABLE_OC, VPU_MMU_CACHE_WB) |
	      FIELD_PREP(VPU_MMU_CR1_TABLE_IC, VPU_MMU_CACHE_WB) |
	      FIELD_PREP(VPU_MMU_CR1_QUEUE_SH, VPU_MMU_SH_ISH) |
	      FIELD_PREP(VPU_MMU_CR1_QUEUE_OC, VPU_MMU_CACHE_WB) |
	      FIELD_PREP(VPU_MMU_CR1_QUEUE_IC, VPU_MMU_CACHE_WB);
	REGV_WR32(MTL_VPU_HOST_MMU_CR1, val);

	REGV_WR64(MTL_VPU_HOST_MMU_STRTAB_BASE, mmu->strtab.dma_q);
	REGV_WR32(MTL_VPU_HOST_MMU_STRTAB_BASE_CFG, mmu->strtab.base_cfg);

	REGV_WR64(MTL_VPU_HOST_MMU_CMDQ_BASE, mmu->cmdq.dma_q);
	REGV_WR32(MTL_VPU_HOST_MMU_CMDQ_PROD, 0);
	REGV_WR32(MTL_VPU_HOST_MMU_CMDQ_CONS, 0);

	val = VPU_MMU_CR0_CMDQEN;
	ret = vpu_mmu_reg_write(vdev, MTL_VPU_HOST_MMU_CR0, val);
	if (ret)
		return ret;

	ret = vpu_mmu_cmdq_write_cfgi_all(vdev);
	if (ret)
		return ret;

	ret = vpu_mmu_cmdq_write_tlbi_el2_all(vdev);
	if (ret)
		return ret;

	ret = vpu_mmu_cmdq_write_tlbi_nsnh_all(vdev);
	if (ret)
		return ret;

	ret = vpu_mmu_cmdq_sync(vdev);
	if (ret)
		return ret;

	REGV_WR64(MTL_VPU_HOST_MMU_EVTQ_BASE, mmu->evtq.dma_q);
	REGV_WR32(MTL_VPU_HOST_MMU_EVTQ_PROD_SEC, 0);
	REGV_WR32(MTL_VPU_HOST_MMU_EVTQ_CONS_SEC, 0);

	val |= VPU_MMU_CR0_EVTQEN;
	ret = vpu_mmu_reg_write(vdev, MTL_VPU_HOST_MMU_CR0, val);
	if (ret)
		return ret;

	val |= VPU_MMU_CR0_ATSCHK;
	ret = vpu_mmu_reg_write(vdev, MTL_VPU_HOST_MMU_CR0, val);
	if (ret)
		return ret;

	ret = vpu_mmu_irqs_setup(vdev);
	if (ret)
		return ret;

	val |= VPU_MMU_CR0_SMMUEN;
	return vpu_mmu_reg_write(vdev, MTL_VPU_HOST_MMU_CR0, val);
}

static void vpu_mmu_strtab_link_cd(struct vpu_device *vdev, u32 sid)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	struct vpu_mmu_strtab *strtab = &mmu->strtab;
	struct vpu_mmu_cdtab *cdtab = &mmu->cdtab;
	u64 *entry = strtab->base + (sid * VPU_MMU_STRTAB_ENT_SIZE);
	u64 str[2];

	str[0] = FIELD_PREP(VPU_MMU_STE_0_CFG, VPU_MMU_STE_0_CFG_S1_TRANS) |
		 FIELD_PREP(VPU_MMU_STE_0_S1CDMAX, VPU_MMU_CDTAB_ENT_COUNT_LOG2) |
		 FIELD_PREP(VPU_MMU_STE_0_S1FMT, VPU_MMU_STE_0_S1FMT_LINEAR) |
		 VPU_MMU_STE_0_V |
		 (cdtab->dma & VPU_MMU_STE_0_S1CTXPTR_MASK);

	str[1] = FIELD_PREP(VPU_MMU_STE_1_S1DSS, VPU_MMU_STE_1_S1DSS_TERMINATE) |
		 FIELD_PREP(VPU_MMU_STE_1_S1CIR, VPU_MMU_STE_1_S1C_CACHE_NC) |
		 FIELD_PREP(VPU_MMU_STE_1_S1COR, VPU_MMU_STE_1_S1C_CACHE_NC) |
		 FIELD_PREP(VPU_MMU_STE_1_S1CSH, VPU_MMU_SH_NSH) |
		 FIELD_PREP(VPU_MMU_STE_1_PRIVCFG, VPU_MMU_STE_1_PRIVCFG_UNPRIV) |
		 FIELD_PREP(VPU_MMU_STE_1_INSTCFG, VPU_MMU_STE_1_INSTCFG_DATA) |
		 FIELD_PREP(VPU_MMU_STE_1_STRW, VPU_MMU_STE_1_STRW_NSEL1) |
		 VPU_MMU_STE_1_MEV |
		 VPU_MMU_STE_1_S1STALLD;

	WRITE_ONCE(entry[1], str[1]);
	WRITE_ONCE(entry[0], str[0]);

	clflush_cache_range(entry, VPU_MMU_STRTAB_ENT_SIZE);

	vpu_dbg(MMU, "STRTAB write entry (SSID=%u): 0x%llx, 0x%llx\n",
		sid, str[0], str[1]);
}

static int vpu_mmu_strtab_init(struct vpu_device *vdev)
{
	int i;

	for (i = 0; i < VPU_MMU_STRTAB_ENT_COUNT; i++)
		vpu_mmu_strtab_link_cd(vdev, i);

	return 0;
}

int vpu_mmu_invalidate_tlb(struct vpu_device *vdev, u16 ssid)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	int ret;

	if (mutex_lock_interruptible(&mmu->lock))
		return -EINTR;

	if (!mmu->on) {
		ret = 0;
		goto unlock;
	}

	ret = vpu_mmu_cmdq_write_tlbi_nh_asid(vdev, ssid);
	if (ret)
		goto unlock;

	ret = vpu_mmu_cmdq_sync(vdev);
unlock:
	mutex_unlock(&mmu->lock);
	return ret;
}

static int vpu_mmu_cd_add(struct vpu_device *vdev, u32 ssid, u64 cd_dma)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	struct vpu_mmu_cdtab *cdtab = &mmu->cdtab;
	u64 *entry;
	u64 cd[4];
	int ret;

	if (ssid > VPU_MMU_CDTAB_ENT_COUNT)
		return -EINVAL;

	if (mutex_lock_interruptible(&mmu->lock))
		return -EINTR;

	entry = cdtab->base + (ssid * VPU_MMU_CDTAB_ENT_SIZE);

	if (cd_dma != 0) {
		cd[0] = FIELD_PREP(VPU_MMU_CD_0_TCR_T0SZ, 26) |
			FIELD_PREP(VPU_MMU_CD_0_TCR_TG0, 0) |
			FIELD_PREP(VPU_MMU_CD_0_TCR_IRGN0, 0) |
			FIELD_PREP(VPU_MMU_CD_0_TCR_ORGN0, 0) |
			FIELD_PREP(VPU_MMU_CD_0_TCR_SH0, 0) |
			FIELD_PREP(VPU_MMU_CD_0_TCR_IPS, 3) |
			FIELD_PREP(VPU_MMU_CD_0_ASID, ssid) |
			VPU_MMU_CD_0_TCR_EPD1 |
			VPU_MMU_CD_0_AA64 |
			VPU_MMU_CD_0_R |
			VPU_MMU_CD_0_A |
			VPU_MMU_CD_0_ASET |
			VPU_MMU_CD_0_V;
		cd[1] = cd_dma & VPU_MMU_CD_1_TTB0_MASK;
		cd[2] = 0;
		cd[3] = 0x0000000000007444;
	} else {
		memset(cd, 0, sizeof(cd));
	}

	WRITE_ONCE(entry[1], cd[1]);
	WRITE_ONCE(entry[2], cd[2]);
	WRITE_ONCE(entry[3], cd[3]);
	WRITE_ONCE(entry[0], cd[0]);

	clflush_cache_range(entry, VPU_MMU_CDTAB_ENT_SIZE);

	vpu_dbg(MMU, "CDTAB %s entry (SSID=%u, dma=%pad): 0x%llx, 0x%llx, 0x%llx, 0x%llx\n",
		cd_dma ? "write" : "clear", ssid, &cd_dma, cd[0], cd[1], cd[2], cd[3]);

	if (!mmu->on) {
		ret = 0;
		goto unlock;
	}

	ret = vpu_mmu_cmdq_write_cfgi_cd_all(vdev);
	if (ret)
		goto unlock;

	ret = vpu_mmu_cmdq_write_tlbi_nh_asid(vdev, ssid);
	if (ret)
		goto unlock;

	ret = vpu_mmu_cmdq_sync(vdev);
unlock:
	mutex_unlock(&mmu->lock);
	return ret;
}

static int vpu_mmu_cd_add_gbl(struct vpu_device *vdev)
{
	int ret;

	ret = vpu_mmu_cd_add(vdev, 0, vdev->gctx.pgtable.pgd_dma);
	if (ret)
		vpu_err(vdev, "Failed to add global CD entry: %d\n", ret);

	return ret;
}

static int vpu_mmu_cd_add_user(struct vpu_device *vdev, u32 ssid, dma_addr_t cd_dma)
{
	int ret;

	if (ssid == 0) {
		vpu_err(vdev, "Invalid SSID: %u\n", ssid);
		return -EINVAL;
	}

	ret = vpu_mmu_cd_add(vdev, ssid, cd_dma);
	if (ret)
		vpu_err(vdev, "Failed to add CD entry SSID=%u: %d\n", ssid, ret);

	return ret;
}

void vpu_mmu_fini(struct vpu_device *vdev)
{
	mutex_destroy(&vdev->mmu->lock);
}

int vpu_mmu_init(struct vpu_device *vdev)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	int ret;

	vpu_dbg(MMU, "Init..\n");

	mutex_init(&mmu->lock);

	ret = vpu_mmu_config_check(vdev);
	if (ret)
		goto err;

	ret = vpu_mmu_structs_alloc(vdev);
	if (ret)
		goto err;

	ret = vpu_mmu_strtab_init(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize strtab: %d\n", ret);
		goto err;
	}

	ret = vpu_mmu_cd_add_gbl(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to initialize strtab: %d\n", ret);
		goto err;
	}

	ret = vpu_mmu_enable(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to resume MMU: %d\n", ret);
		goto err;
	}

	vpu_dbg(MMU, "Init done\n");

	return 0;

err:
	vpu_mmu_fini(vdev);
	return ret;
}

int vpu_mmu_enable(struct vpu_device *vdev)
{
	struct vpu_mmu_info *mmu = vdev->mmu;
	int ret;

	mutex_lock(&mmu->lock);

	mmu->on = true;

	ret = vpu_mmu_reset(vdev);
	if (ret) {
		vpu_err(vdev, "Failed to reset MMU: %d\n", ret);
		goto err;
	}

	ret = vpu_mmu_cmdq_write_cfgi_ste(vdev);
	if (ret)
		goto err;

	ret = vpu_mmu_cmdq_write_prefetch_cfg(vdev);
	if (ret)
		goto err;

	ret = vpu_mmu_cmdq_write_cfgi_cd_all(vdev);
	if (ret)
		goto err;

	ret = vpu_mmu_cmdq_write_tlbi_nsnh_all(vdev);
	if (ret)
		goto err;

	ret = vpu_mmu_cmdq_sync(vdev);
	if (ret)
		goto err;

	mutex_unlock(&mmu->lock);

	return 0;
err:
	mmu->on = false;
	mutex_unlock(&mmu->lock);
	return ret;
}

void vpu_mmu_disable(struct vpu_device *vdev)
{
	struct vpu_mmu_info *mmu = vdev->mmu;

	mutex_lock(&mmu->lock);
	mmu->on = false;
	mutex_unlock(&mmu->lock);
}

irqreturn_t vpu_mmu_irq_evtq_handler(struct vpu_device *vdev)
{
	struct vpu_mmu_queue *evtq = &vdev->mmu->evtq;
	u64 in_addr, fetch_addr;
	u32 *evt, op, ssid, sid, counter = 0;

	vpu_dbg(IRQ, "MMU event queue\n");

	do {
		evt = (evtq->base + (VPU_MMU_Q_IDX(evtq->cons) * VPU_MMU_EVTQ_CMD_SIZE));
		clflush_cache_range(evt, VPU_MMU_EVTQ_CMD_SIZE);

		op = FIELD_GET(VPU_MMU_EVT_OP_MASK, evt[0]);
		ssid = FIELD_GET(VPU_MMU_EVT_SSID_MASK, evt[0]);
		sid = evt[1];
		in_addr = ((u64)evt[5]) << 32 | evt[4];
		fetch_addr = ((u64)evt[7]) << 32 | evt[6];

		vpu_err(vdev, "MMU EVTQ: 0x%x (%s) SSID: %d SID: %d, e[2] %08x, e[3] %08x, in addr: 0x%llx, fetch addr: 0x%llx\n",
			op, vpu_mmu_evt_to_str(op), ssid, sid, evt[2], evt[3], in_addr, fetch_addr);
		evtq->cons = (evtq->cons + 1) & VPU_MMU_Q_WRAP_MASK;

		REGV_WR32(MTL_VPU_HOST_MMU_EVTQ_CONS_SEC, evtq->cons);

		evtq->prod = REGV_RD32(MTL_VPU_HOST_MMU_EVTQ_PROD_SEC);

		if (counter++ >= VPU_MMU_EVTS_MAX)
			break;

	} while (evtq->prod != evtq->cons);

	vpu_pm_schedule_recovery(vdev);

	return IRQ_HANDLED;
}

irqreturn_t vpu_mmu_irq_gerr_handler(struct vpu_device *vdev)
{
	u32 gerror_val, gerrorn_val, active;

	vpu_dbg(IRQ, "MMU error\n");

	gerror_val = REGV_RD32(MTL_VPU_HOST_MMU_GERROR);
	gerrorn_val = REGV_RD32(MTL_VPU_HOST_MMU_GERRORN);

	active = gerror_val ^ gerrorn_val;
	if (!(active & VPU_MMU_GERROR_ERR_MASK))
		return IRQ_NONE;

	if (REG_TEST_FLD(MTL_VPU_HOST_MMU_GERROR, SFM, active)) {
		vpu_err_ratelimited(vdev, "MMU has entered service failure mode\n");
		vpu_pm_schedule_recovery(vdev);
	}

	if (REG_TEST_FLD(MTL_VPU_HOST_MMU_GERROR, MSI_ABT, active))
		vpu_warn_ratelimited(vdev, "MMU MSI ABT write aborted\n");

	if (REG_TEST_FLD(MTL_VPU_HOST_MMU_GERROR, MSI_PRIQ_ABT, active))
		vpu_warn_ratelimited(vdev, "MMU PRIQ MSI ABT write aborted\n");

	if (REG_TEST_FLD(MTL_VPU_HOST_MMU_GERROR, MSI_EVTQ_ABT, active))
		vpu_warn_ratelimited(vdev, "MMU EVTQ MSI ABT write aborted\n");

	if (REG_TEST_FLD(MTL_VPU_HOST_MMU_GERROR, MSI_CMDQ_ABT, active))
		vpu_warn_ratelimited(vdev, "MMU CMDQ MSI ABT write aborted\n");

	if (REG_TEST_FLD(MTL_VPU_HOST_MMU_GERROR, PRIQ_ABT, active))
		vpu_err_ratelimited(vdev, "MMU PRIQ write aborted\n");

	if (REG_TEST_FLD(MTL_VPU_HOST_MMU_GERROR, EVTQ_ABT, active))
		vpu_err_ratelimited(vdev, "MMU EVTQ write aborted\n");

	if (REG_TEST_FLD(MTL_VPU_HOST_MMU_GERROR, CMDQ, active))
		vpu_err_ratelimited(vdev, "MMU CMDQ write aborted\n");

	REGV_WR32(MTL_VPU_HOST_MMU_GERRORN, gerror_val);

	return IRQ_HANDLED;
}

int vpu_mmu_set_pgtable(struct vpu_device *vdev, int ssid, struct vpu_mmu_pgtable *pgtable)
{
	return vpu_mmu_cd_add_user(vdev, ssid, pgtable->pgd_dma);
}

void vpu_mmu_clear_pgtable(struct vpu_device *vdev, int ssid)
{
	vpu_mmu_cd_add_user(vdev, ssid, 0); /* 0 will clear CD entry */
}
