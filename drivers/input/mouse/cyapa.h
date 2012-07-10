#undef TRACE_SYSTEM
#define TRACE_SYSTEM cyapa

#if !defined(_CYAPA_H) || defined(TRACE_HEADER_MULTI_READ)
#define _CYAPA_H

#include <linux/tracepoint.h>

struct cyapa_reg_data;

TRACE_EVENT(cyapa_input_irq_begin,
	TP_PROTO(int irq),
	TP_ARGS(irq),
	TP_STRUCT__entry(
		__field(int, irq)
	),
	TP_fast_assign(
		__entry->irq = irq;
	),
	TP_printk("irq=%d", __entry->irq)
)

TRACE_EVENT(cyapa_input_irq_end,
	TP_PROTO(int irq, u8 device_status, u8 finger_btn),
	TP_ARGS(irq, device_status, finger_btn),
	TP_STRUCT__entry(
		__field(int, irq)
		__field(u8, device_status)
		__field(u8, finger_btn)
	),
	TP_fast_assign(
		__entry->irq = irq;
		__entry->device_status = device_status;
		__entry->finger_btn = finger_btn;
	),
	TP_printk("irq=%d device_status=%d finger_btn=%d", __entry->irq, __entry->device_status, __entry->finger_btn)
)

TRACE_EVENT(cyapa_input_irq_reading_begin,
	TP_PROTO(int irq),
	TP_ARGS(irq),
	TP_STRUCT__entry(
		__field(int, irq)
	),
	TP_fast_assign(
		__entry->irq = irq;
	),
	TP_printk("irq=%d", __entry->irq)
)

TRACE_EVENT(cyapa_input_irq_reading_end,
	TP_PROTO(int irq),
	TP_ARGS(irq),
	TP_STRUCT__entry(
		__field(int, irq)
	),
	TP_fast_assign(
		__entry->irq = irq;
	),
	TP_printk("irq=%d", __entry->irq)
)

TRACE_EVENT(cyapa_input_irq_reporting_begin,
	TP_PROTO(int irq),
	TP_ARGS(irq),
	TP_STRUCT__entry(
		__field(int, irq)
	),
	TP_fast_assign(
		__entry->irq = irq;
	),
	TP_printk("irq=%d", __entry->irq)
)

TRACE_EVENT(cyapa_input_irq_reporting_end,
	TP_PROTO(int irq),
	TP_ARGS(irq),
	TP_STRUCT__entry(
		__field(int, irq)
	),
	TP_fast_assign(
		__entry->irq = irq;
	),
	TP_printk("irq=%d", __entry->irq)
)

#endif /* _CYAPA_H */

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .
#include <trace/define_trace.h>
