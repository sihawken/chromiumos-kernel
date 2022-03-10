/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: jitao shi <jitao.shi@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
#include <linux/debugfs.h>
#include <linux/phy/phy.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/uaccess.h>
#include <video/videomode.h>
#define BUF_SIZE 4096
char read_buf[BUF_SIZE] = "\0";
#define  HELP_INFO_DSI \
	"\n" \
	"USAGE\n" \
	"        echo [ACTION]... > mtk_hdmi\n" \
	"\n" \
	"ACTION\n" \
	"\n" \
	"        res=fmt:\n" \
	"             set hdmi output video format\n" \
	"        getedid:\n" \
	"             'echo getedid > mtk_hdmi' command get edid of sink\n"

static int mtk_dp_debug_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}
static ssize_t mtk_dp_debug_read(struct file *file, char __user *ubuf,
				   size_t count, loff_t *ppos)
{
	return simple_read_from_buffer(ubuf, count, ppos, read_buf,
				       strlen(read_buf));
}

extern void mtk_debugfs_set_dp_phy_test_pattern(u8 pattern_type);
extern void mtk_debugfs_set_edp_phy_test_pattern(u8 pattern_type);

static int mtk_dp_process_cmd(char *cmd)
{
	char *opt;
	printk("dbg cmd: %s\n", cmd);
	opt = strsep(&cmd, " ");
	memset(read_buf, 0, BUF_SIZE);
	if (strncmp(opt, "dptest:", 7) == 0) {
		char *p = (char *)opt + 7;
		unsigned long pattern_type;
		if (kstrtoul(p, 16, &pattern_type))
			goto errcode;
		if ((pattern_type & 0x0f) == 1) {
			printk("dptest:0x%08X\n", pattern_type);
			mtk_debugfs_set_dp_phy_test_pattern(pattern_type);
		} else if ((pattern_type & 0x0f) == 2) {
			printk("dptest:0x%08X\n", pattern_type);
			mtk_debugfs_set_dp_phy_test_pattern(pattern_type);
		} else if ((pattern_type & 0x0f) == 3) {
			printk("dptest:0x%08X\n", pattern_type);
			mtk_debugfs_set_dp_phy_test_pattern(pattern_type);
		} else if ((pattern_type & 0x0f) == 4) {
			printk("dptest:0x%08X\n", pattern_type);
			mtk_debugfs_set_dp_phy_test_pattern(pattern_type);
		} else if ((pattern_type & 0x0f) == 5) {
			printk("dptest:0x%08X\n", pattern_type);
			mtk_debugfs_set_dp_phy_test_pattern(pattern_type);
		} else {
			printk("dptest:0x%08X\n", pattern_type);
			mtk_debugfs_set_dp_phy_test_pattern(pattern_type);
			goto errcode;
		}
	} else if (strncmp(opt, "edptest:", 8) == 0) {
		char *p = (char *)opt + 8;
		unsigned long epattern_type;
		if (kstrtoul(p, 16, &epattern_type))
			goto errcode;
		if ((epattern_type & 0x0f) == 1) {
			printk("edptest:0x%08X\n", epattern_type);
			mtk_debugfs_set_edp_phy_test_pattern(epattern_type);
		} else if ((epattern_type & 0x0f) == 2) {
			printk("edptest:0x%08X\n", epattern_type);
			mtk_debugfs_set_edp_phy_test_pattern(epattern_type);
		} else if ((epattern_type & 0x0f) == 3) {
			printk("edptest:0x%08X\n", epattern_type);
			mtk_debugfs_set_edp_phy_test_pattern(epattern_type);
		} else if ((epattern_type & 0x0f) == 4) {
			printk("edptest:0x%08X\n", epattern_type);
			mtk_debugfs_set_edp_phy_test_pattern(epattern_type);
		} else if ((epattern_type & 0x0f) == 5) {
			printk("edptest:0x%08X\n", epattern_type);
			mtk_debugfs_set_edp_phy_test_pattern(epattern_type);
		} else {
			printk("edptest:0x%08X\n", epattern_type);
			mtk_debugfs_set_edp_phy_test_pattern(epattern_type);
			goto errcode;
		}
	} else {
		goto errcode;
	}
	return 0;
errcode:
	printk("opt %s cmd %s ", opt, cmd);
	printk("invalid dbg command\n");
	return -1;
}
static ssize_t mtk_dp_debug_write(struct file *file, const char __user *ubuf,
				    size_t count, loff_t *ppos)
{
	char str_buf[64];
	size_t ret;
	ret = count;
	memset(str_buf, 0, sizeof(str_buf));
	if (count > sizeof(str_buf))
		count = sizeof(str_buf);
	if (copy_from_user(str_buf, ubuf, count))
		return -EFAULT;
	str_buf[count] = 0;
	mtk_dp_process_cmd(str_buf);
	return ret;
}
static const struct file_operations mtk_dp_debug_fops = {
	.read = mtk_dp_debug_read,
	.write = mtk_dp_debug_write,
	.open = mtk_dp_debug_open,
};

int mtk_drm_dp_debugfs_init(void)
{
	struct dentry *debugfs =
	    debugfs_create_file("mtk_dp", S_IFREG | S_IRUGO |
				S_IWUSR | S_IWGRP, NULL, NULL,
				&mtk_dp_debug_fops);
	if (IS_ERR(debugfs))
		return PTR_ERR(debugfs);
	return 0;
}
void mtk_drm_dsi_debugfs_exit(void)
{
}
