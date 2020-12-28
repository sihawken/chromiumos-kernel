// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/errno.h>
#include <linux/vmalloc.h>
#include <linux/list.h>
#include <linux/slab.h>
#include <linux/fs.h>

#include "apu_cmd.h"
#include "mdw_cmn.h"
#include "mdw_cmd.h"
#include "mdw_mem.h"
#include "mdw_cmd.h"
#include "mdw_fence.h"

static int mdw_cmd_parse_flags(struct mdw_apu_cmd *c)
{
	if (c->u_hdr->flags & HDR_FLAG_MASK_FENCE_EXEC) {
		c->uf_hdr = (struct apu_fence_hdr *)(
			(uint64_t)c->u_hdr + sizeof(struct apu_cmd_hdr) +
			(c->u_hdr->num_sc - 1) * sizeof(uint32_t));
		c->file = NULL;
		if (apu_sync_file_create(c) < 0)
			return -EINVAL;
	}

	return 0;
}

struct mdw_apu_cmd *mdw_cmd_create(int fd, uint32_t size, uint32_t ofs)
{
	struct mdw_apu_cmd *c = NULL;

	c = vzalloc(sizeof(struct mdw_apu_cmd));
	if (!c)
		return NULL;

	init_completion(&c->s_msg.cmplt);
	INIT_LIST_HEAD(&c->d_item);
	c->kid = (uint64_t)c;
	c->size = size;
	c->ofs = ofs;
	c->buf.kmem.fd = fd;
	c->buf.kmem.size = size;
	if (mdw_mem_map(&c->buf))
		goto fail_mem_alloc;

	c->u_hdr = (struct apu_cmd_hdr *)c->buf.kmem.kva;
	if (mdw_cmd_parse_flags(c))
		goto fail_parse_flags;

	mutex_init(&c->mtx);

	c->start_ts_ns = (uint64_t)ktime_to_ns(ktime_get());
	//mdw_drv_debug("cmd create time(%lld)\n", c->create_time);

	return c;

fail_parse_flags:
	mdw_mem_unmap(&c->buf);
fail_mem_alloc:
	vfree(c);

	return NULL;
}

int mdw_cmd_delete(struct mdw_apu_cmd *c)
{
	mdw_mem_unmap(&c->buf);
	vfree(c);

	return 0;
}
