#undef TRACE_SYSTEM
#define TRACE_SYSTEM uvc_video

#if !defined(_TRACE_UVC_VIDEO_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_UVC_VIDEO_H

#include <linux/tracepoint.h>
#include <media/videobuf2-v4l2.h>

DECLARE_EVENT_CLASS(uvc_video_decode,

	TP_PROTO(struct vb2_v4l2_buffer *buf),

	TP_ARGS(buf),

	TP_STRUCT__entry(
		__field(	unsigned long long,	timestamp	)
		__field(	unsigned int,		sequence	)
		__field(	unsigned char,		frames		)
		__field(	unsigned char,		hours		)
		__field(	unsigned char,		minutes		)
		__field(	unsigned char,		seconds		)
	),

	TP_fast_assign(
		__entry->timestamp	= buf->vb2_buf.timestamp;
		__entry->sequence	= buf->sequence;
		__entry->frames		= buf->timecode.frames;
		__entry->hours		= buf->timecode.hours;
		__entry->minutes	= buf->timecode.minutes;
		__entry->seconds	= buf->timecode.seconds;
	),

	TP_printk("timestamp=%llu sequence=%u frames=%u hours=%u minutes=%u seconds=%u",
		  __entry->timestamp, __entry->sequence,
		  __entry->frames, __entry->hours,
		  __entry->minutes, __entry->seconds)
);

DEFINE_EVENT(uvc_video_decode, uvc_video_decode_start,

	TP_PROTO(struct vb2_v4l2_buffer *buf),

	TP_ARGS(buf)
);

DEFINE_EVENT(uvc_video_decode, uvc_video_decode_end,

	TP_PROTO(struct vb2_v4l2_buffer *buf),

	TP_ARGS(buf)
);

#endif /* _TRACE_UVC_VIDEO_H */

/* This part must be outside protection */
#include <trace/define_trace.h>
