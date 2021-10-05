// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/debugfs.h>
#include <linux/uaccess.h>
#include <linux/types.h>
#include <linux/string.h>

#include "mdla_debug.h"
#include "mdla_ipi.h"

#define MDLA_PMU_COUNT_NUMBER 15

/* global variables */
static uint32_t mdla_ulog;
static uint64_t mdla_timeout;
static uint64_t mdla_poweroff_time;
static uint64_t mdla_pmu_count[MDLA_PMU_COUNT_NUMBER];
static uint64_t mdla_pmu_trace;
static uint64_t mdla_preemptcnt;
static uint64_t mdla_cmd_check;

#if 0
static struct mdla_dbgfs_data ipi_cmd_compl_reply;
static struct mutex mdla_ipi_mtx;
#endif

DEFINE_MDLA_DEBUGFS(root);
DEFINE_MDLA_DEBUGFS(timeout);
DEFINE_MDLA_DEBUGFS(poweroff_time);
DEFINE_MDLA_DEBUGFS(ulog);
DEFINE_MDLA_DEBUGFS(C1);
DEFINE_MDLA_DEBUGFS(C2);
DEFINE_MDLA_DEBUGFS(C3);
DEFINE_MDLA_DEBUGFS(C4);
DEFINE_MDLA_DEBUGFS(C5);
DEFINE_MDLA_DEBUGFS(C6);
DEFINE_MDLA_DEBUGFS(C7);
DEFINE_MDLA_DEBUGFS(C8);
DEFINE_MDLA_DEBUGFS(C9);
DEFINE_MDLA_DEBUGFS(C10);
DEFINE_MDLA_DEBUGFS(C11);
DEFINE_MDLA_DEBUGFS(C12);
DEFINE_MDLA_DEBUGFS(C13);
DEFINE_MDLA_DEBUGFS(C14);
DEFINE_MDLA_DEBUGFS(C15);
DEFINE_MDLA_DEBUGFS(preempt_times);
DEFINE_MDLA_DEBUGFS(pmu_trace);
DEFINE_MDLA_DEBUGFS(cmd_check);

DEFINE_IPI_DBGFS_ATTRIBUTE(ulog,    MDLA_ULOG,     0, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(timeout, MDLA_TIMEOUT,  0, "%llu ms\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(pwrtime, MDLA_PWR_TIME, 0, "%llu ms\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(pmu_trace, MDLA_TRACE_ENABLE, 0, "%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(cmd_check, MDLA_CMD_CHECK, 0, "%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C1, MDLA_PMU_COUNT,  1, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C2, MDLA_PMU_COUNT,  2, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C3, MDLA_PMU_COUNT,  3, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C4, MDLA_PMU_COUNT,  4, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C5, MDLA_PMU_COUNT,  5, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C6, MDLA_PMU_COUNT,  6, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C7, MDLA_PMU_COUNT,  7, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C8, MDLA_PMU_COUNT,  8, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE( C9, MDLA_PMU_COUNT,  9, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(C10, MDLA_PMU_COUNT, 10, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(C11, MDLA_PMU_COUNT, 11, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(C12, MDLA_PMU_COUNT, 12, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(C13, MDLA_PMU_COUNT, 13, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(C14, MDLA_PMU_COUNT, 14, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(C15, MDLA_PMU_COUNT, 15, "0x%llx\n");
DEFINE_IPI_DBGFS_ATTRIBUTE(preempt_times, MDLA_PREEMPT_CNT, 0, "%llu\n");

int mdla_debugfs_init(void)
{
	int ret;

	mdla_ulog = 1;
	mdla_timeout = 1;
	mdla_poweroff_time = 0;

	mdla_droot = debugfs_create_dir("mdla", NULL);
	ret = IS_ERR_OR_NULL(mdla_droot);
	if (ret) {
		pr_info("failed to create debug dir.\n");
		return ret;
	}
#if 0
	mutex_init(&mdla_ipi_mtx);
	// register for receive remote reply for our compl send
	apu_ctrl_register_channel(MDLA_SEND_CMD_COMPL_ID, NULL, NULL,
				  &ipi_cmd_compl_reply,
				  sizeof(ipi_cmd_compl_reply));
#endif
	mdla_dtimeout = debugfs_create_file("timeout", 0660, mdla_droot,
		&mdla_timeout, &timeout_fops);
	mdla_dpoweroff_time = debugfs_create_file("poweroff_time",
		0660, mdla_droot, &mdla_poweroff_time, &pwrtime_fops);
	mdla_dulog = debugfs_create_file("ulog", 0660, mdla_droot,
		&mdla_ulog, &ulog_fops);
	mdla_dcmd_check = debugfs_create_file("cmd_check", 0660, mdla_droot,
		&mdla_cmd_check, &cmd_check_fops);

	mdla_dpmu_trace  = debugfs_create_file( "pmu_trace", 0660, mdla_droot,
		&mdla_pmu_trace, &pmu_trace_fops);
	mdla_dC1  = debugfs_create_file( "c1", 0660, mdla_droot,
		&mdla_pmu_count[0],  &C1_fops);
	mdla_dC2  = debugfs_create_file( "c2", 0660, mdla_droot,
		&mdla_pmu_count[1],  &C2_fops);
	mdla_dC3  = debugfs_create_file( "c3", 0660, mdla_droot,
		&mdla_pmu_count[2],  &C3_fops);
	mdla_dC4  = debugfs_create_file( "c4", 0660, mdla_droot,
		&mdla_pmu_count[3],  &C4_fops);
	mdla_dC5  = debugfs_create_file( "c5", 0660, mdla_droot,
		&mdla_pmu_count[4],  &C5_fops);
	mdla_dC6  = debugfs_create_file( "c6", 0660, mdla_droot,
		&mdla_pmu_count[5],  &C6_fops);
	mdla_dC7  = debugfs_create_file( "c7", 0660, mdla_droot,
		&mdla_pmu_count[6],  &C7_fops);
	mdla_dC8  = debugfs_create_file( "c8", 0660, mdla_droot,
		&mdla_pmu_count[7],  &C8_fops);
	mdla_dC9  = debugfs_create_file( "c9", 0660, mdla_droot,
		&mdla_pmu_count[8],  &C9_fops);
	mdla_dC10 = debugfs_create_file("c10", 0660, mdla_droot,
		&mdla_pmu_count[9],  &C10_fops);
	mdla_dC11 = debugfs_create_file("c11", 0660, mdla_droot,
		&mdla_pmu_count[10], &C11_fops);
	mdla_dC12 = debugfs_create_file("c12", 0660, mdla_droot,
		&mdla_pmu_count[11], &C12_fops);
	mdla_dC13 = debugfs_create_file("c13", 0660, mdla_droot,
		&mdla_pmu_count[12], &C13_fops);
	mdla_dC14 = debugfs_create_file("c14", 0660, mdla_droot,
		&mdla_pmu_count[13], &C14_fops);
	mdla_dC15 = debugfs_create_file("c15", 0660, mdla_droot,
		&mdla_pmu_count[14], &C15_fops);

	mdla_dpreempt_times = debugfs_create_file("preempt_times", 0660, mdla_droot,
		&mdla_preemptcnt, &preempt_times_fops);
	return ret;
}

void mdla_debugfs_exit(void)
{
#if 0
	mutex_destroy(&mdla_ipi_mtx);
	apu_ctrl_unregister_channel(MDLA_SEND_CMD_COMPL_ID);
#endif
#if 0
	REMOVE_MDLA_DEBUGFS(timeout);
	REMOVE_MDLA_DEBUGFS(poweroff_time);
	REMOVE_MDLA_DEBUGFS(ulog);
	REMOVE_MDLA_DEBUGFS(root);
	REMOVE_MDLA_DEBUGFS(pmu_trace);
	REMOVE_MDLA_DEBUGFS(C1);
	REMOVE_MDLA_DEBUGFS(C2);
	REMOVE_MDLA_DEBUGFS(C3);
	REMOVE_MDLA_DEBUGFS(C4);
	REMOVE_MDLA_DEBUGFS(C5);
	REMOVE_MDLA_DEBUGFS(C6);
	REMOVE_MDLA_DEBUGFS(C7);
	REMOVE_MDLA_DEBUGFS(C8);
	REMOVE_MDLA_DEBUGFS(C9);
	REMOVE_MDLA_DEBUGFS(C10);
	REMOVE_MDLA_DEBUGFS(C11);
	REMOVE_MDLA_DEBUGFS(C12);
	REMOVE_MDLA_DEBUGFS(C13);
	REMOVE_MDLA_DEBUGFS(C14);
	REMOVE_MDLA_DEBUGFS(C15);
	REMOVE_MDLA_DEBUGFS(preempt_times);
#endif
	debugfs_remove_recursive(mdla_droot);
}

#if 0
int mdla_ipi_send(int type_0, int type_1, u64 val)
{
	struct mdla_dbgfs_data ipi_cmd_send;

	ipi_cmd_send.type0  = type_0;
	ipi_cmd_send.type1  = type_1;
	ipi_cmd_send.dir    = MDLA_DBGFS_WRITE;
	ipi_cmd_send.data   = val;

	mutex_lock(&mdla_ipi_mtx);
	apu_ctrl_send_msg(MDLA_SEND_CMD_COMPL_ID, &ipi_cmd_send,
				sizeof(ipi_cmd_send), 1000);
	mutex_unlock(&mdla_ipi_mtx);

	return 0;
}

int mdla_ipi_recv(int type_0, int type_1, u64 *val)
{
	struct mdla_dbgfs_data ipi_cmd_send;

	ipi_cmd_send.type0  = type_0;
	ipi_cmd_send.type1  = type_1;
	ipi_cmd_send.dir    = MDLA_DBGFS_READ;
	ipi_cmd_send.data   = 0;

	mutex_lock(&mdla_ipi_mtx);
	apu_ctrl_send_msg(MDLA_SEND_CMD_COMPL_ID, &ipi_cmd_send,
				sizeof(ipi_cmd_send), 1000);
	*val  = (u64)ipi_cmd_compl_reply.data;
	mutex_unlock(&mdla_ipi_mtx);

	return 0;
}
#endif
