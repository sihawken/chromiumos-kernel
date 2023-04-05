// SPDX-License-Identifier: GPL-2.0-only
/*
 * Kernel-based Virtual Machine driver for Linux
 *
 * Copyright 2016 Red Hat, Inc. and/or its affiliates.
 */
#include <linux/kvm_host.h>
#include <linux/debugfs.h>
#include "lapic.h"

static int vcpu_apic_debug(void *data, u64 *val)
{
	struct kvm_vcpu *vcpu = (struct kvm_vcpu *) data;
	struct kvm_lapic *apic = vcpu->arch.apic;
	struct kvm *kvm = vcpu->kvm;
	struct kvm_apic_map *map = kvm->arch.apic_map;
	u32 i = 0;

	pr_info("[pazz]: vcpu->cpu = %d\n", vcpu->cpu);
	pr_info("[pazz]: vcpu->vcpu_id = %d\n", vcpu->vcpu_id);
	pr_info("[pazz]: xapic_id = %u\n", kvm_xapic_id(apic));
	pr_info("[pazz]: x2apic_id = %u\n", apic->vcpu->vcpu_id);
	pr_info("[pazz]: map->max_apic_id = %u\n", map->max_apic_id);

	for (i = 0; i < map->max_apic_id; ++i) {
		struct kvm_lapic *phys_map = map->phys_map[i];

		if (phys_map == NULL)
			continue;

		pr_info("[pazz]: kvm_xapic_id(map->phys_map[%u]) = %u\n",
			i, kvm_xapic_id(phys_map));

		if (phys_map->vcpu == NULL) {
			pr_err("[pazz]: map->phys_map[%u]->vcpu = NULL\n", i);
		} else {
			pr_info("[pazz]: map->phys_map[%u]->vcpu->vcpu_id = %u\n",
				i, phys_map->vcpu->vcpu_id);
		}
	}

	*val = vcpu->vcpu_id;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(vcpu_apic_debug_fops, vcpu_apic_debug, NULL, "%llu\n");

static int vcpu_get_timer_advance_ns(void *data, u64 *val)
{
	struct kvm_vcpu *vcpu = (struct kvm_vcpu *) data;
	*val = vcpu->arch.apic->lapic_timer.timer_advance_ns;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(vcpu_timer_advance_ns_fops, vcpu_get_timer_advance_ns, NULL, "%llu\n");

static int vcpu_get_tsc_offset(void *data, u64 *val)
{
	struct kvm_vcpu *vcpu = (struct kvm_vcpu *) data;
	*val = vcpu->arch.tsc_offset;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(vcpu_tsc_offset_fops, vcpu_get_tsc_offset, NULL, "%lld\n");

static int vcpu_get_tsc_scaling_ratio(void *data, u64 *val)
{
	struct kvm_vcpu *vcpu = (struct kvm_vcpu *) data;
	*val = vcpu->arch.tsc_scaling_ratio;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(vcpu_tsc_scaling_fops, vcpu_get_tsc_scaling_ratio, NULL, "%llu\n");

static int vcpu_get_tsc_scaling_frac_bits(void *data, u64 *val)
{
	*val = kvm_tsc_scaling_ratio_frac_bits;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(vcpu_tsc_scaling_frac_fops, vcpu_get_tsc_scaling_frac_bits, NULL, "%llu\n");

void kvm_arch_create_vcpu_debugfs(struct kvm_vcpu *vcpu, struct dentry *debugfs_dentry)
{
	debugfs_create_file("tsc-offset", 0444, debugfs_dentry, vcpu,
			    &vcpu_tsc_offset_fops);

	if (lapic_in_kernel(vcpu)) {
		debugfs_create_file("lapic_timer_advance_ns", 0444,
				    debugfs_dentry, vcpu,
				    &vcpu_timer_advance_ns_fops);
		debugfs_create_file("apic_debug", 0444,
				    debugfs_dentry, vcpu,
				    &vcpu_apic_debug_fops);
	}

	if (kvm_has_tsc_control) {
		debugfs_create_file("tsc-scaling-ratio", 0444,
				    debugfs_dentry, vcpu,
				    &vcpu_tsc_scaling_fops);
		debugfs_create_file("tsc-scaling-ratio-frac-bits", 0444,
				    debugfs_dentry, vcpu,
				    &vcpu_tsc_scaling_frac_fops);
	}
}
