/*v
 * ACPI regulator support routines
 *
 */

#ifndef __LINUX_ACPI_REG_H
#define __LINUX_ACPI_REG_H

struct regulator_desc;

#if defined(CONFIG_ACPI)
extern struct regulator_init_data
	*acpi_get_regulator_init_data(struct device *dev,
				const struct regulator_desc *desc);
#else
static inline struct regulator_init_data
	*acpi_get_regulator_init_data(struct device *dev,
				const struct regulator_desc *desc)
{
	return NULL;
}
#endif /* CONFIG_ACPI */

#endif /* __LINUX_ACPI_REG_H */
