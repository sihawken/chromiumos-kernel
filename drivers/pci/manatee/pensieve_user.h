/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Contains the user facing API to interact with the character device
 * that talks to the emulated PCI device.
 *
 * Copyright (C) 2021 Google, Inc.
 *
 * Author: Abhishek Bhardwaj <abhishekbh@chromium.org>
 */

#ifndef PENSIEVE_USER_H_
#define PENSIEVE_USER_H_

#define PENSIEVE_IOCTL_SEND 0x42

struct pensieve_ioctl_send {
	uint64_t guest_addr;
	uint64_t size;
};

struct pensieve_ioctl_send_data {
	uint64_t guest_phys_addr;
	uint64_t size;
	uint64_t id;
};

#endif
