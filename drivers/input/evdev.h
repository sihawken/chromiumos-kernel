#undef TRACE_SYSTEM
#define TRACE_SYSTEM evdev

#if !defined(_EVDEV_H) || defined(TRACE_HEADER_MULTI_READ)
#define _EVDEV_H

#include <linux/tracepoint.h>

struct cyapa_reg_data;

TRACE_EVENT(evdev_event_begin,
	TP_PROTO(s64 time),
	TP_ARGS(time),
	TP_STRUCT__entry(
		__field(s64, time)
	),
	TP_fast_assign(
		__entry->time = time;
	),
	TP_printk("time=%ld.%06ld", ktime_to_timeval((ktime_t) __entry->time).tv_sec, ktime_to_timeval((ktime_t) __entry->time).tv_usec)
)

TRACE_EVENT(evdev_event_end,
	TP_PROTO(s64 time),
	TP_ARGS(time),
	TP_STRUCT__entry(
		__field(s64, time)
	),
	TP_fast_assign(
		__entry->time = time;
	),
	TP_printk("time=%ld.%06ld", ktime_to_timeval((ktime_t) __entry->time).tv_sec, ktime_to_timeval((ktime_t) __entry->time).tv_usec)
)

#endif /* _EVDEV_H */

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .
#include <trace/define_trace.h>
