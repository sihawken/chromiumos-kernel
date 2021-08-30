// SPDX-License-Identifier: BSD-3-Clause-Clear
/*
 * Copyright (c) 2020-2021 The Linux Foundation. All rights reserved.
 */

#include <linux/devcoredump.h>
#include <linux/dma-direction.h>
#include <linux/mhi.h>
#include <linux/pci.h>
#include <linux/mm.h>
#include <linux/uuid.h>
#include <linux/time.h>
#include "core.h"
#include "coredump.h"
#include "pci.h"
#include "debug.h"

static void ath11k_coredump_update_hdr(struct ath11k_base *ab,
				       struct ath11k_dump_file_data *file_data,
				       size_t header_size)
{
	struct timespec64 timestamp;

	strscpy(file_data->df_magic, "ATH11K-FW-DUMP",
		sizeof(file_data->df_magic));
	file_data->len = cpu_to_le32(header_size);
	file_data->version = cpu_to_le32(ATH11K_FW_CRASH_DUMP_VERSION);
	guid_gen(&file_data->guid);
	ktime_get_real_ts64(&timestamp);
	file_data->tv_sec = cpu_to_le64(timestamp.tv_sec);
	file_data->tv_nsec = cpu_to_le64(timestamp.tv_nsec);
}

void ath11k_coredump_m3_dump(struct ath11k_base *ab,
			     struct ath11k_qmi_m3_dump_upload_req_data *event_data)
{
	struct target_mem_chunk *target_mem = ab->qmi.target_mem;
	struct ath11k_dump_segment *segment;
	struct ath11k_dump_file_data *file_data;
	size_t header_size;
	int ret = 0, i;
	u8 *buf, *dump;

	segment = vzalloc(event_data->size);
	if (!segment)
		return;

	header_size = sizeof(struct ath11k_dump_file_data);
	header_size += sizeof(*segment);
	header_size = PAGE_ALIGN(header_size);
	buf = vzalloc(header_size);
	if (!buf) {
		vfree(segment);
		return;
	}

	for (i = 0; i < ab->qmi.mem_seg_count; i++) {
		if (target_mem[i].paddr == event_data->addr &&
		    event_data->size <= target_mem[i].size)
			break;
	}

	if (i == ab->qmi.mem_seg_count) {
		ath11k_warn(ab, "qmi invalid paddr from firmware for M3 dump\n");
		ret = -EINVAL;
		goto send_resp;
	}

	file_data = (struct ath11k_dump_file_data *)buf;

	ath11k_coredump_update_hdr(ab, file_data, header_size);

	file_data->num_seg = 1;
	file_data->seg_size = sizeof(*segment);
	file_data->pdev_id = event_data->pdev_id;

	/* copy segment details to file */
	buf += offsetof(struct ath11k_dump_file_data, seg);
	file_data->seg = (struct ath11k_dump_segment *)buf;

	segment->vaddr = ioremap(target_mem[i].paddr, target_mem[i].size);
	if (!segment->vaddr) {
		ath11k_warn(ab, "qmi failed to ioremap M3 dump region\n");
		ret = -ENOMEM;
		vfree(segment);
		goto send_resp;
	}

	segment->len = event_data->size;
	segment->type = ATH11K_FW_M3_DUMP_DATA;
	segment->addr = target_mem[i].paddr;

	memcpy(file_data->seg, segment, sizeof(*segment));

	dump = vzalloc(header_size + segment->len);
	if (!dump) {
		ret = -ENOMEM;
		goto send_resp;
	}

	memcpy(dump, (void *)file_data, header_size);
	memcpy(dump + header_size, segment->vaddr, segment->len);

	dev_coredumpv(ab->dev, dump, header_size + segment->len,
		      GFP_KERNEL);

	iounmap(segment->vaddr);

send_resp:
	ret = ath11k_qmi_m3_dump_upload_done_ind_send(ab, event_data->pdev_id, ret);
	if (ret < 0)
		ath11k_warn(ab, "qmi M3 dump upload done failed\n");

	vfree(file_data);
	vfree(segment);
}


void ath11k_coredump_qdss_dump(struct ath11k_base *ab,
			       struct ath11k_qmi_event_qdss_trace_save_data *event_data)
{
	struct ath11k_dump_segment *segment, *tmp;
	struct ath11k_dump_file_data *file_data;
	size_t header_size;
	size_t offset;
	int len, num_seg, i, dump_sz;
	u8 *buf, *dump;

	num_seg = event_data->mem_seg_len;
	len = sizeof(*segment);
	segment = vzalloc(len * num_seg);
	if (!segment)
		return;

	header_size = sizeof(struct ath11k_dump_file_data);
	header_size += num_seg * sizeof(*segment);
	header_size = PAGE_ALIGN(header_size);
	buf = vzalloc(header_size);
	if (!buf) {
		vfree(segment);
		return;
	}

	file_data = (struct ath11k_dump_file_data *)buf;

	ath11k_coredump_update_hdr(ab, file_data, header_size);

	file_data->num_seg = num_seg;
	file_data->seg_size = sizeof(*segment);

	/* copy segment details to file */
	buf += offsetof(struct ath11k_dump_file_data, seg);
	file_data->seg = (struct ath11k_dump_segment *)buf;
	tmp = segment;

	for (i = 0; i < num_seg; i++) {
		tmp->len = event_data->mem_seg[i].size;
		tmp->vaddr = event_data->mem_seg[i].vaddr;
		tmp->addr = event_data->mem_seg[i].paddr;
		tmp->type = ATH11K_FW_QDSS_DUMP_DATA;
		tmp++;
	}

	memcpy(file_data->seg, segment, num_seg * sizeof(*segment));

	dump_sz = event_data->total_size;
	dump = vzalloc(header_size + dump_sz);
	if (!dump) {
		ath11k_warn(ab, "failed to allocate memory for msa dump\n");
		goto err_free_file_data;
	}

	memcpy(dump, (void *)file_data, header_size);
	offset = header_size;

	for (i = 0; i < num_seg; i++) {
		if (!event_data->mem_seg[i].vaddr) {
			ath11k_warn(ab, "vaddr is null for QDSS seg id : %d\n", i);
			goto err_free_dump;
		}

		memcpy(dump + offset, event_data->mem_seg[i].vaddr,
		       event_data->mem_seg[i].size);
		offset += event_data->mem_seg[i].size;
	}

	dev_coredumpv(ab->dev, dump, header_size + dump_sz, GFP_KERNEL);
	goto err_free_file_data;

err_free_dump:
	vfree(dump);

err_free_file_data:
	vfree(file_data);
	vfree(segment);
}

void ath11k_coredump_msa_dump(struct ath11k_base *ab,
			      struct ath11k_msa_dump *msa_data)
{
	struct ath11k_dump_segment *segment;
	struct ath11k_dump_file_data *file_data;
	size_t header_size;
	int ret;
	u8 *buf, *dump;

	segment = vzalloc(sizeof(*segment));
	if (!segment)
		return;

	header_size = sizeof(struct ath11k_dump_file_data);
	header_size += sizeof(*segment);
	header_size = PAGE_ALIGN(header_size);
	buf = vzalloc(header_size);
	if (!buf) {
		vfree(segment);
		return;
	}

	file_data = (struct ath11k_dump_file_data *)buf;

	ath11k_coredump_update_hdr(ab, file_data, header_size);

	file_data->num_seg = 1;
	file_data->seg_size = sizeof(*segment);

	/* copy segment details to file */
	buf += offsetof(struct ath11k_dump_file_data, seg);
	file_data->seg = (struct ath11k_dump_segment *)buf;

	segment->addr = msa_data->paddr;
	segment->vaddr = msa_data->vaddr;
	segment->len = msa_data->size;
	segment->type = ATH11K_FW_MSA_DUMP_DATA;


	memcpy(file_data->seg, segment, sizeof(*segment));

	dump = vzalloc(header_size + segment->len);
	if (!dump) {
		ret = -ENOMEM;
		ath11k_err(ab, "failed to allocate memory for msa dump %d\n", ret);
		goto err_alloc_fail;
	}

	memcpy(dump, (void *)file_data, header_size);
	memcpy(dump + header_size, segment->vaddr, segment->len);

	dev_coredumpv(ab->dev, dump, header_size + segment->len,
		      GFP_KERNEL);
err_alloc_fail:
	vfree(file_data);
	vfree(segment);
}
EXPORT_SYMBOL(ath11k_coredump_msa_dump);
