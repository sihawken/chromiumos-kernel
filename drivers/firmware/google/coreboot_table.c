/*
 * coreboot_table.c
 *
 * Internal headers of coreboot table utils.
 *
 * Copyright 2015 Google Inc.
 */

#include <linux/kernel.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>

struct coreboot_table_header {
	char signature[4];
	u32 header_bytes;
	u32 header_checksum;
	u32 table_bytes;
	u32 table_checksum;
	u32 table_entries;
};

struct coreboot_table_entry {
	u32 tag;
	u32 size;
	u64 physaddr;
};

/*
 * This function parses the coreboot table for an entry that contains the base
 * address of the firmware console. The coreboot table consists of a header
 * directly followed by a number of small, variable-sized entries, which each
 * contain an identifying tag and their length as the first two fields.
 */
bool coreboot_table_find(struct platform_device *pdev, int tag,
		int (*callback)(phys_addr_t physaddr))
{
	int ret;

	ret = 0;

	struct coreboot_table_header __iomem header;
	struct coreboot_table_header *ptr_header;
	struct coreboot_table_entry __iomem entry;
	struct coreboot_table_entry *ptr_entry;
	int i;
	struct device_node *coreboot_node = pdev->dev.of_node;

	if (!coreboot_node)
		return -ENOENT;

	ptr_header = of_iomap(coreboot_node, 0);
	if (!ptr_header)
		goto out_node;

	memcpy_fromio(&header, ptr_header, sizeof(header));

	if (strncmp(header.signature, "LBIO", sizeof(header.signature))) {
		pr_warn("coreboot_table: coreboot table missing or corrupt!\n");
		goto out_unmap;
	}

	ptr_entry = (void *)ptr_header + header.header_bytes;

	for (i = 0; i < header.table_entries; i++) {
		memcpy_fromio(&entry, ptr_entry, sizeof(entry));
		if (entry.tag == tag) {
			ret = callback(entry.physaddr);
			break;
		}

		ptr_entry = (void *)ptr_entry + entry.size;
	}

out_unmap:
	iounmap(ptr_header);
out_node:
	of_node_put(coreboot_node);
	return ret;
}
EXPORT_SYMBOL(coreboot_table_find);
