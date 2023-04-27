#undef TRACE_SYSTEM
#define TRACE_SYSTEM virtio_fs

#if !defined(_TRACE_VIRTIO_FS_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_VIRTIO_FS_H

#include <linux/writeback.h>
#include <linux/tracepoint.h>

struct fuse_req;

TRACE_EVENT(virtio_fs_enqueue_req,
	    TP_PROTO(char *tag, char *vq_name, struct fuse_req *req),

	    TP_ARGS(tag, vq_name, req),

	    TP_STRUCT__entry(
			     __field(	char*,		tag		)
			     __field(	char*,		vq_name	)
			     __field(	uint32_t,	opcode		)
			     __field(	uint64_t,	unique		)
			     __field(	uint64_t,	nodeid		)
			     __field(	uint32_t,	len		)
			     ),

	    TP_fast_assign(
			   __entry->tag		= tag;
			   __entry->vq_name		= vq_name;
			   __entry->opcode		= req->in.h.opcode;
			   __entry->unique		= req->in.h.unique;
			   __entry->nodeid		= req->in.h.nodeid;
			   __entry->len		= req->in.h.len;
			   ),

	    TP_printk("tag=%s,vq_name=%s,opcode=%u,unique=%#llx,nodeid=%#llx,len=%u\n",
		      __entry->tag,
		      __entry->vq_name,
		      __entry->opcode,
		      __entry->unique,
		      __entry->nodeid,
		      __entry->len
		      )
	    );

#endif /* _TRACE_VIRTIO_FS_H */

/* This part must be outside protection */
#include <trace/define_trace.h>
