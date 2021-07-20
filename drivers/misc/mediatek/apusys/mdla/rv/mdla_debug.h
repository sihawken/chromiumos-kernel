/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __MDLA_DEBUG_H__
#define __MDLA_DEBUG_H__

#define DEBUG 1

#include <linux/types.h>
#include <linux/printk.h>
#include <linux/seq_file.h>

#define DEFINE_MDLA_DEBUGFS(name)  \
	struct dentry *mdla_d##name

#define REMOVE_MDLA_DEBUGFS(name) \
	debugfs_remove(mdla_d##name)


enum MDLA_DBGFS_TYPE {
	MDLA_PWR_TIME,
	MDLA_TIMEOUT,
	MDLA_ULOG,
	MDLA_TRACE_ENABLE,
	MDLA_CMD_CHECK,
	MDLA_PREEMPT_CNT,
	MDLA_PMU_COUNT
};

enum MDLA_DBGFS_DIR_TYPE {
	MDLA_DBGFS_READ,
	MDLA_DBGFS_WRITE,
};

#define DEFINE_IPI_DBGFS_ATTRIBUTE(name, TYPE_0, TYPE_1, fmt)		\
static int name ## _set(void *data, u64 val)				\
{									\
	mdla_ipi_send(TYPE_0, TYPE_1, val);				\
	*(u64 *)data = val;						\
	return 0;							\
}									\
static int name ## _get(void *data, u64 *val)				\
{									\
	mdla_ipi_recv(TYPE_0, TYPE_1, val);				\
	*(u64 *)data = *val;						\
	return 0;							\
}									\
static int name ## _open(struct inode *i, struct file *f)		\
{									\
	__simple_attr_check_format(fmt, 0ull);				\
	return simple_attr_open(i, f, name ## _get, name ## _set, fmt);	\
}									\
static const struct file_operations name ## _fops = {			\
	.owner	 = THIS_MODULE,						\
	.open	 = name ## _open,					\
	.release = simple_attr_release,					\
	.read	 = debugfs_attr_read,					\
	.write	 = debugfs_attr_write,					\
	.llseek  = no_llseek,						\
}

/*
 * type0: Distinguish pwr_time, timeout, klog, or CX
 * type1: prepare to C1~C16
 * dir  : Distinguish read or write
 * data : store data
 */

struct mdla_dbgfs_data {
	uint32_t type0;
	uint16_t type1;
	uint16_t dir;
	uint64_t data;
};

int mdla_ipi_send(int type_0, int type_1, u64 val);
int mdla_ipi_recv(int type_0, int type_1, u64 *val);

int mdla_debugfs_init(void);

void mdla_debugfs_exit(void);

#endif

