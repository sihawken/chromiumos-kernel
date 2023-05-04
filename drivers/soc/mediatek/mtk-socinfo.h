/* SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef __MTK_SOCINFO_H__
#define __MTK_SOCINFO_H__

#define MODULE_NAME	 "[mtk-socinfo]"

#define DEBUG_FOPS_RO(name)						\
	static int mtk_socinfo_##name##_debug_open(struct inode *inode,		\
					   struct file *filp)		\
	{								\
		return single_open(filp, mtk_socinfo_##name##_debug_show,	\
				   inode->i_private);			\
	}								\
	static const struct file_operations mtk_socinfo_##name##_debug_fops = {	\
		.owner = THIS_MODULE,					\
		.open = mtk_socinfo_##name##_debug_open,			\
		.read = seq_read,					\
		.llseek = seq_lseek,					\
		.release = single_release,				\
	}

#define MTK_SOCINFO_DENTRY_DATA(name)	{__stringify(name), &mtk_socinfo_##name##_debug_fops}

struct mtk_socinfo {
	struct device *dev;
	char *soc_name;
	size_t efuse_bytes;
	u32 *efuse;
};

#endif /* __MTK_SOCINFO_H__ */
