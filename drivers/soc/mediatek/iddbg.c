// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2021 MediaTek Inc.
 */

#define pr_fmt(fmt) "[iddbg] " fmt

#include <linux/delay.h>
#include <linux/io.h>
#include <linux/module.h>

#include "dbg-util.h"

/*
 * iddbg smc [a0] [a1] [a2] ... [a7]
 */

#include <linux/arm-smccc.h>

static int iddbg_smc(struct seq_file *s, void *v)
{
	struct arm_smccc_res res;
	unsigned long a[8] = {0};
	char buf[128];
	int r, i, l = 0;

	r = parse_uls_from_cmd(s, a, ARRAY_SIZE(a));

	for (i = 0; i < 8; i++) {
		if (i > 0)
			l += snprintf(buf + l, sizeof(buf) - l, ", ");
		l += snprintf(buf + l, sizeof(buf) - l, "0x%lx", a[i]);
	}

	seq_printf(s, "smc(%s):\n", buf);

	arm_smccc_smc(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], &res);
	seq_printf(s, "[0x%lx, 0x%lx, 0x%lx, 0x%lx]\n",
			res.a0, res.a1, res.a2, res.a3);

	return 0;
}

/*
 * timer_cnt
 */

#include <asm/arch_timer.h>

static u32 GPT_HZ;

#define GPT_CNT_FROM_US(t)	div_s64((s64)(t) * GPT_HZ, 1000000)
#define US_FROM_GPT_CNT(n)	div_s64((s64)(n) * 1000000, GPT_HZ)

static void timer_cnt_init(void)
{
	GPT_HZ = arch_timer_get_rate();
}

static u64 timer_cnt(void)
{
	return arch_timer_read_counter();
}

static int __init iddbg_debug_postcore_init(void)
{
	timer_cnt_init();

	return 0;
}
postcore_initcall(iddbg_debug_postcore_init);

/*
 * sleep_ns
 */

#include <linux/hrtimer.h>

/* LINUX_VERSION_CODE / KERNEL_VERSION are not able to use, so you need to set
 * HRTIMER_VER for different prototype hrtimer_nanosleep().
 * 1: <= 4.12 (such as 4.9, 4,4, ...)
 * 2: >= 4.13 (such as 4.14, 4.19, ...)
 * 3: >= 5.10
 */
#define HRTIMER_VER	3

static void sleep_ns(long ns)
{
#if HRTIMER_VER == 1
	struct timespec rqtp = {0};

	rqtp.tv_nsec = ns;
	hrtimer_nanosleep(&rqtp, NULL, HRTIMER_MODE_REL, CLOCK_MONOTONIC);
#elif HRTIMER_VER == 2
	struct timespec64 rqtp = {0};

	rqtp.tv_nsec = ns;
	hrtimer_nanosleep(&rqtp, HRTIMER_MODE_REL, CLOCK_MONOTONIC);
#else
	ktime_t rqtp;

	rqtp = ns;
	hrtimer_nanosleep(rqtp, HRTIMER_MODE_REL, CLOCK_MONOTONIC);
#endif
}

/*
 * iddbg pmf
 */

/* defines from ATF */
#define PMF_SVC_ID_SHIFT				10
#define PMF_SMC_GET_TIMESTAMP_32			(0x82000010)
#define PMF_RT_INSTR_SVC_ID				1
#define PMF_MTK_INSTR_SVC_ID				0x10
#define RT_INSTR_ENTER_PSCI				(0)
#define RT_INSTR_EXIT_PSCI				(1)
#define RT_INSTR_ENTER_HW_LOW_PWR			(2)
#define RT_INSTR_EXIT_HW_LOW_PWR			(3)
#define RT_INSTR_ENTER_CFLUSH				(4)
#define RT_INSTR_EXIT_CFLUSH				(5)
#define RT_INSTR_TOTAL_IDS				(6)
#define MTK_INSTR_ENTER_PD_SUSPEND			0
#define MTK_INSTR_EXIT_PD_SUSPEND			1
#define MTK_INSTR_ENTER_PD_SUSPEND_FINISH		2
#define MTK_INSTR_EXIT_PD_SUSPEND_FINISH		3
#define MTK_INSTR_ENTER_PD_ON				4
#define MTK_INSTR_EXIT_PD_ON				5
#define MTK_INSTR_ENTER_PD_ON_FINISH			6
#define MTK_INSTR_EXIT_PD_ON_FINISH			7
#define MTK_INSTR_ENTER_PD_OFF				8
#define MTK_INSTR_EXIT_PD_OFF				9
#define MTK_INSTR_PD_SUSPEND_1				10
#define MTK_INSTR_PD_SUSPEND_2				11
#define MTK_INSTR_PD_SUSPEND_3				12
#define MTK_INSTR_PD_SUSPEND_FINISH_1			13
#define MTK_INSTR_PD_SUSPEND_FINISH_2			14
#define MTK_INSTR_PD_SUSPEND_FINISH_3			15
#define MTK_INSTR_TOTAL_IDS				16

static const char * const rt_name[] = {
	"RT_INSTR_ENTER_PSCI",
	"RT_INSTR_EXIT_PSCI",
	"RT_INSTR_ENTER_HW_LOW_PWR",
	"RT_INSTR_EXIT_HW_LOW_PWR",
	"RT_INSTR_ENTER_CFLUSH",
	"RT_INSTR_EXIT_CFLUSH",
};

static const char * const mtk_name[] = {
	"MTK_INSTR_ENTER_PD_SUSPEND",
	"MTK_INSTR_EXIT_PD_SUSPEND",
	"MTK_INSTR_ENTER_PD_SUSPEND_FINISH",
	"MTK_INSTR_EXIT_PD_SUSPEND_FINISH",
	"MTK_INSTR_ENTER_PD_ON",
	"MTK_INSTR_EXIT_PD_ON",
	"MTK_INSTR_ENTER_PD_ON_FINISH",
	"MTK_INSTR_EXIT_PD_ON_FINISH",
	"MTK_INSTR_ENTER_PD_OFF",
	"MTK_INSTR_EXIT_PD_OFF",
	"MTK_INSTR_PD_SUSPEND_1",
	"MTK_INSTR_PD_SUSPEND_2",
	"MTK_INSTR_PD_SUSPEND_3",
	"MTK_INSTR_PD_SUSPEND_FINISH_1",
	"MTK_INSTR_PD_SUSPEND_FINISH_2",
	"MTK_INSTR_PD_SUSPEND_FINISH_3",
};

#define PMF_TS_INVALID		((u64)-1)

static u64 pmf_smc_get_timestamp(u32 svc_id, u32 tid, int cpu)
{
	struct arm_smccc_res res;
	u32 stid = (svc_id << PMF_SVC_ID_SHIFT) | tid;
	u32 mpidr = ((cpu >> 2) << 8) | (cpu & 0x3);

	arm_smccc_smc(PMF_SMC_GET_TIMESTAMP_32, stid, mpidr,
			0, 0, 0, 0, 0, &res);

	if (res.a0 == 0)
		return ((u64)res.a2 << 32) | res.a1;
	else
		return PMF_TS_INVALID; /* error */
}

struct pmf_svc_ts {
	u64 rt_instr_svc[RT_INSTR_TOTAL_IDS];
	u64 mtk_instr_svc[MTK_INSTR_TOTAL_IDS];
};

static u32 get_all_pmf_smc_ts_flags;
	/* [0]: disable PMF_RT_INSTR ; [1]: disable PMF_MTK_INSTR */

static void get_all_pmf_smc_ts(int cpu, struct pmf_svc_ts *ts)
{
	u32 f = get_all_pmf_smc_ts_flags;
	u32 tid;

	for (tid = 0; tid < RT_INSTR_TOTAL_IDS; tid++) {
		ts->rt_instr_svc[tid] = (f & BIT(0)) ? PMF_TS_INVALID :
			pmf_smc_get_timestamp(PMF_RT_INSTR_SVC_ID, tid, cpu);

		if (ts->rt_instr_svc[tid] == PMF_TS_INVALID)
			get_all_pmf_smc_ts_flags |= BIT(0);
	}

	for (tid = 0; tid < PMF_MTK_INSTR_SVC_ID; tid++) {
		ts->mtk_instr_svc[tid] = (f & BIT(1)) ? PMF_TS_INVALID :
			pmf_smc_get_timestamp(PMF_MTK_INSTR_SVC_ID, tid, cpu);

		if (ts->mtk_instr_svc[tid] == PMF_TS_INVALID)
			get_all_pmf_smc_ts_flags |= BIT(1);
	}
}

enum {
	ARCH_CPU_IDLE_ENTER,
	ARCH_CPU_IDLE_EXIT,
	TASK_SLEEP_ENTER,
	TASK_SLEEP_EXIT,
	KTS_END,
};

struct pmf_ts {
	u64 ts[8];
} __aligned(64);

static DEFINE_PER_CPU(struct pmf_ts, pmf_ts);

static const char * const kts_name[] = {
	"ARCH_CPU_IDLE_ENTER",
	"ARCH_CPU_IDLE_EXIT",
	"TASK_SLEEP_ENTER",
	"TASK_SLEEP_EXIT",
};

struct idle_ts_stat {
	u64 hw_low_pwr_tk;
	u64 cflush_tk;
	u64 arch_cpu_idle_enter_tk;	/* hw_low_pwr_cnt */
	u64 arch_cpu_idle_exit_tk;	/* hw_low_pwr_cnt */
	u64 atf_enter_tk;		/* hw_low_pwr_cnt */
	u64 atf_exit_tk;		/* hw_low_pwr_cnt */
	u64 task_sleep_enter_tk;
	u64 task_sleep_exit_tk;
	u32 hw_low_pwr_cnt;
	u32 cflush_cnt;
	u32 task_sleep_cnt;
};

static DEFINE_PER_CPU(struct idle_ts_stat, idle_ts_stat);

static void stat_idle_ts(const struct pmf_ts *kts,
		const struct pmf_svc_ts *svcts, struct idle_ts_stat *st)
{
	const u64 *k = kts->ts;
	const u64 *r = svcts->rt_instr_svc;
	u64 b, e;

	if (k[ARCH_CPU_IDLE_ENTER] >= r[RT_INSTR_EXIT_HW_LOW_PWR] ||
			r[RT_INSTR_EXIT_HW_LOW_PWR] == PMF_TS_INVALID)
		return;		/* previous idle is not hw_low_pwr */

	b = r[RT_INSTR_ENTER_HW_LOW_PWR];
	e = r[RT_INSTR_EXIT_HW_LOW_PWR];
	st->hw_low_pwr_tk += e - b;
	st->hw_low_pwr_cnt++;

	b = k[ARCH_CPU_IDLE_ENTER];
	e = r[RT_INSTR_ENTER_HW_LOW_PWR];
	if (b && e)
		st->arch_cpu_idle_enter_tk += e - b;

	b = r[RT_INSTR_EXIT_HW_LOW_PWR];
	e = k[ARCH_CPU_IDLE_EXIT];
	if (b && e)
		st->arch_cpu_idle_exit_tk += e - b;

	b = r[RT_INSTR_ENTER_PSCI];
	e = r[RT_INSTR_ENTER_HW_LOW_PWR];
	st->atf_enter_tk += e - b;

	b = r[RT_INSTR_EXIT_HW_LOW_PWR];
	e = r[RT_INSTR_EXIT_PSCI];
	st->atf_exit_tk += e - b;

	b = r[RT_INSTR_ENTER_CFLUSH];
	e = r[RT_INSTR_EXIT_CFLUSH];
	st->cflush_tk += e - b;
	st->cflush_cnt++;

	if (k[TASK_SLEEP_ENTER] >= r[RT_INSTR_ENTER_HW_LOW_PWR])
		return;		/* no hw_low_pwr after sleep() */

	if (k[TASK_SLEEP_EXIT] <= r[RT_INSTR_ENTER_HW_LOW_PWR])
		return;		/* task_sleep was end */

	b = k[TASK_SLEEP_ENTER];
	e = r[RT_INSTR_ENTER_HW_LOW_PWR];
	st->task_sleep_enter_tk += e - b;
	st->task_sleep_cnt++;

	b = r[RT_INSTR_EXIT_HW_LOW_PWR];
	e = k[TASK_SLEEP_EXIT];
	st->task_sleep_exit_tk += e - b;
}

void pmf_capture_timestamp(int tid)
{
	struct pmf_ts *t = get_cpu_ptr(&pmf_ts);

	t->ts[tid] = timer_cnt();

	put_cpu_ptr(&pmf_ts);
}

static bool pmf_en;
static bool pmf_smc_ts_en = true;

static void handle_pmf_stat(void)
{
	if (pmf_en) {
		struct pmf_svc_ts svcts;
		int cpu = smp_processor_id();
		struct pmf_ts *kts = get_cpu_ptr(&pmf_ts);
		struct idle_ts_stat *st = get_cpu_ptr(&idle_ts_stat);

		if (pmf_smc_ts_en)
			get_all_pmf_smc_ts(cpu, &svcts);

		stat_idle_ts(kts, &svcts, st);

		put_cpu_ptr(&idle_ts_stat);
		put_cpu_ptr(&pmf_ts);
	}
}

static int iddbg_pmf(struct seq_file *s, void *v)
{
	static struct idle_ts_stat sst;
	static struct pmf_ts skts;
	static struct pmf_svc_ts ssvcts;

	struct dbg *dd = dbg_from_seq_file(s);
	struct pmf_svc_ts *svcts = &ssvcts;
	int cpu = smp_processor_id();
	u32 tid;
	long val, slp_us = 0;

	if (parse_ls_from_cmd(s, &val, 1) == 1)
		slp_us = val;

	if (dd->show_cnt == 0) {
		struct pmf_ts *kts;
		struct idle_ts_stat *st;

		if (slp_us > 0) {
			pmf_en = false;
			pmf_capture_timestamp(TASK_SLEEP_ENTER);

			sleep_ns(slp_us * 1000);

			pmf_capture_timestamp(TASK_SLEEP_EXIT);
			pmf_en = true;

			cpu = smp_processor_id();

			kts = get_cpu_ptr(&pmf_ts);
			st = get_cpu_ptr(&idle_ts_stat);

			get_all_pmf_smc_ts(cpu, svcts);

			/* reset for last idle statistics */
			memset(st, 0, sizeof(*st));
			stat_idle_ts(kts, svcts, st);

			memcpy(&sst, st, sizeof(sst));
			memcpy(&skts, kts, sizeof(skts));

			/* reset again for further idle statistics */
			memset(st, 0, sizeof(*st));

			put_cpu_ptr(&pmf_ts);
			put_cpu_ptr(&idle_ts_stat);
		} else {
			if (slp_us == 0)
				pmf_en = true;
			else /* slp_us < 0 */
				pmf_en = false;

			kts = get_cpu_ptr(&pmf_ts);
			st = get_cpu_ptr(&idle_ts_stat);

			get_all_pmf_smc_ts(cpu, svcts);

			memcpy(&sst, st, sizeof(sst));
			memcpy(&skts, kts, sizeof(skts));

			put_cpu_ptr(&pmf_ts);
			put_cpu_ptr(&idle_ts_stat);
		}
	}

	seq_printf(s, "cpu: %d\n", cpu);

	for (tid = 0; tid < KTS_END; tid++)
		seq_printf(s, "%-34s: %lld\n",
				kts_name[tid], skts.ts[tid]);

	for (tid = 0; tid < RT_INSTR_TOTAL_IDS; tid++)
		seq_printf(s, "%-34s: %lld\n",
				rt_name[tid], svcts->rt_instr_svc[tid]);

	for (tid = 0; tid < PMF_MTK_INSTR_SVC_ID; tid++)
		seq_printf(s, "%-34s: %lld\n",
				mtk_name[tid], svcts->mtk_instr_svc[tid]);

	#define PR_TK_AVG(name, tk, cnt) \
		seq_printf(s, "%-34s: %llu us (%u)\n", name, \
			(cnt) ? div_s64((tk), (cnt) * 13) : 0, cnt)

	PR_TK_AVG("sleep_enter", sst.task_sleep_enter_tk, sst.task_sleep_cnt);
	PR_TK_AVG("sleep_exit", sst.task_sleep_exit_tk, sst.task_sleep_cnt);
	PR_TK_AVG("arch_cpu_idle_enter",
		sst.arch_cpu_idle_enter_tk, sst.hw_low_pwr_cnt);
	PR_TK_AVG("arch_cpu_idle_exit",
		sst.arch_cpu_idle_exit_tk, sst.hw_low_pwr_cnt);
	PR_TK_AVG("atf_enter", sst.atf_enter_tk, sst.hw_low_pwr_cnt);
	PR_TK_AVG("atf_exit", sst.atf_exit_tk, sst.hw_low_pwr_cnt);
	PR_TK_AVG("cflush", sst.cflush_tk, sst.cflush_cnt);
	PR_TK_AVG("hw_low_pwr", sst.hw_low_pwr_tk, sst.hw_low_pwr_cnt);

	return 0;
}

/*
 * iddbg enable / force [idle_state] [cpu_mask]
 */

#include <linux/cpuidle.h>
#include <linux/cpu.h>
#include <linux/topology.h>

static int idle_index_from_name(const char *name)
{
	struct cpuidle_driver *drv = cpuidle_get_driver();
	int i;

	if (!drv)
		return -1;

	for (i = 0; i < drv->state_count; i++) {
		if (strcmp(drv->states[i].name, name) == 0)
			return i;
	}

	return -1;
}

/*
 * 1: Apply enable_mask (0 for every idle states by default) at boot.
 * 0: Apply enable_mask at the first time iddbg enable_mask setting
 */
#define APPLY_ENABLE_MASK_AT_BOOT	1

static u32 enable_mask[CPUIDLE_STATE_MAX];
static u32 force_mask[CPUIDLE_STATE_MAX];
static u64 enable_mask_updated = APPLY_ENABLE_MASK_AT_BOOT;
static DEFINE_SPINLOCK(enable_mask_lock);

#if defined(CONFIG_64BIT)
	#define USE_ARCH_CPU_IDLE	1
#else
	#define USE_ARCH_CPU_IDLE	0
#endif

/* cpuidle_use_deepest_state() was not supported in ver <= 4.9. So
 * 'iddbg force' can only be done in cpuidle.c.
 * Enable CPUIDLE_INTRUSION and invoke iddbg_index() from
 * cpuidle_enter_state().
 *
 * In drivers/cpuidle/cpuidle.c: cpuidle_enter_state():
 *
 * +       index = iddbg_index(dev, drv, index);
 * +       target_state = &drv->states[index];
 * +       broadcast = !!(target_state->flags & CPUIDLE_FLAG_TIMER_STOP);
 *
 * CPUIDLE_INTRUSION:
 * 0: >= 4.10 (such as 4.14, 4,19, ...)
 * 1: <= 4.9 (such as 4.9, 4.4, ...)
 */
#define CPUIDLE_INTRUSION		0

#if CPUIDLE_INTRUSION

void handle_pcpu_enable_mask(void)
{
	/* do nothing */
}

int iddbg_index(struct cpuidle_device *dev, struct cpuidle_driver *drv,
			int index)
{
	int i;
	u32 cm = BIT(dev->cpu);

	if (enable_mask_updated == 0)
		return index;

	while (index > 0 && !(cm & enable_mask[index]))
		index--;

	for (i = 0; i < drv->state_count; i++)
		if (cm & force_mask[i])
			index = i;

	return index;
}

#else /* !CPUIDLE_INTRUSION */

static DEFINE_PER_CPU(u64, idle_state_updated);

int iddbg_index(struct cpuidle_device *dev, struct cpuidle_driver *drv,
			int index)
{
	return index;
}

static void handle_pcpu_enable_mask(void)
{
	u64 *isu = get_cpu_ptr(&idle_state_updated);

	if (*isu < enable_mask_updated) {
		struct cpuidle_device *idev = cpuidle_get_device();
		struct cpuidle_driver *idrv = cpuidle_get_driver();

		if (idev && idrv) {
			int state_count = idrv->state_count;
			struct cpuidle_state_usage *su = idev->states_usage;
			u32 cpu_mask = BIT(smp_processor_id());
			int force_dpst = 0;
			unsigned long l;
			int i;

			spin_lock_irqsave(&enable_mask_lock, l);

			for (i = 0; i < state_count; i++) {
				if (enable_mask[i] & cpu_mask)
					su[i].disable = 0;
				else
					su[i].disable = 1;

				if (force_mask[i] & cpu_mask)
					force_dpst = i;
			}

			cpuidle_use_deepest_state((force_dpst > 0));

			if (force_dpst)
				for (i = 0; i < state_count; i++)
					su[i].disable = (i != force_dpst);

			spin_unlock_irqrestore(&enable_mask_lock, l);

			*isu = timer_cnt();	/* update timestamp */
		}
	}

	put_cpu_ptr(&idle_state_updated);
}

#endif /* !CPUIDLE_INTRUSION */

static int iddbg_show_enable_mask(struct seq_file *s, void *v)
{
	struct cpuidle_driver *drv = cpuidle_get_driver();
	int i;

	if (!drv)
		return 0;

	for (i = 0; i < drv->state_count; i++) {
		seq_printf(s, "%d: %-12s: %02x %02x\n", i, drv->states[i].name,
			enable_mask[i], force_mask[i]);
	}

	return 0;
}

static int enable_mask_set_by_idx(u32 idx, u32 mask, bool force)
{
	unsigned long l;

	spin_lock_irqsave(&enable_mask_lock, l);

	if (force)
		force_mask[idx] = mask;
	else
		enable_mask[idx] = mask;

	enable_mask_updated = timer_cnt();	/* update timestamp */

	spin_unlock_irqrestore(&enable_mask_lock, l);

	return 0;
}

static int enable_mask_set_by_name(const char *name, u32 mask, bool force)
{
	int idx = idle_index_from_name(name);

	if (idx < 0)
		return -1;

	return enable_mask_set_by_idx(idx, mask, force);
}

static int iddbg_enable_mask_common(struct seq_file *s, bool force)
{
	struct dbg *dd = dbg_from_seq_file(s);
	char name[sizeof(dd->cmd)];
	unsigned long mask;
	unsigned long u[2];
	u32 present_mask = cpumask_bits(cpu_present_mask)[0];
	int r1, r2;

	r1 = parse_uls_from_cmd(s, u, ARRAY_SIZE(u));
	r2 = parse_str_ul_from_cmd(s, name, &mask);

	if (r1 == 2)
		enable_mask_set_by_idx(u[0], u[1], force);
	else if (r2 == 2)
		enable_mask_set_by_name(name, mask, force);
	else if (r1 == 1)
		enable_mask_set_by_idx(u[0], present_mask, force);
	else if (r2 == 1)
		enable_mask_set_by_name(name, present_mask, force);

	return iddbg_show_enable_mask(s, NULL);
}

static int iddbg_enable(struct seq_file *s, void *v)
{
	return iddbg_enable_mask_common(s, false);
}

static int iddbg_force(struct seq_file *s, void *v)
{
	return iddbg_enable_mask_common(s, true);
}

/*
 * iddbg cpu_up_en / cpu_down_en [cpu_mask]
 */

static u32 cpu_up_en_mask = 0xff;
static u32 cpu_down_en_mask = 0xff;

static int iddbg_cpu_up_cb(unsigned int cpu)
{
	if ((BIT(cpu) & cpu_up_en_mask) == 0) {
		pr_notice("%s():%d: cpu: %u, cpu_up_en_mask: 0x%02x\n",
			__func__, __LINE__, cpu, cpu_up_en_mask);

		return -EINVAL;
	}

	return 0;
}

static int iddbg_cpu_down_cb(unsigned int cpu)
{
	if ((BIT(cpu) & cpu_down_en_mask) == 0) {
		pr_notice("%s():%d: cpu: %u, cpu_down_en_mask: 0x%02x\n",
			__func__, __LINE__, cpu, cpu_down_en_mask);

		return -EINVAL;
	}

	return 0;
}

static int iddbg_cpu_up_en(struct seq_file *s, void *v)
{
	unsigned long u;
	u32 present_mask = cpumask_bits(cpu_present_mask)[0];

	if (parse_uls_from_cmd(s, &u, 1) == 1)
		cpu_up_en_mask = u & present_mask;

	seq_printf(s, "cpu_up_en_mask / cpu_down_en_mask: %02x / %02x\n",
		cpu_up_en_mask, cpu_down_en_mask);

	return 0;
}

static int iddbg_cpu_down_en(struct seq_file *s, void *v)
{
	unsigned long u;
	u32 present_mask = cpumask_bits(cpu_present_mask)[0];

	if (parse_uls_from_cmd(s, &u, 1) == 1)
		cpu_down_en_mask = u & present_mask;

	seq_printf(s, "cpu_up_en_mask / cpu_down_en_mask: %02x / %02x\n",
		cpu_up_en_mask, cpu_down_en_mask);

	return 0;
}

static int __init iddbg_early_init(void)
{
	return cpuhp_setup_state_nocalls(CPUHP_BP_PREPARE_DYN,
		"iddbg/cpu_updown_en", iddbg_cpu_up_cb, iddbg_cpu_down_cb);
}
early_initcall(iddbg_early_init);

/*
 * iddbg pm_qos_cpu_dma_latency [latency_req | -1]
 */

#include <linux/pm_qos.h>

static int iddbg_pm_qos_cpu_dma_latency(struct seq_file *s, void *v)
{
	static struct pm_qos_request qos_request_latency;
	static bool req_added;
	long val;
	int latency_req;

	if (parse_ls_from_cmd(s, &val, 1) == 1) {
		/* PM_QOS_DEFAULT_VALUE is -1 */
		if (val < -1 && req_added) {
			cpu_latency_qos_remove_request(&qos_request_latency);
			req_added = false;
		} else if (val >= -1) {
			if (!req_added) {
				cpu_latency_qos_add_request(
					&qos_request_latency,
					PM_QOS_DEFAULT_VALUE);
			}

			cpu_latency_qos_update_request(
				&qos_request_latency, val);
		}
	}

	latency_req = cpu_latency_qos_limit();
	seq_printf(s, "latency_req: %d\n", latency_req);

	return 0;
}

/*
 * iddbg latency_bench [slp_us]
 */

#include <linux/sort.h>

#define BENCH_LOOP		1000

static u32 latency[BENCH_LOOP];

static int u32_cmp(const void *a, const void *b)
{
	const u32 *c = a, *d = b;

	if (*c > *d)
		return 1;
	else if (*c < *d)
		return -1;

	return 0;
}

static void run_benchmark(u32 slp_us)
{
	long slp_ns = slp_us * 1000;
	u64 slp_cnt = GPT_CNT_FROM_US(slp_us);
	u64 len;
	int i;

	for (i = 0; i < BENCH_LOOP; i++) {
		u64 slp = timer_cnt();

		sleep_ns(slp_ns);

		len = timer_cnt() - slp;
		latency[i] = (len > slp_cnt) ? (len - slp_cnt) : 0;
	}
}

static void pr_benchmark_result(struct seq_file *s)
{
	u32 q1i = BENCH_LOOP / 4, q2i = BENCH_LOOP / 2, q3i = q1i + q2i;
	u32 qavg = 0;
	int i;

	for (i = 0; i < BENCH_LOOP; i++)
		seq_printf(s, "%8u", latency[i]);

	seq_puts(s, "\n");

	for (i = q1i; i <= q3i; i++)
		qavg += latency[i];
	qavg /= (q3i - q1i + 1);

	seq_printf(s, "(min, q1, q2 q3, max): (%u, %u, %u, %u, %u). avg(q1..q3): %u us\n",
		latency[0], latency[q1i], latency[q2i], latency[q3i],
		latency[BENCH_LOOP - 1], (u32)(US_FROM_GPT_CNT(qavg)));
}

static int iddbg_latency_bench(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	u32 slp_us = 1000;
	unsigned long val;

	if (parse_uls_from_cmd(s, &val, 1) == 1)
		slp_us = val;

	if (dd->show_cnt == 0) {
		run_benchmark(slp_us);
		sort(latency, BENCH_LOOP, sizeof(latency[0]), u32_cmp, NULL);
	}

	pr_benchmark_result(s);

	return 0;
}

/*
 * iddbg latency_bench2 / latency_bench3 [cpu] [slp_us] [idle_state_mask]
 */

#include <linux/kthread.h>
#include <linux/sched.h>

#define SCHED_PARAM_H	1	/* 1 for ver >= 4.11 and 0 for ver <= 4.10 */

#if SCHED_PARAM_H
#include <uapi/linux/sched/types.h>
#endif

static DECLARE_COMPLETION(benchmark2_comp);
static bool benchmark2_stop;

struct benchmark2_data {
	struct task_struct *tsk;
	u32 slp_us;
	u32 idle_state_mask;
};

static u32 cluster_off_cnt(int cluster)
{
	static void __iomem *mcdi_mbox_base;

	if (mcdi_mbox_base == NULL)
		mcdi_mbox_base = ioremap(0x10480000, PAGE_SIZE);

	return readl(mcdi_mbox_base + ((10 + cluster) << 2));
}

static bool get_my_last_idle_info(u32 *pd_suspend_afflvl,
		u32 *pd_suspend_finish_afflvl, u32 *pd_resume_from_cluster_off)
{
	struct arm_smccc_res res;

	/* MTK_SIP_PMF_TEST2 */
	arm_smccc_smc(0x82000436, 0, 0, 0, 0, 0, 0, 0, &res);

	if (res.a0 == 0) {
		*pd_suspend_afflvl = res.a1;
		*pd_suspend_finish_afflvl = res.a2;
		*pd_resume_from_cluster_off = res.a3;

		return true;
	}

	return false;
}

static bool should_skip_record(struct cpuidle_device *idev,
				u32 idle_state_mask, int state_count,
				unsigned long long *last_usage,
				int cluster, u32 last_cluster_off_cnt)
{
	int j;
	int state_match = 0;

	for (j = 0; j < state_count; j++) {
		if (last_usage[j] != idev->states_usage[j].usage) {
			if (idle_state_mask & BIT(j))
				state_match++;
			else
				return true;
		}

		/* skip mcdi-cluster w/o cluster-off if bit[31] set */
		if (j == 2 && (idle_state_mask & BIT(31)) &&
				cluster_off_cnt(cluster) ==
					last_cluster_off_cnt)
			return true;

		/*
		 * bit[30]: skip if pd_suspend_afflvl == 0
		 * bit[29]: skip if pd_suspend_finish_afflvl == 0
		 * bit[28]: skip if pd_resume_from_cluster_off == false
		 */
		if (idle_state_mask & (BIT(30) | BIT(29) | BIT(28))) {
			u32 pd_suspend_afflvl;
			u32 pd_suspend_finish_afflvl;
			u32 pd_resume_from_cluster_off;

			if (!get_my_last_idle_info(&pd_suspend_afflvl,
						&pd_suspend_finish_afflvl,
						&pd_resume_from_cluster_off))
				continue; /* MTK_SIP_PMF_TEST2 failed */

			if ((idle_state_mask & BIT(30)) &&
					pd_suspend_afflvl == 0)
				return true;

			if ((idle_state_mask & BIT(29)) &&
					pd_suspend_finish_afflvl == 0)
				return true;

			if ((idle_state_mask & BIT(28)) &&
					!pd_resume_from_cluster_off)
				return true;
		}
	}

	return (state_match == 0);
}

static int run_benchmark2(void *data)
{
	struct benchmark2_data *d = data;
	u32 slp_us = d->slp_us;
	u32 idle_state_mask = d->idle_state_mask;
	long slp_ns = slp_us * 1000;
	u64 slp_cnt = GPT_CNT_FROM_US(slp_us);
	struct cpuidle_driver *idrv = cpuidle_get_driver();
	struct cpuidle_device *idev = cpuidle_get_device();
	int state_count = idrv ? idrv->state_count : 0;
	unsigned long long last_usage[CPUIDLE_STATE_MAX];
	int cpu = smp_processor_id();
	int cluster = cpu >> 2;
	u64 len;
	int i, j;

	if (!idrv || !idev) {
		complete(&benchmark2_comp);
		return 0;
	}

	if (idle_state_mask == 0)
		idle_state_mask = GENMASK(state_count - 1, 0);

	memset(latency, 0, sizeof(latency));

	for (i = 0; i < BENCH_LOOP && !benchmark2_stop; i++) {
		u64 slp;
		u32 last_cluster_off_cnt = cluster_off_cnt(cluster);

		for (j = 0; j < state_count; j++)
			last_usage[j] = idev->states_usage[j].usage;

		slp = timer_cnt();
		sleep_ns(slp_ns);

		len = timer_cnt() - slp;
		latency[i] = (len > slp_cnt) ? (len - slp_cnt) : 0;

		/* skip this record if it doesn't back from specific state */
		if (should_skip_record(idev, idle_state_mask, state_count,
				last_usage, cluster, last_cluster_off_cnt))
			i--;
	}

	complete(&benchmark2_comp);

	return 0;
}

typedef int(*benchmark_fn)(void *);

static void do_latency_bench(benchmark_fn bfn, struct seq_file *s)
{
	u32 slp_us = 1000;
	unsigned int cpu = 0;
	u32 idle_state_mask = 0;
	struct sched_param param = { .sched_priority = MAX_RT_PRIO - 3 };
	struct benchmark2_data d;
	unsigned long a[3] = {0};
	long timeleft;
	int r;

	r = parse_uls_from_cmd(s, a, ARRAY_SIZE(a));

	if (r >= 1)
		cpu = a[0];
	if (r >= 2)
		slp_us = a[1];
	if (r >= 3)
		idle_state_mask = a[2];

	benchmark2_stop = false;
	reinit_completion(&benchmark2_comp);

	d.slp_us = slp_us;
	d.idle_state_mask = idle_state_mask;
	d.tsk = kthread_create_on_cpu(bfn, &d, cpu,
				"iddbg_latency_bench");
	sched_setscheduler_nocheck(d.tsk, SCHED_FIFO, &param);
	wake_up_process(d.tsk);

	timeleft = wait_for_completion_interruptible_timeout(&benchmark2_comp,
							MAX_SCHEDULE_TIMEOUT);

	benchmark2_stop = true;
}

static int iddbg_latency_bench2(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);

	if (dd->show_cnt > 0) {
		pr_benchmark_result(s);
		return 0;
	}

	/* dd->show_cnt == 0 */

	do_latency_bench(run_benchmark2, s);

	sort(latency, BENCH_LOOP, sizeof(latency[0]), u32_cmp, NULL);
	pr_benchmark_result(s);

	return 0;
}

/*
 * iddbg latency_bench3
 */

static struct idle_ts_stat idle_stat[BENCH_LOOP];
static u32 idle_latency_stat_idx[BENCH_LOOP];

static int idle_latency_stat_cmp(const void *a, const void *b)
{
	const u32 *c = a, *d = b;

	if (latency[*c] > latency[*d])
		return 1;
	else if (latency[*c] < latency[*d])
		return -1;

	return 0;
}

#include <linux/cpu.h>
#include <linux/topology.h>

/*
 * latency_bench2/3 shared flags to control their detail behavior. It's not
 * formalized but it can work now. It's recommended to replace flags with
 * a readable way (in the future).
 *
 * bit[31]: skip data if mcdi-cluster w/o cluster-off
 * bit[30]: skip data if pd_suspend_afflvl == 0
 * bit[29]: skip data if pd_suspend_finish_afflvl == 0
 * bit[28]: skip data if pd_resume_from_cluster_off == false
 * bit[27]: skip data if stat_idle_ts() has empty result except WFI
 * bit[26]: force idle-state on this core
 * bit[25]: force idle-state on this cluster
 * bit[24]: force idle-state on all cores
 * bit[23]: hotplug off other cores on this cluster
 * bit[22]: hotplug off all other cores
 * bit[9]: monitor state9
 * bit[8]: monitor state8
 * bit[7]: monitor state7
 * bit[6]: monitor state6
 * bit[5]: monitor state5
 * bit[4]: monitor state4
 * bit[3]: monitor state3 (dpidle ?)
 * bit[2]: monitor state2 (mcdi-cluster ?)
 * bit[1]: monitor state1 (mcdi-cpu ?)
 * bit[0]: monitor state0 (WFI)
 */
static void handle_online_force_state(u32 idle_state_mask, u32 dpst,
			u32 *bak_force_mask, u32 *bak_hotplug_mask)
{
	int cpu = smp_processor_id();
	u32 present_mask = cpumask_bits(cpu_present_mask)[0];
	u32 online_mask = cpumask_bits(cpu_online_mask)[0];
	u32 cluster_mask = cpumask_bits(topology_core_cpumask(cpu))[0];
	u32 core_mask = cpumask_bits(topology_sibling_cpumask(cpu))[0];
	u32 mask;
	int i;

	*bak_force_mask = U32_MAX;
	*bak_hotplug_mask = 0;

	/* set force_mask */
	if (idle_state_mask & BIT(24))
		mask = present_mask;
	else if (idle_state_mask & BIT(25))
		mask = cluster_mask;
	else if (idle_state_mask & BIT(26))
		mask = core_mask;
	else
		mask = 0;

	if (mask) {
		pr_debug("%s():%d: force_mask[%d]: %02x -> %02x\n",
			__func__, __LINE__, dpst, force_mask[dpst], mask);

		*bak_force_mask = force_mask[dpst];
		enable_mask_set_by_idx(dpst, mask, true);
	}

	/* set online CPUs */
	if (idle_state_mask & BIT(22))
		mask = online_mask;
	else if (idle_state_mask & BIT(23))
		mask = cluster_mask & online_mask;
	else
		mask = 0;

	mask &= ~core_mask;

	if (mask) {
		*bak_hotplug_mask = mask;
		pr_debug("%s():%d: remove_cpu: %02x\n", __func__, __LINE__,
			*bak_hotplug_mask);

		for_each_possible_cpu(i) {
			if (*bak_hotplug_mask & BIT(i))
				remove_cpu(i);
		}
	}
}

static void restore_online_force_state(u32 idle_state_mask, u32 dpst,
			u32 *bak_force_mask, u32 *bak_hotplug_mask)
{
	int i;

	/* restore online CPUs */
	if (*bak_hotplug_mask) {
		pr_debug("%s():%d: add_cpu: %02x\n", __func__, __LINE__,
			*bak_hotplug_mask);

		for_each_possible_cpu(i) {
			if (*bak_hotplug_mask & BIT(i))
				add_cpu(i);
		}
	}

	/* restore force_mask */
	if (*bak_force_mask != U32_MAX) {
		pr_debug("%s():%d: force_mask[%d]: %02x -> %02x\n",
			__func__, __LINE__,
			dpst, force_mask[dpst], *bak_force_mask);
		enable_mask_set_by_idx(dpst, *bak_force_mask, true);
	}
}

static int run_benchmark3(void *data)
{
	struct benchmark2_data *d = data;
	u32 slp_us = d->slp_us;
	u32 idle_state_mask = d->idle_state_mask;
	long slp_ns = slp_us * 1000;
	u64 slp_cnt = GPT_CNT_FROM_US(slp_us);
	struct cpuidle_driver *idrv = cpuidle_get_driver();
	struct cpuidle_device *idev = cpuidle_get_device();
	int state_count = idrv ? idrv->state_count : 0;
	u32 state_mask = GENMASK(state_count - 1, 0);
	unsigned long long last_usage[CPUIDLE_STATE_MAX];
	int cpu = smp_processor_id();
	int cluster = cpu >> 2;
	u64 last_log_time = timer_cnt();
	u64 log_period = GPT_HZ * 10;	/* 10 sec */
	bool logged = false;
	u32 dpst = fls(idle_state_mask & state_mask) - 1;
	u32 bak1, bak2;
	u32 last_cluster_off_cnt;
	u64 len;
	int i, j;

	if (!idrv || !idev) {
		complete(&benchmark2_comp);
		return 0;
	}

	if ((idle_state_mask & state_mask) == 0)
		idle_state_mask = state_mask;

	handle_online_force_state(idle_state_mask, dpst, &bak1, &bak2);

	memset(latency, 0, sizeof(latency));
	memset(idle_stat, 0, sizeof(idle_stat));

	for (i = 0; i < BENCH_LOOP && !benchmark2_stop; i++) {
		u64 slp, now;
		struct pmf_ts *kts;
		struct idle_ts_stat *st;
		struct pmf_svc_ts svcts;

		st = idle_stat + i;
		memset(st, 0, sizeof(*st));

		/* run other tasks to prevent timeout */
		cond_resched();

		last_cluster_off_cnt = cluster_off_cnt(cluster);
		for (j = 0; j < state_count; j++)
			last_usage[j] = idev->states_usage[j].usage;

		slp = timer_cnt();
		pmf_capture_timestamp(TASK_SLEEP_ENTER);
		sleep_ns(slp_ns);
		pmf_capture_timestamp(TASK_SLEEP_EXIT);

		now = timer_cnt();
		len = now - slp;
		latency[i] = (len > slp_cnt) ? (len - slp_cnt) : 0;

		if (now - last_log_time >= log_period) {
			last_log_time = now;
			logged = true;
			pr_info("%s():%d: %d/%d\n", __func__, __LINE__,
				i, BENCH_LOOP);
		}

		/* skip this record if it doesn't back from specific state */
		if (should_skip_record(idev, idle_state_mask, state_count,
				last_usage, cluster, last_cluster_off_cnt)) {
			i--;
			continue;
		}

		/* gather statistics */
		kts = get_cpu_ptr(&pmf_ts);

		get_all_pmf_smc_ts(cpu, &svcts);
		stat_idle_ts(kts, &svcts, st);

		put_cpu_ptr(&pmf_ts);

		/*
		 * bit[27]: skip if stat_idle_ts() has empty result except WFI
		 */
		if ((idle_state_mask & BIT(27)) &&
				!(idle_state_mask & BIT(0))) {
			if (st->hw_low_pwr_cnt == 0 || st->cflush_cnt == 0 ||
					st->task_sleep_cnt == 0) {
				i--;
				continue;
			}
		}
	}

	if (logged)
		pr_info("%s():%d: %d/%d\n", __func__, __LINE__, i, BENCH_LOOP);

	restore_online_force_state(idle_state_mask, dpst, &bak1, &bak2);

	complete(&benchmark2_comp);

	return 0;
}

static void pr_benchmark_result3(struct seq_file *s)
{
	u32 lsum = 0, lmax = 0, lmin = U32_MAX;
	u32 q1i = BENCH_LOOP / 4, q2i = BENCH_LOOP / 2, q3i = q1i + q2i;
	u32 qavg = 0;
	int i;

	for (i = 0; i < BENCH_LOOP; i++) {
		u32 ii = idle_latency_stat_idx[i];
		u32 l = latency[ii];
		struct idle_ts_stat *st = idle_stat + ii;

		lsum += l;
		lmax = max(lmax, l);
		lmin = min(lmin, l);

		seq_printf(s, "%8u%8llu%8llu%8llu%8llu%8llu%8llu%8llu%8llu\n",
			l / 13,
			US_FROM_GPT_CNT(st->task_sleep_enter_tk),
			US_FROM_GPT_CNT(st->task_sleep_exit_tk),
			US_FROM_GPT_CNT(st->arch_cpu_idle_enter_tk),
			US_FROM_GPT_CNT(st->arch_cpu_idle_exit_tk),
			US_FROM_GPT_CNT(st->atf_enter_tk),
			US_FROM_GPT_CNT(st->atf_exit_tk),
			US_FROM_GPT_CNT(st->cflush_tk),
			US_FROM_GPT_CNT(st->hw_low_pwr_tk));
	}

	#define sorted_lt(x) latency[idle_latency_stat_idx[x]]

	for (i = q1i; i <= q3i; i++)
		qavg += sorted_lt(i);
	qavg /= (q3i - q1i + 1);

	seq_printf(s, "(min, q1, q2 q3, max): (%u, %u, %u, %u, %u). avg(q1..q3): %u us\n",
		sorted_lt(0), sorted_lt(q1i), sorted_lt(q2i), sorted_lt(q3i),
		sorted_lt(BENCH_LOOP - 1), (u32)(US_FROM_GPT_CNT(qavg)));
}

static int iddbg_latency_bench3(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	int i;

	if (dd->show_cnt > 0) {
		pr_benchmark_result3(s);
		return 0;
	}

	/* dd->show_cnt == 0 */

	do_latency_bench(run_benchmark3, s);

	for (i = 0; i < BENCH_LOOP; i++)
		idle_latency_stat_idx[i] = i;

	sort(idle_latency_stat_idx, BENCH_LOOP,
		sizeof(idle_latency_stat_idx[0]), idle_latency_stat_cmp, NULL);
	pr_benchmark_result3(s);

	return 0;
}

/*
 * iddbg show_cpuidle_device / show_cpuidle_driver
 */

#define NUM_LAST_RESIDENCY	16

struct cpuidle_data {
	int residency[NUM_LAST_RESIDENCY];
	int n;
};

static DEFINE_PER_CPU(struct cpuidle_data, cpuidle_data);

static void handle_cpuidle_data(void)
{
	struct cpuidle_device *idev = cpuidle_get_device();
	struct cpuidle_data *d;

	if (!idev)
		return;

	d = get_cpu_ptr(&cpuidle_data);

	d->residency[d->n++] = idev->last_residency_ns;

	if (d->n >= NUM_LAST_RESIDENCY)
		d->n = 0;

	put_cpu_ptr(&cpuidle_data);
}

static int iddbg_show_cpuidle_device(struct seq_file *s, void *v)
{
	struct cpuidle_device *idev = cpuidle_get_device();
	struct cpuidle_driver *idrv = cpuidle_get_driver();
	struct cpuidle_state_usage *su;
	struct cpuidle_data *d;
	int i;

	if (!idev || !idrv)
		return 0;

	seq_printf(s, "cpu: %u, last_residency_ns: %llu\n", idev->cpu,
			idev->last_residency_ns);

	/* states_usage[] */

	su = idev->states_usage;
	seq_puts(s, "states_usage[idx: (disable, usage, time_ns)]:\n");

	for (i = 0; i < idrv->state_count; i++)
		seq_printf(s, "\t%d: (%llu, %10llu, %20llu)\n", i,
			su[i].disable, su[i].usage, su[i].time_ns);

	/* residency[] */

	d = get_cpu_ptr(&cpuidle_data);

	seq_printf(s, "residency: %d [%d", d->n, d->residency[0]);

	for (i = 1; i < NUM_LAST_RESIDENCY; i++)
		seq_printf(s, ", %d", d->residency[i]);

	seq_puts(s, "]\n");

	put_cpu_ptr(&cpuidle_data);

	return 0;
}

static int iddbg_show_cpuidle_driver(struct seq_file *s, void *v)
{
	struct cpuidle_driver *idrv = cpuidle_get_driver();
	struct cpuidle_state *cs;
	int i;

	if (!idrv)
		return 0;

	seq_printf(s, "name: %s, cpumask: 0x%x\n", idrv->name,
		cpumask_bits(idrv->cpumask)[0]);

	cs = idrv->states;

	seq_puts(s, "states[idx: (flags, exit_latency, target_residency, power_usage, name: desc)]:\n");

	for (i = 0; i < idrv->state_count; i++)
		seq_printf(s, "\t%d: (0x%x, %10u, %10u, %4d, %-12s: %s)\n",
			i, cs[i].flags, cs[i].exit_latency,
			cs[i].target_residency, cs[i].power_usage, cs[i].name,
			cs[i].desc);

	return 0;
}

#ifndef IDLE_INJECT
#define IDLE_INJECT
#endif

#ifdef IDLE_INJECT
static void handle_inject_idle_enter(void);
static void handle_inject_idle_exit(void);
#endif /* IDLE_INJECT */

void iddbg_arch_cpu_idle_enter(void)
{
	handle_inject_idle_enter();
	handle_pmf_stat();
	handle_cpuidle_data();

	pmf_capture_timestamp(ARCH_CPU_IDLE_ENTER);

	handle_pcpu_enable_mask();
}

void iddbg_arch_cpu_idle_exit(void)
{
	pmf_capture_timestamp(ARCH_CPU_IDLE_EXIT);
	handle_inject_idle_exit();
}

#if USE_ARCH_CPU_IDLE

/*
 * arch_cpu_idle_enter/exit() can be used on arm64 only, because on
 * arm (32-bit) they had been defined in arch/arm/kernel/process.c.
 *
 * On arm32 platform, we may invoke iddbg_arch_cpu_idle_enter/exit() from
 * arch_cpu_idle_enter/exit() in arch/arm/kernel/process.c to activate
 * iddbg features.
 *
 * In arch/arm/kernel/process.c: arch_cpu_idle_enter():
 *
 * +       iddbg_arch_cpu_idle_enter();
 *
 * In arch/arm/kernel/process.c: arch_cpu_idle_exit():
 *
 * +       iddbg_arch_cpu_idle_exit();
 *
 */
void arch_cpu_idle_enter(void)
{
	iddbg_arch_cpu_idle_enter();
}

void arch_cpu_idle_exit(void)
{
	iddbg_arch_cpu_idle_exit();
}

#endif /* USE_ARCH_CPU_IDLE */

/*
 * iddbg set_idle_state [idle_idx] [exit_latency] [target_residency] [power_usage]
 */

static int iddbg_set_idle_state(struct seq_file *s, void *v)
{
	struct cpuidle_driver *idrv = cpuidle_get_driver();
	struct cpuidle_state *cs;
	int r;
	unsigned long u[4], idx;

	if (!idrv)
		return 0;

	cs = idrv->states;

	r = parse_uls_from_cmd(s, u, ARRAY_SIZE(u));

	if (r > 0) { /* idle_idx */
		idx = u[0];

		if (idx >= idrv->state_count)
			return iddbg_show_cpuidle_driver(s, v);
	}

	if (r > 1) /* exit_latency */
		cs[idx].exit_latency = u[1];

	if (r > 2) /* target_residency */
		cs[idx].target_residency = u[2];

	if (r > 3) /* power_usage */
		cs[idx].power_usage = u[3];

	return iddbg_show_cpuidle_driver(s, v);
}

/*
 * iddbg remove_flag_timer_stop [1 | 0]
 */

static int iddbg_remove_flag_timer_stop(struct seq_file *s, void *v)
{
	static unsigned int orig_flags[CPUIDLE_STATE_MAX];
	static int saved;

	unsigned long val, rm = 1;	/* 1 to remove, 0 to restore */
	struct cpuidle_driver *idrv = cpuidle_get_driver();
	struct cpuidle_state *cs;
	int i;

	if (!idrv)
		return 0;

	cs = idrv->states;

	if (parse_uls_from_cmd(s, &val, 1) == 1)
		rm = val;

	if (rm && !saved) {
		saved = 1;

		for (i = 0; i < idrv->state_count; i++) {
			orig_flags[i] = cs[i].flags;
			cs[i].flags &= ~CPUIDLE_FLAG_TIMER_STOP;
		}
	} else if (!rm && saved) {
		for (i = 0; i < idrv->state_count; i++)
			cs[i].flags = orig_flags[i];

		saved = 0;
	}

	return 0;
}

/*
 * iddbg wake_up_all_idle_cpus
 */

static int iddbg_wake_up_all_idle_cpus(struct seq_file *s, void *v)
{
	wake_up_all_idle_cpus();

	seq_puts(s, "wake_up_all_idle_cpus()\n");

	return 0;
}

/*
 * iddbg cpu_bench
 */

static int iddbg_cpu_bench(struct seq_file *s, void *v)
{
	static const u64 L = 1000000;
	volatile u64 i = L;
	u64 t = timer_cnt();

	for (; i; --i);

	t = timer_cnt() - t;

	seq_printf(s, "cpu: %d, bench: %llu, t: %llu\n", smp_processor_id(),
		t ? L * 13 / t : 0, t);

	return 0;
}

#ifdef IDLE_INJECT

/*
 * iddbg busy_inject [cpu_mask] [wait_us]
 */

struct busy_inject_data {
	struct completion cmpl;
	bool stop;
};

static int busy_inject_fn(void *data)
{
	struct busy_inject_data *d = data;

	if (!d)
		return 0;

	while (!d->stop)
		cpu_relax();

	complete(&d->cmpl);

	return 0;
}

static void create_busy_inject_on(unsigned int cpu, struct busy_inject_data *d)
{
	struct sched_param param = { 0 };
	struct task_struct *tsk;

	tsk = kthread_create_on_cpu(busy_inject_fn, d, cpu,
					"iddbg_busy_inject");
	sched_setscheduler_nocheck(tsk, SCHED_IDLE, &param);
	wake_up_process(tsk);
}

static void wait_busy_inject(struct busy_inject_data *data, int num,
				unsigned long wait_us)
{
	int i;
	long timeleft;
	struct busy_inject_data *d;
	bool do_stop = false;

	for (i = 0; i < num; i++) {
		d = &data[i];
		timeleft = wait_for_completion_interruptible_timeout(&d->cmpl,
						usecs_to_jiffies(wait_us));
		if (timeleft <= 0) {	/* task is not stopped yet */
			do_stop = true;
			break;
		}
	}

	if (do_stop) {
		/* notify all tasks to stop */
		for (i = 0; i < num; i++) {
			d = &data[i];
			d->stop = true;
		}

		/* wait for all tasks */
		for (i = 0; i < num; i++) {
			d = &data[i];
			wait_for_completion(&d->cmpl);
		}
	}
}

static void do_busy_inject(unsigned long cpu_mask, unsigned long wait_us,
		int (*bfn)(void *), void *bfn_data)
{
	struct busy_inject_data data[NR_CPUS] = { 0 };
	int num = 0;
	unsigned int cpu;

	for_each_present_cpu(cpu) {
		if (cpu_mask & BIT(cpu)) {
			struct busy_inject_data *d = &data[num++];

			init_completion(&d->cmpl);
			create_busy_inject_on(cpu, d);
		}
	}

	if (bfn)
		bfn(bfn_data);

	wait_busy_inject(data, num, wait_us);
}

static int iddbg_busy_inject(struct seq_file *s, void *v)
{
	int r;
	unsigned long u[2];
	unsigned long cpu_mask = 0, wait_us = USEC_PER_SEC;

	r = parse_uls_from_cmd(s, u, ARRAY_SIZE(u));

	if (r > 0)
		cpu_mask = u[0];

	if (r > 1)
		wait_us = u[1];

	if (cpu_mask == 0)
		cpu_mask = BIT(smp_processor_id());

	seq_printf(s, "cpu_mask: %02x\n", cpu_mask);
	seq_printf(s, "wait_us: %lu\n", wait_us);

	do_busy_inject(cpu_mask, wait_us, NULL, NULL);

	return 0;
}

/*
 * iddbg idle_inject [cpu_mask] [wait_us] [run_us] [idle_us] [flags]
 */

#include <linux/idle_inject.h>

struct idle_inject_data {
	struct cpumask cpumask;
	unsigned long cpu_mask;
	unsigned long wait_us;
	unsigned int run_us;
	unsigned int idle_us;
	u32 flags;
};

static int do_idle_inject(struct idle_inject_data *d)
{
	struct idle_inject_device *ii_dev;

	ii_dev = idle_inject_register(&d->cpumask);
	if (!ii_dev)
		return -EINVAL;

	idle_inject_set_duration(ii_dev, d->run_us, d->idle_us);

	idle_inject_start(ii_dev);

	usleep_range(d->wait_us, d->wait_us);

	idle_inject_stop(ii_dev);

	idle_inject_unregister(ii_dev);

	return 0;
}

static int idle_inject_fn(void *d)
{
	return do_idle_inject(d);
}

static int iddbg_idle_inject(struct seq_file *s, void *v)
{
	unsigned int cpu;
	int r;
	unsigned long u[5];
	struct idle_inject_data d = {
		.cpumask = CPU_MASK_NONE,
		.cpu_mask = 0,
		.wait_us = USEC_PER_SEC,
		.run_us = TICK_USEC,
		.idle_us = TICK_USEC,
		.flags = 0,
	};

	r = parse_uls_from_cmd(s, u, ARRAY_SIZE(u));

	if (r > 0)
		d.cpu_mask = u[0];

	if (r > 1)
		d.wait_us = u[1];

	if (r > 2)
		d.run_us = (unsigned int)u[2];

	if (r > 3)
		d.idle_us = (unsigned int)u[3];

	if (r > 4)
		d.flags = u[4];

	if (d.cpu_mask == 0)
		d.cpu_mask = BIT(smp_processor_id());

	for_each_present_cpu(cpu) {
		if (d.cpu_mask & BIT(cpu))
			cpumask_set_cpu(cpu, &d.cpumask);
	}

	d.cpu_mask = cpumask_bits(&d.cpumask)[0];

	seq_printf(s, "cpu_mask: %02x\n", d.cpu_mask);
	seq_printf(s, "wait_us: %lu\n", d.wait_us);
	seq_printf(s, "run_duration_us: %u\n", d.run_us);
	seq_printf(s, "idle_duration_us: %u\n", d.idle_us);

	if (d.flags == 0)
		do_idle_inject(&d);
	else
		do_busy_inject(d.cpu_mask, 0, idle_inject_fn, &d);

	return 0;
}

/*
 * iddbg latency_bench4 [slp_us] [wait_us] [run_us] [cpu_mask] [flags]
 */

#include <linux/tick.h>

static u64 next_timer_ns;
static size_t latency_num;
static bool inject_idle_pmf_en;

static void handle_inject_idle_enter(void)
{
	ktime_t delta_next;

	if (!inject_idle_pmf_en || latency_num >= BENCH_LOOP)
		return;

	next_timer_ns = tick_nohz_get_sleep_length(&delta_next);

	pmf_capture_timestamp(TASK_SLEEP_ENTER);
}

static void handle_inject_idle_exit(void)
{
	struct pmf_ts *kts;
	const u64 *k;
	u64 b, e, len, next_timer_cnt;

	if (!inject_idle_pmf_en || latency_num >= BENCH_LOOP)
		return;

	pmf_capture_timestamp(TASK_SLEEP_EXIT);

	/* gather statistics */
	kts = get_cpu_ptr(&pmf_ts);
	k = kts->ts;
	b = k[TASK_SLEEP_ENTER];
	e = k[TASK_SLEEP_EXIT];
	put_cpu_ptr(&pmf_ts);

	len = e - b;
	next_timer_cnt = GPT_CNT_FROM_US(next_timer_ns / NSEC_PER_USEC);
	latency[latency_num++] = (len > next_timer_cnt) ? (len - next_timer_cnt) : 0;
}

static void do_latency_bench4(struct seq_file *s)
{
	unsigned int cpu;
	int r;
	unsigned long u[5];
	bool last_pmf_en = pmf_en;
	bool last_pmf_smc_ts_en = pmf_smc_ts_en;
	struct idle_inject_data d = {
		.cpumask = CPU_MASK_NONE,
		.cpu_mask = 0,
		.wait_us = USEC_PER_SEC,
		.run_us = TICK_USEC,
		.idle_us = TICK_USEC,
		.flags = 1,
	};

	r = parse_uls_from_cmd(s, u, ARRAY_SIZE(u));

	if (r > 0)
		d.idle_us = (unsigned int)u[0];

	if (r > 1)
		d.wait_us = u[1];

	if (r > 2)
		d.run_us = (unsigned int)u[2];

	if (r > 3)
		d.cpu_mask = u[3];

	if (r > 4)
		d.flags = u[4];

	if (d.cpu_mask == 0)
		d.cpu_mask = BIT(smp_processor_id());

	for_each_present_cpu(cpu) {
		if (d.cpu_mask & BIT(cpu))
			cpumask_set_cpu(cpu, &d.cpumask);
	}

	d.cpu_mask = cpumask_bits(&d.cpumask)[0];

	pr_info("cpu_mask: %02x\n", d.cpu_mask);
	pr_info("wait_us: %lu\n", d.wait_us);
	pr_info("run_duration_us: %u\n", d.run_us);
	pr_info("idle_duration_us: %u\n", d.idle_us);

	memset(latency, 0, sizeof(latency));
	latency_num = 0;

	pmf_smc_ts_en = false;
	pmf_en = true;
	inject_idle_pmf_en = true;

	while (latency_num < BENCH_LOOP)
		do_busy_inject(d.cpu_mask, 0, idle_inject_fn, &d);

	inject_idle_pmf_en = false;
	pmf_en = last_pmf_en;
	pmf_smc_ts_en = last_pmf_smc_ts_en;
}

static int iddbg_latency_bench4(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);

	if (dd->show_cnt == 0) {
		do_latency_bench4(s);
		sort(latency, BENCH_LOOP, sizeof(latency[0]), u32_cmp, NULL);
	}

	pr_benchmark_result(s);

	return 0;
}

#endif /* IDLE_INJECT */

/*
 * iddbg hotplug_test [cpu_mask] [loops]
 */

static int my_cpu_up(unsigned int cpu)
{
	int r;

	lock_device_hotplug();
	r = device_online(get_cpu_device(cpu));
	unlock_device_hotplug();

	return r;
}

static int my_cpu_down(unsigned int cpu)
{
	int r;

	lock_device_hotplug();
	r = device_offline(get_cpu_device(cpu));
	unlock_device_hotplug();

	return r;
}

static int iddbg_hotplug_test(struct seq_file *s, void *v)
{
	int r;
	unsigned long u[2];
	unsigned long cpu_mask = 0xff;
	unsigned long loops = 100;
	unsigned long i = 0;
	unsigned int cpu;
	struct cpumask cpumask = CPU_MASK_NONE;
	struct cpumask orig_online_mask;

	r = parse_uls_from_cmd(s, u, ARRAY_SIZE(u));

	if (r > 0)
		cpu_mask = u[0];

	if (r > 1)
		loops = u[1];

	for_each_present_cpu(cpu) {
		if (cpu_mask & BIT(cpu))
			cpumask_set_cpu(cpu, &cpumask);
	}

	cpu_mask = cpumask_bits(&cpumask)[0];

	cpumask_copy(&orig_online_mask, cpu_online_mask);

	for_each_cpu(cpu, &cpumask) {
		if (!cpumask_test_cpu(cpu, &orig_online_mask)) {
			r = my_cpu_up(cpu);
			if (r < 0 && r != -EBUSY)
				goto hotplug_test_end;
		}
	}

	for (i = 0; i < loops; i++) {
		if (i > 0 && (i % 1000) == 0)
			pr_err("%s: run/loops: %lu/%lu\n", __func__, i, loops);

		for_each_cpu(cpu, &cpumask) {
			r = my_cpu_down(cpu);
			if (r < 0 && r != -EBUSY)
				goto hotplug_test_end;
		}

		for_each_cpu(cpu, &cpumask) {
			r = my_cpu_up(cpu);
			if (r < 0 && r != -EBUSY)
				goto hotplug_test_end;
		}
	}

	for_each_cpu(cpu, &cpumask) {
		if (!cpumask_test_cpu(cpu, &orig_online_mask)) {
			r = my_cpu_down(cpu);
			if (r < 0 && r != -EBUSY)
				goto hotplug_test_end;
		}
	}

hotplug_test_end:

	seq_printf(s, "cpu_mask: %02x\n", cpu_mask);
	seq_printf(s, "run/loops: %lu/%lu\n", i, loops);
	seq_printf(s, "cpu: %u, r: %d\n", cpu, r);

	return 0;
}

#define ENABLE_SUSPEND_BULK	1

#if ENABLE_SUSPEND_BULK

/*
 * iddbg suspend_bulk [loops]
 */

/* these 2 variables are defined in kernel/power/suspend.c */
extern unsigned long suspend_bulk;
extern unsigned long suspend_count;

static int iddbg_suspend_bulk(struct seq_file *s, void *v)
{
	int r;
	unsigned long u[1];

	r = parse_uls_from_cmd(s, u, ARRAY_SIZE(u));

	if (r > 0)
		suspend_bulk = u[0];

	seq_printf(s, "suspend_bulk: %lu, suspend_count: %lu\n",
		suspend_bulk, suspend_count);

	return 0;
}

#endif /* ENABLE_SUSPEND_BULK */

/*
 * iddbg s2idle_set_ops
 */

#include <linux/platform_device.h>
#include <linux/pm.h>
#include <linux/suspend.h>

static bool do_suspend;

static int iddbg_suspend_noirq(struct device *dev)
{
	pr_err("%s():%d: dev: %s\n", __func__, __LINE__, dev_name(dev));
	do_suspend = true;

	return 0;
}

static int iddbg_resume_noirq(struct device *dev)
{
	pr_err("%s():%d: dev: %s\n", __func__, __LINE__, dev_name(dev));
	return 0;
}

static const struct dev_pm_ops iddbg_pm_ops = {
	.suspend_noirq = iddbg_suspend_noirq,
	.resume_noirq = iddbg_resume_noirq,
};

static struct platform_driver iddbg_driver = {
	.driver		= {
		.name	= "iddbg",
		.pm	= &iddbg_pm_ops,
	}
};

static struct platform_device *iddbg_device;

static void reg_iddbg_drv(void)
{
	int r;

	iddbg_device = platform_device_alloc("iddbg", 0);
	r = platform_device_add(iddbg_device);
	if (r != 0)
		pr_err("%s(): platform_device_add(%d)\n", __func__, r);

	r = platform_driver_register(&iddbg_driver);
	if (r != 0)
		pr_err("%s(): platform_driver_register(%d)\n", __func__, r);
}

static void unreg_iddbg_drv(void)
{
	platform_driver_unregister(&iddbg_driver);
	platform_device_unregister(iddbg_device);

	iddbg_device = NULL;
}

int iddbg_s2idle_begin(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);
	return 0;
}

int iddbg_s2idle_prepare(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);
	return 0;
}

int iddbg_s2idle_prepare_late(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);
	return 0;
}

bool iddbg_s2idle_wake(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);

	if (do_suspend) {
		do_suspend = false;
		return false;
	} else {
		return true;
	}
}

void iddbg_s2idle_restore_early(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);
}

void iddbg_s2idle_restore(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);
}

void iddbg_s2idle_end(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);
}

static const struct platform_s2idle_ops iddbg_s2idle_ops = {
	.begin = iddbg_s2idle_begin,
	.prepare = iddbg_s2idle_prepare,
	.prepare_late = iddbg_s2idle_prepare_late,
	.wake = iddbg_s2idle_wake,
	.restore_early = iddbg_s2idle_restore_early,
	.restore = iddbg_s2idle_restore,
	.end = iddbg_s2idle_end
};

static bool iddbg_s2idle_ops_set;

static int iddbg_s2idle_set_ops(struct seq_file *s, void *v)
{
	int r;
	unsigned long u[1];

	r = parse_uls_from_cmd(s, u, ARRAY_SIZE(u));

	if (r > 0) {
		if (u[0] > 0 && !iddbg_s2idle_ops_set) {
			iddbg_s2idle_ops_set = true;
			reg_iddbg_drv();
			s2idle_set_ops(&iddbg_s2idle_ops);
		} else if (iddbg_s2idle_ops_set) {
			s2idle_set_ops(NULL);
			unreg_iddbg_drv();
			iddbg_s2idle_ops_set = false;
		}
	}

	seq_printf(s, "iddbg_s2idle_ops_set: %d\n", iddbg_s2idle_ops_set);

	return 0;
}

/*
 * iddbg cmds
 */

static int iddbg_cmds(struct seq_file *s, void *v);

static const struct cmd_fn cmd_fns[] = {
	CMDFN("enable", iddbg_enable),
	CMDFN("force", iddbg_force),
	CMDFN("cpu_up_en", iddbg_cpu_up_en),
	CMDFN("cpu_down_en", iddbg_cpu_down_en),
	CMDFN("smc", iddbg_smc),
	CMDFN("pmf", iddbg_pmf),
	CMDFN("pm_qos_cpu_dma_latency", iddbg_pm_qos_cpu_dma_latency),
	CMDFN("latency_bench", iddbg_latency_bench),
	CMDFN("latency_bench2", iddbg_latency_bench2),
	CMDFN("latency_bench3", iddbg_latency_bench3),
	CMDFN("show_cpuidle_device", iddbg_show_cpuidle_device),
	CMDFN("show_cpuidle_driver", iddbg_show_cpuidle_driver),
	CMDFN("set_idle_state", iddbg_set_idle_state),
	CMDFN("remove_flag_timer_stop", iddbg_remove_flag_timer_stop),
	CMDFN("wake_up_all_idle_cpus", iddbg_wake_up_all_idle_cpus),
	CMDFN("cpu_bench", iddbg_cpu_bench),
#ifdef IDLE_INJECT
	CMDFN("busy_inject", iddbg_busy_inject),
	CMDFN("idle_inject", iddbg_idle_inject),
	CMDFN("latency_bench4", iddbg_latency_bench4),
#endif
	CMDFN("hotplug_test", iddbg_hotplug_test),
#if ENABLE_SUSPEND_BULK
	CMDFN("suspend_bulk", iddbg_suspend_bulk),
#endif
	CMDFN("s2idle_set_ops", iddbg_s2idle_set_ops),
	CMDFN("cmds", iddbg_cmds),
	{}
};

static int iddbg_cmds(struct seq_file *s, void *v)
{
	const struct cmd_fn *cf;

	for (cf = cmd_fns; cf->cmd != NULL; cf++)
		seq_printf(s, "%s\n", cf->cmd);

	return 0;
}

/*
 * init functions
 */

static struct dbg idd = {
	.cmd_fns = cmd_fns,
	.cmd = "null",
};

static int __init iddbg_debug_init(void)
{
	return create_debugfs_node(NULL, "iddbg", &idd);
}
module_init(iddbg_debug_init);
