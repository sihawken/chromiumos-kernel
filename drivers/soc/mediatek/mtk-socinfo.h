/* SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2023 MediaTek Inc.
 */

#ifndef __MTK_SOCINFO_H__
#define __MTK_SOCINFO_H__

#define MODULE_NAME	"[mtk-socinfo]"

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

const char *soc_manufacturer = "MediaTek";

struct soc_device *soc_dev;
struct dentry *mtk_socinfo_dir, *file_entry;

struct mtk_socinfo {
	struct device *dev;
	struct name_data *name_data;
	struct socinfo_data *soc_data;
};

struct efuse_data {
	char *nvmem_cell_name;
	u32 efuse_data;
};

struct name_data {
	char *soc_name;
	char *soc_segment_name;
	char *marketing_name;
};

struct socinfo_data {
	char *soc_name;
	struct efuse_data *efuse_data;
	struct name_data *name_data;
	unsigned int efuse_segment_count;
	unsigned int efuse_data_count;
};

enum socinfo_data_index {
	INDEX_MT8186 = 0,
	INDEX_MT8188,
	INDEX_MT8195,
	INDEX_MT8192,
	INDEX_MT8183,
	INDEX_MT8173,
	SOCINFO_DATA_LAST_INDEX
};

/* begin 8186 info */
#define mtk_mt8186_EFUSE_DATA_COUNT 1
static struct efuse_data mtk_mt8186_efuse_data_info[][mtk_mt8186_EFUSE_DATA_COUNT] = {
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81861001}},
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81862001}},
};

static struct name_data mtk_mt8186_name_data_info[] = {
	{.soc_name = "MT8186",
	.soc_segment_name = "MT8186GV/AZA",
	.marketing_name = "Kompanio 520"},
	{.soc_name = "MT8186T",
	.soc_segment_name = "MT8186TV/AZA",
	.marketing_name = "Kompanio 528"},
};
/* end 8186 info */

/* begin 8188 info */
#define mtk_mt8188_EFUSE_DATA_COUNT 2
static struct efuse_data mtk_mt8188_efuse_data_info[][mtk_mt8188_EFUSE_DATA_COUNT] = {
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81880000},
	{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x00000010}},
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81880000},
	{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x00000011}},
};

static struct name_data mtk_mt8188_name_data_info[] = {
	{.soc_name = "MT8188",
	.soc_segment_name = "MT8188GV/AZA",
	.marketing_name = "Kompanio 830"},
	{.soc_name = "MT8188",
	.soc_segment_name = "MT8188GV/HZA",
	.marketing_name = "Kompanio 830"},
};
/* end 8188 info */

/* begin 8195 info */
#define mtk_mt8195_EFUSE_DATA_COUNT 1
static struct efuse_data mtk_mt8195_efuse_data_info[][mtk_mt8195_EFUSE_DATA_COUNT] = {
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81950300}},
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81950304}},
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81950400}},
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81950404}},
};

static struct name_data mtk_mt8195_name_data_info[] = {
	{.soc_name = "MT8195",
	.soc_segment_name = "MT8195GV/EZA",
	.marketing_name = "Kompanio 1200"},
	{.soc_name = "MT8195",
	.soc_segment_name = "MT8195GV/EHZA",
	.marketing_name = "Kompanio 1200"},
	{.soc_name = "MT8195T",
	.soc_segment_name = "MT8195TV/EZA",
	.marketing_name = "Kompanio 1380"},
	{.soc_name = "MT8195T",
	.soc_segment_name = "MT8195TV/EHZA",
	.marketing_name = "Kompanio 1380"},
};
/* end 8195 info */

/* begin 8192 info */
#define mtk_mt8192_EFUSE_DATA_COUNT 2
static struct efuse_data mtk_mt8192_efuse_data_info[][mtk_mt8192_EFUSE_DATA_COUNT] = {
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x00001100},
	{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x00040080}},
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x00000100},
	{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x000400C0}},
};

static struct name_data mtk_mt8192_name_data_info[] = {
	{.soc_name = "MT8192",
	.soc_segment_name = "MT8192V/AZA",
	.marketing_name = "Kompanio 820"},
	{.soc_name = "MT8192T",
	.soc_segment_name = "MT8192V/ATZA",
	.marketing_name = "Kompanio 828"},
};
/* end 8192 info */

/* begin 8183 info */
#define mtk_mt8183_EFUSE_DATA_COUNT 2
static struct efuse_data mtk_mt8183_efuse_data_info[][mtk_mt8183_EFUSE_DATA_COUNT] = {
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x00010043},
	{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x00000840}},
};

static struct name_data mtk_mt8183_name_data_info[] = {
	{.soc_name = "MT8183",
	.soc_segment_name = "MT8183V/AZA",
	.marketing_name = "Kompanio 500"},
};
/* end 8183 info */

/* begin 8173 info */
#define mtk_mt8173_EFUSE_DATA_COUNT 2
static struct efuse_data mtk_mt8173_efuse_data_info[][mtk_mt8173_EFUSE_DATA_COUNT] = {
	{{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x6CA20004},
	{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x10000000}},
};

static struct name_data mtk_mt8173_name_data_info[] = {
	{.soc_name = "MT8173",
	.soc_segment_name = "MT8173V/AC",
	.marketing_name = "MT8173"},
};
/* end 8173 info */

/* begin socinfo_data table */
/* for get_soc_data lookup purposes */
static struct socinfo_data socinfo_data_table[] = {
	[INDEX_MT8186] = {.soc_name = "mt8186",
			.efuse_data = &(mtk_mt8186_efuse_data_info[0][0]),
			.name_data = mtk_mt8186_name_data_info,
			.efuse_segment_count = sizeof(mtk_mt8186_name_data_info)/sizeof(struct name_data),
			.efuse_data_count = mtk_mt8186_EFUSE_DATA_COUNT},
	[INDEX_MT8188] = {.soc_name = "mt8188",
			.efuse_data = &(mtk_mt8188_efuse_data_info[0][0]),
			.name_data = mtk_mt8188_name_data_info,
			.efuse_segment_count = sizeof(mtk_mt8188_name_data_info)/sizeof(struct name_data),
			.efuse_data_count = mtk_mt8188_EFUSE_DATA_COUNT},
	[INDEX_MT8195] = {.soc_name = "mt8195",
			.efuse_data = &(mtk_mt8195_efuse_data_info[0][0]),
			.name_data = mtk_mt8195_name_data_info,
			.efuse_segment_count = sizeof(mtk_mt8195_name_data_info)/sizeof(struct name_data),
			.efuse_data_count = mtk_mt8195_EFUSE_DATA_COUNT},
	[INDEX_MT8192] = {.soc_name = "mt8192",
			.efuse_data = &(mtk_mt8192_efuse_data_info[0][0]),
			.name_data = mtk_mt8192_name_data_info,
			.efuse_segment_count = sizeof(mtk_mt8192_name_data_info)/sizeof(struct name_data),
			.efuse_data_count = mtk_mt8192_EFUSE_DATA_COUNT},
	[INDEX_MT8183] = {.soc_name = "mt8183",
			.efuse_data = &(mtk_mt8183_efuse_data_info[0][0]),
			.name_data = mtk_mt8183_name_data_info,
			.efuse_segment_count = sizeof(mtk_mt8183_name_data_info)/sizeof(struct name_data),
			.efuse_data_count = mtk_mt8183_EFUSE_DATA_COUNT},
	[INDEX_MT8173] = {.soc_name = "mt8173",
			.efuse_data = &(mtk_mt8173_efuse_data_info[0][0]),
			.name_data = mtk_mt8173_name_data_info,
			.efuse_segment_count = sizeof(mtk_mt8173_name_data_info)/sizeof(struct name_data),
			.efuse_data_count = mtk_mt8173_EFUSE_DATA_COUNT},
};
/* end socinfo_data table */


#endif /* __MTK_SOCINFO_H__ */
