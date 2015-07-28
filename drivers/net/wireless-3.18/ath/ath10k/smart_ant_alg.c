/*
 * Copyright (c) 2015, The Linux Foundation.
 *
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted (subject to the limitations in the
 * disclaimer below) provided that the following conditions are met:
 *
 * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *
 * Redistributions in binary form must reproduce the above copyright
 * notice, this list of conditions and the following disclaimer in the
 * documentation and/or other materials provided with the
 * distribution.
 *
 * Neither the name of  The Linux Foundation nor the names of its
 * contributors may be used to endorse or promote products derived
 * from this software without specific prior written permission.

 * NO EXPRESS OR IMPLIED LICENSES TO ANY PARTY'S PATENT RIGHTS ARE
 * GRANTED BY THIS LICENSE.  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT
 * HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
 * BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
 * OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 * IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "debug.h"
#include "txrx.h"
#include "wmi-ops.h"
#include "smart_ant.h"

static char *rate_code_map[] = {"Legacy CCK/OFDM",
				"VHT/HT 20",
				"VHT/HT 40",
				"VHT80" };

static inline void smart_ant_alg_dbg_ratelist(struct ath10k *ar,
				struct ath10k_peer_ratecode_list *rtcode,
				enum ath10k_smart_ant_rtcount mode)
{
	return;
}

static void smart_ant_alg_dbg_feedback(struct ath10k *ar,
				struct ath10k_smart_ant_tx_fb *fb)
{
	return;
}

static void smart_ant_alg_update_antmap(struct ath10k *ar,
				struct ath10k_smart_ant_sta *sant_sta,
				u8 sel_ant)
{
	return;
}

static void smart_ant_alg_get_tx_ant(struct ath10k_smart_ant_sta *sa_sta,
				u32 *tx_ants)
{
	return;
}

static u32 ath10k_sant_get_rate(u8 rate_code, u8 mode, bool is_vht,
				enum ath10k_smart_ant_bw bw, int rt_indx)
{
	return 0;
}

static bool ath10k_sant_is_legacy_rate(u8 rate)
{
	return 0;
}

static u8 ath10k_smart_ant_get_ridx(u8 rate)
{
	return 0;
}

static void smart_ant_alg_get_rate_tbl(struct ath10k_smart_ant_sta *sa_sta,
					u8 **rt_tble, u8 *size)
{
	return;
}

static u8 smart_ant_alg_get_ridx_max(struct ath10k_smart_ant_sta *sa_sta)
{
	return 0;
}

static enum ath10k_smart_ant_bw smart_ant_alg_bw_used_most(
				struct ath10k_smart_ant_train_info *tinfo,
				u32 *nppdu_bw,
				enum ath10k_smart_ant_bw bw)
{
	return 0;
}

static void smart_ant_alg_set_train_params(struct ath10k *ar,
					struct ath10k_smart_ant_sta *sa_sta,
					u8 ant_map)
{
	return;
}

static u8 ath10k_smart_ant_get_train_rate(struct ath10k_smart_ant_sta *sa_sta)
{
	return 0;
}

static void
ath10k_smart_ant_init_train_info(struct ath10k_smart_ant_train_info *tinfo,
				u8 rate_code)
{
	return;
}

static u8 ath10k_sant_get_rate_maxphy(struct ath10k_smart_ant_sta *sa_sta)
{
	return 0;
}

static void
ath10k_sant_fill_train_rate_ant(struct ath10k_smart_ant_sta *sa_sta,
				struct wmi_peer_sant_set_train_arg *train_info)
{
	return;
}

static void ath10k_sant_reset_train_data(struct ath10k_smart_ant_sta *sa_sta)
{
	return;
}

static void smart_ant_alg_get_train_info(struct ath10k *ar,
				struct ath10k_smart_ant_sta *sa_sta,
				struct wmi_peer_sant_set_train_arg *train_info)
{
	return;
}

static void smart_ant_alg_update_rates(struct ath10k *ar,
				struct ath10k_smart_ant_sta *sa_sta,
				struct ath10k_smart_ant_tx_fb *fb)
{
	return;
}

static void smart_ant_alg_change_bw(struct ath10k *ar,
				struct ath10k_smart_ant_sta *sa_sta)
{
	return;
}

static u8 smart_ant_alg_sel_rx_ant(struct ath10k *ar,
				struct ath10k_smart_ant_sta *sa_sta)
{
	return 0;
}

static s32 smart_ant_alg_move_rate(struct ath10k_smart_ant_sta *sa_sta,
				int rate_dir)
{
	return 0;
}

static bool smart_ant_alg_sec_metric(struct ath10k_smart_ant_sta *sa_sta)
{
	return 0;
}

static u8 smart_ant_alg_proc_train_stats(struct ath10k *ar,
					struct ath10k_smart_ant_sta *sa_sta)
{
	return 0;
}

static u8 smart_ant_alg_perf_train_trigger(struct ath10k *ar,
					struct ath10k_smart_ant_sta *sa_sta,
					int bw)
{
	return 0;
}

static u8 smart_ant_alg_retrain_trigger(struct ath10k *ar,
					struct ath10k_smart_ant_sta *sa_sta)
{
	return 0;
}

static void smart_ant_alg_update_training(struct ath10k *ar,
					struct ath10k_smart_ant_sta *sa_sta,
					struct ath10k_smart_ant_tx_fb *fb,
					u16 *action)
{
	return;
}

static void smart_ant_alg_cfg_work(struct work_struct *work)
{
	return;
}

static int smart_ant_alg_config_tx(struct ath10k *ar,
				struct ath10k_smart_ant_sta *sa_sta,
				u8 *peer_mac, int vdev_id)
{
	return 0;
}

static int smart_ant_alg_config_rx(struct ath10k *ar,
				struct ath10k_smart_ant_sta *sa_sta)
{
	return 0;
}

static int smart_ant_alg_config_train_info(struct ath10k *ar,
					struct ath10k_smart_ant_sta *sa_sta,
					u8 *peer_mac, int vdev_id)
{
	return 0;
}

static void smart_ant_alg_tx_stats_update(struct ath10k *ar,
				struct ath10k_smart_ant_sta *sa_sta,
				struct ath10k_smart_ant_tx_fb *fb,
				u16 *action)
{
	return;
}

static void smart_ant_alg_tx_fb_fill(struct ath10k *ar,
				u32 *tx_ctrl_desc,
				struct ath10k_smart_ant_tx_fb *fb)
{
	return;
}

static int smart_ant_alg_get_streams(struct ath10k *ar)
{
	return 0;
}

static void smart_ant_alg_init_param(struct ath10k *ar)
{
	return;
}

/* Global functions called from smart antenna APIs */
void ath10k_smart_ant_alg_proc_rx_feedback(struct ath10k *ar,
					struct htt_rx_desc *rx_desc)
{
	struct ath10k_smart_ant_info *sa_info = &ar->smart_ant_info;

	if (!ath10k_smart_ant_enabled(ar) || !sa_info->enabled)
		return;

	if (!(__le32_to_cpu(rx_desc->attention.flags) &
		RX_ATTENTION_FLAGS_LAST_MPDU))
		return;

	sa_info->rx_antenna = __le32_to_cpu(rx_desc->ppdu_end.common.info0) &
				ATH10K_RX_ANT_MASK;
}

void ath10k_smart_ant_alg_proc_tx_feedback(struct ath10k *ar, u8 *data)
{
	struct ath10k_pktlog_hdr *pl_hdr = (struct ath10k_pktlog_hdr *)data;
	u16 log_type = __le16_to_cpu(pl_hdr->log_type);
	struct ath10k_peer *peer;
	struct ath10k_smart_ant_info *info = &ar->smart_ant_info;

	if (!ath10k_smart_ant_enabled(ar) || !info->enabled)
		return;

	if (!(info->enabled_feedback & ATH10K_SMART_ANT_TX_FEEDBACK))
		return;

	if (log_type != ATH10K_SMART_ANT_PKTLOG_TYPE_TXCTL &&
		log_type != ATH10K_SMART_ANT_PKTLOG_TYPE_TXSTATS)
		return;

	if (log_type == ATH10K_SMART_ANT_PKTLOG_TYPE_TXSTATS) {
		memcpy((u8 *)info->tx_ppdu_end, pl_hdr->payload,
			sizeof(info->tx_ppdu_end));
	} else {
		struct ieee80211_sta *sta;
		struct ath10k_smart_ant_tx_fb feed_back;
		struct ath10k_sta *arsta;
		u32 *tx_ctrl_desc, *tx_status_desc;
		u32 peer_id;
		u32 ftype;
		u8 peer_mac[ETH_ALEN];
		u16 action = 0;
		int ret;

		tx_status_desc = info->tx_ppdu_end;
		tx_ctrl_desc = (u32 *)pl_hdr->payload;

		peer_id = __le32_to_cpu(tx_ctrl_desc[ATH10K_TXC_PEERID]);
		ftype = TXCS_MS(tx_ctrl_desc, ATH10K_TXC_FTYPE);

		if (ftype != ATH10K_FTYPE_DATA)
			return;

		if (!tx_status_desc[ATH10K_SMART_ANT_FEEDBACK])
			return;

		spin_lock_bh(&ar->data_lock);
		peer = ath10k_peer_find_by_id(ar, peer_id);
		if (!peer) {
			spin_unlock_bh(&ar->data_lock);
			return;
		}
		ether_addr_copy(peer_mac, peer->addr);
		spin_unlock_bh(&ar->data_lock);

		rcu_read_lock();
		sta = ieee80211_find_sta_by_ifaddr(ar->hw, peer_mac, NULL);
		if (!sta) {
			rcu_read_unlock();
			ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
				"Sta entry for %pM not found\n", peer_mac);
			return;
		}

		arsta = (struct ath10k_sta *)sta->drv_priv;

		if (!arsta->smart_ant_sta)
			goto exit;

		memset(&feed_back, 0, sizeof(feed_back));
		ath10k_dbg(ar, ATH10K_DBG_SMART_ANT, "Tx feedback from sta: %pM\n",
				peer_mac);
		smart_ant_alg_tx_fb_fill(ar, tx_ctrl_desc, &feed_back);

		smart_ant_alg_tx_stats_update(ar, arsta->smart_ant_sta,
					&feed_back, &action);
		if (action & ATH10K_SMART_ANT_ACT_TX_CFG) {
			ret = smart_ant_alg_config_tx(ar, arsta->smart_ant_sta,
					peer_mac,
					arsta->arvif->vdev_id);
			if (ret)
				goto exit;
		}

		if (action & ATH10K_SMART_ANT_ACT_RX_CFG) {
			ret = smart_ant_alg_config_rx(ar, arsta->smart_ant_sta);
			if (ret)
				goto exit;
		}

		if (action & ATH10K_SMART_ANT_ACT_TRAIN) {
			smart_ant_alg_config_train_info(ar,
					arsta->smart_ant_sta,
					peer_mac,
					arsta->arvif->vdev_id);
		}
exit:
		rcu_read_unlock();
	}
}

void ath10k_smart_ant_alg_sta_disconnect(struct ath10k *ar,
					struct ieee80211_sta *sta)
{
	struct ath10k_sta *arsta = (struct ath10k_sta *)sta->drv_priv;
	struct ath10k_smart_ant_sta *sa_sta;
	struct ath10k_smart_ant_wmi_cfg_param *cfg, *tmp_cfg;

	if (!ath10k_smart_ant_enabled(ar) || !arsta->smart_ant_sta)
		return;

	ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
		"Smart antenna disconnect for %pM\n", sta->addr);

	sa_sta = arsta->smart_ant_sta;
	cancel_work_sync(&sa_sta->sa_wmi_cfg_work);

	spin_lock_bh(&sa_sta->cfg_lock);
	list_for_each_entry_safe(cfg, tmp_cfg, &sa_sta->cfg_list, list) {
		list_del(&cfg->list);
		kfree(cfg);
	}
	spin_unlock_bh(&sa_sta->cfg_lock);

	kfree(arsta->smart_ant_sta);
}

int ath10k_smart_ant_alg_sta_connect(struct ath10k *ar,
				struct ath10k_vif *arvif,
				struct ieee80211_sta *sta)
{
	struct wmi_smart_ant_sta_cfg_arg arg;
	struct ath10k_sta *arsta = (struct ath10k_sta *)sta->drv_priv;
	struct ath10k_smart_ant_sta *smart_ant_sta;
	struct ath10k_smart_ant_info *info = &ar->smart_ant_info;
	struct ath10k_smart_ant_train_stats *train_stats;
	u8 tx_chainmask = ar->cfg_tx_chainmask ? : ar->supp_tx_chainmask;
	int i, ret;

	lockdep_assert_held(&ar->conf_mutex);

	if (!ath10k_smart_ant_enabled(ar) || !info->enabled)
		return 0;

	if (arvif->vdev_type != WMI_VDEV_TYPE_AP ||
		arvif->vdev_subtype != WMI_VDEV_SUBTYPE_NONE) {
		ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
			"Smart antenna logic not enabled for non-AP interface\n");
		return 0;
	}

	smart_ant_sta = kzalloc(sizeof(*smart_ant_sta), GFP_KERNEL);
	if (!smart_ant_sta) {
		ath10k_warn(ar, "failed to allocate memory for sta specific smart antenna\n");
		return -ENOMEM;
	}

	memcpy(&smart_ant_sta->rate_cap, &ar->ratecode_list,
		sizeof(smart_ant_sta->rate_cap));

	ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
		"Smart antenna connect for %pM\n", sta->addr);

	for (i = 0; i < ATH10K_SMART_ANT_RTCNT_MAX; i++)
		smart_ant_alg_dbg_ratelist(ar, &ar->ratecode_list, i);

	/* Configure to get feedback for every N PPDUs.
	 * ATH10K_TX_FEEDBACK_CONFIG_DEFAULT - b2:b0 Number of PPDUs
	 * during non-training and b5:b3 during training.
	 */
	arg.num_cfg = 1;
	arg.cfg[0] = ATH10K_TX_FEEDBACK_CONFIG_DEFAULT;
	arg.vdev_id = arsta->arvif->vdev_id;
	ether_addr_copy(arg.mac_addr.addr, sta->addr);

	ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
		"%s mac %pM vdev_id %d num_cfg %d\n",
		__func__, arg.mac_addr.addr, arg.vdev_id, arg.num_cfg);

	for (i = 0; i < arg.num_cfg; i++) {
		ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
			"cfg[%d] 0x%x\n", i, arg.cfg[i]);
	}

	/* Configure feedback option for this station, i.e tx feedback
	 * for how many PPDUs during training and non-training period.
	 */
	ret = ath10k_wmi_peer_cfg_smart_ant(ar, &arg);

	if (ret) {
		ath10k_warn(ar, "Failed to set feedback config\n");
		kfree(smart_ant_sta);
		return ret;
	}

	arsta->smart_ant_sta = smart_ant_sta;

	spin_lock_init(&smart_ant_sta->cfg_lock);
	INIT_LIST_HEAD(&smart_ant_sta->cfg_list);
	INIT_WORK(&smart_ant_sta->sa_wmi_cfg_work, smart_ant_alg_cfg_work);

	smart_ant_sta->ar = ar;
	smart_ant_sta->train_info.sel_ant =
			info->smart_ant_params.default_tx_ant;
	smart_ant_sta->train_info.prev_sel_ant =
			info->smart_ant_params.default_tx_ant;
	smart_ant_sta->train_info.last_bw =
			ATH10K_SMART_ANT_BW_20;
	smart_ant_sta->train_info.feedback_cfg =
			ATH10K_TX_FEEDBACK_CONFIG_DEFAULT;
	smart_ant_sta->train_info.train_bitmap =
			ATH10K_SMART_ANT_TRAIN_TRIGGER_PERIODIC |
			ATH10K_SMART_ANT_TRAIN_TRIGGER_PERF |
			ATH10K_SMART_ANT_TRAIN_TRIGGER_RX;
	smart_ant_sta->train_info.train_state =
			ATH10K_SMART_ANT_STATE_PRETRAIN;

	if (sta->vht_cap.vht_supported)
		smart_ant_sta->wmode = ATH10K_WIRELESS_MODE_VHT;
	else if (sta->ht_cap.ht_supported)
		smart_ant_sta->wmode = ATH10K_WIRELESS_MODE_HT;
	else
		smart_ant_sta->wmode = ATH10K_WIRELESS_MODE_LEGACY;

	train_stats = &smart_ant_sta->train_info.train_stats;
	for (i = 0; i < info->smart_ant_params.num_tx_ant_comb; i++) {
		if ((i & tx_chainmask) == i)
			train_stats->ant_map[i] = i;
		else
			train_stats->ant_map[i] =
				info->smart_ant_params.num_tx_ant_comb;
	}

	smart_ant_alg_update_antmap(ar, smart_ant_sta,
				smart_ant_sta->train_info.sel_ant);

	info->num_sta_conneted++;
	info->num_sta_per_ant[smart_ant_sta->train_info.prev_sel_ant]++;
	return 0;
}

int ath10k_smart_ant_alg_set_default(struct ath10k *ar,
				struct ath10k_vif *arvif)
{
	struct ath10k_smart_ant_info *info = &ar->smart_ant_info;
	int ret, i;
	u32 tx_ants[WMI_SMART_ANT_RATE_SERIES_MAX];

	lockdep_assert_held(&ar->conf_mutex);

	if (!ath10k_smart_ant_enabled(ar))
		return 0;

	if (!info->enabled)
		return 0;

	if (arvif->vdev_type != WMI_VDEV_TYPE_AP ||
		arvif->vdev_subtype != WMI_VDEV_SUBTYPE_NONE) {
			ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
				"Smart antenna logic not enabled for non-AP interface\n");
		return 0;
	}

	/* Set default tx/rx antennas to start with */
	ret = ath10k_wmi_pdev_set_rx_ant(ar, info->default_ant);
	if (ret) {
		ath10k_warn(ar, "Failed to set rx antenna\n");
		return ret;
	}

	/* Tx antenna for every fallback rate series */
	for (i = 0; i <= info->num_fallback_rate; i++)
		tx_ants[i] = info->default_ant;

	ret = ath10k_wmi_peer_set_smart_tx_ant(ar, arvif->vdev_id,
						arvif->vif->addr, tx_ants,
						info->num_fallback_rate + 1);
	if (ret)
		ath10k_warn(ar, "Failed to set tx antenna\n");

	return ret;
}

void ath10k_smart_ant_alg_disable(struct ath10k *ar, struct ath10k_vif *arvif)
{
	struct ath10k_smart_ant_info *info = &ar->smart_ant_info;
	int ret;

	lockdep_assert_held(&ar->conf_mutex);

	if (!ath10k_smart_ant_enabled(ar))
		return;

	if (!info->enabled)
		return;

	if (arvif->vdev_type != WMI_VDEV_TYPE_AP ||
		arvif->vdev_subtype != WMI_VDEV_SUBTYPE_NONE)
		return;

	/* See if this is the last vif requesting to disable smart antenna */
	info->num_enabled_vif--;
	if (info->num_enabled_vif != 0)
		return;

	/* Disable smart antenna logic in fw */
	ret = ath10k_wmi_pdev_disable_smart_ant(ar, info->mode, 0, 0);
	if (ret) {
		ath10k_err(ar, "Wmi command to disable smart antenna is failed\n");
		return;
	}

	info->enabled = false;
	ath10k_wmi_pdev_pktlog_disable(ar);
}

int ath10k_smart_ant_alg_enable(struct ath10k *ar, struct ath10k_vif *arvif)
{
	struct ath10k_smart_ant_info *info = &ar->smart_ant_info;
	int ret;

	lockdep_assert_held(&ar->conf_mutex);

	if (!ath10k_smart_ant_enabled(ar))
		return 0;

	/* Smart antenna is tested with only AP mode, it can also be enabled
	 * for other modes, just needs more testing.
	 */
	if (arvif->vdev_type != WMI_VDEV_TYPE_AP ||
		arvif->vdev_subtype != WMI_VDEV_SUBTYPE_NONE) {
			ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
				"Smart antenna logic not enabled for non-AP interface\n");
		return 0;
	}

	info->num_enabled_vif++;
	if (info->enabled)
		return 0;

	smart_ant_alg_init_param(ar);

	ath10k_dbg(ar, ATH10K_DBG_SMART_ANT,
			"Hw supports Smart antenna, enabling it in driver\n");

	/* Enable smart antenna logic in fw with mode and default antenna */
	ret = ath10k_wmi_pdev_enable_smart_ant(ar, info->mode,
						info->default_ant,
						info->default_ant);
	if (ret) {
		ath10k_err(ar, "Wmi command to enable smart antenna is failed\n");
		return ret;
	}

	info->enabled = true;

	/* Enable tx feedback through packetlog */
	return ath10k_wmi_pdev_pktlog_enable(ar, ATH10K_PKTLOG_SMART_ANT);
}
