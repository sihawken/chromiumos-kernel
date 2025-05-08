//SPDX-License-Identifier: MediaTekProprietary
/*
* Copyright Statement:
* This software/firmware and related documentation ("MediaTek Software") are
* protected under relevant copyright laws. The information contained herein
* is confidential and proprietary to MediaTek Inc. and/or its licensors.
* Without the prior written permission of MediaTek inc. and/or its licensors,
* any reproduction, modification, use or disclosure of MediaTek Software,
* and information contained herein, in whole or in part, shall be strictly prohibited.
*
* Copyright  (c) 2023 MediaTek Inc. All rights reserved.
*
* BY OPENING THIS FILE, RECEIVER HEREBY UNEQUIVOCALLY ACKNOWLEDGES AND AGREES
* THAT THE SOFTWARE/FIRMWARE AND ITS DOCUMENTATIONS ("MEDIATEK SOFTWARE")
* RECEIVED FROM MEDIATEK AND/OR ITS REPRESENTATIVES ARE PROVIDED TO RECEIVER ON
* AN "AS-IS" BASIS ONLY. MEDIATEK EXPRESSLY DISCLAIMS ANY AND ALL WARRANTIES,
* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE IMPLIED WARRANTIES OF
* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE OR NONINFRINGEMENT.
* NEITHER DOES MEDIATEK PROVIDE ANY WARRANTY WHATSOEVER WITH RESPECT TO THE
* SOFTWARE OF ANY THIRD PARTY WHICH MAY BE USED BY, INCORPORATED IN, OR
* SUPPLIED WITH THE MEDIATEK SOFTWARE, AND RECEIVER AGREES TO LOOK ONLY TO SUCH
* THIRD PARTY FOR ANY WARRANTY CLAIM RELATING THERETO. RECEIVER EXPRESSLY ACKNOWLEDGES
* THAT IT IS RECEIVER'S SOLE RESPONSIBILITY TO OBTAIN FROM ANY THIRD PARTY ALL PROPER LICENSESss
* CONTAINED IN MEDIATEK SOFTWARE. MEDIATEK SHALL ALSO NOT BE RESPONSIBLE FOR ANY MEDIATEK
* SOFTWARE RELEASES MADE TO RECEIVER'S SPECIFICATION OR TO CONFORM TO A PARTICULAR
* STANDARD OR OPEN FORUM. RECEIVER'S SOLE AND EXCLUSIVE REMEDY AND MEDIATEK'S ENTIRE AND
* CUMULATIVE LIABILITY WITH RESPECT TO THE MEDIATEK SOFTWARE RELEASED HEREUNDER WILL BE,
* AT MEDIATEK'S OPTION, TO REVISE OR REPLACE THE MEDIATEK SOFTWARE AT ISSUE,
* OR REFUND ANY SOFTWARE LICENSE FEES OR SERVICE CHARGE PAID BY RECEIVER TO
* MEDIATEK FOR SUCH MEDIATEK SOFTWARE AT ISSUE.
* The following software/firmware and/or related documentation ("MediaTek Software")
* have been modified by MediaTek Inc. All revisions are subject to any receiver's
* applicable license agreements with MediaTek Inc.
*/

#undef  BIT
#define BIT(bit)					(1U << (bit))
/* static void __iomem *cspm_base; */
#define csram_read(offs)	__raw_readl(csram_base + (offs))
#define csram_write(offs, val)	__raw_writel(val, csram_base + (offs))

#define TAG	"[Power/cpufreq] "
#define tag_pr_info(fmt, args...)	pr_info(TAG fmt, ##args)
#define tag_pr_notice(fmt, args...)	pr_notice(TAG fmt, ##args)

#include <linux/version.h>
#if (KERNEL_VERSION(5, 17, 0) <= LINUX_VERSION_CODE)
#define PDE_DATA(x) pde_data(x)
#endif

#define PROC_FOPS_RW(name)						\
	static int name ## _proc_open(struct inode *inode, struct file *file)\
{									\
	return single_open(file, name ## _proc_show, PDE_DATA(inode));	\
}									\
static const struct proc_ops name ## _proc_fops = {		\
	.proc_open           = name ## _proc_open,				\
	.proc_read           = seq_read,					\
	.proc_lseek         = seq_lseek,					\
	.proc_release        = single_release,				\
	.proc_write          = name ## _proc_write,				\
}

#define PROC_FOPS_RO(name)                                                     \
	static int name##_proc_open(struct inode *inode, struct file *file)    \
	{                                                                      \
		return single_open(file, name##_proc_show, PDE_DATA(inode));   \
	}                                                                      \
	static const struct proc_ops name##_proc_fops = {               \
		.proc_open = name##_proc_open,                                      \
		.proc_read = seq_read,                                              \
		.proc_lseek = seq_lseek,                                           \
		.proc_release = single_release,                                     \
	}

#define PROC_ENTRY(name)	{__stringify(name), &name ## _proc_fops}
#define PROC_ENTRY_DATA(name)	\
{__stringify(name), &name ## _proc_fops, g_ ## name}
#define LAST_LL_CORE	3
#define MAX_CLUSTER_NRS	4
#define _BITMASK_(_bits_)               \
(((unsigned int) -1 >> (31 - ((1) ? _bits_))) & ~((1U << ((0) ? _bits_)) - 1))
#define _GET_BITS_VAL_(_bits_, _val_)   \
(((_val_) & (_BITMASK_(_bits_))) >> ((0) ? _bits_))

#define OFFS_CCI_TBL_USER    0x0F94
#define OFFS_CCI_TOGGLE_BIT  0x0F98
#define OFFS_CCI_TBL_MODE 0x0F9C
#define OFFS_CCI_IDX      0x0550
#define OFFS_CCI_ENABLE   0x1168
#define OFFS_CCI_OPP_SEND 0x03F8
#define OFFS_DSU_CONTROL_MAX_FREQ 0x480
#define OFFS_DSU_CONTROL_MIN_FREQ 0x484
#define OFFS_DSU_CONTROL_FREQ_SEND 0x03F8
#define OFFS_DSU_CONTROL_MODE 0x0F98

enum dsu_user {
	DSU_CMD,
	SWPM,
	FPS_PERF,
};

struct pll_addr_offs {
	unsigned int armpll_con;
	unsigned int clkdiv_cfg;
};

struct pll_addr {
	unsigned int reg_addr[2];
};

enum {
	IPI_DVFS_INIT,
	IPI_SET_VOLT,
	IPI_SET_FREQ,
	IPI_GET_VOLT,
	IPI_GET_FREQ,

	NR_DVFS_IPI,
};

struct cdvfs_data {
	unsigned int cmd;
	union {
		struct {
			unsigned int arg[3];
		} set_fv;
	} u;
};

enum mcucfg_ver {
	MCUCFG_V0, /* armpll in apmixed */
	MCUCFG_V1, /* armpll in mcusys */
	MAX_MCUCFG_VERSION,
};

extern int mtk_eem_init(struct platform_device *pdev);
