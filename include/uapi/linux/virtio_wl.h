#ifndef _LINUX_VIRTIO_WL_H
#define _LINUX_VIRTIO_WL_H
/* This header is BSD licensed so anyone can use the definitions to implement
 * compatible drivers/servers. */
#include <linux/virtio_ids.h>
#include <linux/virtio_config.h>
#include <linux/virtwl.h>

#define VIRTWL_IN_BUFFER_SIZE 4096
#define VIRTWL_OUT_BUFFER_SIZE 4096
#define VIRTWL_VQ_IN 0
#define VIRTWL_VQ_OUT 1
#define VIRTWL_QUEUE_COUNT 2
#define VIRTWL_MAX_ALLOC 0x800
#define VIRTWL_PFN_SHIFT 12

struct virtio_wl_config {

};

/* 
 * The structure of each of these is virtio_wl_ctrl_hdr or one of its subclasses
 * where noted. */
enum virtio_wl_ctrl_type {
	VIRTIO_WL_CMD_CTX_NEW = 0x100, /* virtio_wl_ctrl_ctx */
	VIRTIO_WL_CMD_CTX_CLOSE, /* virtio_wl_ctrl_ctx */
	VIRTIO_WL_CMD_CTX_SEND, /* virtio_wl_ctrl_send + data */
	VIRTIO_WL_CMD_CTX_RECV, /* virtio_wl_ctrl_ctx + data */
	VIRTIO_WL_CMD_ALLOC, /* virtio_wl_ctrl_recv */
	VIRTIO_WL_CMD_DEALLOC, /* virtio_wl_ctrl_dealloc */
	// VIRTIO_WL_CMD_VFD_NEW,
	VIRTIO_WL_CMD_VFD_CLOSE,

	VIRTIO_WL_RESP_OK = 0x1000,
	VIRTIO_WL_RESP_ALLOC = 0x1001, /* virtio_wl_ctrl_alloc_resp */

	VIRTIO_WL_RESP_ERR = 0x1100,
	VIRTIO_WL_RESP_OUT_OF_MEMORY,
	VIRTIO_WL_RESP_INVALID_ID,
	VIRTIO_WL_RESP_INVALID_TYPE,
};

struct virtio_wl_ctrl_hdr {
	__le32 type; /* one of virtio_wl_ctrl_type */
	__le32 flags; /* always 0 */
};

struct virtio_wl_ctrl_send {
	struct virtio_wl_ctrl_hdr hdr;
	__le32 ctx_id;
	__le32 allocs[VIRTWL_SEND_MAX_ALLOCS];
};

struct virtio_wl_ctrl_recv {
	struct virtio_wl_ctrl_hdr hdr;
	__le32 ctx_id;
	__le32 padding;
	__le32 vfd_ids[VIRTWL_SEND_MAX_ALLOCS];
	__le32 vfd_sizes[VIRTWL_SEND_MAX_ALLOCS];
	__le64 vfd_pfns[VIRTWL_SEND_MAX_ALLOCS];
};

struct virtio_wl_ctrl_ctx {
	struct virtio_wl_ctrl_hdr hdr;
	__le32 ctx_id;
};

struct virtio_wl_ctrl_alloc {
	struct virtio_wl_ctrl_hdr hdr;
	__le32 alloc_id;
	__le32 size; /* size in bytes */
	__le32 flags;
};

struct virtio_wl_ctrl_dealloc {
	struct virtio_wl_ctrl_hdr hdr;
	__le32 alloc_id;
};

struct virtio_wl_ctrl_alloc_resp {
	struct virtio_wl_ctrl_hdr hdr;
	__le64 pfn; /* first guest physical page frame number */
	__le32 size; /* always greater than or equal to requested size */
};

enum virtio_wl_vfd_flags {
	VIRTIO_WL_VFD_WRITE = 0x1,
	VIRTIO_WL_VFD_MAP = 0x2,
};

struct virtio_wl_ctrl_vfd_new {
	struct virtio_wl_ctrl_hdr hdr;
	__le32 vfd_id; /* MSB inidcates device allocated vfd */
	__le32 flags; /* virtio_wl_vfd_flags */
	__le64 pfn; /* first guest physical page frame number if VIRTIO_WL_VFD_MAP */
	__le32 size; /* size in bytes if VIRTIO_WL_VFD_MAP */
};

struct virtio_wl_ctrl_vfd_close {
	struct virtio_wl_ctrl_hdr hdr;
	__le32 vfd_id;
};

#endif /* _LINUX_VIRTIO_WL_H */

