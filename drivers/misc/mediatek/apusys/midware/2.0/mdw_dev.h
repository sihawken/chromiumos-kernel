/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __APUSYS_MDW_DEV_H__
#define __APUSYS_MDW_DEV_H__

#include <linux/device.h>
#include <linux/miscdevice.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>
#include "mdw_cmd.h"
#include "mdw_msg.h"

#define APUSYS_DEVICE_MAX 64

enum {
	MDW_PARAM_UPLOG,
	MDW_PARAM_PREEMPT_POLICY,
	MDW_PARAM_SCHED_POLICY,

	MDW_PARAM_MAX,
};

struct mdw_dev {
	struct device *dev;
	struct miscdevice misc;
	struct mdw_ipi_msg msg; // buffer for communication with up
	struct mdw_ipi_msg tmp_msg;

	struct mdw_ipi_param param;

	/* up dev */
	atomic_t is_init;

	struct list_head m_item; // to mgr
	struct list_head s_list; // for sync msg
	struct mutex msg_mtx;

	uint64_t magic;
	uint8_t version;
	uint64_t dev_bmp;
	uint8_t dev_num[APUSYS_DEVICE_MAX];

	atomic_t clock_flag;
	struct list_head c_list; // for cmd
	struct work_struct c_wk; // for re-trigger cmd after unlock

	void (*show)(struct mdw_dev *md);
	int (*handshake)(struct mdw_dev *md);
	int (*set_param)(struct mdw_dev *md, uint32_t idx, uint32_t val);
	uint32_t (*get_param)(struct mdw_dev *md, uint32_t idx);
	int (*set_power)(struct mdw_dev *md, uint32_t type, uint8_t idx);
	int (*run_async)(struct mdw_dev *md, struct mdw_apu_cmd *c);
	int (*wait_cmd)(struct mdw_dev *md, struct mdw_apu_cmd *c);
	int (*lock)(struct mdw_dev *md);
	int (*unlock)(struct mdw_dev *md);
	void (*destroy)(struct mdw_dev *md);

	struct mutex mtx;
};

struct mdw_dev *mdw_dev_create(struct platform_device *pdev);
struct mdw_dev *mdw_dev_get_md(void);
void mdw_dev_show_all(void);

unsigned long long mdw_dev_get_magic(void);
unsigned int mdw_dev_get_ver(void);
unsigned long long mdw_dev_get_dev_bmp(void);
int mdw_dev_get_dev_num(uint32_t type);

int mdw_dev_init(void);
void mdw_dev_exit(void);

#endif
