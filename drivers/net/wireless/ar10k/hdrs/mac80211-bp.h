#include <linux/if_ether.h>
#include <net/cfg80211.h>
#include <linux/errqueue.h>
#include <generated/utsrelease.h>
/* ipv6_addr_is_multicast moved - include old header */
#include <net/addrconf.h>

/* common backward compat code */

#define BACKPORTS_GIT_TRACKED "chromium:" UTS_RELEASE
#define BACKPORTS_BUILD_TSTAMP __DATE__ " " __TIME__

#ifndef netdev_alloc_pcpu_stats
#define netdev_alloc_pcpu_stats(type)                           \
({                                                              \
        typeof(type) __percpu *pcpu_stats = alloc_percpu(type); \
        if (pcpu_stats) {                                       \
                int i;                                          \
                for_each_possible_cpu(i) {                      \
                        typeof(type) *stat;                     \
                        stat = per_cpu_ptr(pcpu_stats, i);      \
                        u64_stats_init(&stat->syncp);           \
                }                                               \
        }                                                       \
        pcpu_stats;                                             \
})
#endif /* netdev_alloc_pcpu_stats */

#if LINUX_VERSION_CODE < KERNEL_VERSION(3,14,0)
#include "u64_stats_sync.h"

struct pcpu_sw_netstats {
        u64     rx_packets;
        u64     rx_bytes;
        u64     tx_packets;
        u64     tx_bytes;
        struct u64_stats_sync   syncp;
};

#define netdev_tstats(dev)      ((struct pcpu_sw_netstats *)dev->ml_priv)
#define netdev_assign_tstats(dev, e)    dev->ml_priv = (e);
#else
#define netdev_tstats(dev)      dev->tstats
#define netdev_assign_tstats(dev, e)    dev->tstats = (e);
#endif /* LINUX_VERSION_CODE < KERNEL_VERSION(3,14,0) */

#ifndef BIT_ULL
#define BIT_ULL(nr) (1ULL << (nr))
#endif

static inline void netdev_attach_ops(struct net_device *dev,
				     const struct net_device_ops *ops)
{
	dev->netdev_ops = ops;
}

#define WIPHY_FLAG_HAS_CHANNEL_SWITCH 0

#define WIPHY_PARAM_DYN_ACK		(1 << 5)

#define mc_addr(ha)	(ha)->addr

#define NL80211_FEATURE_STATIC_SMPS		(1 << 24)
#define NL80211_FEATURE_DYNAMIC_SMPS		(1 << 25)
#define NL80211_FEATURE_SUPPORTS_WMM_ADMISSION	(1 << 26)
/* cannot be supported on this kernel */
#define NL80211_FEATURE_TDLS_CHANNEL_SWITCH	0

/* cfg80211 version specific backward compat code follows */
#ifndef CFG80211_VERSION
#define CFG80211_VERSION LINUX_VERSION_CODE
#endif

#if CFG80211_VERSION < KERNEL_VERSION(3,9,0)
struct wiphy_wowlan_tcp_support {
	const struct nl80211_wowlan_tcp_data_token_feature *tok;
	u32 data_payload_max;
	u32 data_interval_max;
	u32 wake_payload_max;
	bool seq;
};

struct cfg80211_wowlan_tcp {
	struct socket *sock;
	__be32 src, dst;
	u16 src_port, dst_port;
	u8 dst_mac[ETH_ALEN];
	int payload_len;
	const u8 *payload;
	struct nl80211_wowlan_tcp_data_seq payload_seq;
	u32 data_interval;
	u32 wake_len;
	const u8 *wake_data, *wake_mask;
	u32 tokens_size;
	/* must be last, variable member */
	struct nl80211_wowlan_tcp_data_token payload_tok;
};

#endif /* CFG80211_VERSION < KERNEL_VERSION(3,9,0) */

#if CFG80211_VERSION < KERNEL_VERSION(3,10,0)
static inline bool
ieee80211_operating_class_to_band(u8 operating_class,
				  enum ieee80211_band *band)
{
	switch (operating_class) {
	case 112:
	case 115 ... 127:
		*band = IEEE80211_BAND_5GHZ;
		return true;
	case 81:
	case 82:
	case 83:
	case 84:
		*band = IEEE80211_BAND_2GHZ;
		return true;
	case 180:
		*band = IEEE80211_BAND_60GHZ;
		return true;
	}

	/* stupid compiler */
	*band = IEEE80211_BAND_2GHZ;

	return false;
}

#define NL80211_FEATURE_USERSPACE_MPM 0
#endif /* CFG80211_VERSION < KERNEL_VERSION(3,10,0) */

#if LINUX_VERSION_CODE < KERNEL_VERSION(3,11,0)
#define IEEE80211_RADIOTAP_MCS_HAVE_STBC 0
#endif

#if CFG80211_VERSION < KERNEL_VERSION(3,11,0)
#define IEEE80211_MAX_CHAINS 4

#define MONITOR_FLAG_ACTIVE 0

static inline void cfg80211_rx_unprot_mlme_mgmt(struct net_device *dev,
						void *data, int len)
{
	struct ieee80211_hdr *hdr = data;

	if (ieee80211_is_deauth(hdr->frame_control))
		cfg80211_send_unprot_deauth(dev, data, len);
	else
		cfg80211_send_unprot_disassoc(dev, data, len);
}

static inline void cfg80211_tx_mlme_mgmt(struct net_device *dev,
					 const void *data, int len)
{
	const struct ieee80211_hdr *hdr = data;

	if (ieee80211_is_deauth(hdr->frame_control))
		cfg80211_send_deauth(dev, data, len);
	else
		cfg80211_send_disassoc(dev, data, len);
}

static inline void cfg80211_rx_mlme_mgmt(struct net_device *dev,
					 const void *data, int len)
{
	const struct ieee80211_hdr *hdr = data;

	if (ieee80211_is_auth(hdr->frame_control))
		cfg80211_send_rx_auth(dev, data, len);
	else if (ieee80211_is_deauth(hdr->frame_control))
		cfg80211_send_deauth(dev, data, len);
	else
		cfg80211_send_disassoc(dev, data, len);
}

static inline void cfg80211_assoc_timeout(struct net_device *dev,
					  struct cfg80211_bss *bss)
{
	cfg80211_send_assoc_timeout(dev, bss->bssid);
}

static inline void cfg80211_auth_timeout(struct net_device *dev,
					 const u8 *bssid)
{
	cfg80211_send_auth_timeout(dev, bssid);
}

static inline enum ieee80211_rate_flags
ieee80211_chandef_rate_flags(struct cfg80211_chan_def *chandef)
{
	return 0;
}

#define IEEE80211_RADIOTAP_MCS_STBC_SHIFT	5

#endif /* CFG80211_VERSION < KERNEL_VERSION(3,11,0) */

#if CFG80211_VERSION < KERNEL_VERSION(3,18,0)
#if CFG80211_VERSION < KERNEL_VERSION(3,11,0)
static inline void cfg80211_rx_assoc_resp(struct net_device *dev,
					  struct cfg80211_bss *bss,
					  void *data, int len,
					  int uapsd_queues)
{
	cfg80211_send_rx_assoc(dev, bss, data, len);
}
#else
static inline void ar10k_cfg80211_rx_assoc_resp(struct net_device *dev,
						struct cfg80211_bss *bss,
						void *data, int len,
						int uapsd_queues)
{
	cfg80211_rx_assoc_resp(dev, bss, data, len);
}
#define cfg80211_rx_assoc_resp ar10k_cfg80211_rx_assoc_resp
#endif
#endif

#if LINUX_VERSION_CODE < KERNEL_VERSION(3,12,0)
#define IEEE80211_CHAN_HALF 0
#define IEEE80211_CHAN_QUARTER 0
#endif

#if CFG80211_VERSION < KERNEL_VERSION(3,12,0)
static inline int
ieee80211_chandef_max_power(struct cfg80211_chan_def *chandef)
{
	return chandef->chan->max_power;
}

static inline struct cfg80211_bss * __must_check
cfg80211_inform_bss_width_frame(struct wiphy *wiphy,
				struct ieee80211_channel *channel,
				enum nl80211_bss_scan_width scan_width,
				struct ieee80211_mgmt *mgmt, size_t len,
				s32 signal, gfp_t gfp)
{
	return cfg80211_inform_bss_frame(wiphy, channel, mgmt,
					 len, signal, gfp);
}

static inline enum nl80211_bss_scan_width
cfg80211_chandef_to_scan_width(const struct cfg80211_chan_def *chandef)
{
	return NL80211_BSS_CHAN_WIDTH_20;
}

struct cfg80211_csa_settings {
	struct cfg80211_chan_def chandef;
	struct cfg80211_beacon_data beacon_csa;
	u16 counter_offset_beacon, counter_offset_presp;
	struct cfg80211_beacon_data beacon_after;
	bool radar_required;
	bool block_tx;
	u8 count;
};

static inline u32
ieee80211_mandatory_rates(struct ieee80211_supported_band *sband)
{
	struct ieee80211_rate *bitrates;
	u32 mandatory_rates = 0;
	enum ieee80211_rate_flags mandatory_flag;
	int i;

	if (WARN_ON(!sband))
		return 1;

	if (sband->band == IEEE80211_BAND_2GHZ)
		mandatory_flag = IEEE80211_RATE_MANDATORY_B;
	else
		mandatory_flag = IEEE80211_RATE_MANDATORY_A;

	bitrates = sband->bitrates;
	for (i = 0; i < sband->n_bitrates; i++)
		if (bitrates[i].flags & mandatory_flag)
			mandatory_rates |= BIT(i);
	return mandatory_rates;
}

#define ieee80211_mandatory_rates(sband, width) ieee80211_mandatory_rates(sband)
#endif /* CFG80211_VERSION < KERNEL_VERSION(3,12,0) */

#if CFG80211_VERSION < KERNEL_VERSION(3,18,0)
static inline bool
ar10k_cfg80211_rx_mgmt(struct wireless_dev *wdev, int freq, int sig_dbm,
			 const u8 *buf, size_t len, u32 flags)
{
#if CFG80211_VERSION < KERNEL_VERSION(3,12,0)
	return cfg80211_rx_mgmt(wdev, freq, sig_dbm, buf, len, GFP_ATOMIC);
#else
	return cfg80211_rx_mgmt(wdev, freq, sig_dbm, buf, len, flags, GFP_ATOMIC);
#endif
}
#define cfg80211_rx_mgmt ar10k_cfg80211_rx_mgmt
#endif

static inline int ar10k_cfg80211_chandef_get_width(const struct cfg80211_chan_def *c)
{
	int width;

	switch (c->width) {
	case NL80211_CHAN_WIDTH_20:
	case NL80211_CHAN_WIDTH_20_NOHT:
		width = 20;
		break;
	case NL80211_CHAN_WIDTH_40:
		width = 40;
		break;
	case NL80211_CHAN_WIDTH_80P80:
	case NL80211_CHAN_WIDTH_80:
		width = 80;
		break;
	case NL80211_CHAN_WIDTH_160:
		width = 160;
		break;
	default:
		WARN_ON_ONCE(1);
		return -1;
	}
	return width;
}

static inline int ar10k_cfg80211_get_chans_dfs_required(struct wiphy *wiphy,
							u32 center_freq,
							u32 bandwidth)
{
	struct ieee80211_channel *c;
	u32 freq, start_freq, end_freq;

	if (bandwidth <= 20) {
		start_freq = center_freq;
		end_freq = center_freq;
	} else {
		start_freq = center_freq - bandwidth/2 + 10;
		end_freq = center_freq + bandwidth/2 - 10;
	}

	for (freq = start_freq; freq <= end_freq; freq += 20) {
		c = ieee80211_get_channel(wiphy, freq);
		if (!c)
			return -EINVAL;

		if (c->flags & IEEE80211_CHAN_RADAR)
			return 1;
	}
	return 0;
}

#if CFG80211_VERSION < KERNEL_VERSION(3,13,0)
#define cfg80211_radar_event(...) do { } while (0)
#endif /* CFG80211_VERSION < KERNEL_VERSION(3,13,0) */

#if CFG80211_VERSION < KERNEL_VERSION(3,14,0)
struct cfg80211_mgmt_tx_params {
	struct ieee80211_channel *chan;
	bool offchan;
	unsigned int wait;
	const u8 *buf;
	size_t len;
	bool no_cck;
	bool dont_wait_for_ack;
	int n_csa_offsets;
	const u16 *csa_offsets;
};

#define regulatory_flags flags

#define REGULATORY_CUSTOM_REG WIPHY_FLAG_CUSTOM_REGULATORY
#define REGULATORY_DISABLE_BEACON_HINTS WIPHY_FLAG_DISABLE_BEACON_HINTS

#define IEEE80211_CHAN_NO_IR (IEEE80211_CHAN_PASSIVE_SCAN |\
			      IEEE80211_CHAN_NO_IBSS)
#endif /* CFG80211_VERSION < KERNEL_VERSION(3,14,0) */

#if CFG80211_VERSION < KERNEL_VERSION(3,15,0)
#define IEEE80211_RADIOTAP_CODING_LDPC_USER0	0x1

#define cfg80211_ibss_joined(dev, bssid, chan, gfp) \
	cfg80211_ibss_joined(dev, bssid, gfp)
#endif /* CFG80211_VERSION < KERNEL_VERSION(3,15,0) */

#if CFG80211_VERSION < KERNEL_VERSION(3,16,0)
#define REGULATORY_ENABLE_RELAX_NO_IR 0

#define cfg80211_reg_can_beacon(wiphy, chandef, iftype) \
	cfg80211_reg_can_beacon(wiphy, chandef)

static inline int
cfg80211_chandef_dfs_required(struct wiphy *wiphy,
			      const struct cfg80211_chan_def *chandef,
			      enum nl80211_iftype iftype)
{
	int width;
	int ret;

	if (WARN_ON(!cfg80211_chandef_valid(chandef)))
		return -EINVAL;

	switch (iftype) {
	case NL80211_IFTYPE_ADHOC:
	case NL80211_IFTYPE_AP:
	case NL80211_IFTYPE_P2P_GO:
	case NL80211_IFTYPE_MESH_POINT:
		width = ar10k_cfg80211_chandef_get_width(chandef);
		if (width < 0)
			return -EINVAL;

		ret = ar10k_cfg80211_get_chans_dfs_required(wiphy,
							    chandef->center_freq1,
							    width);
		if (ret < 0)
			return ret;
		else if (ret > 0)
			return BIT(chandef->width);

		if (!chandef->center_freq2)
			return 0;

		ret = ar10k_cfg80211_get_chans_dfs_required(wiphy,
							    chandef->center_freq2,
							    width);
		if (ret < 0)
			return ret;
		else if (ret > 0)
			return BIT(chandef->width);

		break;
	case NL80211_IFTYPE_STATION:
	case NL80211_IFTYPE_P2P_CLIENT:
	case NL80211_IFTYPE_MONITOR:
	case NL80211_IFTYPE_AP_VLAN:
	case NL80211_IFTYPE_WDS:
	case NL80211_IFTYPE_P2P_DEVICE:
		break;
	case NL80211_IFTYPE_UNSPECIFIED:
	case NUM_NL80211_IFTYPES:
		WARN_ON(1);
	}

	return 0;
}

static inline int
cfg80211_iter_combinations(struct wiphy *wiphy,
			   const int num_different_channels,
			   const u8 radar_detect,
			   const int iftype_num[NUM_NL80211_IFTYPES],
			   void (*iter)(const struct ieee80211_iface_combination *c,
					void *data),
			   void *data)
{
	int i, j, iftype;
	int num_interfaces = 0;
	u32 used_iftypes = 0;

	for (iftype = 0; iftype < NUM_NL80211_IFTYPES; iftype++) {
		num_interfaces += iftype_num[iftype];
		if (iftype_num[iftype] > 0 &&
		    !(wiphy->software_iftypes & BIT(iftype)))
			used_iftypes |= BIT(iftype);
	}

	for (i = 0; i < wiphy->n_iface_combinations; i++) {
		const struct ieee80211_iface_combination *c;
		struct ieee80211_iface_limit *limits;
		u32 all_iftypes = 0;

		c = &wiphy->iface_combinations[i];

		if (num_interfaces > c->max_interfaces)
			continue;
		if (num_different_channels > c->num_different_channels)
			continue;

		limits = kmemdup(c->limits, sizeof(limits[0]) * c->n_limits,
				 GFP_KERNEL);
		if (!limits)
			return -ENOMEM;

		for (iftype = 0; iftype < NUM_NL80211_IFTYPES; iftype++) {
			if (wiphy->software_iftypes & BIT(iftype))
				continue;
			for (j = 0; j < c->n_limits; j++) {
				all_iftypes |= limits[j].types;
				if (!(limits[j].types & BIT(iftype)))
					continue;
				if (limits[j].max < iftype_num[iftype])
					goto cont;
				limits[j].max -= iftype_num[iftype];
			}
		}

		if (radar_detect)
			goto cont;

		/* Finally check that all iftypes that we're currently
		 * using are actually part of this combination. If they
		 * aren't then we can't use this combination and have
		 * to continue to the next.
		 */
		if ((all_iftypes & used_iftypes) != used_iftypes)
			goto cont;

		/* This combination covered all interface types and
		 * supported the requested numbers, so we're good.
		 */

		(*iter)(c, data);
 cont:
		kfree(limits);
	}

	return 0;
}

static void
cfg80211_iter_sum_ifcombs(const struct ieee80211_iface_combination *c,
			  void *data)
{
	int *num = data;
	(*num)++;
}

static inline int
cfg80211_check_combinations(struct wiphy *wiphy,
			    const int num_different_channels,
			    const u8 radar_detect,
			    const int iftype_num[NUM_NL80211_IFTYPES])
{
	int err, num = 0;

	err = cfg80211_iter_combinations(wiphy, num_different_channels,
					 radar_detect, iftype_num,
					 cfg80211_iter_sum_ifcombs, &num);
	if (err)
		return err;
	if (num == 0)
		return -EBUSY;

	return 0;
}

#define cfg80211_ch_switch_started_notify(dev, chandef, count) \
	cfg80211_ch_switch_started_notify(dev, chandef)
#define const_since_3_16
#else
#define const_since_3_16 const
#endif /* CFG80211_VERSION < KERNEL_VERSION(3,16,0) */

#if CFG80211_VERSION < KERNEL_VERSION(3,18,0)
#define NL80211_FEATURE_MAC_ON_CREATE 0 /* cannot be used */

static inline struct wiphy *
wiphy_new_nm(const struct cfg80211_ops *ops, int sizeof_priv,
	     const char *requested_name)
{
	/* drop the requested name since it's not supported */
	return wiphy_new(ops, sizeof_priv);
}
#endif /* CFG80211_VERSION < KERNEL_VERSION(3,18,0) */

#if CFG80211_VERSION < KERNEL_VERSION(3,19,0)
#define NL80211_FEATURE_SCHED_SCAN_RANDOM_MAC_ADDR 0
#define NL80211_FEATURE_SCAN_RANDOM_MAC_ADDR 0
#define NL80211_FEATURE_ND_RANDOM_MAC_ADDR 0
#define NL80211_SCAN_FLAG_RANDOM_ADDR 0

/* LAR related functionality privately backported into mac80211 */
int regulatory_set_wiphy_regd(struct wiphy *wiphy,
			      struct ieee80211_regdomain *rd);
int regulatory_set_wiphy_regd_sync_rtnl(struct wiphy *wiphy,
					struct ieee80211_regdomain *rd);

#define REGULATORY_COUNTRY_IE_IGNORE 0
#define REGULATORY_WIPHY_SELF_MANAGED WIPHY_FLAG_SELF_MANAGED_REG

#define IEEE80211_CHAN_INDOOR_ONLY 0
#define IEEE80211_CHAN_GO_CONCURRENT 0
#endif

#if CFG80211_VERSION < KERNEL_VERSION(3,13,0)

#define IEEE80211_QOS_MAP_MAX_EX	21
#define IEEE80211_QOS_MAP_LEN_MIN	16
#define IEEE80211_QOS_MAP_LEN_MAX \
	(IEEE80211_QOS_MAP_LEN_MIN + 2 * IEEE80211_QOS_MAP_MAX_EX)

struct cfg80211_dscp_exception {
	u8 dscp;
	u8 up;
};

struct cfg80211_dscp_range {
	u8 low;
	u8 high;
};

struct cfg80211_qos_map {
	u8 num_des;
	struct cfg80211_dscp_exception dscp_exception[IEEE80211_QOS_MAP_MAX_EX];
	struct cfg80211_dscp_range up[8];
};

static inline void get_random_mask_addr(u8 *buf, const u8 *addr, const u8 *mask)
{
	int i;

	get_random_bytes(buf, ETH_ALEN);
	for (i = 0; i < ETH_ALEN; i++) {
		buf[i] &= ~mask[i];
		buf[i] |= addr[i] & mask[i];
	}
}

struct station_del_parameters {
	const u8 *mac;
	u8 subtype;
	u16 reason_code;
};

#endif

#define STATION_INFO_INACTIVE_TIME BIT(NL80211_STA_INFO_INACTIVE_TIME)
#define STATION_INFO_RX_BYTES BIT(NL80211_STA_INFO_RX_BYTES)
#define STATION_INFO_TX_BYTES BIT(NL80211_STA_INFO_TX_BYTES)
#define STATION_INFO_LLID BIT(NL80211_STA_INFO_LLID)
#define STATION_INFO_PLID BIT(NL80211_STA_INFO_PLID)
#define STATION_INFO_PLINK_STATE BIT(NL80211_STA_INFO_PLINK_STATE)
#define STATION_INFO_SIGNAL BIT(NL80211_STA_INFO_SIGNAL)
#define STATION_INFO_TX_BITRATE BIT(NL80211_STA_INFO_TX_BITRATE)
#define STATION_INFO_RX_PACKETS BIT(NL80211_STA_INFO_RX_PACKETS)
#define STATION_INFO_TX_PACKETS BIT(NL80211_STA_INFO_TX_PACKETS)
#define STATION_INFO_TX_RETRIES BIT(NL80211_STA_INFO_TX_RETRIES)
#define STATION_INFO_TX_FAILED BIT(NL80211_STA_INFO_TX_FAILED)
#define STATION_INFO_SIGNAL_AVG BIT(NL80211_STA_INFO_SIGNAL_AVG)
#define STATION_INFO_RX_BITRATE BIT(NL80211_STA_INFO_RX_BITRATE)
#define STATION_INFO_BSS_PARAM BIT(NL80211_STA_INFO_BSS_PARAM)
#define STATION_INFO_CONNECTED_TIME BIT(NL80211_STA_INFO_CONNECTED_TIME)
#define STATION_INFO_STA_FLAGS BIT(NL80211_STA_INFO_STA_FLAGS)
#define STATION_INFO_BEACON_LOSS BIT(NL80211_STA_INFO_BEACON_LOSS)
#define STATION_INFO_T_OFFSET BIT(NL80211_STA_INFO_T_OFFSET)
#define STATION_INFO_LOCAL_PM BIT(NL80211_STA_INFO_LOCAL_PM)
#define STATION_INFO_PEER_PM BIT(NL80211_STA_INFO_PEER_PM)
#define STATION_INFO_NONPEER_PM BIT(NL80211_STA_INFO_NONPEER_PM)
#define STATION_INFO_RX_BYTES64 BIT(NL80211_STA_INFO_RX_BYTES64)
#define STATION_INFO_TX_BYTES64 BIT(NL80211_STA_INFO_TX_BYTES64)
#define STATION_INFO_CHAIN_SIGNAL BIT(NL80211_STA_INFO_CHAIN_SIGNAL)
#define STATION_INFO_CHAIN_SIGNAL_AVG BIT(NL80211_STA_INFO_CHAIN_SIGNAL_AVG)
#define STATION_INFO_EXPECTED_THROUGHPUT BIT(NL80211_STA_INFO_EXPECTED_THROUGHPUT)
//#define STATION_INFO_RX_DROP_MISC BIT(NL80211_STA_INFO_RX_DROP_MISC)
#define STATION_INFO_BEACON_RX BIT(NL80211_STA_INFO_BEACON_RX)
#define STATION_INFO_BEACON_SIGNAL_AVG BIT(NL80211_STA_INFO_BEACON_SIGNAL_AVG)
#define STATION_INFO_TID_STATS BIT(NL80211_STA_INFO_TID_STATS)



#define cfg80211_cac_event(...) do { } while (0)

#define CFG80211_STA_MESH_PEER_NONSEC CFG80211_STA_MESH_PEER_KERNEL
#define CFG80211_STA_MESH_PEER_SECURE CFG80211_STA_MESH_PEER_USER

#define STATION_PARAM_APPLY_PLINK_STATE BIT(2)

#if CFG80211_VERSION < KERNEL_VERSION(3,9,0)
enum cfg80211_station_type {
	CFG80211_STA_AP_CLIENT,
	CFG80211_STA_AP_MLME_CLIENT,
	CFG80211_STA_AP_STA,
	CFG80211_STA_IBSS,
	CFG80211_STA_TDLS_PEER_SETUP,
	CFG80211_STA_TDLS_PEER_ACTIVE,
	CFG80211_STA_MESH_PEER_NONSEC,
	CFG80211_STA_MESH_PEER_SECURE,
};

static inline int cfg80211_check_station_change(struct wiphy *wiphy,
						struct station_parameters *params,
						enum cfg80211_station_type statype)
{
	if (params->listen_interval != -1)
		return -EINVAL;
	if (params->aid)
		return -EINVAL;

	/* When you run into this, adjust the code below for the new flag */
	BUILD_BUG_ON(NL80211_STA_FLAG_MAX != 7);

	switch (statype) {
	case CFG80211_STA_MESH_PEER_NONSEC:
	case CFG80211_STA_MESH_PEER_SECURE:
		/*
		 * No ignoring the TDLS flag here -- the userspace mesh
		 * code doesn't have the bug of including TDLS in the
		 * mask everywhere.
		 */
		if (params->sta_flags_mask &
				~(BIT(NL80211_STA_FLAG_AUTHENTICATED) |
				  BIT(NL80211_STA_FLAG_MFP) |
				  BIT(NL80211_STA_FLAG_AUTHORIZED)))
			return -EINVAL;
		break;
	case CFG80211_STA_TDLS_PEER_SETUP:
	case CFG80211_STA_TDLS_PEER_ACTIVE:
		if (!(params->sta_flags_set & BIT(NL80211_STA_FLAG_TDLS_PEER)))
			return -EINVAL;
		/* ignore since it can't change */
		params->sta_flags_mask &= ~BIT(NL80211_STA_FLAG_TDLS_PEER);
		break;
	default:
		/* disallow mesh-specific things */
		if (params->plink_action != NL80211_PLINK_ACTION_NO_ACTION)
			return -EINVAL;
#if CFG80211_VERSION >= KERNEL_VERSION(3,9,0)
		if (params->local_pm)
			return -EINVAL;
#endif
		if (params->sta_modify_mask & STATION_PARAM_APPLY_PLINK_STATE)
			return -EINVAL;
	}

	if (statype != CFG80211_STA_TDLS_PEER_SETUP &&
	    statype != CFG80211_STA_TDLS_PEER_ACTIVE) {
		/* TDLS can't be set, ... */
		if (params->sta_flags_set & BIT(NL80211_STA_FLAG_TDLS_PEER))
			return -EINVAL;
		/*
		 * ... but don't bother the driver with it. This works around
		 * a hostapd/wpa_supplicant issue -- it always includes the
		 * TLDS_PEER flag in the mask even for AP mode.
		 */
		params->sta_flags_mask &= ~BIT(NL80211_STA_FLAG_TDLS_PEER);
	}

	if (statype != CFG80211_STA_TDLS_PEER_SETUP) {
		/* reject other things that can't change */
		if (params->sta_modify_mask & STATION_PARAM_APPLY_UAPSD)
			return -EINVAL;
		if (params->sta_modify_mask & STATION_PARAM_APPLY_CAPABILITY)
			return -EINVAL;
		if (params->supported_rates)
			return -EINVAL;
		if (params->ext_capab || params->ht_capa || params->vht_capa)
			return -EINVAL;
	}

	if (statype != CFG80211_STA_AP_CLIENT) {
		if (params->vlan)
			return -EINVAL;
	}

	switch (statype) {
	case CFG80211_STA_AP_MLME_CLIENT:
		/* Use this only for authorizing/unauthorizing a station */
		if (!(params->sta_flags_mask & BIT(NL80211_STA_FLAG_AUTHORIZED)))
			return -EOPNOTSUPP;
		break;
	case CFG80211_STA_AP_CLIENT:
		/* accept only the listed bits */
		if (params->sta_flags_mask &
				~(BIT(NL80211_STA_FLAG_AUTHORIZED) |
				  BIT(NL80211_STA_FLAG_AUTHENTICATED) |
				  BIT(NL80211_STA_FLAG_ASSOCIATED) |
				  BIT(NL80211_STA_FLAG_SHORT_PREAMBLE) |
				  BIT(NL80211_STA_FLAG_WME) |
				  BIT(NL80211_STA_FLAG_MFP)))
			return -EINVAL;

		/* but authenticated/associated only if driver handles it */
		if (!(wiphy->features & NL80211_FEATURE_FULL_AP_CLIENT_STATE) &&
		    params->sta_flags_mask &
				(BIT(NL80211_STA_FLAG_AUTHENTICATED) |
				 BIT(NL80211_STA_FLAG_ASSOCIATED)))
			return -EINVAL;
		break;
	case CFG80211_STA_IBSS:
	case CFG80211_STA_AP_STA:
		/* reject any changes other than AUTHORIZED */
		if (params->sta_flags_mask & ~BIT(NL80211_STA_FLAG_AUTHORIZED))
			return -EINVAL;
		break;
	case CFG80211_STA_TDLS_PEER_SETUP:
		/* reject any changes other than AUTHORIZED or WME */
		if (params->sta_flags_mask & ~(BIT(NL80211_STA_FLAG_AUTHORIZED) |
					       BIT(NL80211_STA_FLAG_WME)))
			return -EINVAL;
		/* force (at least) rates when authorizing */
		if (params->sta_flags_set & BIT(NL80211_STA_FLAG_AUTHORIZED) &&
		    !params->supported_rates)
			return -EINVAL;
		break;
	case CFG80211_STA_TDLS_PEER_ACTIVE:
		/* reject any changes */
		return -EINVAL;
	case CFG80211_STA_MESH_PEER_NONSEC:
		if (params->sta_modify_mask & STATION_PARAM_APPLY_PLINK_STATE)
			return -EINVAL;
		break;
	case CFG80211_STA_MESH_PEER_SECURE:
		if (params->plink_action != NL80211_PLINK_ACTION_NO_ACTION)
			return -EINVAL;
		break;
	}

	return 0;
}
#endif

#if CFG80211_VERSION < KERNEL_VERSION(3,14,0)
#define cfg80211_classify8021d(skb, qos_map) cfg80211_classify8021d(skb)
#endif

#define ASSOC_REQ_USE_RRM BIT(2)

#if CFG80211_VERSION < KERNEL_VERSION(3,9,0)
static inline const struct ieee80211_reg_rule *
__freq_reg_info(struct wiphy *wiphy, u32 freq)
{
	u32 bw = 0;
	const struct ieee80211_reg_rule *rule = NULL;

	freq_reg_info(wiphy, freq, bw, &rule);
	return rule;
}

#define freq_reg_info __freq_reg_info

static inline const char *reg_initiator_name(enum nl80211_reg_initiator initiator)
{
	switch (initiator) {
	case NL80211_REGDOM_SET_BY_CORE:
		return "Set by core";
	case NL80211_REGDOM_SET_BY_USER:
		return "Set by user";
	case NL80211_REGDOM_SET_BY_DRIVER:
		return "Set by driver";
	case NL80211_REGDOM_SET_BY_COUNTRY_IE:
		return "Set by country IE";
	default:
		WARN_ON(1);
		return "Set by bug";
	}
}
#endif

#define REGULATORY_STRICT_REG                   BIT(1)
#define REGULATORY_COUNTRY_IE_FOLLOW_POWER      BIT(3)

#define IEEE80211_PRIVACY(x)   \
	((x) ? IEEE80211_PRIVACY_ON : IEEE80211_PRIVACY_OFF)

#define ar10k_hlist_for_each_entry(pos, head, member)			\
	for (pos = hlist_entry_safe((head)->first, typeof(*(pos)), member);\
	     pos;							\
	     pos = hlist_entry_safe((pos)->member.next, typeof(*(pos)), member))

#define ar10k_hash_for_each_possible(name, obj, member, key)		\
	ar10k_hlist_for_each_entry(obj, &name[hash_min(key, HASH_BITS(name))], member)

#define ar10k_hash_for_each_safe(name, bkt, tmp, obj, member)			\
	for ((bkt) = 0, obj = NULL; obj == NULL && (bkt) < HASH_SIZE(name);\
			(bkt)++)\
		hlist_for_each_entry_safe(obj, tmp, &name[bkt], member)

#if CFG80211_VERSION < KERNEL_VERSION(3,16,0)
#define cfg80211_stop_iface(...) do { } while (0)
#define cfg80211_shutdown_all_interfaces(...) do { } while (0)
#endif

#if CFG80211_VERSION < KERNEL_VERSION(3,16,0)
#if CFG80211_VERSION < KERNEL_VERSION(3,11,0)
/* Prior to 3.11 had plenty of mutexes so it is safe to map like this. */
#define cfg80211_sched_scan_stopped_rtnl cfg80211_sched_scan_stopped
#else
/* FIXME: With 3.11 onwards it's not that simple. This may yield bugs in hw
 * reconfig (hw restart and s2ram).
 */
#define cfg80211_sched_scan_stopped_rtnl(...) do { } while (0)
#endif
#endif

#if CFG80211_VERSION < KERNEL_VERSION(3,19,0)
#define NL80211_FEATURE_MAC_ON_CREATE 0 /* cannot be used */

struct ocb_setup {
        struct cfg80211_chan_def chandef;
};

static inline bool ieee80211_viftype_ocb(unsigned int iftype)
{
        return false;
}

static inline struct wiphy *
wiphy_new_nm(const struct cfg80211_ops *ops, int sizeof_priv,
             const char *requested_name)
{
        /* drop the requested name since it's not supported */
        return wiphy_new(ops, sizeof_priv);
}

static inline void
cfg80211_cqm_beacon_loss_notify(struct net_device *dev, gfp_t gfp)
{
        /* don't do anything - this event is unused by the supplicant here */
}

/* LAR related functionality privately backported into mac80211 */
int regulatory_set_wiphy_regd(struct wiphy *wiphy,
                              struct ieee80211_regdomain *rd);
int regulatory_set_wiphy_regd_sync_rtnl(struct wiphy *wiphy,
                                        struct ieee80211_regdomain *rd);

#define REGULATORY_COUNTRY_IE_IGNORE 0
#define REGULATORY_WIPHY_SELF_MANAGED WIPHY_FLAG_SELF_MANAGED_REG

#define IEEE80211_CHAN_INDOOR_ONLY 0
#define IEEE80211_CHAN_IR_CONCURRENT 0

static inline void
cfg80211_ch_switch_started_notify(struct net_device *dev,
                                  struct cfg80211_chan_def *chandef,
                                  u8 count)
{
}
#else
static inline bool ieee80211_viftype_ocb(unsigned int iftype)
{
        return iftype == NL80211_IFTYPE_OCB;
}
#endif /* 3.19 */

#if CFG80211_VERSION < KERNEL_VERSION(4,0,0)
struct cfg80211_tid_stats {
        u32 filled;
        u64 rx_msdu;
        u64 tx_msdu;
        u64 tx_msdu_retries;
        u64 tx_msdu_failed;
};

static inline void
cfg80211_del_sta_sinfo(struct net_device *dev, const u8 *mac_addr,
                       struct station_info *sinfo, gfp_t gfp)
{
        cfg80211_del_sta(dev, mac_addr, gfp);
}

enum rate_info_bw {
        RATE_INFO_BW_5,
        RATE_INFO_BW_10,
        RATE_INFO_BW_20,
        RATE_INFO_BW_40,
        RATE_INFO_BW_80,
        RATE_INFO_BW_160,
};
enum ieee80211_bss_type {
        IEEE80211_BSS_TYPE_ESS,
        IEEE80211_BSS_TYPE_PBSS,
        IEEE80211_BSS_TYPE_IBSS,
        IEEE80211_BSS_TYPE_MBSS,
        IEEE80211_BSS_TYPE_ANY
};

enum ieee80211_privacy {
        IEEE80211_PRIVACY_ON,
        IEEE80211_PRIVACY_OFF,
        IEEE80211_PRIVACY_ANY
};

#define IEEE80211_PRIVACY(x)    \
        ((x) ? IEEE80211_PRIVACY_ON : IEEE80211_PRIVACY_OFF)

static inline struct cfg80211_bss *
ar10k_cfg80211_get_bss(struct wiphy *wiphy,
                         struct ieee80211_channel *channel,
                         const u8 *bssid,
                         const u8 *ssid, size_t ssid_len,
                         enum ieee80211_bss_type bss_type,
                         enum ieee80211_privacy privacy)
{
        u16 capa_val = 0;
        u16 capa_msk = 0;

        switch (bss_type) {
        case IEEE80211_BSS_TYPE_ESS:
                capa_val |= WLAN_CAPABILITY_ESS;
                capa_msk |= WLAN_CAPABILITY_ESS;
                break;
        case IEEE80211_BSS_TYPE_PBSS:
        case IEEE80211_BSS_TYPE_MBSS:
                WARN_ON(1);
                break;
        case IEEE80211_BSS_TYPE_IBSS:
                capa_val |= WLAN_CAPABILITY_IBSS;
                capa_msk |= WLAN_CAPABILITY_IBSS;
                break;
        case IEEE80211_BSS_TYPE_ANY:
                break;
        }

        switch (privacy) {
        case IEEE80211_PRIVACY_ON:
                capa_val |= WLAN_CAPABILITY_PRIVACY;
                capa_msk |= WLAN_CAPABILITY_PRIVACY;
                break;
        case IEEE80211_PRIVACY_OFF:
                capa_msk |= WLAN_CAPABILITY_PRIVACY;
                break;
        case IEEE80211_PRIVACY_ANY:
                break;
        }

        return cfg80211_get_bss(wiphy, channel, bssid, ssid, ssid_len,
                                capa_msk, capa_val);
}
#define cfg80211_get_bss ar10k_cfg80211_get_bss

static inline bool
ieee80211_chandef_to_operating_class(struct cfg80211_chan_def *chandef,
                                     u8 *op_class)
{
        u8 vht_opclass;
        u16 freq = chandef->center_freq1;

        if (freq >= 2412 && freq <= 2472) {
                if (chandef->width > NL80211_CHAN_WIDTH_40)
                        return false;

                /* 2.407 GHz, channels 1..13 */
                if (chandef->width == NL80211_CHAN_WIDTH_40) {
                        if (freq > chandef->chan->center_freq)
                                *op_class = 83; /* HT40+ */
                        else
                                *op_class = 84; /* HT40- */
                } else {
                        *op_class = 81;
                }

                return true;
        }

        if (freq == 2484) {
                if (chandef->width > NL80211_CHAN_WIDTH_40)
                        return false;

                *op_class = 82; /* channel 14 */
                return true;
        }

        switch (chandef->width) {
        case NL80211_CHAN_WIDTH_80:
                vht_opclass = 128;
                break;
        case NL80211_CHAN_WIDTH_160:
                vht_opclass = 129;
                break;
        case NL80211_CHAN_WIDTH_80P80:
                vht_opclass = 130;
                break;
        case NL80211_CHAN_WIDTH_10:
        case NL80211_CHAN_WIDTH_5:
                return false; /* unsupported for now */
        default:
                vht_opclass = 0;
                break;
        }

        /* 5 GHz, channels 36..48 */
        if (freq >= 5180 && freq <= 5240) {
                if (vht_opclass) {
                        *op_class = vht_opclass;
                } else if (chandef->width == NL80211_CHAN_WIDTH_40) {
                        if (freq > chandef->chan->center_freq)
                                *op_class = 116;
                        else
                                *op_class = 117;
                } else {
                        *op_class = 115;
                }

                return true;
        }

        /* 5 GHz, channels 52..64 */
        if (freq >= 5260 && freq <= 5320) {
                if (vht_opclass) {
                        *op_class = vht_opclass;
                } else if (chandef->width == NL80211_CHAN_WIDTH_40) {
                        if (freq > chandef->chan->center_freq)
                                *op_class = 119;
                        else
                                *op_class = 120;
                } else {
                        *op_class = 118;
                }

                return true;
        }

        /* 5 GHz, channels 100..144 */
        if (freq >= 5500 && freq <= 5720) {
                if (vht_opclass) {
                        *op_class = vht_opclass;
                } else if (chandef->width == NL80211_CHAN_WIDTH_40) {
                        if (freq > chandef->chan->center_freq)
                                *op_class = 122;
                        else
                                *op_class = 123;
                } else {
                        *op_class = 121;
                }

                return true;
        }

        /* 5 GHz, channels 149..169 */
        if (freq >= 5745 && freq <= 5845) {
                if (vht_opclass) {
                        *op_class = vht_opclass;
                } else if (chandef->width == NL80211_CHAN_WIDTH_40) {
                        if (freq > chandef->chan->center_freq)
                                *op_class = 126;
                        else
                                *op_class = 127;
                } else if (freq <= 5805) {
                        *op_class = 124;
                } else {
                        *op_class = 125;
                }

                return true;
        }

        /* 56.16 GHz, channel 1..4 */
        if (freq >= 56160 + 2160 * 1 && freq <= 56160 + 2160 * 4) {
                if (chandef->width >= NL80211_CHAN_WIDTH_40)
                        return false;

                *op_class = 180;
                return true;
        }

        /* not supported yet */
        return false;
}

#ifndef U16_MAX
#define U16_MAX         ((u16)~0U)
#endif
#endif

#if CFG80211_VERSION < KERNEL_VERSION(4,1,0)
size_t ieee80211_ie_split_ric(const u8 *ies, size_t ielen,
                              const u8 *ids, int n_ids,
                              const u8 *after_ric, int n_after_ric,
                              size_t offset);
size_t ieee80211_ie_split(const u8 *ies, size_t ielen,
                          const u8 *ids, int n_ids, size_t offset);
#endif

#if CFG80211_VERSION < KERNEL_VERSION(4,3,0)
#define cfg80211_reg_can_beacon_relax(wiphy, chandef, iftype) \
        cfg80211_reg_can_beacon(wiphy, chandef, iftype)
#endif


#ifndef DECLARE_EWMA
#define DECLARE_EWMA(name, _factor, _weight)                            \
        struct ewma_##name {                                            \
                unsigned long internal;                                 \
        };                                                              \
        static inline void ewma_##name##_init(struct ewma_##name *e)    \
        {                                                               \
                BUILD_BUG_ON(!__builtin_constant_p(_factor));           \
                BUILD_BUG_ON(!__builtin_constant_p(_weight));           \
                BUILD_BUG_ON_NOT_POWER_OF_2(_factor);                   \
                BUILD_BUG_ON_NOT_POWER_OF_2(_weight);                   \
                e->internal = 0;                                        \
        }                                                               \
        static inline unsigned long                                     \
        ewma_##name##_read(struct ewma_##name *e)                       \
        {                                                               \
                BUILD_BUG_ON(!__builtin_constant_p(_factor));           \
                BUILD_BUG_ON(!__builtin_constant_p(_weight));           \
                BUILD_BUG_ON_NOT_POWER_OF_2(_factor);                   \
                BUILD_BUG_ON_NOT_POWER_OF_2(_weight);                   \
                return e->internal >> ilog2(_factor);                   \
        }                                                               \
        static inline void ewma_##name##_add(struct ewma_##name *e,     \
                                             unsigned long val)         \
        {                                                               \
                unsigned long internal = ACCESS_ONCE(e->internal);      \
                unsigned long weight = ilog2(_weight);                  \
                unsigned long factor = ilog2(_factor);                  \
                                                                        \
                BUILD_BUG_ON(!__builtin_constant_p(_factor));           \
                BUILD_BUG_ON(!__builtin_constant_p(_weight));           \
                BUILD_BUG_ON_NOT_POWER_OF_2(_factor);                   \
                BUILD_BUG_ON_NOT_POWER_OF_2(_weight);                   \
                                                                        \
                ACCESS_ONCE(e->internal) = internal ?                   \
                        (((internal << weight) - internal) +            \
                                (val << factor)) >> weight :            \
                        (val << factor);                                \
        }
#endif /* DECLARE_EWMA */

#if CFG80211_VERSION < KERNEL_VERSION(4,4,0)
#define CFG80211_STA_AP_CLIENT_UNASSOC CFG80211_STA_AP_CLIENT
#define NL80211_FEATURE_FULL_AP_CLIENT_STATE 0

struct cfg80211_inform_bss {
        struct ieee80211_channel *chan;
        enum nl80211_bss_scan_width scan_width;
        s32 signal;
        u64 boottime_ns;
};

static inline struct cfg80211_bss *
cfg80211_inform_bss_frame_data(struct wiphy *wiphy,
                               struct cfg80211_inform_bss *data,
                               struct ieee80211_mgmt *mgmt, size_t len,
                               gfp_t gfp)

{
        return cfg80211_inform_bss_width_frame(wiphy, data->chan,
                                               data->scan_width, mgmt,
                                               len, data->signal, gfp);
}
#endif /* CFG80211_VERSION < KERNEL_VERSION(4,4,0) */

#if LINUX_VERSION_CODE < KERNEL_VERSION(3,19,0)
static inline long ktime_get_seconds(void)
{
        struct timespec uptime;

        ktime_get_ts(&uptime);
        return uptime.tv_sec;
}
#endif /* LINUX_VERSION_CODE < KERNEL_VERSION(3,19,0) */

