/* SPDX-License-Identifier: GPL-2.0 */

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __ADSP_HELPER_H__
#define __ADSP_HELPER_H__

#include "adsp_reg.h"
#include "adsp_ipc.h"
#include <linux/of_irq.h>
#include <linux/platform_device.h>

#define ADSP_DEBUG
#define DSP_LOG_BUF_MAGIC          (0x67676F6C)

/*
 * Design const definition with specifi platform.
 * SHARED_SRAM
 * HEAD|---logger(3KB)---+---IPC(1KB)---|TAIL
 */
#define SIZE_SHARED_SRAM_FOR_LOGGER   (0x0c00)  /* 3KB */
#define SIZE_SHARED_SRAM_FOR_IPC      (0x0300)
#define ADSP_TINY_DEBUG_SIZE (0x0100)

#define TOTAL_SIZE_SHARED_SRAM_FROM_TAIL  \
		(SIZE_SHARED_SRAM_FOR_LOGGER + SIZE_SHARED_SRAM_FOR_IPC + ADSP_TINY_DEBUG_SIZE)

#define TOTAL_SIZE_SHARED_DRAM_FROM_TAIL  (0xe00000)


// TSIP-L2TCM
#define SRAM_PHYS_BASE_FROM_DSP_VIEW  (0x40000000) /* MT8192 DSP view */
#define DRAM_PHYS_BASE_FROM_DSP_VIEW  (0x50000000) /* MT8192 DSP view */

#define ADSP_SRAM_POOL_CON_ADDR      0x1080c030
#define DSP_SRAM_POOL_PD_MASK        0xf
#define DSP_EMI_MAP_ADDR             0x1080c81c

struct hifi3dsp_log_ctrl {
	u32 magic;
	u32 start;
	u32 size;
	u32 offset;
	uint full;
	u32 last_print_to;
};

/*
 * Global important adsp data structure.
 */
struct adsp_chip_info {
	phys_addr_t pa_sram;
	phys_addr_t pa_dram; /* adsp dram physical base */
	phys_addr_t pa_cfgreg;
	phys_addr_t pa_mboxreg[DSP_MBOX_NUM];
	u32 srammsize;
	u32 dramsize;
	u32 cfgregsize;
	u32 mboxsize[DSP_MBOX_NUM];
	void __iomem *va_sram; /* corresponding to pa_sram */
	void __iomem *va_dram; /* corresponding to pa_dram */
	void __iomem *va_cfgreg;
	void __iomem *va_mboxreg[DSP_MBOX_NUM];
	void __iomem *shared_sram; /* part of  va_sram */
	void __iomem *shared_dram; /* part of  va_dram */
	void __iomem *pa_dtcm_c0; 
	void __iomem *pa_itcm_c0; 
	phys_addr_t adsp_bootup_addr;
	int adsp_bootup_done;
};

struct mt8192_priv {
	struct device *dev;
	struct snd_sof_dev *sdev;

	/* DSP IPC handler */
	struct mbox_controller *adsp_mbox;
	struct mtk_adsp_ipi ipi[DSP_MBOX_NUM];

	/* Power domain handling */
	int num_domains;
	struct device **pd_dev;
	struct device_link **link;

	struct adsp_chip_info *adsp;
};

extern int g_dsp_wdt_irq_id;

/* adsp helper api */
extern int platform_parse_resource(struct platform_device *pdev, void *data);
extern int adsp_shared_base_ioremap(struct platform_device *pdev, void *data);
extern int adsp_wdt_device_init(struct platform_device *pdev);
extern void adsp_wdt_stop(void);
extern irqreturn_t mtk_dsp_wdt_isr(int irq, void *dev_id);
extern int adsp_wdt_device_remove(struct platform_device *pdev);
extern int register_adsp_wdt_notifier(struct notifier_block *nb);
extern int unregister_adsp_wdt_notifier(struct notifier_block *nb);
extern int adsp_must_setting_early(struct device *dev,  void *data);
extern int adsp_clock_power_on(struct device *dev);
extern int adsp_clock_power_off(struct device *dev);
extern void hifixdsp_boot_sequence(u32 boot_addr);
extern void hifixdsp_shutdown(void);
extern int adsp_remove_setting_after_shutdown(void);
extern int adsp_shutdown_notify_check(void);
extern void init_adsp_sysram_reserve_mblock(phys_addr_t pbase,
				void __iomem *vbase);
extern void *get_adsp_chip_data(void);
extern void __iomem *get_adsp_reg_base(void);
extern void __iomem *get_mbox_reg_base(u32 id);
extern int adsp_create_sys_files(struct device *dev);
extern void adsp_destroy_sys_files(struct device *dev);
extern unsigned int is_from_suspend;
#endif
