// SPDX-License-Identifier: GPL-2.0-only
/*
 * KVM Uclamp service driver
 * Copyright (C) 2022, Google LLC
 */

#include <linux/arm-smccc.h>
#include <linux/cache.h>
#include <linux/init.h>
#include <linux/lockdep.h>

#include <asm/arch_timer.h>
#include <asm/hypervisor.h>

enum {
	KVM_PRESSURE_INIT = 0,
	KVM_PRESSURE_SUPPORTED,
	KVM_PRESSURE_UNSUPPORTED,
};

static int kvm_get_pressure_support __ro_after_init;

/* Store per-cpu current pressure */
//static DEFINE_PER_CPU(u64, current_cpu_pressure);

static int __init kvm_arch_cpu_pressure_init(void)
{
	int ret;

	/* Check whether the host supports this service at first. */
	ret = kvm_arm_hyp_service_available(ARM_SMCCC_KVM_FUNC_GET_PRESSURE);
	if (ret <= 0)
		kvm_get_pressure_support = KVM_PRESSURE_UNSUPPORTED;
	else
		kvm_get_pressure_support = KVM_PRESSURE_SUPPORTED;

	return 0;
}
late_initcall(kvm_arch_cpu_pressure_init);

static bool kvm_support_get_pressure(void)
{
	return kvm_get_pressure_support == KVM_PRESSURE_SUPPORTED;
}

// TODO: migration support

/* Caller must ensure the preemption is disabled. */
unsigned long arch_kvm_get_cpu_pressure(int cpu)
{
	struct arm_smccc_res hvc_res;

	// TODO: rate_limit and use cache
	if (!kvm_support_get_pressure())
		return 0;

	arm_smccc_1_1_invoke(ARM_SMCCC_VENDOR_HYP_KVM_GET_PRESSURE_FUNC_ID,
			     cpu, &hvc_res);

	return hvc_res.a0;
}
