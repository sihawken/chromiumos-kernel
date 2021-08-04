/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _APUSYS_LOG_H_
#define _APUSYS_LOG_H_

extern int g_pwr_log_level;
extern int g_pwr_ulog_level;

enum {
	APUSYS_PWR_LOG_ERR,
	APUSYS_PWR_LOG_WARN,
	APUSYS_PWR_LOG_INFO,
	APUSYS_PWR_LOG_DEBUG,
	APUSYS_PWR_LOG_VERBOSE,
};

#define PWR_TAG "[apu_power_3.0]"
#define LOG_PM(format, args...) \
	do { \
		if (g_pwr_log_level >= APUSYS_PWR_LOG_WARN) \
			pr_info(PWR_TAG "[pm] " format, ##args); \
	} while (0)

#define LOG_INF(format, args...) \
	do { \
		if (g_pwr_log_level >= APUSYS_PWR_LOG_INFO) \
			pr_info(PWR_TAG " " format, ##args); \
	} while (0)

#define LOG_WRN(format, args...) \
	do { \
		if (g_pwr_log_level >= APUSYS_PWR_LOG_WARN) \
			pr_info(PWR_TAG "[warn] " format, ##args); \
	} while (0)

#define LOG_ERR(format, args...)    pr_info(PWR_TAG "[error] " format, ##args)
#define LOG_DBG(format, args...) \
	do { \
		if (g_pwr_log_level >= APUSYS_PWR_LOG_DEBUG) \
			pr_info(PWR_TAG " " format, ##args); \
	} while (0)

#endif
