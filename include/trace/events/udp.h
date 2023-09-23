/* SPDX-License-Identifier: GPL-2.0 */
#undef TRACE_SYSTEM
#define TRACE_SYSTEM udp

#if !defined(_TRACE_UDP_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_UDP_H

#include <linux/udp.h>
#include <linux/tracepoint.h>

TRACE_EVENT(udp_fail_queue_rcv_skb,

	TP_PROTO(int rc, struct sock *sk),

	TP_ARGS(rc, sk),

	TP_STRUCT__entry(
		__field(int, rc)
		__field(__u16, lport)
	),

	TP_fast_assign(
		__entry->rc = rc;
		__entry->lport = inet_sk(sk)->inet_num;
	),

	TP_printk("rc=%d port=%hu", __entry->rc, __entry->lport)
);

TRACE_EVENT(udp_queue_rcv_one_skb_lost_packets,

	TP_PROTO(uint16_t oldseq, uint16_t seq, uint16_t packets_lost),

	TP_ARGS(oldseq, seq, packets_lost),

	TP_STRUCT__entry(
		__field(uint16_t, oldseq)
		__field(uint16_t, seq)
		__field(uint16_t, packets_lost)
	),

	TP_fast_assign(
		__entry->oldseq=oldseq;
		__entry->seq=seq;
		__entry->packets_lost=packets_lost;
	),
	TP_printk("LOST PACKETS oldseq=%d seq=%d packets_lost=%d", __entry->oldseq, __entry->seq, __entry->packets_lost)
);

#endif /* _TRACE_UDP_H */

/* This part must be outside protection */
#include <trace/define_trace.h>
