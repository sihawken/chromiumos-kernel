/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _APUSYS_POWER_H_
#define _APUSYS_POWER_H_

#include <linux/platform_device.h>
#include <linux/rpmsg.h>

/******************************************************
 * for apusys power platform device API
 ******************************************************/

enum EFUSE_INOF {
	EF_SEGMENT = 0,	// 30
	EF_POD19 = 1,	// 69
	EF_POD26 = 2,	// 209
	APUSYS_EFUSE_NUM,
};

enum POWER_CALLBACK_USER {
	IOMMU = 0,
	REVISOR = 1,
	MNOC = 2,
	DEVAPC = 3,
	APUSYS_POWER_CALLBACK_USER_NUM,
};

enum DVFS_USER {
	VPU0 = 0,
	VPU1,
	MDLA0,
	APUSYS_DVFS_USER_NUM,

	EDMA = 0x10,	// power user only
	REVISER, // power user only
	APUSYS_POWER_USER_NUM,
};

// do not remove TYPE_MDLA even if no mdla device in your platform
enum DVFS_USER_TYPE {
	TYPE_VPU,
	TYPE_MDLA,
	DVFS_USER_TYPE_NUM,
	TYPE_UNKNOWN,
};

// keep power data for vpu, mdla engine driver (per core usage)
struct apu_dev_power_data {
	int dev_type;
	int dev_core;
	void *pdata;
};

struct power_base_data {
	struct device *dev;
	void __iomem *swap_base_addr;
	void __iomem *rpc_base_addr;
	void __iomem *pcu_base_addr;
	void __iomem *vcore_base_addr;
	void __iomem *conn_base_addr;
	void __iomem *spm_base_addr;
	void __iomem *vpu0_base_addr;
	void __iomem *vpu1_base_addr;
	void __iomem *mdla0_base_addr;
};

struct apusys_power_device {
	struct device *dev;
	struct workqueue_struct *apusys_power_wq;
	struct task_struct *power_task_handle;




	struct power_base_data power_base;
	spinlock_t pwr_info_lock;
	struct regulator *vvpu_reg_id;
	struct regulator *vmdla_reg_id;
	struct regulator *vcore_reg_id;
	struct regulator *vsram_reg_id;
	bool autobuck_ctl;
	u32 efuse[APUSYS_EFUSE_NUM];
	struct rpmsg_driver tx_rpmsg_driver;
	struct rpmsg_device *tx_rpmsg_device;
	struct rpmsg_driver rx_rpmsg_driver;
	struct rpmsg_device *rx_rpmsg_device;	
};

struct apupwr_plat_reg {
	u32 opp_user;
	u32 opp_thermal;
	u32 opp_curr;
	u32 opp_mask;
};

struct apupwr_plat_data {
	u32 flags;
	struct device *dev;
	struct apupwr_plat_reg *plat_regs;
};

/* APUSYS Common Usage */
extern bool apusys_power_check(void);
extern int apu_power_device_register(enum DVFS_USER, struct platform_device *pdev);
extern void apu_power_device_unregister(enum DVFS_USER);
extern int apu_power_callback_device_register(enum POWER_CALLBACK_USER user,
		void (*power_on_callback)(void *para),
		void (*power_off_callback)(void *para));
extern void apu_power_callback_device_unregister(enum POWER_CALLBACK_USER user);
extern bool apu_get_power_on_status(enum DVFS_USER user);

//extern int aputop_power_on(struct apusys_power_device *apusys_power);
//extern int aputop_power_off(struct apusys_power_device *apusys_power);
//extern int apu_device_power_on(struct apusys_power_device *apusys_power, enum DVFS_USER);
//extern int apu_device_power_off(struct apusys_power_device *apusys_power, enum DVFS_USER);
//extern void apu_device_set_opp(struct apusys_power_device *apusys_power,
		//enum DVFS_USER user, uint8_t opp);

extern int power_remote_init(struct apusys_power_device *apusys_power);
extern void power_remote_exit(struct apusys_power_device *apusys_power);
#endif
