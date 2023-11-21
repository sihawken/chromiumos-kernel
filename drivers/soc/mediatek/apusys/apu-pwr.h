/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#ifndef APU_PWR_H
#define APU_PWR_H

#include <linux/rpmsg.h>

struct apupwr_plat_data {
	const char *plat_name;
};

struct apu_power {
	struct device *dev;
	const struct apupwr_plat_data *plat_data;

	/* ipi */
	struct rpmsg_driver rx_rpmsg_driver;
	struct rpmsg_device *rx_rpmsg_device;

	/* thermal */
	const char *tz_name;
};

/* request send from AP to uP */
enum apupwr_rpmsg_cmd {
	APUPWR_DEV_CTL,
	APUPWR_DEV_SET_OPP,
	APUPWR_DUMP_OPP_TBL,
	APUPWR_DUMP_OPP_TBL2,
	APUPWR_CURR_STATUS,
	APUPWR_PWR_PROFILING,
	APUPWR_CLK_SET_RATE,
	APUPWR_BUK_SET_VOLT,
	APUPWR_ARE_DBG,
	APUPWR_DPIDLE_SKIP,
	APUPWR_THERMAL_GET_TEMP,
	APUPWR_RPMSG_CMD_MAX,
};

/* power cmd format (from AP to uP) */
struct apupwr_rpmsg_data {
	enum apupwr_rpmsg_cmd cmd;
	int data0;
	int data1;
	int data2;
	int data3;
};

int apu_power_ipi_init(struct device *dev);
void apu_power_ipi_exit(struct device *dev);

#endif