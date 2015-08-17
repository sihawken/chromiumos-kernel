/*
 * Copyright (c) 2015 ROCKCHIP CORPORATION.  All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 *
 */

#include <linux/kernel.h>
#include <linux/cpuquiet.h>
#include <linux/cpumask.h>
#include <linux/module.h>
#include <linux/pm_qos.h>
#include <linux/jiffies.h>
#include <linux/cpu.h>
#include <linux/sched.h>
#include <linux/tick.h>
#include <asm/cputime.h>
#include <linux/cpufreq.h>

/* the max number of cpu online in boost mode */
unsigned int nr_boost_cpus = NR_BOOST_CPUS;

static struct work_struct update_work;
static struct timer_list smartcores_timer;

static bool smartcores_enabled;

/* configurable parameters */
static unsigned int sample_rate = 50;	  /* msec */
static unsigned int idle_threshold = 80;  /* 20% */
static unsigned int busy_threshold = 10;  /* 90% */
static unsigned int boost_down_delay = 200; /* msec */

struct idle_info {
        u64 idle_last;
        u64 last_timestamp;
        u64 idle_current;
        u64 timestamp;
};

static DEFINE_PER_CPU(struct idle_info, idleinfo);

static struct cpumask cpu_idle_mask;
static struct cpumask cpu_busy_mask;
static u64 boost_down = 0;

static void update_status(void)
{
	int cpu;

	if (cpumask_equal(&cpu_busy_mask, cpu_online_mask)) {
		cpu = cpumask_next_zero(-1, cpu_online_mask);
		if (cpu_possible(cpu))
			cpuquiet_wake_cpu(cpu);
	}

	if (cpus_weight(cpu_idle_mask) > 1) {
		cpu = cpumask_first(&cpu_idle_mask);
		cpu_clear(cpu, cpu_idle_mask);

		for_each_cpu(cpu, &cpu_idle_mask)
			cpuquiet_quiesce_cpu(cpu);
	}

	if (!cpumask_empty(&cpu_busy_mask))
		cpufreq_boost_trigger_state(1);

	if (cpumask_equal(&cpu_idle_mask, cpu_online_mask)) {
		u64 now = get_jiffies_64();

		if (!boost_down)
			boost_down = now;
		if ((now - boost_down) < msecs_to_jiffies(boost_down_delay))
			return;

		cpufreq_boost_trigger_state(0);
	}
	boost_down = 0;
}

static void load_timer_func(unsigned long data)
{
        int i;
        u64 idle_time, elapsed_time;

	if (!smartcores_enabled)
		return;

	cpumask_clear(&cpu_idle_mask);
	cpumask_clear(&cpu_busy_mask);

	for_each_online_cpu(i) {
                struct idle_info *iinfo = &per_cpu(idleinfo, i);

                iinfo->idle_last = iinfo->idle_current;
                iinfo->last_timestamp = iinfo->timestamp;
                iinfo->idle_current =
                        get_cpu_idle_time_us(i, &iinfo->timestamp);
                elapsed_time = iinfo->timestamp - iinfo->last_timestamp;

                idle_time = iinfo->idle_current - iinfo->idle_last;
                idle_time *= 100;
                do_div(idle_time, elapsed_time);

		if (idle_time >= idle_threshold)
			cpu_set(i, cpu_idle_mask);
		else if (idle_time <= busy_threshold)
			cpu_set(i, cpu_busy_mask);
        }

	wmb();
	schedule_work(&update_work);

	mod_timer(&smartcores_timer, jiffies + msecs_to_jiffies(sample_rate));
}

static void update_work_func(struct work_struct *work)
{
	static int online_cpus = 0;

	update_status();

	if (num_online_cpus() != online_cpus) {
		pr_debug("online cpu: %d -> %d\n", online_cpus, num_online_cpus());
		online_cpus = num_online_cpus();
	}
}

#ifdef CONFIG_CPU_QUIET_STATS
CPQ_SIMPLE_ATTRIBUTE(sample_rate, 0644, uint);
CPQ_SIMPLE_ATTRIBUTE(idle_threshold, 0644, uint);
CPQ_SIMPLE_ATTRIBUTE(busy_threshold, 0644, uint);
CPQ_SIMPLE_ATTRIBUTE(boost_down_delay, 0644, uint);
CPQ_SIMPLE_ATTRIBUTE(nr_boost_cpus, 0644, uint);

static struct attribute *smartcores_attrs[] = {
	&sample_rate_attr.attr,
	&idle_threshold_attr.attr,
	&busy_threshold_attr.attr,
	&boost_down_delay_attr.attr,
	&nr_boost_cpus_attr.attr,
	NULL,
};

static struct attribute_group smartcores_group = {
	.name = "smartcores",
	.attrs = smartcores_attrs,
};

static int smartcores_sysfs_init(void)
{
	return cpuquiet_register_attrs(&smartcores_group);
}

static void smartcores_sysfs_exit(void)
{
	cpuquiet_unregister_attrs(&smartcores_group);
}
#else
static inline int smartcores_sysfs_init(void)
{
	return 0;
}

static inline void smartcores_sysfs_exit(void)
{
	return;
}
#endif

static void smartcores_stop(void)
{
	smartcores_enabled = false;
	del_timer_sync(&smartcores_timer);
	cancel_work_sync(&update_work);
	smartcores_sysfs_exit();

	cpufreq_boost_trigger_state(0);
}

static int smartcores_start(void)
{
	int err;

	err = smartcores_sysfs_init();
	if (err)
		return err;

	INIT_WORK(&update_work, update_work_func);

	init_timer(&smartcores_timer);
	smartcores_timer.function = load_timer_func;

	smartcores_enabled = true;

	load_timer_func(0);

	return 0;
}

static struct cpuquiet_governor smartcores_governor = {
	.name			= "smartcores",
	.start			= smartcores_start,
	.stop			= smartcores_stop,
	.owner			= THIS_MODULE,
};

static int __init init_smartcores(void)
{
	return cpuquiet_register_governor(&smartcores_governor);
}

static void __exit exit_smartcores(void)
{
	cpuquiet_unregister_governor(&smartcores_governor);
}

MODULE_LICENSE("GPL");
#ifdef CONFIG_CPU_QUIET_DEFAULT_GOV_SMARTCORES
fs_initcall(init_smartcores);
#else
module_init(init_smartcores);
#endif
module_exit(exit_smartcores);
