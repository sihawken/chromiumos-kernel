/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#ifndef __MTK_APU_MDW_RV_H__
#define __MTK_APU_MDW_RV_H__

#include "mdw.h"

struct mdw_rv_msg_cmd {
	/* ids */
	uint64_t session_id;
	uint64_t cmd_id;
	uint32_t pid;
	uint32_t tgid;
	/* params */
	uint32_t priority;
	uint32_t hardlimit;
	uint32_t softlimit;
	uint32_t fastmem_ms;
	uint32_t power_plcy;
	uint32_t power_dtime;
	uint32_t app_type;
	uint32_t num_subcmds;
	uint32_t subcmds_offset;
	uint32_t num_cmdbufs;
	uint32_t cmdbuf_infos_offset;
	uint32_t adj_matrix_offset;
	uint32_t exec_infos_offset;
	uint32_t num_links;
	uint32_t link_offset;
} __packed;

struct mdw_rv_msg_sc {
	/* params */
	uint32_t type;
	uint32_t suggest_time;
	uint32_t vlm_usage;
	uint32_t vlm_ctx_id;
	uint32_t vlm_force;
	uint32_t boost;
	uint32_t turbo_boost;
	uint32_t min_boost;
	uint32_t max_boost;
	uint32_t hse_en;
	uint32_t driver_time;
	uint32_t ip_time;
	uint32_t bw;
	uint32_t pack_id;
	uint32_t affinity;
	/* cmdbufs info */
	uint32_t cmdbuf_start_idx;
	uint32_t num_cmdbufs;
} __packed;

struct mdw_rv_msg_cb {
	uint64_t device_va;
	uint32_t size;
} __packed;

struct mdw_rv_sc_link {
	uint32_t producer_idx;
	uint32_t consumer_idx;
	uint32_t vid;
	uint64_t va;
	uint64_t x;
	uint64_t y;
} __packed;

/* mdw queue cmd type */
enum {
	MDW_IPI_NONE,
	MDW_IPI_APU_CMD,
	MDW_IPI_HANDSHAKE,
	MDW_IPI_PARAM,
	MDW_IPI_MAX = 0x20,
};

enum {
	MDW_IPI_HANDSHAKE_BASIC_INFO,
	MDW_IPI_HANDSHAKE_DEV_NUM,
	MDW_IPI_HANDSHAKE_TASK_NUM,
	MDW_IPI_HANDSHAKE_MEM_INFO,
};

enum {
	MDW_IPI_MSG_STATUS_OK,
	MDW_IPI_MSG_STATUS_BUSY,
	MDW_IPI_MSG_STATUS_ERR,
	MDW_IPI_MSG_STATUS_TIMEOUT,
	MDW_IPI_MSG_STATUS_ABORT,
};

struct mdw_ipi_ucmd {
	uint32_t dev_type;
	uint32_t dev_idx;
	uint64_t iova;
	uint32_t size;
};

struct mdw_ipi_param {
	uint32_t type;
	uint32_t dir;
	uint32_t value;
};

struct mdw_ipi_apu_cmd {
	uint64_t start_ts_ns; // cmd time
	uint64_t iova;
	uint32_t size;
} __packed;

struct mdw_ipi_handshake {
	uint32_t h_id;
	union {
		struct {
			uint64_t magic;
			uint32_t version;
			uint64_t dev_bmp;
			uint64_t mem_bmp;
			uint64_t stat_iova;
			uint32_t stat_size;
		} basic;
		struct {
			uint32_t type;
			uint32_t num;
			uint8_t meta[MDW_DEV_META_SIZE];
		} dev;
		struct {
			uint32_t type;
			uint64_t start;
			uint32_t size;
		} mem;
		struct {
			uint32_t type;
			uint32_t norm_task_num;
			uint32_t deadline_task_num;
		} task;
	};
};

struct mdw_stat {
	uint32_t task_num[APUSYS_DEVICE_LAST][MDW_QUEUE_MAX];
	uint32_t task_loading[APUSYS_DEVICE_LAST][MDW_QUEUE_MAX][2];
} __packed;

struct mdw_ipi_msg {
	uint64_t sync_id;
	uint32_t id; //ipi id
	int32_t ret;
	union {
		struct mdw_ipi_apu_cmd c;
		struct mdw_ipi_handshake h;
		struct mdw_ipi_param p;
		struct mdw_ipi_ucmd u;
	};
} __packed;

struct mdw_ipi_msg_sync {
	struct mdw_ipi_msg msg;
	struct list_head ud_item;
	struct completion cmplt;
	void (*complete)(struct mdw_ipi_msg_sync *s_msg);
};

struct mdw_rv_cmd {
	struct mdw_cmd *c;
	struct mdw_mem *cb;
	struct list_head u_item; // to usr list
	struct mdw_ipi_msg_sync s_msg; // for ipi
	uint64_t start_ts_ns; // create time at ap
};

struct mdw_rv_cmd_func {
	struct mdw_rv_cmd *(*create)(struct mdw_fpriv *mpriv,
		struct mdw_cmd *c);
	int (*delete)(struct mdw_cmd *c);
	void (*done)(struct mdw_rv_cmd *rc, int ret);
};

struct mdw_rv_dev {
	struct rpmsg_device *rpdev;
	struct rpmsg_endpoint *ept;
	struct mdw_device *mdev;

	struct mdw_ipi_param param;

	struct list_head s_list; // for sync msg
	struct mutex msg_mtx;
	struct mutex mtx;

	struct work_struct init_wk; // init wq to avoid ipi conflict

	const struct mdw_rv_cmd_func *cmd_funcs;

	/* rv information */
	uint32_t rv_version;
	unsigned long dev_mask[BITS_TO_LONGS(MDW_DEV_MAX)];
	uint8_t dev_num[MDW_DEV_MAX];
	unsigned long mem_mask[BITS_TO_LONGS(MDW_MEM_TYPE_MAX)];
	struct mdw_mem minfos[MDW_MEM_TYPE_MAX];
	uint8_t meta_data[MDW_DEV_MAX][MDW_DEV_META_SIZE];
	struct mdw_stat *stat;
	uint64_t stat_iova;
};

int mdw_rv_dev_init(struct mdw_device *mdev);
void mdw_rv_dev_deinit(struct mdw_device *mdev);
int mdw_rv_dev_run_cmd(struct mdw_fpriv *mpriv, struct mdw_cmd *c);
int mdw_rv_dev_set_param(struct mdw_rv_dev *mrdev, uint32_t idx, uint32_t val);
int mdw_rv_dev_get_param(struct mdw_rv_dev *mrdev, uint32_t idx, uint32_t *val);

/* rv cmd functions */
extern const struct mdw_rv_cmd_func mdw_rv_cmd_func_v2;
extern const struct mdw_rv_cmd_func mdw_rv_cmd_func_v3;

#endif
