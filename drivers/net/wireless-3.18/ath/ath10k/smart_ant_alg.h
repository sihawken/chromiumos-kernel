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

#ifndef _SMART_ANT_ALG_
#define _SMART_ANT_ALG_

#define ATH10K_TX_FEEDBACK_CONFIG_DEFAULT 0xe4

#define ATH10K_SMART_ANT_PKTLOG_TYPE_TXCTL	1
#define ATH10K_SMART_ANT_PKTLOG_TYPE_TXSTATS	2

#define ATH10K_SMART_ANT_FEEDBACK	29

#define ATH10K_SMART_ANT_NPKTS		29
#define ATH10K_SMART_ANT_NPKTS_M	0xffff
#define ATH10K_SMART_ANT_NPKTS_S	0

#define ATH10K_SMART_ANT_NBAD		29
#define ATH10K_SMART_ANT_NBAD_M		0x1fff0000
#define ATH10K_SMART_ANT_NBAD_S		16

#define ATH10K_SMART_ANT_COMB_FB	29
#define ATH10K_SMART_ANT_COMB_FB_M	0x60000000
#define ATH10K_SMART_ANT_COMB_FB_S	29

#define ATH10K_SMART_ANT_TRAIN_PKT	29
#define ATH10K_SMART_ANT_TRAIN_PKT_M	0x80000000
#define ATH10K_SMART_ANT_TRAIN_PKT_S	31

#define ATH10K_RX_ANT_MASK	0x00ffffff

#define ATH10K_TXC_PEERID	1
#define ATH10K_TXC_FTYPE	13
#define ATH10K_TXC_FTYPE_M	0x3c00000
#define ATH10K_TXC_FTYPE_S	22
#define ATH10K_FTYPE_DATA	0

#define ATH10K_TXC_ANT_S0	18
#define ATH10K_TXC_ANT_S0_M	0x00ffffff
#define ATH10K_TXC_ANT_S0_S	0

#define ATH10K_TXC_ANT_S1	19
#define ATH10K_TXC_ANT_S1_M	0x00ffffff
#define ATH10K_TXC_ANT_S1_S	0

#define ATH10K_TXC_S0_RATE_BW20		22
#define ATH10K_TXC_S0_RATE_BW20_M	0xff000000
#define ATH10K_TXC_S0_RATE_BW20_S	24

#define ATH10K_TXC_S0_RATE_BW40		26
#define ATH10K_TXC_S0_RATE_BW40_M	0xff000000
#define ATH10K_TXC_S0_RATE_BW40_S	16

#define ATH10K_TXC_S0_RATE_BW80		30
#define ATH10K_TXC_S0_RATE_BW80_M	0xff000000
#define ATH10K_TXC_S0_RATE_BW80_S	8

#define ATH10K_TXC_S0_RATE_BW160	34
#define ATH10K_TXC_S0_RATE_BW160_M	0xff000000
#define ATH10K_TXC_S0_RATE_BW160_S	0

#define ATH10K_TXC_S1_RATE_BW20		38
#define ATH10K_TXC_S1_RATE_BW20_M	0xff000000
#define ATH10K_TXC_S1_RATE_BW20_S	24

#define ATH10K_TXC_S1_RATE_BW40		42
#define ATH10K_TXC_S1_RATE_BW40_M	0xff000000
#define ATH10K_TXC_S1_RATE_BW40_S	16

#define ATH10K_TXC_S1_RATE_BW80		46
#define ATH10K_TXC_S1_RATE_BW80_M	0xff000000
#define ATH10K_TXC_S1_RATE_BW80_S	8

#define ATH10K_TXC_S1_RATE_BW160	50
#define ATH10K_TXC_S1_RATE_BW160_M	0xff000000
#define ATH10K_TXC_S1_RATE_BW160_S	0

#define TXCS_MS(desc, info) \
		((__le32_to_cpu(desc[info]) & info## _M) >> info## _S)

#define ATH10K_SMART_ANT_DEFAULT_ANT	2

enum ath10k_smart_ant_rtcount {
	ATH10K_SMART_ANT_RTCNT_LEGACY,
	ATH10K_SMART_ANT_RTCNT_20,
	ATH10K_SMART_ANT_RTCNT_40,
	ATH10K_SMART_ANT_RTCNT_80,
	ATH10K_SMART_ANT_RTCNT_MAX,
};

struct ath10k_peer_ratecode_list {
	u8 mac_addr[ETH_ALEN];
	u8 rtcode_legacy[WMI_CCK_OFDM_RATES_MAX];
	u8 rtcode_20[WMI_MCS_RATES_MAX];
	u8 rtcode_40[WMI_MCS_RATES_MAX];
	u8 rtcode_80[WMI_MCS_RATES_MAX];
	u8 rt_count[WMI_RATE_COUNT_MAX];
};

#define ATH10K_PPDU_SIZE_MAX		32

struct ath10k_smart_ant_info {
	u8 rx_antenna;
	bool enabled;
	u32 tx_ppdu_end[ATH10K_PPDU_SIZE_MAX];
};

#ifdef CONFIG_ATH10K_SMART_ANT_ALG
int ath10k_smart_ant_alg_enable(struct ath10k *ar, struct ath10k_vif *arvif);
void ath10k_smart_ant_alg_disable(struct ath10k *ar, struct ath10k_vif *arvif);
int ath10k_smart_ant_alg_set_default(struct ath10k *ar,
					struct ath10k_vif *arvif);
int ath10k_smart_ant_alg_sta_connect(struct ath10k *ar,
					struct ath10k_vif *arvif,
					struct ieee80211_sta *sta);
void ath10k_smart_ant_alg_sta_disconnect(struct ath10k *ar,
					struct ieee80211_sta *sta);
void ath10k_smart_ant_alg_proc_tx_feedback(struct ath10k *ar, u8 *data);
void ath10k_smart_ant_alg_proc_rx_feedback(struct ath10k *ar,
					struct htt_rx_desc *rx_desc);
#else
static inline
int ath10k_smart_ant_alg_enable(struct ath10k *ar, struct ath10k_vif *arvif)
{
	return 0;
}

static inline
void ath10k_smart_ant_alg_disable(struct ath10k *ar, struct ath10k_vif *arvif)
{
}

static inline
int ath10k_smart_ant_alg_set_default(struct ath10k *ar,
					struct ath10k_vif *arvif)
{
	return 0;
}

static inline
int ath10k_smart_ant_alg_sta_connect(struct ath10k *ar,
					struct ath10k_vif *arvif,
					struct ieee80211_sta *sta)
{
	return 0;
}

static inline
void ath10k_smart_ant_alg_sta_disconnect(struct ath10k *ar,
					struct ieee80211_sta *sta)
{
}

static inline
void ath10k_smart_ant_alg_proc_tx_feedback(struct ath10k *ar, u8 *data)
{
}

static inline
void ath10k_smart_ant_alg_proc_rx_feedback(struct ath10k *ar,
					struct htt_rx_desc *rx_desc)
{
}
#endif /* CONFIG_ATH10K_SMART_ANT_ALG */

#endif /* _SMART_ANT_ALG_ */
