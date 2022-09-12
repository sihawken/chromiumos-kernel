// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2020 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#define pr_fmt(fmt) "[rgdbg] " fmt

#include <linux/delay.h>
#include <linux/io.h>
#include <linux/module.h>

#include "dbg-util.h"

/*
 * rgdbg read <addr>
 * rgdbg write <addr> <value>
 * rgdbg set <addr> <mask>
 * rgdbg clr <addr> <mask>
 */

static void __iomem *addr_from_reg(unsigned long v)
{
	static phys_addr_t phys;
	static void __iomem *virt;

	if (virt != NULL && v > phys && v < phys + PAGE_SIZE)
		return virt + v - phys;

	if (virt != NULL)
		iounmap(virt);

	phys = v & ~(PAGE_SIZE - 1U);
	virt = ioremap(phys, PAGE_SIZE);

	return virt + v - phys;
}

static void __iomem *addr32_from_str(const char *str, phys_addr_t *pphys)
{
	unsigned long v;

	if (kstrtoul(str, 0, &v) != 0U) {
		pr_warn("%s(): parsing error: %s\n", __func__, str);

		return NULL;
	}

	if (v >= 0x20000000UL) {
		if (pphys != NULL)
			*pphys = 0;

		return (void *)((uintptr_t)v);
	}

	if (pphys != NULL)
		*pphys = v;

	return addr_from_reg(v);
}


static void __iomem *addr64_from_str(const char *str, phys_addr_t *pphys)
{
	unsigned long long v;

	if (kstrtoull(str, 0, &v) != 0U) {
		pr_warn("%s(): parsing error: %s\n", __func__, str);

		return NULL;
	}

	if (v >= 0x20000000ULL) {
		if (pphys != NULL)
			*pphys = 0;

		return (void *)((uintptr_t)v);
	}

	if (pphys != NULL)
		*pphys = v;

	return addr_from_reg((unsigned long)v);
}


static void __iomem *addr_from_str(const char *str, phys_addr_t *pphys)
{
	if (sizeof(void *) == sizeof(unsigned long))
		return addr32_from_str(str, pphys);
	else if (sizeof(void *) == sizeof(unsigned long long))
		return addr64_from_str(str, pphys);

	pr_warn("unexpected pointer size: sizeof(void *): %zu\n",
		sizeof(void *));

	return NULL;
}

static int parse_addr_val_from_cmd(struct dbg *dd, void __iomem **paddr,
				phys_addr_t *pphys, unsigned long *pval)
{
	char cmd[sizeof(dd->cmd)];
	char *c = cmd;
	char *ign;
	char *reg_str;
	char *val_str;
	int r = 0;

	strncpy(cmd, dd->cmd, sizeof(cmd));
	cmd[sizeof(cmd) - 1UL] = '\0';

	ign = strsep(&c, " ");
	reg_str = strsep(&c, " ");
	val_str = strsep(&c, " ");

	if (paddr != NULL && reg_str != NULL) {
		*paddr = addr_from_str(reg_str, pphys);
		if (*paddr != NULL)
			r++;
	}

	if (pval != NULL && val_str != NULL && kstrtoul(val_str, 0, pval) == 0)
		r++;

	return r;
}

static int rgdbg_read(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	void __iomem *addr;
	phys_addr_t phys = 0;
	unsigned long val;

	if (parse_addr_val_from_cmd(dd, &addr, &phys, NULL) != 1)
		return 0;

	val = readl(addr);

	if (phys >= 0x20000000)
		seq_printf(s, "readl(0x%p): 0x%08x\n", phys, (u32)val);
	else
		seq_printf(s, "readl(0x%08x): 0x%08x\n", (u32)phys, (u32)val);

	return 0;
}

static int rgdbg_write(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	void __iomem *addr;
	phys_addr_t phys = 0;
	unsigned long val, val2;

	if (parse_addr_val_from_cmd(dd, &addr, &phys, &val) != 2)
		return 0;

	writel(val, addr);
	val2 = readl(addr);

	if (phys >= 0x20000000)
		seq_printf(s, "writel(0x%p, 0x%08x): 0x%08x\n", phys,
			(u32)val, (u32)val2);
	else
		seq_printf(s, "writel(0x%08x, 0x%08x): 0x%08x\n", (u32)phys,
			(u32)val, (u32)val2);

	return 0;
}

static int rgdbg_set(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	void __iomem *addr;
	phys_addr_t phys = 0;
	unsigned long val, val2;

	if (parse_addr_val_from_cmd(dd, &addr, &phys, &val) != 2)
		return 0;

	writel(readl(addr) | val, addr);
	val2 = readl(addr);

	if (phys >= 0x20000000)
		seq_printf(s, "writel(0x%p, 0x%08x): 0x%08x\n", phys,
			(u32)val, (u32)val2);
	else
		seq_printf(s, "writel(0x%08x, 0x%08x): 0x%08x\n", (u32)phys,
			(u32)val, (u32)val2);

	return 0;
}

static int rgdbg_clr(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	void __iomem *addr;
	phys_addr_t phys = 0;
	unsigned long val, val2;

	if (parse_addr_val_from_cmd(dd, &addr, &phys, &val) != 2)
		return 0;

	writel(readl(addr) & ~val, addr);
	val2 = readl(addr);

	if (phys >= 0x20000000)
		seq_printf(s, "writel(0x%p, 0x%08x): 0x%08x\n", phys,
			(u32)val, (u32)val2);
	else
		seq_printf(s, "writel(0x%08x, 0x%08x): 0x%08x\n", (u32)phys,
			(u32)val, (u32)val2);

	return 0;
}

/*
 * rgdbg dump <addr> [size]
 */

static int rgdbg_dump(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	void __iomem *addr;
	phys_addr_t phys = 0;
	unsigned long len = PAGE_SIZE / 2;
	u32 pa;
	size_t i;

	if (parse_addr_val_from_cmd(dd, &addr, &phys, &len) <= 0 || phys == 0)
		return 0;

	/* prevent size over PAGE_SIZE */
	pa = (u32)phys;
	len = min(len, PAGE_SIZE - (pa - (pa & ~(PAGE_SIZE - 1U))));

	/* 1st line of non-16-byte aligned address */

	phys &= ~3U;			/* aligned to 4-byte */
	pa = (u32)phys & ~0xf;		/* aligned to 16-byte */

	if (pa < phys)
		seq_printf(s, "%08x:", pa);

	for (i = 0; (pa + i) < phys; i += 4)
		seq_puts(s, " ????????");

	/* other lines */

	for (i = 0; i < len; i += 4) {
		pa = (u32)phys + i;

		if ((pa & 0xf) == 0) {
			if (i > 0)
				seq_puts(s, "\n");

			seq_printf(s, "%08x:", pa);
		}

		seq_printf(s, " %08x", readl(addr + i));
	}

	seq_puts(s, "\n");

	return 0;
}

static void dump_range(unsigned long reg, size_t len)
{
	void __iomem *addr = addr_from_reg(reg);
	u32 pa;
	size_t i;

	/* prevent size over PAGE_SIZE */
	pa = (u32)reg;
	len = min(len, PAGE_SIZE - (pa - (pa & ~(PAGE_SIZE - 1U))));

	/* 1st line of non-16-byte aligned address */

	reg &= ~3U;			/* aligned to 4-byte */
	pa = (u32)reg & ~0xf;		/* aligned to 16-byte */

	pr_info("%s:\n", __func__);

	if (pa < reg)
		pr_cont("%08x:", pa);

	for (i = 0; (pa + i) < reg; i += 4)
		pr_cont(" ????????");

	/* other lines */

	for (i = 0; i < len; i += 4) {
		pa = (u32)reg + i;

		if ((pa & 0xf) == 0) {
			if (i > 0)
				pr_cont("\n");

			pr_cont("%08x:", pa);
		}

		pr_cont(" %08x", readl(addr + i));
	}

	pr_cont("\n");
}

static int rgdbg_dump2(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	void __iomem *addr;
	phys_addr_t phys = 0;
	unsigned long len = PAGE_SIZE / 2;

	if (parse_addr_val_from_cmd(dd, &addr, &phys, &len) <= 0 || phys == 0)
		return 0;

	dump_range(phys, len);

	return 0;
}

/*
 * rgdbg cmds
 */

static int rgdbg_cmds(struct seq_file *s, void *v);

static const struct cmd_fn cmd_fns[] = {
	CMDFN("read", rgdbg_read),
	CMDFN("write", rgdbg_write),
	CMDFN("set", rgdbg_set),
	CMDFN("clr", rgdbg_clr),
	CMDFN("dump", rgdbg_dump),
	CMDFN("dump2", rgdbg_dump2),
	CMDFN("cmds", rgdbg_cmds),
	{}
};

static int rgdbg_cmds(struct seq_file *s, void *v)
{
	const struct cmd_fn *cf;

	for (cf = cmd_fns; cf->cmd != NULL; cf++)
		seq_printf(s, "%s\n", cf->cmd);

	return 0;
}

/*
 * init functions
 */

static struct dbg idd = {
	.cmd_fns = cmd_fns,
	.cmd = "null",
};

static int __init rgdbg_debug_init(void)
{
	return create_debugfs_node(NULL, "rgdbg", &idd);
}
module_init(rgdbg_debug_init);
