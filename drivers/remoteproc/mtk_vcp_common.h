/* SPDX-License-Identifier: (GPL-2.0 OR MIT) */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */

#ifndef __MTK_VCP_COMMON_H
#define __MTK_VCP_COMMON_H

#include <linux/arm-smccc.h>
#include <linux/firmware.h>
#include <linux/soc/mediatek/mtk_sip_svc.h>
#include <linux/remoteproc/mtk_vcp_public.h>

/* vcp timeout definition */
#define VCP_READY_TIMEOUT_MS 3000
#define VCP_AWAKE_TIMEOUT 1000
#define WAKE_POLL_TIMES 100
#define USDELAY_RANGE_MIN 1000
#define USDELAY_RANGE_MAX 2000
#define SUSPEND_WAIT_TIMEOUT_MS 100

/* vcp platform define */
#define SUSPEND_IPI_MAGIC 0x87654321
#define RESUME_IPI_MAGIC 0x12345678
#define DMA_MAX_MASK_BIT 33
#define PIN_OUT_C_SIZE_SLEEP_0           2
#define PIN_OUT_SIZE_TEST_0              3
#define PIN_OUT_C_SIZE_SLEEP_1           2
#define PIN_OUT_SIZE_TEST_1              3

/* vcp load image define */
#define VCM_IMAGE_MAGIC             (0x58881688)
#define VCM_IMAGE_NAME_MAXSZ        (32)
#define VCP_IMAGE_HEADER_SIZE       (0x200)

#define VCP_DRAM_IMG_OFFSET         (0x200000)
#define MMUP_DRAM_IMG_OFFSET        (0x1200000)

#define REGION_OFFSET               (0x4)
#define ALIGN_1024                  (1024)
#define ALIGN_16                    (16)
#define VCP_HFRP_SECTION_NAME       "tinysys-vcp-RV55_A"
#define VCP_MMUP_SECTION_NAME       "tinysys-mmup-RV33_A"
#define VCP_HFRP_DRAM_SECTION_NAME  "tinysys-vcp-RV55_A_dram"
#define VCP_MMUP_DRAM_SECTION_NAME  "tinysys-mmup-RV33_A_dram"

/* vcp memory iove pack convert define */
#define VCP_PACK_IOVA(addr)     ((uint32_t)((addr) | (((uint64_t)(addr) >> 32) & 0xF)))
#define VCP_UNPACK_IOVA(addr)   \
	((uint64_t)(addr & 0xFFFFFFF0) | (((uint64_t)(addr) & 0xF) << 32))

/* vcp register define */
#define VCP_R_CORE0_SW_RSTN_SET         (0x0004)
#define VCP_R_CORE1_SW_RSTN_SET         (0x000C)
#define R_GIPC_IN_SET                   (0x0028)
#define R_GIPC_IN_CLR                   (0x002C)
#define GIPC_MMUP_SHUT                  (1 << 10)
#define GIPC_VCP_HART0_SHUT             (1 << 14)
#define B_GIPC4_SETCLR_3                (1 << 19)
#define R_CORE0_WDT_IRQ                 (0x0050)
#define R_CORE1_WDT_IRQ                 (0x0054)
#define B_WDT_IRQ                       (1 << 0)
#define AP_R_GPR2                       (0x0068)
#define B_CORE0_SUSPEND                 (1 << 0)
#define B_CORE0_RESUME                  (1 << 1)
#define AP_R_GPR3                       (0x006C)
#define B_CORE1_SUSPEND                 (1 << 0)
#define B_CORE1_RESUME                  (1 << 1)

#define R_CORE0_STATUS                  (0x6070)
#define B_CORE_GATED                    (1 << 0)
#define B_HART0_HALT                    (1 << 1)
#define B_HART1_HALT                    (1 << 2)
#define B_CORE_AXIS_BUSY                (1 << 4)
#define R_CORE1_STATUS                  (0x9070)
#define VCP_C0_GPR0_SUSPEND_RESUME_FLAG (0x6040)
#define VCP_C0_GPR1_DRAM_RESV_ADDR      (0x6044)
#define VCP_C0_GPR2_DRAM_RESV_SIZE      (0x6048)
#define VCP_C0_GPR3_DRAM_RESV_LOGGER    (0x604C)
#define VCP_C0_GPR5_H0_REBOOT           (0x6054)
#define CORE_RDY_TO_REBOOT              (0x0034)
#define VCP_C0_GPR6_H1_REBOOT           (0x6058)
#define VCP_C1_GPR0_SUSPEND_RESUME_FLAG (0x9040)
#define VCP_C1_GPR1_DRAM_RESV_ADDR      (0x9044)
#define VCP_C1_GPR2_DRAM_RESV_SIZE      (0x9048)
#define VCP_C1_GPR3_DRAM_RESV_LOGGER    (0x904C)
#define VCP_C1_GPR5_H0_REBOOT           (0x9054)
#define VCP_C1_GPR6_H1_REBOOT           (0x9058)

/* sec GPR */
#define R_GPR2_SEC                      (0x0028)
#define MMUP_AP_SUSPEND                 (1U << 0)
#define R_GPR3_SEC                      (0x002C)
#define VCP_AP_SUSPEND                  (1U << 0)

/* vcp rdy */
#define VLP_AO_RSVD7                    (0x0000)
#define READY_BIT                       (1U << 1)

/* vcp Core ID definition */
enum vcp_core_id {
	VCP_ID          = 0,
	MMUP_ID         = 1,
	VCP_CORE_TOTAL  = 2,
};

/* vcp kernel smc server id */
enum mtk_tinysys_vcp_kernel_op {
	MTK_TINYSYS_VCP_KERNEL_OP_RESET_SET = 0,
	MTK_TINYSYS_VCP_KERNEL_OP_RESET_RELEASE,
	MTK_TINYSYS_VCP_KERNEL_OP_COLD_BOOT_VCP,
	MTK_TINYSYS_MMUP_KERNEL_OP_RESET_SET,
	MTK_TINYSYS_MMUP_KERNEL_OP_RESET_RELEASE,
	MTK_TINYSYS_MMUP_KERNEL_OP_SET_L2TCM_OFFSET,
	MTK_TINYSYS_MMUP_KERNEL_OP_SET_FW_SIZE,
	MTK_TINYSYS_MMUP_KERNEL_OP_COLD_BOOT_MMUP,
	MTK_TINYSYS_VCP_KERNEL_OP_NUM,
};

/**
 * struct mkimg_hdr - mtk image header format.
 *
 * @magic: mtk vcp image magic id
 * @dsz: mtk vcp image part binary size
 * @name: mtk vcp image part binary parttion name
 */
struct mkimg_hdr {
	u32 magic;
	u32 dsz;
	char name[VCM_IMAGE_NAME_MAXSZ];
};

/**
 * struct vcp_feature_tb - feature table structure definition.
 *
 * @feature: feature id
 * @core_id: feature using vcp core id
 * @enable: whether the feature is enabled or not
 */
struct vcp_feature_tb {
	u32 feature;
	enum vcp_core_id core_id;
	u32 enable;
};

/**
 * struct vcp_reserve_mblock - vcp reserved memory structure.
 *
 * @vcp_reserve_mem_id_t: reserved memory id
 * @start_phys: reserved memory phy addr
 * @start_iova: reserved memory dma map addr
 * @start_virt: reserved memory CPU virt addr
 * @size: reserved memory size
 */
struct vcp_reserve_mblock {
	enum vcp_reserve_mem_id_t num;
	phys_addr_t start_phys;
	dma_addr_t start_iova;
	void __iomem *start_virt;
	size_t size;
};

/**
 * struct vcp_region_info_st - config vcp image info sync to vcp bootloader.
 *
 * @ap_loader_start: (optional) - config vcp bootloader to copy loader start addr
 * @ap_loader_size: (optional) - config vcp bootloader to copy loader size
 * @ap_firmware_start: (optional) - config vcp bootloader to copy firmware start addr
 * @ap_firmware_size: (optional) - config vcp bootloader to copy firmware size
 * @ap_dram_start: config vcp run dram binary start addr
 * @ap_dram_size: config vcp run dram binary size
 * @ap_dram_backup_start: config vcp backup dram binary start addr
 * @struct_size: vcp image region info structure size
 * @l2tcm_offset: vcp two core using l2sram layout
 * @TaskContext_ptr: (optional) - vcp task context ptr for debug
 * @vcpctl:  (optional) - vcp control info
 * @regdump_start: (optional) - regdump start addr for debug
 * @regdump_size: (optional) - regdump size for debug
 * @ap_params_start: (optional) - params start addr
 * @sramlog_buf_offset: (optional) - sramlog_buf_offset for debug
 * @sramlog_end_idx_offset: (optional) - sramlog_end_idx_offset for debug
 * @sramlog_buf_maxlen: (optional) - sramlog_buf_maxlen for debug
 * @ap_loader_start_pa: (optional) - config vcp bootloader for loader start pa
 * @coredump_offset: (optional) - coredump_offset offset for debug
 * @coredump_dram_offset: (optional) - coredump_dram_offset offset for debug
 */
struct vcp_region_info_st {
	u32 ap_loader_start;
	u32 ap_loader_size;
	u32 ap_firmware_start;
	u32 ap_firmware_size;
	u32 ap_dram_start;
	u32 ap_dram_size;
	u32 ap_dram_backup_start;
	u32 struct_size;
	u32 l2tcm_offset;
	u32 TaskContext_ptr;
	u32 vcpctl;
	u32 regdump_start;
	u32 regdump_size;
	u32 ap_params_start;
	u32 sramlog_buf_offset;
	u32 sramlog_end_idx_offset;
	u32 sramlog_buf_maxlen;
	u32 ap_loader_start_pa;
	u32 coredump_offset;
	u32 coredump_dram_offset;
};

/* vcp common ready signale APIs */
int vcp_A_ready_ipi_handler(u32 id, void *prdata,
			    void *data, u32 len);
void vcp_reset_ready_flag(void);
bool is_vcp_ready_by_coreid(enum vcp_core_id core_id);
bool is_vcp_ready(enum feature_id id);

/* vcp common notify extern APIs */
int vcp_notify_work_init(struct mtk_vcp_device *vcp);
void vcp_extern_notify(enum vcp_core_id core_id,
		       enum VCP_NOTIFY_EVENT notify_status);
void vcp_A_register_notify(enum feature_id id,
			   struct notifier_block *nb);
void vcp_A_unregister_notify(enum feature_id id,
			     struct notifier_block *nb);
bool is_vcp_suspending(struct mtk_vcp_device *vcp);

/* vcp common reserved memory APIs */
int vcp_reserve_memory_ioremap(struct mtk_vcp_device *vcp);
phys_addr_t vcp_get_reserve_mem_phys(enum vcp_reserve_mem_id_t id);
dma_addr_t vcp_get_reserve_mem_iova(enum vcp_reserve_mem_id_t id);
void __iomem *vcp_get_reserve_mem_virt(enum vcp_reserve_mem_id_t id);
void __iomem *vcp_get_internal_sram_virt(struct mtk_vcp_device *vcp);
u32 vcp_get_reserve_mem_size(enum vcp_reserve_mem_id_t id);

/* vcp common load image API */
int mtk_vcp_load(struct rproc *rproc, const struct firmware *fw);

/* vcp common wdt irq init API */
int vcp_wdt_irq_init(struct mtk_vcp_device *vcp);

/* vcp common feature register/deregister APIs */
int vcp_A_register_feature(struct mtk_vcp_device *vcp,
			   enum feature_id id);
int vcp_A_deregister_feature(struct mtk_vcp_device *vcp,
			     enum feature_id id);
/* vcp common reset boot API */
int reset_vcp(struct mtk_vcp_device *vcp);

/* vcp common core hart shutdown API */
u32 wait_core_hart_shutdown(struct mtk_vcp_device *vcp, enum vcp_core_id core_id);
#endif
