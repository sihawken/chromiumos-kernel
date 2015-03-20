#ifndef _LINUX_CHROMEOS_PLATFORM_H
#define _LINUX_CHROMEOS_PLATFORM_H

#include <linux/errno.h>
#include <linux/types.h>

#ifdef CONFIG_CHROMEOS
/*
 * ChromeOS platform support code. Glue layer between higher level functions
 * and per-platform firmware interfaces.
 */

/*
 * Set the taint bit telling firmware that the currently running side needs
 * recovery (or reinstall).
 */
extern int chromeos_set_need_recovery(void);

/*
 * Get or set the flag bit telling that the TPM was interrupted in the middle
 * of a command in the first 30s after boot.  (Most likely not a real attack,
 * but the TPM doesn't know the intent.)  Return 0 for success, or a negative
 * error code.
 */
extern int chromeos_get_tpm_attack_flag(int *flag);
extern int chromeos_set_tpm_attack_flag(int flag);

#else

static inline int chromeos_set_need_recovery(void)
{
	return -ENODEV;
}

static inline int chromeos_get_tpm_attack_flag(void)
{
	return -ENOSYS;
}

static inline int chromeos_set_tpm_attack_flag(void)
{
	return -ENOSYS;
}
#endif /* CONFIG_CHROMEOS */

#endif /* _LINUX_CHROMEOS_PLATFORM_H */
