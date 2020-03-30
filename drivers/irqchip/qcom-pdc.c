// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2017-2020, The Linux Foundation. All rights reserved.
 */

#include <linux/err.h>
#include <linux/cpu_pm.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/irqchip.h>
#include <linux/irqdomain.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/soc/qcom/irq.h>
#include <linux/spinlock.h>
#include <linux/slab.h>
#include <linux/suspend.h>
#include <linux/types.h>

#define PDC_MAX_IRQS		168
#define PDC_MAX_GPIO_IRQS	256

#define CLEAR_INTR(reg, intr)	(reg & ~(1 << intr))
#define ENABLE_INTR(reg, intr)	(reg | (1 << intr))

#define IRQ_ENABLE_BANK		0x10
#define IRQ_i_CFG		0x110

#define PDC_NO_PARENT_IRQ	~0UL

struct pdc_pin_region {
	u32 pin_base;
	u32 parent_base;
	u32 cnt;
};

struct pdc_pm_data {
	struct cpumask cpus_in_pc;
	spinlock_t pm_lock;
	bool suspend_start;
	bool from_pdc_suspend;
	struct notifier_block pdc_pm_nfb;
	struct notifier_block pdc_cpu_pm_nfb;

	DECLARE_BITMAP(pdc_domain_enabled_irqs, PDC_MAX_IRQS);
	DECLARE_BITMAP(pdc_domain_wake_irqs, PDC_MAX_IRQS);
	DECLARE_BITMAP(pdc_gpio_domain_enabled_irqs, PDC_MAX_GPIO_IRQS);
	DECLARE_BITMAP(pdc_gpio_domain_wake_irqs, PDC_MAX_GPIO_IRQS);

	struct irq_domain *pdc_domain;
	struct irq_domain *pdc_gpio_domain;
};

static DEFINE_RAW_SPINLOCK(pdc_lock);
static void __iomem *pdc_base;
static struct pdc_pin_region *pdc_region;
static int pdc_region_cnt;

static void pdc_reg_write(int reg, u32 i, u32 val)
{
	writel_relaxed(val, pdc_base + reg + i * sizeof(u32));
}

static u32 pdc_reg_read(int reg, u32 i)
{
	return readl_relaxed(pdc_base + reg + i * sizeof(u32));
}

static int qcom_pdc_gic_get_irqchip_state(struct irq_data *d,
					  enum irqchip_irq_state which,
					  bool *state)
{
	if (d->hwirq == GPIO_NO_WAKE_IRQ)
		return 0;

	return irq_chip_get_parent_state(d, which, state);
}

static int qcom_pdc_gic_set_irqchip_state(struct irq_data *d,
					  enum irqchip_irq_state which,
					  bool value)
{
	if (d->hwirq == GPIO_NO_WAKE_IRQ)
		return 0;

	return irq_chip_set_parent_state(d, which, value);
}

static void pdc_enable_intr(struct irq_data *d, bool on)
{
	int pin_out = d->hwirq;
	u32 index, mask;
	u32 enable;

	index = pin_out / 32;
	mask = pin_out % 32;

	raw_spin_lock(&pdc_lock);
	enable = pdc_reg_read(IRQ_ENABLE_BANK, index);
	enable = on ? ENABLE_INTR(enable, mask) : CLEAR_INTR(enable, mask);
	pdc_reg_write(IRQ_ENABLE_BANK, index, enable);
	raw_spin_unlock(&pdc_lock);
}

static void qcom_pdc_gic_disable(struct irq_data *d)
{
	struct pdc_pm_data *p;

	if (d->hwirq == GPIO_NO_WAKE_IRQ)
		return;

	p = irq_data_get_irq_chip_data(d);
	if (!p->from_pdc_suspend) {
		if (irq_domain_qcom_handle_wakeup(d->domain))
			clear_bit(d->hwirq, p->pdc_gpio_domain_enabled_irqs);
		else
			clear_bit(d->hwirq, p->pdc_domain_enabled_irqs);
	}

	pdc_enable_intr(d, false);
	irq_chip_disable_parent(d);
}

static void qcom_pdc_gic_enable(struct irq_data *d)
{
	struct pdc_pm_data *p;

	if (d->hwirq == GPIO_NO_WAKE_IRQ)
		return;

	p = irq_data_get_irq_chip_data(d);
	if (!p->from_pdc_suspend) {
		if (irq_domain_qcom_handle_wakeup(d->domain))
			set_bit(d->hwirq, p->pdc_gpio_domain_enabled_irqs);
		else
			set_bit(d->hwirq, p->pdc_domain_enabled_irqs);
	}

	pdc_enable_intr(d, true);
	irq_chip_enable_parent(d);
}

static void qcom_pdc_gic_mask(struct irq_data *d)
{
	if (d->hwirq == GPIO_NO_WAKE_IRQ)
		return;

	irq_chip_mask_parent(d);
}

static void qcom_pdc_gic_unmask(struct irq_data *d)
{
	if (d->hwirq == GPIO_NO_WAKE_IRQ)
		return;

	irq_chip_unmask_parent(d);
}

/*
 * GIC does not handle falling edge or active low. To allow falling edge and
 * active low interrupts to be handled at GIC, PDC has an inverter that inverts
 * falling edge into a rising edge and active low into an active high.
 * For the inverter to work, the polarity bit in the IRQ_CONFIG register has to
 * set as per the table below.
 * Level sensitive active low    LOW
 * Rising edge sensitive         NOT USED
 * Falling edge sensitive        LOW
 * Dual Edge sensitive           NOT USED
 * Level sensitive active High   HIGH
 * Falling Edge sensitive        NOT USED
 * Rising edge sensitive         HIGH
 * Dual Edge sensitive           HIGH
 */
enum pdc_irq_config_bits {
	PDC_LEVEL_LOW		= 0b000,
	PDC_EDGE_FALLING	= 0b010,
	PDC_LEVEL_HIGH		= 0b100,
	PDC_EDGE_RISING		= 0b110,
	PDC_EDGE_DUAL		= 0b111,
};

/**
 * qcom_pdc_gic_set_wake: Mark IRQ as wakeup capable
 *
 * @d: the interrupt data
 * @on: enable or disable wakeup capability
 *
 * Mark IRQ as wake up capable at either pdc_domain or pdc_gpio_domain.
 * This will be used when entering to suspend where if any wakeup capable
 * IRQ is already disabled in SW, such IRQ needs to be re-enabled at HW.
 */
static int qcom_pdc_gic_set_wake(struct irq_data *d, unsigned int on)
{
	struct pdc_pm_data *p;

	if (d->hwirq == GPIO_NO_WAKE_IRQ)
		return 0;

	p = irq_data_get_irq_chip_data(d);
	if (on) {
		if (irq_domain_qcom_handle_wakeup(d->domain))
			set_bit(d->hwirq, p->pdc_gpio_domain_wake_irqs);
		else
			set_bit(d->hwirq, p->pdc_domain_wake_irqs);
	} else {
		if (irq_domain_qcom_handle_wakeup(d->domain))
			clear_bit(d->hwirq, p->pdc_gpio_domain_wake_irqs);
		else
			clear_bit(d->hwirq, p->pdc_domain_wake_irqs);
	}

	return irq_chip_set_wake_parent(d, on);
}

/**
 * qcom_pdc_gic_set_type: Configure PDC for the interrupt
 *
 * @d: the interrupt data
 * @type: the interrupt type
 *
 * If @type is edge triggered, forward that as Rising edge as PDC
 * takes care of converting falling edge to rising edge signal
 * If @type is level, then forward that as level high as PDC
 * takes care of converting falling edge to rising edge signal
 */
static int qcom_pdc_gic_set_type(struct irq_data *d, unsigned int type)
{
	int pin_out = d->hwirq;
	enum pdc_irq_config_bits pdc_type;

	if (pin_out == GPIO_NO_WAKE_IRQ)
		return 0;

	switch (type) {
	case IRQ_TYPE_EDGE_RISING:
		pdc_type = PDC_EDGE_RISING;
		break;
	case IRQ_TYPE_EDGE_FALLING:
		pdc_type = PDC_EDGE_FALLING;
		type = IRQ_TYPE_EDGE_RISING;
		break;
	case IRQ_TYPE_EDGE_BOTH:
		pdc_type = PDC_EDGE_DUAL;
		type = IRQ_TYPE_EDGE_RISING;
		break;
	case IRQ_TYPE_LEVEL_HIGH:
		pdc_type = PDC_LEVEL_HIGH;
		break;
	case IRQ_TYPE_LEVEL_LOW:
		pdc_type = PDC_LEVEL_LOW;
		type = IRQ_TYPE_LEVEL_HIGH;
		break;
	default:
		WARN_ON(1);
		return -EINVAL;
	}

	pdc_reg_write(IRQ_i_CFG, pin_out, pdc_type);

	return irq_chip_set_type_parent(d, type);
}

static struct irq_chip qcom_pdc_gic_chip = {
	.name			= "PDC",
	.irq_eoi		= irq_chip_eoi_parent,
	.irq_mask		= qcom_pdc_gic_mask,
	.irq_unmask		= qcom_pdc_gic_unmask,
	.irq_disable		= qcom_pdc_gic_disable,
	.irq_enable		= qcom_pdc_gic_enable,
	.irq_get_irqchip_state	= qcom_pdc_gic_get_irqchip_state,
	.irq_set_irqchip_state	= qcom_pdc_gic_set_irqchip_state,
	.irq_retrigger		= irq_chip_retrigger_hierarchy,
	.irq_set_wake		= qcom_pdc_gic_set_wake,
	.irq_set_type		= qcom_pdc_gic_set_type,
	.flags			= IRQCHIP_MASK_ON_SUSPEND |
				  IRQCHIP_SET_TYPE_MASKED,
	.irq_set_vcpu_affinity	= irq_chip_set_vcpu_affinity_parent,
	.irq_set_affinity	= irq_chip_set_affinity_parent,
};

static struct irq_data *pdc_find_irq_data(struct irq_domain *domain,
					  int wake_irq)
{
	int irq = irq_find_mapping(domain, wake_irq);
	struct irq_desc *desc = irq_to_desc(irq);

	return &desc->irq_data;
}

/**
 * pdc_suspend: Enable IRQs marked for wakeup
 *
 * @p: pdc_pm_data
 *
 * The SW expects that an IRQ that's disabled with disable_irq() can still
 * wake the system from sleep states such as "suspend to RAM", if it has
 * been marked for wakeup.
 *
 * While the SW may choose to differ status for "wake" and "enabled" interrupts,
 * its not the case with HW. There is no dedicated config in HW to differ "wake"
 * and "enabled". Same is case for PDC's parent irq_chip (ARM GIC) which has
 * only GICD_ISENABLER to indicate "enabled" or "disabled" status.
 *
 * So, the HW ONLY understands either "enabled" or "disabled".
 * The final status in HW should be an "OR" of "enable" and "wake" status.
 * i.e. PDC (and GIC) irq enable in HW = irq enable | irq wake in SW
 */
static void pdc_suspend(struct pdc_pm_data *p)
{
	int wake_irq;
	bool enabled;
	struct irq_data *d;

	p->from_pdc_suspend = true;
	for_each_set_bit(wake_irq, p->pdc_domain_wake_irqs, PDC_MAX_IRQS) {
		enabled = test_bit(wake_irq, p->pdc_domain_enabled_irqs);
		if (!enabled) {
			d = pdc_find_irq_data(p->pdc_domain, wake_irq);

			pdc_enable_intr(d, true);
			irq_chip_enable_parent(d);
		}
	}

	for_each_set_bit(wake_irq, p->pdc_gpio_domain_wake_irqs,
			 PDC_MAX_GPIO_IRQS) {
		enabled = test_bit(wake_irq, p->pdc_gpio_domain_enabled_irqs);
		if (!enabled) {
			d = pdc_find_irq_data(p->pdc_gpio_domain, wake_irq);

			irq_chip_enable_parent(d);
		}
	}
}

static void pdc_resume(struct pdc_pm_data *p)
{
	int wake_irq;
	bool enabled, pending;
	struct irq_data *d;

	for_each_set_bit(wake_irq, p->pdc_domain_wake_irqs, PDC_MAX_IRQS) {
		enabled = test_bit(wake_irq, p->pdc_domain_enabled_irqs);
		if (!enabled) {
			d = pdc_find_irq_data(p->pdc_domain, wake_irq);

			pdc_enable_intr(d, false);
			irq_chip_disable_parent(d);
		}
	}

	for_each_set_bit(wake_irq, p->pdc_gpio_domain_wake_irqs,
			 PDC_MAX_GPIO_IRQS) {
		enabled = test_bit(wake_irq, p->pdc_gpio_domain_enabled_irqs);
		if (!enabled) {
			d = pdc_find_irq_data(p->pdc_gpio_domain, wake_irq);

			/*
			 * When the drivers invoke enablie_irq() on a GPIO IRQ,
			 * the pending interrupt gets cleared at GIC before
			 * enabling it from msm_gpio_irq_enable(). So CPU will
			 * never see pending IRQ after resume if we disable them
			 * here.
			 *
			 * If wakeup is due to GPIO interrupt do not disable it.
			 * By not disabling, The IRQ will be delivered to CPU
			 * and when driver invokes enable_irq(), The softirq
			 * tasklet does resend_irqs() to call irq handler.
			 */
			irq_chip_get_parent_state(d, IRQCHIP_STATE_PENDING,
						  &pending);
			if (pending) {
				pending = false;
				continue;
			}

			irq_chip_disable_parent(d);
		}
	}
	p->from_pdc_suspend = false;
}

static int pdc_cpu_pm_callback(struct notifier_block *nfb,
			       unsigned long action, void *v)
{
	struct pdc_pm_data *p = container_of(nfb, struct pdc_pm_data,
					     pdc_cpu_pm_nfb);
	unsigned long flags;

	if (!p->suspend_start)
		return NOTIFY_OK;

	spin_lock_irqsave(&p->pm_lock, flags);
	switch (action) {
	case CPU_PM_ENTER:
		cpumask_set_cpu(raw_smp_processor_id(), &p->cpus_in_pc);
		if (cpumask_equal(&p->cpus_in_pc, cpu_online_mask))
			pdc_suspend(p);
		break;
	case CPU_PM_ENTER_FAILED:
	case CPU_PM_EXIT:
		if (cpumask_equal(&p->cpus_in_pc, cpu_online_mask))
			pdc_resume(p);
		cpumask_clear_cpu(raw_smp_processor_id(), &p->cpus_in_pc);
		break;
	}
	spin_unlock_irqrestore(&p->pm_lock, flags);

	return NOTIFY_OK;
}

static int pdc_pm_callback(struct notifier_block *nfb,
			   unsigned long event, void *unused)
{
	struct pdc_pm_data *p = container_of(nfb, struct pdc_pm_data,
					     pdc_pm_nfb);
	switch (event) {
	case PM_SUSPEND_PREPARE:
		p->suspend_start = true;
		break;
	case PM_POST_SUSPEND:
		p->suspend_start = false;
		break;
	}

	return NOTIFY_OK;
}

static irq_hw_number_t get_parent_hwirq(int pin)
{
	int i;
	struct pdc_pin_region *region;

	for (i = 0; i < pdc_region_cnt; i++) {
		region = &pdc_region[i];
		if (pin >= region->pin_base &&
		    pin < region->pin_base + region->cnt)
			return (region->parent_base + pin - region->pin_base);
	}

	return PDC_NO_PARENT_IRQ;
}

static int qcom_pdc_translate(struct irq_domain *d, struct irq_fwspec *fwspec,
			      unsigned long *hwirq, unsigned int *type)
{
	if (is_of_node(fwspec->fwnode)) {
		if (fwspec->param_count != 2)
			return -EINVAL;

		*hwirq = fwspec->param[0];
		*type = fwspec->param[1] & IRQ_TYPE_SENSE_MASK;
		return 0;
	}

	return -EINVAL;
}

static int qcom_pdc_alloc(struct irq_domain *domain, unsigned int virq,
			  unsigned int nr_irqs, void *data)
{
	struct irq_fwspec *fwspec = data;
	struct irq_fwspec parent_fwspec;
	irq_hw_number_t hwirq, parent_hwirq;
	unsigned int type;
	int ret;

	ret = qcom_pdc_translate(domain, fwspec, &hwirq, &type);
	if (ret)
		return ret;

	ret  = irq_domain_set_hwirq_and_chip(domain, virq, hwirq,
					     &qcom_pdc_gic_chip,
					     domain->host_data);
	if (ret)
		return ret;

	parent_hwirq = get_parent_hwirq(hwirq);
	if (parent_hwirq == PDC_NO_PARENT_IRQ)
		return 0;

	if (type & IRQ_TYPE_EDGE_BOTH)
		type = IRQ_TYPE_EDGE_RISING;

	if (type & IRQ_TYPE_LEVEL_MASK)
		type = IRQ_TYPE_LEVEL_HIGH;

	parent_fwspec.fwnode      = domain->parent->fwnode;
	parent_fwspec.param_count = 3;
	parent_fwspec.param[0]    = 0;
	parent_fwspec.param[1]    = parent_hwirq;
	parent_fwspec.param[2]    = type;

	return irq_domain_alloc_irqs_parent(domain, virq, nr_irqs,
					    &parent_fwspec);
}

static const struct irq_domain_ops qcom_pdc_ops = {
	.translate	= qcom_pdc_translate,
	.alloc		= qcom_pdc_alloc,
	.free		= irq_domain_free_irqs_common,
};

static int qcom_pdc_gpio_alloc(struct irq_domain *domain, unsigned int virq,
			       unsigned int nr_irqs, void *data)
{
	struct irq_fwspec *fwspec = data;
	struct irq_fwspec parent_fwspec;
	irq_hw_number_t hwirq, parent_hwirq;
	unsigned int type;
	int ret;

	ret = qcom_pdc_translate(domain, fwspec, &hwirq, &type);
	if (ret)
		return ret;

	ret = irq_domain_set_hwirq_and_chip(domain, virq, hwirq,
					    &qcom_pdc_gic_chip,
					    domain->host_data);
	if (ret)
		return ret;

	if (hwirq == GPIO_NO_WAKE_IRQ)
		return 0;

	parent_hwirq = get_parent_hwirq(hwirq);
	if (parent_hwirq == PDC_NO_PARENT_IRQ)
		return 0;

	if (type & IRQ_TYPE_EDGE_BOTH)
		type = IRQ_TYPE_EDGE_RISING;

	if (type & IRQ_TYPE_LEVEL_MASK)
		type = IRQ_TYPE_LEVEL_HIGH;

	parent_fwspec.fwnode      = domain->parent->fwnode;
	parent_fwspec.param_count = 3;
	parent_fwspec.param[0]    = 0;
	parent_fwspec.param[1]    = parent_hwirq;
	parent_fwspec.param[2]    = type;

	return irq_domain_alloc_irqs_parent(domain, virq, nr_irqs,
					    &parent_fwspec);
}

static int qcom_pdc_gpio_domain_select(struct irq_domain *d,
				       struct irq_fwspec *fwspec,
				       enum irq_domain_bus_token bus_token)
{
	return bus_token == DOMAIN_BUS_WAKEUP;
}

static const struct irq_domain_ops qcom_pdc_gpio_ops = {
	.select		= qcom_pdc_gpio_domain_select,
	.alloc		= qcom_pdc_gpio_alloc,
	.free		= irq_domain_free_irqs_common,
};

static int pdc_setup_pin_mapping(struct device_node *np)
{
	int ret, n;

	n = of_property_count_elems_of_size(np, "qcom,pdc-ranges", sizeof(u32));
	if (n <= 0 || n % 3)
		return -EINVAL;

	pdc_region_cnt = n / 3;
	pdc_region = kcalloc(pdc_region_cnt, sizeof(*pdc_region), GFP_KERNEL);
	if (!pdc_region) {
		pdc_region_cnt = 0;
		return -ENOMEM;
	}

	for (n = 0; n < pdc_region_cnt; n++) {
		ret = of_property_read_u32_index(np, "qcom,pdc-ranges",
						 n * 3 + 0,
						 &pdc_region[n].pin_base);
		if (ret)
			return ret;
		ret = of_property_read_u32_index(np, "qcom,pdc-ranges",
						 n * 3 + 1,
						 &pdc_region[n].parent_base);
		if (ret)
			return ret;
		ret = of_property_read_u32_index(np, "qcom,pdc-ranges",
						 n * 3 + 2,
						 &pdc_region[n].cnt);
		if (ret)
			return ret;
	}

	return 0;
}

static int qcom_pdc_init(struct device_node *node, struct device_node *parent)
{
	struct pdc_pm_data *p;
	struct irq_domain *parent_domain;
	int ret;

	pdc_base = of_iomap(node, 0);
	if (!pdc_base) {
		pr_err("%pOF: unable to map PDC registers\n", node);
		return -ENXIO;
	}

	p = kzalloc(sizeof(struct pdc_pm_data), GFP_KERNEL);
	if (!p)
		return -ENOMEM;

	parent_domain = irq_find_host(parent);
	if (!parent_domain) {
		pr_err("%pOF: unable to find PDC's parent domain\n", node);
		ret = -ENXIO;
		goto fail;
	}

	ret = pdc_setup_pin_mapping(node);
	if (ret) {
		pr_err("%pOF: failed to init PDC pin-hwirq mapping\n", node);
		goto fail;
	}

	p->pdc_domain = irq_domain_create_hierarchy(parent_domain, 0,
						    PDC_MAX_IRQS,
						    of_fwnode_handle(node),
						    &qcom_pdc_ops, p);
	if (!p->pdc_domain) {
		pr_err("%pOF: GIC domain add failed\n", node);
		ret = -ENOMEM;
		goto fail;
	}

	p->pdc_gpio_domain = irq_domain_create_hierarchy(parent_domain,
					IRQ_DOMAIN_FLAG_QCOM_PDC_WAKEUP,
					PDC_MAX_GPIO_IRQS,
					of_fwnode_handle(node),
					&qcom_pdc_gpio_ops, p);
	if (!p->pdc_gpio_domain) {
		pr_err("%pOF: PDC domain add failed for GPIO domain\n", node);
		ret = -ENOMEM;
		goto remove;
	}

	irq_domain_update_bus_token(p->pdc_gpio_domain, DOMAIN_BUS_WAKEUP);

	/* Register for PM-transition events */
	p->pdc_pm_nfb.notifier_call = pdc_pm_callback;
	ret = register_pm_notifier(&p->pdc_pm_nfb);
	if (ret)
		goto remove;

	spin_lock_init(&p->pm_lock);

	/* Register for CPU PM notifications */
	p->pdc_cpu_pm_nfb.notifier_call = pdc_cpu_pm_callback;
	cpu_pm_register_notifier(&p->pdc_cpu_pm_nfb);

	return 0;

remove:
	irq_domain_remove(p->pdc_domain);
fail:
	kfree(p);
	kfree(pdc_region);
	iounmap(pdc_base);
	return ret;
}

IRQCHIP_DECLARE(qcom_pdc, "qcom,pdc", qcom_pdc_init);
