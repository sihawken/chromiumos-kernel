// SPDX-License-Identifier: GPL-2.0-only
/*
 * KVM Uclamp service driver
 * Copyright (C) 2022, Google LLC
 */

#include <linux/arm-smccc.h>
#include <linux/init.h>
#include <linux/uclamp_kvm.h>
#include <linux/sysctl.h>

#include <asm/arch_timer.h>
#include <asm/hypervisor.h>

enum {
	KVM_UCLAMP_INIT = 0,
	KVM_UCLAMP_SUPPORTED,
	KVM_UCLAMP_UNSUPPORTED,
};

struct uclamp_value {
	u32 min;
	u32 max;
};

static int kvm_arch_uclamp_support __ro_after_init;
/* Store per-vcpu current uclamp values */
static DEFINE_PER_CPU(struct uclamp_value, current_uclamp);

#ifdef CONFIG_SYSCTL
static unsigned int kvm_arch_uclamp_sysctl __read_mostly;
static struct ctl_table kvm_uclamp_sysctls[] = {
	{
		.procname	= "sched_util_clamp_sync_host",
		.data		= &kvm_arch_uclamp_sysctl,
		.maxlen		= sizeof(unsigned int),
		.mode		= 0644,
		.proc_handler	= proc_dointvec,
	},
	{}
};

static void __init kvm_arch_uclamp_sysctl_init(void)
{
	// Enable KVM uclamp sync by default.
	kvm_arch_uclamp_sysctl = 1;
	register_sysctl("kernel", kvm_uclamp_sysctls);
}

static void __kvm_arch_set_vcpu_uclamp(u32 min, u32 max);

bool kvm_arch_uclamp_supported(void)
{
	if (unlikely(!kvm_arch_uclamp_sysctl)) {
		/* Reset current uclamp IF it has been changed. */
		__kvm_arch_set_vcpu_uclamp(0, 0);
		return 0;
	} else
		return 1;
}
#else
#define kvm_arch_uclamp_sysctl_init() do { } while (0)
bool kvm_arch_uclamp_supported(void)
{
	return kvm_arch_uclamp_support == KVM_UCLAMP_SUPPORTED;
}
#endif

static int __init kvm_arch_uclamp_init(void)
{
	int ret;

	/* Check whether the host supports this service at first. */
	ret = kvm_arm_hyp_service_available(ARM_SMCCC_KVM_FUNC_UCLAMP);
	if (ret <= 0) {
		kvm_arch_uclamp_support = KVM_UCLAMP_UNSUPPORTED;
		return 0;
	}
	kvm_arch_uclamp_support = KVM_UCLAMP_SUPPORTED;

	kvm_arch_uclamp_sysctl_init();

	return 0;
}
late_initcall(kvm_arch_uclamp_init);

static void __kvm_arch_set_vcpu_uclamp(u32 min, u32 max)
{
	struct arm_smccc_res hvc_res;
	struct uclamp_value *uc;

	preempt_disable();

	uc = this_cpu_ptr(&current_uclamp);
	/* If the uclamp values are not changed, skip calling the host. */
	if (uc->min == min && uc->max == max)
		goto out;

	arm_smccc_1_1_invoke(ARM_SMCCC_VENDOR_HYP_KVM_UCLAMP_FUNC_ID,
			     min, max, &hvc_res);
	uc->min = min;
	uc->max = max;
out:
	preempt_enable();
}

void kvm_arch_set_vcpu_uclamp(u32 min, u32 max)
{
	/* If the uclamp values are not changed, skip calling the host. */
	if (!kvm_arch_uclamp_supported())
		return;

	__kvm_arch_set_vcpu_uclamp(min, max);
}
