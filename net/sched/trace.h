#undef TRACE_SYSTEM
#define TRACE_SYSTEM sch_arl

#if !defined(_SCH_ARL_TRACE_H) || defined(TRACE_HEADER_MULTI_READ)
#define _SCH_ARL_TRACE_H

#include <linux/errno.h>
#include <linux/ip.h>
//#include <linux/if_vlan.h>
#include <linux/netdevice.h>

#include <linux/average.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/skbuff.h>
#include <linux/tcp.h>
#include <linux/types.h>
#include <linux/tracepoint.h>
#include <linux/win_minmax.h>
#include <linux/average.h>
#include <net/netlink.h>
#include <net/netfilter/nf_conntrack.h>
#include <net/netfilter/nf_conntrack_tuple.h>
#include <net/pkt_sched.h>
#include <net/sch_generic.h>
#include <net/tcp.h>

#include "sch_arl.h"

TRACE_EVENT(arl_dequeue,
	    TP_PROTO(struct Qdisc *sch, struct sk_buff *skb, s64 toks),

	TP_ARGS(sch, skb, toks),

	TP_STRUCT__entry(
		__field(void *, skb)
		__field(s32, state)
		__field(s64, tokens)
		__field(u32, cur_min_hrtt)
		__field(u32, rate)
		__field(u32, last_bw_est)
		__field(u32, bw_est)
		__field(u32, max_bw)
		__field(u64, bytes_sent)
		__field(s64, cur_toks)
		__field(s64, t_c)
		__field(u32, pkt_len)
		__field(u64, pkt_us)
		__field(u32, buffer)
		__field(u32, mode)
		__field(u32, backlog)
		__field(u32, backlog_p)
		__field(u32, backlog_t)
	),

	TP_fast_assign(
		struct arl_sched_data *q = qdisc_priv(sch);
		__entry->skb = skb;
		__entry->state = q->vars.state;
		__entry->tokens = div_u64(q->vars.tokens, 1000);
		__entry->cur_min_hrtt = minmax_get(&q->vars.st_min_hrtt);
		__entry->last_bw_est = q->vars.last_bw_est * 8;
		__entry->bw_est = q->vars.bw_est * 8;
		__entry->max_bw = minmax_get(&q->vars.max_bw) * 8;
		__entry->rate = div_u64(q->vars.rate.rate_bytes_ps *8, 1000);
		__entry->bytes_sent = q->vars.bw_est_bytes_sent;
		__entry->t_c = div_u64((ktime_get_ns() - q->vars.ts), 1000);
		__entry->cur_toks = div_s64(toks, 1000);
		__entry->buffer = q->vars.buffer;
		__entry->mode = q->params.mode;
		__entry->backlog = q->qdisc->qstats.backlog;
		__entry->backlog_p = sch->q.qlen;
		__entry->backlog_t = div_u64(psched_l2t_ns(&q->vars.rate, q->qdisc->qstats.backlog), 1000);
		if (skb) {
		__entry->pkt_len = qdisc_pkt_len(skb);
		__entry->pkt_us= div_u64(psched_l2t_ns(&q->vars.rate, __entry->pkt_len), 1000);
		}
	),

	TP_printk("state: %d, bw(est:last:lt) %u/%u/%u, rate(Kbps): %u, lat: %u tokens: %lld: %lld bytes: %llu ts: %llu len:%u, ptk_us:%llu, buffer:%u igs:%d "
			"backlog %uB, %u pkt %u us\n",
			__entry->state,
			__entry->bw_est,
			__entry->last_bw_est,
			__entry->max_bw,
			__entry->rate,
			__entry->cur_min_hrtt,
			__entry->cur_toks, __entry->tokens,
			__entry->bytes_sent,
			__entry->t_c,
			__entry->pkt_len,
			__entry->pkt_us,
			__entry->buffer,
			__entry->mode,
			__entry->backlog,
			__entry->backlog_p,
			__entry->backlog_t)
);

TRACE_EVENT(arl_update_state,
	    TP_PROTO(struct Qdisc *sch, int state, int phase, u64 old_rate),

	TP_ARGS(sch, state, phase, old_rate),

	TP_STRUCT__entry(
		__field(u32, state)
		__field(u32, phase)
		__field(u32, old_rate)
		__field(u32, new_state)
		__field(u32, new_phase)
		__field(u32, new_rate)
		__field(s32, rate_delta)
		__field(u32, rate_mult)
		__field(u32, rate_shift)
		__field(u32, st_min_hrtt)
		__field(u32, min_hrtt)
		__field(u32, lt_min_hrtt)
		__field(u32, last_min_hrtt)
		__field(u32, bw_est)
		__field(u32, last_bw_est)
		__field(u32, bw_avg)
		__field(u32, max_bw)
		__field(s32, trend)
		__field(s32, qlen)
		__field(u32, dur)
		__field(u32, cycle_cnt)
		__field(u32, reason)
		__field(u32, mode)
		__field(u32, lat_updated)
		__field(u32, lat_updated2)
		__field(u32, base_rate)
		__field(u32, backlog)
		__field(u32, is_throttling)
		__field(u32, qtime)
		__field(u32, drop_cnt)
	),

	TP_fast_assign(
		struct arl_sched_data *q = qdisc_priv(sch);

		__entry->state = state;
		__entry->phase = phase;

		__entry->new_state = q->vars.state;
		__entry->new_phase = q->vars.phase;
		__entry->old_rate = div_u64(old_rate * 8, 1000);
		__entry->new_rate = div_u64(q->vars.rate.rate_bytes_ps * 8, 1000);
		__entry->rate_delta = q->vars.rate_delta * 8;

		__entry->rate_mult = q->vars.rate.mult;
		__entry->rate_shift = q->vars.rate.shift;
		__entry->st_min_hrtt = minmax_get(&q->vars.st_min_hrtt);
		__entry->min_hrtt = minmax_get(&q->vars.min_hrtt);
		__entry->lt_min_hrtt = minmax_get(&q->vars.lt_min_hrtt);
		__entry->last_min_hrtt = q->vars.last_min_hrtt;

		__entry->bw_est = q->vars.bw_est * 8;
		__entry->bw_avg = ewma_read(&q->vars.bw_avg) * 8;
		__entry->last_bw_est = q->vars.last_bw_est * 8;
		__entry->max_bw = minmax_get(&q->vars.max_bw) * 8;

		__entry->trend = q->vars.latency_trend;
		__entry->qlen = qdisc_qlen(q->qdisc);
		__entry->dur = q->vars.phase_dur;
		//__entry->ct_cnt = atomic_read(&init_net.ct.count);
		__entry->cycle_cnt = q->vars.cycle_cnt;
		__entry->mode = q->params.mode;
		__entry->lat_updated = !time_after(jiffies, q->vars.last_latency_upd_t + msecs_to_jiffies(q->vars.phase_dur * ARL_CYCLE_LEN *2));
		__entry->lat_updated2 = !time_after(jiffies, q->vars.last_latency_upd_t + msecs_to_jiffies(q->vars.phase_dur));
		__entry->base_rate = q->vars.base_rate * 8;
		__entry->drop_cnt = sch->qstats.drops;
		if (q->qdisc) {
			__entry->backlog = q->qdisc->qstats.backlog;
			__entry->qtime = psched_l2t_ns(&q->vars.rate, q->qdisc->qstats.backlog);
			__entry->is_throttling = arl_is_throttling(q);
		}
	),

	TP_printk("state: %d:%d -> %d:%d  rate:%u -> %u delta:%d bw(est|lst|max): %u:%u:%u rtt: %u:%u:%u trend:%d qlen:%d dur:%u cyc_cnt:%d bw_a:%u l_hrtt:%u igs:%d"
	" lat_updated: %d:%d base rate: %u backlog: %u throttling: %u qtime: %u drop: %u\n",
			__entry->state,
			__entry->phase,
			__entry->new_state,
			__entry->new_phase,
			__entry->old_rate,
			__entry->new_rate,
			__entry->rate_delta,
			__entry->bw_est,
			__entry->last_bw_est,
			__entry->max_bw,
			__entry->st_min_hrtt,
			__entry->min_hrtt,
			__entry->lt_min_hrtt,
			__entry->trend,
			__entry->qlen,
			__entry->dur,
			__entry->cycle_cnt,
			__entry->bw_avg,
			__entry->last_min_hrtt,
			__entry->mode,
			__entry->lat_updated,
			__entry->lat_updated2,
			__entry->base_rate,
			__entry->backlog,
			__entry->is_throttling,
			__entry->qtime,
			__entry->drop_cnt
			)
);

TRACE_EVENT(arl_get_rtt_from_sk,
	TP_PROTO(struct Qdisc *sch, struct inet_sock *sk, u32 rtt),
	TP_ARGS(sch, sk, rtt),

	TP_STRUCT__entry(
		__field(u32, dport)
		__field(u32, sport)
		__field(u32, hrtt)
		__field(u32, dev_ifindex)
		__field(u32, rx_dst_ifindex)
		__field(u32, mode)
		__field(void *, sk)
	),
	TP_fast_assign(
		struct arl_sched_data *q = qdisc_priv(sch);
		__entry->dport = sk->inet_dport;
		__entry->sport = sk->inet_sport;
		__entry->hrtt = rtt;
		__entry->sk = sk;
		__entry->rx_dst_ifindex = sk->rx_dst_ifindex;
		__entry->dev_ifindex = qdisc_dev(sch)->ifindex;
		__entry->mode = q->params.mode;
	),

	TP_printk("sk=%p rtt=%d dev_index=%d rx_dst_index=%d dport=%d sport=%d igs=%d\n",
		__entry->sk,
		__entry->hrtt,
		__entry->dev_ifindex, __entry->rx_dst_ifindex,
		__entry->dport, __entry->sport, __entry->mode)
);

TRACE_EVENT(arl_latency_sample_egress,
	    TP_PROTO(struct sk_buff *skb,
			struct tcp_latency_sample *tcp_lat,
			struct  tcphdr *tcph,
			struct	nf_conntrack_tuple *tuple),

	TP_ARGS(skb, tcp_lat, tcph, tuple),

	TP_STRUCT__entry(
		__field(void *, skb)
		__field(void *, ct_tcp)
		__field(u32, seq)
		__field(u32, last_hrtt)
		__field(u32, dest)
		__field(u32, source)
		__field(s64, send_ts)
		__field(u32, state)
		__field(u32, skb_len)
		__field(bool, ipv6)
		__field(bool, local_sk)
		__array(char, str, 200)
	),

	TP_fast_assign(
		__entry->skb = skb;
		__entry->ipv6 = (htons(ETH_P_IPV6) == skb->protocol) ? 1: 0;
		__entry->ct_tcp = tcp_lat;
		__entry->seq = ntohl(tcph->seq);;
		__entry->source = ntohs(tcph->source);
		__entry->dest = ntohs(tcph->dest);
		__entry->last_hrtt = tcp_lat->last_hrtt;
		__entry->send_ts = tcp_lat->send_ts;
		__entry->state = atomic_read(&tcp_lat->sampling_state);
		__entry->local_sk = (skb->sk) ? 1: 0;
		__entry->skb_len = skb->len;
		if (!__entry->ipv6) {
			sprintf(__entry->str, " s: %pI4:%u, d: %pI4:%u ",
				&tuple->src.u3.ip, (unsigned int)ntohs(tuple->src.u.all),
				&tuple->dst.u3.ip, (unsigned int)ntohs(tuple->dst.u.all));
		} else {
			sprintf(__entry->str, " v6s: %pI6:%u, d: %pI6:%u ",
			    &tuple->src.u3.in6, (unsigned int)ntohs(tuple->src.u.all),
			    &tuple->dst.u3.in6, (unsigned int)ntohs(tuple->dst.u.all));
		}
	),

	TP_printk("skb=%p, ct_tcp=%p, last_hrtt=%d, seq=%x, ts=%lld L=%d, state=%d skb_len=%d %s\n",
		__entry->skb, __entry->ct_tcp,
		__entry->last_hrtt, __entry->seq, __entry->send_ts,
		__entry->local_sk, __entry->state, __entry->skb_len, __entry->str)
);

TRACE_EVENT(arl_latency_sample_ingress,
	    TP_PROTO(struct sk_buff *skb,
			struct tcp_latency_sample *tcp_lat,
			struct  tcphdr *tcph),

	TP_ARGS(skb, tcp_lat, tcph),

	TP_STRUCT__entry(
		__field(void *, skb)
		__field(void *, ct_tcp)
		__field(u32, ack_seq)
		__field(u32, last_seq)
		__field(u32, dest)
		__field(u32, source)
		__field(u32, hrtt)
		__field(u32, state)
		__field(s64, send_ts)
		__field(int, error)
	),
	TP_fast_assign(
		__entry->skb = skb;
		__entry->ct_tcp = tcp_lat;
		__entry->ack_seq = ntohl(tcph->ack_seq);;
		__entry->last_seq = tcp_lat->last_seq;
		__entry->source = ntohs(tcph->source);
		__entry->dest = ntohs(tcph->dest);
		__entry->state = atomic_read(&tcp_lat->sampling_state);
		__entry->hrtt = tcp_lat->last_hrtt;
		__entry->send_ts = tcp_lat->send_ts;
		__entry->error = ((__entry->state == ARL_SAMPLE_STATE_DONE) && (__entry->last_seq + 0x100000) < __entry->ack_seq) ? 1:0;
	),

	TP_printk("skb=%p ct_tcp=%p state=%u last_hrtt=%d seq(ack/send)=%x/%x send_ts=%lld err=%d dport=%d sport=%d\n",
		__entry->skb, __entry->ct_tcp, __entry->state,
		__entry->hrtt, __entry->ack_seq, __entry->last_seq,
		__entry->send_ts, __entry->error,
		__entry->dest, __entry->source)
);

#endif /*  _SCH_ARL_TRACE_H */

/* we don't want to use include/trace/events */
#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .
#undef TRACE_INCLUDE_FILE
#define TRACE_INCLUDE_FILE trace

/* This part must be outside protection */
#include <trace/define_trace.h>
