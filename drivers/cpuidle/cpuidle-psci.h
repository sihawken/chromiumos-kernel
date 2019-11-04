/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __CPUIDLE_PSCI_H
#define __CPUIDLE_PSCI_H

#include <linux/cpuidle.h>

struct device_node;

void psci_set_domain_state(u32 state);
int __init psci_dt_parse_state_node(struct device_node *np, u32 *state);
int psci_enter_domain_idle_state(struct cpuidle_device *dev,
			  struct cpuidle_driver *drv, int idx);

#ifdef CONFIG_PM_GENERIC_DOMAINS_OF
struct device *psci_dt_attach_cpu(int cpu);
int psci_dt_pm_domains_parse_states(struct cpuidle_driver *drv,
				    struct device_node *cpu_node,
				    u32 *psci_states);
#else
static inline struct device *psci_dt_attach_cpu(int cpu) { return NULL; }
static inline int psci_dt_pm_domains_parse_states(
					struct cpuidle_driver *drv,
					struct device_node *cpu_node,
					u32 *psci_states) { return 0; }
#endif

#endif /* __CPUIDLE_PSCI_H */
