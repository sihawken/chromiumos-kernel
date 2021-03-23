/* SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * Copyright (c) 2020-2021 The Linux Foundation. All rights reserved.
 */

#ifndef _COREDUMP_H_
#define _COREDUMP_H_

#define ATH11K_FW_CRASH_DUMP_VERSION 1

struct ath11k_m3_dump_segment {
	u32 pdev_id;
	u32 size;
	u64 timestamp;
	char *addr;
};

struct ath11k_dump_file_data {
	/* "ATH11K-FW-DUMP" */
	char df_magic[16];
	__le32 len;
	/* file dump version */
	__le32 version;
	/* pci device id */
	__le32 chip_id;
	guid_t guid;
	/* time-of-day stamp */
	__le64 tv_sec;
	/* time-of-day stamp, nano-seconds */
	__le64 tv_nsec;
	/* room for growth w/out changing binary format */
	u8 unused[8];
	/* number of segments */
	__le32 num_seg;
	/* ath11k_dump_segment struct size */
	__le32 seg_size;

	struct ath11k_m3_dump_segment *seg;
	/* struct ath11k_dump_segment + more */

	u8 data[0];
} __packed;

int ath11k_qmi_m3_dump_upload_done_ind_send(struct ath11k_base *ab,
					    u32 pdev_id, int status);
void ath11k_coredump_m3_dump(struct ath11k_base *ab,
			     struct ath11k_qmi_m3_dump_upload_req_data *ev);
#endif
