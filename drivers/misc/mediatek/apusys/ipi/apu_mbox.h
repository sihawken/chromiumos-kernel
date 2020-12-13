/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __APU_MBOX_H__
#define __APU_MBOX_H__

struct apu_mailbox_hdr {
	unsigned int id;
	unsigned int len;
};

#define APU_MBOX_SLOT_SIZE	(4)
#define APU_MBOX_HDR_SLOTS \
		(sizeof(struct apu_mailbox_hdr) / APU_MBOX_SLOT_SIZE)

typedef void (*apu_mailbox_handler)(struct apu_mailbox_hdr *hdr, void *priv);


int apu_mailbox_register_handler(apu_mailbox_handler handler, void *priv);

void apu_mailbox_unregister_handler(void);

void apu_mailbox_write_reserved(unsigned int slot, unsigned int val);

void apu_mailbox_write_inbox(struct apu_mailbox_hdr *hdr);

void apu_mailbox_write_inbox_dummy(unsigned int id);

int apu_mailbox_wait_inbox(void);

#endif /* __APU_MBOX_H__ */
