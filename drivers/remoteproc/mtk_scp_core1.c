// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2019 MediaTek Inc.
#define DEBUG

#include <asm/barrier.h>
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/of_reserved_mem.h>
#include <linux/platform_device.h>
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_scp.h>
#include <linux/rpmsg/mtk_rpmsg.h>

#include <linux/debugfs.h>

#include "mtk_common.h"
#include "remoteproc_internal.h"

#define MAX_CODE_SIZE 0x500000
#define SECTION_NAME_IPI_BUFFER ".ipi_buffer"


#ifdef CONFIG_DEBUG_FS
static struct dentry *d;
static struct dentry *f;

void scp_core1_rproc_add(void);
static int debugfs_set(void *data, u64 val)
{
	printk("%s val:%llu\n", __func__, val);

	if (val == 0) {
	} else if (val == 1) {
		scp_core1_rproc_add();
	} else if (val == 2) {

	}

	return 0;
}

static int debugfs_get(void *data, u64 *val)
{
	static u64 cnt = 0;

	printk("%s\n", __func__);

	*val = cnt++;

	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(fops, debugfs_get, debugfs_set, "%llu\n");

#endif

static struct platform_device* _pdev;
static struct mtk_scp *_scp;

static void core1_cfg_set(u32 val, u32 offset)
{
	scp_cfg_set(scp_get(_pdev), offset, val);
}

static u32 core1_cfg_get(u32 offset)
{
	return scp_cfg_get(scp_get(_pdev), offset);
}

static void *core1_rproc_da_to_va(u64 da, size_t len, bool *is_iomem)
{

	return scp_rproc_da_to_va(scp_get(_pdev), da, len, is_iomem);
}

static void mt8195_scp_reset_assert(struct mtk_scp *scp)
{
	core1_cfg_set(1, MT8195_CORE1_SW_RSTN_SET);
}

static void mt8195_scp_reset_deassert(struct mtk_scp *scp)
{
	core1_cfg_set(1, MT8195_CORE1_SW_RSTN_CLR);
}

static void mt8195_scp_irq_handler(struct mtk_scp *scp)
{

}

static int scp_elf_load_segments(struct rproc *rproc, const struct firmware *fw)
{
	struct device *dev = &rproc->dev;
	struct elf32_hdr *ehdr;
	struct elf32_phdr *phdr;
	int i, ret = 0;
	const u8 *elf_data = fw->data;

	ehdr = (struct elf32_hdr *)elf_data;
	phdr = (struct elf32_phdr *)(elf_data + ehdr->e_phoff);

	/* go through the available ELF segments */
	for (i = 0; i < ehdr->e_phnum; i++, phdr++) {
		u32 da = phdr->p_paddr;
		u32 memsz = phdr->p_memsz;
		u32 filesz = phdr->p_filesz;
		u32 offset = phdr->p_offset;
		void __iomem *ptr;

		if (phdr->p_type != PT_LOAD)
			continue;
		if (!filesz)
			continue;

		if (filesz > memsz) {
			dev_err(dev, "bad phdr filesz 0x%x memsz 0x%x\n",
				filesz, memsz);
			ret = -EINVAL;
			break;
		}

		if (offset + filesz > fw->size) {
			dev_err(dev, "truncated fw: need 0x%x avail 0x%zx\n",
				offset + filesz, fw->size);
			ret = -EINVAL;
			break;
		}

		/* grab the kernel address for this device address */
		ptr = (void __iomem *)core1_rproc_da_to_va(da, memsz, NULL);
		if (!ptr) {
			dev_err(dev, "bad phdr da 0x%x mem 0x%x\n", da, memsz);
			ret = -EINVAL;
			break;
		}

		/* put the segment where the remote processor expects it */
		scp_memcpy_aligned(ptr, elf_data + phdr->p_offset, filesz);
	}

	return ret;
}

static int mt8195_scp_clk_get(struct mtk_scp *scp)
{
	scp->clk = NULL;

	return 0;
}

static void mt8192_power_on_sram(u32 offset)
{
	int i;

	for (i = 31; i >= 0; i--)
		core1_cfg_set(GENMASK(i, 0), offset);
	core1_cfg_set(0, offset);
}

static void mt8192_power_off_sram(u32 offset)
{
	int i;

	core1_cfg_set(0, offset);
	for (i = 0; i < 32; i++)
		core1_cfg_set(GENMASK(i, 0), offset);
}

static int mt8195_scp_before_load(struct mtk_scp *scp)
{
	mt8192_power_on_sram(MT8195_CPU1_SRAM_PD);

	/* Hold SCP in reset while loading FW. */
	scp->data->scp_reset_assert(scp);

	/* enable MPU for all memory regions */
	core1_cfg_set(0xff, MT8195_CORE1_MEM_ATT_PREDEF);

	/* remap core1 view of L2TCM */
	core1_cfg_set(0x0, MT8195_L2TCM_OFFSET_RANGE_0_LOW);
	core1_cfg_set(0x10000, MT8195_L2TCM_OFFSET_RANGE_0_HIGH);
	core1_cfg_set(0xaf000, MT8195_L2TCM_OFFSET);
	core1_cfg_set(core1_cfg_get(MT8195_SEC_CTRL) |
		      MT8195_CORE_OFFSET_ENABLE_I |
		      MT8195_CORE_OFFSET_ENABLE_D,
		      MT8195_SEC_CTRL);

	return 0;
}

static int scp_load(struct rproc *rproc, const struct firmware *fw)
{
	struct mtk_scp *scp = rproc->priv;
	int ret;

	ret = scp->data->scp_before_load(scp);
	if (ret < 0)
		return ret;

	ret = scp_elf_load_segments(rproc, fw);

	return ret;
}

static int scp_parse_fw(struct rproc *rproc, const struct firmware *fw)
{
	return 0;
}

static int scp_start(struct rproc *rproc)
{
	struct mtk_scp *scp = (struct mtk_scp *)rproc->priv;
	struct device *dev = scp->dev;

	scp->data->scp_reset_deassert(scp);

	dev_info(dev, "SCP is ready.\n");

	return 0;
}

static void *mt8195_scp_da_to_va(struct mtk_scp *scp, u64 da, size_t len)
{
	return NULL;
}

static void *scp_da_to_va(struct rproc *rproc, u64 da, size_t len, bool *is_iomem)
{
	struct mtk_scp *scp = (struct mtk_scp *)rproc->priv;

	return scp->data->scp_da_to_va(scp, da, len);
}

static void mt8195_scp_stop(struct mtk_scp *scp)
{
	/* Disable SRAM clock */
	mt8192_power_off_sram(MT8195_CPU1_SRAM_PD);

	/* Disable SCP watchdog */
	core1_cfg_set(0, MT8195_CORE1_WDT_CFG);
}

static int scp_stop(struct rproc *rproc)
{
	struct mtk_scp *scp = (struct mtk_scp *)rproc->priv;
	int ret;

	ret = clk_prepare_enable(scp->clk);
	if (ret) {
		dev_err(scp->dev, "failed to enable clocks\n");
		return ret;
	}

	scp->data->scp_reset_assert(scp);
	scp->data->scp_stop(scp);
	clk_disable_unprepare(scp->clk);

	return 0;
}

static const struct rproc_ops scp_ops = {
	.start		= scp_start,
	.stop		= scp_stop,
	.load		= scp_load,
	.da_to_va	= scp_da_to_va,
	.parse_fw	= scp_parse_fw,
};

/**
 * scp_mapping_dm_addr() - Mapping SRAM/DRAM to kernel virtual address
 *
 * @scp:	mtk_scp structure
 * @mem_addr:	SCP views memory address
 *
 * Mapping the SCP's SRAM address /
 * DMEM (Data Extended Memory) memory address /
 * Working buffer memory address to
 * kernel virtual address.
 *
 * Return: Return ERR_PTR(-EINVAL) if mapping failed,
 * otherwise the mapped kernel virtual address
 **/
void *scp_core1_mapping_dm_addr(struct mtk_scp *scp, u32 mem_addr)
{
	void *ptr;

	ptr = scp_da_to_va(scp->rproc, mem_addr, 0, NULL);
	if (!ptr)
		return ERR_PTR(-EINVAL);

	return ptr;
}
EXPORT_SYMBOL_GPL(scp_core1_mapping_dm_addr);

static int scp_map_memory_region(struct mtk_scp *scp)
{
	int ret;

	ret = of_reserved_mem_device_init(scp->dev);

	/* reserved memory is optional. */
	if (ret == -ENODEV) {
		dev_info(scp->dev, "skipping reserved memory initialization.");
		return 0;
	}

	if (ret) {
		dev_err(scp->dev, "failed to assign memory-region: %d\n", ret);
		return -ENOMEM;
	}

	/* Reserved SCP code size */
	scp->dram_size = MAX_CODE_SIZE;
	scp->cpu_addr = dma_alloc_coherent(scp->dev, scp->dram_size,
					   &scp->dma_addr, GFP_KERNEL);
	if (!scp->cpu_addr)
		return -ENOMEM;

	return 0;
}

static void scp_unmap_memory_region(struct mtk_scp *scp)
{
	if (scp->dram_size == 0)
		return;

	dma_free_coherent(scp->dev, scp->dram_size, scp->cpu_addr,
			  scp->dma_addr);
	of_reserved_mem_device_release(scp->dev);
}

static int scp_core1_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct mtk_scp *scp;
	struct rproc *rproc;
	struct resource *res;
	char *fw_name = "scp-core1.img";
	int ret;

	pr_info("hello scp core1\n");

	dev_err(dev, "np->name %s\n", np->name);

	rproc = rproc_alloc(dev,
			    np->name,
			    &scp_ops,
			    fw_name,
			    sizeof(*scp));
	if (!rproc) {
		dev_err(dev, "unable to allocate remoteproc\n");
		return -ENOMEM;
	}

	scp = (struct mtk_scp *)rproc->priv;
	scp->rproc = rproc;
	scp->dev = dev;
	scp->data = of_device_get_match_data(dev);
	platform_set_drvdata(pdev, scp);

	/* TODO: remove this static variable? */
	_scp = scp;
	_pdev = pdev;

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "sram");
	scp->sram_size = resource_size(res);
	scp->sram_phys = res->start;

	ret = scp_map_memory_region(scp);
	if (ret)
		goto destroy_mutex;

	ret = scp->data->scp_clk_get(scp);
	if (ret)
		goto release_dev_mem;

#ifdef CONFIG_DEBUG_FS
	d = debugfs_create_dir("demo", NULL);
	if (!d) {
		printk("create debugfs dir failed\n");
		return -ENOMEM;
	}

	f = debugfs_create_file("op", 0644, d, NULL, &fops);
	if (!f) {
		printk("create debugfs file failed\n");
		return -ENOMEM;
	}
#endif
	return 0;

release_dev_mem:
	scp_unmap_memory_region(scp);
destroy_mutex:
	rproc_free(rproc);
	scp->rproc = NULL;

	return ret;
}

static int scp_core1_remove(struct platform_device *pdev)
{
	struct mtk_scp *scp = platform_get_drvdata(pdev);

	if (!scp->rproc)
		rproc_del(scp->rproc);
	scp_unmap_memory_region(scp);
	if (!scp->rproc)
		rproc_free(scp->rproc);

#ifdef CONFIG_DEBUG_FS
	debugfs_remove(d);
#endif
	return 0;
}

static const struct mtk_scp_of_data mt8195_of_data = {
	.scp_clk_get = mt8195_scp_clk_get,
	.scp_before_load = mt8195_scp_before_load,
	.scp_irq_handler = mt8195_scp_irq_handler,
	.scp_reset_assert = mt8195_scp_reset_assert,
	.scp_reset_deassert = mt8195_scp_reset_deassert,
	.scp_stop = mt8195_scp_stop,
	.scp_da_to_va = mt8195_scp_da_to_va,
	.host_to_scp_reg = MT8192_GIPC_IN_SET,
	.host_to_scp_int_bit = MT8192_HOST_IPC_INT_BIT,
};

static const struct of_device_id mtk_scp_of_match[] = {
	{ .compatible = "mediatek,mt8195-scp-core1", .data = &mt8195_of_data },
	{},
};
MODULE_DEVICE_TABLE(of, mtk_scp_of_match);

static struct platform_driver mtk_scp_driver = {
	.probe = scp_core1_probe,
	.remove = scp_core1_remove,
	.driver = {
		.name = "mtk-scp-core1",
		.of_match_table = mtk_scp_of_match,
	},
};

module_platform_driver(mtk_scp_driver);

MODULE_SOFTDEP("pre mtk_scp");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek SCP core1 control");
