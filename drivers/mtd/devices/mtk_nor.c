/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Bayi.Cheng <bayi.cheng@mediatek.com>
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

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/mtd/mtd.h>
#include <linux/mutex.h>
#include <linux/of_gpio.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <../mtdcore.h>

#define sflash_cmd_reg			0x00
#define sflash_cnt_reg			0x04
#define sflash_rdsr_reg			0x08
#define sflash_rdata_reg		0x0c
#define sflash_radr0_reg		0x10
#define sflash_radr1_reg		0x14
#define sflash_radr2_reg		0x18
#define sflash_wdata_reg		0x1c
#define sflash_prgdata0_reg		0x20
#define sflash_prgdata1_reg		0x24
#define sflash_prgdata2_reg		0x28
#define sflash_prgdata3_reg		0x2c
#define sflash_prgdata4_reg		0x30
#define sflash_prgdata5_reg		0x34
#define sflash_shreg0_reg		0x38
#define sflash_shreg1_reg		0x3c
#define sflash_shreg2_reg		0x40
#define sflash_shreg3_reg		0x44
#define sflash_shreg4_reg		0x48
#define sflash_shreg5_reg		0x4c
#define sflash_shreg6_reg		0x50
#define sflash_shreg7_reg		0x54
#define sflash_shreg8_reg		0x58
#define sflash_shreg9_reg		0x5c
#define sflash_flhcfg_reg		0x84
#define sflash_pp_data_reg		0x98
#define sflash_prebuf_stus_reg		0x9c
#define sflash_sf_intrstus_reg		0xa8
#define sflash_sf_intren_reg		0xac
#define sflash_sf_time_reg		0x94
#define sflash_chksum_ctl_reg		0xb8
#define sflash_checksum_reg		0xbc
#define sflash_cmd2_reg			0xc0
#define sflash_wrppot_reg		0xc4
#define sflash_radr3_reg		0xc8
#define sflash_dual_reg			0xcc
#define sflash_delsel0_reg		0xa0
#define sflash_delsel1_reg		0xa4
#define sflash_delsel2_reg		0xd0
#define sflash_delsel3_reg		0xd4
#define sflash_delsel4_reg		0xd8
#define sflash_cfg1_reg			0x60
#define sflash_cfg2_reg			0x64
#define sflash_cfg3_reg			0x68
#define sflash_status0_reg		0x70
#define sflash_status1_reg		0x74
#define sflash_status2_reg		0x78
#define sflash_status3_reg		0x7c

#define SFLASH_WRBUF_SIZE		128
#define MAX_FLASHCOUNT			1
#define SFLASHHWNAME_LEN		12
#define SFLASH_MAX_DMA_SIZE		(1024*8)
#define SFLASH_USE_DUAL_READ		(0x1<<2)

#define LoWord(d)		((u16)(d & 0x0000ffffL))
#define HiWord(d)		((u16)((d >> 16) & 0x0000ffffL))
#define LoByte(w)		((u8)(w & 0x00ff))
#define HiByte(w)		((u8)((w >> 8) & 0x00ff))
#define LOCAL_BUF_SIZE		(SFLASH_MAX_DMA_SIZE*20)
#define RETURN_OK		0
#define RETURN_FAIL		-1

struct nor_flash_commands {
	u8	wren_cmd;
	u8	wrdi_cmd;
	u8	rdsr_cmd;
	u8	wrsr_cmd;
	u8	read_cmd;
	u8	fast_read_cmd;
	u8	read_id_cmd;
	u8	sector_erase_cmd;
	u8	chip_erase_cmd;
	u8	page_program_cmd;
	u8	aai_program_cmd;
	u8	dual_read_cmd;
	u8	u1Protection;
};

static const struct nor_flash_commands commands = {
	0x06, 0x04, 0x05, 0x01, 0x03, 0x0b, 0x9f, 0xd8, 0xc7,
		0x02, 0x00, 0x3b, 0x00
};

struct sflashhw_vendor_t {
	u8	menu_id;
	u8	device_id1;
	u8	device_id2;
	u8	pp_type;
	int	chip_size;
	int	sector_size;
	int	erase_timeout_msec;
	char	flash_string[SFLASHHWNAME_LEN];
	const struct nor_flash_commands *params;
};

struct mt8173_nor {
	struct mutex lock;
	struct mtd_info mtd;
	struct sflashhw_vendor_t *flash_info;
	struct device *dev;
	void __iomem *base;	/* nor flash base address */
	struct pinctrl *pinctrl;
	struct pinctrl_state *pins_default;
	struct clk *src_clk;
	struct clk *src_clk_spi;
	struct clk *nor_clk;
	int total_sz;
	u8 flash_num;
	u8 cur_flash_index;
	u8 cur_cmd_val;
	u8 host_act_attr;
	int cur_addr_offset;
};

static const struct sflashhw_vendor_t vendor_nor_list[] = {
	{0xc2, 0x20, 0x16, 0x0, 0x400000,  0x10000, 60000, "(25L320)",
		.params = &commands},
	{0xc2, 0x20, 0x17, 0x0, 0x800000,  0x10000, 60000, "(25L640)",
		.params = &commands},
	{0xc2, 0x20, 0x18, 0x0, 0x1000000, 0x10000, 60000, "(25L128)",
		.params = &commands},
	{0xc2, 0x5e, 0x16, 0x0, 0x400000,  0x10000, 60000, "(25L3235D)",
		.params = &commands},
	{0xef, 0x60, 0x16, 0x0, 0x400000,  0x10000, 60000, "(W25X32)",
		.params = &commands},
	{0xef, 0x30, 0x16, 0x0, 0x400000,  0x10000, 60000, "(W25X32)",
		.params = &commands},
	{0xef, 0x30, 0x17, 0x0, 0x800000,  0x10000, 60000, "(W25X64)",
		.params = &commands},
	{0xef, 0x40, 0x15, 0x0, 0x200000,  0x10000, 60000, "(W25Q16FV)",
		.params = &commands},
	{0xef, 0x40, 0x16, 0x0, 0x400000,  0x10000, 60000, "(W25Q32BV)",
		.params = &commands},
	{0xef, 0x40, 0x17, 0x0, 0x800000,  0x10000, 60000, "(W25Q64FV)",
		.params = &commands},
	{0xef, 0x40, 0x18, 0x0, 0x1000000, 0x10000, 60000, "(W25Q128BV)",
		.params = &commands},
	{},
};

static struct mt8173_nor *mtd_to_mt8173_nor(struct mtd_info *mtd)
{
	return container_of(mtd, struct mt8173_nor, mtd);
}

static void mt8173_nor_set_dual_read(struct mt8173_nor *mt8173_nor)
{
	u8 attr = mt8173_nor->host_act_attr;
	u8 dualread = mt8173_nor->flash_info[0].params->dual_read_cmd;

	if ((attr & SFLASH_USE_DUAL_READ) && (dualread)) {
		writeb(dualread , mt8173_nor->base + sflash_prgdata3_reg);
		writeb((dualread == 0xbb) ? 0x3 : 0x1,
			mt8173_nor->base + sflash_dual_reg);
	} else
		writeb(0x0 , mt8173_nor->base + sflash_dual_reg);
}

static void mt8173_nor_disable_dual_read(struct mt8173_nor *mt8173_nor)
{
	u8 attr = mt8173_nor->host_act_attr;
	u8 dualread = mt8173_nor->flash_info[0].params->dual_read_cmd;

	if ((attr & SFLASH_USE_DUAL_READ) && (dualread)) {
		writeb(0x0 , mt8173_nor->base + sflash_prgdata3_reg);
		writeb(0x0 , mt8173_nor->base + sflash_dual_reg);
	}
}

static void mt8173_nor_send_cmd(struct mt8173_nor *mt8173_nor)
{
	u8 cmdval = mt8173_nor->cur_cmd_val;

	writeb(cmdval , mt8173_nor->base + sflash_cmd_reg);
}

static int mt8173_nor_polling_reg(struct mt8173_nor *mt8173_nor, int u8Compare)
{
	int reg;
	unsigned long end_time;

	/* The max busy time we can endure is 1000ms */
	end_time = jiffies + msecs_to_jiffies(1000);
	do {
		reg = readl(mt8173_nor->base + sflash_cmd_reg);
		if (!(reg & u8Compare))
			return RETURN_OK;

	}  while (time_after(end_time, jiffies));
	dev_err(mt8173_nor->dev, "compare val%02X timeout!\n", u8Compare);
	return RETURN_FAIL;
}

static int mt8173_nor_execute_cmd(struct mt8173_nor *mt8173_nor)
{
	u8 val = (mt8173_nor->cur_cmd_val) & 0x1f;

	mt8173_nor_send_cmd(mt8173_nor);
	return mt8173_nor_polling_reg(mt8173_nor, val);
}

static int mt8173_nor_get_flash_info(struct sflashhw_vendor_t *tmp_flash_info)
{
	int menu_id = tmp_flash_info->menu_id;
	int device_id1 = tmp_flash_info->device_id1;
	int device_id2 = tmp_flash_info->device_id2;
	struct sflashhw_vendor_t *nor_t = vendor_nor_list;

	while (nor_t->menu_id) {
		if ((nor_t->menu_id == menu_id) &&
			 (nor_t->device_id1 == device_id1) &&
			 (nor_t->device_id2 == device_id2)) {
			memcpy((void *)tmp_flash_info, (void *)(nor_t),
			sizeof(struct sflashhw_vendor_t));
			return RETURN_OK;
		}
		nor_t++;
	}
	return RETURN_FAIL;
}

static int mt8173_nor_get_id(struct mt8173_nor *mt8173_nor)
{
	int index, ret;
	u8 cmdval, reg;
	struct sflashhw_vendor_t *tmp_flash_info;

	mt8173_nor->flash_num = 0;
	mt8173_nor->total_sz = 0;
	for (index = 0; index < MAX_FLASHCOUNT; index++) {
		cmdval = 0x9f;
		writeb(cmdval , mt8173_nor->base + sflash_prgdata5_reg);
		writeb(0x00 , mt8173_nor->base + sflash_prgdata4_reg);
		writeb(0x00 , mt8173_nor->base + sflash_prgdata3_reg);
		writeb(0x00 , mt8173_nor->base + sflash_prgdata2_reg);
		writeb(32 , mt8173_nor->base + sflash_cnt_reg);
		tmp_flash_info = mt8173_nor->flash_info + index;
		mt8173_nor->cur_flash_index = index;
		mt8173_nor->cur_cmd_val = 0x04;
		if (mt8173_nor_execute_cmd(mt8173_nor))
			break;

		tmp_flash_info->device_id2 = readb(mt8173_nor->base
			+ sflash_shreg0_reg);
		tmp_flash_info->device_id1 = readb(mt8173_nor->base
			+ sflash_shreg1_reg);
		tmp_flash_info->menu_id = readb(mt8173_nor->base
			+ sflash_shreg2_reg);
		mt8173_nor->cur_cmd_val = 0x00;
		mt8173_nor_send_cmd(mt8173_nor);
		dev_err(mt8173_nor->dev, "Flash Index: %d ", index);
		dev_err(mt8173_nor->dev, "MenuID %02x DevID1 %02x DevID2 %02x",
			tmp_flash_info->menu_id, tmp_flash_info->device_id1,
			tmp_flash_info->device_id2);
		ret = mt8173_nor_get_flash_info(tmp_flash_info);
		if (!ret) {
			mt8173_nor->flash_num++;
			mt8173_nor->total_sz += tmp_flash_info->chip_size;
		} else
			break;
	}
	if (!mt8173_nor->flash_num) {
		dev_err(mt8173_nor->dev, "any flash is not found!\n");
		return RETURN_FAIL;
	}

	reg = readb(mt8173_nor->base + sflash_cfg1_reg);
	reg &= (~0x1c);
	writel(reg , mt8173_nor->base + sflash_cfg1_reg);
	return RETURN_OK;
}

static int mt8173_nor_read_status(struct mt8173_nor *mt8173_nor, u8 *status)
{
	if (status == NULL)
		return RETURN_FAIL;
	mt8173_nor->cur_cmd_val = 0x02;
	if (mt8173_nor_execute_cmd(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "read status failed!\n");
		return RETURN_FAIL;
	}
	*status = readb(mt8173_nor->base + sflash_rdsr_reg);
	return RETURN_OK;
}

static int mt8173_nor_write_status(struct mt8173_nor *mt8173_nor, u8 status)
{
	writel(status , mt8173_nor->base + sflash_prgdata5_reg);
	writel(8 , mt8173_nor->base + sflash_cnt_reg);
	mt8173_nor->cur_cmd_val = 0x20;
	if (mt8173_nor_execute_cmd(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "write status failed!\n");
		return RETURN_FAIL;
	}
	return RETURN_OK;
}

static int mt8173_nor_wait_busy(struct mt8173_nor *mt8173_nor)
{
	unsigned long end_time;
	u8 reg;

	end_time = jiffies + msecs_to_jiffies(1000);
	do {
		if (mt8173_nor_read_status(mt8173_nor, &reg))
			return RETURN_FAIL;

		if (!(reg & 0x1))
			return RETURN_OK;

	}  while (time_after(end_time, jiffies));
	dev_err(mt8173_nor->dev, "wait write busy 1000ms, failed!\n");
	return RETURN_FAIL;
}

static int mt8173_nor_wait_busy_sleep(struct mt8173_nor *mt8173_nor)
{
	u8 reg;
	unsigned long end_time;

	end_time = jiffies + msecs_to_jiffies(1000);
	do {
		if (mt8173_nor_read_status(mt8173_nor, &reg))
			return RETURN_FAIL;

		if (!(reg & 0x1))
			return RETURN_OK;

	}  while (time_after(end_time, jiffies));
	dev_err(mt8173_nor->dev, "wait write busy 1000ms, failed!\n");
	return RETURN_FAIL;
}

static int mt8173_nor_write_enable(struct mt8173_nor *mt8173_nor)
{
	u8 cur_flash_index, val;

	cur_flash_index = mt8173_nor->cur_flash_index;
	val = mt8173_nor->flash_info[cur_flash_index].params->wren_cmd;
	writeb(val, mt8173_nor->base + sflash_prgdata5_reg);
	writeb(8 , mt8173_nor->base + sflash_cnt_reg);
	mt8173_nor->cur_cmd_val = 0x04;
	if (mt8173_nor_execute_cmd(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "write enable failed!\n");
		return RETURN_FAIL;
	}
	return RETURN_OK;
}

static int mt8173_nor_write_buffer_enable(struct mt8173_nor *mt8173_nor)
{
	unsigned long end_time;
	u8 reg;

	writel(0x0d , mt8173_nor->base + sflash_cfg2_reg);
	end_time = jiffies + msecs_to_jiffies(1000);
	do {
		reg = readb(mt8173_nor->base + sflash_cfg2_reg);
		if (0x01 == (reg & 0x01))
			return RETURN_OK;

	}  while (time_after(end_time, jiffies));
	return RETURN_FAIL;
}

static int mt8173_nor_write_buffer_disable(struct mt8173_nor *mt8173_nor)
{
	unsigned long end_time;
	u8 reg;

	writel(0xc, mt8173_nor->base + sflash_cfg2_reg);
	end_time = jiffies + msecs_to_jiffies(1000);
	do {
		reg = readb(mt8173_nor->base + sflash_cfg2_reg);
		if (0x0c == (reg & 0xf))
			return RETURN_OK;

	}  while (time_after(end_time, jiffies));
	return RETURN_FAIL;
}

static int mt8173_nor_write_protect(struct mt8173_nor *mt8173_nor, int fgEn)
{
	u8 val = fgEn;

	if (mt8173_nor_wait_busy(mt8173_nor)) {
		dev_err(mt8173_nor->dev,
		"wait write busy #1 failed in write protect process!\n");
		return RETURN_FAIL;
	}
	if (mt8173_nor_write_enable(mt8173_nor)) {
		dev_err(mt8173_nor->dev,
			"write enable failed in write protect!\n");
		return RETURN_FAIL;
	}
	if (mt8173_nor_write_status(mt8173_nor, val)) {
		dev_err(mt8173_nor->dev,
		"write status failed in write protect process!\n");
		return RETURN_FAIL;
	}
	if (mt8173_nor_wait_busy(mt8173_nor)) {
		dev_err(mt8173_nor->dev,
		"wait write busy #2 failed in write protect process!\n");
		return RETURN_FAIL;
	}
	return RETURN_OK;
}

static int mt8173_nor_write_protect_all_chips(struct mt8173_nor *mt8173_nor,
	int fgEn)
{
	u8 index, cur_index = 0, ret = 0;

	for (index = 0; index < mt8173_nor->flash_num; index++) {
		mt8173_nor->cur_flash_index = index;
		if (mt8173_nor_write_protect(mt8173_nor, fgEn)) {
			dev_err(mt8173_nor->dev,
				"Flash #%d: write protect disable failed!\n",
				index);
			mt8173_nor->cur_flash_index = cur_index;
			ret = RETURN_FAIL;
		} else
			dev_dbg(mt8173_nor->dev,
			"Flash #%d: write protect disable successfully!\n",
			index);
	}
	mt8173_nor->cur_flash_index = cur_index;
	return ret;
}

static int mt8173_nor_erase_sector(struct mt8173_nor *mt8173_nor, int offset)
{
	int addr;
	u8 cmdval, index;

	if (mt8173_nor_wait_busy_sleep(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "wait write busy #1 failed !\n");
		return RETURN_FAIL;
	}
	if (mt8173_nor_write_enable(mt8173_nor)) {
		dev_err(mt8173_nor->dev,
			"write enable failed in erase sector!\n");
		return RETURN_FAIL;
	}
	index = mt8173_nor->cur_flash_index;
	addr = offset;
	cmdval = mt8173_nor->flash_info[index].params->sector_erase_cmd;
	writeb(cmdval, mt8173_nor->base + sflash_prgdata5_reg);
	writeb(LoByte(HiWord(addr)) , mt8173_nor->base + sflash_prgdata4_reg);
	writeb(HiByte(LoWord(addr)) , mt8173_nor->base + sflash_prgdata3_reg);
	writeb(LoByte(LoWord(addr)) , mt8173_nor->base + sflash_prgdata2_reg);
	writeb(32 , mt8173_nor->base + sflash_cnt_reg);
	mt8173_nor->cur_cmd_val = 0x04;
	if (mt8173_nor_execute_cmd(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "erase sector(offset:%08x failed!\n",
			offset);
		return RETURN_FAIL;
	}
	if (mt8173_nor_wait_busy_sleep(mt8173_nor)) {
		dev_err(mt8173_nor->dev,
			"wait write busy #2 failed in erase sector process!\n");
		return RETURN_FAIL;
	}
	mt8173_nor->cur_cmd_val = 0x00;
	mt8173_nor_send_cmd(mt8173_nor);
	return RETURN_OK;
}

static int mt8173_nor_erase(struct mtd_info *mtd, struct erase_info *instr)
{
	struct mt8173_nor *mt8173_nor = mtd_to_mt8173_nor(mtd);
	int addr, len, rem, first_chip_sz, total_sz, ret = 0;

	addr = instr->addr;
	len = instr->len;
	first_chip_sz = mt8173_nor->flash_info[0].chip_size;
	total_sz = mt8173_nor->total_sz;
	dev_err(mt8173_nor->dev, " addr=0x%x,len=0x%x\n", addr, len);
	if (addr + len > mt8173_nor->total_sz) {
		dev_err(mt8173_nor->dev, "Error: nor erase address at 0x%x ",
			addr + len);
		return -EINVAL;
	}
	rem = len - (len & (~(mtd->erasesize - 1)));
	if (rem)
		return -EINVAL;

	mutex_lock(&mt8173_nor->lock);

	mt8173_nor->cur_flash_index = 0;
	if (mt8173_nor_write_protect(mt8173_nor, 0)) {
		dev_err(mt8173_nor->dev,
			"disable write protect of flash#0 failed!\n");
		ret = RETURN_FAIL;
		goto done;
	}

	mt8173_nor->cur_flash_index = 0;
	while ((len) && (addr < first_chip_sz)) {
		if (mt8173_nor_erase_sector(mt8173_nor, addr)) {
			dev_err(mt8173_nor->dev,
				"erase part of flash#0 failed!\n");
			ret = -EIO;
			goto done;
		} else
			dev_err(mt8173_nor->dev, "erase part flash#0 successful!\n");

		addr += mtd->erasesize;
		len -= mtd->erasesize;
	}

done:

	mutex_unlock(&mt8173_nor->lock);
	if (ret)
		instr->state = MTD_ERASE_FAILED;

	else
		instr->state = MTD_ERASE_DONE;

	return ret;
}

static int mt8173_nor_read_pio(struct mt8173_nor *mt8173_nor,
	int addr, int len, int *retlen, u8 *buf)
{
	int i = 0, ret = 0;

	writeb(HiByte(HiWord(addr)) , mt8173_nor->base + sflash_radr3_reg);
	writeb(LoByte(HiWord(addr)) , mt8173_nor->base + sflash_radr2_reg);
	writeb(HiByte(LoWord(addr)) , mt8173_nor->base + sflash_radr1_reg);
	writeb(LoByte(LoWord(addr)) , mt8173_nor->base + sflash_radr0_reg);

	for (i = 0; i < len; i++, (*retlen)++) {
		mt8173_nor->cur_cmd_val = 0x81;
		if (mt8173_nor_execute_cmd(mt8173_nor)) {
			dev_err(mt8173_nor->dev, "read flash failed!\n");
			ret = RETURN_FAIL;
			goto done;
		}
		buf[i] = readb(mt8173_nor->base + sflash_rdata_reg);
	}
	mt8173_nor->cur_cmd_val = 0x00;
	mt8173_nor_send_cmd(mt8173_nor);
done:
	return ret;
}

static int mt8173_nor_read_hw(struct mt8173_nor *mt8173_nor,
	int addr, int len, int *retlen, u8 *buf)
{
	int ret = 0 , len_align = 0;

	mt8173_nor_set_dual_read(mt8173_nor);
	mt8173_nor->cur_flash_index = 0;
	if (mt8173_nor_wait_busy(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "Read Wait Busy of flash#0 failed!\n");
		ret = RETURN_FAIL;
		goto done;
	}
	if (mt8173_nor_write_buffer_disable(mt8173_nor)) {
		dev_err(mt8173_nor->dev,
			"disable write buffer in read process failed!\n");
		ret = RETURN_FAIL;
		goto done;
	}
	if (len > 0) {
		len_align = len;
		if (mt8173_nor_read_pio(mt8173_nor, addr,
			len_align, retlen, buf)) {
			dev_err(mt8173_nor->dev, "read in pio mode #2 failed!\n");
			ret = RETURN_FAIL;
			goto done;
		}
		addr += len_align;
		len  -= len_align;
		buf += len_align;
	}
	mt8173_nor_disable_dual_read(mt8173_nor);
done:
	return ret;
}

static int mt8173_nor_read(struct mtd_info *mtd, loff_t from,
	size_t len, size_t *retlen, u_char *buf)
{
	struct mt8173_nor *mt8173_nor = mtd_to_mt8173_nor(mtd);
	static u8 nor_data_buf[LOCAL_BUF_SIZE];
	int ret = 0;
	u8 *readBuf;
	int readLen;

	if (!len)
		return RETURN_OK;
	if (from + len > mt8173_nor->mtd.size)
		return -EINVAL;

	*retlen = 0;
	mutex_lock(&mt8173_nor->lock);

	readBuf = nor_data_buf;
	if (len < (LOCAL_BUF_SIZE-64)) {
		readLen = ((len/0x10)+4)*0x10;
		if ((readLen+from) > mt8173_nor->total_sz)
			readLen = len;
	} else {
		readLen = len;
		readBuf = buf;
	}

	if (mt8173_nor_read_hw(mt8173_nor, (int)from,
				 (int)readLen, (int *)retlen, (u8 *)readBuf)) {
		dev_err(mt8173_nor->dev, "read failed(addr = %08x, len = %08x, retlen = %08x)\n",
				(int)from, (int)readLen, (int)(*retlen));
		ret = RETURN_FAIL;
	} else {
		memcpy(buf, readBuf, len);
		*retlen = len;
	}
	dev_err(mt8173_nor->dev, "Read nor flash success !\n");
	mutex_unlock(&mt8173_nor->lock);
	return ret;
}

static int mt8173_nor_write_single_byte(struct mt8173_nor *mt8173_nor,
	int u4addr, u8 u1data)
{
	int addr;
	u8 index;

	if (u4addr >= mt8173_nor->total_sz) {
		dev_err(mt8173_nor->dev, "invalid write address exceeds MAX possible address!\n");
		return RETURN_FAIL;
	}

	index = mt8173_nor->cur_flash_index;
	addr = mt8173_nor->cur_addr_offset;
	writeb(u1data , mt8173_nor->base + sflash_wdata_reg);
	writeb(HiByte(HiWord(addr)) , mt8173_nor->base + sflash_radr3_reg);
	writeb(LoByte(HiWord(addr)) , mt8173_nor->base + sflash_radr2_reg);
	writeb(HiByte(LoWord(addr)) , mt8173_nor->base + sflash_radr1_reg);
	writeb(LoByte(LoWord(addr)) , mt8173_nor->base + sflash_radr0_reg);

	mt8173_nor->cur_cmd_val = 0x10;
	if (mt8173_nor_execute_cmd(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "write byte offset%08x\n", u4addr);
		return RETURN_FAIL;
	}

	mt8173_nor->cur_cmd_val = 0x00;
	mt8173_nor_send_cmd(mt8173_nor);

	if (mt8173_nor_wait_busy(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "wait write busy failed !\n");
		return RETURN_FAIL;
	}
	return RETURN_OK;
}

static int mt8173_nor_write_buffer(struct mt8173_nor *mt8173_nor,
	int u4addr, int u4len, const u8 *buf)
{
	int i, j, bufidx, data, addr;
	u8 index;

	if (buf == NULL)
		return RETURN_FAIL;

	index = mt8173_nor->cur_flash_index;
	addr = mt8173_nor->cur_addr_offset;
	writeb(HiByte(HiWord(u4addr)) , mt8173_nor->base + sflash_radr3_reg);
	writeb(LoByte(HiWord(u4addr)) , mt8173_nor->base + sflash_radr2_reg);
	writeb(HiByte(LoWord(u4addr)) , mt8173_nor->base + sflash_radr1_reg);
	writeb(LoByte(LoWord(u4addr)) , mt8173_nor->base + sflash_radr0_reg);

	bufidx = 0;
	for (i = 0; i < u4len; i += 4) {
		for (j = 0; j < 4; j++) {
			(*((u8 *)&data + j)) = buf[bufidx];
			bufidx++;
		}
		writel(data, mt8173_nor->base + sflash_pp_data_reg);
	}

	mt8173_nor->cur_cmd_val = 0x10;
	if (mt8173_nor_execute_cmd(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "write buffer offset:%08x\n", u4addr);
		return RETURN_FAIL;
	}

	mt8173_nor->cur_cmd_val = 0x00;
	mt8173_nor_send_cmd(mt8173_nor);

	if (mt8173_nor_wait_busy(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "wait write buffer failed !\n");
		return RETURN_FAIL;
	}
	return RETURN_OK;

}

static int mt8173_nor_write_hw(struct mt8173_nor *mt8173_nor,
	int addr, int len, int *retlen, const u8 *buf)
{
	int i, ret = 0;
	int count, pgalign = 0;

	mt8173_nor->cur_flash_index = 0;
	if (mt8173_nor_write_protect(mt8173_nor, 0)) {
		dev_err(mt8173_nor->dev, "disable write protect failed!\n");
		ret = RETURN_FAIL;
		goto done;
	}
	if (mt8173_nor_wait_busy(mt8173_nor)) {
		dev_err(mt8173_nor->dev, "wait write busy failed!\n");
		ret = RETURN_FAIL;
		goto done;
	}
	if (mt8173_nor_write_enable(mt8173_nor)) {
		dev_dbg(mt8173_nor->dev, "write enable failed!\n");
		ret = RETURN_FAIL;
		goto done;
	}

	pgalign = addr % SFLASH_WRBUF_SIZE;
	if (pgalign) {
		for (i = 0; i < (SFLASH_WRBUF_SIZE - pgalign); i++) {
			if (mt8173_nor_write_single_byte(mt8173_nor, addr,
				*buf)) {
				ret = RETURN_FAIL;
				goto done;
			}
			addr++;
			buf++;
			len--;
			(*retlen)++;

			if (!len) {
				ret = 0;
				len = (int)len;
				goto done;
			}
		}
	}

	if (mt8173_nor_write_buffer_enable(mt8173_nor))
		return RETURN_FAIL;
	while (len > 0) {
		if (len >= SFLASH_WRBUF_SIZE)
			count = SFLASH_WRBUF_SIZE;
		else
			break;

		if (mt8173_nor_write_buffer(mt8173_nor, addr, count, buf)) {
			if (mt8173_nor_write_buffer_disable(mt8173_nor))
				ret = RETURN_FAIL;

			ret = RETURN_FAIL;
			goto done;
		}
		len -= count;
		(*retlen) += count;
		addr += count;
		buf += count;
	}
	if (mt8173_nor_write_buffer_disable(mt8173_nor)) {
		ret = RETURN_FAIL;
		goto done;
	}

	/* handle remain case */
	if (len > 0) {
		for (i = 0; i < len; i++,  (*retlen)++) {
			if (mt8173_nor_write_single_byte(mt8173_nor,
				addr, *buf)) {
				if (mt8173_nor_write_buffer_disable(mt8173_nor))
					ret =  RETURN_FAIL;

				ret =  RETURN_FAIL;
				goto done;
			}
			addr++;
			buf++;
		}
	}

done:
	return ret;
}

static int mt8173_nor_write(struct mtd_info *mtd, loff_t to, size_t len,
	size_t *retlen, const u_char *buf)
{
	struct mt8173_nor *mt8173_nor = mtd_to_mt8173_nor(mtd);
	int ret = 0;

	if (retlen)
		*retlen = 0;

	if (!len)
		return RETURN_OK;

	if (to + len > mt8173_nor->mtd.size) {
		dev_err(mt8173_nor->dev, "Error: address +len at 0x%x >total\n",
			(int)(to+len));
		return -EINVAL;
	}

	mutex_lock(&mt8173_nor->lock);
	if (mt8173_nor_write_hw(mt8173_nor, (int)to, (int)len,
		(int *)retlen, (u8 *)buf)) {
		dev_err(mt8173_nor->dev, "write failed(addr: %08x, len: %08x, retlen: %08x)\n",
			(int)to, (int)len, (int)(*retlen));
		ret = RETURN_FAIL;
	}
	mutex_unlock(&mt8173_nor->lock);
	return ret;
}

static int mt8173_nor_oob_write(struct mtd_info *mtd, loff_t to,
				 struct mtd_oob_ops *ops)
{
	size_t len = ops->len;
	size_t retlen = ops->retlen;
	const u_char *buf = ops->datbuf;

	mt8173_nor_write(mtd, to, len, &retlen, buf);
}

static int mt8173_nor_oob_read(struct mtd_info *mtd, loff_t to,
				 struct mtd_oob_ops *ops)
{
	size_t len = ops->len;
	size_t retlen = ops->retlen;
	const u_char *buf = ops->datbuf;

	mt8173_nor_read(mtd, to, len, &retlen, buf);
}

static unsigned int region_transfer[7][2] = {
	{0x10000, 0x24},
	{0x20000, 0x28},
	{0x40000, 0x2c},
	{0x80000, 0x30},
	{0x100000, 0x34},
	{0x200000, 0x38},
	{0x400000, 0x3c}
};

static int mt8173_nor_lock(struct mtd_info *mtd, loff_t ofs, uint64_t len)
{
	int i, value, ret = 0, lock_addr;
	struct mt8173_nor *mt8173_nor = mtd_to_mt8173_nor(mtd);

	if (!len || !ofs)
		return RETURN_OK;

	if (ofs + len > mt8173_nor->mtd.size) {
		dev_err(mt8173_nor->dev, "Error:write address ofs +len at 0x%x >total\n",
			(int)(ofs+len));
		return -EINVAL;
	}
	lock_addr = (int)(ofs+len);
	for (i = 0; i < 7; i++)
		if (lock_addr < region_transfer[i][0])
			value = region_transfer[i][1];

	if (mt8173_nor_write_protect(mt8173_nor, value)) {
		dev_err(mt8173_nor->dev, "disable write protect of flash#0 failed!\n");
		ret = RETURN_FAIL;
	}
	return RETURN_OK;
}

static int mt8173_nor_unlock(struct mtd_info *mtd, loff_t ofs, uint64_t len)
{
	int ret = 0;
	struct mt8173_nor *mt8173_nor = mtd_to_mt8173_nor(mtd);

	if (!len || !ofs)
		return RETURN_OK;

	if (ofs + len > mt8173_nor->mtd.size) {
		dev_err(mt8173_nor->dev, "Error:write address ofs +len at 0x%x >total\n",
			(int)(ofs+len));
		return -EINVAL;
	}
	if (mt8173_nor_write_protect(mt8173_nor, 0)) {
		dev_err(mt8173_nor->dev, "disable write protect of flash#0 failed!\n");
		ret = RETURN_FAIL;
	}
	return ret;
}

static int __init mt8173_nor_init(struct mt8173_nor *mt8173_nor)
{
	int ret = -ENODEV;

	mt8173_nor->flash_info = kzalloc(MAX_FLASHCOUNT*
				sizeof(struct sflashhw_vendor_t), GFP_KERNEL);
	if (!mt8173_nor->flash_info) {
		kfree(mt8173_nor);
		return -ENOMEM;
	}

	dev_err(mt8173_nor->dev, " mt8173_nor_init ...\n");
	mutex_init(&mt8173_nor->lock);
	mt8173_nor->cur_flash_index = 0;
	mt8173_nor->cur_cmd_val = 0;
	writel(0x30, mt8173_nor->base + sflash_wrppot_reg);
	mt8173_nor_get_id(mt8173_nor);
	mt8173_nor_write_protect_all_chips(mt8173_nor, 0);
	mt8173_nor->cur_flash_index = 0;
	if (mt8173_nor_write_protect(mt8173_nor, 1))
		dev_err(mt8173_nor->dev, "Flash #%d: write protect disable failed!\n",
			mt8173_nor->cur_flash_index);
	else
		dev_dbg(mt8173_nor->dev, "Flash #%d: write protect enable successfully\n",
			mt8173_nor->cur_flash_index);

	mt8173_nor->host_act_attr =  SFLASH_USE_DUAL_READ;
	mt8173_nor->mtd.type = MTD_NORFLASH;
	mt8173_nor->mtd.flags = MTD_CAP_NORFLASH;
	mt8173_nor->mtd.size = mt8173_nor->total_sz;
	mt8173_nor->mtd._erase = mt8173_nor_erase;
	mt8173_nor->mtd._read = mt8173_nor_read;
	mt8173_nor->mtd._write = mt8173_nor_write;
	mt8173_nor->mtd._read_oob = mt8173_nor_oob_read;
	mt8173_nor->mtd._write_oob = mt8173_nor_oob_write;
	mt8173_nor->mtd.owner = THIS_MODULE;
	mt8173_nor->mtd.priv = NULL;
	mt8173_nor->mtd.writebufsize = 0x1000;
	mt8173_nor->mtd.writesize = 0x100;
	mt8173_nor->mtd.erasesize = 0x10000;
	mt8173_nor->mtd.name = "mtk_nor";
	mt8173_nor->mtd._lock = mt8173_nor_lock;
	mt8173_nor->mtd._unlock = mt8173_nor_unlock;

	dev_dbg(mt8173_nor->dev, "mt8173_nor->total_sz =0x%x !\n",
		mt8173_nor->total_sz);

	add_mtd_device(&mt8173_nor->mtd);
	return ret;
}

static void nor_ungate_clock(struct mt8173_nor *mt8173_nor)
{
	clk_prepare_enable(mt8173_nor->src_clk);
	clk_prepare_enable(mt8173_nor->src_clk_spi);
	clk_prepare_enable(mt8173_nor->nor_clk);
}

static int nor_drv_probe(struct platform_device *pdev)
{
	struct resource *res;
	int ret;
	struct mt8173_nor *mt8173_nor = devm_kzalloc(&pdev->dev,
		sizeof(*mt8173_nor), GFP_KERNEL);

	if (!pdev->dev.of_node) {
		dev_err(&pdev->dev, "No DT found\n");
		return -EINVAL;
	}

	if (!mt8173_nor)
		return -ENOMEM;
	platform_set_drvdata(pdev, mt8173_nor);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	mt8173_nor->base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(mt8173_nor->base)) {
		ret = PTR_ERR(mt8173_nor->base);
		goto nor_free;
	}

	mt8173_nor->src_clk = devm_clk_get(&pdev->dev, "spi_clk");
	if (IS_ERR(mt8173_nor->src_clk)) {
		ret = PTR_ERR(mt8173_nor->src_clk);
		goto nor_free;
	}

	mt8173_nor->src_clk_spi = devm_clk_get(&pdev->dev, "spi0_clk");
	if (IS_ERR(mt8173_nor->src_clk_spi)) {
		ret = PTR_ERR(mt8173_nor->src_clk_spi);
		goto nor_free;
	}

	mt8173_nor->nor_clk = devm_clk_get(&pdev->dev, "sf_clk");
	if (IS_ERR(mt8173_nor->nor_clk)) {
		ret = PTR_ERR(mt8173_nor->nor_clk);
		goto nor_free;
	}
	mt8173_nor->pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(mt8173_nor->pinctrl)) {
		ret = PTR_ERR(mt8173_nor->pinctrl);
		dev_err(&pdev->dev, "Cannot find mt8173_nor pinctrl!\n");
		goto nor_free;
	}

	mt8173_nor->pins_default = pinctrl_lookup_state(mt8173_nor->pinctrl,
		"default");
	if (IS_ERR(mt8173_nor->pins_default)) {
		ret = PTR_ERR(mt8173_nor->pins_default);
		dev_err(&pdev->dev, "Cannot find mt8173_nor pinctrl default!\n");
		goto nor_free;
	}

	mt8173_nor->dev = &pdev->dev;
	nor_ungate_clock(mt8173_nor);
	mt8173_nor_init(mt8173_nor);

	return RETURN_OK;

nor_free:
	return ret;
}

static int nor_drv_remove(struct platform_device *pdev)
{
	return RETURN_OK;
}

static const struct of_device_id nor_of_ids[] = {
	{	.compatible = "mediatek,mt8173-nor", },
	{}
};

static struct platform_driver mtk_nor_driver = {
	.probe = nor_drv_probe,
	.remove = nor_drv_remove,
	.driver = {
		.name = "mtk-nor",
		.of_match_table = nor_of_ids,
	},
};

module_platform_driver(mtk_nor_driver);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek SPI NOR Flash Driver");
