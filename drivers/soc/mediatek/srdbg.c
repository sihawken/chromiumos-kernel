// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2022 MediaTek Inc.
 */

#define pr_fmt(fmt) "[srdbg] " fmt

#include <linux/module.h>
#include <linux/pm.h>
#include <linux/pm_runtime.h>
#include <linux/platform_device.h>
#include <linux/suspend.h>

#include "dbg-util.h"

/*
 * srdbg fst / force_suspend_test
 */

static unsigned long fst_runtime_resume_cnt;
static bool fst_idle_with_disabled;
static bool fst_stop_suspend_flow;
static bool fst_disable_pm_runtime_force_suspend;

bool try_stop_suspend_flow;

static void fst_update_idle_with_disabled(bool b)
{
	fst_idle_with_disabled = b;

	if (fst_stop_suspend_flow)
		try_stop_suspend_flow = fst_idle_with_disabled;
	else
		try_stop_suspend_flow = false;
}

static int fst_runtime_suspend(struct device *dev)
{
	fst_runtime_resume_cnt--;

	if (fst_runtime_resume_cnt == 0 && dev->power.disable_depth > 0)
		fst_update_idle_with_disabled(true);
	else
		fst_update_idle_with_disabled(false);

	dev_err(dev, "%s():%d, fst_runtime_resume_cnt: %lu, disable_depth: %u\n",
		__func__, __LINE__, fst_runtime_resume_cnt,
		(unsigned int)dev->power.disable_depth);

	return 0;
}

static int fst_runtime_resume(struct device *dev)
{
	fst_runtime_resume_cnt++;
	fst_update_idle_with_disabled(false);

	dev_err(dev, "%s():%d, fst_runtime_resume_cnt: %lu, disable_depth: %u\n",
		__func__, __LINE__, fst_runtime_resume_cnt,
		(unsigned int)dev->power.disable_depth);

	return 0;
}

static int my_pm_runtime_force_suspend(struct device *dev)
{
	int ret;

	dev_err(dev, "%s():%d, fst_runtime_resume_cnt: %lu, usage_count: %d, disable_depth: %u\n",
		__func__, __LINE__, fst_runtime_resume_cnt,
		atomic_read(&dev->power.usage_count),
		(unsigned int)dev->power.disable_depth);

	if (fst_disable_pm_runtime_force_suspend) {
		ret = 0;
		try_stop_suspend_flow = fst_stop_suspend_flow && (fst_runtime_resume_cnt > 0);
	} else {
		ret = pm_runtime_force_suspend(dev);
	}

	dev_err(dev, "%s():%d, fst_runtime_resume_cnt: %lu, usage_count: %d, disable_depth: %u\n",
		__func__, __LINE__, fst_runtime_resume_cnt,
		atomic_read(&dev->power.usage_count),
		(unsigned int)dev->power.disable_depth);

	return ret;
}

static int my_pm_runtime_force_resume(struct device *dev)
{
	int ret;

	dev_err(dev, "%s():%d, fst_runtime_resume_cnt: %lu, usage_count: %d, disable_depth: %u\n",
		__func__, __LINE__, fst_runtime_resume_cnt,
		atomic_read(&dev->power.usage_count),
		(unsigned int)dev->power.disable_depth);

	if (fst_disable_pm_runtime_force_suspend) {
		ret = 0;
		try_stop_suspend_flow = false;
	} else {
		ret = pm_runtime_force_resume(dev);
	}

	dev_err(dev, "%s():%d, fst_runtime_resume_cnt: %lu, usage_count: %d, disable_depth: %u\n",
		__func__, __LINE__, fst_runtime_resume_cnt,
		atomic_read(&dev->power.usage_count),
		(unsigned int)dev->power.disable_depth);

	return ret;
}

static const struct dev_pm_ops fst_pm_ops = {
	SET_RUNTIME_PM_OPS(fst_runtime_suspend, fst_runtime_resume, NULL)
	SET_LATE_SYSTEM_SLEEP_PM_OPS(my_pm_runtime_force_suspend, my_pm_runtime_force_resume)
};

static int fst_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	pm_runtime_enable(dev);

	return 0;
}

static int fst_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	pm_runtime_disable(dev);

	return 0;
}

static struct platform_driver fst_driver = {
	.probe	= fst_probe,
	.remove	= fst_remove,
	.driver	= {
		.name = "srdbg-fst",
		.pm = &fst_pm_ops,
	}
};

static struct platform_device *fst_device;

static void fst_print_info(struct seq_file *s, void *v)
{
	if (fst_device) {
		seq_printf(s, "fst_runtime_resume_cnt: %lu\n"
			"usage_count: %d\n"
			"disable_depth: %u\n",
			fst_runtime_resume_cnt,
			atomic_read(&fst_device->dev.power.usage_count),
			(unsigned int)fst_device->dev.power.disable_depth);
	} else {
		seq_puts(s, "fst not initialized.\n");
	}

	seq_printf(s, "fst_idle_with_disabled: %d\n"
		"fst_stop_suspend_flow: %d\n"
		"try_stop_suspend_flow: %d\n"
		"fst_disable_pm_runtime_force_suspend: %d\n",
		fst_idle_with_disabled,
		fst_stop_suspend_flow,
		try_stop_suspend_flow,
		fst_disable_pm_runtime_force_suspend);
}

static int srdbg_fst_init(struct seq_file *s, void *v)
{
	int r;

	if (fst_device) {
		seq_printf(s, "%s(): fst_device != NULL\n", __func__);
		return 0;
	}

	fst_device = platform_device_alloc("srdbg-fst", 0);
	if (!fst_device) {
		seq_printf(s, "%s(): platform_device_alloc(): NULL\n", __func__);
		return 0;
	}

	r = platform_device_add(fst_device);
	if (r != 0) {
		seq_printf(s, "%s(): platform_device_add(): %d\n", __func__, r);
		goto fst_init_put;
	}

	r = platform_driver_register(&fst_driver);
	if (r != 0) {
		seq_printf(s, "%s(): platform_driver_register(): %d\n", __func__, r);
		goto fst_init_unreg;
	}

	return 0;

fst_init_unreg:
	platform_device_unregister(fst_device);

fst_init_put:
	platform_device_put(fst_device);
	fst_device = NULL;

	return 0;
}

static int srdbg_fst_exit(struct seq_file *s, void *v)
{
	if (fst_device == NULL) {
		seq_printf(s, "%s(): fst_device == NULL\n", __func__);
		return 0;
	}

	platform_driver_unregister(&fst_driver);
	platform_device_unregister(fst_device);
	platform_device_put(fst_device);

	fst_device = NULL;

	return 0;
}

static int srdbg_fst_pm_runtime_enable(struct seq_file *s, void *v)
{
	if (fst_device)
		pm_runtime_enable(&fst_device->dev);
	else
		seq_puts(s, "fst_device is NULL!\n");

	return 0;
}

static int srdbg_fst_pm_runtime_disable(struct seq_file *s, void *v)
{
	if (fst_device)
		pm_runtime_disable(&fst_device->dev);
	else
		seq_puts(s, "fst_device is NULL!\n");

	return 0;
}

static int srdbg_fst_pm_runtime_get_sync(struct seq_file *s, void *v)
{
	if (fst_device)
		pm_runtime_get_sync(&fst_device->dev);
	else
		seq_puts(s, "fst_device is NULL!\n");

	return 0;
}

static int srdbg_fst_pm_runtime_put_sync(struct seq_file *s, void *v)
{
	if (fst_device)
		pm_runtime_put_sync(&fst_device->dev);
	else
		seq_puts(s, "fst_device is NULL!\n");

	return 0;
}

static int srdbg_fst_stop_suspend_flow(struct seq_file *s, void *v)
{
	unsigned long u;

	if (parse_uls_from_cmd(s, &u, 1) == 1) {
		fst_stop_suspend_flow = !!u;
		fst_update_idle_with_disabled(fst_idle_with_disabled);
	}

	fst_print_info(s, v);

	return 0;
}

static int srdbg_fst_disable_pm_runtime_force_suspend(struct seq_file *s, void *v)
{
	unsigned long u;

	if (parse_uls_from_cmd(s, &u, 1) == 1)
		fst_disable_pm_runtime_force_suspend = !!u;

	fst_print_info(s, v);

	return 0;
}

static int srdbg_fst(struct seq_file *s, void *v)
{
	fst_print_info(s, v);

	return 0;
}

/*
 * srdbg pmops / pmops*
 */

#include <linux/syscore_ops.h>

static struct dev_pm_ops my_pmops;
static struct syscore_ops my_syscoreops;
static notifier_fn_t my_pm_event_suspend;
static notifier_fn_t my_pm_event_resume;

static int pmops_prepare(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.prepare == NULL) ? 0 : my_pmops.prepare(dev);
}

static void pmops_complete(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);

	if (my_pmops.complete != NULL)
		my_pmops.complete(dev);
}

static int pmops_suspend(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.suspend == NULL) ? 0 : my_pmops.suspend(dev);
}

static int pmops_resuem(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.resume == NULL) ? 0 : my_pmops.resume(dev);
}

static int pmops_suspend_late(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.suspend_late == NULL) ? 0 : my_pmops.suspend_late(dev);
}

static int pmops_resuem_early(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.resume_early == NULL) ? 0 : my_pmops.resume_early(dev);
}

static int pmops_suspend_noirq(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.suspend_noirq == NULL) ? 0 : my_pmops.suspend_noirq(dev);
}

static int pmops_resuem_noirq(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.resume_noirq == NULL) ? 0 : my_pmops.resume_noirq(dev);
}

static int pmops_runtime_suspend(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.runtime_suspend == NULL) ? 0 : my_pmops.runtime_suspend(dev);
}

static int pmops_runtime_resume(struct device *dev)
{
	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	return (my_pmops.runtime_resume == NULL) ? 0 : my_pmops.runtime_resume(dev);
}

static const struct dev_pm_ops pmops_pm_ops = {
	.prepare = pmops_prepare,
	.complete = pmops_complete,
	SET_SYSTEM_SLEEP_PM_OPS(pmops_suspend, pmops_resuem)
	SET_LATE_SYSTEM_SLEEP_PM_OPS(pmops_suspend_late, pmops_resuem_early)
	SET_NOIRQ_SYSTEM_SLEEP_PM_OPS(pmops_suspend_noirq, pmops_resuem_noirq)
	SET_RUNTIME_PM_OPS(pmops_runtime_suspend, pmops_runtime_resume, NULL)
};

static int pmops_syscore_suspend(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);
	return (my_syscoreops.suspend == NULL) ? 0 : my_syscoreops.suspend();
}

static void pmops_syscore_resume(void)
{
	pr_err("%s():%d\n", __func__, __LINE__);

	if (my_syscoreops.resume != NULL)
		my_syscoreops.resume();
}

static struct syscore_ops pmops_syscore_ops = {
	.suspend = pmops_syscore_suspend,
	.resume = pmops_syscore_resume,
};

static int pmops_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	pm_runtime_enable(dev);

	return 0;
}

static int pmops_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dev_err(dev, "%s():%d\n", __func__, __LINE__);
	pm_runtime_disable(dev);

	return 0;
}

static struct platform_driver pmops_driver = {
	.probe	= pmops_probe,
	.remove	= pmops_remove,
	.driver	= {
		.name = "srdbg-pmops",
		.pm = &pmops_pm_ops,
	}
};

static int pmops_event_handler(struct notifier_block *nb,
					unsigned long event, void *ptr)
{
	pr_err("%s():%d: event: %lu\n", __func__, __LINE__, event);

	switch (event) {
	case PM_HIBERNATION_PREPARE:
	case PM_SUSPEND_PREPARE:
		/* suspend */
		if (my_pm_event_suspend != NULL)
			return my_pm_event_suspend(nb, event, ptr);

		return NOTIFY_OK;	/* or return NOTIFY_BAD to stop suspend */
	case PM_POST_HIBERNATION:
	case PM_POST_SUSPEND:
		/* resume */
		if (my_pm_event_resume != NULL)
			return my_pm_event_resume(nb, event, ptr);

		break;
	}

	return NOTIFY_DONE;
}

static struct notifier_block pmops_notifier = {
	.notifier_call = pmops_event_handler,
};

static struct platform_device *pmops_device;

static int srdbg_pmops_init(struct seq_file *s, void *v)
{
	int r;

	if (pmops_device) {
		seq_printf(s, "%s(): pmops_device != NULL\n", __func__);
		return 0;
	}

	pmops_device = platform_device_alloc("srdbg-pmops", 0);
	if (!pmops_device) {
		seq_printf(s, "%s(): platform_device_alloc(): NULL\n", __func__);
		return 0;
	}

	r = platform_device_add(pmops_device);
	if (r != 0) {
		seq_printf(s, "%s(): platform_device_add(): %d\n", __func__, r);
		goto pmops_init_put;
	}

	r = platform_driver_register(&pmops_driver);
	if (r != 0) {
		seq_printf(s, "%s(): platform_driver_register(): %d\n", __func__, r);
		goto pmops_init_unreg_dev;
	}

	r = register_pm_notifier(&pmops_notifier);
	if (r != 0) {
		seq_printf(s, "%s(): register_pm_notifier(): %d\n", __func__, r);
		goto pmops_init_unreg_drv;
	}

	register_syscore_ops(&pmops_syscore_ops);

	return 0;

pmops_init_unreg_drv:
	platform_driver_unregister(&pmops_driver);

pmops_init_unreg_dev:
	platform_device_unregister(pmops_device);

pmops_init_put:
	platform_device_put(pmops_device);
	pmops_device = NULL;

	return 0;
}

static int srdbg_pmops_exit(struct seq_file *s, void *v)
{
	if (pmops_device == NULL) {
		seq_printf(s, "%s(): pmops_device == NULL\n", __func__);
		return 0;
	}

	unregister_syscore_ops(&pmops_syscore_ops);
	unregister_pm_notifier(&pmops_notifier);
	platform_driver_unregister(&pmops_driver);
	platform_device_unregister(pmops_device);
	platform_device_put(pmops_device);

	pmops_device = NULL;

	return 0;
}

static struct wakeup_source *pmops_ws;

static void pmops_ws_init(void)
{
	if (pmops_ws != NULL)
		return;

	pmops_ws = wakeup_source_register(NULL, "srdbg_pmops_wake");
}

static void pmops_ws_uninit(void)
{
	if (pmops_ws == NULL)
		return;

	wakeup_source_unregister(pmops_ws);
	pmops_ws = NULL;
}

static int pmops_suspend_wakeup(struct device *dev)
{
	if (pmops_ws == NULL)
		return 0;

#if 0 /* use __pm_wakeup_event() */
	dev_err(dev, "%s():%d: __pm_wakeup_event()\n", __func__, __LINE__);
	__pm_wakeup_event(pmops_ws, 1000);	// keep awake for 1s
#else /* use __pm_stay_awake() */
	dev_err(dev, "%s():%d: __pm_stay_awake()\n", __func__, __LINE__);
	__pm_stay_awake(pmops_ws);	// try to abort suspend
	dev_err(dev, "%s():%d: __pm_relax()\n", __func__, __LINE__);
	__pm_relax(pmops_ws);
#endif

	return 0;
}

static int syscoreops_suspend_wakeup(void)
{
	if (pmops_ws == NULL)
		return 0;

#if 0 /* use __pm_wakeup_event() */
	pr_err("%s():%d: __pm_wakeup_event()\n", __func__, __LINE__);
	__pm_wakeup_event(pmops_ws, 1000);	// keep awake for 1s
#else /* use __pm_stay_awake() */
	pr_err("%s():%d: __pm_stay_awake()\n", __func__, __LINE__);
	__pm_stay_awake(pmops_ws);	// try to abort suspend
	pr_err("%s():%d: __pm_relax()\n", __func__, __LINE__);
	__pm_relax(pmops_ws);
#endif

	return 0;
}

static int pmevent_suspend_wakeup(struct notifier_block *nb,
					unsigned long event, void *ptr)
{
	if (pmops_ws == NULL)
		return NOTIFY_DONE;

#if 0 /* use __pm_wakeup_event() */
	pr_err("%s():%d: __pm_wakeup_event()\n", __func__, __LINE__);
	__pm_wakeup_event(pmops_ws, 1000);	// keep awake for 1s
#else /* use __pm_stay_awake() */
	pr_err("%s():%d: __pm_stay_awake()\n", __func__, __LINE__);
	__pm_stay_awake(pmops_ws);	// try to abort suspend
	pr_err("%s():%d: __pm_relax()\n", __func__, __LINE__);
	__pm_relax(pmops_ws);
#endif

	return NOTIFY_OK;
}

static int pmops_suspend_busy(struct device *dev)
{
	dev_err(dev, "%s():%d: return -EBUSY\n", __func__, __LINE__);
	return -EBUSY;
}

static int syscoreops_suspend_busy(void)
{
	pr_err("%s():%d: return -EBUSY\n", __func__, __LINE__);
	return -EBUSY;
}

static int pmevent_suspend_busy(struct notifier_block *nb,
					unsigned long event, void *ptr)
{
	pr_err("%s():%d: return NOTIFY_BAD\n", __func__, __LINE__);
	return NOTIFY_BAD;
}

static int srdbg_pmops_wakeup_test(struct seq_file *s, void *v)
{
	unsigned long u;

	if (parse_uls_from_cmd(s, &u, 1) == 1) {
		switch (u) {
		case 0:
			my_pm_event_suspend = NULL;
			my_pmops.prepare = NULL;
			my_pmops.suspend = NULL;
			my_pmops.suspend_late = NULL;
			my_pmops.suspend_noirq = NULL;
			my_syscoreops.suspend = NULL;
			break;
		case 1:
			my_pm_event_suspend = pmevent_suspend_wakeup;
			break;
		case 2:
			my_pmops.prepare = pmops_suspend_wakeup;
			break;
		case 3:
			my_pmops.suspend = pmops_suspend_wakeup;
			break;
		case 4:
			my_pmops.suspend_late = pmops_suspend_wakeup;
			break;
		case 5:
			my_pmops.suspend_noirq = pmops_suspend_wakeup;
			break;
		case 6:
			my_syscoreops.suspend = syscoreops_suspend_wakeup;
			break;
		case 11:
			my_pm_event_suspend = pmevent_suspend_busy;
			break;
		case 12:
			my_pmops.prepare = pmops_suspend_busy;
			break;
		case 13:
			my_pmops.suspend = pmops_suspend_busy;
			break;
		case 14:
			my_pmops.suspend_late = pmops_suspend_busy;
			break;
		case 15:
			my_pmops.suspend_noirq = pmops_suspend_busy;
			break;
		case 16:
			my_syscoreops.suspend = syscoreops_suspend_busy;
			break;
		default:
			seq_printf(s, "Unknown test case: %lu\n", u);
			return 0;
		}

		if (u == 0)
			pmops_ws_uninit();
		else
			pmops_ws_init();
	}

	seq_printf(s, "Current settings:\n"
		"my_pm_event_suspend:    %ps\n"
		"my_pmops.prepare:       %ps\n"
		"my_pmops.suspend:       %ps\n"
		"my_pmops.suspend_late:  %ps\n"
		"my_pmops.suspend_noirq: %ps\n"
		"my_syscoreops.suspend:  %ps\n",
		my_pm_event_suspend,
		my_pmops.prepare,
		my_pmops.suspend,
		my_pmops.suspend_late,
		my_pmops.suspend_noirq,
		my_syscoreops.suspend);

	return 0;
}

/*
 * srdbg cmds
 */

static int srdbg_cmds(struct seq_file *s, void *v);

static const struct cmd_fn cmd_fns[] = {
	CMDFN("fst", srdbg_fst),
	CMDFN("fst_init", srdbg_fst_init),
	CMDFN("fst_exit", srdbg_fst_exit),
	CMDFN("fst_pm_runtime_enable", srdbg_fst_pm_runtime_enable),
	CMDFN("fst_pm_runtime_disable", srdbg_fst_pm_runtime_disable),
	CMDFN("fst_pm_runtime_get_sync", srdbg_fst_pm_runtime_get_sync),
	CMDFN("fst_pm_runtime_put_sync", srdbg_fst_pm_runtime_put_sync),
	CMDFN("fst_stop_suspend_flow", srdbg_fst_stop_suspend_flow),
	CMDFN("fst_disable_pm_runtime_force_suspend", srdbg_fst_disable_pm_runtime_force_suspend),
	CMDFN("pmops_init", srdbg_pmops_init),
	CMDFN("pmops_exit", srdbg_pmops_exit),
	CMDFN("pmops_wakeup_test", srdbg_pmops_wakeup_test),
	CMDFN("cmds", srdbg_cmds),
	{}
};

static int srdbg_cmds(struct seq_file *s, void *v)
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

static int __init srdbg_debug_init(void)
{
	return create_debugfs_node(NULL, "srdbg", &idd);
}
module_init(srdbg_debug_init);
