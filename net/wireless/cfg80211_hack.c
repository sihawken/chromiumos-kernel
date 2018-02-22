/*
 * Copyright (C) 2018 Google, Inc
 */

#include <linux/atomic.h>
#include <linux/export.h>
#include <linux/wireless_hack.h>

static atomic_t cfg80211_locked = ATOMIC_INIT(0);

bool cfg80211_lock_module(void)
{
	return !atomic_add_unless(&cfg80211_locked, 1, 1);
}
EXPORT_SYMBOL(cfg80211_lock_module);

void cfg80211_unlock_module(void)
{
	atomic_dec_if_positive(&cfg80211_locked);
}
EXPORT_SYMBOL(cfg80211_unlock_module);
