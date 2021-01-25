/*
 * Copyright (c) 2020 MediaTek Inc.
 * Author: JB Tsai <jb.tsai@mediatek.com>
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

#ifndef __DMA_BUF_DRIVER_H__
#define __DMA_BUF_DRIVER_H__

enum dbuf_alloc_type {
	DBUF_TYPE_ALLOC,
	DBUF_TYPE_IMPORT,
};

struct dbuf_alloc {
	uint32_t type;		/* alloc or import */
	uint32_t req_size;	/* Type: alloc */
	uint32_t cache_flag;	/* Type: alloc, to enable cache */
	uint32_t exp_flag;	/* Type: alloc, to get exp_fd */
	uint32_t imp_fd;	/* Type: import */

	uint64_t handle;	/* output */
	uint32_t buf_size;	/* output */
	uint32_t iova_addr;	/* output */
	uint32_t iova_size;	/* output */
	uint32_t exp_fd;	/* output */
	uint64_t kva;		/* output */
};

struct dbuf_free {
	uint64_t handle;
};


int dbuf_alloc(struct dbuf_alloc *alloc_ctx);
int dbuf_free(struct dbuf_free *free_ctx);
int dbuf_get_iova(int fd, uint32_t *iova, uint32_t *size);
int dbuf_get_kva(int fd, uint64_t *kva);


struct device *dbuf_get_dev(void);

#endif /* __DMA_BUF_DRIVER_H__ */
