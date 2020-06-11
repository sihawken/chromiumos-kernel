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
#include <drm/drmP.h>
#include <drm/drm_mipi_dsi.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/uaccess.h>
#include <video/videomode.h>
#include "mtk_drm_drv.h"
#include "mtk_drm_ddp_comp.h"
#include "mtk_drm_debugfs.h"

unsigned int mtk_ovl_layer_disable;
unsigned int mtk_ovl_layer_id;
unsigned int mtk_ovl_irq_id = 0x2;
unsigned int mtk_rdma_irq_id = 0x2;
unsigned int mtk_drm_debug;

#define BUF_SIZE 4096
char read_buf[BUF_SIZE] = "\0";

static char STR_HELP[] =
	"\n"
	"USAGE\n"
	"        echo [ACTION]... > mtkdrm\n"
	"\n"
	"ACTION\n"
	"\n"
	"        dump:\n"
	"             dump all hw registers\n"
	"\n"
	"        regw:addr=val\n"
	"             write hw register\n"
	"\n"
	"        regr:addr\n"
	"             read hw register\n";

#ifndef DDP_STR_CONVERT
#define DDP_STR_CONVERT(p, val, base, action)\
	do {			\
		int ret = 0;	\
		const char *tmp;	\
		tmp = strsep(p, ","); \
		if (tmp == NULL) { \
			*val = 0; \
			break; \
		} \
		if (strcmp(#base, "int") == 0) \
			ret = kstrtoint(tmp, 0, (int *)val); \
		else if (strcmp(#base, "uint") == 0)\
			ret = kstrtouint(tmp, 0, (unsigned int *)val); \
		else if (strcmp(#base, "ul") == 0) \
			ret = kstrtoul(tmp, 0, (unsigned long *)val); \
		else \
			*val = 0; \
		if (ret != 0) {\
			pr_info("[ERROR]kstrtoint/kstrtouint/kstrtoul return error: %d\n" \
				"  file : %s, line : %d\n",		\
				ret, __FILE__, __LINE__);\
			action; \
		} \
	} while (0)
#endif

void mtk_drm_debug_printk(const char *format, ...)
{
	struct va_format vaf;
	va_list args;
	int ret;
	char tmp_buf[512] = "\0";

	va_start(args, format);
	vaf.fmt = format;
	vaf.va = &args;

	printk(KERN_ERR "%pV", &vaf);

	ret = sprintf(tmp_buf, "%pV", &vaf);
	if (ret <= 0L)
		printk("auto regr fail\n");

	strncat(read_buf, tmp_buf, strlen(tmp_buf));

	va_end(args);
}

static int mtk_drm_debug_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static ssize_t mtk_drm_debug_read(struct file *file, char __user *ubuf,
				   size_t count, loff_t *ppos)
{
	return simple_read_from_buffer(ubuf, count, ppos, read_buf,
				       strlen(read_buf));
}

struct mtk_drm_debugfs_table {
	char name[15];
	void __iomem *reg;
	unsigned int reg_base;
};

struct mtk_drm_debugfs_table gdrm_disp_table[DDP_COMPONENT_ID_MAX] = {
	[DDP_COMPONENT_OVL0]	= { "OVL0", },
	[DDP_COMPONENT_OVL1]	= { "OVL1", },
	[DDP_COMPONENT_OVL_2L0]	= { "OVL0_2L", },
	[DDP_COMPONENT_OVL_2L1]	= { "OVL1_2L", },
	[DDP_COMPONENT_OVL_2L2]	= { "OVL2_2L", },
	[DDP_COMPONENT_COLOR0]	= { "COLOR0", },
	[DDP_COMPONENT_COLOR1]	= { "COLOR1", },
	[DDP_COMPONENT_CCORR]	= { "CCORR0",  },
	[DDP_COMPONENT_AAL0]	= { "AAL0", },
	[DDP_COMPONENT_OD0]	= { "OD0", },
	[DDP_COMPONENT_GAMMA]	= { "GAMMA0",  },
	[DDP_COMPONENT_DITHER]	= { "DITHER0",  },
	[DDP_COMPONENT_POSTMASK0]	= { "POSTMASK0",  },
	[DDP_COMPONENT_RDMA0]	= { "RDMA0",  },
	[DDP_COMPONENT_RDMA1]	= { "RDMA1",  },
	[DDP_COMPONENT_RDMA4]	= { "RDMA4",  },
	[DDP_COMPONENT_UFOE]	= { "UFOE",  },
	[DDP_COMPONENT_DSI0]	= { "DSI0",  },
	[DDP_COMPONENT_DPI0]	= { "DPI0",  },
	[DDP_COMPONENT_CONFIG]	= { "CONFIG", },
	[DDP_COMPONENT_MUTEX]	= { "MUTEX",  },
	[DDP_COMPONENT_SMI_LARB0] = { "LARB0",  },
	[DDP_COMPONENT_MIPITX]	= { "MIPITX",  },
};

void mtk_drm_dump_info(struct mtk_drm_debugfs_table *reg_range)
{
	unsigned int idx;

	for (idx = 0; idx < DDP_COMPONENT_ID_MAX; idx++) {
		if (reg_range[idx].reg != NULL)
			printk("idx %d %8s reg 0x%llx 0x%X\n",
				idx,
				reg_range[idx].name,
				reg_range[idx].reg,
				reg_range[idx].reg_base);
	}
}

void mtk_drm_debugfs_init_table(enum mtk_ddp_comp_id comp_id,
				void __iomem *reg,
				unsigned int reg_base)
{
	unsigned int idx;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

	idx = comp_id;
	reg_range[idx].reg = reg;
	reg_range[idx].reg_base = reg_base;

	printk("init %s reg 0x%llx 0x%X\n",
		reg_range[idx].name,
		reg_range[idx].reg,
		reg_range[idx].reg_base);
}

void mtk_drm_debugfs_init_table_with_comp(const char * compat,
					  enum mtk_ddp_comp_id comp_id)
{
	struct resource res;
	void __iomem *reg;
	unsigned int reg_base;
	struct device_node *node;

	node = of_find_compatible_node(NULL, NULL, compat);
	if (node) {
		reg = of_iomap(node, 0);
		of_address_to_resource(node, 0, &res);
		reg_base = res.start;
		mtk_drm_debugfs_init_table(comp_id, reg, reg_base);
	}
}


void mtk_drm_debugfs_init(struct mtk_drm_private *priv)
{
	unsigned int idx;
	unsigned int idy;
	enum mtk_ddp_comp_id comp_id;
	const enum mtk_ddp_comp_id *path = priv->data->main_path;
	const enum mtk_ddp_comp_id *ext_path = priv->data->ext_path;
	unsigned int path_len = priv->data->main_len;
	unsigned int ext_path_len = priv->data->ext_len;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

	printk("%s\n", __func__);

	mtk_drm_create_debugfs_node();

	for (idx = 0; idx < path_len; idx++) {
		if (path[idx] == DDP_COMPONENT_PWM0
		|| path[idx] == DDP_COMPONENT_PWM1)
			break;

		comp_id = path[idx];

		printk("comp_id %d\n", comp_id);

		idy = comp_id;

		if (priv->ddp_comp[comp_id]) {
			reg_range[idy].reg =
			priv->ddp_comp[comp_id]->regs;
			reg_range[idy].reg_base =
			priv->ddp_comp[comp_id]->regs_pa;
		} else
			printk("main path ddp_comp is null!!!\n");
	}

	for (idx = 0; idx < ext_path_len; idx++) {
		comp_id = ext_path[idx];

		printk("comp_id %d\n", comp_id);

		idy = comp_id;

		if (priv->ddp_comp[comp_id]) {
			reg_range[idy].reg =
			priv->ddp_comp[comp_id]->regs;
			reg_range[idy].reg_base =
			priv->ddp_comp[comp_id]->regs_pa;
		} else
			printk("ext path ddp_comp is null!!!\n");

	}

#if 1
	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8192-mmsys",
					     DDP_COMPONENT_CONFIG);

	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8192-disp-mutex",
					     DDP_COMPONENT_MUTEX);

	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8192-smi-larb",
					     DDP_COMPONENT_SMI_LARB0);

	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8183-mipi-tx",
					     DDP_COMPONENT_MIPITX);
#else
	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8183-display",
					     DDP_COMPONENT_CONFIG);

	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8183-disp-mutex",
					     DDP_COMPONENT_MUTEX);

	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8183-smi-larb",
					     DDP_COMPONENT_SMI_LARB0);

	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8183-mipi-tx",
					     DDP_COMPONENT_MIPITX);
#endif

	mtk_drm_dump_info(reg_range);
}

static void mtk_drm_dump_comp_reg(enum mtk_ddp_comp_id comp_id,
				  unsigned int len,
				  unsigned int offset)
{
	unsigned int idx;
	unsigned int idy;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;
	unsigned addr;
	void __iomem *regs_base;

	mtk_drm_dump_info(reg_range);

	idx = comp_id;

	addr = reg_range[idx].reg_base;
	regs_base = reg_range[idx].reg;

	mtk_drm_debug_printk("dump comp %d %s len 0x%X base %p 0x%X\n",
	comp_id,
	reg_range[idx].name,
	len,
	regs_base, addr);

	if (!regs_base || !addr) {
		mtk_drm_debug_printk("unkown base addr");
		return;
	}

	for (idy = 0; idy < len; idy += 0x10) {
		mtk_drm_debug_printk("0x%08lX | %08X %08X %08X %08X\n",
		addr + idy + offset,
		readl(regs_base + offset + idy),
		readl(regs_base + offset + idy + 0x4),
		readl(regs_base + offset + idy + 0x8),
		readl(regs_base + offset + idy + 0xc));
	}
}

static unsigned mtk_drm_read_reg(unsigned addr)
{
	unsigned int idx = 0;
	unsigned value = 0;

	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

	mtk_drm_debug_printk("try to read reg 0x%X = 0x%X\n", addr);

	for (idx = 0; idx < DDP_COMPONENT_ID_MAX; idx++) {
		if (reg_range[idx].reg_base == (addr & 0xfffff000)) {
			mtk_drm_debug_printk("read comp %s reg va base 0x%llx 0x%X 0x%llx reg 0x%X\n",
			reg_range[idx].name,
			reg_range[idx].reg,
			reg_range[idx].reg_base,
			(reg_range[idx].reg + (addr - reg_range[idx].reg_base)),
			addr);

			if (reg_range[idx].reg)
				value = readl(reg_range[idx].reg + (addr - reg_range[idx].reg_base));
			else {
				mtk_drm_debug_printk("invalid parameter\n");
				break;
			}

			mtk_drm_debug_printk("read comp %s reg va base 0x%llx 0x%X reg 0x%X = 0x%X done\n",
			reg_range[idx].name,
			reg_range[idx].reg,
			reg_range[idx].reg_base,
			addr,
			value);
		}
	}

	return value;
}

static void mtk_drm_write_reg(unsigned addr, unsigned int value)
{
	unsigned int idx = 0;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

	mtk_drm_debug_printk("try to rewite reg 0x%X = 0x%X\n", addr, value);

	for (idx = 0; idx < DDP_COMPONENT_ID_MAX; idx++) {
		if (reg_range[idx].reg_base == (addr & 0xfffff000)) {
			
			mtk_drm_debug_printk("write comp %s reg va base 0x%llx 0x%X offset 0x%X reg (0x%llx)0x%X = 0x%X\n",
			reg_range[idx].name,
			reg_range[idx].reg,
			reg_range[idx].reg_base,
			(addr - reg_range[idx].reg_base),
			(reg_range[idx].reg + (addr - reg_range[idx].reg_base)),
			addr, value);

			if (reg_range[idx].reg)
				writel(value, reg_range[idx].reg + (addr - reg_range[idx].reg_base));
			else {
				mtk_drm_debug_printk("invalid parameter\n");
				break;
			}

			mtk_drm_debug_printk("write comp %s reg va base 0x%llx 0x%X reg 0x%X = 0x%X done\n",
			reg_range[idx].name,
			reg_range[idx].reg,
			reg_range[idx].reg_base,
			addr,
			readl(reg_range[idx].reg + (addr - reg_range[idx].reg_base)));
		}
	}
}

static void mtk_ovl_set_bg_color(unsigned id, unsigned clr)
{
	unsigned ovl_reg;
	u32 ovl_id;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

	if (id == 0)
		ovl_id = DDP_COMPONENT_OVL0;
	else
		ovl_id = DDP_COMPONENT_OVL_2L1;

	mtk_ovl_layer_id  = ovl_id;

	ovl_reg = reg_range[ovl_id].reg_base;

	mtk_drm_debug_printk("%s ovl_id %d ovl_reg 0x%X\n",
			     __func__, id, ovl_reg);

	mtk_drm_write_reg(ovl_reg + 0x28, clr);

	if (clr >= 1)
		mtk_drm_write_reg(ovl_reg + 0x2c, 0);
	else
		mtk_drm_write_reg(ovl_reg + 0x2c, 1);
}

static void mtk_ovl_set_reset(unsigned id)
{
	unsigned ovl_reg;
	u32 ovl_id;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

	if (id == 0)
		ovl_id = DDP_COMPONENT_OVL0;
	else
		ovl_id = DDP_COMPONENT_OVL_2L1;
	ovl_reg = reg_range[ovl_id].reg_base;

	printk("%s ovl_id %d ovl_reg 0x%X\n", __func__, id, ovl_reg);

	mtk_drm_write_reg(ovl_reg + 0x14, 1);
	mtk_drm_write_reg(ovl_reg + 0x14, 0);
}

static void mtk_dsi_pattern(u32 enable, u32 pattern)
{
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;
	u32 dsi_id = DDP_COMPONENT_DSI0;
	unsigned dsi_reg = reg_range[dsi_id].reg_base;
	u32 val = 0x200040;


	printk("%s dsi_id %d dsi_reg 0x%X\n", __func__, dsi_id, dsi_reg);

	mtk_drm_write_reg(dsi_reg + 0x178, pattern);

	if (!enable)
		val = 0x200000;
	mtk_drm_write_reg(dsi_reg + 0x17c, val);
}


static int mtk_drm_process_cmd(char *cmd)
{
	char *np, *opt;

	printk("dbg cmd: %s\n", cmd);
	opt = strsep(&cmd, " ");

	memset(read_buf, 0, BUF_SIZE);

	if (strncmp(opt, "regr:", 5) == 0) {
		char *p = (char *)opt + 5;
		unsigned addr;

		DDP_STR_CONVERT(&p, &addr, uint, goto errcode);

		mtk_drm_read_reg(addr);
	} else if (strncmp(opt, "regw:", 5) == 0) {
		char *p = (char *)opt + 5;
		unsigned addr, val;
		struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;


		DDP_STR_CONVERT(&p, &addr, uint, goto errcode);

		DDP_STR_CONVERT(&p, &val, uint, goto errcode);

		mtk_drm_debug_printk("write 0x%X = 0x%X\n", addr, val);
		mtk_drm_dump_info(reg_range);

		mtk_drm_debug_printk("write ddp 0x%X = 0x%X\n", addr, val);
		mtk_drm_write_reg(addr, val);
	} else if (strncmp(opt, "dsi_pt:", 7) == 0) {
		char *p = (char *)opt + 7;
		unsigned enable, pattern;

		DDP_STR_CONVERT(&p, &enable, uint, goto errcode);

		printk("dsi enable 0x%X pattern", enable);

		if (enable) {
			DDP_STR_CONVERT(&p, &pattern, uint, goto errcode);

			printk("dsi pattern 0x%X", pattern);

			mtk_dsi_pattern(enable, pattern);
		} else
			mtk_dsi_pattern(enable, 0);

	} else if (strncmp(opt, "ovl_bg:", 7) == 0) {
		char *p = (char *)opt + 7;
		unsigned int ovl_id;
		unsigned int disable;

		DDP_STR_CONVERT(&p, &ovl_id, uint, goto errcode);

		DDP_STR_CONVERT(&p, &disable, uint, goto errcode);

		mtk_ovl_layer_disable = disable;

		mtk_drm_debug_printk("set ovl %d disable 0x%X\n", ovl_id, disable);

		mtk_ovl_set_bg_color(ovl_id, disable);

	} else if (strncmp(opt, "ovl_rst:", 8) == 0) {
		char *p = (char *)opt + 8;
		unsigned int ovl_id;

		DDP_STR_CONVERT(&p, &ovl_id, uint, goto errcode);

		printk("set ovl %d reset\n", ovl_id);

		mtk_ovl_set_reset(ovl_id);

	} else if (strncmp(opt, "color:", 6) == 0) {
		char *p = (char *)opt + 6;
		unsigned enable;
		unsigned pattern = 0x0;
		unsigned pattern_reg;
		unsigned idx = DDP_COMPONENT_COLOR0;
		void __iomem *reg;
		struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;
		u32 color_base = reg_range[idx].reg_base;

		/* 0 ~ 0x3ff, default 0x200*/
		u32 ink_data_y = 0x200;
		u32 ink_data_cb = 0x200;
		u32 ink_data_cr = 0x3ff;

		/* 0 ~ 0xffff, default 0x0*/
		u32 pos_x = 0x100;
		u32 pos_y = 0x100;

#define DBG_CFG_MAIN		0x420
#define INK_EN			BIT(0)
#define CAP_EN			BIT(2)
#define SPLIT_EN		BIT(3)
#define SPLIT_SWAP		BIT(4)
#define Y_REPLACE		BIT(8)
#define CB_REPLACE		BIT(9)
#define CR_REPLACE		BIT(10)
#define Y_INK_MODE		GENMASK(18,16)
#define CB_INK_MODE		GENMASK(21,19)
#define CR_INK_MODE		GENMASK(24,22)

#define POSITION_MAIN		0x484
#define INK_DATA_MAIN		0x488
#define INK_DATA_MAIN_CR	0x48c

enum color_ink_mode {
	SINGLE_PIXEL_INK = 0,
	FULL_SCREEN_INK,
	RAMP_PATTERN_1,
	RAMP_PATTERN_2,
	RAMP_PATTERN_3,
	RAMP_PATTERN_4,
	RAMP_PATTERN_5,
};

		DDP_STR_CONVERT(&p, &enable, uint, goto errcode);

		if (enable <= RAMP_PATTERN_5)
			pattern = (INK_EN |
				Y_REPLACE |
				CB_REPLACE |
				CR_REPLACE |
				(enable << 16) |
				(enable << 19) |
				(enable << 22));
		else
			pattern = 0;

		reg = reg_range[idx].reg + DBG_CFG_MAIN;
		pattern_reg = color_base + DBG_CFG_MAIN;

		printk("color %s 0x%llX 0x%llX 0x%X 0x%X pattern 0x%X\n",
		reg_range[idx].name,
		reg_range[idx].reg,
		reg, pattern_reg,
		color_base,
		pattern);

		printk("color pattern enable 0x%X pattern 0x%X\n", enable, pattern);

		mtk_drm_write_reg(pattern_reg, pattern);

		mtk_drm_write_reg((color_base + POSITION_MAIN),
				  ((pos_y << 16) | pos_x));
		mtk_drm_write_reg((color_base + INK_DATA_MAIN),
				  ((ink_data_cb << 16) | ink_data_y));
		mtk_drm_write_reg((color_base + INK_DATA_MAIN_CR),
				  ink_data_cr);

	} else if (strncmp(opt, "dither:", 7) == 0) {
		char *p = (char *)opt + 7;
		unsigned enable;
		unsigned pattern0 = 0x2;
		unsigned pattern1 = 0xfff0001;
		unsigned pattern2 = 0xfff0fff;
		unsigned pattern_reg0 = 0x20;
		unsigned pattern_reg1 = 0x120;
		unsigned pattern_reg2 = 0x124;
		unsigned idx = DDP_COMPONENT_DITHER;
		void __iomem *reg;

		struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

		DDP_STR_CONVERT(&p, &enable, uint, goto errcode);

		if (enable)
			pattern0 = 2;
		else
			pattern0 = 1;

		reg = reg_range[idx].reg + pattern_reg0;

		pattern_reg0 += reg_range[idx].reg_base;
		pattern_reg1 += reg_range[idx].reg_base;
		pattern_reg2 += reg_range[idx].reg_base;

		printk("dither %s 0x%llX 0x%llX 0x%X reg 0x%X 0x%X 0x%X\n",
		reg_range[idx].name,
		reg_range[idx].reg,
		reg,
		reg_range[idx].reg_base,
		pattern_reg0,
		pattern_reg1,
		pattern_reg2);

		printk("dither pattern enable 0x%X pattern 0x%X\n",
			enable, pattern0);

		mtk_drm_write_reg(pattern_reg0, pattern0);
		mtk_drm_write_reg(pattern_reg1, pattern1);
		mtk_drm_write_reg(pattern_reg2, pattern2);

	} else if (strncmp(opt, "dump_comp:", 10) == 0) {
		char *p = (char *)opt + 10;
		unsigned comp_id = DDP_COMPONENT_CONFIG;
		char comp_name[8];
		unsigned len = 0x100;
		unsigned offset = 0x0;
		unsigned idx = 0;

		np = strsep(&p, ",");
		sscanf(np, "%s", comp_name);

		DDP_STR_CONVERT(&p, &len, uint, goto errcode);

		DDP_STR_CONVERT(&p, &offset, uint, goto errcode);

		mtk_drm_debug_printk("dump comp_name %s len 0x%X offset 0x%X\n", comp_name,
		len, offset);

		for (idx = 0; idx < DDP_COMPONENT_ID_MAX; idx++) {
			if (!strcmp(comp_name,gdrm_disp_table[idx].name)) {
				comp_id = idx;
				printk("find comp %s id %d\n",
				comp_name, comp_id);
			}
		}

		mtk_drm_debug_printk("dump comp_id %d len 0x%X offset 0x%X\n", comp_id,
		len, offset);

		mtk_drm_dump_comp_reg(comp_id, len, offset);

	} else if (strncmp(opt, "debug:", 6) == 0) {
		char *p = (char *)opt + 6;
		unsigned debug_level;

		DDP_STR_CONVERT(&p, &debug_level, uint, goto errcode);

		mtk_drm_debug = debug_level;

		mtk_drm_debug_printk("setmtk_drm_debug to 0x%X\n",
				     mtk_drm_debug);
	} else if (strncmp(opt, "ovl_irq:", 8) == 0) {
		char *p = (char *)opt + 8;
		unsigned long ovl_irq;

		DDP_STR_CONVERT(&p, &ovl_irq, uint, goto errcode);

		mtk_ovl_irq_id = ovl_irq;

		mtk_drm_debug_printk("set mtk_ovl_irq_id 0x%X\n",
				     ovl_irq);
	} else if (strncmp(opt, "rdma_irq:", 9) == 0) {
		char *p = (char *)opt + 9;
		unsigned long rdma_irq;

		DDP_STR_CONVERT(&p, &rdma_irq, uint, goto errcode);

		mtk_rdma_irq_id = rdma_irq;

		mtk_drm_debug_printk("set mtk_rdma_irq_id 0x%X\n",
				     rdma_irq);
	} else {
		goto errcode;
	}

	return 0;

errcode:
	printk("opt %s cmd %s ", opt, cmd);
	printk("invalid dbg command %s\n", STR_HELP);
	return -1;
}

static ssize_t mtk_drm_debug_write(struct file *file, const char __user *ubuf,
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

	mtk_drm_process_cmd(str_buf);

	return ret;
}

static const struct file_operations mtk_drm_debug_fops = {
	.read = mtk_drm_debug_read,
	.write = mtk_drm_debug_write,
	.open = mtk_drm_debug_open,
};

int mtk_drm_create_debugfs_node(void)
{
	struct dentry *debugfs =
	    debugfs_create_file("mtkdrm", S_IFREG | S_IRUGO |
				S_IWUSR | S_IWGRP, NULL, NULL,
				&mtk_drm_debug_fops);

	if (IS_ERR(debugfs))
		return PTR_ERR(debugfs);

	return 0;
}


void mtk_drm_ut_debug_printk(const char *function_name, const char *format, ...)
{
	struct va_format vaf;
	va_list args;

	va_start(args, format);
	vaf.fmt = format;
	vaf.va = &args;

	printk(KERN_ERR "[" DRM_NAME ":%s] %pV", function_name, &vaf);

	va_end(args);
}
