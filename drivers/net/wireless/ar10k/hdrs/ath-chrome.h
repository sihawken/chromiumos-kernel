#ifndef __ATH_CHROME
#define __ATH_CHROME
/* This file is pre-included from the Makefile (cc command line) */

#include <linux/completion.h>
#include <linux/list.h>
#include <linux/device.h>
#include <linux/pci.h>
#include <linux/netdevice.h>
#include <linux/list_nulls.h>
#include <linux/mm.h>

#if 0
#include <backports/backport-include/linux/completion.h>
#include <backports/backport-include/linux/list.h>
#include <backports/backport-include/linux/device.h>
#include <backports/backport-include/linux/pci.h>
#include <backports/backport-include/linux/netdevice.h>
#include <backports/backport-include/linux/list_nulls.h>
#include <backports/backport-include/linux/mm.h>
#endif

#include <linux/version.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/idr.h>

/* get the CPTCFG_* preprocessor symbols */
#include <hdrs/config.h>

#ifdef CONFIG_NL80211_TESTMODE
#define CPTCFG_NL80211_TESTMODE 1
#endif

/* mac80211 & backport */
#include <hdrs/mac80211-exp.h>
#include <hdrs/ieee80211.h>
#include <hdrs/mac80211-bp.h>
/* need to include mac80211 here, otherwise we get the regular kernel one */
#include <hdrs/mac80211.h>
/* ar10k_ath exports */
#include <hdrs/ath-exp.h>

/* PCI compat stuff not needed for this kernel */
#define compat_pci_suspend(fn)
#define compat_pci_resume(fn)

/* this might not be there */
#ifndef ETH_P_802_3_MIN
#define ETH_P_802_3_MIN 0x0600
#endif

#if LINUX_VERSION_CODE < KERNEL_VERSION(3,9,0)
/* backport IDR APIs */
static inline void ar10k_idr_destroy(struct idr *idp)
{
	idr_remove_all(idp);
	idr_destroy(idp);
}
#define idr_destroy(idp) ar10k_idr_destroy(idp)

static inline int idr_alloc(struct idr *idr, void *ptr, int start, int end,
			    gfp_t gfp_mask)
{
	int id, ret;

	do {
		if (!idr_pre_get(idr, gfp_mask))
			return -ENOMEM;
		ret = idr_get_new_above(idr, ptr, start, &id);
		if (!ret && id > end) {
			idr_remove(idr, id);
			ret = -ENOSPC;
		}
	} while (ret == -EAGAIN);

	return ret ? ret : id;
}

static inline void idr_preload(gfp_t gfp_mask)
{
}

static inline void idr_preload_end(void)
{
}
#endif /* LINUX_VERSION_CODE < KERNEL_VERSION(3,9,0) */

#define genl_info_snd_portid(__genl_info) (__genl_info->snd_portid)
#define NETLINK_CB_PORTID(__skb) NETLINK_CB(cb->skb).portid

/* implemented in Linux 3.13+ */
static inline struct device *
devm_hwmon_device_register_with_groups(struct device *dev, const char *name,
				       void *drvdata,
				       const struct attribute_group **groups)
{
	return (struct device *)1; /* success */
}

#endif /* __ATH_CHROME */
