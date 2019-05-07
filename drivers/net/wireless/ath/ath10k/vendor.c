// SPDX-License-Identifier: ISC
/*
 * Copyright (c) 2019, The Linux Foundation. All rights reserved.
 */

#include <net/netlink.h>

#include "mac.h"
#include "debug.h"
#include "vendor.h"

static const struct nla_policy
sar_limits_policy[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_MAX + 1] = {
	[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SAR_ENABLE] = {.type = NLA_U32},
	[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_NUM_SPECS] = {.type = NLA_U32},
	[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_BAND] = {.type = NLA_U32},
	[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_CHAIN] = {.type = NLA_U32},
	[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_MODULATION] = {.type = NLA_U32},
	[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_POWER_LIMIT] = {.type = NLA_U32},
	[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_POWER_LIMIT_INDEX] = {.type = NLA_U32},
};

static int ath10k_vendor_set_dynamic_sar_power_limits(struct wiphy *wiphy,
						      struct wireless_dev *wdev,
						      const void *data,
						      int data_len)
{
	int rem;
	struct ieee80211_hw *hw = wiphy_to_ieee80211_hw(wiphy);
	struct ath10k *ar = hw->priv;
	struct nlattr *spec[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_MAX + 1];
	struct nlattr *tb[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_MAX + 1];
	struct nlattr *spec_list;
	u32 limit;
	enum nl80211_band band;
	bool sar_valid = false;

	if (!ar->hw_params.dynamic_sar_support)
		return -ENOTSUPP;

	if (nla_parse(tb, QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_MAX, data, data_len,
		      sar_limits_policy, NULL)) {
		ath10k_warn(ar, "invalid SAR attr\n");
		return -EINVAL;
	}

	if (!tb[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC]) {
		ath10k_warn(ar, "invalid SAR specification list\n");
		return -EINVAL;
	}

	nla_for_each_nested(spec_list, tb[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC], rem) {
		if (nla_parse(spec,
			      QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_MAX,
			      nla_data(spec_list),
			      nla_len(spec_list),
			      sar_limits_policy,
			      NULL)) {
			ath10k_warn(ar, "nla_parse failed for SAR Spec list\n");
			return -EINVAL;
		}

		if (spec[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_POWER_LIMIT]) {
			limit = nla_get_u32(
				spec[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_POWER_LIMIT]);
		} else {
			ath10k_warn(ar, "not have spec power limit\n");
			return -EINVAL;
		}

		if (spec[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_BAND]) {
			band = nla_get_u32(
				spec[QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_BAND]);
		} else {
			if (limit <= ar->hw_max_tx_power) {
				ar->tx_power_2g_limit = limit;
				ar->tx_power_5g_limit = limit;
				sar_valid = true;
				break;
			}
		}

		sar_valid = true;
		if (band == NL80211_BAND_2GHZ && limit <= ar->hw_max_tx_power)
			ar->tx_power_2g_limit = limit;
		else if (band == NL80211_BAND_5GHZ && limit <= ar->hw_max_tx_power)
			ar->tx_power_5g_limit = limit;
	}

	if (sar_valid)
		ath10k_mac_set_sar_power_limit(ar);

	return 0;
}

static const struct wiphy_vendor_command ath10k_vendor_commands[] = {
	{
		.info = {
			.vendor_id = QCA_NL80211_VENDOR_ID,
			.subcmd = QCA_NL80211_VENDOR_SUBCMD_SET_SAR_LIMITS,
		},
		.flags = WIPHY_VENDOR_CMD_NEED_WDEV |
			 WIPHY_VENDOR_CMD_NEED_RUNNING,
		.doit = ath10k_vendor_set_dynamic_sar_power_limits,
	}
};

void ath10k_vendor_register(struct ath10k *ar)
{
	ar->hw->wiphy->vendor_commands = ath10k_vendor_commands;
	ar->hw->wiphy->n_vendor_commands = ARRAY_SIZE(ath10k_vendor_commands);
}

